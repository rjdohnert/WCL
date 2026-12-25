/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * Daily Driver Commands Module (standalone translation unit, declarative QualifierSpec)
 *   CLIPBOARD, WHICH, PUSHD, POPD, DIRS, TEE, WATCH, PACKAGE (winget)
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "daily.h"
#include <conio.h>
#include <wincrypt.h>
#include <sddl.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "advapi32.lib")

static void Daily_AppendQuoted(char *buf, size_t cap, const char *arg) {
    if (!buf || !arg || !arg[0]) return;
    if (buf[0]) AppendString(buf, cap, " ");
    AppendWindowsArgument(buf, cap, arg);
}

/* ----------------------------------------------------------------------------
 * 1. CLIPBOARD (GET | SET [text] | CLEAR)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kClipboardQualifiers[] = {
    { "LOG", QFLAG_NEGATABLE }
};

typedef struct ClipboardCommand { ICommand base; } ClipboardCommand;

static int ClipboardCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    const char *act = (argc >= 2) ? argv[1] : "GET";
    bool log = quals->HasQualifier(quals, "LOG");

    if (MatchesPrefix(act, "GET")) {
        if (!OpenClipboard(NULL)) {
            ctx->PrintStatus(ctx, 'E', "CLIPOPEN", "Unable to open Windows clipboard");
            return 1;
        }
        HANDLE hData = GetClipboardData(CF_TEXT);
        if (hData) {
            const char *txt = (const char*)GlobalLock(hData);
            if (txt) {
                fputs(txt, stdout);
                size_t len = strlen(txt);
                if (len == 0 || txt[len - 1] != '\n') fputc('\n', stdout);
                GlobalUnlock(hData);
            }
        }
        CloseClipboard();
        return 0;
    }

    if (MatchesPrefix(act, "CLEAR")) {
        if (!OpenClipboard(NULL)) {
            ctx->PrintStatus(ctx, 'E', "CLIPOPEN", "Unable to open Windows clipboard");
            return 1;
        }
        if (!EmptyClipboard()) {
            DWORD err = GetLastError();
            CloseClipboard();
            char msg[128];
            snprintf(msg, sizeof(msg), "Unable to clear Windows clipboard (error %lu)", (unsigned long)err);
            ctx->PrintStatus(ctx, 'E', "CLIPFAIL", msg);
            return 1;
        }
        CloseClipboard();
        if (log) printf("%%CLIPBOARD-S-CLEARED, Clipboard cleared\n");
        return 0;
    }

    if (MatchesPrefix(act, "SET")) {
        char *data = NULL;
        size_t len = 0;
        if (argc >= 3) {
            char buf[WCL_MAX_INPUT];
            buf[0] = '\0';
            for (int i = 2; i < argc; ++i) {
                if (buf[0]) AppendString(buf, sizeof(buf), " ");
                AppendString(buf, sizeof(buf), argv[i]);
            }
            len = strlen(buf);
            data = _strdup(buf);
        } else {
            size_t cap = 4096;
            data = (char*)malloc(cap);
            if (!data) {
                ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory reading clipboard input");
                return 1;
            }
            data[0] = '\0';
            char line[1024];
            while (fgets(line, sizeof(line), stdin)) {
                size_t l = strlen(line);
                if (len + l + 1 > cap) {
                    size_t ncap = cap * 2 + l + 1;
                    char *nd = (char*)realloc(data, ncap);
                    if (!nd) { free(data); ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory"); return 1; }
                    data = nd;
                    cap = ncap;
                }
                memcpy(data + len, line, l);
                len += l;
                data[len] = '\0';
            }
            while (len > 0 && (data[len - 1] == '\r' || data[len - 1] == '\n')) data[--len] = '\0';
        }
        if (!data) return 1;

        if (!OpenClipboard(NULL)) {
            free(data);
            ctx->PrintStatus(ctx, 'E', "CLIPOPEN", "Unable to open Windows clipboard");
            return 1;
        }
        if (!EmptyClipboard()) {
            DWORD err = GetLastError();
            CloseClipboard();
            free(data);
            char msg[128];
            snprintf(msg, sizeof(msg), "Unable to clear Windows clipboard (error %lu)", (unsigned long)err);
            ctx->PrintStatus(ctx, 'E', "CLIPFAIL", msg);
            return 1;
        }
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, len + 1);
        if (!hMem) {
            CloseClipboard();
            free(data);
            ctx->PrintStatus(ctx, 'E', "NOMEM", "Unable to allocate clipboard memory");
            return 1;
        }
        char *dst = (char*)GlobalLock(hMem);
        if (!dst) {
            GlobalFree(hMem);
            CloseClipboard();
            free(data);
            ctx->PrintStatus(ctx, 'E', "CLIPFAIL", "Unable to lock clipboard memory");
            return 1;
        }
        memcpy(dst, data, len + 1);
        GlobalUnlock(hMem);
        if (!SetClipboardData(CF_TEXT, hMem)) {
            DWORD err = GetLastError();
            GlobalFree(hMem);
            CloseClipboard();
            free(data);
            char msg[128];
            snprintf(msg, sizeof(msg), "Unable to write Windows clipboard (error %lu)", (unsigned long)err);
            ctx->PrintStatus(ctx, 'E', "CLIPFAIL", msg);
            return 1;
        }
        CloseClipboard();
        free(data);
        if (log) printf("%%CLIPBOARD-S-SET, Copied %zu byte(s) to clipboard\n", len);
        return 0;
    }

    ctx->PrintStatus(ctx, 'E', "IVSUBVERB", "Usage: CLIPBOARD [GET | SET [text] | CLEAR] [/LOG]");
    return 1;
}

static const char* ClipboardCmd_GetVerb(ICommand *self) { (void)self; return "CLIPBOARD"; }
static const char* ClipboardCmd_GetSummary(ICommand *self) { (void)self; return "Reads, writes, or clears the Windows clipboard."; }
static const char* ClipboardCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CLIPBOARD [GET | SET [text] | CLEAR] [/LOG]\n"
           "  GET    Prints clipboard text (default).\n"
           "  SET    Sets clipboard text from argument or piped stdin.\n"
           "  CLEAR  Empties the clipboard.";
}
static const ICommandVTable Clipboard_VTable = {
    { NULL, NULL }, ClipboardCmd_Execute, ClipboardCmd_GetVerb,
    ClipboardCmd_GetSummary, ClipboardCmd_GetHelp,
    kClipboardQualifiers, sizeof(kClipboardQualifiers) / sizeof(kClipboardQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 2. WHICH (resolve built-in, module verb, symbol alias, or PATH/PATHEXT)
 * ---------------------------------------------------------------------------- */
typedef struct WhichCommand { ICommand base; } WhichCommand;

static int WhichCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: WHICH <command>");
        return 1;
    }
    const char *name = argv[1];
    CommandRegistry *reg = (CommandRegistry*)ctx->registry;
    bool ambig = false;
    ICommand *cmd = reg ? reg->Resolve(reg, name, &ambig) : NULL;
    if (cmd) {
        printf("%s: WCL built-in/module command (%s)\n", name, cmd->vptr->GetVerb(cmd));
        return 0;
    }
    if (ambig) {
        printf("%s: ambiguous WCL command prefix\n", name);
        return 1;
    }
    const char *sym = GetSymbol(ctx, name);
    if (sym && sym[0]) {
        printf("%s: symbol alias -> %s\n", name, sym);
        return 0;
    }
    char resolved[MAX_PATH];
    if (strchr(name, '.')) {
        if (SearchPathA(NULL, name, NULL, sizeof(resolved), resolved, NULL) > 0) {
            printf("%s\n", resolved);
            return 0;
        }
    } else {
        char pathext[512] = ".COM;.EXE;.BAT;.CMD;.PS1";
        GetEnvironmentVariableA("PATHEXT", pathext, sizeof(pathext));
        char *sctx = NULL;
        for (char *ext = strtok_s(pathext, ";", &sctx); ext; ext = strtok_s(NULL, ";", &sctx)) {
            if (!ext[0]) continue;
            if (SearchPathA(NULL, name, ext, sizeof(resolved), resolved, NULL) > 0) {
                printf("%s\n", resolved);
                return 0;
            }
        }
        if (SearchPathA(NULL, name, ".wcl", sizeof(resolved), resolved, NULL) > 0) {
            printf("%s (WCL script)\n", resolved);
            return 0;
        }
        if (SearchPathA(NULL, name, ".ps1", sizeof(resolved), resolved, NULL) > 0) {
            printf("%s\n", resolved);
            return 0;
        }
    }
    ctx->PrintStatus(ctx, 'E', "NOTFOUND", "Command not found as built-in, alias, or executable on PATH");
    return 1;
}

static const char* WhichCmd_GetVerb(ICommand *self) { (void)self; return "WHICH"; }
static const char* WhichCmd_GetSummary(ICommand *self) { (void)self; return "Shows how a command resolves (built-in, module, alias, or PATH)."; }
static const char* WhichCmd_GetHelp(ICommand *self) {
    (void)self;
    return "WHICH <command>\n  Identifies whether <command> is a WCL built-in/module, symbol alias, or PATH/PATHEXT file.\n  Aliases: WHERE, WHENCE.";
}
static const ICommandVTable Which_VTable = {
    { NULL, NULL }, WhichCmd_Execute, WhichCmd_GetVerb,
    WhichCmd_GetSummary, WhichCmd_GetHelp, NULL, 0
};

static const char* WhereCmd_GetVerb(ICommand *self) { (void)self; return "WHERE"; }
static const char* WhereCmd_GetSummary(ICommand *self) { (void)self; return "Alias for WHICH: shows how a command resolves."; }
static const ICommandVTable Where_VTable = {
    { NULL, NULL }, WhichCmd_Execute, WhereCmd_GetVerb,
    WhereCmd_GetSummary, WhichCmd_GetHelp, NULL, 0
};

static const char* WhenceCmd_GetVerb(ICommand *self) { (void)self; return "WHENCE"; }
static const char* WhenceCmd_GetSummary(ICommand *self) { (void)self; return "Alias for WHICH: shows how a command resolves."; }
static const ICommandVTable Whence_VTable = {
    { NULL, NULL }, WhichCmd_Execute, WhenceCmd_GetVerb,
    WhenceCmd_GetSummary, WhichCmd_GetHelp, NULL, 0
};

/* ----------------------------------------------------------------------------
 * 3. Directory Stack: PUSHD / POPD / DIRS
 * ---------------------------------------------------------------------------- */
#define WCL_DIR_STACK_MAX 32
static char g_dir_stack[WCL_DIR_STACK_MAX][MAX_PATH];
static int g_dir_stack_count = 0;

