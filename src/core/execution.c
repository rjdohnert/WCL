#include "../include/wcl_internal.h"
#include "../commands/dcl_extended.h"
#include <fcntl.h>
#include <share.h>
#include <sys/stat.h>

typedef struct CommandRedirects {
    char cmd[WCL_MAX_INPUT];
    char stdin_file[MAX_PATH];
    char stdout_file[MAX_PATH];
    bool stdout_append;
    char stderr_file[MAX_PATH];
    bool stderr_append;
    bool stderr_to_stdout;
} CommandRedirects;

static bool ShouldAutoPipe(const char *command, CommandRegistry *registry, ExecutionContext *ctx) {
    if (!command || !command[0]) return false;
    bool in_quotes = false;
    bool has_spaced_pipe = false;
    bool has_tight_pipe = false;
    for (size_t i = 0; command[i]; ++i) {
        if (command[i] == '"') {
            in_quotes = !in_quotes;
            continue;
        }
        if (in_quotes) continue;
        if (command[i] == '|') {
            bool prev_pipe = (i > 0 && command[i - 1] == '|');
            bool next_pipe = (command[i + 1] == '|');
            if (!prev_pipe && !next_pipe) {
                bool prev_space = (i > 0 && isspace((unsigned char)command[i - 1]));
                bool next_space = (command[i + 1] != '\0' && isspace((unsigned char)command[i + 1]));
                if (prev_space || next_space) {
                    has_spaced_pipe = true;
                    break;
                }
                has_tight_pipe = true;
            }
        }
    }
    if (has_spaced_pipe) return true;
    if (!has_tight_pipe) return false;

    /* For unspaced '|' (e.g. directory|wc vs meta.bat a|echo), only treat it as
       a pipeline when the first token is a built-in command or symbol alias. */
    char first_tok[MAX_PATH] = {0};
    const char *fp = command;
    while (*fp && isspace((unsigned char)*fp)) fp++;
    bool fq = (*fp == '"');
    if (fq) fp++;
    size_t fl = 0;
    while (*fp && (fq ? *fp != '"' : (!isspace((unsigned char)*fp) && *fp != '/' && *fp != '|')) && fl + 1 < sizeof(first_tok)) {
        first_tok[fl++] = *fp++;
    }
    first_tok[fl] = '\0';
    if (!first_tok[0]) return false;
    bool ambig = false;
    if (registry && (registry->Resolve(registry, first_tok, &ambig) != NULL || ambig)) {
        return true;
    }
    if (ctx && GetSymbol(ctx, first_tok) != NULL) {
        return true;
    }
    return false;
}

static void ParseRedirections(const char *input, CommandRedirects *r) {
    memset(r, 0, sizeof(*r));
    size_t out_pos = 0;
    bool in_quotes = false;
    for (size_t i = 0; input[i]; ) {
        if (input[i] == '"') {
            in_quotes = !in_quotes;
            if (out_pos + 1 < sizeof(r->cmd)) r->cmd[out_pos++] = input[i];
            i++;
            continue;
        }
        if (!in_quotes) {
            bool is_2_to_1 = (input[i] == '2' && input[i+1] == '>' && input[i+2] == '&' && input[i+3] == '1' &&
                              (i == 0 || isspace((unsigned char)input[i-1])));
            if (is_2_to_1) {
                r->stderr_to_stdout = true;
                i += 4;
                continue;
            }
            bool is_err_redir = (input[i] == '2' && input[i+1] == '>' &&
                                 (i == 0 || isspace((unsigned char)input[i-1])));
            bool is_out_redir = (input[i] == '>');
            bool is_in_redir = (input[i] == '<');
            if (is_err_redir || is_out_redir || is_in_redir) {
                bool append = false;
                if (is_err_redir) {
                    i += 2;
                    if (input[i] == '>') { append = true; i++; }
                } else if (is_out_redir) {
                    i++;
                    if (input[i] == '>') { append = true; i++; }
                } else {
                    i++;
                }
                while (input[i] && isspace((unsigned char)input[i])) i++;
                bool fquoted = (input[i] == '"');
                if (fquoted) i++;
                char target[MAX_PATH];
                size_t tlen = 0;
                while (input[i] && (fquoted ? input[i] != '"' : !isspace((unsigned char)input[i]))) {
                    if (tlen + 1 < sizeof(target)) target[tlen++] = input[i];
                    i++;
                }
                if (fquoted && input[i] == '"') i++;
                target[tlen] = '\0';
                if (target[0]) {
                    if (is_err_redir) {
                        CopyString(r->stderr_file, sizeof(r->stderr_file), target);
                        r->stderr_append = append;
                    } else if (is_out_redir) {
                        CopyString(r->stdout_file, sizeof(r->stdout_file), target);
                        r->stdout_append = append;
                    } else {
                        CopyString(r->stdin_file, sizeof(r->stdin_file), target);
                    }
                }
                continue;
            }
        }
        if (out_pos + 1 < sizeof(r->cmd)) r->cmd[out_pos++] = input[i];
        i++;
    }
    r->cmd[out_pos] = '\0';
    while (out_pos > 0 && isspace((unsigned char)r->cmd[out_pos - 1])) {
        r->cmd[--out_pos] = '\0';
    }
}

