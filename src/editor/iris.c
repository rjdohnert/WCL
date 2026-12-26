#define _CRT_SECURE_NO_WARNINGS
#include "../include/wcl_internal.h"
#include "iris.h"
#include "../core/symbols_lexicals.h"

/* ----------------------------------------------------------------------------
 * IRIS Editor Buffer Structure
 * ---------------------------------------------------------------------------- */
#define IRIS_MAX_UNDO 32
#define IRIS_MAX_BUFFERS 8
#define IRIS_MAX_UNDO_LINES 10000
#define IRIS_MAX_CMD_HIST 16

typedef struct UndoSnapshot {
    char **lines;
    int line_count;
    int cursor_line;
    int cursor_col;
} UndoSnapshot;

typedef struct EditorBuffer {
    char filename[MAX_PATH];
    char **lines;
    int line_count;
    int line_capacity;
    bool modified;
    bool readonly;
    bool overstrike;
    bool wrap;
    bool crlf;
    bool has_disk_mtime;
    bool overwrite_confirmed;
    FILETIME disk_mtime;
    int edit_counter;
    int cursor_line;  /* 0-based */
    int cursor_col;   /* 0-based byte offset */
    int desired_col;  /* 0-based preferred visual column for Up/Down */
    int top_line;     /* 0-based first visible line */
    int left_col;     /* 0-based horizontal scroll offset (visual cols) */
    bool select_active;
    int sel_start_line;
    int sel_start_col;
    char last_search[128];
    char message[128];
    UndoSnapshot undo_stack[IRIS_MAX_UNDO];
    int undo_count;
    UndoSnapshot redo_stack[IRIS_MAX_UNDO];
    int redo_count;
} EditorBuffer;

static char *g_clipboard = NULL;
static EditorBuffer *g_buffers[IRIS_MAX_BUFFERS] = {0};
static int g_buffer_count = 0;
static int g_active_buffer = 0;
static char g_cmd_history[IRIS_MAX_CMD_HIST][128];
static int g_cmd_history_count = 0;

static void Iris_PushCmdHistory(const char *cmd) {
    if (!cmd || !cmd[0]) return;
    if (g_cmd_history_count > 0 && strcmp(g_cmd_history[g_cmd_history_count - 1], cmd) == 0) return;
    if (g_cmd_history_count >= IRIS_MAX_CMD_HIST) {
        memmove(g_cmd_history[0], g_cmd_history[1], (IRIS_MAX_CMD_HIST - 1) * sizeof(g_cmd_history[0]));
        g_cmd_history_count = IRIS_MAX_CMD_HIST - 1;
    }
    CopyString(g_cmd_history[g_cmd_history_count++], sizeof(g_cmd_history[0]), cmd);
}

static void Buffer_WriteJournal(const EditorBuffer *buf) {
    if (!buf || !buf->filename[0] || !buf->modified) return;
    char jpath[MAX_PATH];
    snprintf(jpath, sizeof(jpath), "%s.jou", buf->filename);
    FILE *jf = fopen(jpath, "wb");
    if (!jf) return;
    const char *eol = buf->crlf ? "\r\n" : "\n";
    for (int i = 0; i < buf->line_count; ++i) {
        fputs(buf->lines[i], jf);
        fputs(eol, jf);
    }
    fclose(jf);
}

static void Buffer_RemoveJournal(const EditorBuffer *buf) {
    if (!buf || !buf->filename[0]) return;
    char jpath[MAX_PATH];
    snprintf(jpath, sizeof(jpath), "%s.jou", buf->filename);
    DeleteFileA(jpath);
}