typedef struct PushdCommand { ICommand base; } PushdCommand;
typedef struct PopdCommand  { ICommand base; } PopdCommand;
typedef struct DirsCommand  { ICommand base; } DirsCommand;

static int PushdCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    char cwd[MAX_PATH];
    if (!GetCurrentDirectoryA(sizeof(cwd), cwd)) {
        ctx->PrintStatus(ctx, 'E', "CWDFAIL", "Unable to query current directory");
        return 1;
    }
    if (argc < 2) {
        if (g_dir_stack_count == 0) {
            ctx->PrintStatus(ctx, 'E', "STACKEMPTY", "Directory stack is empty");
            return 1;
        }
        char prev[MAX_PATH];
        CopyString(prev, sizeof(prev), g_dir_stack[g_dir_stack_count - 1]);
        if (!SetCurrentDirectoryA(prev)) {
            ctx->PrintStatus(ctx, 'E', "SETDEF", "Unable to switch to stacked directory");
            return 1;
        }
        CopyString(g_dir_stack[g_dir_stack_count - 1], sizeof(g_dir_stack[0]), cwd);
        printf("%s\n", prev);
        return 0;
    }
    char target[MAX_PATH];
    if (!ResolveFileSpecification(ctx, argv[1], false, target, sizeof(target))) {
        CopyString(target, sizeof(target), argv[1]);
    }
    if (g_dir_stack_count >= WCL_DIR_STACK_MAX) {
        ctx->PrintStatus(ctx, 'E', "STACKFULL", "Directory stack is full");
        return 1;
    }
    if (!SetCurrentDirectoryA(target)) {
        ctx->PrintStatus(ctx, 'E', "SETDEF", "Unable to change to specified directory");
        return 1;
    }
    CopyString(g_dir_stack[g_dir_stack_count++], sizeof(g_dir_stack[0]), cwd);
    char now[MAX_PATH];
    if (GetCurrentDirectoryA(sizeof(now), now)) printf("%s\n", now);
    return 0;
}

static const char* PushdCmd_GetVerb(ICommand *self) { (void)self; return "PUSHD"; }
static const char* PushdCmd_GetSummary(ICommand *self) { (void)self; return "Pushes current directory onto stack and changes directory."; }
static const char* PushdCmd_GetHelp(ICommand *self) { (void)self; return "PUSHD [directory]\n  Saves current directory on stack and switches to [directory] (swaps top two if omitted)."; }
static const ICommandVTable Pushd_VTable = {
    { NULL, NULL }, PushdCmd_Execute, PushdCmd_GetVerb,
    PushdCmd_GetSummary, PushdCmd_GetHelp, NULL, 0
};

static int PopdCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)argc; (void)argv; (void)quals;
    if (g_dir_stack_count == 0) {
        ctx->PrintStatus(ctx, 'E', "STACKEMPTY", "Directory stack is empty");
        return 1;
    }
    const char *prev = g_dir_stack[--g_dir_stack_count];
    if (!SetCurrentDirectoryA(prev)) {
        ctx->PrintStatus(ctx, 'E', "SETDEF", "Unable to restore stacked directory");
        return 1;
    }
    printf("%s\n", prev);
    return 0;
}

static const char* PopdCmd_GetVerb(ICommand *self) { (void)self; return "POPD"; }
static const char* PopdCmd_GetSummary(ICommand *self) { (void)self; return "Pops the top directory from the stack and switches to it."; }
static const char* PopdCmd_GetHelp(ICommand *self) { (void)self; return "POPD\n  Returns to the directory saved by the most recent PUSHD."; }
static const ICommandVTable Popd_VTable = {
    { NULL, NULL }, PopdCmd_Execute, PopdCmd_GetVerb,
    PopdCmd_GetSummary, PopdCmd_GetHelp, NULL, 0
};

static const QualifierSpec kDirsQualifiers[] = {
    { "CLEAR", QFLAG_NONE }
};

static int DirsCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv;
    if (quals->HasQualifier(quals, "CLEAR")) {
        g_dir_stack_count = 0;
        printf("%%STACK-S-CLEARED, Directory stack cleared\n");
        return 0;
    }
    char cwd[MAX_PATH];
    if (GetCurrentDirectoryA(sizeof(cwd), cwd)) printf("  0: %s\n", cwd);
    for (int i = g_dir_stack_count - 1, idx = 1; i >= 0; --i, ++idx) {
        printf("  %d: %s\n", idx, g_dir_stack[i]);
    }
    return 0;
}

static const char* DirsCmd_GetVerb(ICommand *self) { (void)self; return "STACK"; }
static const char* DirsCmd_GetSummary(ICommand *self) { (void)self; return "Displays or clears the PUSHD/POPD directory stack."; }
static const char* DirsCmd_GetHelp(ICommand *self) { (void)self; return "STACK [/CLEAR]\n  Lists the current directory followed by stacked directories."; }
static const ICommandVTable Dirs_VTable = {
    { NULL, NULL }, DirsCmd_Execute, DirsCmd_GetVerb,
    DirsCmd_GetSummary, DirsCmd_GetHelp,
    kDirsQualifiers, sizeof(kDirsQualifiers) / sizeof(kDirsQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 4. TEE (mirror stdin to stdout AND a file)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kTeeQualifiers[] = {
    { "APPEND", QFLAG_NONE }
};

typedef struct TeeCommand { ICommand base; } TeeCommand;

static int TeeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: TEE <file> [/APPEND]");
        return 1;
    }
    char path[MAX_PATH];
    CopyString(path, sizeof(path), argv[1]);
    bool append = quals->HasQualifier(quals, "APPEND");
    FILE *f = NULL;
    if (fopen_s(&f, path, append ? "a" : "w") != 0 || !f) {
        ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open TEE output file");
        return 1;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
        fwrite(buf, 1, n, stdout);
        fwrite(buf, 1, n, f);
        fflush(stdout);
    }
    fclose(f);
    return 0;
}

static const char* TeeCmd_GetVerb(ICommand *self) { (void)self; return "TEE"; }
static const char* TeeCmd_GetSummary(ICommand *self) { (void)self; return "Copies stdin to both stdout and a file."; }
static const char* TeeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "TEE <file> [/APPEND]\n  Streams stdin to stdout and saves a copy to <file> (use /APPEND to append).";
}
static const ICommandVTable Tee_VTable = {
    { NULL, NULL }, TeeCmd_Execute, TeeCmd_GetVerb,
    TeeCmd_GetSummary, TeeCmd_GetHelp,
    kTeeQualifiers, sizeof(kTeeQualifiers) / sizeof(kTeeQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 5. WATCH (repeat a command with flicker-free VT refresh)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kWatchQualifiers[] = {
    { "INTERVAL", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "COUNT",    QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL }
};

typedef struct WatchCommand { ICommand base; } WatchCommand;

static int WatchCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: WATCH \"command\" [/INTERVAL=secs] [/COUNT=n]");
        return 1;
    }
    int interval = 2;
    if (quals->HasQualifier(quals, "INTERVAL")) {
        int v = atoi(quals->GetQualifierValue(quals, "INTERVAL"));
        if (v >= 1 && v <= 3600) interval = v;
    }
    int count = 0; /* 0 = infinite */
    if (quals->HasQualifier(quals, "COUNT")) {
        int v = atoi(quals->GetQualifierValue(quals, "COUNT"));
        if (v >= 1) count = v;
    }

    char cmd[WCL_MAX_INPUT];
    cmd[0] = '\0';
    for (int i = 1; i < argc; ++i) {
        if (cmd[0]) AppendString(cmd, sizeof(cmd), " ");
        AppendString(cmd, sizeof(cmd), argv[i]);
    }

    bool interactive = (_isatty(_fileno(stdout)) != 0);
    if (interactive) fputs("\x1b[?25l\x1b[2J\x1b[H", stdout);

    int iter = 0;
    int last_rc = 0;
    CommandRegistry *reg = (CommandRegistry*)ctx->registry;
    while (ctx->running && (count == 0 || iter < count)) {
        if (interactive) fputs("\x1b[H", stdout);
        SYSTEMTIME st;
        GetLocalTime(&st);
        printf("Every %ds: %s    [%02d:%02d:%02d]\n\n",
            interval, cmd, st.wHour, st.wMinute, st.wSecond);
        last_rc = ExecuteCommandLine(ctx, reg, cmd, false);
        if (interactive) fputs("\x1b[J", stdout);
        fflush(stdout);
        iter++;
        if (count > 0 && iter >= count) break;
        bool quit = false;
        for (int s = 0; s < interval * 10; ++s) {
            if (_kbhit()) {
                int ch = _getch();
                if (ch == 'q' || ch == 'Q' || ch == 27 || ch == 3) { quit = true; break; }
            }
            Sleep(100);
        }
        if (quit) break;
    }
    if (interactive) { fputs("\x1b[?25h", stdout); fflush(stdout); }
    return last_rc;
}

static const char* WatchCmd_GetVerb(ICommand *self) { (void)self; return "WATCH"; }
static const char* WatchCmd_GetSummary(ICommand *self) { (void)self; return "Repeats a command periodically with live VT refresh."; }
static const char* WatchCmd_GetHelp(ICommand *self) {
    (void)self;
    return "WATCH \"command\" [/INTERVAL=secs] [/COUNT=n]\n"
           "  Re-runs <command> every N seconds (default 2). Press Q, ESC, or Ctrl+C to quit.";
}
static const ICommandVTable Watch_VTable = {
    { NULL, NULL }, WatchCmd_Execute, WatchCmd_GetVerb,
    WatchCmd_GetSummary, WatchCmd_GetHelp,
    kWatchQualifiers, sizeof(kWatchQualifiers) / sizeof(kWatchQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 6. PACKAGE (winget.exe DCL wrapper)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kPackageQualifiers[] = {
    { "EXACT",   QFLAG_NONE },
    { "SOURCE",  QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "CONFIRM", QFLAG_NONE },
    { "DRYRUN",  QFLAG_NONE },
    { "LOG",     QFLAG_NEGATABLE }
};

typedef struct PackageCommand { ICommand base; } PackageCommand;

static int PackageCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: PACKAGE LIST|SEARCH|INSTALL|UPGRADE|REMOVE [args...] [/EXACT] [/SOURCE=] [/CONFIRM] [/DRYRUN] [/LOG]");
        return 1;
    }
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    char winget[MAX_PATH];
    if (SearchPathA(NULL, "winget.exe", NULL, sizeof(winget), winget, NULL) == 0) {
        if (!dryrun) {
            ctx->PrintStatus(ctx, 'E', "NOTOOL", "winget.exe was not found on PATH");
            return 1;
        }
        CopyString(winget, sizeof(winget), "winget.exe");
    }

    const char *act = argv[1];
    char cmd[WCL_MAX_INPUT];
    cmd[0] = '\0';
    Daily_AppendQuoted(cmd, sizeof(cmd), winget);
    bool mutating = false;

    if (MatchesPrefix(act, "LIST")) {
        AppendString(cmd, sizeof(cmd), " list");
    } else if (MatchesPrefix(act, "SEARCH")) {
        AppendString(cmd, sizeof(cmd), " search");
    } else if (MatchesPrefix(act, "INSTALL")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " install");
    } else if (MatchesPrefix(act, "UPGRADE")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " upgrade");
    } else if (MatchesPrefix(act, "REMOVE") || MatchesPrefix(act, "UNINSTALL")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " uninstall");
    } else {
        Daily_AppendQuoted(cmd, sizeof(cmd), act);
    }

    for (int i = 2; i < argc; ++i) Daily_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    if (quals->HasQualifier(quals, "EXACT")) AppendString(cmd, sizeof(cmd), " --exact");
    if (quals->HasQualifier(quals, "SOURCE")) {
        AppendString(cmd, sizeof(cmd), " --source");
        Daily_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "SOURCE"));
    }

    if (dryrun) {
        char msg[WCL_MAX_INPUT];
        snprintf(msg, sizeof(msg), "PACKAGE -> %s", cmd);
        ReportDryRun(ctx, "execute", msg);
        return 0;
    }
    if (mutating && quals->HasQualifier(quals, "CONFIRM")) {
        int confirmed = ConfirmMutation(ctx, "PACKAGE", argc >= 3 ? argv[2] : act);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }
    if (ctx->verify_image || quals->HasQualifier(quals, "LOG")) {
        printf("  %s\n", cmd);
    }
    return LaunchExternalApplication(ctx, cmd);
}

