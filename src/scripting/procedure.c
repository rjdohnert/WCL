#include "../include/wcl_internal.h"

char* GetScriptText(const char *line, char *buffer) {
    CopyString(buffer, WCL_MAX_INPUT, line);
    char *text = TrimWhitespace(buffer);
    if (text[0] == '$') {
        text = TrimWhitespace(text + 1);
        if (text[0] == '!') return NULL;
    }
    return text[0] ? text : NULL;
}

bool IsScriptLabel(const char *text, char *label, size_t capacity) {
    size_t length = strlen(text);
    if (length < 2 || text[length - 1] != ':') return false;
    length--;
    for (size_t i = 0; i < length; ++i) {
        if (isspace((unsigned char)text[i])) return false;
    }
    if (length >= capacity) return false;
    memcpy(label, text, length);
    label[length] = '\0';
    return IsValidSymbolName(label);
}

typedef struct ScriptLabelEntry {
    char name[64];
    size_t line_index;
} ScriptLabelEntry;

static const ScriptLabelEntry *g_active_label_table = NULL;
static size_t g_active_label_count = 0;
static char **g_active_label_lines = NULL;

static int CompareLabelEntries(const void *a, const void *b) {
    const ScriptLabelEntry *la = (const ScriptLabelEntry *)a;
    const ScriptLabelEntry *lb = (const ScriptLabelEntry *)b;
    int c = _stricmp(la->name, lb->name);
    if (c != 0) return c;
    if (la->line_index < lb->line_index) return -1;
    if (la->line_index > lb->line_index) return 1;
    return 0;
}

static ScriptLabelEntry* BuildScriptLabelIndex(char **lines, size_t line_count, size_t *out_count) {
    *out_count = 0;
    size_t cap = 16;
    size_t n = 0;
    ScriptLabelEntry *table = (ScriptLabelEntry *)malloc(cap * sizeof(ScriptLabelEntry));
    if (!table) return NULL;
    for (size_t i = 0; i < line_count; ++i) {
        char buffer[WCL_MAX_INPUT];
        char label[64];
        char *text = GetScriptText(lines[i], buffer);
        if (text && IsScriptLabel(text, label, sizeof(label))) {
            if (n >= cap) {
                size_t new_cap = cap * 2;
                ScriptLabelEntry *grown = (ScriptLabelEntry *)realloc(table, new_cap * sizeof(ScriptLabelEntry));
                if (!grown) break;
                table = grown;
                cap = new_cap;
            }
            CopyString(table[n].name, sizeof(table[n].name), label);
            table[n].line_index = i;
            n++;
        }
    }
    if (n > 1) qsort(table, n, sizeof(ScriptLabelEntry), CompareLabelEntries);
    *out_count = n;
    return table;
}

bool FindScriptLabel(char **lines, size_t line_count, const char *name, size_t *line_index) {
    if (g_active_label_table && g_active_label_lines == lines) {
        size_t lo = 0, hi = g_active_label_count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            int c = _stricmp(g_active_label_table[mid].name, name);
            if (c < 0) {
                lo = mid + 1;
            } else if (c > 0) {
                hi = mid;
            } else {
                /* Return earliest matching label index (same semantics as linear scan) */
                while (mid > 0 && _stricmp(g_active_label_table[mid - 1].name, name) == 0) mid--;
                *line_index = g_active_label_table[mid].line_index;
                return true;
            }
        }
        return false;
    }
    for (size_t i = 0; i < line_count; ++i) {
        char buffer[WCL_MAX_INPUT];
        char label[64];
        char *text = GetScriptText(lines[i], buffer);
        if (text && IsScriptLabel(text, label, sizeof(label)) && _stricmp(label, name) == 0) {
            *line_index = i;
            return true;
        }
    }
    return false;
}

const char* FindThenKeyword(const char *text) {
    bool quoted = false;
    int depth = 0;
    for (const char *p = text; *p; ++p) {
        if (*p == '"') quoted = !quoted;
        else if (!quoted && *p == '(') depth++;
        else if (!quoted && *p == ')' && depth > 0) depth--;
        if (!quoted && depth == 0 && _strnicmp(p, "THEN", 4) == 0 &&
            (p == text || isspace((unsigned char)p[-1])) &&
            (p[4] == '\0' || isspace((unsigned char)p[4]))) return p;
    }
    return NULL;
}

const char* AfterScriptWord(const char *text, const char *word) {
    size_t length = strlen(word);
    if (_strnicmp(text, word, length) != 0 ||
        (text[length] && !isspace((unsigned char)text[length]))) return NULL;
    text += length;
    while (*text && isspace((unsigned char)*text)) text++;
    return text;
}

bool ParseProcedureInvocation(const char *text, char *file_spec, size_t file_capacity,
    int *parameter_count, char **parameters) {
    *parameter_count = 0;
    while (*text && isspace((unsigned char)*text)) text++;
    bool quoted = *text == '"';
    if (quoted) text++;
    size_t file_length = 0;
    while (*text && (quoted ? *text != '"' : !isspace((unsigned char)*text))) {
        if (file_length + 1 >= file_capacity) return false;
        file_spec[file_length++] = *text++;
    }
    if (quoted) {
        if (*text != '"') return false;
        text++;
    }
    file_spec[file_length] = '\0';
    if (!file_length) return false;

    while (*text) {
        while (*text && isspace((unsigned char)*text)) text++;
        if (!*text) break;
        if (*parameter_count >= 8) return false;
        char parameter[MAX_PATH];
        size_t length = 0;
        quoted = *text == '"';
        if (quoted) text++;
        while (*text && (quoted ? *text != '"' : !isspace((unsigned char)*text))) {
            if (length + 1 >= sizeof(parameter)) return false;
            parameter[length++] = *text++;
        }
        if (quoted) {
            if (*text != '"') return false;
            text++;
        }
        parameter[length] = '\0';
        parameters[*parameter_count] = _strdup(parameter);
        if (!parameters[*parameter_count]) return false;
        (*parameter_count)++;
    }
    return true;
}