static bool EndsWithIgnoreCase(const char *str, const char *suffix) {
    if (!str || !suffix) return false;
    size_t slen = strlen(str);
    size_t suflen = strlen(suffix);
    if (slen < suflen) return false;
    return _stricmp(str + slen - suflen, suffix) == 0;
}

static void EscapeCmdArgs(const char *raw_cmd, char *out, size_t cap) {
    size_t i = 0, o = 0;
    while (raw_cmd[i] && isspace((unsigned char)raw_cmd[i])) i++;
    /* Copy first token (script path) verbatim */
    bool first_quoted = (raw_cmd[i] == '"');
    if (first_quoted && o + 1 < cap) out[o++] = raw_cmd[i++];
    while (raw_cmd[i] && (first_quoted ? raw_cmd[i] != '"' : !isspace((unsigned char)raw_cmd[i]))) {
        if (o + 1 < cap) out[o++] = raw_cmd[i++];
        else i++;
    }
    if (first_quoted && raw_cmd[i] == '"' && o + 1 < cap) out[o++] = raw_cmd[i++];

    /* Escape cmd.exe metacharacters in remaining arguments.
     * Note: cmd.exe /c expands %VAR% even inside double quotes. */
    bool in_quote = false;
    while (raw_cmd[i] && o + 2 < cap) {
        char ch = raw_cmd[i++];
        if (ch == '"') {
            in_quote = !in_quote;
            out[o++] = ch;
        } else if (ch == '%') {
            out[o++] = '%';
            out[o++] = '%';
        } else if (!in_quote && (ch == '&' || ch == '|' || ch == '^' ||
                                 ch == '<' || ch == '>' || ch == '(' ||
                                 ch == ')' || ch == '!')) {
            out[o++] = '^';
            out[o++] = ch;
        } else {
            out[o++] = ch;
        }
    }
    out[o] = '\0';
}