static const char* PackageCmd_GetVerb(ICommand *self) { (void)self; return "PACKAGE"; }
static const char* PackageCmd_GetSummary(ICommand *self) { (void)self; return "Manages Windows packages via winget.exe."; }
static const char* PackageCmd_GetHelp(ICommand *self) {
    (void)self;
    return "PACKAGE LIST|SEARCH|INSTALL|UPGRADE|REMOVE [args...] [/EXACT] [/SOURCE=src]\n"
           "        [/CONFIRM] [/DRYRUN] [/LOG]\n"
           "  DCL wrapper for Microsoft Windows Package Manager (winget.exe).";
}
static const ICommandVTable Package_VTable = {
    { NULL, NULL }, PackageCmd_Execute, PackageCmd_GetVerb,
    PackageCmd_GetSummary, PackageCmd_GetHelp,
    kPackageQualifiers, sizeof(kPackageQualifiers) / sizeof(kPackageQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 7. CLEAR / CLS (instant terminal screen clear)
 * ---------------------------------------------------------------------------- */
typedef struct ClearCommand { ICommand base; } ClearCommand;
typedef struct ClsCommand   { ICommand base; } ClsCommand;

static int ClearCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv; (void)quals;
    fputs("\x1b[2J\x1b[H", stdout);
    fflush(stdout);
    return 0;
}
static const char* ClearCmd_GetVerb(ICommand *self) { (void)self; return "CLEAR"; }
static const char* ClsCmd_GetVerb(ICommand *self)   { (void)self; return "CLS"; }
static const char* ClearCmd_GetSummary(ICommand *self) { (void)self; return "Clears the terminal screen."; }
static const char* ClearCmd_GetHelp(ICommand *self) { (void)self; return "CLEAR | CLS\n  Clears the terminal screen and moves the cursor to home."; }
static const ICommandVTable Clear_VTable = { { NULL, NULL }, ClearCmd_Execute, ClearCmd_GetVerb, ClearCmd_GetSummary, ClearCmd_GetHelp, NULL, 0 };
static const ICommandVTable Cls_VTable   = { { NULL, NULL }, ClearCmd_Execute, ClsCmd_GetVerb,   ClearCmd_GetSummary, ClearCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 8. BENCH (high-resolution command timer via QueryPerformanceCounter)
 * ---------------------------------------------------------------------------- */
typedef struct BenchCommand { ICommand base; } BenchCommand;

static int BenchCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: BENCH \"command\"");
        return 1;
    }
    char cmd[WCL_MAX_INPUT];
    cmd[0] = '\0';
    for (int i = 1; i < argc; ++i) {
        if (cmd[0]) AppendString(cmd, sizeof(cmd), " ");
        AppendString(cmd, sizeof(cmd), argv[i]);
    }
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    int rc = ExecuteCommandLine(ctx, (CommandRegistry*)ctx->registry, cmd, false);
    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
    printf("%%BENCH-I-ELAPSED, %.2f ms (%.4f s), status=%d\n", ms, ms / 1000.0, rc);
    return rc;
}
static const char* BenchCmd_GetVerb(ICommand *self) { (void)self; return "BENCH"; }
static const char* BenchCmd_GetSummary(ICommand *self) { (void)self; return "Measures elapsed execution time of a command."; }
static const char* BenchCmd_GetHelp(ICommand *self) { (void)self; return "BENCH \"command\"\n  Executes <command> and reports elapsed milliseconds and exit status."; }
static const ICommandVTable Bench_VTable = { { NULL, NULL }, BenchCmd_Execute, BenchCmd_GetVerb, BenchCmd_GetSummary, BenchCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 9. TREE (compact directory tree with /DEPTH=n and /SIZE)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kTreeQualifiers[] = {
    { "DEPTH", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "SIZE",  QFLAG_NONE }
};
typedef struct TreeCommand { ICommand base; } TreeCommand;

typedef struct TreeEntry {
    char name[MAX_PATH];
    bool is_dir;
    bool is_reparse;
    unsigned long long size;
} TreeEntry;

static void Tree_Walk(const char *dir, const char *prefix, int depth, int max_depth, bool show_size) {
    if (depth >= 128) return;
    if (max_depth > 0 && depth >= max_depth) return;

    char pattern[MAX_PATH];
    int plen = snprintf(pattern, sizeof(pattern), "%s\\*", dir);
    if (plen < 0 || (size_t)plen >= sizeof(pattern)) return;

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    size_t count = 0;
    size_t capacity = 32;
    TreeEntry *entries = (TreeEntry *)malloc(capacity * sizeof(TreeEntry));
    if (!entries) {
        FindClose(h);
        return;
    }

    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (count >= capacity) {
            if (capacity >= 16384) break;
            size_t new_cap = capacity * 2;
            TreeEntry *grown = (TreeEntry *)realloc(entries, new_cap * sizeof(TreeEntry));
            if (!grown) break;
            entries = grown;
            capacity = new_cap;
        }
        CopyString(entries[count].name, sizeof(entries[count].name), fd.cFileName);
        entries[count].is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        entries[count].is_reparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        entries[count].size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        count++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);

    for (size_t i = 0; i < count; ++i) {
        bool last = (i == count - 1);
        printf("%s%s%s", prefix, last ? "`-- " : "|-- ", entries[i].name);
        if (show_size && !entries[i].is_dir) printf(" (%llu B)", entries[i].size);
        if (entries[i].is_dir) {
            putchar('\\');
            if (entries[i].is_reparse) fputs(" [link]", stdout);
        }
        putchar('\n');
        if (entries[i].is_dir && !entries[i].is_reparse) {
            char sub[MAX_PATH];
            int slen = snprintf(sub, sizeof(sub), "%s\\%s", dir, entries[i].name);
            if (slen > 0 && (size_t)slen < sizeof(sub)) {
                size_t pfx_len = strlen(prefix);
                char *next_prefix = (char *)malloc(pfx_len + 5);
                if (next_prefix) {
                    memcpy(next_prefix, prefix, pfx_len);
                    memcpy(next_prefix + pfx_len, last ? "    " : "|   ", 5);
                    Tree_Walk(sub, next_prefix, depth + 1, max_depth, show_size);
                    free(next_prefix);
                }
            }
        }
    }
    free(entries);
}