bool HandleProcedureControl(ExecutionContext *ctx, char **lines, size_t line_count, const char *text,
    size_t *pc, size_t *gosub_return, size_t *gosub_if_depth, size_t *gosub_depth, size_t gosub_capacity,
    size_t *if_depth, int *status, bool *handled) {
    *handled = false;
    const char *target_text = AfterScriptWord(text, "GOTO");
    bool is_gosub = false;
    if (!target_text) {
        target_text = AfterScriptWord(text, "GOSUB");
        is_gosub = target_text != NULL;
    }
    if (target_text) {
        *handled = true;
        char target_name[64];
        char expanded_name[64];
        CopyString(target_name, sizeof(target_name), target_text);
        char *trimmed = TrimWhitespace(target_name);
        if (!ExpandSymbols(ctx, trimmed, expanded_name, sizeof(expanded_name)) ||
            !expanded_name[0] || strlen(expanded_name) >= sizeof(target_name)) {
            ctx->PrintStatus(ctx, 'E', "NOLABEL", "Branch target label is invalid");
            ctx->last_status = 1;
            return false;
        }
        size_t target;
        if ((is_gosub && *gosub_depth >= gosub_capacity) ||
            !FindScriptLabel(lines, line_count, expanded_name, &target)) {
            ctx->PrintStatus(ctx, 'E', is_gosub ? "GOSUBFAIL" : "NOLABEL",
                is_gosub ? "GOSUB target was not found or the call stack is full" : "GOTO target label was not found");
            ctx->last_status = 1;
            return false;
        }
        if (is_gosub) {
            gosub_return[*gosub_depth] = *pc;
            gosub_if_depth[*gosub_depth] = *if_depth;
            (*gosub_depth)++;
        }
        *pc = target;
        *if_depth = 0;
        return true;
    }

    const char *return_text = AfterScriptWord(text, "RETURN");
    if (return_text) {
        *handled = true;
        char return_buffer[64];
        char expanded_status[64];
        CopyString(return_buffer, sizeof(return_buffer), return_text);
        char *value = TrimWhitespace(return_buffer);
        if (*value) {
            if (!ExpandSymbols(ctx, value, expanded_status, sizeof(expanded_status))) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "RETURN status contains an undefined symbol");
                ctx->last_status = 1;
                return false;
            }
            char *end = NULL;
            long code = strtol(expanded_status, &end, 10);
            if (!end || *TrimWhitespace(end) || code < 0 || (unsigned long)code > MAXDWORD) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "RETURN status must be a non-negative integer");
                ctx->last_status = 1;
                return false;
            }
            ctx->last_status = (DWORD)code;
            *status = (int)code;
        } else {
            *status = (int)ctx->last_status;
        }
        if (*gosub_depth) {
            size_t frame = --(*gosub_depth);
            *pc = gosub_return[frame];
            *if_depth = gosub_if_depth[frame];
        } else {
            ctx->procedure_exit_requested = true;
        }
    }
    return true;
}

typedef struct ScriptSubFrame {
    size_t return_pc;
    size_t return_if_depth;
    char old_params[8][WCL_MAX_INPUT];
    bool had_params[8];
    char saved_error_label[64];
    char saved_error_cmd[WCL_MAX_INPUT];
    char saved_warning_label[64];
    char saved_warning_cmd[WCL_MAX_INPUT];
    char saved_severe_label[64];
    char saved_severe_cmd[WCL_MAX_INPUT];
    char saved_ctrly_label[64];
    char saved_ctrly_cmd[WCL_MAX_INPUT];
} ScriptSubFrame;

typedef struct ScriptSubEntry {
    char name[64];
    size_t body_pc;
    size_t end_pc;
} ScriptSubEntry;

static bool ParseSubroutineTable(char **lines, size_t line_count,
    ScriptSubEntry *subs, size_t max_subs, size_t *sub_count) {
    *sub_count = 0;
    for (size_t i = 0; i < line_count; ++i) {
        char buf[WCL_MAX_INPUT];
        char *text = GetScriptText(lines[i], buf);
        if (!text) continue;
        char label[64] = {0};
        const char *sub_tail = AfterScriptWord(text, "SUBROUTINE");
        if (sub_tail) {
            if (*sub_tail && IsValidSymbolName(sub_tail)) {
                CopyString(label, sizeof(label), sub_tail);
            } else if (i > 0) {
                char prev_buf[WCL_MAX_INPUT];
                char *prev_text = GetScriptText(lines[i - 1], prev_buf);
                if (prev_text) IsScriptLabel(prev_text, label, sizeof(label));
            }
        } else {
            char *colon = strchr(text, ':');
            if (colon && colon > text) {
                size_t llen = (size_t)(colon - text);
                if (llen < sizeof(label)) {
                    memcpy(label, text, llen);
                    label[llen] = '\0';
                    const char *after = TrimWhitespace(colon + 1);
                    if (!IsValidSymbolName(label) || !AfterScriptWord(after, "SUBROUTINE")) {
                        label[0] = '\0';
                    }
                }
            }
        }
        if (!label[0]) continue;
        /* Find matching ENDSUBROUTINE */
        size_t end_pc = line_count;
        for (size_t j = i + 1; j < line_count; ++j) {
            char ebuf[WCL_MAX_INPUT];
            char *etext = GetScriptText(lines[j], ebuf);
            if (etext && AfterScriptWord(etext, "ENDSUBROUTINE")) {
                end_pc = j;
                break;
            }
        }
        if (*sub_count < max_subs) {
            CopyString(subs[*sub_count].name, sizeof(subs[*sub_count].name), label);
            subs[*sub_count].body_pc = i + 1;
            subs[*sub_count].end_pc = end_pc;
            (*sub_count)++;
        }
    }
    return true;
}