static void Clipboard_SyncToWin32(const char *text) {
    if (!text) return;
    if (!OpenClipboard(NULL)) return;
    EmptyClipboard();
    size_t len = strlen(text);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, len + 1);
    if (hMem) {
        char *dst = (char*)GlobalLock(hMem);
        if (dst) {
            memcpy(dst, text, len + 1);
            GlobalUnlock(hMem);
            if (!SetClipboardData(CF_TEXT, hMem)) GlobalFree(hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
}

static char* Clipboard_ReadWin32(void) {
    if (!OpenClipboard(NULL)) return NULL;
    char *copy = NULL;
    HANDLE hData = GetClipboardData(CF_TEXT);
    if (hData) {
        const char *txt = (const char*)GlobalLock(hData);
        if (txt) {
            copy = _strdup(txt);
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return copy;
}

static void Undo_FreeSnapshot(UndoSnapshot *snap) {
    if (!snap || !snap->lines) return;
    for (int i = 0; i < snap->line_count; ++i) free(snap->lines[i]);
    free(snap->lines);
    snap->lines = NULL;
    snap->line_count = 0;
}

static void Undo_ClearStack(UndoSnapshot *stack, int *count) {
    for (int i = 0; i < *count; ++i) Undo_FreeSnapshot(&stack[i]);
    *count = 0;
}

static void Buffer_PushUndo(EditorBuffer *buf) {
    if (!buf || buf->readonly) return;
    if (buf->line_count > IRIS_MAX_UNDO_LINES) return; /* Keep large files fast & memory-flat */
    buf->edit_counter++;
    buf->overwrite_confirmed = false;
    if ((buf->edit_counter % 20) == 0) Buffer_WriteJournal(buf);
    Undo_ClearStack(buf->redo_stack, &buf->redo_count);
    if (buf->undo_count >= IRIS_MAX_UNDO) {
        Undo_FreeSnapshot(&buf->undo_stack[0]);
        memmove(&buf->undo_stack[0], &buf->undo_stack[1], (IRIS_MAX_UNDO - 1) * sizeof(UndoSnapshot));
        buf->undo_count = IRIS_MAX_UNDO - 1;
    }
    UndoSnapshot *s = &buf->undo_stack[buf->undo_count];
    s->lines = (char**)calloc((size_t)buf->line_count, sizeof(char*));
    if (!s->lines) return;
    s->line_count = buf->line_count;
    s->cursor_line = buf->cursor_line;
    s->cursor_col = buf->cursor_col;
    for (int i = 0; i < buf->line_count; ++i) {
        s->lines[i] = _strdup(buf->lines[i]);
    }
    buf->undo_count++;
}

static bool Buffer_EnsureCapacity(EditorBuffer *buf, int count);

static void Buffer_RestoreSnapshot(EditorBuffer *buf, UndoSnapshot *snap) {
    if (!Buffer_EnsureCapacity(buf, snap->line_count + 1)) return;
    for (int i = 0; i < buf->line_count; ++i) free(buf->lines[i]);
    buf->line_count = 0;
    for (int i = 0; i < snap->line_count; ++i) {
        buf->lines[i] = _strdup(snap->lines[i] ? snap->lines[i] : "");
    }
    buf->line_count = snap->line_count;
    buf->cursor_line = snap->cursor_line;
    buf->cursor_col = snap->cursor_col;
    buf->modified = true;
}

static void Buffer_Undo(EditorBuffer *buf) {
    if (!buf || buf->undo_count <= 0) {
        CopyString(buf->message, sizeof(buf->message), "Nothing to undo");
        return;
    }
    /* Save current state to redo */
    if (buf->redo_count < IRIS_MAX_UNDO) {
        UndoSnapshot *r = &buf->redo_stack[buf->redo_count];
        r->lines = (char**)calloc((size_t)buf->line_count, sizeof(char*));
        if (r->lines) {
            r->line_count = buf->line_count;
            r->cursor_line = buf->cursor_line;
            r->cursor_col = buf->cursor_col;
            for (int i = 0; i < buf->line_count; ++i) r->lines[i] = _strdup(buf->lines[i]);
            buf->redo_count++;
        }
    }
    UndoSnapshot *snap = &buf->undo_stack[--buf->undo_count];
    Buffer_RestoreSnapshot(buf, snap);
    Undo_FreeSnapshot(snap);
    CopyString(buf->message, sizeof(buf->message), "Undid last change");
}

static void Buffer_Redo(EditorBuffer *buf) {
    if (!buf || buf->redo_count <= 0) {
        CopyString(buf->message, sizeof(buf->message), "Nothing to redo");
        return;
    }
    if (buf->undo_count < IRIS_MAX_UNDO) {
        UndoSnapshot *u = &buf->undo_stack[buf->undo_count];
        u->lines = (char**)calloc((size_t)buf->line_count, sizeof(char*));
        if (u->lines) {
            u->line_count = buf->line_count;
            u->cursor_line = buf->cursor_line;
            u->cursor_col = buf->cursor_col;
            for (int i = 0; i < buf->line_count; ++i) u->lines[i] = _strdup(buf->lines[i]);
            buf->undo_count++;
        }
    }
    UndoSnapshot *snap = &buf->redo_stack[--buf->redo_count];
    Buffer_RestoreSnapshot(buf, snap);
    Undo_FreeSnapshot(snap);
    CopyString(buf->message, sizeof(buf->message), "Redid change");
}

static void Buffer_Init(EditorBuffer *buf, const char *filename) {
    memset(buf, 0, sizeof(*buf));
    if (filename && filename[0]) {
        CopyString(buf->filename, sizeof(buf->filename), filename);
    } else {
        CopyString(buf->filename, sizeof(buf->filename), "MAIN.TXT");
    }
    buf->line_capacity = 64;
    buf->lines = (char**)calloc(buf->line_capacity, sizeof(char*));
    buf->lines[0] = _strdup("");
    buf->line_count = 1;
}

static void Buffer_Free(EditorBuffer *buf) {
    Undo_ClearStack(buf->undo_stack, &buf->undo_count);
    Undo_ClearStack(buf->redo_stack, &buf->redo_count);
    if (buf->lines) {
        for (int i = 0; i < buf->line_count; ++i) {
            free(buf->lines[i]);
        }
        free(buf->lines);
        buf->lines = NULL;
    }
    buf->line_count = 0;
}

static bool Buffer_EnsureCapacity(EditorBuffer *buf, int count) {
    if (count >= buf->line_capacity) {
        int new_cap = buf->line_capacity * 2;
        if (new_cap <= count) new_cap = count + 32;
        char **new_lines = (char**)realloc(buf->lines, (size_t)new_cap * sizeof(char*));
        if (!new_lines) return false;
        memset(new_lines + buf->line_capacity, 0, (size_t)(new_cap - buf->line_capacity) * sizeof(char*));
        buf->lines = new_lines;
        buf->line_capacity = new_cap;
    }
    return true;
}

static bool Buffer_LoadFile(EditorBuffer *buf, const char *filepath) {
    FILE *f = fopen(filepath, "rb");
    if (!f) return false;

    /* Clear current lines */
    for (int i = 0; i < buf->line_count; ++i) free(buf->lines[i]);
    buf->line_count = 0;
    buf->crlf = false;
    bool saw_eol = false;

    char line_buf[WCL_MAX_INPUT];
    while (fgets(line_buf, sizeof(line_buf), f)) {
        size_t len = strlen(line_buf);
        if (!saw_eol && len >= 2 && line_buf[len - 2] == '\r' && line_buf[len - 1] == '\n') {
            buf->crlf = true;
            saw_eol = true;
        } else if (!saw_eol && len >= 1 && line_buf[len - 1] == '\n') {
            saw_eol = true;
        }
        while (len > 0 && (line_buf[len - 1] == '\r' || line_buf[len - 1] == '\n')) {
            line_buf[--len] = '\0';
        }
        if (!Buffer_EnsureCapacity(buf, buf->line_count + 1)) {
            fclose(f);
            if (buf->line_count == 0 && buf->lines) {
                buf->lines[0] = _strdup("");
                buf->line_count = 1;
            }
            return false;
        }
        char *copy = _strdup(line_buf);
        if (!copy) { fclose(f); return false; }
        buf->lines[buf->line_count++] = copy;
    }
    fclose(f);

    if (buf->line_count == 0) {
        Buffer_EnsureCapacity(buf, 1);
        buf->lines[0] = _strdup("");
        buf->line_count = 1;
    }

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExA(filepath, GetFileExInfoStandard, &fad)) {
        buf->disk_mtime = fad.ftLastWriteTime;
        buf->has_disk_mtime = true;
    } else {
        buf->has_disk_mtime = false;
    }

    CopyString(buf->filename, sizeof(buf->filename), filepath);
    buf->modified = false;
    buf->overwrite_confirmed = false;
    buf->cursor_line = 0;
    buf->cursor_col = 0;
    buf->top_line = 0;
    snprintf(buf->message, sizeof(buf->message), "%d lines read from %s (%s)",
        buf->line_count, filepath, buf->crlf ? "CRLF" : "LF");
    return true;
}

static bool Buffer_SaveFile(EditorBuffer *buf, const char *filepath) {
    const char *target = (filepath && filepath[0]) ? filepath : buf->filename;

    /* External modification check when overwriting the loaded file */
    if (target == buf->filename && buf->has_disk_mtime && !buf->overwrite_confirmed) {
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExA(target, GetFileExInfoStandard, &fad)) {
            if (CompareFileTime(&fad.ftLastWriteTime, &buf->disk_mtime) != 0) {
                buf->overwrite_confirmed = true;
                CopyString(buf->message, sizeof(buf->message),
                    "WARNING: File changed on disk! Press Ctrl+S again to overwrite.");
                return false;
            }
        }
    }

    FILE *f = fopen(target, "wb");
    if (!f) return false;

    const char *eol = buf->crlf ? "\r\n" : "\n";
    for (int i = 0; i < buf->line_count; ++i) {
        fputs(buf->lines[i], f);
        fputs(eol, f);
    }
    fclose(f);

    if (target != buf->filename) {
        CopyString(buf->filename, sizeof(buf->filename), target);
    }
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExA(target, GetFileExInfoStandard, &fad)) {
        buf->disk_mtime = fad.ftLastWriteTime;
        buf->has_disk_mtime = true;
    }
    buf->modified = false;
    buf->overwrite_confirmed = false;
    Buffer_RemoveJournal(buf);
    snprintf(buf->message, sizeof(buf->message), "%d lines written to %s (%s)",
        buf->line_count, target, buf->crlf ? "CRLF" : "LF");
    return true;
}

static void Buffer_InsertChar(EditorBuffer *buf, char ch) {
    if (buf->readonly) return;
    Buffer_PushUndo(buf);
    char *cur_line = buf->lines[buf->cursor_line];
    size_t len = strlen(cur_line);
    if (buf->cursor_col > (int)len) buf->cursor_col = (int)len;

    if (buf->overstrike && buf->cursor_col < (int)len) {
        cur_line[buf->cursor_col++] = ch;
        buf->modified = true;
        return;
    }

    char *new_line = (char*)malloc(len + 2);
    if (!new_line) return;
    memcpy(new_line, cur_line, buf->cursor_col);
    new_line[buf->cursor_col] = ch;
    memcpy(new_line + buf->cursor_col + 1, cur_line + buf->cursor_col, len - buf->cursor_col + 1);

    free(cur_line);
    buf->lines[buf->cursor_line] = new_line;
    buf->cursor_col++;
    buf->modified = true;
}

static void Buffer_SplitLine(EditorBuffer *buf) {
    if (buf->readonly) return;
    Buffer_PushUndo(buf);
    char *cur_line = buf->lines[buf->cursor_line];
    size_t len = strlen(cur_line);
    if (buf->cursor_col > (int)len) buf->cursor_col = (int)len;

    /* Auto-indent: preserve leading spaces/tabs */
    size_t indent = 0;
    while (indent < (size_t)buf->cursor_col && (cur_line[indent] == ' ' || cur_line[indent] == '\t')) {
        indent++;
    }

    char *first_part = (char*)malloc(buf->cursor_col + 1);
    char *second_part = (char*)malloc(indent + (len - buf->cursor_col) + 1);
    if (!first_part || !second_part) {
        if (first_part) free(first_part);
        if (second_part) free(second_part);
        return;
    }

    memcpy(first_part, cur_line, buf->cursor_col);
    first_part[buf->cursor_col] = '\0';

    if (indent > 0) memcpy(second_part, cur_line, indent);
    memcpy(second_part + indent, cur_line + buf->cursor_col, len - buf->cursor_col + 1);

    if (!Buffer_EnsureCapacity(buf, buf->line_count + 1)) {
        free(first_part);
        free(second_part);
        return;
    }

    free(cur_line);
    buf->lines[buf->cursor_line] = first_part;

    for (int i = buf->line_count; i > buf->cursor_line + 1; --i) {
        buf->lines[i] = buf->lines[i - 1];
    }
    buf->lines[buf->cursor_line + 1] = second_part;
    buf->line_count++;

    buf->cursor_line++;
    buf->cursor_col = (int)indent;
    buf->modified = true;
}

static void Buffer_Backspace(EditorBuffer *buf) {
    if (buf->readonly) return;
    Buffer_PushUndo(buf);
    if (buf->cursor_col > 0) {
        char *cur_line = buf->lines[buf->cursor_line];
        size_t len = strlen(cur_line);
        memmove(cur_line + buf->cursor_col - 1, cur_line + buf->cursor_col, len - buf->cursor_col + 1);
        buf->cursor_col--;
        buf->modified = true;
    } else if (buf->cursor_line > 0) {
        /* Join with previous line */
        char *prev_line = buf->lines[buf->cursor_line - 1];
        char *cur_line = buf->lines[buf->cursor_line];
        size_t prev_len = strlen(prev_line);
        size_t cur_len = strlen(cur_line);

        char *joined = (char*)malloc(prev_len + cur_len + 1);
        if (!joined) return;
        memcpy(joined, prev_line, prev_len);
        memcpy(joined + prev_len, cur_line, cur_len + 1);

        free(prev_line);
        free(cur_line);
        buf->lines[buf->cursor_line - 1] = joined;

        for (int i = buf->cursor_line; i < buf->line_count - 1; ++i) {
            buf->lines[i] = buf->lines[i + 1];
        }
        buf->line_count--;
        buf->cursor_line--;
        buf->cursor_col = (int)prev_len;
        buf->modified = true;
    }
}

static void Buffer_DeleteChar(EditorBuffer *buf) {
    if (buf->readonly) return;
    Buffer_PushUndo(buf);
    char *cur_line = buf->lines[buf->cursor_line];
    size_t len = strlen(cur_line);
    if (buf->cursor_col < (int)len) {
        memmove(cur_line + buf->cursor_col, cur_line + buf->cursor_col + 1, len - buf->cursor_col);
        buf->modified = true;
    } else if (buf->cursor_line < buf->line_count - 1) {
        /* Join with next line */
        char *next_line = buf->lines[buf->cursor_line + 1];
        size_t next_len = strlen(next_line);
        char *joined = (char*)malloc(len + next_len + 1);
        if (!joined) return;
        memcpy(joined, cur_line, len);
        memcpy(joined + len, next_line, next_len + 1);

        free(cur_line);
        free(next_line);
        buf->lines[buf->cursor_line] = joined;

        for (int i = buf->cursor_line + 1; i < buf->line_count - 1; ++i) {
            buf->lines[i] = buf->lines[i + 1];
        }
        buf->line_count--;
        buf->modified = true;
    }
}

/* ----------------------------------------------------------------------------
 * Clipboard (Select, Copy, Cut, Paste)
 * ---------------------------------------------------------------------------- */
static void Iris_Copy(EditorBuffer *buf) {
    if (g_clipboard) { free(g_clipboard); g_clipboard = NULL; }
    if (buf->select_active) {
        int start_l = buf->sel_start_line, end_l = buf->cursor_line;
        int start_c = buf->sel_start_col, end_c = buf->cursor_col;
        if (start_l > end_l || (start_l == end_l && start_c > end_c)) {
            int tl = start_l; start_l = end_l; end_l = tl;
            int tc = start_c; start_c = end_c; end_c = tc;
        }

        /* Calculate total length */
        size_t total = 0;
        for (int l = start_l; l <= end_l; ++l) {
            total += strlen(buf->lines[l]) + 2;
        }
        g_clipboard = (char*)malloc(total + 1);
        if (!g_clipboard) return;
        size_t pos = 0;
        for (int l = start_l; l <= end_l; ++l) {
            const char *line = buf->lines[l];
            size_t llen = strlen(line);
            int from = (l == start_l) ? start_c : 0;
            int to = (l == end_l) ? end_c : (int)llen;
            if (from < (int)llen) {
                if (to > (int)llen) to = (int)llen;
                if (to > from && pos + (size_t)(to - from) <= total) {
                    memcpy(g_clipboard + pos, line + from, (size_t)(to - from));
                    pos += (size_t)(to - from);
                }
            }
            if (l < end_l && pos < total) g_clipboard[pos++] = '\n';
        }
        g_clipboard[pos] = '\0';
        Clipboard_SyncToWin32(g_clipboard);
        buf->select_active = false;
        snprintf(buf->message, sizeof(buf->message), "Selection copied to clipboard");
    } else {
        /* Copy current line */
        if (buf->cursor_line >= 0 && buf->cursor_line < buf->line_count && buf->lines[buf->cursor_line]) {
            g_clipboard = _strdup(buf->lines[buf->cursor_line]);
            if (g_clipboard) Clipboard_SyncToWin32(g_clipboard);
            snprintf(buf->message, sizeof(buf->message), "Line %d copied to clipboard", buf->cursor_line + 1);
        }
    }
}

static void Iris_Cut(EditorBuffer *buf) {
    if (buf->readonly) return;
    Iris_Copy(buf);
    if (buf->line_count > 1) {
        free(buf->lines[buf->cursor_line]);
        for (int i = buf->cursor_line; i < buf->line_count - 1; ++i) {
            buf->lines[i] = buf->lines[i + 1];
        }
        buf->line_count--;
        if (buf->cursor_line >= buf->line_count) buf->cursor_line = buf->line_count - 1;
        buf->cursor_col = 0;
        buf->modified = true;
        snprintf(buf->message, sizeof(buf->message), "Line cut to pasteboard");
    } else {
        char *empty = _strdup("");
        if (empty) {
            free(buf->lines[0]);
            buf->lines[0] = empty;
        }
        buf->cursor_col = 0;
        buf->modified = true;
    }
}

static void Iris_Paste(EditorBuffer *buf) {
    if (buf->readonly) return;
    char *win_clip = Clipboard_ReadWin32();
    char *dup = win_clip ? win_clip : (g_clipboard ? _strdup(g_clipboard) : NULL);
    if (!dup) return;

    char *line = strtok(dup, "\r\n");
    while (line) {
        size_t len = strlen(line);
        for (size_t i = 0; i < len; ++i) {
            Buffer_InsertChar(buf, line[i]);
        }
        line = strtok(NULL, "\r\n");
        if (line) Buffer_SplitLine(buf);
    }
    free(dup);
    snprintf(buf->message, sizeof(buf->message), "Pasted from pasteboard");
}

/* ----------------------------------------------------------------------------
 * Find and Replace
 * ---------------------------------------------------------------------------- */
static const char* Iris_StrIStr(const char *haystack, const char *needle) {
    if (!needle || !*needle) return haystack;
    for (const char *h = haystack; *h; ++h) {
        const char *a = h, *b = needle;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
        if (!*b) return h;
    }
    return NULL;
}

static bool Iris_Find(EditorBuffer *buf, const char *needle) {
    if (!needle || !needle[0]) return false;
    CopyString(buf->last_search, sizeof(buf->last_search), needle);
    for (int pass = 0; pass < 2; ++pass) {
        int start_line = (pass == 0) ? buf->cursor_line : 0;
        int end_line = (pass == 0) ? buf->line_count : buf->cursor_line + 1;
        for (int l = start_line; l < end_line; ++l) {
            const char *line = buf->lines[l];
            int start_pos = (pass == 0 && l == buf->cursor_line) ? buf->cursor_col + 1 : 0;
            if (start_pos < (int)strlen(line)) {
                const char *found = Iris_StrIStr(line + start_pos, needle);
                if (found) {
                    buf->cursor_line = l;
                    buf->cursor_col = (int)(found - line);
                    snprintf(buf->message, sizeof(buf->message),
                        "Found \"%s\" at line %d, col %d%s",
                        needle, l + 1, buf->cursor_col + 1, pass == 1 ? " (wrapped)" : "");
                    return true;
                }
            }
        }
    }
    snprintf(buf->message, sizeof(buf->message), "String \"%s\" not found", needle);
    return false;
}

static int Iris_Replace(EditorBuffer *buf, const char *old_str, const char *new_str) {
    if (buf->readonly || !old_str || !old_str[0]) return 0;
    const char *replacement = new_str ? new_str : "";
    size_t old_len = strlen(old_str);
    size_t new_len = strlen(replacement);
    int replaces = 0;

    for (int l = 0; l < buf->line_count; ++l) {
        char *p = buf->lines[l];
        char *match = NULL;
        while ((match = strstr(p, old_str)) != NULL) {
            size_t prefix_len = (size_t)(match - buf->lines[l]);
            size_t suffix_len = strlen(match + old_len);
            char *new_line = (char*)malloc(prefix_len + new_len + suffix_len + 1);
            if (!new_line) break;

            memcpy(new_line, buf->lines[l], prefix_len);
            memcpy(new_line + prefix_len, replacement, new_len);
            memcpy(new_line + prefix_len + new_len, match + old_len, suffix_len + 1);

            free(buf->lines[l]);
            buf->lines[l] = new_line;
            p = new_line + prefix_len + new_len;
            replaces++;
            buf->modified = true;
        }
    }
    snprintf(buf->message, sizeof(buf->message), "Replaced %d occurrence%s of \"%s\"", replaces, replaces == 1 ? "" : "s", old_str);
    return replaces;
}

/* ----------------------------------------------------------------------------
 * Command Execution / Script Engine
 * ---------------------------------------------------------------------------- */
static const char* Iris_NextToken(const char *p, char *out, size_t out_size) {
    if (!p) return NULL;
    while (*p && isspace((unsigned char)*p)) p++;
    if (!*p) {
        if (out_size > 0) out[0] = '\0';
        return NULL;
    }
    size_t idx = 0;
    if (*p == '"') {
        p++; /* skip opening quote */
        while (*p && *p != '"' && idx + 1 < out_size) {
            out[idx++] = *p++;
        }
        if (*p == '"') p++; /* skip closing quote */
    } else {
        while (*p && !isspace((unsigned char)*p) && idx + 1 < out_size) {
            out[idx++] = *p++;
        }
    }
    out[idx] = '\0';
    return p;
}

static int Iris_ExecuteScriptLine(EditorBuffer *buf, const char *cmd_line, bool *should_exit);

static int Iris_ExecuteScriptFile(EditorBuffer *buf, const char *script_path, bool *should_exit) {
    FILE *f = fopen(script_path, "r");
    if (!f) {
        snprintf(buf->message, sizeof(buf->message), "Unable to open script file %s", script_path);
        return 1;
    }
    char line[WCL_MAX_INPUT];
    int res = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '!' || *p == '\0') continue;
        res = Iris_ExecuteScriptLine(buf, p, should_exit);
        if (*should_exit) break;
    }
    fclose(f);
    snprintf(buf->message, sizeof(buf->message), "Script %s executed", script_path);
    return res;
}

