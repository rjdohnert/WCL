/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * Interop Commands Module (standalone translation unit)
 *   PS (PowerShell bridge with declarative QualifierSpec metadata)
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "interop.h"

typedef struct PsCommand { struct ICommand base; } PsCommand;

static const QualifierSpec kPsQualifiers[] = {
    { "JSON",   QFLAG_NONE },
    { "LOG",    QFLAG_NEGATABLE },
    { "DRYRUN", QFLAG_NONE }
};

static int PsCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: PS \"powershell-command\" [/JSON] [/LOG] [/DRYRUN]");
        return 1;
    }

    char ps_script[WCL_MAX_INPUT];
    ps_script[0] = '\0';
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] == '/') continue;
        if (ps_script[0]) AppendString(ps_script, sizeof(ps_script), " ");
        AppendString(ps_script, sizeof(ps_script), argv[i]);
    }
    if (quals->HasQualifier(quals, "JSON")) {
        AppendString(ps_script, sizeof(ps_script), " | ConvertTo-Json -Compress");
    }

    char cmd[WCL_MAX_INPUT];
    CopyString(cmd, sizeof(cmd), "powershell.exe -NoProfile -NonInteractive -Command ");
    if (!AppendWindowsArgument(cmd, sizeof(cmd), ps_script)) {
        ctx->PrintStatus(ctx, 'E', "TOOBIG", "PS command line exceeds supported length");
        return 1;
    }
    if (quals->HasQualifier(quals, "DRYRUN")) {
        ReportDryRun(ctx, "execute", cmd);
        return 0;
    }
    if (ctx->verify_image || quals->HasQualifier(quals, "LOG")) {
        printf("  %s\n", cmd);
    }
    return LaunchExternalApplication(ctx, cmd);
}

static const char* PsCmd_GetVerb(ICommand *self) { (void)self; return "PS"; }
static const char* PsCmd_GetSummary(ICommand *self) { (void)self; return "Executes a PowerShell command with optional /JSON output."; }
static const char* PsCmd_GetHelp(ICommand *self) {
    (void)self;
    return "PS \"powershell-command\" [/JSON] [/LOG] [/DRYRUN]\n"
           "  Bridges WCL pipelines to PowerShell for rich Windows object queries.\n"
           "  /JSON    Pipes result through ConvertTo-Json -Compress (pair with F$JSON).\n"
           "  /LOG     Displays the exact powershell.exe invocation.\n"
           "  /DRYRUN  Previews the invocation without running it.";
}

static const ICommandVTable Ps_VTable = {
    { NULL, NULL },
    PsCmd_Execute,
    PsCmd_GetVerb,
    PsCmd_GetSummary,
    PsCmd_GetHelp,
    kPsQualifiers,
    sizeof(kPsQualifiers) / sizeof(kPsQualifiers[0])
};

static const QualifierSpec kSourceQualifiers[] = {
    { "LOG",    QFLAG_NEGATABLE },
    { "DRYRUN", QFLAG_NONE }
};

typedef struct SourceCommand { struct ICommand base; } SourceCommand;