bool WrapScriptCommand(const char *raw_cmd, char *wrapped, size_t cap) {
    const char *p = raw_cmd;
    while (*p && isspace((unsigned char)*p)) p++;
    bool quoted = (*p == '"');
    if (quoted) p++;
    char first_tok[MAX_PATH];
    size_t len = 0;
    while (*p && (quoted ? *p != '"' : !isspace((unsigned char)*p)) && len + 1 < sizeof(first_tok)) {
        first_tok[len++] = *p++;
    }
    first_tok[len] = '\0';
    if (!first_tok[0]) return false;

    bool is_bat = EndsWithIgnoreCase(first_tok, ".bat") || EndsWithIgnoreCase(first_tok, ".cmd");
    bool is_ps1 = EndsWithIgnoreCase(first_tok, ".ps1");

    const char *base_name = first_tok;
    for (const char *bp = first_tok; *bp; ++bp) {
        if (*bp == '\\' || *bp == '/') base_name = bp + 1;
    }

    char resolved[MAX_PATH];
    if (!is_bat && !is_ps1 && !strchr(base_name, '.')) {
        char pathext[512] = ".COM;.EXE;.BAT;.CMD;.PS1";
        GetEnvironmentVariableA("PATHEXT", pathext, sizeof(pathext));
        char *sctx = NULL;
        for (char *ext = strtok_s(pathext, ";", &sctx); ext; ext = strtok_s(NULL, ";", &sctx)) {
            if (!ext[0]) continue;
            if (SearchPathA(NULL, first_tok, ext, sizeof(resolved), resolved, NULL) > 0) {
                if (_stricmp(ext, ".exe") == 0 || _stricmp(ext, ".com") == 0) {
                    return false; /* native executable wins */
                }
                if (_stricmp(ext, ".ps1") == 0) {
                    is_ps1 = true;
                } else {
                    is_bat = true; /* .bat, .cmd, and other PATHEXT entries via cmd.exe /c */
                }
                break;
            }
        }
        if (!is_bat && !is_ps1 &&
            SearchPathA(NULL, first_tok, ".ps1", sizeof(resolved), resolved, NULL) > 0) {
            is_ps1 = true;
        }
    }

    if (is_bat) {
        char comspec[MAX_PATH] = "C:\\Windows\\System32\\cmd.exe";
        GetEnvironmentVariableA("ComSpec", comspec, sizeof(comspec));
        char escaped[WCL_MAX_INPUT];
        EscapeCmdArgs(raw_cmd, escaped, sizeof(escaped));
        /* Double-quote wrapper preserves quoted script path AND quoted arguments under cmd.exe /c */
        int n = snprintf(wrapped, cap, "\"%s\" /c \"%s\"", comspec, escaped);
        return (n > 0 && (size_t)n < cap);
    }
    if (is_ps1) {
        int n;
        if (!quoted && strchr(first_tok, ' ')) {
            n = snprintf(wrapped, cap, "powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"%s\"%s", first_tok, p);
        } else {
            n = snprintf(wrapped, cap, "powershell.exe -NoProfile -ExecutionPolicy Bypass -File %s", raw_cmd);
        }
        return (n > 0 && (size_t)n < cap);
    }
    return false;
}