static bool ExecuteProcedureCall(ExecutionContext *ctx, char **lines, size_t line_count,
    const char *call_tail, ScriptSubEntry *subs, size_t sub_count,
    ScriptSubFrame *sub_stack, size_t *sub_depth, size_t sub_capacity,
    size_t *pc, size_t *if_depth,
    char *err_lbl, char *err_cmd, char *warn_lbl, char *warn_cmd,
    char *sev_lbl, char *sev_cmd, char *cy_lbl, char *cy_cmd) {
    (void)lines; (void)line_count;
    char expanded[WCL_MAX_INPUT];
    if (!ExpandSymbols(ctx, call_tail, expanded, sizeof(expanded))) {
        ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "CALL contains an undefined symbol");
        ctx->last_status = 1;
        return false;
    }
    char sub_name[64];
    int arg_count = 0;
    char *args[8] = {0};
    if (!ParseProcedureInvocation(expanded, sub_name, sizeof(sub_name), &arg_count, args)) {
        for (int i = 0; i < arg_count; ++i) free(args[i]);
        ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Malformed CALL statement");
        ctx->last_status = 1;
        return false;
    }
    ScriptSubEntry *found = NULL;
    for (size_t i = 0; i < sub_count; ++i) {
        if (_stricmp(subs[i].name, sub_name) == 0) { found = &subs[i]; break; }
    }
    if (!found || *sub_depth >= sub_capacity) {
        for (int i = 0; i < arg_count; ++i) free(args[i]);
        ctx->PrintStatus(ctx, 'E', "NOSUB", found ? "CALL stack depth exceeded" : "Subroutine was not found");
        ctx->last_status = 1;
        return false;
    }
    ScriptSubFrame *frame = &sub_stack[(*sub_depth)++];
    frame->return_pc = *pc;
    frame->return_if_depth = *if_depth;
    CopyString(frame->saved_error_label, sizeof(frame->saved_error_label), err_lbl);
    CopyString(frame->saved_error_cmd, sizeof(frame->saved_error_cmd), err_cmd);
    CopyString(frame->saved_warning_label, sizeof(frame->saved_warning_label), warn_lbl);
    CopyString(frame->saved_warning_cmd, sizeof(frame->saved_warning_cmd), warn_cmd);
    CopyString(frame->saved_severe_label, sizeof(frame->saved_severe_label), sev_lbl);
    CopyString(frame->saved_severe_cmd, sizeof(frame->saved_severe_cmd), sev_cmd);
    CopyString(frame->saved_ctrly_label, sizeof(frame->saved_ctrly_label), cy_lbl);
    CopyString(frame->saved_ctrly_cmd, sizeof(frame->saved_ctrly_cmd), cy_cmd);
    for (int i = 0; i < 8; ++i) {
        char pname[4];
        snprintf(pname, sizeof(pname), "P%d", i + 1);
        const char *old = GetSymbol(ctx, pname);
        if (old) {
            frame->had_params[i] = true;
            CopyString(frame->old_params[i], sizeof(frame->old_params[i]), old);
        } else {
            frame->had_params[i] = false;
        }
        SetSymbol(ctx, pname, i < arg_count ? args[i] : "");
    }
    for (int i = 0; i < arg_count; ++i) free(args[i]);
    *pc = found->body_pc;
    *if_depth = 0;
    return true;
}

static void RestoreSubroutineFrame(ExecutionContext *ctx, ScriptSubFrame *frame,
    size_t *pc, size_t *if_depth,
    char *err_lbl, char *err_cmd, char *warn_lbl, char *warn_cmd,
    char *sev_lbl, char *sev_cmd, char *cy_lbl, char *cy_cmd) {
    for (int i = 0; i < 8; ++i) {
        char pname[4];
        snprintf(pname, sizeof(pname), "P%d", i + 1);
        if (frame->had_params[i]) SetSymbol(ctx, pname, frame->old_params[i]);
        else DeleteSymbol(ctx, pname);
    }
    CopyString(err_lbl, 64, frame->saved_error_label);
    CopyString(err_cmd, WCL_MAX_INPUT, frame->saved_error_cmd);
    CopyString(warn_lbl, 64, frame->saved_warning_label);
    CopyString(warn_cmd, WCL_MAX_INPUT, frame->saved_warning_cmd);
    CopyString(sev_lbl, 64, frame->saved_severe_label);
    CopyString(sev_cmd, WCL_MAX_INPUT, frame->saved_severe_cmd);
    CopyString(cy_lbl, 64, frame->saved_ctrly_label);
    CopyString(cy_cmd, WCL_MAX_INPUT, frame->saved_ctrly_cmd);
    *pc = frame->return_pc;
    *if_depth = frame->return_if_depth;
}

