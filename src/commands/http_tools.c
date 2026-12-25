/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * HTTP Transfer Commands Module (standalone translation unit)
 *   CURL, WGET (powered by Windows built-in curl.exe; declarative QualifierSpec)
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "http_tools.h"

static bool Http_AppendQuoted(char *buf, size_t cap, const char *arg) {
    if (!buf || !arg) return false;
    if (buf[0] && !AppendString(buf, cap, " ")) return false;
    if (strchr(arg, ' ') && arg[0] != '"') {
        return AppendString(buf, cap, "\"") &&
               AppendString(buf, cap, arg) &&
               AppendString(buf, cap, "\"");
    }
    return AppendString(buf, cap, arg);
}

static int Http_RunOrDryRun(ExecutionContext *ctx, const char *verb,
    const char *cmd_line, QualifierList *quals) {
    if (quals->HasQualifier(quals, "DRYRUN")) {
        char msg[WCL_MAX_INPUT];
        snprintf(msg, sizeof(msg), "%s -> %s", verb, cmd_line);
        ReportDryRun(ctx, "execute", msg);
        return 0;
    }
    if (ctx->verify_image || quals->HasQualifier(quals, "LOG")) {
        printf("  %s\n", cmd_line);
    }
    return LaunchExternalApplication(ctx, cmd_line);
}

static bool Http_FindCurl(char *out_path, size_t cap) {
    if (!out_path || cap == 0) return false;
    DWORD found = SearchPathA(NULL, "curl.exe", NULL, (DWORD)cap, out_path, NULL);
    if (found > 0 && found < cap) return true;

    char sys_cand[MAX_PATH];
    if (GetSystemDirectoryA(sys_cand, sizeof(sys_cand)) > 0) {
        if (AppendString(sys_cand, sizeof(sys_cand), "\\curl.exe")) {
            DWORD attr = GetFileAttributesA(sys_cand);
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                CopyString(out_path, cap, sys_cand);
                return true;
            }
        }
    }
    return false;
}

static void Http_AppendCurlCommon(char *cmd, size_t cap, QualifierList *quals) {
    if (quals->HasQualifier(quals, "INSECURE")) AppendString(cmd, cap, " -k");
    if (quals->HasQualifier(quals, "SILENT")) AppendString(cmd, cap, " -sS");
    if (quals->HasQualifier(quals, "VERBOSE")) AppendString(cmd, cap, " -v");
    if (quals->HasQualifier(quals, "RESUME")) AppendString(cmd, cap, " -C -");
    if (quals->HasQualifier(quals, "TIMEOUT")) {
        const char *tv = quals->GetQualifierValue(quals, "TIMEOUT");
        if (tv && tv[0]) { AppendString(cmd, cap, " --max-time"); Http_AppendQuoted(cmd, cap, tv); }
    }
    if (quals->HasQualifier(quals, "PROXY")) {
        const char *pv = quals->GetQualifierValue(quals, "PROXY");
        if (pv && pv[0]) { AppendString(cmd, cap, " -x"); Http_AppendQuoted(cmd, cap, pv); }
    }
    if (quals->HasQualifier(quals, "USER")) {
        const char *uv = quals->GetQualifierValue(quals, "USER");
        if (uv && uv[0]) { AppendString(cmd, cap, " -u"); Http_AppendQuoted(cmd, cap, uv); }
    }
    for (int i = 0; i < quals->count; ++i) {
        if (MatchesPrefix(quals->items[i].name, "HEADER") && quals->items[i].has_value) {
            AppendString(cmd, cap, " -H");
            Http_AppendQuoted(cmd, cap, quals->items[i].value);
        }
    }
}

static const QualifierSpec kCurlQualifiers[] = {
    { "METHOD",   QFLAG_REQUIRES_VAL },
    { "OUTPUT",   QFLAG_REQUIRES_VAL },
    { "HEADER",   QFLAG_REQUIRES_VAL },
    { "DATA",     QFLAG_REQUIRES_VAL },
    { "USER",     QFLAG_REQUIRES_VAL },
    { "TIMEOUT",  QFLAG_REQUIRES_VAL },
    { "PROXY",    QFLAG_REQUIRES_VAL },
    { "FOLLOW",   QFLAG_NONE },
    { "HEAD",     QFLAG_NONE },
    { "INCLUDE",  QFLAG_NONE },
    { "INSECURE", QFLAG_NONE },
    { "SILENT",   QFLAG_NONE },
    { "VERBOSE",  QFLAG_NONE },
    { "RESUME",   QFLAG_NONE },
    { "LOG",      QFLAG_NEGATABLE },
    { "DRYRUN",   QFLAG_NONE }
};

static const QualifierSpec kWgetQualifiers[] = {
    { "OUTPUT",   QFLAG_REQUIRES_VAL },
    { "HEADER",   QFLAG_REQUIRES_VAL },
    { "USER",     QFLAG_REQUIRES_VAL },
    { "TIMEOUT",  QFLAG_REQUIRES_VAL },
    { "PROXY",    QFLAG_REQUIRES_VAL },
    { "INSECURE", QFLAG_NONE },
    { "SILENT",   QFLAG_NONE },
    { "VERBOSE",  QFLAG_NONE },
    { "RESUME",   QFLAG_NONE },
    { "LOG",      QFLAG_NEGATABLE },
    { "DRYRUN",   QFLAG_NONE }
};

typedef struct CurlCommand { struct ICommand base; } CurlCommand;
typedef struct WgetCommand { struct ICommand base; } WgetCommand;