static int SourceCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: SOURCE \"script.bat\" [args...] [/LOG] [/DRYRUN]");
        return 1;
    }
    char path[MAX_PATH];
    if (!ResolveFileSpecification(ctx, argv[1], false, path, sizeof(path))) {
        CopyString(path, sizeof(path), argv[1]);
    }
    char args[WCL_MAX_INPUT] = {0};
    for (int i = 2; i < argc; ++i) {
        if (argv[i][0] == '/') continue;
        if (args[0]) AppendString(args, sizeof(args), " ");
        if (strchr(argv[i], ' ')) {
            AppendString(args, sizeof(args), "\"");
            AppendString(args, sizeof(args), argv[i]);
            AppendString(args, sizeof(args), "\"");
        } else {
            AppendString(args, sizeof(args), argv[i]);
        }
    }

    char temp_dir[MAX_PATH], env_file[MAX_PATH], err_file[MAX_PATH];
    if (!GetTempPathA(sizeof(temp_dir), temp_dir) ||
        !GetTempFileNameA(temp_dir, "wce", 0, env_file) ||
        !GetTempFileNameA(temp_dir, "wcx", 0, err_file)) {
        ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to create temporary file for environment capture");
        return 1;
    }

    char esc_path[MAX_PATH * 2], esc_env[MAX_PATH * 2], esc_err[MAX_PATH * 2];
    const char *srcs[3] = { path, env_file, err_file };
    char *dsts[3] = { esc_path, esc_env, esc_err };
    for (int k = 0; k < 3; ++k) {
        size_t o = 0;
        for (const char *s = srcs[k]; *s && o + 2 < MAX_PATH * 2; ++s) {
            if (*s == '%') { dsts[k][o++] = '%'; dsts[k][o++] = '%'; }
            else dsts[k][o++] = *s;
        }
        dsts[k][o] = '\0';
    }

    char comspec[MAX_PATH] = "C:\\Windows\\System32\\cmd.exe";
    GetEnvironmentVariableA("ComSpec", comspec, sizeof(comspec));
    char cmd[WCL_MAX_INPUT];
    int cn;
    if (args[0]) {
        cn = snprintf(cmd, sizeof(cmd),
            "\"%s\" /c \"call \"%s\" %s >nul 2>\"%s\" && set > \"%s\"\"",
            comspec, esc_path, args, esc_err, esc_env);
    } else {
        cn = snprintf(cmd, sizeof(cmd),
            "\"%s\" /c \"call \"%s\" >nul 2>\"%s\" && set > \"%s\"\"",
            comspec, esc_path, esc_err, esc_env);
    }
    if (cn < 0 || (size_t)cn >= sizeof(cmd)) {
        DeleteFileA(env_file);
        DeleteFileA(err_file);
        ctx->PrintStatus(ctx, 'E', "TOOBIG", "SOURCE command line exceeds supported length");
        return 1;
    }

    if (quals->HasQualifier(quals, "DRYRUN")) {
        DeleteFileA(env_file);
        DeleteFileA(err_file);
        ReportDryRun(ctx, "source environment from", cmd);
        return 0;
    }

    /* Snapshot current environment variable names so removed vars can be unset */
    char *old_names[1024];
    int old_count = 0;
    char *env_block = GetEnvironmentStringsA();
    if (env_block) {
        for (const char *p = env_block; *p && old_count < 1024; p += strlen(p) + 1) {
            if (*p == '=') continue;
            const char *eq = strchr(p, '=');
            if (!eq || eq == p) continue;
            size_t nlen = (size_t)(eq - p);
            char *nm = (char*)malloc(nlen + 1);
            if (nm) {
                memcpy(nm, p, nlen);
                nm[nlen] = '\0';
                old_names[old_count++] = nm;
            }
        }
        FreeEnvironmentStringsA(env_block);
    }

    STARTUPINFOA si; PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        for (int i = 0; i < old_count; ++i) free(old_names[i]);
        DeleteFileA(env_file);
        DeleteFileA(err_file);
        ctx->PrintStatus(ctx, 'E', "OPENIN", "Unable to execute batch script for environment import");
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    if (exit_code != 0) {
        FILE *ef = NULL;
        if (fopen_s(&ef, err_file, "r") == 0 && ef) {
            char eline[1024];
            while (fgets(eline, sizeof(eline), ef)) {
                fputs(eline, stderr);
            }
            fclose(ef);
        }
    }
    DeleteFileA(err_file);

    int imported = 0, removed = 0;
    if (exit_code == 0) {
        bool seen[1024] = {0};
        FILE *f = NULL;
        if (fopen_s(&f, env_file, "r") == 0 && f) {
            char line[8192];
            while (fgets(line, sizeof(line), f)) {
                size_t len = strlen(line);
                while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
                if (line[0] == '=') continue;
                char *eq = strchr(line, '=');
                if (!eq || eq == line) continue;
                *eq = '\0';
                const char *k = line;
                const char *v = eq + 1;
                for (int i = 0; i < old_count; ++i) {
                    if (_stricmp(old_names[i], k) == 0) { seen[i] = true; break; }
                }
                char old_val[8192] = {0};
                DWORD old_len = GetEnvironmentVariableA(k, old_val, sizeof(old_val));
                if (old_len == 0 || strcmp(old_val, v) != 0) {
                    if (SetEnvironmentVariableA(k, v)) imported++;
                }
            }
            fclose(f);
        }
        for (int i = 0; i < old_count; ++i) {
            if (!seen[i]) {
                if (SetEnvironmentVariableA(old_names[i], NULL)) removed++;
            }
        }
    }
    for (int i = 0; i < old_count; ++i) free(old_names[i]);
    DeleteFileA(env_file);

    if (quals->HasQualifier(quals, "LOG")) {
        printf("%%SOURCE-S-IMPORTED, Imported %d, removed %d environment variable(s) from %s\n",
            imported, removed, path);
    }
    return (int)exit_code;
}

static const char* SourceCmd_GetVerb(ICommand *self) { (void)self; return "SOURCE"; }
static const char* SourceCmd_GetSummary(ICommand *self) { (void)self; return "Imports environment variables from a .BAT/.CMD script (e.g., vcvars64.bat)."; }
static const char* SourceCmd_GetHelp(ICommand *self) {
    (void)self;
    return "SOURCE script.bat [/LOG] [/DRYRUN]\n"
           "  Runs script.bat via cmd.exe and imports changed/new environment variables\n"
           "  into the current WCL process (ideal for Visual Studio vcvars64.bat).";
}

static const ICommandVTable Source_VTable = {
    { NULL, NULL },
    SourceCmd_Execute,
    SourceCmd_GetVerb,
    SourceCmd_GetSummary,
    SourceCmd_GetHelp,
    kSourceQualifiers,
    sizeof(kSourceQualifiers) / sizeof(kSourceQualifiers[0])
};

void RegisterInteropCommands(CommandRegistry *registry) {
    static PsCommand ps_cmd = { { &Ps_VTable, 1 } };
    static SourceCommand source_cmd = { { &Source_VTable, 1 } };
    registry->Register(registry, (ICommand*)&ps_cmd);
    registry->Register(registry, (ICommand*)&source_cmd);
}