int ExecuteProcedure(ExecutionContext *ctx, CommandRegistry *registry, const char *file_spec,
    int parameter_count, char **parameters) {
    if (ctx->script_depth >= WCL_MAX_SCRIPT_DEPTH || parameter_count > 8) {
        ctx->PrintStatus(ctx, 'E', "PROCLIMIT", "Command procedure nesting or parameter limit exceeded");
        return 1;
    }

    char path[MAX_PATH];
    if (!ResolveFileSpecification(ctx, file_spec, false, path, sizeof(path))) {
        ctx->PrintStatus(ctx, 'E', "SPEC2LONG", "Expanded procedure file specification exceeds the supported length");
        return 1;
    }
    char absolute_path[MAX_PATH];
    DWORD absolute_length = GetFullPathNameA(path, sizeof(absolute_path), absolute_path, NULL);
    if (!absolute_length || absolute_length >= sizeof(absolute_path)) {
        ctx->PrintStatus(ctx, 'E', "BADSPEC", "Unable to resolve the command procedure path");
        return 1;
    }
    FILE *file = NULL;
    if (fopen_s(&file, absolute_path, "r") != 0) {
        ctx->PrintStatus(ctx, 'E', "PROCOPEN", "Unable to open command procedure");
        return 1;
    }

    char **lines = (char**)calloc(WCL_MAX_SCRIPT_LINES, sizeof(char*));
    if (!lines) {
        fclose(file);
        ctx->PrintStatus(ctx, 'E', "PROCMEM", "Unable to allocate command procedure storage");
        return 1;
    }
    size_t line_count = 0;
    char line[WCL_MAX_INPUT];
    char logical_line[WCL_MAX_INPUT];
    size_t logical_length = 0;
    bool continuation_pending = false;
    bool read_ok = true;
    while (fgets(line, sizeof(line), file)) {
        size_t length = strlen(line);
        if (length == sizeof(line) - 1 && line[length - 1] != '\n') {
            int next = fgetc(file);
            if (next != '\n' && next != EOF) {
                while (next != '\n' && next != EOF) next = fgetc(file);
                read_ok = false;
                break;
            }
        }
        while (length && (line[length - 1] == '\r' || line[length - 1] == '\n')) {
            line[--length] = '\0';
        }

        char *segment = continuation_pending ? TrimWhitespace(line) : line;
        if (continuation_pending && segment[0] == '$') segment = TrimWhitespace(segment + 1);
        size_t segment_length = strlen(segment);
        while (segment_length && isspace((unsigned char)segment[segment_length - 1])) {
            segment[--segment_length] = '\0';
        }
        bool continues = segment_length && segment[segment_length - 1] == '-';
        if (continues) segment[--segment_length] = '\0';

        if (segment_length >= sizeof(logical_line) - logical_length) {
            read_ok = false;
            break;
        }
        memcpy(logical_line + logical_length, segment, segment_length);
        logical_length += segment_length;
        logical_line[logical_length] = '\0';
        if (continues) {
            continuation_pending = true;
            continue;
        }
        if (line_count >= WCL_MAX_SCRIPT_LINES) {
            read_ok = false;
            break;
        }
        lines[line_count] = _strdup(logical_line);
        if (!lines[line_count]) {
            read_ok = false;
            break;
        }
        line_count++;
        logical_length = 0;
        continuation_pending = false;
    }
    if (continuation_pending) read_ok = false;
    if (ferror(file)) read_ok = false;
    if (fclose(file) != 0) read_ok = false;
    if (!read_ok) {
        for (size_t i = 0; i < line_count; ++i) free(lines[i]);
        free(lines);
        ctx->PrintStatus(ctx, 'E', "PROCREAD", "Unable to read procedure or procedure exceeds supported limits");
        return 1;
    }

    char parameter_names[8][4];
    char old_parameters[8][WCL_MAX_INPUT];
    bool had_parameter[8] = { false };
    for (int i = 0; i < 8; ++i) {
        snprintf(parameter_names[i], sizeof(parameter_names[i]), "P%d", i + 1);
        const char *old = GetSymbol(ctx, parameter_names[i]);
        if (old) {
            had_parameter[i] = true;
            CopyString(old_parameters[i], sizeof(old_parameters[i]), old);
        }
        const char *value = i < parameter_count ? parameters[i] : "";
        if (!SetSymbol(ctx, parameter_names[i], value)) {
            for (int j = 0; j < i; ++j) {
                if (had_parameter[j]) SetSymbol(ctx, parameter_names[j], old_parameters[j]);
                else DeleteSymbol(ctx, parameter_names[j]);
            }
            for (size_t j = 0; j < line_count; ++j) free(lines[j]);
            free(lines);
            ctx->PrintStatus(ctx, 'E', "PROCPARAM", "Unable to bind procedure parameters");
            return 1;
        }
    }

    typedef struct ScriptIfFrame {
        bool parent_active;
        bool condition;
        bool in_else;
    } ScriptIfFrame;
    ScriptIfFrame if_stack[64];
    size_t if_depth = 0;
    size_t gosub_return[64];
    size_t gosub_if_depth[64];
    size_t gosub_depth = 0;
    typedef struct ScriptWhileFrame {
        size_t while_pc;
        size_t if_depth;
    } ScriptWhileFrame;
    typedef struct ScriptForEachFrame {
        char var_name[64];
        char *items_buf;
        char *next_item;
        size_t body_pc;
        size_t if_depth;
    } ScriptForEachFrame;
    size_t while_depth = 0;
    size_t foreach_depth = 0;
    size_t label_index_count = 0;
    ScriptLabelEntry *label_index = BuildScriptLabelIndex(lines, line_count, &label_index_count);
    const ScriptLabelEntry *saved_label_table = g_active_label_table;
    size_t saved_label_count = g_active_label_count;
    char **saved_label_lines = g_active_label_lines;
    g_active_label_table = label_index;
    g_active_label_count = label_index_count;
    g_active_label_lines = lines;
    ScriptSubEntry subs[64];
    size_t sub_count = 0;
    ParseSubroutineTable(lines, line_count, subs, sizeof(subs) / sizeof(subs[0]), &sub_count);
    const size_t sub_capacity = 16;
    ScriptSubFrame *sub_stack = sub_count ? (ScriptSubFrame*)calloc(sub_capacity, sizeof(ScriptSubFrame)) : NULL;
    ScriptWhileFrame *while_stack = NULL;
    ScriptForEachFrame *foreach_stack = NULL;
    size_t sub_depth = 0;
    char pending_deck_file[MAX_PATH] = {0};
    bool pending_deck_type = false;
    char error_label[64] = {0};
    char error_command[WCL_MAX_INPUT] = {0};
    char warning_label[64] = {0};
    char warning_command[WCL_MAX_INPUT] = {0};
    char severe_label[64] = {0};
    char severe_command[WCL_MAX_INPUT] = {0};
    char ctrly_label[64] = {0};
    char ctrly_command[WCL_MAX_INPUT] = {0};
    ctx->pending_branch_label[0] = '\0';
    size_t pc = 0;
    int status = 0;
    bool saved_abort_on_error = ctx->abort_on_error;
    bool saved_exit_request = ctx->procedure_exit_requested;
    CopyString(ctx->procedure_paths[ctx->script_depth],
        sizeof(ctx->procedure_paths[ctx->script_depth]), absolute_path);
    ctx->script_depth++;
    ctx->abort_on_error = true;
    ctx->procedure_exit_requested = false;

    while (pc < line_count && ctx->running && !ctx->procedure_exit_requested) {
        size_t current_line = pc++;
        char script_buffer[WCL_MAX_INPUT];
        char *text = GetScriptText(lines[current_line], script_buffer);
        if (!text) continue;

        char label[64];
        if (IsScriptLabel(text, label, sizeof(label))) continue;
        if (ctx->verify_procedure) printf("$ %s\n", text);

        bool active = if_depth == 0 ||
            (if_stack[if_depth - 1].parent_active &&
             (if_stack[if_depth - 1].in_else ? !if_stack[if_depth - 1].condition : if_stack[if_depth - 1].condition));

        const char *if_expression = AfterScriptWord(text, "IF");
        if (if_expression) {
            const char *then = FindThenKeyword(if_expression);
            if (!then || if_depth >= sizeof(if_stack) / sizeof(if_stack[0])) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Malformed or excessively nested IF statement");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
                continue;
            }
            char condition[WCL_MAX_INPUT];
            size_t condition_length = (size_t)(then - if_expression);
            memcpy(condition, if_expression, condition_length);
            condition[condition_length] = '\0';
            bool condition_value = false;
            if (active) {
                char expanded_condition[WCL_MAX_INPUT];
                if (!ExpandSymbols(ctx, condition, expanded_condition, sizeof(expanded_condition)) ||
                    !EvaluateCondition(ctx, expanded_condition, &condition_value, 0)) {
                    ctx->PrintStatus(ctx, 'E', "PROCCOND", "Unable to evaluate IF expression");
                    status = 1;
                    ctx->last_status = 1;
                    if (ctx->abort_on_error) break;
                    condition_value = false;
                }
            }
            const char *then_command = then + 4;
            while (*then_command && isspace((unsigned char)*then_command)) then_command++;
            bool ran_then_command = false;
            if (*then_command) {
                if (active && condition_value) {
                    bool handled_control;
                    if (!HandleProcedureControl(ctx, lines, line_count, then_command, &pc,
                        gosub_return, gosub_if_depth, &gosub_depth,
                        sizeof(gosub_return) / sizeof(gosub_return[0]),
                        &if_depth, &status, &handled_control)) {
                        status = 1;
                    }
                    if (!handled_control) status = ExecuteCommandLine(ctx, registry, then_command, true);
                    ran_then_command = true;
                }
            } else {
                if_stack[if_depth++] = (ScriptIfFrame){ active, condition_value, false };
            }
            if (ran_then_command && status != 0 && ctx->abort_on_error) break;
            continue;
        }

        const char *else_command = AfterScriptWord(text, "ELSE");
        if (else_command) {
            if (!if_depth || if_stack[if_depth - 1].in_else) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "ELSE without a matching IF");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
                continue;
            }
            ScriptIfFrame *frame = &if_stack[if_depth - 1];
            frame->in_else = true;
            bool ran_else_command = false;
            if (*else_command && frame->parent_active && !frame->condition) {
                bool handled_control;
                if (!HandleProcedureControl(ctx, lines, line_count, else_command, &pc,
                    gosub_return, gosub_if_depth, &gosub_depth,
                    sizeof(gosub_return) / sizeof(gosub_return[0]),
                    &if_depth, &status, &handled_control)) {
                    status = 1;
                }
                if (!handled_control) status = ExecuteCommandLine(ctx, registry, else_command, true);
                ran_else_command = true;
            }
            if (ran_else_command && status != 0 && ctx->abort_on_error) break;
            continue;
        }

        const char *endif_tail = AfterScriptWord(text, "ENDIF");
        if (endif_tail) {
            if (*endif_tail || !if_depth) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "ENDIF without a matching IF");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
            } else {
                if_depth--;
            }
            continue;
        }

        const char *while_expr = AfterScriptWord(text, "WHILE");
        if (while_expr) {
            if (!active) continue;
            if (!*while_expr) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "WHILE requires a condition expression");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
                continue;
            }
            bool cond_val = false;
            char *expanded_while = (char *)malloc(WCL_MAX_INPUT);
            bool eval_ok = expanded_while &&
                ExpandSymbols(ctx, while_expr, expanded_while, WCL_MAX_INPUT) &&
                EvaluateCondition(ctx, expanded_while, &cond_val, 0);
            free(expanded_while);
            if (!eval_ok) {
                ctx->PrintStatus(ctx, 'E', "PROCCOND", "Unable to evaluate WHILE expression");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
                cond_val = false;
            }
            bool resuming = (while_stack && while_depth > 0 && while_stack[while_depth - 1].while_pc == current_line);
            if (cond_val) {
                if (!resuming) {
                    if (!while_stack) {
                        while_stack = (ScriptWhileFrame *)calloc(32, sizeof(ScriptWhileFrame));
                    }
                    if (!while_stack || while_depth >= 32) {
                        ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "WHILE nesting limit exceeded");
                        status = 1;
                        ctx->last_status = 1;
                        if (ctx->abort_on_error) break;
                        continue;
                    }
                    while_stack[while_depth++] = (ScriptWhileFrame){ current_line, if_depth };
                }
            } else {
                if (resuming) while_depth--;
                /* Skip forward to matching ENDWHILE */
                int nest = 1;
                size_t scan = current_line + 1;
                char *sb = (char *)malloc(WCL_MAX_INPUT);
                while (scan < line_count && nest > 0) {
                    char *st = sb ? GetScriptText(lines[scan], sb) : NULL;
                    if (st) {
                        if (AfterScriptWord(st, "WHILE")) nest++;
                        else if (AfterScriptWord(st, "ENDWHILE")) nest--;
                    }
                    scan++;
                }
                free(sb);
                if (nest != 0) {
                    ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "WHILE without a matching ENDWHILE");
                    status = 1;
                    ctx->last_status = 1;
                    if (ctx->abort_on_error) break;
                }
                pc = scan;
            }
            continue;
        }

        const char *endwhile_tail = AfterScriptWord(text, "ENDWHILE");
        if (endwhile_tail) {
            if (!active) continue;
            if (*endwhile_tail || !while_stack || while_depth == 0) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "ENDWHILE without a matching WHILE");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
            } else {
                pc = while_stack[while_depth - 1].while_pc;
                if_depth = while_stack[while_depth - 1].if_depth;
            }
            continue;
        }

        const char *break_tail = AfterScriptWord(text, "BREAK");
        if (break_tail && !*break_tail) {
            if (!active) continue;
            if (while_depth > 0 && (!foreach_depth || while_stack[while_depth - 1].while_pc > foreach_stack[foreach_depth - 1].body_pc)) {
                size_t scan = while_stack[while_depth - 1].while_pc + 1;
                if_depth = while_stack[while_depth - 1].if_depth;
                while_depth--;
                int nest = 1;
                char *sb = (char *)malloc(WCL_MAX_INPUT);
                while (scan < line_count && nest > 0) {
                    char *st = sb ? GetScriptText(lines[scan], sb) : NULL;
                    if (st) {
                        if (AfterScriptWord(st, "WHILE")) nest++;
                        else if (AfterScriptWord(st, "ENDWHILE")) nest--;
                    }
                    scan++;
                }
                free(sb);
                pc = scan;
                continue;
            } else if (foreach_depth > 0) {
                ScriptForEachFrame *ff = &foreach_stack[foreach_depth - 1];
                size_t scan = ff->body_pc;
                if_depth = ff->if_depth;
                free(ff->items_buf);
                ff->items_buf = NULL;
                foreach_depth--;
                int nest = 1;
                char *sb = (char *)malloc(WCL_MAX_INPUT);
                while (scan < line_count && nest > 0) {
                    char *st = sb ? GetScriptText(lines[scan], sb) : NULL;
                    if (st) {
                        if (AfterScriptWord(st, "FOREACH")) nest++;
                        else if (AfterScriptWord(st, "ENDFOREACH")) nest--;
                    }
                    scan++;
                }
                free(sb);
                pc = scan;
                continue;
            }
            ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "BREAK outside of WHILE or FOREACH loop");
            status = 1;
            ctx->last_status = 1;
            if (ctx->abort_on_error) break;
            continue;
        }

        const char *foreach_expr = AfterScriptWord(text, "FOREACH");
        if (foreach_expr) {
            if (!active) continue;
            /* Syntax: FOREACH <var> IN <item1> <item2> ... */
            char var_name[64] = {0};
            const char *fp = foreach_expr;
            size_t vi = 0;
            while (*fp && !isspace((unsigned char)*fp) && vi + 1 < sizeof(var_name)) var_name[vi++] = *fp++;
            var_name[vi] = '\0';
            while (*fp && isspace((unsigned char)*fp)) fp++;
            const char *in_tail = AfterScriptWord(fp, "IN");
            if (!var_name[0] || !IsValidSymbolName(var_name) || !in_tail) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Use FOREACH <symbol> IN <item1> [item2 ...]");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
                continue;
            }
            char *expanded_items = (char *)malloc(WCL_MAX_INPUT);
            if (!expanded_items || !ExpandSymbols(ctx, in_tail, expanded_items, WCL_MAX_INPUT)) {
                free(expanded_items);
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Unable to expand FOREACH item list");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
                continue;
            }
            char *tok_ctx = NULL;
            char *first_item = strtok_s(expanded_items, " \t", &tok_ctx);
            if (!first_item) {
                free(expanded_items);
                int nest = 1;
                size_t scan = current_line + 1;
                char *sb = (char *)malloc(WCL_MAX_INPUT);
                while (scan < line_count && nest > 0) {
                    char *st = sb ? GetScriptText(lines[scan], sb) : NULL;
                    if (st) {
                        if (AfterScriptWord(st, "FOREACH")) nest++;
                        else if (AfterScriptWord(st, "ENDFOREACH")) nest--;
                    }
                    scan++;
                }
                free(sb);
                pc = scan;
                continue;
            }
            if (!foreach_stack) foreach_stack = (ScriptForEachFrame *)calloc(16, sizeof(ScriptForEachFrame));
            if (!foreach_stack || foreach_depth >= 16) {
                free(expanded_items);
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "FOREACH nesting limit exceeded");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
                continue;
            }
            SetSymbol(ctx, var_name, first_item);
            ScriptForEachFrame *ff = &foreach_stack[foreach_depth++];
            CopyString(ff->var_name, sizeof(ff->var_name), var_name);
            ff->items_buf = expanded_items;
            ff->next_item = tok_ctx;
            ff->body_pc = current_line + 1;
            ff->if_depth = if_depth;
            continue;
        }

        const char *endforeach_tail = AfterScriptWord(text, "ENDFOREACH");
        if (endforeach_tail) {
            if (!active) continue;
            if (*endforeach_tail || !foreach_stack || foreach_depth == 0) {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "ENDFOREACH without a matching FOREACH");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
            } else {
                ScriptForEachFrame *ff = &foreach_stack[foreach_depth - 1];
                char *item = strtok_s(NULL, " \t", &ff->next_item);
                if (item && item[0]) {
                    SetSymbol(ctx, ff->var_name, item);
                    pc = ff->body_pc;
                    if_depth = ff->if_depth;
                } else {
                    free(ff->items_buf);
                    ff->items_buf = NULL;
                    foreach_depth--;
                }
            }
            continue;
        }

        if (!active) continue;

        /* SUBROUTINE definition encountered during normal flow: skip to ENDSUBROUTINE */
        if (AfterScriptWord(text, "SUBROUTINE") ||
            (strchr(text, ':') && AfterScriptWord(TrimWhitespace(strchr(text, ':') + 1), "SUBROUTINE"))) {
            for (size_t i = 0; i < sub_count; ++i) {
                if (subs[i].body_pc == current_line + 1) {
                    pc = (subs[i].end_pc < line_count) ? subs[i].end_pc + 1 : line_count;
                    break;
                }
            }
            continue;
        }

        /* ENDSUBROUTINE [status]: pop subroutine call frame and restore ON handlers */
        const char *endsub_tail = AfterScriptWord(text, "ENDSUBROUTINE");
        if (endsub_tail) {
            if (*endsub_tail) {
                char expanded_st[64];
                if (ExpandSymbols(ctx, endsub_tail, expanded_st, sizeof(expanded_st))) {
                    char *end = NULL;
                    long code = strtol(expanded_st, &end, 10);
                    if (end && !*TrimWhitespace(end) && code >= 0) {
                        ctx->last_status = (DWORD)code;
                        status = (int)code;
                    }
                }
            }
            if (sub_depth > 0) {
                RestoreSubroutineFrame(ctx, &sub_stack[--sub_depth], &pc, &if_depth,
                    error_label, error_command, warning_label, warning_command,
                    severe_label, severe_command, ctrly_label, ctrly_command);
            } else {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "ENDSUBROUTINE without matching CALL");
                status = 1;
                ctx->last_status = 1;
                if (ctx->abort_on_error) break;
            }
            continue;
        }

        /* DECK [/DOLLARS=string] / EOD inline data blocks */
        const char *deck_tail = AfterScriptWord(text, "DECK");
        if (deck_tail) {
            char terminator[64] = "EOD";
            const char *dp = strstr(deck_tail, "/DOLLARS=");
            if (!dp) dp = strstr(deck_tail, "/dollars=");
            if (dp) {
                dp += 9;
                size_t tl = 0;
                bool dq = (*dp == '"');
                if (dq) dp++;
                while (*dp && (dq ? *dp != '"' : !isspace((unsigned char)*dp)) && tl + 1 < sizeof(terminator)) {
                    terminator[tl++] = *dp++;
                }
                terminator[tl] = '\0';
            }
            FILE *deck_out = NULL;
            if (pending_deck_file[0]) {
                fopen_s(&deck_out, pending_deck_file, "w");
            }
            while (pc < line_count) {
                char dbuf[WCL_MAX_INPUT];
                const char *raw_line = lines[pc++];
                char *dtext = GetScriptText(raw_line, dbuf);
                if (dtext && (_stricmp(dtext, terminator) == 0 ||
                    (_stricmp(terminator, "EOD") == 0 && AfterScriptWord(dtext, "EOD")))) break;
                if (deck_out) {
                    fprintf(deck_out, "%s\n", raw_line);
                } else if (pending_deck_type) {
                    printf("%s\n", raw_line);
                }
            }
            if (deck_out) fclose(deck_out);
            pending_deck_file[0] = '\0';
            pending_deck_type = false;
            continue;
        }
        if (AfterScriptWord(text, "EOD")) {
            continue;
        }

        /* CALL subroutine [P1 ... P8] */
        const char *call_tail = AfterScriptWord(text, "CALL");
        if (call_tail) {
            if (!sub_stack || !ExecuteProcedureCall(ctx, lines, line_count, call_tail, subs, sub_count,
                sub_stack, &sub_depth, sub_capacity, &pc, &if_depth,
                error_label, error_command, warning_label, warning_command,
                severe_label, severe_command, ctrly_label, ctrly_command)) {
                status = 1;
                if (ctx->abort_on_error) break;
            }
            continue;
        }

        /* Detect CREATE/COPY/TYPE SYS$INPUT preceding a DECK block */
        pending_deck_file[0] = '\0';
        pending_deck_type = false;
        if (pc < line_count) {
            char nbuf[WCL_MAX_INPUT];
            char *ntext = GetScriptText(lines[pc], nbuf);
            if (ntext && AfterScriptWord(ntext, "DECK")) {
                const char *create_tail = AfterScriptWord(text, "CREATE");
                const char *copy_tail = AfterScriptWord(text, "COPY");
                const char *type_tail = AfterScriptWord(text, "TYPE");
                if (create_tail && *create_tail) {
                    ResolveFileSpecification(ctx, create_tail, true, pending_deck_file, sizeof(pending_deck_file));
                    continue;
                } else if (copy_tail && _strnicmp(copy_tail, "SYS$INPUT", 9) == 0 && isspace((unsigned char)copy_tail[9])) {
                    const char *dest_spec = TrimWhitespace((char*)copy_tail + 9);
                    ResolveFileSpecification(ctx, dest_spec, true, pending_deck_file, sizeof(pending_deck_file));
                    continue;
                } else if (type_tail && _stricmp(type_tail, "SYS$INPUT") == 0) {
                    pending_deck_type = true;
                    continue;
                }
            }
        }

        bool handled_control;
        if (!HandleProcedureControl(ctx, lines, line_count, text, &pc, gosub_return, gosub_if_depth, &gosub_depth,
            sizeof(gosub_return) / sizeof(gosub_return[0]), &if_depth, &status, &handled_control)) {
            status = 1;
            if (ctx->abort_on_error) break;
            continue;
        }
        if (handled_control) continue;

        const char *on_tail = AfterScriptWord(text, "ON");
        const char *on_cond = on_tail ? AfterScriptWord(on_tail, "ERROR") : NULL;
        int on_kind = 0; /* 1=ERROR, 2=WARNING, 3=SEVERE_ERROR, 4=CONTROL_Y */
        if (on_cond) {
            on_kind = 1;
        } else if (on_tail && (on_cond = AfterScriptWord(on_tail, "WARNING")) != NULL) {
            on_kind = 2;
        } else if (on_tail && (on_cond = AfterScriptWord(on_tail, "SEVERE_ERROR")) != NULL) {
            on_kind = 3;
        } else if (on_tail && (on_cond = AfterScriptWord(on_tail, "CONTROL_Y")) != NULL) {
            on_kind = 4;
        }
        if (on_kind && on_cond) {
            char *tgt_label = (on_kind == 1) ? error_label :
                              (on_kind == 2) ? warning_label :
                              (on_kind == 3) ? severe_label : ctrly_label;
            char *tgt_cmd = (on_kind == 1) ? error_command :
                            (on_kind == 2) ? warning_command :
                            (on_kind == 3) ? severe_command : ctrly_command;
            bool invalid_handler = false;
            const char *goto_tail = AfterScriptWord(on_cond, "GOTO");
            const char *then_tail = AfterScriptWord(on_cond, "THEN");
            if (goto_tail && *goto_tail && strlen(goto_tail) < 64) {
                CopyString(tgt_label, 64, goto_tail);
                tgt_cmd[0] = '\0';
            } else if (then_tail && *then_tail) {
                if (_stricmp(then_tail, "CONTINUE") == 0) {
                    tgt_label[0] = '\0';
                    tgt_cmd[0] = '\0';
                    if (on_kind == 1) ctx->abort_on_error = false;
                } else if (strlen(then_tail) < WCL_MAX_INPUT) {
                    CopyString(tgt_cmd, WCL_MAX_INPUT, then_tail);
                    tgt_label[0] = '\0';
                } else {
                    ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "ON handler is too long");
                    status = 1;
                    ctx->last_status = 1;
                    invalid_handler = true;
                }
            } else {
                ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Use ON <condition> GOTO label or ON <condition> THEN command");
                status = 1;
                ctx->last_status = 1;
                invalid_handler = true;
            }
            if (invalid_handler && ctx->abort_on_error) break;
            continue;
        }

        ctx->last_severity = 'S';
        status = ExecuteCommandLine(ctx, registry, text, true);

        /* Handle READ /END_OF_FILE=label or READ /ERROR=label */
        if (ctx->pending_branch_label[0]) {
            size_t target;
            char branch_lbl[64];
            CopyString(branch_lbl, sizeof(branch_lbl), ctx->pending_branch_label);
            ctx->pending_branch_label[0] = '\0';
            if (FindScriptLabel(lines, line_count, branch_lbl, &target)) {
                pc = target;
                if_depth = 0;
                continue;
            }
        }

        /* Handle ON CONTROL_Y / WARNING / SEVERE_ERROR / ERROR */
        if (ctx->ctrl_y_requested && (ctrly_label[0] || ctrly_command[0])) {
            ctx->ctrl_y_requested = false;
            if (ctrly_label[0]) {
                size_t target;
                char fl[64]; CopyString(fl, sizeof(fl), ctrly_label); ctrly_label[0] = '\0';
                if (FindScriptLabel(lines, line_count, fl, &target)) { pc = target; if_depth = 0; continue; }
            } else if (ctrly_command[0]) {
                char h[WCL_MAX_INPUT]; CopyString(h, sizeof(h), ctrly_command); ctrly_command[0] = '\0';
                ExecuteCommandLine(ctx, registry, h, true);
                continue;
            }
        }
        if (status != 0) {
            char *h_lbl = error_label;
            char *h_cmd = error_command;
            if (ctx->last_severity == 'W' && (warning_label[0] || warning_command[0])) {
                h_lbl = warning_label; h_cmd = warning_command;
            } else if (ctx->last_severity == 'F' && (severe_label[0] || severe_command[0])) {
                h_lbl = severe_label; h_cmd = severe_command;
            }
            if (h_lbl[0]) {
                size_t target;
                char failed_label[64];
                CopyString(failed_label, sizeof(failed_label), h_lbl);
                h_lbl[0] = '\0';
                if (FindScriptLabel(lines, line_count, failed_label, &target)) {
                    pc = target;
                    if_depth = 0;
                    continue;
                }
            } else if (h_cmd[0]) {
                char handler[WCL_MAX_INPUT];
                CopyString(handler, sizeof(handler), h_cmd);
                h_cmd[0] = '\0';
                bool handled;
                bool control_ok = HandleProcedureControl(ctx, lines, line_count, handler, &pc, gosub_return,
                    gosub_if_depth, &gosub_depth, sizeof(gosub_return) / sizeof(gosub_return[0]),
                    &if_depth, &status, &handled);
                if (!control_ok) {
                    status = 1;
                } else if (handled) {
                    continue;
                }
                if (!handled) status = ExecuteCommandLine(ctx, registry, handler, true);
                if (status == 0) continue;
            }
            if (ctx->abort_on_error) break;
        }
    }

    if (if_depth && status == 0 && ctx->running && !ctx->procedure_exit_requested) {
        ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Command procedure ended with an unterminated IF block");
        status = 1;
        ctx->last_status = 1;
    }
    if (while_depth && status == 0 && ctx->running && !ctx->procedure_exit_requested) {
        ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Command procedure ended with an unterminated WHILE block");
        status = 1;
        ctx->last_status = 1;
    }
    if (foreach_depth && status == 0 && ctx->running && !ctx->procedure_exit_requested) {
        ctx->PrintStatus(ctx, 'E', "PROCSYNTAX", "Command procedure ended with an unterminated FOREACH block");
        status = 1;
        ctx->last_status = 1;
    }

    for (int i = 0; i < 8; ++i) {
        if (had_parameter[i]) SetSymbol(ctx, parameter_names[i], old_parameters[i]);
        else DeleteSymbol(ctx, parameter_names[i]);
    }
    if (!CloseProcedureFileChannels(ctx, ctx->script_depth)) {
        ctx->PrintStatus(ctx, 'E', "CLOSEFAIL", "Unable to close one or more procedure file channels cleanly");
        status = 1;
        ctx->last_status = 1;
    }
    ctx->script_depth--;
    ctx->procedure_paths[ctx->script_depth][0] = '\0';
    ctx->abort_on_error = saved_abort_on_error;
    ctx->procedure_exit_requested = saved_exit_request;
    g_active_label_table = saved_label_table;
    g_active_label_count = saved_label_count;
    g_active_label_lines = saved_label_lines;
    free(label_index);
    free(while_stack);
    if (foreach_stack) {
        for (size_t i = 0; i < foreach_depth; ++i) free(foreach_stack[i].items_buf);
        free(foreach_stack);
    }
    free(sub_stack);
    for (size_t i = 0; i < line_count; ++i) free(lines[i]);
    free(lines);
    return status;
}