static int Iris_ExecuteScriptLine(EditorBuffer *buf, const char *cmd_line, bool *should_exit) {
    if (!cmd_line || !cmd_line[0]) return 0;

    char verb[64] = "";
    char arg1[MAX_PATH] = "";
    char arg2[MAX_PATH] = "";

    const char *p = Iris_NextToken(cmd_line, verb, sizeof(verb));
    p = Iris_NextToken(p, arg1, sizeof(arg1));
    p = Iris_NextToken(p, arg2, sizeof(arg2));

    if (MatchesPrefix(verb, "SAVE") || MatchesPrefix(verb, "WRITE")) {
        Buffer_SaveFile(buf, arg1[0] ? arg1 : NULL);
        return 0;
    }
    if (MatchesPrefix(verb, "OPEN") || MatchesPrefix(verb, "GET")) {
        if (arg1[0]) Buffer_LoadFile(buf, arg1);
        return 0;
    }
    if (MatchesPrefix(verb, "RENAME")) {
        if (arg1[0]) {
            CopyString(buf->filename, sizeof(buf->filename), arg1);
            snprintf(buf->message, sizeof(buf->message), "Buffer target renamed to %s", arg1);
        }
        return 0;
    }
    if (MatchesPrefix(verb, "SELECT")) {
        buf->select_active = true;
        buf->sel_start_line = buf->cursor_line;
        buf->sel_start_col = buf->cursor_col;
        snprintf(buf->message, sizeof(buf->message), "Selection started at line %d", buf->cursor_line + 1);
        return 0;
    }
    if (MatchesPrefix(verb, "COPY")) {
        Iris_Copy(buf);
        return 0;
    }
    if (MatchesPrefix(verb, "CUT") || MatchesPrefix(verb, "REMOVE")) {
        Iris_Cut(buf);
        return 0;
    }
    if (MatchesPrefix(verb, "PASTE")) {
        Iris_Paste(buf);
        return 0;
    }
    if (MatchesPrefix(verb, "INSERT")) {
        if (arg1[0] && !MatchesPrefix(arg1, "HERE")) {
            for (size_t i = 0; arg1[i]; ++i) {
                Buffer_InsertChar(buf, arg1[i]);
            }
        } else {
            Iris_Paste(buf);
        }
        return 0;
    }
    if (MatchesPrefix(verb, "FIND")) {
        if (arg1[0]) Iris_Find(buf, arg1);
        return 0;
    }
    if (MatchesPrefix(verb, "REPLACE")) {
        if (arg1[0]) Iris_Replace(buf, arg1, arg2[0] ? arg2 : "");
        return 0;
    }
    if (MatchesPrefix(verb, "SET")) {
        if (MatchesPrefix(arg1, "WRAP")) {
            buf->wrap = true;
            CopyString(buf->message, sizeof(buf->message), "Line wrapping enabled");
            return 0;
        }
        if (MatchesPrefix(arg1, "NOWRAP")) {
            buf->wrap = false;
            CopyString(buf->message, sizeof(buf->message), "Line wrapping disabled");
            return 0;
        }
        if (MatchesPrefix(arg1, "CRLF")) { buf->crlf = true; CopyString(buf->message, sizeof(buf->message), "Line endings set to CRLF"); return 0; }
        if (MatchesPrefix(arg1, "LF"))   { buf->crlf = false; CopyString(buf->message, sizeof(buf->message), "Line endings set to LF"); return 0; }
    }
    if (MatchesPrefix(verb, "TOP")) {
        buf->cursor_line = 0;
        buf->cursor_col = 0;
        buf->top_line = 0;
        return 0;
    }
    if (MatchesPrefix(verb, "BOTTOM")) {
        buf->cursor_line = buf->line_count - 1;
        buf->cursor_col = 0;
        return 0;
    }
    if (MatchesPrefix(verb, "GOTO") || MatchesPrefix(verb, "LINE")) {
        if (arg1[0]) {
            int l = atoi(arg1) - 1;
            if (l < 0) l = 0;
            if (l >= buf->line_count) l = buf->line_count - 1;
            buf->cursor_line = l;
            buf->cursor_col = 0;
        }
        return 0;
    }
    if (MatchesPrefix(verb, "SCRIPT")) {
        if (arg1[0]) Iris_ExecuteScriptFile(buf, arg1, should_exit);
        return 0;
    }
    if (MatchesPrefix(verb, "EVAL")) {
        const char *p = strchr(cmd_line, ' ');
        if (p) Iris_ExecuteScriptLine(buf, p + 1, should_exit);
        return 0;
    }
    if (MatchesPrefix(verb, "EXIT")) {
        Buffer_SaveFile(buf, NULL);
        *should_exit = true;
        return 0;
    }
    if (MatchesPrefix(verb, "QUIT")) {
        *should_exit = true;
        return 0;
    }
    if (MatchesPrefix(verb, "UNDO")) {
        Buffer_Undo(buf);
        return 0;
    }
    if (MatchesPrefix(verb, "REDO")) {
        Buffer_Redo(buf);
        return 0;
    }
    if (MatchesPrefix(verb, "BUFFER")) {
        if (!arg1[0]) {
            snprintf(buf->message, sizeof(buf->message), "Active buffer %d/%d: %s",
                g_active_buffer + 1, g_buffer_count > 0 ? g_buffer_count : 1, buf->filename);
        } else {
            /* Switch to existing buffer or open a new one */
            int found = -1;
            for (int i = 0; i < g_buffer_count; ++i) {
                if (g_buffers[i] && _stricmp(g_buffers[i]->filename, arg1) == 0) { found = i; break; }
            }
            if (found >= 0) {
                g_active_buffer = found;
                snprintf(g_buffers[found]->message, sizeof(g_buffers[found]->message), "Switched to buffer %s", arg1);
            } else if (g_buffer_count < IRIS_MAX_BUFFERS) {
                EditorBuffer *nb = (EditorBuffer*)calloc(1, sizeof(EditorBuffer));
                if (nb) {
                    Buffer_Init(nb, arg1);
                    if (GetFileAttributesA(arg1) != INVALID_FILE_ATTRIBUTES) Buffer_LoadFile(nb, arg1);
                    g_buffers[g_buffer_count] = nb;
                    g_active_buffer = g_buffer_count++;
                }
            }
        }
        return 0;
    }
    if (MatchesPrefix(verb, "NEXT") && g_buffer_count > 1) {
        g_active_buffer = (g_active_buffer + 1) % g_buffer_count;
        return 0;
    }
    if (MatchesPrefix(verb, "HELP")) {
        snprintf(buf->message, sizeof(buf->message), "Commands: OPEN, SAVE, RENAME, COPY, CUT, PASTE, FIND, REPLACE, UNDO, REDO, LINE, BUFFER, NEXT, SCRIPT, EXIT");
        return 0;
    }

    snprintf(buf->message, sizeof(buf->message), "Unknown IRIS command: %s", verb);
    return 1;
}