static int TreeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    char root[MAX_PATH];
    if (argc >= 2) {
        if (!ResolveFileSpecification(ctx, argv[1], false, root, sizeof(root))) CopyString(root, sizeof(root), argv[1]);
    } else {
        GetCurrentDirectoryA(sizeof(root), root);
    }
    size_t rlen = strlen(root);
    while (rlen > 3 && (root[rlen - 1] == '\\' || root[rlen - 1] == '/')) root[--rlen] = '\0';
    int max_depth = 0;
    if (quals->HasQualifier(quals, "DEPTH")) {
        max_depth = atoi(quals->GetQualifierValue(quals, "DEPTH"));
        if (max_depth < 1) max_depth = 1;
    }
    bool show_size = quals->HasQualifier(quals, "SIZE");
    printf("%s\n", root);
    Tree_Walk(root, "", 0, max_depth, show_size);
    return 0;
}
static const char* TreeCmd_GetVerb(ICommand *self) { (void)self; return "TREE"; }
static const char* TreeCmd_GetSummary(ICommand *self) { (void)self; return "Displays a directory tree with optional depth and sizes."; }
static const char* TreeCmd_GetHelp(ICommand *self) { (void)self; return "TREE [dir] [/DEPTH=n] [/SIZE]\n  Displays an ASCII directory tree starting at [dir] (default: current directory)."; }
static const ICommandVTable Tree_VTable = {
    { NULL, NULL }, TreeCmd_Execute, TreeCmd_GetVerb, TreeCmd_GetSummary, TreeCmd_GetHelp,
    kTreeQualifiers, sizeof(kTreeQualifiers) / sizeof(kTreeQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 10. PORT (native GetExtendedTcpTable listener lookup + optional /KILL)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kPortQualifiers[] = {
    { "KILL",    QFLAG_NONE },
    { "CONFIRM", QFLAG_NONE },
    { "DRYRUN",  QFLAG_NONE }
};
typedef struct PortCommand { ICommand base; } PortCommand;

static int PortCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    int filter_port = 0;
    if (argc >= 2 && _stricmp(argv[1], "LIST") != 0) {
        filter_port = atoi(argv[1]);
        if (filter_port <= 0 || filter_port > 65535) {
            ctx->PrintStatus(ctx, 'E', "IVARG", "Usage: PORT [LIST | <1..65535>] [/KILL] [/CONFIRM] [/DRYRUN]");
            return 1;
        }
    }
    bool want_kill = quals->HasQualifier(quals, "KILL");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");

    DWORD size = 0;
    GetExtendedTcpTable(NULL, &size, TRUE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    if (!size) { printf("No listening TCP ports found.\n"); return 0; }
    MIB_TCPTABLE_OWNER_PID *table = (MIB_TCPTABLE_OWNER_PID*)malloc(size);
    if (!table) { ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory"); return 1; }
    DWORD rc = GetExtendedTcpTable(table, &size, TRUE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    if (rc != NO_ERROR) {
        free(table);
        ctx->PrintStatus(ctx, 'E', "NETFAIL", "Unable to query TCP table");
        return 1;
    }

    int matches = 0;
    printf("  %-6s  %-16s  %-8s\n", "Port", "Address", "PID");
    printf("  %-6s  %-16s  %-8s\n", "------", "----------------", "--------");
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        DWORD port = ntohs((u_short)table->table[i].dwLocalPort);
        if (filter_port && (int)port != filter_port) continue;
        DWORD addr = table->table[i].dwLocalAddr;
        DWORD pid = table->table[i].dwOwningPid;
        char ip[32];
        snprintf(ip, sizeof(ip), "%lu.%lu.%lu.%lu",
            (unsigned long)(addr & 0xFF), (unsigned long)((addr >> 8) & 0xFF),
            (unsigned long)((addr >> 16) & 0xFF), (unsigned long)((addr >> 24) & 0xFF));
        printf("  %-6lu  %-16s  %-8lu\n", (unsigned long)port, ip, (unsigned long)pid);
        matches++;
        if (want_kill && filter_port && pid > 4) {
            char pid_s[32]; snprintf(pid_s, sizeof(pid_s), "PID %lu", (unsigned long)pid);
            if (dryrun) { ReportDryRun(ctx, "terminate port owner", pid_s); continue; }
            if (confirm) {
                int confirmed = ConfirmMutation(ctx, "Terminate process owning port", pid_s);
                if (confirmed < 0) { free(table); return 1; }
                if (confirmed == 0) continue;
            }
            HANDLE hp = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
            if (hp) {
                BOOL ok = TerminateProcess(hp, 1);
                CloseHandle(hp);
                if (ok) {
                    printf("%%PORT-S-KILLED, Terminated PID %lu owning port %d\n", (unsigned long)pid, filter_port);
                } else {
                    printf("%%PORT-E-KILLFAIL, Failed to terminate PID %lu owning port %d (error %lu)\n",
                        (unsigned long)pid, filter_port, (unsigned long)GetLastError());
                }
            }
        }
    }
    free(table);
    DWORD size6 = 0;
    GetExtendedTcpTable(NULL, &size6, TRUE, AF_INET6, TCP_TABLE_OWNER_PID_LISTENER, 0);
    if (size6 > 0) {
        MIB_TCP6TABLE_OWNER_PID *table6 = (MIB_TCP6TABLE_OWNER_PID*)malloc(size6);
        if (table6 && GetExtendedTcpTable(table6, &size6, TRUE, AF_INET6, TCP_TABLE_OWNER_PID_LISTENER, 0) == NO_ERROR) {
            for (DWORD i = 0; i < table6->dwNumEntries; ++i) {
                DWORD port = ntohs((u_short)table6->table[i].dwLocalPort);
                if (filter_port && (int)port != filter_port) continue;
                DWORD pid = table6->table[i].dwOwningPid;
                const BYTE *b = table6->table[i].ucLocalAddr;
                bool all_zero = true, is_loopback = true;
                for (int k = 0; k < 16; ++k) {
                    if (b[k] != 0) all_zero = false;
                    if (k < 15 && b[k] != 0) is_loopback = false;
                }
                if (b[15] != 1) is_loopback = false;
                char ip6[48];
                if (all_zero) CopyString(ip6, sizeof(ip6), "[::]");
                else if (is_loopback) CopyString(ip6, sizeof(ip6), "[::1]");
                else snprintf(ip6, sizeof(ip6), "[%x%02x:%x%02x::...]", b[0], b[1], b[2], b[3]);
                printf("  %-6lu  %-16s  %-8lu\n", (unsigned long)port, ip6, (unsigned long)pid);
                matches++;
                if (want_kill && filter_port && pid > 4) {
                    char pid_s[32]; snprintf(pid_s, sizeof(pid_s), "PID %lu", (unsigned long)pid);
                    if (dryrun) { ReportDryRun(ctx, "terminate port owner", pid_s); continue; }
                    if (confirm) {
                        int confirmed = ConfirmMutation(ctx, "Terminate process owning port", pid_s);
                        if (confirmed < 0) { free(table6); return 1; }
                        if (confirmed == 0) continue;
                    }
                    HANDLE hp = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
                    if (hp) {
                        BOOL ok = TerminateProcess(hp, 1);
                        CloseHandle(hp);
                        if (ok) {
                            printf("%%PORT-S-KILLED, Terminated PID %lu owning port %d\n", (unsigned long)pid, filter_port);
                        } else {
                            printf("%%PORT-E-KILLFAIL, Failed to terminate PID %lu owning port %d (error %lu)\n",
                                (unsigned long)pid, filter_port, (unsigned long)GetLastError());
                        }
                    }
                }
            }
        }
        free(table6);
    }

    if (filter_port && matches == 0) printf("  (no listener found on port %d)\n", filter_port);
    return 0;
}
static const char* PortCmd_GetVerb(ICommand *self) { (void)self; return "PORT"; }
static const char* PortCmd_GetSummary(ICommand *self) { (void)self; return "Lists IPv4/IPv6 listening TCP ports and owning PIDs (with optional /KILL)."; }
static const char* PortCmd_GetHelp(ICommand *self) { (void)self; return "PORT [LIST | <port>] [/KILL] [/CONFIRM] [/DRYRUN]\n  Shows processes listening on IPv4 and IPv6 TCP ports via GetExtendedTcpTable."; }
static const ICommandVTable Port_VTable = {
    { NULL, NULL }, PortCmd_Execute, PortCmd_GetVerb, PortCmd_GetSummary, PortCmd_GetHelp,
    kPortQualifiers, sizeof(kPortQualifiers) / sizeof(kPortQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 11. UUID (generate a random RFC 4122 v4 UUID)
 * ---------------------------------------------------------------------------- */
typedef struct UuidCommand { ICommand base; } UuidCommand;

static int UuidCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv; (void)quals;
    BYTE bytes[16] = {0};
    HCRYPTPROV prov = 0;
    if (CryptAcquireContextA(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        CryptGenRandom(prov, sizeof(bytes), bytes);
        CryptReleaseContext(prov, 0);
    }
    bytes[6] = (BYTE)((bytes[6] & 0x0F) | 0x40);
    bytes[8] = (BYTE)((bytes[8] & 0x3F) | 0x80);
    printf("%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x\n",
        bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
        bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
    return 0;
}
static const char* UuidCmd_GetVerb(ICommand *self) { (void)self; return "UUID"; }
static const char* UuidCmd_GetSummary(ICommand *self) { (void)self; return "Generates a random UUID v4."; }
static const char* UuidCmd_GetHelp(ICommand *self) { (void)self; return "UUID\n  Prints a cryptographically random RFC 4122 version 4 UUID."; }
static const ICommandVTable Uuid_VTable = { { NULL, NULL }, UuidCmd_Execute, UuidCmd_GetVerb, UuidCmd_GetSummary, UuidCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 12. HASH (SHA256 / SHA1 / MD5 with optional /VERIFY=expected)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kHashQualifiers[] = {
    { "ALG",    QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "VERIFY", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL }
};
typedef struct HashCommand { ICommand base; } HashCommand;

static int HashCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: HASH <file> [/ALG=SHA256|SHA1|MD5] [/VERIFY=hex]");
        return 1;
    }
    const char *alg_name = quals->HasQualifier(quals, "ALG") ? quals->GetQualifierValue(quals, "ALG") : "SHA256";
    ALG_ID alg = CALG_SHA_256;
    if (_stricmp(alg_name, "SHA256") == 0) alg = CALG_SHA_256;
    else if (_stricmp(alg_name, "SHA1") == 0) alg = CALG_SHA1;
    else if (_stricmp(alg_name, "MD5") == 0) alg = CALG_MD5;
    else { ctx->PrintStatus(ctx, 'E', "IVQUAL", "Unsupported /ALG (use SHA256, SHA1, or MD5)"); return 1; }

    FILE *f = NULL;
    if (fopen_s(&f, argv[1], "rb") != 0 || !f) {
        ctx->PrintStatus(ctx, 'E', "FNF", "Unable to open file for hashing");
        return 1;
    }
    HCRYPTPROV prov = 0; HCRYPTHASH hash = 0;
    if (!CryptAcquireContextA(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) ||
        !CryptCreateHash(prov, alg, 0, 0, &hash)) {
        if (prov) CryptReleaseContext(prov, 0);
        fclose(f);
        ctx->PrintStatus(ctx, 'E', "HASHFAIL", "Unable to initialize Windows crypto hash");
        return 1;
    }
    BYTE buf[8192]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        CryptHashData(hash, buf, (DWORD)n, 0);
    }
    fclose(f);
    BYTE digest[64]; DWORD dlen = sizeof(digest);
    BOOL hash_ok = CryptGetHashParam(hash, HP_HASHVAL, digest, &dlen, 0);
    CryptDestroyHash(hash);
    CryptReleaseContext(prov, 0);
    if (!hash_ok) {
        ctx->PrintStatus(ctx, 'E', "HASHFAIL", "Failed to finalize cryptographic hash");
        return 1;
    }

    char hex[130];
    for (DWORD i = 0; i < dlen; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    hex[dlen * 2] = '\0';

    if (quals->HasQualifier(quals, "VERIFY")) {
        const char *expected = quals->GetQualifierValue(quals, "VERIFY");
        if (_stricmp(hex, expected) == 0) {
            printf("%%HASH-S-VERIFIED, %s matches %s\n", argv[1], alg_name);
            return 0;
        }
        printf("%%HASH-E-MISMATCH, Expected %s, got %s\n", expected, hex);
        return 1;
    }
    printf("%s  %s\n", hex, argv[1]);
    return 0;
}
static const char* HashCmd_GetVerb(ICommand *self) { (void)self; return "HASH"; }
static const char* HashCmd_GetSummary(ICommand *self) { (void)self; return "Computes or verifies SHA256/SHA1/MD5 file hashes."; }
static const char* HashCmd_GetHelp(ICommand *self) { (void)self; return "HASH <file> [/ALG=SHA256|SHA1|MD5] [/VERIFY=expected]\n  Computes a cryptographic digest using Windows CryptoAPI."; }
static const ICommandVTable Hash_VTable = {
    { NULL, NULL }, HashCmd_Execute, HashCmd_GetVerb, HashCmd_GetSummary, HashCmd_GetHelp,
    kHashQualifiers, sizeof(kHashQualifiers) / sizeof(kHashQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 13. WC (line, word, byte counter for file or piped stdin)
 * ---------------------------------------------------------------------------- */
typedef struct WcCommand { ICommand base; } WcCommand;

static int WcCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    FILE *f = stdin;
    bool close_f = false;
    const char *label = "";
    if (argc >= 2) {
        if (fopen_s(&f, argv[1], "rb") != 0 || !f) {
            ctx->PrintStatus(ctx, 'E', "FNF", "Unable to open file for WC");
            return 1;
        }
        close_f = true;
        label = argv[1];
    }
    unsigned long long lines = 0, words = 0, bytes = 0;
    bool in_word = false;
    char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        bytes += n;
        for (size_t i = 0; i < n; ++i) {
            unsigned char ch = (unsigned char)buf[i];
            if (ch == '\n') lines++;
            if (isspace(ch)) in_word = false;
            else if (!in_word) { in_word = true; words++; }
        }
    }
    if (close_f) fclose(f);
    if (label[0]) printf("%8llu %8llu %8llu %s\n", lines, words, bytes, label);
    else printf("%8llu %8llu %8llu\n", lines, words, bytes);
    return 0;
}
static const char* WcCmd_GetVerb(ICommand *self) { (void)self; return "WC"; }
static const char* WcCmd_GetSummary(ICommand *self) { (void)self; return "Counts lines, words, and bytes in a file or stdin."; }
static const char* WcCmd_GetHelp(ICommand *self) { (void)self; return "WC [file]\n  Prints line, word, and byte counts for [file] or piped stdin."; }
static const ICommandVTable Wc_VTable = { { NULL, NULL }, WcCmd_Execute, WcCmd_GetVerb, WcCmd_GetSummary, WcCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 14. HEAD / TAIL (standalone streaming verbs with /LINES=n and /FOLLOW)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kHeadQualifiers[] = {
    { "LINES", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL }
};
static const QualifierSpec kTailQualifiers[] = {
    { "LINES",  QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "FOLLOW", QFLAG_NONE }
};
typedef struct HeadCommand { ICommand base; } HeadCommand;
typedef struct TailCommand { ICommand base; } TailCommand;

static int HeadCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    int limit = 10;
    if (quals->HasQualifier(quals, "LINES")) {
        int v = atoi(quals->GetQualifierValue(quals, "LINES"));
        if (v > 0) limit = v;
    }
    FILE *f = stdin; bool close_f = false;
    if (argc >= 2) {
        if (fopen_s(&f, argv[1], "r") != 0 || !f) {
            ctx->PrintStatus(ctx, 'E', "FNF", "Unable to open file for HEAD");
            return 1;
        }
        close_f = true;
    }
    char line[WCL_MAX_INPUT]; int shown = 0;
    while (shown < limit && fgets(line, sizeof(line), f)) {
        fputs(line, stdout);
        shown++;
    }
    if (close_f) fclose(f);
    return 0;
}
static const char* HeadCmd_GetVerb(ICommand *self) { (void)self; return "HEAD"; }
static const char* HeadCmd_GetSummary(ICommand *self) { (void)self; return "Displays the first N lines of a file or stdin."; }
static const char* HeadCmd_GetHelp(ICommand *self) { (void)self; return "HEAD [file] [/LINES=n]\n  Prints the first N lines (default 10) of [file] or piped stdin."; }
static const ICommandVTable Head_VTable = {
    { NULL, NULL }, HeadCmd_Execute, HeadCmd_GetVerb, HeadCmd_GetSummary, HeadCmd_GetHelp,
    kHeadQualifiers, sizeof(kHeadQualifiers) / sizeof(kHeadQualifiers[0])
};

static int TailCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    int limit = 10;
    if (quals->HasQualifier(quals, "LINES")) {
        int v = atoi(quals->GetQualifierValue(quals, "LINES"));
        if (v > 0 && v <= 1000) limit = v;
    }
    bool follow = quals->HasQualifier(quals, "FOLLOW");
    FILE *f = stdin; bool close_f = false;
    if (argc >= 2) {
        if (fopen_s(&f, argv[1], "r") != 0 || !f) {
            ctx->PrintStatus(ctx, 'E', "FNF", "Unable to open file for TAIL");
            return 1;
        }
        close_f = true;
    }
    char **ring = (char**)calloc((size_t)limit, sizeof(char*));
    if (!ring) { if (close_f) fclose(f); return 1; }
    char line[WCL_MAX_INPUT];
    unsigned long total = 0;
    while (fgets(line, sizeof(line), f)) {
        int slot = (int)(total % (unsigned long)limit);
        free(ring[slot]);
        ring[slot] = _strdup(line);
        total++;
    }
    unsigned long start = (total > (unsigned long)limit) ? (total - (unsigned long)limit) : 0;
    for (unsigned long i = start; i < total; ++i) {
        char *s = ring[i % (unsigned long)limit];
        if (s) fputs(s, stdout);
    }
    fflush(stdout);
    for (int i = 0; i < limit; ++i) free(ring[i]);
    free(ring);

    if (follow && close_f) {
        while (ctx->running) {
            if (_kbhit()) {
                int ch = _getch();
                if (ch == 'q' || ch == 'Q' || ch == 27 || ch == 3) break;
            }
            clearerr(f);
            while (fgets(line, sizeof(line), f)) { fputs(line, stdout); fflush(stdout); }
            Sleep(200);
        }
    }
    if (close_f) fclose(f);
    return 0;
}
static const char* TailCmd_GetVerb(ICommand *self) { (void)self; return "TAIL"; }
static const char* TailCmd_GetSummary(ICommand *self) { (void)self; return "Displays the last N lines of a file or stdin (with optional /FOLLOW)."; }
static const char* TailCmd_GetHelp(ICommand *self) { (void)self; return "TAIL [file] [/LINES=n] [/FOLLOW]\n  Prints the last N lines (default 10). /FOLLOW streams appended lines until Q/ESC/Ctrl+C."; }
static const ICommandVTable Tail_VTable = {
    { NULL, NULL }, TailCmd_Execute, TailCmd_GetVerb, TailCmd_GetSummary, TailCmd_GetHelp,
    kTailQualifiers, sizeof(kTailQualifiers) / sizeof(kTailQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 15. ENV (Windows environment variable management)
 * ---------------------------------------------------------------------------- */
typedef struct EnvCommand { ICommand base; } EnvCommand;

static int EnvCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    const char *act = (argc >= 2) ? argv[1] : "LIST";
    if (MatchesPrefix(act, "LIST")) {
        char *block = GetEnvironmentStringsA();
        if (!block) return 1;
        for (const char *p = block; *p; p += strlen(p) + 1) {
            if (*p == '=') continue;
            printf("%s\n", p);
        }
        FreeEnvironmentStringsA(block);
        return 0;
    }
    if (MatchesPrefix(act, "GET")) {
        if (argc < 3) { ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: ENV GET <name>"); return 1; }
        char val[4096];
        DWORD len = GetEnvironmentVariableA(argv[2], val, sizeof(val));
        if (len == 0) { ctx->PrintStatus(ctx, 'E', "NOTFOUND", "Environment variable not defined"); return 1; }
        if (len >= sizeof(val)) {
            char *big = (char*)malloc(len + 1);
            if (!big) { ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory reading environment variable"); return 1; }
            DWORD len2 = GetEnvironmentVariableA(argv[2], big, len + 1);
            if (len2 == 0 || len2 > len) { free(big); ctx->PrintStatus(ctx, 'E', "ENVFAIL", "Unable to read environment variable"); return 1; }
            printf("%s\n", big);
            free(big);
            return 0;
        }
        printf("%s\n", val);
        return 0;
    }
    if (MatchesPrefix(act, "SET")) {
        if (argc < 4) { ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: ENV SET <name> <value>"); return 1; }
        if (!SetEnvironmentVariableA(argv[2], argv[3])) {
            ctx->PrintStatus(ctx, 'E', "ENVFAIL", "Unable to set environment variable");
            return 1;
        }
        return 0;
    }
    if (MatchesPrefix(act, "DELETE") || MatchesPrefix(act, "REMOVE")) {
        if (argc < 3) { ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: ENV DELETE <name>"); return 1; }
        SetEnvironmentVariableA(argv[2], NULL);
        return 0;
    }
    ctx->PrintStatus(ctx, 'E', "IVSUBVERB", "Usage: ENV [LIST | GET <k> | SET <k> <v> | DELETE <k>]");
    return 1;
}
static const char* EnvCmd_GetVerb(ICommand *self) { (void)self; return "ENV"; }
static const char* EnvCmd_GetSummary(ICommand *self) { (void)self; return "Lists, reads, sets, or deletes Windows environment variables."; }
static const char* EnvCmd_GetHelp(ICommand *self) { (void)self; return "ENV [LIST | GET <name> | SET <name> <value> | DELETE <name>]\n  Manages process-level Windows environment variables."; }
static const ICommandVTable Env_VTable = { { NULL, NULL }, EnvCmd_Execute, EnvCmd_GetVerb, EnvCmd_GetSummary, EnvCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 16. UPTIME (one-line boot time and system uptime)
 * ---------------------------------------------------------------------------- */
typedef struct UptimeCommand { ICommand base; } UptimeCommand;

static int UptimeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv; (void)quals;
    unsigned long long secs = GetTickCount64() / 1000ULL;
    unsigned long long days = secs / 86400ULL;
    unsigned long long hrs  = (secs % 86400ULL) / 3600ULL;
    unsigned long long mins = (secs % 3600ULL) / 60ULL;
    unsigned long long s    = secs % 60ULL;
    printf("System uptime: %llu day(s), %02llu:%02llu:%02llu\n", days, hrs, mins, s);
    return 0;
}
static const char* UptimeCmd_GetVerb(ICommand *self) { (void)self; return "UPTIME"; }
static const char* UptimeCmd_GetSummary(ICommand *self) { (void)self; return "Displays system uptime since last boot."; }
static const char* UptimeCmd_GetHelp(ICommand *self) { (void)self; return "UPTIME\n  Prints elapsed days and HH:MM:SS since Windows booted."; }
static const ICommandVTable Uptime_VTable = { { NULL, NULL }, UptimeCmd_Execute, UptimeCmd_GetVerb, UptimeCmd_GetSummary, UptimeCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 17. SLEEP (simple seconds delay companion to WAIT)
 * ---------------------------------------------------------------------------- */
typedef struct SleepCommand { ICommand base; } SleepCommand;

static int SleepCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) { ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: SLEEP <seconds>"); return 1; }
    double secs = atof(argv[1]);
    if (secs < 0.0 || secs > 86400.0) { ctx->PrintStatus(ctx, 'E', "IVARG", "SLEEP expects 0 to 86400 seconds"); return 1; }
    Sleep((DWORD)(secs * 1000.0));
    return 0;
}
static const char* SleepCmd_GetVerb(ICommand *self) { (void)self; return "SLEEP"; }
static const char* SleepCmd_GetSummary(ICommand *self) { (void)self; return "Pauses execution for a given number of seconds."; }
static const char* SleepCmd_GetHelp(ICommand *self) { (void)self; return "SLEEP <seconds>\n  Sleeps for the specified number of seconds (supports decimals)."; }
static const ICommandVTable Sleep_VTable = { { NULL, NULL }, SleepCmd_Execute, SleepCmd_GetVerb, SleepCmd_GetSummary, SleepCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 18. SERVICE (native Win32 SCM service control)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kServiceQualifiers[] = {
    { "CONFIRM", QFLAG_NONE },
    { "DRYRUN",  QFLAG_NONE }
};
typedef struct ServiceCommand { ICommand base; } ServiceCommand;

static int ServiceCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    const char *act = (argc >= 2) ? argv[1] : "LIST";
    const char *name = (argc >= 3) ? argv[2] : NULL;
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");

    if (MatchesPrefix(act, "LIST")) {
        SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
        if (!scm) { ctx->PrintStatus(ctx, 'E', "SCMFAIL", "Unable to open Service Control Manager"); return 1; }
        DWORD needed = 0, count = 0, resume = 0;
        EnumServicesStatusExA(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, NULL, 0, &needed, &count, &resume, NULL);
        if (needed > 0) {
            BYTE *buf = (BYTE*)malloc(needed);
            if (buf && EnumServicesStatusExA(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, buf, needed, &needed, &count, &resume, NULL)) {
                ENUM_SERVICE_STATUS_PROCESSA *svcs = (ENUM_SERVICE_STATUS_PROCESSA*)buf;
                printf("  %-28s  %-10s  %s\n", "Service", "State", "Display Name");
                printf("  %-28s  %-10s  %s\n", "----------------------------", "----------", "------------");
                for (DWORD i = 0; i < count; ++i) {
                    const char *st = (svcs[i].ServiceStatusProcess.dwCurrentState == SERVICE_RUNNING) ? "RUNNING" :
                                     (svcs[i].ServiceStatusProcess.dwCurrentState == SERVICE_STOPPED) ? "STOPPED" : "PENDING";
                    printf("  %-28.28s  %-10s  %s\n", svcs[i].lpServiceName, st, svcs[i].lpDisplayName);
                }
            }
            free(buf);
        }
        CloseServiceHandle(scm);
        return 0;
    }

    if (!name) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: SERVICE LIST | STATUS|START|STOP|RESTART <name> [/CONFIRM] [/DRYRUN]");
        return 1;
    }

    if (MatchesPrefix(act, "STATUS")) {
        SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
        if (!scm) { ctx->PrintStatus(ctx, 'E', "SCMFAIL", "Unable to open SCM"); return 1; }
        SC_HANDLE svc = OpenServiceA(scm, name, SERVICE_QUERY_STATUS);
        if (!svc) { CloseServiceHandle(scm); ctx->PrintStatus(ctx, 'E', "NOSVC", "Service not found or access denied"); return 1; }
        SERVICE_STATUS_PROCESS ssp; DWORD needed = 0;
        if (QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &needed)) {
            const char *st = (ssp.dwCurrentState == SERVICE_RUNNING) ? "RUNNING" :
                             (ssp.dwCurrentState == SERVICE_STOPPED) ? "STOPPED" : "TRANSITIONING";
            printf("%s: %s (PID %lu)\n", name, st, (unsigned long)ssp.dwProcessId);
        }
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return 0;
    }

    bool do_start = MatchesPrefix(act, "START");
    bool do_stop = MatchesPrefix(act, "STOP");
    bool do_restart = MatchesPrefix(act, "RESTART");
    if (!do_start && !do_stop && !do_restart) {
        ctx->PrintStatus(ctx, 'E', "IVSUBVERB", "Unknown SERVICE action (use LIST, STATUS, START, STOP, or RESTART)");
        return 1;
    }
    if (dryrun) { ReportDryRun(ctx, act, name); return 0; }
    if (confirm) {
        int confirmed = ConfirmMutation(ctx, "SERVICE action on", name);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }

    SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) { ctx->PrintStatus(ctx, 'E', "SCMFAIL", "Unable to open SCM"); return 1; }
    SC_HANDLE svc = OpenServiceA(scm, name, SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (!svc) { CloseServiceHandle(scm); ctx->PrintStatus(ctx, 'E', "SVCFAIL", "Unable to open service (administrator rights may be required)"); return 1; }
    int rc = 0;
    SERVICE_STATUS ss;
    if (do_stop || do_restart) {
        if (!ControlService(svc, SERVICE_CONTROL_STOP, &ss)) rc = 1;
        else if (do_restart) Sleep(500);
    }
    if (do_start || (do_restart && rc == 0)) {
        if (!StartServiceA(svc, 0, NULL)) rc = 1;
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    if (rc == 0) printf("%%SERVICE-S-OK, %s completed for %s\n", act, name);
    else ctx->PrintStatus(ctx, 'E', "SVCFAIL", "Service control operation failed");
    return rc;
}
static const char* ServiceCmd_GetVerb(ICommand *self) { (void)self; return "SERVICE"; }
static const char* ServiceCmd_GetSummary(ICommand *self) { (void)self; return "Lists, inspects, starts, stops, or restarts Windows services."; }
static const char* ServiceCmd_GetHelp(ICommand *self) { return "SERVICE LIST | STATUS|START|STOP|RESTART <name> [/CONFIRM] [/DRYRUN]\n  Native Win32 Service Control Manager utility."; }
static const ICommandVTable Service_VTable = {
    { NULL, NULL }, ServiceCmd_Execute, ServiceCmd_GetVerb, ServiceCmd_GetSummary, ServiceCmd_GetHelp,
    kServiceQualifiers, sizeof(kServiceQualifiers) / sizeof(kServiceQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 19. WHOAMI (/FULL shows SID and elevation status)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kWhoamiQualifiers[] = {
    { "FULL", QFLAG_NONE }
};
typedef struct WhoamiCommand { ICommand base; } WhoamiCommand;

static int WhoamiCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv;
    char user[128] = "unknown", comp[128] = "unknown";
    DWORD ulen = sizeof(user), clen = sizeof(comp);
    GetUserNameA(user, &ulen);
    GetComputerNameA(comp, &clen);
    printf("%s\\%s\n", comp, user);
    if (quals->HasQualifier(quals, "FULL")) {
        HANDLE hTok = NULL;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hTok)) {
            DWORD rlen = 0;
            GetTokenInformation(hTok, TokenUser, NULL, 0, &rlen);
            if (rlen > 0) {
                TOKEN_USER *tu = (TOKEN_USER*)malloc(rlen);
                if (tu && GetTokenInformation(hTok, TokenUser, tu, rlen, &rlen)) {
                    LPSTR sid = NULL;
                    if (ConvertSidToStringSidA(tu->User.Sid, &sid) && sid) {
                        printf("  SID:       %s\n", sid);
                        LocalFree(sid);
                    }
                }
                free(tu);
            }
            TOKEN_ELEVATION elev = {0}; DWORD elen = sizeof(elev);
            if (GetTokenInformation(hTok, TokenElevation, &elev, sizeof(elev), &elen)) {
                printf("  Elevation: %s\n", elev.TokenIsElevated ? "Elevated (Administrator)" : "Limited");
            }
            CloseHandle(hTok);
        }
    }
    return 0;
}
static const char* WhoamiCmd_GetVerb(ICommand *self) { (void)self; return "WHOAMI"; }
static const char* WhoamiCmd_GetSummary(ICommand *self) { (void)self; return "Displays current user identity, SID, and elevation status."; }
static const char* WhoamiCmd_GetHelp(ICommand *self) { (void)self; return "WHOAMI [/FULL]\n  Prints DOMAIN\\USER; /FULL adds SID and elevation status."; }
static const ICommandVTable Whoami_VTable = {
    { NULL, NULL }, WhoamiCmd_Execute, WhoamiCmd_GetVerb, WhoamiCmd_GetSummary, WhoamiCmd_GetHelp,
    kWhoamiQualifiers, sizeof(kWhoamiQualifiers) / sizeof(kWhoamiQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 20. TOUCH (create empty file or update last-write timestamp)
 * ---------------------------------------------------------------------------- */
typedef struct TouchCommand { ICommand base; } TouchCommand;

static int TouchCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) { ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: TOUCH <file> [...]"); return 1; }
    for (int i = 1; i < argc; ++i) {
        HANDLE h = CreateFileA(argv[i], FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            ctx->PrintStatus(ctx, 'E', "TOUCHFAIL", "Unable to create or update file timestamp");
            return 1;
        }
        SYSTEMTIME st; FILETIME ft;
        GetSystemTime(&st);
        SystemTimeToFileTime(&st, &ft);
        SetFileTime(h, NULL, NULL, &ft);
        CloseHandle(h);
    }
    return 0;
}
static const char* TouchCmd_GetVerb(ICommand *self) { (void)self; return "TOUCH"; }
static const char* TouchCmd_GetSummary(ICommand *self) { (void)self; return "Creates an empty file or updates its modification timestamp."; }
static const char* TouchCmd_GetHelp(ICommand *self) { (void)self; return "TOUCH <file> [...]\n  Creates missing files or updates last-write timestamps to now."; }
static const ICommandVTable Touch_VTable = { { NULL, NULL }, TouchCmd_Execute, TouchCmd_GetVerb, TouchCmd_GetSummary, TouchCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 21. ECHO (pipeline-friendly companion to WRITE SYS$OUTPUT)
 * ---------------------------------------------------------------------------- */
typedef struct EchoCommand { ICommand base; } EchoCommand;

static int EchoCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)quals;
    for (int i = 1; i < argc; ++i) {
        if (i > 1) putchar(' ');
        fputs(argv[i], stdout);
    }
    putchar('\n');
    fflush(stdout);
    return 0;
}
static const char* EchoCmd_GetVerb(ICommand *self) { (void)self; return "ECHO"; }
static const char* EchoCmd_GetSummary(ICommand *self) { (void)self; return "Prints text to stdout (pipeline-friendly)."; }
static const char* EchoCmd_GetHelp(ICommand *self) { (void)self; return "ECHO [text...]\n  Writes text followed by newline to stdout."; }
static const ICommandVTable Echo_VTable = { { NULL, NULL }, EchoCmd_Execute, EchoCmd_GetVerb, EchoCmd_GetSummary, EchoCmd_GetHelp, NULL, 0 };

/* ----------------------------------------------------------------------------
 * 22. WSL (Windows Subsystem for Linux integration)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kWslQualifiers[] = {
    { "DISTRO",  QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "USER",    QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "CONFIRM", QFLAG_NONE },
    { "DRYRUN",  QFLAG_NONE },
    { "LOG",     QFLAG_NEGATABLE }
};
typedef struct WslCommand { ICommand base; } WslCommand;

static int WslCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");
    char wsl[MAX_PATH];
    if (SearchPathA(NULL, "wsl.exe", NULL, sizeof(wsl), wsl, NULL) == 0) {
        if (!dryrun) { ctx->PrintStatus(ctx, 'E', "NOTOOL", "wsl.exe was not found on PATH"); return 1; }
        CopyString(wsl, sizeof(wsl), "wsl.exe");
    }
    const char *act = (argc >= 2) ? argv[1] : "STATUS";
    const char *distro = quals->HasQualifier(quals, "DISTRO") ? quals->GetQualifierValue(quals, "DISTRO") : NULL;
    const char *user = quals->HasQualifier(quals, "USER") ? quals->GetQualifierValue(quals, "USER") : NULL;

    char cmd[WCL_MAX_INPUT];
    cmd[0] = '\0';
    Daily_AppendQuoted(cmd, sizeof(cmd), wsl);
    bool mutating = false;

    if (MatchesPrefix(act, "LIST")) {
        AppendString(cmd, sizeof(cmd), " --list --verbose");
    } else if (MatchesPrefix(act, "STATUS")) {
        AppendString(cmd, sizeof(cmd), " --status");
    } else if (MatchesPrefix(act, "SHUTDOWN")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " --shutdown");
    } else if (MatchesPrefix(act, "STOP") || MatchesPrefix(act, "TERMINATE")) {
        mutating = true;
        const char *tgt = (argc >= 3) ? argv[2] : distro;
        if (!tgt) { ctx->PrintStatus(ctx, 'E', "INSFARG", "WSL STOP requires a distro name or /DISTRO="); return 1; }
        AppendString(cmd, sizeof(cmd), " --terminate");
        Daily_AppendQuoted(cmd, sizeof(cmd), tgt);
    } else if (MatchesPrefix(act, "SET_DEFAULT")) {
        mutating = true;
        if (argc < 3) { ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: WSL SET_DEFAULT <distro>"); return 1; }
        AppendString(cmd, sizeof(cmd), " --set-default");
        Daily_AppendQuoted(cmd, sizeof(cmd), argv[2]);
    } else if (MatchesPrefix(act, "UPDATE")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " --update");
    } else if (MatchesPrefix(act, "SHELL") || MatchesPrefix(act, "START")) {
        if (distro) { AppendString(cmd, sizeof(cmd), " -d"); Daily_AppendQuoted(cmd, sizeof(cmd), distro); }
        if (user)   { AppendString(cmd, sizeof(cmd), " -u"); Daily_AppendQuoted(cmd, sizeof(cmd), user); }
    } else if (MatchesPrefix(act, "RUN")) {
        if (argc < 3) { ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: WSL RUN \"command\" [/DISTRO=] [/USER=]"); return 1; }
        if (distro) { AppendString(cmd, sizeof(cmd), " -d"); Daily_AppendQuoted(cmd, sizeof(cmd), distro); }
        if (user)   { AppendString(cmd, sizeof(cmd), " -u"); Daily_AppendQuoted(cmd, sizeof(cmd), user); }
        AppendString(cmd, sizeof(cmd), " --");
        if (argc == 3 && strchr(argv[2], ' ')) {
            AppendString(cmd, sizeof(cmd), " sh -c");
            Daily_AppendQuoted(cmd, sizeof(cmd), argv[2]);
        } else {
            for (int i = 2; i < argc; ++i) Daily_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else {
        if (distro) { AppendString(cmd, sizeof(cmd), " -d"); Daily_AppendQuoted(cmd, sizeof(cmd), distro); }
        if (user)   { AppendString(cmd, sizeof(cmd), " -u"); Daily_AppendQuoted(cmd, sizeof(cmd), user); }
        AppendString(cmd, sizeof(cmd), " --");
        for (int i = 1; i < argc; ++i) Daily_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }

    if (dryrun) {
        char msg[WCL_MAX_INPUT];
        snprintf(msg, sizeof(msg), "WSL -> %s", cmd);
        ReportDryRun(ctx, "execute", msg);
        return 0;
    }
    if (mutating && confirm) {
        int confirmed = ConfirmMutation(ctx, "WSL", act);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }
    if (ctx->verify_image || quals->HasQualifier(quals, "LOG")) printf("  %s\n", cmd);
    return LaunchExternalApplication(ctx, cmd);
}
static const char* WslCmd_GetVerb(ICommand *self) { (void)self; return "WSL"; }
static const char* WslCmd_GetSummary(ICommand *self) { (void)self; return "Manages Windows Subsystem for Linux distros and commands."; }
static const char* WslCmd_GetHelp(ICommand *self) {
    (void)self;
    return "WSL LIST|STATUS|RUN|SHELL|START|STOP|SHUTDOWN|SET_DEFAULT|UPDATE [args...]\n"
           "    [/DISTRO=name] [/USER=u] [/CONFIRM] [/DRYRUN] [/LOG]\n"
           "  Use wsl://distro/path in file commands and F$PARSE(p, \"WSL\"|\"WINDOWS\").";
}
static const ICommandVTable Wsl_VTable = {
    { NULL, NULL }, WslCmd_Execute, WslCmd_GetVerb, WslCmd_GetSummary, WslCmd_GetHelp,
    kWslQualifiers, sizeof(kWslQualifiers) / sizeof(kWslQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * FILEINFO <path> [/JSON]  (stat-style native Win32 file/directory metadata)
 * ---------------------------------------------------------------------------- */
typedef struct FileInfoCommand { ICommand base; } FileInfoCommand;

static const QualifierSpec kFileInfoQualifiers[] = {
    { "JSON", 0 },
};

static void FileInfo_FormatTime(const FILETIME *ft, bool iso_utc, char *buf, size_t cap) {
    SYSTEMTIME st;
    if (iso_utc) {
        if (!FileTimeToSystemTime(ft, &st)) { CopyString(buf, cap, ""); return; }
        snprintf(buf, cap, "%04u-%02u-%02uT%02u:%02u:%02uZ",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    } else {
        FILETIME local_ft;
        if (!FileTimeToLocalFileTime(ft, &local_ft) || !FileTimeToSystemTime(&local_ft, &st)) {
            CopyString(buf, cap, "Unknown");
            return;
        }
        snprintf(buf, cap, "%04u-%02u-%02u %02u:%02u:%02u",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    }
}

static void FileInfo_PrintJsonEscaped(const char *s) {
    putchar('"');
    for (; s && *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c == '\\') fputs("\\\\", stdout);
        else if (c == '"') fputs("\\\"", stdout);
        else if (c == '\b') fputs("\\b", stdout);
        else if (c == '\f') fputs("\\f", stdout);
        else if (c == '\n') fputs("\\n", stdout);
        else if (c == '\r') fputs("\\r", stdout);
        else if (c == '\t') fputs("\\t", stdout);
        else if (c < 0x20) printf("\\u%04x", c);
        else putchar(c);
    }
    putchar('"');
}

static void FileInfo_FormatAttrs(DWORD attr, char *buf, size_t cap) {
    size_t n = 0;
    if (cap == 0) return;
    const struct { DWORD bit; char ch; } flags[] = {
        { FILE_ATTRIBUTE_DIRECTORY,     'D' },
        { FILE_ATTRIBUTE_READONLY,      'R' },
        { FILE_ATTRIBUTE_HIDDEN,        'H' },
        { FILE_ATTRIBUTE_SYSTEM,        'S' },
        { FILE_ATTRIBUTE_ARCHIVE,       'A' },
        { FILE_ATTRIBUTE_REPARSE_POINT, 'L' },
        { FILE_ATTRIBUTE_COMPRESSED,    'C' },
        { FILE_ATTRIBUTE_ENCRYPTED,     'E' },
        { FILE_ATTRIBUTE_TEMPORARY,     'T' },
        { FILE_ATTRIBUTE_OFFLINE,       'O' },
    };
    for (size_t i = 0; i < sizeof(flags) / sizeof(flags[0]) && n + 1 < cap; ++i) {
        if (attr & flags[i].bit) buf[n++] = flags[i].ch;
    }
    if (n == 0 && n + 1 < cap) buf[n++] = '-';
    buf[n] = '\0';
}

static int FileInfoCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2 || !argv[1] || !argv[1][0]) {
        ctx->PrintStatus(ctx, 'E', "SYNTAX", "Usage: FILEINFO <path> [/JSON]");
        return 1;
    }
    bool as_json = quals && quals->HasQualifier(quals, "JSON");

    char resolved[MAX_PATH];
    if (!ResolveFileSpecification(ctx, argv[1], false, resolved, sizeof(resolved))) {
        CopyString(resolved, sizeof(resolved), argv[1]);
    }
    char full_path[MAX_PATH];
    DWORD full_len = GetFullPathNameA(resolved, (DWORD)sizeof(full_path), full_path, NULL);
    if (full_len == 0 || full_len >= sizeof(full_path)) {
        CopyString(full_path, sizeof(full_path), resolved);
    }

    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(full_path, GetFileExInfoStandard, &data)) {
        DWORD err = GetLastError();
        char msg[MAX_PATH + 64];
        snprintf(msg, sizeof(msg), "Cannot stat '%s' (Win32 error %lu)", argv[1], (unsigned long)err);
        ctx->PrintStatus(ctx, 'E', "NOTFOUND", msg);
        return 1;
    }

    DWORD attr = data.dwFileAttributes;
    const char *type = (attr & FILE_ATTRIBUTE_REPARSE_POINT) ? "reparse"
                     : (attr & FILE_ATTRIBUTE_DIRECTORY)     ? "directory"
                                                             : "file";
    ULARGE_INTEGER sz;
    sz.HighPart = data.nFileSizeHigh;
    sz.LowPart = data.nFileSizeLow;
    unsigned long long size_bytes = (unsigned long long)sz.QuadPart;
    unsigned long long blocks = (size_bytes + 511ULL) / 512ULL;

    unsigned long links = 0;
    unsigned long vol_serial = 0;
    unsigned long long file_index = 0;
    bool have_handle_info = false;
    HANDLE h = CreateFileA(full_path, 0,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                           NULL);
    if (h != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION bhfi;
        if (GetFileInformationByHandle(h, &bhfi)) {
            links = (unsigned long)bhfi.nNumberOfLinks;
            vol_serial = (unsigned long)bhfi.dwVolumeSerialNumber;
            file_index = ((unsigned long long)bhfi.nFileIndexHigh << 32) |
                          (unsigned long long)bhfi.nFileIndexLow;
            have_handle_info = true;
        }
        CloseHandle(h);
    }

    char attr_str[32];
    FileInfo_FormatAttrs(attr, attr_str, sizeof(attr_str));
    char ctime[32], mtime[32], atime[32];
    FileInfo_FormatTime(&data.ftCreationTime, as_json, ctime, sizeof(ctime));
    FileInfo_FormatTime(&data.ftLastWriteTime, as_json, mtime, sizeof(mtime));
    FileInfo_FormatTime(&data.ftLastAccessTime, as_json, atime, sizeof(atime));

    double size_kb = (double)size_bytes / 1024.0;
    double size_mb = (double)size_bytes / (1024.0 * 1024.0);
    double size_gb = (double)size_bytes / (1024.0 * 1024.0 * 1024.0);

    if (as_json) {
        fputs("{\"path\":", stdout);
        FileInfo_PrintJsonEscaped(full_path);
        printf(",\"type\":\"%s\",\"size\":%llu,\"size_kb\":%.2f,\"size_mb\":%.2f,\"size_gb\":%.2f,\"blocks\":%llu,\"attributes\":\"%s\",\"attributes_hex\":\"0x%08lX\"",
               type, size_bytes, size_kb, size_mb, size_gb, blocks, attr_str, (unsigned long)attr);
        if (have_handle_info) {
            printf(",\"links\":%lu,\"volume_serial\":\"%04lX-%04lX\",\"file_id\":\"0x%016llX\"",
                   links, (vol_serial >> 16) & 0xFFFFUL, vol_serial & 0xFFFFUL, file_index);
        }
        printf(",\"created\":\"%s\",\"modified\":\"%s\",\"accessed\":\"%s\"}\n",
               ctime, mtime, atime);
    } else {
        printf("  File:       %s\n", full_path);
        printf("  Type:       %s\n", type);
        printf("  Size:       %llu bytes (%llu blocks)\n", size_bytes, blocks);
        printf("              %.2f KB | %.2f MB | %.2f GB\n", size_kb, size_mb, size_gb);
        printf("  Attributes: %s (0x%08lX)\n", attr_str, (unsigned long)attr);
        if (have_handle_info) {
            printf("  Links:      %lu\n", links);
            printf("  Volume:     %04lX-%04lX\n",
                   (vol_serial >> 16) & 0xFFFFUL, vol_serial & 0xFFFFUL);
            printf("  File ID:    0x%016llX\n", file_index);
        }
        printf("  Created:    %s\n", ctime);
        printf("  Modified:   %s\n", mtime);
        printf("  Accessed:   %s\n", atime);
    }
    return 0;
}

static const char* FileInfoCmd_GetVerb(ICommand *self) { (void)self; return "FILEINFO"; }
static const char* FileInfoCmd_GetSummary(ICommand *self) { (void)self; return "Displays detailed file or directory metadata (stat-style)."; }
static const char* FileInfoCmd_GetHelp(ICommand *self) {
    (void)self;
    return "FILEINFO <path> [/JSON]\n"
           "  Displays type, size, blocks, attributes, hard links, volume serial, file ID, and timestamps.";
}
static const ICommandVTable FileInfo_VTable = {
    { NULL, NULL }, FileInfoCmd_Execute, FileInfoCmd_GetVerb,
    FileInfoCmd_GetSummary, FileInfoCmd_GetHelp,
    kFileInfoQualifiers, sizeof(kFileInfoQualifiers) / sizeof(kFileInfoQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * PWD  (alias for SHOW LOCATION / SHOW DEFAULT)
 * ---------------------------------------------------------------------------- */
typedef struct PwdCommand { ICommand base; } PwdCommand;

static int PwdCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)argc; (void)argv; (void)quals;
    char cwd[MAX_PATH];
    DWORD len = GetCurrentDirectoryA(sizeof(cwd), cwd);
    if (!len || len >= sizeof(cwd)) {
        ctx->PrintStatus(ctx, 'E', "DEFFAIL", "Cannot determine default directory");
        return 1;
    }
    printf("%s\n", cwd);
    return 0;
}
static const char* PwdCmd_GetVerb(ICommand *self) { (void)self; return "PWD"; }
static const char* PwdCmd_GetSummary(ICommand *self) { (void)self; return "Prints the current working directory (alias for SHOW LOCATION)."; }
static const char* PwdCmd_GetHelp(ICommand *self) {
    (void)self;
    return "PWD\n  Prints the current working directory. Alias for SHOW LOCATION / SHOW DEFAULT.";
}
static const ICommandVTable Pwd_VTable = {
    { NULL, NULL }, PwdCmd_Execute, PwdCmd_GetVerb,
    PwdCmd_GetSummary, PwdCmd_GetHelp, NULL, 0
};

/* ----------------------------------------------------------------------------
 * CD [directory]  (alias for SET DEFAULT; prints cwd if no argument)
 * ---------------------------------------------------------------------------- */
typedef struct CdCommand { ICommand base; } CdCommand;

static int CdCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2 || !argv[1] || !argv[1][0]) {
        char cwd[MAX_PATH];
        DWORD len = GetCurrentDirectoryA(sizeof(cwd), cwd);
        if (!len || len >= sizeof(cwd)) {
            ctx->PrintStatus(ctx, 'E', "DEFFAIL", "Cannot determine default directory");
            return 1;
        }
        printf("%s\n", cwd);
        return 0;
    }
    if (argc > 2) {
        ctx->PrintStatus(ctx, 'E', "TOOMANY", "Too many arguments for CD");
        return 1;
    }
    char target[MAX_PATH];
    if (!ExpandLogicalName(ctx, argv[1], target, sizeof(target))) {
        ctx->PrintStatus(ctx, 'E', "SPEC2LONG", "Expanded directory specification exceeds the supported length");
        return 1;
    }
    if (!SetCurrentDirectoryA(target)) {
        ctx->PrintStatus(ctx, 'E', "NODIR", "Directory not found or access denied");
        return 1;
    }
    return 0;
}
static const char* CdCmd_GetVerb(ICommand *self) { (void)self; return "CD"; }
static const char* CdCmd_GetSummary(ICommand *self) { (void)self; return "Changes the current working directory (alias for SET DEFAULT)."; }
static const char* CdCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CD [directory]\n  Changes the current working directory (alias for SET DEFAULT / SET LOCATION).\n  With no argument, prints the current working directory.";
}
static const ICommandVTable Cd_VTable = {
    { NULL, NULL }, CdCmd_Execute, CdCmd_GetVerb,
    CdCmd_GetSummary, CdCmd_GetHelp, NULL, 0
};

void RegisterDailyCommands(CommandRegistry *registry) {
    static ClipboardCommand clip = { { &Clipboard_VTable, 1 } };
    static WhichCommand which = { { &Which_VTable, 1 } };
    static WhichCommand where_cmd = { { &Where_VTable, 1 } };
    static WhichCommand whence_cmd = { { &Whence_VTable, 1 } };
    static FileInfoCommand fileinfo = { { &FileInfo_VTable, 1 } };
    static PwdCommand pwd_cmd = { { &Pwd_VTable, 1 } };
    static CdCommand cd_cmd = { { &Cd_VTable, 1 } };
    static PushdCommand pushd = { { &Pushd_VTable, 1 } };
    static PopdCommand popd = { { &Popd_VTable, 1 } };
    static DirsCommand dirs = { { &Dirs_VTable, 1 } };
    static TeeCommand tee = { { &Tee_VTable, 1 } };
    static WatchCommand watch = { { &Watch_VTable, 1 } };
    static PackageCommand pkg = { { &Package_VTable, 1 } };
    static ClearCommand clear = { { &Clear_VTable, 1 } };
    static ClsCommand cls = { { &Cls_VTable, 1 } };
    static BenchCommand bench = { { &Bench_VTable, 1 } };
    static TreeCommand tree = { { &Tree_VTable, 1 } };
    static PortCommand port = { { &Port_VTable, 1 } };
    static UuidCommand uuid = { { &Uuid_VTable, 1 } };
    static HashCommand hash = { { &Hash_VTable, 1 } };
    static WcCommand wc = { { &Wc_VTable, 1 } };
    static HeadCommand head = { { &Head_VTable, 1 } };
    static TailCommand tail = { { &Tail_VTable, 1 } };
    static EnvCommand env = { { &Env_VTable, 1 } };
    static UptimeCommand uptime = { { &Uptime_VTable, 1 } };
    static SleepCommand sleep_cmd = { { &Sleep_VTable, 1 } };
    static ServiceCommand svc = { { &Service_VTable, 1 } };
    static WhoamiCommand whoami = { { &Whoami_VTable, 1 } };
    static TouchCommand touch = { { &Touch_VTable, 1 } };
    static EchoCommand echo = { { &Echo_VTable, 1 } };
    static WslCommand wsl = { { &Wsl_VTable, 1 } };
    registry->Register(registry, (ICommand*)&clip);
    registry->Register(registry, (ICommand*)&which);
    registry->Register(registry, (ICommand*)&where_cmd);
    registry->Register(registry, (ICommand*)&whence_cmd);
    registry->Register(registry, (ICommand*)&fileinfo);
    registry->Register(registry, (ICommand*)&pwd_cmd);
    registry->Register(registry, (ICommand*)&cd_cmd);
    registry->Register(registry, (ICommand*)&pushd);
    registry->Register(registry, (ICommand*)&popd);
    registry->Register(registry, (ICommand*)&dirs);
    registry->Register(registry, (ICommand*)&tee);
    registry->Register(registry, (ICommand*)&watch);
    registry->Register(registry, (ICommand*)&pkg);
    registry->Register(registry, (ICommand*)&clear);
    registry->Register(registry, (ICommand*)&cls);
    registry->Register(registry, (ICommand*)&bench);
    registry->Register(registry, (ICommand*)&tree);
    registry->Register(registry, (ICommand*)&port);
    registry->Register(registry, (ICommand*)&uuid);
    registry->Register(registry, (ICommand*)&hash);
    registry->Register(registry, (ICommand*)&wc);
    registry->Register(registry, (ICommand*)&head);
    registry->Register(registry, (ICommand*)&tail);
    registry->Register(registry, (ICommand*)&env);
    registry->Register(registry, (ICommand*)&uptime);
    registry->Register(registry, (ICommand*)&sleep_cmd);
    registry->Register(registry, (ICommand*)&svc);
    registry->Register(registry, (ICommand*)&whoami);
    registry->Register(registry, (ICommand*)&touch);
    registry->Register(registry, (ICommand*)&echo);
    registry->Register(registry, (ICommand*)&wsl);
}