int LaunchExternalApplication(ExecutionContext *ctx, const char *command) {
    char command_line[WCL_MAX_INPUT];
    if (!WrapScriptCommand(command, command_line, sizeof(command_line))) {
        CopyString(command_line, sizeof(command_line), command);
    }

    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    ZeroMemory(&process, sizeof(process));

    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
    BOOL inherit = FALSE;
    if (hIn != INVALID_HANDLE_VALUE && hOut != INVALID_HANDLE_VALUE && hErr != INVALID_HANDLE_VALUE) {
        SetHandleInformation(hIn, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        SetHandleInformation(hOut, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        SetHandleInformation(hErr, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        startup.dwFlags |= STARTF_USESTDHANDLES;
        startup.hStdInput = hIn;
        startup.hStdOutput = hOut;
        startup.hStdError = hErr;
        inherit = TRUE;
    }

    if (!CreateProcessA(NULL, command_line, NULL, NULL, inherit, 0, NULL, NULL,
        &startup, &process)) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ||
            error == ERROR_INVALID_NAME) {
            ctx->PrintStatus(ctx, 'E', "IVVERB", "Unknown command or application not found in the Windows search path");
        } else {
            char message[128];
            snprintf(message, sizeof(message), "Unable to launch application (Windows error %lu)",
                (unsigned long)error);
            ctx->PrintStatus(ctx, 'E', "APPFAIL", message);
        }
        return 1;
    }

    /* Ignore Ctrl-C in WCL parent while child runs so Ctrl-C interrupts child instead */
    SetConsoleCtrlHandler(NULL, TRUE);
    DWORD wait_result = WaitForSingleObject(process.hProcess, INFINITE);
    SetConsoleCtrlHandler(NULL, FALSE);
    DWORD exit_code = 1;
    BOOL have_exit_code = wait_result == WAIT_OBJECT_0 &&
        GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    if (!have_exit_code) {
        ctx->PrintStatus(ctx, 'E', "APPFAIL", "Unable to retrieve application completion status");
        return 1;
    }
    return (int)exit_code;
}

int ExecuteCommandLine(ExecutionContext *ctx, CommandRegistry *registry, const char *line, bool from_script) {
    char source[WCL_MAX_INPUT];
    char expanded[WCL_MAX_INPUT];
    CopyString(source, sizeof(source), line);
    char *command = TrimWhitespace(source);
    if (from_script && command[0] == '$') {
        command++;
        command = TrimWhitespace(command);
        if (command[0] == '!') return 0;
    }
    if (!command[0]) return 0;

    bool assignment = false;
    if (!TryAssignSymbol(ctx, command, &assignment)) {
        ctx->PrintStatus(ctx, 'E', "SYMBOLFAIL", "Invalid symbol assignment or undefined symbol");
        ctx->last_status = 1;
        return 1;
    }
    if (assignment) {
        ctx->last_status = 0;
        return 0;
    }
    if (!ExpandSymbols(ctx, command, expanded, sizeof(expanded))) {
        ctx->PrintStatus(ctx, 'E', "UNDEFSYM", "Undefined symbol or expanded command exceeds the supported length");
        ctx->last_status = 1;
        return 1;
    }

    char *expanded_command = TrimWhitespace(expanded);
    if (expanded_command[0] == '@') {
        int parameter_count = 0;
        char *parameters[8];
        char file_spec[MAX_PATH];
        if (!ParseProcedureInvocation(expanded_command + 1, file_spec, sizeof(file_spec),
            &parameter_count, parameters)) {
            ctx->PrintStatus(ctx, 'E', "ATFAIL", "Invalid command procedure invocation");
            for (int i = 0; i < parameter_count; ++i) free(parameters[i]);
            ctx->last_status = 1;
            return 1;
        }
        int status = ExecuteProcedure(ctx, registry, file_spec, parameter_count, parameters);
        for (int i = 0; i < parameter_count; ++i) free(parameters[i]);
        ctx->last_status = (DWORD)status;
        return status;
    }

    /* Direct .WCL script execution (without requiring leading '@') */
    {
        const char *p = expanded_command;
        bool q = (*p == '"'); if (q) p++;
        char tok0[MAX_PATH]; size_t tlen = 0;
        while (*p && (q ? *p != '"' : !isspace((unsigned char)*p)) && tlen + 1 < sizeof(tok0)) tok0[tlen++] = *p++;
        tok0[tlen] = '\0';
        if (EndsWithIgnoreCase(tok0, ".wcl")) {
            int parameter_count = 0;
            char *parameters[8];
            char file_spec[MAX_PATH];
            if (!ParseProcedureInvocation(expanded_command, file_spec, sizeof(file_spec),
                &parameter_count, parameters)) {
                ctx->PrintStatus(ctx, 'E', "ATFAIL", "Invalid .WCL script invocation");
                for (int i = 0; i < parameter_count; ++i) free(parameters[i]);
                ctx->last_status = 1;
                return 1;
            }
            int status = ExecuteProcedure(ctx, registry, file_spec, parameter_count, parameters);
            for (int i = 0; i < parameter_count; ++i) free(parameters[i]);
            ctx->last_status = (DWORD)status;
            return status;
        }
    }

    /* Check for shell redirections and pipelines (PIPE verb or unquoted '|') */
    CommandRedirects redir;
    memset(&redir, 0, sizeof(redir));
    bool is_pipe_verb = (_strnicmp(expanded_command, "PIPE", 4) == 0 &&
                         (expanded_command[4] == '\0' ||
                          isspace((unsigned char)expanded_command[4]) ||
                          expanded_command[4] == '/'));
    if (is_pipe_verb) {
        int status = ExecutePipelineLine(ctx, registry, expanded_command + 4);
        ctx->last_status = (DWORD)status;
        return status;
    }
    if (ShouldAutoPipe(expanded_command, registry, ctx)) {
        int status = ExecutePipelineLine(ctx, registry, expanded_command);
        ctx->last_status = (DWORD)status;
        return status;
    }
    bool consumed_user_out = false, consumed_user_err = false, consumed_user_in = false;
    bool is_define_or_assign = (_strnicmp(expanded_command, "DEFINE", 6) == 0 && isspace((unsigned char)expanded_command[6])) ||
                               (_strnicmp(expanded_command, "ASSIGN", 6) == 0 && isspace((unsigned char)expanded_command[6]));

    if (!is_pipe_verb) {
        ParseRedirections(expanded_command, &redir);
        expanded_command = TrimWhitespace(redir.cmd);
    }

    /* Apply one-shot DEFINE/USER SYS$OUTPUT / SYS$ERROR / SYS$INPUT redirection */
    if (!is_define_or_assign && !is_pipe_verb) {
        if (!redir.stdout_file[0] && ctx->user_sys_output[0]) {
            CopyString(redir.stdout_file, sizeof(redir.stdout_file), ctx->user_sys_output);
            ctx->user_sys_output[0] = '\0';
            consumed_user_out = true;
        }
        if (!redir.stderr_file[0] && !redir.stderr_to_stdout && ctx->user_sys_error[0]) {
            CopyString(redir.stderr_file, sizeof(redir.stderr_file), ctx->user_sys_error);
            ctx->user_sys_error[0] = '\0';
            consumed_user_err = true;
        }
        if (!redir.stdin_file[0] && ctx->user_sys_input[0]) {
            CopyString(redir.stdin_file, sizeof(redir.stdin_file), ctx->user_sys_input);
            ctx->user_sys_input[0] = '\0';
            consumed_user_in = true;
        }
    }
    (void)consumed_user_out; (void)consumed_user_err; (void)consumed_user_in;

    int saved_stdin = -1, saved_stdout = -1, saved_stderr = -1;
    HANDLE orig_hIn = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE orig_hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE orig_hErr = GetStdHandle(STD_ERROR_HANDLE);

    if (redir.stdin_file[0]) {
        int fd = -1;
        if (_sopen_s(&fd, redir.stdin_file, _O_RDONLY | _O_TEXT, _SH_DENYNO, 0) == 0 && fd != -1) {
            saved_stdin = _dup(0);
            _dup2(fd, 0);
            _close(fd);
            SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0));
        } else {
            ctx->PrintStatus(ctx, 'E', "FNF", "Unable to open redirected input file");
            ctx->last_status = 1;
            return 1;
        }
    }
    if (redir.stdout_file[0]) {
        int flags = _O_WRONLY | _O_CREAT | _O_TEXT | (redir.stdout_append ? _O_APPEND : _O_TRUNC);
        int fd = -1;
        if (_sopen_s(&fd, redir.stdout_file, flags, _SH_DENYNO, _S_IREAD | _S_IWRITE) == 0 && fd != -1) {
            fflush(stdout);
            saved_stdout = _dup(1);
            _dup2(fd, 1);
            _close(fd);
            SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1));
        } else {
            if (saved_stdin != -1) { _dup2(saved_stdin, 0); _close(saved_stdin); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
            ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open redirected output file");
            ctx->last_status = 1;
            return 1;
        }
    }
    if (redir.stderr_to_stdout) {
        fflush(stderr);
        saved_stderr = _dup(2);
        _dup2(1, 2);
        SetStdHandle(STD_ERROR_HANDLE, GetStdHandle(STD_OUTPUT_HANDLE));
    } else if (redir.stderr_file[0]) {
        int flags = _O_WRONLY | _O_CREAT | _O_TEXT | (redir.stderr_append ? _O_APPEND : _O_TRUNC);
        int fd = -1;
        if (_sopen_s(&fd, redir.stderr_file, flags, _SH_DENYNO, _S_IREAD | _S_IWRITE) == 0 && fd != -1) {
            fflush(stderr);
            saved_stderr = _dup(2);
            _dup2(fd, 2);
            _close(fd);
            SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2));
        } else {
            if (saved_stdout != -1) { _dup2(saved_stdout, 1); _close(saved_stdout); SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1)); }
            if (saved_stdin != -1) { _dup2(saved_stdin, 0); _close(saved_stdin); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
            ctx->PrintStatus(ctx, 'E', "OPENERR", "Unable to open redirected error file");
            ctx->last_status = 1;
            return 1;
        }
    }

    /* External command fast-path: if verb is neither a built-in nor a symbol alias,
       pass raw command line straight through so unquoted /switches (e.g. my.bat /verbose,
       cmd /c echo hi) are preserved verbatim. */
    {
        char first_tok[MAX_PATH] = {0};
        const char *fp = expanded_command;
        bool fq = (*fp == '"');
        if (fq) fp++;
        size_t fl = 0;
        while (*fp && (fq ? *fp != '"' : (!isspace((unsigned char)*fp) && *fp != '/')) && fl + 1 < sizeof(first_tok)) {
            first_tok[fl++] = *fp++;
        }
        first_tok[fl] = '\0';
        bool first_ambig = false;
        if (first_tok[0] &&
            !registry->Resolve(registry, first_tok, &first_ambig) &&
            !first_ambig &&
            !GetSymbol(ctx, first_tok)) {
            int ext_status = LaunchExternalApplication(ctx, expanded_command);
            fflush(stdout); fflush(stderr);
            if (saved_stderr != -1) { _dup2(saved_stderr, 2); _close(saved_stderr); SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2)); }
            if (saved_stdout != -1) { _dup2(saved_stdout, 1); _close(saved_stdout); SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1)); }
            if (saved_stdin != -1) { _dup2(saved_stdin, 0); _close(saved_stdin); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
            ctx->last_status = (DWORD)ext_status;
            return ext_status;
        }
    }

    int argc = 0;
    char *argv[WCL_MAX_ARGS];
    QualifierList quals;
    QualifierList_Init(&quals);
    if (!ParseCommandLine(expanded_command, &argc, argv, &quals)) {
        ctx->PrintStatus(ctx, 'E', "SYNTAX", "Invalid or oversized command line");
        for (int i = 0; i < argc; ++i) free(argv[i]);
        fflush(stdout); fflush(stderr);
        if (saved_stderr != -1) { _dup2(saved_stderr, 2); _close(saved_stderr); SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2)); }
        if (saved_stdout != -1) { _dup2(saved_stdout, 1); _close(saved_stdout); SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1)); }
        if (saved_stdin != -1) { _dup2(saved_stdin, 0); _close(saved_stdin); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
        ctx->last_status = 1;
        return 1;
    }
    if (argc == 0) {
        fflush(stdout); fflush(stderr);
        if (saved_stderr != -1) { _dup2(saved_stderr, 2); _close(saved_stderr); SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2)); }
        if (saved_stdout != -1) { _dup2(saved_stdout, 1); _close(saved_stdout); SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1)); }
        if (saved_stdin != -1) { _dup2(saved_stdin, 0); _close(saved_stdin); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
        return 0;
    }

    bool ambiguous = false;
    ICommand *cmd = registry->Resolve(registry, argv[0], &ambiguous);
    int status;
    if (ambiguous) {
        ctx->PrintStatus(ctx, 'E', "AMBCMD", "Ambiguous command verb - supply more characters");
        status = 1;
    } else if (!cmd) {
        const char *alias = GetSymbol(ctx, argv[0]);
        if (alias && alias[0]) {
            const char *p = expanded_command;
            while (*p && isspace((unsigned char)*p)) p++;
            while (*p && !isspace((unsigned char)*p) && *p != '/') p++;
            while (*p && isspace((unsigned char)*p)) p++;

            char alias_line[WCL_MAX_INPUT];
            if (*p) {
                snprintf(alias_line, sizeof(alias_line), "%s %s", alias, p);
            } else {
                snprintf(alias_line, sizeof(alias_line), "%s", alias);
            }
            for (int i = 0; i < argc; ++i) free(argv[i]);

            static int alias_depth = 0;
            if (alias_depth < 8) {
                alias_depth++;
                status = ExecuteCommandLine(ctx, registry, alias_line, from_script);
                alias_depth--;
            } else {
                ctx->PrintStatus(ctx, 'E', "RECURSION", "Alias recursion limit exceeded");
                ctx->last_status = 1;
                status = 1;
            }
            fflush(stdout); fflush(stderr);
            if (saved_stderr != -1) { _dup2(saved_stderr, 2); _close(saved_stderr); SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2)); }
            if (saved_stdout != -1) { _dup2(saved_stdout, 1); _close(saved_stdout); SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1)); }
            if (saved_stdin != -1) { _dup2(saved_stdin, 0); _close(saved_stdin); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
            return status;
        }
        status = LaunchExternalApplication(ctx, expanded_command);
    } else if (!QualifierList_Validate(&quals, cmd, ctx, argc, argv)) {
        status = 1;
    } else {
        status = cmd->vptr->Execute(cmd, ctx, argc, argv, &quals);
    }
    for (int i = 0; i < argc; ++i) free(argv[i]);
    fflush(stdout); fflush(stderr);
    if (saved_stderr != -1) { _dup2(saved_stderr, 2); _close(saved_stderr); SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(2)); }
    if (saved_stdout != -1) { _dup2(saved_stdout, 1); _close(saved_stdout); SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1)); }
    if (saved_stdin != -1) { _dup2(saved_stdin, 0); _close(saved_stdin); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
    ctx->last_status = (DWORD)status;
    return status;
}