/* ----------------------------------------------------------------------------
 * Interactive Screen Rendering & Terminal Loop
 * ---------------------------------------------------------------------------- */
static void Iris_RenderHelp(HANDLE hOut, int screen_rows, int screen_cols) {
    (void)screen_rows; (void)screen_cols;
    COORD home = { 0, 0 };
    SetConsoleCursorPosition(hOut, home);

    printf("\x1b[2J\x1b[H"); /* Clear screen */
    printf("============================= IRIS EDITOR HELP =============================\n");
    printf("IRIS is an interactive, screen-oriented text editor inspired by DEC EVE.\n\n");
    printf("Navigation & Editing Keys:\n");
    printf("  Arrows / Home / End        Move cursor (character, line, start, end)\n");
    printf("  Page Up / Page Down        Scroll buffer up or down by one screen\n");
    printf("  Ctrl+B or Esc              Activate the 'Command: ' prompt\n");
    printf("  Ctrl+K                     Cut (Kill) current line or active selection\n");
    printf("  Ctrl+Y                     Paste (Yank) clipboard contents into buffer\n");
    printf("  Ctrl+S                     Quick Save buffer to current file\n");
    printf("  Ctrl+F                     Interactive Find prompt\n");
    printf("  Ctrl+H                     Interactive Replace prompt\n");
    printf("  Ctrl+U / Ctrl+R            Undo / Redo last change\n");
    printf("  Ctrl+L                     Go to Line prompt\n");
    printf("  F3 / Ctrl+N                Find Next (wraps around, case-insensitive)\n");
    printf("  Alt+W                      Toggle soft line wrapping\n");
    printf("  Alt+Left / Alt+Right       Switch to previous / next open buffer\n");
    printf("  Ctrl+Tab                   Cycle to next open buffer\n");
    printf("  Insert                     Toggle Insert / Overstrike mode\n");
    printf("  Ctrl+Left/Right/Home/End   Word jump and top/bottom of buffer\n");
    printf("  Mouse Click / Drag / Wheel Position cursor, drag-select, scroll\n");
    printf("  Ctrl+Z                     Exit and Save changes to disk\n");
    printf("  Ctrl+Q                     Quit (prompts if any buffer has unsaved edits)\n");
    printf("  Ctrl+G                     Toggle this Help screen\n\n");
    printf("IRIS Built-In Commands (at 'Command: ' prompt):\n");
    printf("  OPEN <filespec>            Loads a file into the current buffer\n");
    printf("  SAVE [filespec]            Writes buffer contents to disk (versioned)\n");
    printf("  RENAME <filespec>          Changes the active buffer's target file name\n");
    printf("  SELECT                     Sets selection start mark (highlight mode)\n");
    printf("  COPY                       Copies selected text to the IRIS pasteboard\n");
    printf("  CUT / REMOVE               Deletes selected text and stores in pasteboard\n");
    printf("  PASTE / INSERT HERE        Inserts pasteboard text at cursor position\n");
    printf("  FIND <text>                Searches for target string forward\n");
    printf("  REPLACE <old> <new>        Replaces text throughout buffer\n");
    printf("  SCRIPT <file.iris>         Executes an IRIS automation script file\n");
    printf("  EVAL <command>             Executes a single IRIS editing command script\n");
    printf("  EXIT                       Saves buffer and returns to WCL\n");
    printf("  QUIT                       Exits without saving\n");
    printf("============================================================================\n");
    printf("Press Esc or RETURN to return to editing buffer...\n");
    fflush(stdout);
}

static int Iris_ByteToVisualCol(const char *line, int byte_col) {
    if (!line || byte_col <= 0) return 0;
    int vcol = 0;
    for (int i = 0; i < byte_col && line[i]; ++i) {
        if (line[i] == '\t') vcol += 4 - (vcol % 4);
        else vcol++;
    }
    return vcol;
}

static int Iris_VisualToByteCol(const char *line, int target_vcol) {
    if (!line || target_vcol <= 0) return 0;
    int vcol = 0;
    int i = 0;
    while (line[i]) {
        int step = (line[i] == '\t') ? (4 - (vcol % 4)) : 1;
        if (vcol + step > target_vcol) break;
        vcol += step;
        i++;
    }
    return i;
}

static void Iris_ClampCursorToLine(EditorBuffer *buf) {
    if (!buf || buf->cursor_line < 0 || buf->cursor_line >= buf->line_count) return;
    int max_col = (int)strlen(buf->lines[buf->cursor_line]);
    if (buf->cursor_col > max_col) buf->cursor_col = max_col;
    if (buf->cursor_col < 0) buf->cursor_col = 0;
}