static int CurlCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG",
            "Usage: CURL \"url\" [/METHOD=verb] [/OUTPUT=file] [/HEADER=\"K: V\"] [/DATA=body] [/FOLLOW] [/DRYRUN]");
        return 1;
    }
    char curl_exe[MAX_PATH];
    if (!Http_FindCurl(curl_exe, sizeof(curl_exe))) {
        if (!quals->HasQualifier(quals, "DRYRUN")) {
            ctx->PrintStatus(ctx, 'E', "NOTOOL", "curl.exe was not found in PATH or System32");
            return 1;
        }
        CopyString(curl_exe, sizeof(curl_exe), "curl.exe");
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    Http_AppendQuoted(cmd, sizeof(cmd), curl_exe);
    if (quals->HasQualifier(quals, "FOLLOW")) AppendString(cmd, sizeof(cmd), " -L");
    if (quals->HasQualifier(quals, "HEAD")) AppendString(cmd, sizeof(cmd), " -I");
    if (quals->HasQualifier(quals, "INCLUDE")) AppendString(cmd, sizeof(cmd), " -i");
    if (quals->HasQualifier(quals, "METHOD")) {
        AppendString(cmd, sizeof(cmd), " -X");
        Http_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "METHOD"));
    }
    if (quals->HasQualifier(quals, "DATA")) {
        AppendString(cmd, sizeof(cmd), " -d");
        Http_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "DATA"));
    }
    if (quals->HasQualifier(quals, "OUTPUT")) {
        AppendString(cmd, sizeof(cmd), " -o");
        Http_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OUTPUT"));
    }
    Http_AppendCurlCommon(cmd, sizeof(cmd), quals);
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') Http_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return Http_RunOrDryRun(ctx, "CURL", cmd, quals);
}

static int WgetCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG",
            "Usage: WGET \"url\" [/OUTPUT=file] [/RESUME] [/HEADER=\"K: V\"] [/TIMEOUT=secs] [/SILENT] [/DRYRUN]");
        return 1;
    }
    char curl_exe[MAX_PATH];
    if (!Http_FindCurl(curl_exe, sizeof(curl_exe))) {
        if (!quals->HasQualifier(quals, "DRYRUN")) {
            ctx->PrintStatus(ctx, 'E', "NOTOOL", "curl.exe was not found in PATH or System32");
            return 1;
        }
        CopyString(curl_exe, sizeof(curl_exe), "curl.exe");
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    Http_AppendQuoted(cmd, sizeof(cmd), curl_exe);
    AppendString(cmd, sizeof(cmd), " -L");
    if (quals->HasQualifier(quals, "OUTPUT")) {
        AppendString(cmd, sizeof(cmd), " -o");
        Http_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OUTPUT"));
    } else {
        AppendString(cmd, sizeof(cmd), " -O");
    }
    Http_AppendCurlCommon(cmd, sizeof(cmd), quals);
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') Http_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return Http_RunOrDryRun(ctx, "WGET", cmd, quals);
}

static const char* CurlCmd_GetVerb(ICommand *self) { (void)self; return "CURL"; }
static const char* CurlCmd_GetSummary(ICommand *self) { (void)self; return "Transfers data from or to HTTP/HTTPS/FTP URLs via curl.exe."; }
static const char* CurlCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CURL \"url\" [/METHOD=GET|POST|PUT|DELETE|PATCH|HEAD] [/OUTPUT=file]\n"
           "     [/HEADER=\"Name: Value\"] [/DATA=text|@file] [/USER=\"u:p\"]\n"
           "     [/TIMEOUT=secs] [/FOLLOW] [/HEAD] [/INCLUDE] [/INSECURE]\n"
           "     [/SILENT] [/VERBOSE] [/RESUME] [/PROXY=url] [/LOG] [/DRYRUN]\n"
           "  Powered by Windows built-in curl.exe.";
}

static const char* WgetCmd_GetVerb(ICommand *self) { (void)self; return "WGET"; }
static const char* WgetCmd_GetSummary(ICommand *self) { (void)self; return "Downloads files from HTTP/HTTPS/FTP URLs (powered by curl.exe)."; }
static const char* WgetCmd_GetHelp(ICommand *self) {
    (void)self;
    return "WGET \"url\" [/OUTPUT=file] [/RESUME] [/HEADER=\"Name: Value\"] [/USER=\"u:p\"]\n"
           "     [/TIMEOUT=secs] [/INSECURE] [/SILENT] [/VERBOSE] [/PROXY=url] [/LOG] [/DRYRUN]\n"
           "  Follows redirects automatically and saves to the remote filename unless /OUTPUT is given.";
}

static const ICommandVTable Curl_VTable = {
    { NULL, NULL }, CurlCmd_Execute, CurlCmd_GetVerb, CurlCmd_GetSummary, CurlCmd_GetHelp,
    kCurlQualifiers, sizeof(kCurlQualifiers) / sizeof(kCurlQualifiers[0])
};

static const ICommandVTable Wget_VTable = {
    { NULL, NULL }, WgetCmd_Execute, WgetCmd_GetVerb, WgetCmd_GetSummary, WgetCmd_GetHelp,
    kWgetQualifiers, sizeof(kWgetQualifiers) / sizeof(kWgetQualifiers[0])
};

void RegisterHttpToolCommands(CommandRegistry *registry) {
    static CurlCommand curl_cmd = { { &Curl_VTable, 1 } };
    static WgetCommand wget_cmd = { { &Wget_VTable, 1 } };
    registry->Register(registry, (ICommand*)&curl_cmd);
    registry->Register(registry, (ICommand*)&wget_cmd);
}