/* ----------------------------------------------------------------------------
 * Shell-Free Process Output Capture Helper
 * ---------------------------------------------------------------------------- */

bool WclRunCapture(const char *app_path, const char *command_line,
                   bool merge_stderr, char *output, size_t output_capacity,
                   DWORD *exit_code) {
    if (output && output_capacity > 0) output[0] = '\0';
    if (exit_code) *exit_code = 1;
    if (!command_line || !command_line[0]) return false;

    char *cmd_buf = _strdup(command_line);
    if (!cmd_buf) return false;

    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE read_pipe = NULL;
    HANDLE write_pipe = NULL;
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0) ||
        !SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0)) {
        if (read_pipe) CloseHandle(read_pipe);
        if (write_pipe) CloseHandle(write_pipe);
        free(cmd_buf);
        return false;
    }

    HANDLE null_in = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE null_err = INVALID_HANDLE_VALUE;
    if (!merge_stderr) {
        null_err = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (null_in == INVALID_HANDLE_VALUE || (!merge_stderr && null_err == INVALID_HANDLE_VALUE)) {
        if (null_in != INVALID_HANDLE_VALUE) CloseHandle(null_in);
        if (null_err != INVALID_HANDLE_VALUE) CloseHandle(null_err);
        CloseHandle(read_pipe);
        CloseHandle(write_pipe);
        free(cmd_buf);
        return false;
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = null_in;
    si.hStdOutput = write_pipe;
    si.hStdError = merge_stderr ? write_pipe : null_err;
    ZeroMemory(&pi, sizeof(pi));

    BOOL created = CreateProcessA(app_path, cmd_buf, NULL, NULL, TRUE,
                                  CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(null_in);
    if (null_err != INVALID_HANDLE_VALUE) CloseHandle(null_err);
    CloseHandle(write_pipe);
    free(cmd_buf);

    if (!created) {
        CloseHandle(read_pipe);
        return false;
    }

    size_t written = 0;
    char buf[2048];
    DWORD bytes_read = 0;
    for (;;) {
        if (!ReadFile(read_pipe, buf, sizeof(buf), &bytes_read, NULL)) break;
        if (bytes_read == 0) break;
        if (output && output_capacity > 1 && written < output_capacity - 1) {
            size_t avail = output_capacity - written - 1;
            size_t n = bytes_read < avail ? bytes_read : avail;
            memcpy(output + written, buf, n);
            written += n;
            output[written] = '\0';
        }
    }
    CloseHandle(read_pipe);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (exit_code) *exit_code = code;
    return true;
}

/* ----------------------------------------------------------------------------
 * Entry Point and Main Interactive Loop
 * ---------------------------------------------------------------------------- */