static bool Iris_Prompt(HANDLE hIn, HANDLE hOut, int row, const char *label, char *out, size_t out_size, bool digits_only) {
    if (!out || out_size == 0) return false;
    out[0] = '\0';
    COORD pos = { 0, (SHORT)row };
    SetConsoleCursorPosition(hOut, pos);
    printf("\x1b[K%s", label);
    fflush(stdout);
    int len = 0;
    while (1) {
        INPUT_RECORD ir;
        DWORD rc = 0;
        if (!ReadConsoleInputA(hIn, &ir, 1, &rc) || !rc) { out[0] = '\0'; return false; }
        if (ir.EventType != KEY_EVENT || !ir.Event.KeyEvent.bKeyDown) continue;
        WORD vk = ir.Event.KeyEvent.wVirtualKeyCode;
        CHAR ch = ir.Event.KeyEvent.uChar.AsciiChar;
        DWORD ctrl = ir.Event.KeyEvent.dwControlKeyState;
        bool is_ctrl = (ctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        if (vk == VK_RETURN) return true;
        if (vk == VK_ESCAPE || (is_ctrl && (vk == 'C' || vk == 'G' || ch == 3 || ch == 7))) {
            out[0] = '\0';
            return false;
        }
        if (vk == VK_BACK && len > 0) {
            out[--len] = '\0';
            fputs("\b \b", stdout);
            fflush(stdout);
        } else if (len < (int)out_size - 1) {
            bool ok = digits_only ? (isdigit((unsigned char)ch) != 0) : (ch >= 32 && ch < 127);
            if (ok) {
                out[len++] = ch;
                out[len] = '\0';
                putchar(ch);
                fflush(stdout);
            }
        }
    }
}

static bool Iris_IsCommentLine(const char *filename, const char *line) {
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    const char *ext = strrchr(filename, '.');
    if (!ext) return false;
    if (_stricmp(ext, ".com") == 0 || _stricmp(ext, ".wcl") == 0) return (*p == '!' || (p[0] == '$' && p[1] == ' ' && p[2] == '!'));
    if (_stricmp(ext, ".ps1") == 0 || _stricmp(ext, ".py") == 0 || _stricmp(ext, ".sh") == 0 ||
        _stricmp(ext, ".yaml") == 0 || _stricmp(ext, ".yml") == 0 || _stricmp(ext, ".toml") == 0) return *p == '#';
    if (_stricmp(ext, ".ini") == 0 || _stricmp(ext, ".cfg") == 0) return (*p == '#' || *p == ';');
    if (_stricmp(ext, ".md") == 0) return (*p == '>' || strncmp(p, "<!--", 4) == 0);
    if (_stricmp(ext, ".bat") == 0 || _stricmp(ext, ".cmd") == 0) return _strnicmp(p, "REM ", 4) == 0 || _strnicmp(p, "::", 2) == 0;
    if (_stricmp(ext, ".c") == 0 || _stricmp(ext, ".h") == 0 || _stricmp(ext, ".cpp") == 0) {
        return (p[0] == '/' && p[1] == '/') || (p[0] == '/' && p[1] == '*') || *p == '*';
    }
    return false;
}

static bool Iris_CellSelected(const EditorBuffer *buf, int line_idx, int col_idx) {
    if (!buf->select_active) return false;
    int sl = buf->sel_start_line, sc = buf->sel_start_col;
    int el = buf->cursor_line, ec = buf->cursor_col;
    if (sl > el || (sl == el && sc > ec)) {
        int tl = sl; sl = el; el = tl;
        int tc = sc; sc = ec; ec = tc;
    }
    if (line_idx < sl || line_idx > el) return false;
    if (line_idx == sl && col_idx < sc) return false;
    if (line_idx == el && col_idx > ec) return false;
    return true;
}

static bool Iris_FindMatchingBracket(const EditorBuffer *buf, int *out_l, int *out_c) {
    if (!buf || buf->cursor_line < 0 || buf->cursor_line >= buf->line_count) return false;
    const char *line = buf->lines[buf->cursor_line];
    int len = (int)strlen(line);
    if (buf->cursor_col < 0 || buf->cursor_col >= len) return false;
    char ch = line[buf->cursor_col];
    char match = 0; int dir = 0;
    if (ch == '(') { match = ')'; dir = 1; }
    else if (ch == '[') { match = ']'; dir = 1; }
    else if (ch == '{') { match = '}'; dir = 1; }
    else if (ch == ')') { match = '('; dir = -1; }
    else if (ch == ']') { match = '['; dir = -1; }
    else if (ch == '}') { match = '{'; dir = -1; }
    else return false;

    int depth = 0;
    int l = buf->cursor_line, c = buf->cursor_col;
    int steps = 0;
    while (l >= 0 && l < buf->line_count && steps < 4096) {
        const char *s = buf->lines[l];
        int slen = (int)strlen(s);
        while (c >= 0 && c < slen && steps < 4096) {
            steps++;
            if (s[c] == ch) depth++;
            else if (s[c] == match) {
                depth--;
                if (depth == 0) { *out_l = l; *out_c = c; return true; }
            }
            c += dir;
        }
        l += dir;
        if (l >= 0 && l < buf->line_count) {
            c = (dir > 0) ? 0 : (int)strlen(buf->lines[l]) - 1;
        }
    }
    return false;
}

static int Iris_CountSearchHits(const EditorBuffer *buf, int *cur_idx) {
    if (cur_idx) *cur_idx = 0;
    if (!buf || !buf->last_search[0]) return 0;
    size_t nlen = strlen(buf->last_search);
    int total = 0;
    for (int l = 0; l < buf->line_count; ++l) {
        const char *p = buf->lines[l];
        while ((p = Iris_StrIStr(p, buf->last_search)) != NULL) {
            total++;
            if (cur_idx && l == buf->cursor_line && (int)(p - buf->lines[l]) == buf->cursor_col) {
                *cur_idx = total;
            }
            p += nlen ? nlen : 1;
        }
    }
    return total;
}

static void Iris_Render(HANDLE hOut, EditorBuffer *buf, int screen_rows, int screen_cols) {
    (void)hOut;
    int text_rows = screen_rows - 2;
    if (text_rows < 1) text_rows = 1;
    int view_cols = screen_cols - 6;
    if (view_cols < 10) view_cols = 10;

    /* Clamp cursor and compute visual column (tab-aware) */
    Iris_ClampCursorToLine(buf);
    int cur_vcol = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);

    /* Vertical & horizontal scrolling */
    if (buf->cursor_line < buf->top_line) buf->top_line = buf->cursor_line;
    if (buf->wrap) {
        buf->left_col = 0;
        while (buf->top_line < buf->cursor_line) {
            int used = 0;
            for (int l = buf->top_line; l <= buf->cursor_line; ++l) {
                int vlen = Iris_ByteToVisualCol(buf->lines[l], (int)strlen(buf->lines[l]));
                int rows_for_l = (vlen > 0) ? ((vlen + view_cols - 1) / view_cols) : 1;
                if (l == buf->cursor_line) {
                    int cur_sub = cur_vcol / view_cols;
                    used += cur_sub + 1;
                } else {
                    used += rows_for_l;
                }
            }
            if (used <= text_rows) break;
            buf->top_line++;
        }
    } else {
        if (buf->cursor_line >= buf->top_line + text_rows) {
            buf->top_line = buf->cursor_line - text_rows + 1;
        }
        if (cur_vcol < buf->left_col) buf->left_col = cur_vcol;
        if (cur_vcol >= buf->left_col + view_cols) {
            buf->left_col = cur_vcol - view_cols + 1;
        }
    }

    int br_l = -1, br_c = -1;
    bool has_br = Iris_FindMatchingBracket(buf, &br_l, &br_c);
    int search_len = (int)strlen(buf->last_search);
    int cur_y = 0, cur_x = 6;

    fputs("\x1b[?25l\x1b[H", stdout);

    /* Render lines with tab expansion, optional soft-wrap, horizontal scroll, selection, bracket & syntax tint */
    int r = 0;
    int l = buf->top_line;
    while (r < text_rows) {
        if (l < buf->line_count) {
            const char *src = buf->lines[l];
            int slen = (int)strlen(src);
            int last_nonws = slen;
            while (last_nonws > 0 && (src[last_nonws - 1] == ' ' || src[last_nonws - 1] == '\t')) last_nonws--;
            bool is_comment = Iris_IsCommentLine(buf->filename, src);
            bool is_cur_line = (l == buf->cursor_line);
            int start_byte = buf->wrap ? 0 : Iris_VisualToByteCol(src, buf->left_col);
            int vpos = 0;
            bool first_seg = true;

            do {
                if (first_seg) {
                    if (is_cur_line) printf("\x1b[97m%4d\x1b[0m  ", l + 1);
                    else printf("\x1b[90m%4d\x1b[0m  ", l + 1);
                } else {
                    fputs("\x1b[90m   >\x1b[0m  ", stdout);
                }
                if (is_comment) fputs("\x1b[32m", stdout);

                int drawn = 0;
                bool in_sel = false;
                bool in_str = false;
                if (!buf->wrap) {
                    vpos = Iris_ByteToVisualCol(src, start_byte);
                }
                int c = start_byte;
                if (is_cur_line && c == buf->cursor_col && drawn == 0) {
                    cur_y = r;
                    cur_x = 6;
                }
                while (c < slen && drawn < view_cols) {
                    if (is_cur_line && c == buf->cursor_col) {
                        cur_y = r;
                        cur_x = 6 + drawn;
                    }
                    bool sel = Iris_CellSelected(buf, l, c);
                    bool is_br = has_br && ((l == br_l && c == br_c) || (l == buf->cursor_line && c == buf->cursor_col));
                    bool is_hit = (search_len > 0 && c + search_len <= slen && _strnicmp(src + c, buf->last_search, (size_t)search_len) == 0);
                    if (sel && !in_sel) { fputs("\x1b[7m", stdout); in_sel = true; }
                    else if (!sel && in_sel) {
                        fputs("\x1b[0m", stdout);
                        if (is_comment) fputs("\x1b[32m", stdout);
                        else if (in_str) fputs("\x1b[33m", stdout);
                        in_sel = false;
                    }
                    char ch = src[c];
                    if (!is_comment && !in_sel && ch == '"') {
                        if (!in_str) { fputs("\x1b[33m", stdout); in_str = true; putchar(ch); drawn++; vpos++; c++; continue; }
                        else { putchar(ch); fputs("\x1b[0m", stdout); in_str = false; drawn++; vpos++; c++; continue; }
                    }
                    if (is_br) {
                        printf("\x1b[1;36m%c\x1b[0m", ch);
                        if (is_comment) fputs("\x1b[32m", stdout);
                        else if (in_str) fputs("\x1b[33m", stdout);
                        drawn++; vpos++; c++;
                        continue;
                    }
                    if (is_hit && !in_sel) {
                        fputs("\x1b[43;30m", stdout);
                        for (int k = 0; k < search_len && drawn < view_cols; ++k) { putchar(src[c + k]); drawn++; vpos++; }
                        fputs("\x1b[0m", stdout);
                        if (is_comment) fputs("\x1b[32m", stdout);
                        else if (in_str) fputs("\x1b[33m", stdout);
                        c += search_len;
                        continue;
                    }
                    if (ch == '\t') {
                        int spaces = 4 - (vpos % 4);
                        for (int s = 0; s < spaces && drawn < view_cols; ++s) { putchar(' '); drawn++; vpos++; }
                    } else if (ch == ' ' && c >= last_nonws && !in_sel) {
                        fputs("\x1b[90m.\x1b[0m", stdout);
                        if (is_comment) fputs("\x1b[32m", stdout);
                        drawn++; vpos++;
                    } else {
                        putchar(ch);
                        drawn++; vpos++;
                    }
                    c++;
                }
                if (is_cur_line && buf->cursor_col == c) {
                    cur_y = r;
                    cur_x = 6 + drawn;
                }
                if (in_sel || is_comment || in_str) fputs("\x1b[0m", stdout);
                fputs("\x1b[K\n", stdout);
                r++;
                start_byte = c;
                first_seg = false;
            } while (buf->wrap && start_byte < slen && r < text_rows);
            l++;
        } else {
            fputs("\x1b[90m~\x1b[0m     \x1b[K\n", stdout);
            r++;
        }
    }

    /* Full-width adaptive Status Bar spanning exact screen_cols */
    char buf_tag[16] = "";
    if (g_buffer_count > 1) snprintf(buf_tag, sizeof(buf_tag), " [%d/%d]", g_active_buffer + 1, g_buffer_count);
    char left[256];
    snprintf(left, sizeof(left), " Buffer: %s%s  %s%s  %s  %s%s",
        buf->filename, buf_tag,
        buf->modified ? "Modified" : "Saved",
        buf->readonly ? " [RO]" : "",
        buf->overstrike ? "Overstrk" : "Insert",
        buf->crlf ? "CRLF" : "LF",
        buf->wrap ? " WRAP" : "");
    char hit_tag[32] = "";
    if (buf->last_search[0]) {
        int cur_hit = 0;
        int total_hits = Iris_CountSearchHits(buf, &cur_hit);
        if (total_hits > 0) snprintf(hit_tag, sizeof(hit_tag), "  [%d/%d]", cur_hit ? cur_hit : 1, total_hits);
    }
    char right[128];
    snprintf(right, sizeof(right), "Line: %d/%d  Col: %d%s ",
        buf->cursor_line + 1, buf->line_count, cur_vcol + 1, hit_tag);
    int llen = (int)strlen(left);
    int rlen = (int)strlen(right);
    if (llen + rlen > screen_cols) {
        int keep = screen_cols - rlen - 1;
        if (keep < 0) keep = 0;
        left[keep] = '\0';
        llen = keep;
    }
    int gap = screen_cols - llen - rlen;
    if (gap < 0) gap = 0;
    fputs("\x1b[7m", stdout);
    fputs(left, stdout);
    for (int g = 0; g < gap; ++g) putchar(' ');
    fputs(right, stdout);
    fputs("\x1b[0m\n", stdout);

    /* Message Line or accurate keybind hint strip */
    const char *hint = " [Ctrl+S Save] [Ctrl+F Find] [Ctrl+H Repl] [Ctrl+L Goto] [Alt+W Wrap] [Ctrl+G Help] [Esc Cmd] [Ctrl+Z Exit]";
    const char *bottom = buf->message[0] ? buf->message : hint;
    printf("%-*.*s\x1b[K", screen_cols, screen_cols, bottom);

    /* Position cursor and reveal (tab- & wrap-aware) */
    if (cur_y < 0) cur_y = 0;
    if (cur_y >= text_rows) cur_y = text_rows - 1;
    if (cur_x < 6) cur_x = 6;
    if (cur_x >= screen_cols) cur_x = screen_cols - 1;
    printf("\x1b[%d;%dH\x1b[?25h", cur_y + 1, cur_x + 1);
    fflush(stdout);
}

static void Iris_RunInteractive(EditorBuffer *buf) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);

    DWORD orig_in_mode = 0, orig_out_mode = 0;
    GetConsoleMode(hIn, &orig_in_mode);
    GetConsoleMode(hOut, &orig_out_mode);

    /* Disable processed input (Ctrl+C, Ctrl+S/XOFF, Ctrl+Z) and line buffering */
    DWORD raw_in = orig_in_mode;
    raw_in &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT | ENABLE_QUICK_EDIT_MODE);
    raw_in |= (ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT);
    SetConsoleMode(hIn, raw_in);
    SetConsoleMode(hOut, orig_out_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | ENABLE_PROCESSED_OUTPUT);

    char frame_buf[32768];
    setvbuf(stdout, frame_buf, _IOFBF, sizeof(frame_buf));

    /* Switch to the alternate screen buffer so IRIS never leaves UI artifacts
       in the main terminal viewport or scrollback buffer on exit. */
    fputs("\x1b[?1049h\x1b[2J\x1b[H", stdout);
    fflush(stdout);

    g_buffers[0] = buf;
    g_buffer_count = 1;
    g_active_buffer = 0;

    CONSOLE_SCREEN_BUFFER_INFO csbi;
    GetConsoleScreenBufferInfo(hOut, &csbi);
    int screen_rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    int screen_cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
    if (screen_rows < 10) screen_rows = 24;
    if (screen_cols < 40) screen_cols = 80;

    bool running = true;
    bool in_help = false;
    bool mouse_dragging = false;

    while (running) {
        buf = g_buffers[g_active_buffer];
        if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
            int nr = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
            int nc = csbi.srWindow.Right - csbi.srWindow.Left + 1;
            if (nr >= 10) screen_rows = nr;
            if (nc >= 40) screen_cols = nc;
        }
        if (in_help) {
            Iris_RenderHelp(hOut, screen_rows, screen_cols);
        } else {
            Iris_Render(hOut, buf, screen_rows, screen_cols);
        }

        INPUT_RECORD ir;
        DWORD read_count = 0;
        if (!ReadConsoleInputA(hIn, &ir, 1, &read_count) || !read_count) break;

        if (ir.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
                screen_rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
                screen_cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
                if (screen_rows < 10) screen_rows = 10;
                if (screen_cols < 40) screen_cols = 40;
                fputs("\x1b[2J\x1b[H", stdout);
            }
            continue;
        }

        if (ir.EventType == MOUSE_EVENT && !in_help) {
            MOUSE_EVENT_RECORD me = ir.Event.MouseEvent;
            if (me.dwEventFlags == MOUSE_WHEELED) {
                SHORT delta = (SHORT)HIWORD(me.dwButtonState);
                if (delta > 0) {
                    buf->top_line -= 3;
                    if (buf->top_line < 0) buf->top_line = 0;
                    if (buf->cursor_line > buf->top_line + screen_rows - 4) buf->cursor_line = buf->top_line + screen_rows - 4;
                } else {
                    buf->top_line += 3;
                    if (buf->top_line >= buf->line_count) buf->top_line = buf->line_count - 1;
                    if (buf->cursor_line < buf->top_line) buf->cursor_line = buf->top_line;
                }
            } else if (me.dwEventFlags == 0 && (me.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
                int click_line = buf->top_line + me.dwMousePosition.Y;
                int target_vcol = buf->left_col + me.dwMousePosition.X - 6;
                if (click_line >= 0 && click_line < buf->line_count && me.dwMousePosition.Y < screen_rows - 2) {
                    buf->cursor_line = click_line;
                    buf->cursor_col = Iris_VisualToByteCol(buf->lines[click_line], target_vcol);
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[click_line], buf->cursor_col);
                    buf->sel_start_line = buf->cursor_line;
                    buf->sel_start_col = buf->cursor_col;
                    buf->select_active = false;
                    mouse_dragging = true;
                }
            } else if (me.dwEventFlags == MOUSE_MOVED && mouse_dragging && (me.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
                int drag_line = buf->top_line + me.dwMousePosition.Y;
                if (drag_line < 0) drag_line = 0;
                if (drag_line >= buf->line_count) drag_line = buf->line_count - 1;
                int target_vcol = buf->left_col + me.dwMousePosition.X - 6;
                buf->cursor_line = drag_line;
                buf->cursor_col = Iris_VisualToByteCol(buf->lines[drag_line], target_vcol);
                buf->desired_col = Iris_ByteToVisualCol(buf->lines[drag_line], buf->cursor_col);
                if (buf->cursor_line != buf->sel_start_line || buf->cursor_col != buf->sel_start_col) {
                    buf->select_active = true;
                }
            } else if (me.dwEventFlags == 0 && !(me.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
                mouse_dragging = false;
            }
            continue;
        }

        if (ir.EventType == KEY_EVENT && ir.Event.KeyEvent.bKeyDown) {
            WORD vk = ir.Event.KeyEvent.wVirtualKeyCode;
            CHAR ch = ir.Event.KeyEvent.uChar.AsciiChar;
            DWORD ctrl = ir.Event.KeyEvent.dwControlKeyState;
            bool is_ctrl = (ctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
            bool is_alt = (ctrl & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;

            if (in_help) {
                in_help = false;
                continue;
            }

            buf->message[0] = '\0'; /* Clear message on action */

            /* Standalone Alt keybindings (no Ctrl required) */
            if (is_alt && !is_ctrl) {
                if (vk == 'W') {
                    buf->wrap = !buf->wrap;
                    CopyString(buf->message, sizeof(buf->message), buf->wrap ? "Line wrapping enabled" : "Line wrapping disabled");
                    continue;
                }
                if (vk == VK_RIGHT && g_buffer_count > 1) {
                    g_active_buffer = (g_active_buffer + 1) % g_buffer_count;
                    continue;
                }
                if (vk == VK_LEFT && g_buffer_count > 1) {
                    g_active_buffer = (g_active_buffer + g_buffer_count - 1) % g_buffer_count;
                    continue;
                }
            }

            /* Ctrl+Tab buffer cycling */
            if (is_ctrl && vk == VK_TAB && g_buffer_count > 1) {
                bool is_shift = (ctrl & SHIFT_PRESSED) != 0;
                g_active_buffer = is_shift
                    ? (g_active_buffer + g_buffer_count - 1) % g_buffer_count
                    : (g_active_buffer + 1) % g_buffer_count;
                continue;
            }

            /* Detect Ctrl combination reliably across Windows console variants */
            char ctrl_letter = 0;
            if (is_ctrl) {
                if (vk >= 'A' && vk <= 'Z') {
                    ctrl_letter = (char)tolower((unsigned char)vk);
                } else if (ch >= 1 && ch <= 26) {
                    ctrl_letter = (char)('a' + (ch - 1));
                }
            } else if (ch > 0 && ch <= 26 && ch != '\t' && ch != '\r' && ch != '\n' && ch != '\b') {
                ctrl_letter = (char)('a' + (ch - 1));
            }

            if (ctrl_letter != 0) {
                switch (ctrl_letter) {
                case 's':
                    Buffer_SaveFile(buf, NULL);
                    break;
                case 'z':
                    Buffer_SaveFile(buf, NULL);
                    running = false;
                    break;
                case 'q': {
                    int dirty = 0;
                    for (int bi = 0; bi < g_buffer_count; ++bi) {
                        if (g_buffers[bi] && g_buffers[bi]->modified) dirty++;
                    }
                    if (dirty > 0) {
                        COORD p = { 0, (SHORT)(screen_rows - 1) };
                        SetConsoleCursorPosition(hOut, p);
                        if (dirty == 1)
                            fputs("\x1b[KUnsaved changes! Press Y to discard, any other key to cancel: ", stdout);
                        else
                            printf("\x1b[K%d buffers have unsaved changes! Press Y to discard all, any other key to cancel: ", dirty);
                        fflush(stdout);
                        INPUT_RECORD qir; DWORD qrc = 0;
                        while (ReadConsoleInputA(hIn, &qir, 1, &qrc) && qrc) {
                            if (qir.EventType == KEY_EVENT && qir.Event.KeyEvent.bKeyDown) {
                                char qc = qir.Event.KeyEvent.uChar.AsciiChar;
                                if (qc == 'y' || qc == 'Y') running = false;
                                else CopyString(buf->message, sizeof(buf->message), "Quit cancelled");
                                break;
                            }
                        }
                    } else {
                        running = false;
                    }
                    break;
                }
                case 'u':
                    Buffer_Undo(buf);
                    break;
                case 'r':
                    Buffer_Redo(buf);
                    break;
                case 'f': {
                    char fbuf[128] = "";
                    if (Iris_Prompt(hIn, hOut, screen_rows - 1, "Find: ", fbuf, sizeof(fbuf), false) && fbuf[0]) {
                        Iris_Find(buf, fbuf);
                    }
                    break;
                }
                case 'h': {
                    char find_b[128] = "";
                    char rep_b[128] = "";
                    if (Iris_Prompt(hIn, hOut, screen_rows - 1, "Replace find: ", find_b, sizeof(find_b), false) && find_b[0]) {
                        if (Iris_Prompt(hIn, hOut, screen_rows - 1, "Replace with: ", rep_b, sizeof(rep_b), false)) {
                            Iris_Replace(buf, find_b, rep_b);
                        }
                    }
                    break;
                }
                case 'n':
                    if (buf->last_search[0]) Iris_Find(buf, buf->last_search);
                    else CopyString(buf->message, sizeof(buf->message), "No previous search string (use Ctrl+F)");
                    break;
                case 'l': {
                    char lbuf[32] = "";
                    if (Iris_Prompt(hIn, hOut, screen_rows - 1, "Go to line: ", lbuf, sizeof(lbuf), true) && lbuf[0]) {
                        int ln = atoi(lbuf) - 1;
                        if (ln < 0) ln = 0;
                        if (ln >= buf->line_count) ln = buf->line_count - 1;
                        buf->cursor_line = ln;
                        buf->cursor_col = 0;
                        buf->desired_col = 0;
                    }
                    break;
                }
                case 'k':
                    Iris_Cut(buf);
                    break;
                case 'y':
                    Iris_Paste(buf);
                    break;
                case 'c':
                    Iris_Copy(buf);
                    break;
                case 'g':
                    in_help = true;
                    break;
                case 'a':
                    buf->select_active = !buf->select_active;
                    if (buf->select_active) {
                        buf->sel_start_line = buf->cursor_line;
                        buf->sel_start_col = buf->cursor_col;
                        snprintf(buf->message, sizeof(buf->message), "Selection mark set at line %d", buf->cursor_line + 1);
                    } else {
                        snprintf(buf->message, sizeof(buf->message), "Selection mark cancelled");
                    }
                    break;
                case 'b':
                    goto handle_command_prompt;
                }
                continue;
            }

            if (vk == VK_ESCAPE) {
            handle_command_prompt:;
                /* Command Prompt */
                COORD cmd_pos = { 0, (SHORT)(screen_rows - 1) };
                SetConsoleCursorPosition(hOut, cmd_pos);
                printf("\x1b[KCommand: ");
                fflush(stdout);

                char cmd_buf[128] = "";
                int idx = 0;
                int hist_pos = g_cmd_history_count;
                while (1) {
                    INPUT_RECORD cir;
                    DWORD cr_count = 0;
                    if (!ReadConsoleInputA(hIn, &cir, 1, &cr_count) || !cr_count) break;
                    if (cir.EventType == KEY_EVENT && cir.Event.KeyEvent.bKeyDown) {
                        CHAR cch = cir.Event.KeyEvent.uChar.AsciiChar;
                        WORD cvk = cir.Event.KeyEvent.wVirtualKeyCode;
                        DWORD cctrl = cir.Event.KeyEvent.dwControlKeyState;
                        bool cis_ctrl = (cctrl & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;

                        if (cvk == VK_RETURN) { break; }
                        if (cvk == VK_ESCAPE || (cis_ctrl && (cvk == 'G' || cvk == 'C' || cch == 3 || cch == 7))) {
                            cmd_buf[0] = '\0';
                            break;
                        }
                        if (cvk == VK_UP && g_cmd_history_count > 0 && hist_pos > 0) {
                            hist_pos--;
                            CopyString(cmd_buf, sizeof(cmd_buf), g_cmd_history[hist_pos]);
                            idx = (int)strlen(cmd_buf);
                            SetConsoleCursorPosition(hOut, cmd_pos);
                            printf("\x1b[KCommand: %s", cmd_buf);
                            fflush(stdout);
                        } else if (cvk == VK_DOWN && hist_pos < g_cmd_history_count) {
                            hist_pos++;
                            if (hist_pos < g_cmd_history_count) CopyString(cmd_buf, sizeof(cmd_buf), g_cmd_history[hist_pos]);
                            else cmd_buf[0] = '\0';
                            idx = (int)strlen(cmd_buf);
                            SetConsoleCursorPosition(hOut, cmd_pos);
                            printf("\x1b[KCommand: %s", cmd_buf);
                            fflush(stdout);
                        } else if (cvk == VK_BACK && idx > 0) {
                            cmd_buf[--idx] = '\0';
                            printf("\b \b");
                            fflush(stdout);
                        } else if (cch >= 32 && cch < 127 && idx < (int)sizeof(cmd_buf) - 1) {
                            cmd_buf[idx++] = cch;
                            cmd_buf[idx] = '\0';
                            putchar(cch);
                            fflush(stdout);
                        }
                    }
                }
                if (cmd_buf[0]) {
                    Iris_PushCmdHistory(cmd_buf);
                    bool should_exit = false;
                    Iris_ExecuteScriptLine(buf, cmd_buf, &should_exit);
                    if (should_exit) running = false;
                }
            } else {
                switch (vk) {
                case VK_UP:
                    if (buf->cursor_line > 0) {
                        buf->cursor_line--;
                        buf->cursor_col = Iris_VisualToByteCol(buf->lines[buf->cursor_line], buf->desired_col);
                    }
                    break;
                case VK_DOWN:
                    if (buf->cursor_line < buf->line_count - 1) {
                        buf->cursor_line++;
                        buf->cursor_col = Iris_VisualToByteCol(buf->lines[buf->cursor_line], buf->desired_col);
                    }
                    break;
                case VK_LEFT:
                    if (is_ctrl) {
                        const char *ln = buf->lines[buf->cursor_line];
                        while (buf->cursor_col > 0 && isspace((unsigned char)ln[buf->cursor_col - 1])) buf->cursor_col--;
                        while (buf->cursor_col > 0 && !isspace((unsigned char)ln[buf->cursor_col - 1])) buf->cursor_col--;
                    } else if (buf->cursor_col > 0) buf->cursor_col--;
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    break;
                case VK_RIGHT:
                    if (is_ctrl) {
                        const char *ln = buf->lines[buf->cursor_line];
                        int llen = (int)strlen(ln);
                        while (buf->cursor_col < llen && !isspace((unsigned char)ln[buf->cursor_col])) buf->cursor_col++;
                        while (buf->cursor_col < llen && isspace((unsigned char)ln[buf->cursor_col])) buf->cursor_col++;
                    } else if (buf->cursor_col < (int)strlen(buf->lines[buf->cursor_line])) buf->cursor_col++;
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    break;
                case VK_HOME:
                    if (is_ctrl) { buf->cursor_line = 0; buf->top_line = 0; }
                    buf->cursor_col = 0;
                    buf->left_col = 0;
                    buf->desired_col = 0;
                    break;
                case VK_END:
                    if (is_ctrl) buf->cursor_line = buf->line_count - 1;
                    buf->cursor_col = (int)strlen(buf->lines[buf->cursor_line]);
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    break;
                case VK_INSERT:
                    buf->overstrike = !buf->overstrike;
                    CopyString(buf->message, sizeof(buf->message), buf->overstrike ? "Overstrike mode" : "Insert mode");
                    break;
                case VK_F3:
                    if (buf->last_search[0]) Iris_Find(buf, buf->last_search);
                    else CopyString(buf->message, sizeof(buf->message), "No previous search string (use Ctrl+F)");
                    break;
                case VK_PRIOR: /* Page Up */
                    buf->cursor_line -= (screen_rows - 3);
                    if (buf->cursor_line < 0) buf->cursor_line = 0;
                    buf->cursor_col = Iris_VisualToByteCol(buf->lines[buf->cursor_line], buf->desired_col);
                    break;
                case VK_NEXT: /* Page Down */
                    buf->cursor_line += (screen_rows - 3);
                    if (buf->cursor_line >= buf->line_count) buf->cursor_line = buf->line_count - 1;
                    buf->cursor_col = Iris_VisualToByteCol(buf->lines[buf->cursor_line], buf->desired_col);
                    break;
                case VK_RETURN:
                    Buffer_SplitLine(buf);
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    break;
                case VK_BACK:
                    Buffer_Backspace(buf);
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    break;
                case VK_DELETE:
                    Buffer_DeleteChar(buf);
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    break;
                case VK_TAB:
                    Buffer_InsertChar(buf, '\t');
                    buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    break;
                default:
                    if (ch >= 32 && ch < 127) {
                        Buffer_InsertChar(buf, ch);
                        buf->desired_col = Iris_ByteToVisualCol(buf->lines[buf->cursor_line], buf->cursor_col);
                    }
                    break;
                }
            }
        }
    }

    /* Free any extra buffers opened during this session */
    for (int i = 1; i < g_buffer_count; ++i) {
        if (g_buffers[i]) { Buffer_Free(g_buffers[i]); free(g_buffers[i]); g_buffers[i] = NULL; }
    }
    if (g_clipboard) { free(g_clipboard); g_clipboard = NULL; }
    g_buffers[0] = NULL;
    g_buffer_count = 0;
    g_active_buffer = 0;

    /* Reset attributes, clear the alternate buffer, restore main screen & cursor */
    fputs("\x1b[0m\x1b[2J\x1b[H\x1b[?1049l\x1b[?25h", stdout);
    fflush(stdout);
    setvbuf(stdout, NULL, _IONBF, 0);
    SetConsoleMode(hIn, orig_in_mode);
    SetConsoleMode(hOut, orig_out_mode);
}

/* ----------------------------------------------------------------------------
 * WCL Command Integration
 * ---------------------------------------------------------------------------- */
typedef struct IrisCommand { struct ICommand base; } IrisCommand;

static int IrisCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    const char *filespec = (argc > 1 && argv[1][0] != '/') ? argv[1] : "MAIN.TXT";

    EditorBuffer buf;
    Buffer_Init(&buf, filespec);

    if (GetFileAttributesA(filespec) != INVALID_FILE_ATTRIBUTES) {
        Buffer_LoadFile(&buf, filespec);
    } else {
        snprintf(buf.message, sizeof(buf.message), "New buffer: %s", filespec);
    }

    if (quals->HasQualifier(quals, "READONLY")) buf.readonly = true;

    /* Execute /SCRIPT if specified */
    const char *script_file = GetQualifierValueByPrefix(quals, "SCRIPT");
    if (script_file && script_file[0]) {
        bool should_exit = false;
        Iris_ExecuteScriptFile(&buf, script_file, &should_exit);
        const char *out_file = GetQualifierValueByPrefix(quals, "OUTPUT");
        Buffer_SaveFile(&buf, (out_file && out_file[0]) ? out_file : NULL);
        Buffer_Free(&buf);
        return 0;
    }

    /* Check if interactive console is available */
    DWORD mode = 0;
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (!GetConsoleMode(hIn, &mode)) {
        /* Non-interactive pipe or batch execution */
        const char *out_file = GetQualifierValueByPrefix(quals, "OUTPUT");
        Buffer_SaveFile(&buf, (out_file && out_file[0]) ? out_file : NULL);
        printf("%%IRIS-S-BATCH, IRIS non-interactive processing complete for %s\n", buf.filename);
        Buffer_Free(&buf);
        return 0;
    }

    /* Interactive editing mode: offer .jou crash-recovery if present */
    char jpath[MAX_PATH];
    snprintf(jpath, sizeof(jpath), "%s.jou", buf.filename);
    if (!buf.readonly && GetFileAttributesA(jpath) != INVALID_FILE_ATTRIBUTES) {
        char ans[16] = "";
        printf("%%IRIS-W-JOURNAL, Recovery journal found: %s\n", jpath);
        printf("Recover unsaved changes from journal? [Y/N]: ");
        fflush(stdout);
        if (fgets(ans, sizeof(ans), stdin) && (ans[0] == 'y' || ans[0] == 'Y')) {
            char orig_name[MAX_PATH];
            CopyString(orig_name, sizeof(orig_name), buf.filename);
            if (Buffer_LoadFile(&buf, jpath)) {
                CopyString(buf.filename, sizeof(buf.filename), orig_name);
                buf.modified = true;
                buf.has_disk_mtime = false;
                snprintf(buf.message, sizeof(buf.message), "Recovered from %s (save with Ctrl+S)", jpath);
            }
        }
    }

    Iris_RunInteractive(&buf);

    const char *out_file = GetQualifierValueByPrefix(quals, "OUTPUT");
    if (out_file && out_file[0]) {
        Buffer_SaveFile(&buf, out_file);
    }

    printf("%%IRIS-S-SAVED, %d lines in %s\n", buf.line_count, buf.filename);
    Buffer_Free(&buf);
    return 0;
}

static const char* IrisCmd_GetVerb(ICommand *self) { (void)self; return "IRIS"; }
static const char* IrisCmd_GetSummary(ICommand *self) { (void)self; return "Interactive screen editor based on DEC EVE / TPU."; }
static const char* IrisCmd_GetHelp(ICommand *self) {
    (void)self;
    return "IRIS [file-spec] [/SCRIPT=file] [/OUTPUT=file] [/READONLY]\n"
           "  Interactive full-screen text editor (DEC EVE clone).\n"
           "  Navigation: Arrows, Ctrl+Left/Right (words), Home/End, Ctrl+Home/End, PageUp/Down, Mouse click/drag/wheel.\n"
           "  Editing: Enter (auto-indent), Tab, Backspace, Delete, Insert (Insert/Overstrike toggle), Alt+W (Wrap).\n"
           "  Keys: Ctrl+U/R (Undo/Redo), Ctrl+S (Save), Ctrl+F (Find), Ctrl+H (Replace), Ctrl+L (Go to Line), F3/Ctrl+N (Find Next),\n"
           "        Ctrl+A (Select), Ctrl+C/K/Y (Copy/Cut/Paste), Alt+Left/Right or Ctrl+Tab (Buffers),\n"
           "        Esc/Ctrl+B (Command:), Ctrl+Z (Save & Exit), Ctrl+Q (Quit), Ctrl+G (Help).\n"
           "  Commands: OPEN, SAVE, RENAME, SELECT, COPY, CUT, PASTE, FIND, REPLACE, UNDO, REDO, LINE, BUFFER, NEXT, SET, SCRIPT, EXIT.";
}

static const char* EditCmd_GetVerb(ICommand *self) { (void)self; return "EDIT"; }
static const char* EditCmd_GetSummary(ICommand *self) { (void)self; return "Invokes the IRIS / EVE text editor."; }
static const char* EditCmd_GetHelp(ICommand *self) {
    (void)self;
    return "EDIT [file-spec] [/IRIS] [/TPU] [/EVE] [/SCRIPT=file] [/READONLY]\n"
           "  Invokes the IRIS screen editor (OpenVMS EVE clone).";
}

static const ICommandVTable Iris_VTable = { { NULL, NULL }, IrisCmd_Execute, IrisCmd_GetVerb, IrisCmd_GetSummary, IrisCmd_GetHelp };
static const ICommandVTable Edit_VTable = { { NULL, NULL }, IrisCmd_Execute, EditCmd_GetVerb, EditCmd_GetSummary, EditCmd_GetHelp };

void RegisterIrisCommand(CommandRegistry *registry) {
    static IrisCommand iris = { { &Iris_VTable, 1 } };
    static IrisCommand edit = { { &Edit_VTable, 1 } };
    registry->Register(registry, (ICommand*)&iris);
    registry->Register(registry, (ICommand*)&edit);
}
