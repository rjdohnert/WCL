/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * DCL Developer Tools Module
 *   CC, CXX, FORTRAN, MACRO, LINK, LIBRARY, DEBUG, MMS, RESOURCE,
 *   FORMAT, TIDY, CMS
 *
 * Auto-locates LLVM/Clang (PATH or C:\Program Files\LLVM\bin),
 * VS Build Tools (nmake.exe, cl.exe, link.exe, lib.exe, dumpbin.exe),
 * and Git (for CMS).
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "devtools.h"

/* Helper: locate an executable in PATH, C:\Program Files\LLVM\bin, or VS Build Tools */
bool DevTools_FindTool(const char *exe_name, bool prefer_msvc, char *out_path, size_t cap) {
    if (!exe_name || !out_path || cap == 0) return false;
    out_path[0] = '\0';

    /* 1. Try LLVM bin when not preferring MSVC */
    if (!prefer_msvc) {
        char llvm_cand[MAX_PATH];
        snprintf(llvm_cand, sizeof(llvm_cand), "C:\\Program Files\\LLVM\\bin\\%s", exe_name);
        DWORD attr = GetFileAttributesA(llvm_cand);
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            CopyString(out_path, cap, llvm_cand);
            return true;
        }
    }

    /* 2. Search PATH via SearchPathA */
    DWORD found = SearchPathA(NULL, exe_name, NULL, (DWORD)cap, out_path, NULL);
    if (found > 0 && found < cap) return true;

    /* 3. Search VS Build Tools MSVC bin directories (newest first if possible) */
    const char *vs_roots[] = {
        "C:\\Program Files (x86)\\Microsoft Visual Studio\\18\\BuildTools\\VC\\Tools\\MSVC",
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Tools\\MSVC",
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Tools\\MSVC",
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\Professional\\VC\\Tools\\MSVC",
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\Enterprise\\VC\\Tools\\MSVC",
        "C:\\Program Files (x86)\\Microsoft Visual Studio\\2019\\BuildTools\\VC\\Tools\\MSVC",
        NULL
    };
    for (int r = 0; vs_roots[r]; ++r) {
        char pattern[MAX_PATH];
        snprintf(pattern, sizeof(pattern), "%s\\*", vs_roots[r]);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != '.') {
                char cand[MAX_PATH];
                snprintf(cand, sizeof(cand), "%s\\%s\\bin\\HostX64\\x64\\%s", vs_roots[r], fd.cFileName, exe_name);
                DWORD attr = GetFileAttributesA(cand);
                if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    CopyString(out_path, cap, cand);
                    /* keep iterating to pick later versions */
                }
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
        if (out_path[0]) return true;
    }

    /* 4. Final fallback: LLVM bin even if prefer_msvc was true */
    if (prefer_msvc) {
        char llvm_cand[MAX_PATH];
        snprintf(llvm_cand, sizeof(llvm_cand), "C:\\Program Files\\LLVM\\bin\\%s", exe_name);
        DWORD attr = GetFileAttributesA(llvm_cand);
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            CopyString(out_path, cap, llvm_cand);
            return true;
        }
    }
    return false;
}

bool DevTools_AppendQuoted(char *buf, size_t cap, const char *arg) {
    if (!buf || !arg) return false;
    if (buf[0] && !AppendString(buf, cap, " ")) return false;
    if (strchr(arg, ' ') && arg[0] != '"') {
        return AppendString(buf, cap, "\"") &&
               AppendString(buf, cap, arg) &&
               AppendString(buf, cap, "\"");
    }
    return AppendString(buf, cap, arg);
}

int DevTools_RunOrDryRun(ExecutionContext *ctx, const char *verb,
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

/* ----------------------------------------------------------------------------
 * Shared compiler helper for CC and CXX
 * ---------------------------------------------------------------------------- */
static int DevTools_CompileCxx(ExecutionContext *ctx, const char *verb, bool is_cpp,
    int argc, char **argv, QualifierList *quals) {
    if (argc < 2) {
        char msg[128];
        snprintf(msg, sizeof(msg), "Usage: %s source-file [...] [/OBJECT=file] [/INCLUDE=dir] [/DEFINE=sym] [/OPTIMIZE] [/DEBUG]", verb);
        ctx->PrintStatus(ctx, 'E', "INSFARG", msg);
        return 1;
    }
    bool msvc = quals->HasQualifier(quals, "MSVC");
    char tool[MAX_PATH];
    const char *primary = msvc ? "cl.exe" : (is_cpp ? "clang++.exe" : "clang.exe");
    if (!DevTools_FindTool(primary, msvc, tool, sizeof(tool))) {
        char msg[128];
        snprintf(msg, sizeof(msg), "Compiler %s was not found in LLVM bin, VS Build Tools, or PATH", primary);
        ctx->PrintStatus(ctx, 'E', "NOTOOL", msg);
        return 1;
    }

    char cmd[WCL_MAX_INPUT];
    cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);

    bool is_cl = (strstr(tool, "cl.exe") != NULL && strstr(tool, "clang.exe") == NULL && strstr(tool, "clang++.exe") == NULL);
    if (is_cl) {
        AppendString(cmd, sizeof(cmd), " /nologo");
        if (quals->HasQualifier(quals, "PREPROCESS")) AppendString(cmd, sizeof(cmd), " /E");
        else if (quals->HasQualifier(quals, "OBJECT")) AppendString(cmd, sizeof(cmd), " /c");
        if (quals->HasQualifier(quals, "OPTIMIZE")) AppendString(cmd, sizeof(cmd), " /O2");
        if (quals->HasQualifier(quals, "NOOPTIMIZE")) AppendString(cmd, sizeof(cmd), " /Od");
        if (quals->HasQualifier(quals, "DEBUG")) AppendString(cmd, sizeof(cmd), " /Zi");
    if (quals->HasQualifier(quals, "LIST")) {
        AppendString(cmd, sizeof(cmd), " /Fl");
    }
        if (quals->HasQualifier(quals, "WARNINGS")) AppendString(cmd, sizeof(cmd), " /W4");
        if (quals->HasQualifier(quals, "STANDARD")) {
            char f[64];
            snprintf(f, sizeof(f), " /std:%s", quals->GetQualifierValue(quals, "STANDARD"));
            AppendString(cmd, sizeof(cmd), f);
        }
        if (quals->HasQualifier(quals, "OBJECT")) {
            char f[MAX_PATH + 8];
            snprintf(f, sizeof(f), "/Fo%s", quals->GetQualifierValue(quals, "OBJECT"));
            DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        }
        if (quals->HasQualifier(quals, "LIST")) {
            AppendString(cmd, sizeof(cmd), " /FA");
        }
        if (quals->HasQualifier(quals, "INCLUDE")) {
            char f[MAX_PATH + 8];
            snprintf(f, sizeof(f), "/I%s", quals->GetQualifierValue(quals, "INCLUDE"));
            DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        }
        if (quals->HasQualifier(quals, "DEFINE")) {
            char f[MAX_PATH + 8];
            snprintf(f, sizeof(f), "/D%s", quals->GetQualifierValue(quals, "DEFINE"));
            DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        }
    } else {
        if (quals->HasQualifier(quals, "PREPROCESS")) AppendString(cmd, sizeof(cmd), " -E");
        else if (quals->HasQualifier(quals, "LIST")) AppendString(cmd, sizeof(cmd), " -S");
        else if (quals->HasQualifier(quals, "OBJECT")) AppendString(cmd, sizeof(cmd), " -c");
        if (quals->HasQualifier(quals, "OPTIMIZE")) AppendString(cmd, sizeof(cmd), " -O2");
        if (quals->HasQualifier(quals, "NOOPTIMIZE")) AppendString(cmd, sizeof(cmd), " -O0");
        if (quals->HasQualifier(quals, "DEBUG")) AppendString(cmd, sizeof(cmd), " -g");
        if (quals->HasQualifier(quals, "WARNINGS")) AppendString(cmd, sizeof(cmd), " -Wall -Wextra");
        if (quals->HasQualifier(quals, "STANDARD")) {
            char f[64];
            snprintf(f, sizeof(f), " -std=%s", quals->GetQualifierValue(quals, "STANDARD"));
            AppendString(cmd, sizeof(cmd), f);
        }
        if (quals->HasQualifier(quals, "OBJECT")) {
            AppendString(cmd, sizeof(cmd), " -o");
            DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OBJECT"));
        }
        if (quals->HasQualifier(quals, "INCLUDE")) {
            char f[MAX_PATH + 8];
            snprintf(f, sizeof(f), "-I%s", quals->GetQualifierValue(quals, "INCLUDE"));
            DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        }
        if (quals->HasQualifier(quals, "DEFINE")) {
            char f[MAX_PATH + 8];
            snprintf(f, sizeof(f), "-D%s", quals->GetQualifierValue(quals, "DEFINE"));
            DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        }
    }

    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] == '/') continue;
        char resolved[MAX_PATH];
        if (ResolveFileSpecification(ctx, argv[i], false, resolved, sizeof(resolved))) {
            DevTools_AppendQuoted(cmd, sizeof(cmd), resolved);
        } else {
            DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    }
    return DevTools_RunOrDryRun(ctx, verb, cmd, quals);
}

/* ----------------------------------------------------------------------------
 * CC Command
 * ---------------------------------------------------------------------------- */
typedef struct CcCommand { struct ICommand base; } CcCommand;
static int CcCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    return DevTools_CompileCxx(ctx, "CC", false, argc, argv, quals);
}
static const char* CcCmd_GetVerb(ICommand *self) { (void)self; return "CC"; }
static const char* CcCmd_GetSummary(ICommand *self) { (void)self; return "Compiles C source files via Clang or MSVC cl.exe."; }
static const char* CcCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CC source-file [...] [/OBJECT=file] [/INCLUDE=dir] [/DEFINE=sym] [/OPTIMIZE|/NOOPTIMIZE]\n"
           "   [/DEBUG] [/WARNINGS] [/STANDARD=c17] [/PREPROCESS] [/MSVC] [/LOG] [/DRYRUN]\n"
           "  Invokes clang.exe (default) or MSVC cl.exe (/MSVC) using DCL-style qualifiers.";
}
static const ICommandVTable Cc_VTable = { { NULL, NULL }, CcCmd_Execute, CcCmd_GetVerb, CcCmd_GetSummary, CcCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * CXX Command
 * ---------------------------------------------------------------------------- */
typedef struct CxxCommand { struct ICommand base; } CxxCommand;
static int CxxCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    return DevTools_CompileCxx(ctx, "CXX", true, argc, argv, quals);
}
static const char* CxxCmd_GetVerb(ICommand *self) { (void)self; return "CXX"; }
static const char* CxxCmd_GetSummary(ICommand *self) { (void)self; return "Compiles C++ source files via Clang++ or MSVC cl.exe."; }
static const char* CxxCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CXX source-file [...] [/OBJECT=file] [/INCLUDE=dir] [/DEFINE=sym] [/OPTIMIZE|/NOOPTIMIZE]\n"
           "    [/DEBUG] [/WARNINGS] [/STANDARD=c++20] [/PREPROCESS] [/MSVC] [/LOG] [/DRYRUN]\n"
           "  Invokes clang++.exe (default) or MSVC cl.exe (/MSVC) using DCL-style qualifiers.";
}
static const ICommandVTable Cxx_VTable = { { NULL, NULL }, CxxCmd_Execute, CxxCmd_GetVerb, CxxCmd_GetSummary, CxxCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * FORTRAN Command (flang.exe)
 * ---------------------------------------------------------------------------- */
typedef struct FortranCommand { struct ICommand base; } FortranCommand;
static int FortranCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: FORTRAN source-file [...] [/OBJECT=file] [/OPTIMIZE] [/DEBUG] [/DRYRUN]");
        return 1;
    }
    char tool[MAX_PATH];
    if (!DevTools_FindTool("flang.exe", false, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "flang.exe was not found in LLVM bin or PATH");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    if (quals->HasQualifier(quals, "OBJECT")) {
        AppendString(cmd, sizeof(cmd), " -c -o");
        DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OBJECT"));
    }
    if (quals->HasQualifier(quals, "OPTIMIZE")) AppendString(cmd, sizeof(cmd), " -O2");
    if (quals->HasQualifier(quals, "DEBUG")) AppendString(cmd, sizeof(cmd), " -g");
    if (quals->HasQualifier(quals, "INCLUDE")) {
        char f[MAX_PATH + 8];
        snprintf(f, sizeof(f), "-I%s", quals->GetQualifierValue(quals, "INCLUDE"));
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "FORTRAN", cmd, quals);
}
static const char* FortranCmd_GetVerb(ICommand *self) { (void)self; return "FORTRAN"; }
static const char* FortranCmd_GetSummary(ICommand *self) { (void)self; return "Compiles Fortran source files via LLVM flang.exe."; }
static const char* FortranCmd_GetHelp(ICommand *self) {
    (void)self;
    return "FORTRAN source-file [...] [/OBJECT=file] [/INCLUDE=dir] [/OPTIMIZE] [/DEBUG] [/LOG] [/DRYRUN]\n"
           "  Invokes LLVM flang.exe using DCL-style qualifiers.";
}
static const ICommandVTable Fortran_VTable = { { NULL, NULL }, FortranCmd_Execute, FortranCmd_GetVerb, FortranCmd_GetSummary, FortranCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * MACRO Command (llvm-ml64.exe / ml64.exe)
 * ---------------------------------------------------------------------------- */
typedef struct MacroCommand { struct ICommand base; } MacroCommand;
static int MacroCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: MACRO asm-file [/OBJECT=file] [/INCLUDE=dir] [/DEBUG] [/DRYRUN]");
        return 1;
    }
    bool msvc = quals->HasQualifier(quals, "MSVC");
    char tool[MAX_PATH];
    if (!DevTools_FindTool(msvc ? "ml64.exe" : "llvm-ml64.exe", msvc, tool, sizeof(tool)) &&
        !DevTools_FindTool("llvm-ml.exe", false, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "Assembler (llvm-ml64.exe / ml64.exe) was not found");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    AppendString(cmd, sizeof(cmd), " /c");
    if (quals->HasQualifier(quals, "OBJECT")) {
        char f[MAX_PATH + 8];
        snprintf(f, sizeof(f), "/Fo%s", quals->GetQualifierValue(quals, "OBJECT"));
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
    }
    if (quals->HasQualifier(quals, "DEBUG")) AppendString(cmd, sizeof(cmd), " /Zi");
    if (quals->HasQualifier(quals, "LIST")) {
        AppendString(cmd, sizeof(cmd), " /Fl");
    }
    if (quals->HasQualifier(quals, "INCLUDE")) {
        char f[MAX_PATH + 8];
        snprintf(f, sizeof(f), "/I%s", quals->GetQualifierValue(quals, "INCLUDE"));
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "MACRO", cmd, quals);
}
static const char* MacroCmd_GetVerb(ICommand *self) { (void)self; return "MACRO"; }
static const char* MacroCmd_GetSummary(ICommand *self) { (void)self; return "Assembles x64 assembly files via llvm-ml64.exe or ml64.exe."; }
static const char* MacroCmd_GetHelp(ICommand *self) {
    (void)self;
    return "MACRO asm-file [/OBJECT=file] [/INCLUDE=dir] [/DEBUG] [/MSVC] [/LOG] [/DRYRUN]\n"
           "  Invokes llvm-ml64.exe (default) or MSVC ml64.exe (/MSVC).";
}
static const ICommandVTable Macro_VTable = { { NULL, NULL }, MacroCmd_Execute, MacroCmd_GetVerb, MacroCmd_GetSummary, MacroCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * LINK Command (lld-link.exe / link.exe)
 * ---------------------------------------------------------------------------- */
typedef struct LinkCommand { struct ICommand base; } LinkCommand;
static int LinkCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: LINK obj-or-lib [...] [/EXECUTABLE=file] [/DEBUG] [/MAP=file] [/SHARE] [/SUBSYSTEM=type] [/DRYRUN]");
        return 1;
    }
    bool msvc = quals->HasQualifier(quals, "MSVC");
    char tool[MAX_PATH];
    if (!DevTools_FindTool(msvc ? "link.exe" : "lld-link.exe", msvc, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "Linker (lld-link.exe / link.exe) was not found");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    AppendString(cmd, sizeof(cmd), " /nologo");
    if (quals->HasQualifier(quals, "EXECUTABLE")) {
        char f[MAX_PATH + 8];
        snprintf(f, sizeof(f), "/OUT:%s", quals->GetQualifierValue(quals, "EXECUTABLE"));
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
    }
    if (quals->HasQualifier(quals, "DEBUG")) AppendString(cmd, sizeof(cmd), " /DEBUG");
    if (quals->HasQualifier(quals, "SHARE")) AppendString(cmd, sizeof(cmd), " /DLL");
    if (quals->HasQualifier(quals, "MAP")) {
        const char *mv = quals->GetQualifierValue(quals, "MAP");
        if (mv && mv[0]) {
            char f[MAX_PATH + 8];
            snprintf(f, sizeof(f), "/MAP:%s", mv);
            DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        } else {
            AppendString(cmd, sizeof(cmd), " /MAP");
        }
    }
    if (quals->HasQualifier(quals, "LIBPATH")) {
        char f[MAX_PATH + 12];
        snprintf(f, sizeof(f), "/LIBPATH:%s", quals->GetQualifierValue(quals, "LIBPATH"));
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
    }
    if (quals->HasQualifier(quals, "SUBSYSTEM")) {
        char f[64];
        snprintf(f, sizeof(f), "/SUBSYSTEM:%s", quals->GetQualifierValue(quals, "SUBSYSTEM"));
        AppendString(cmd, sizeof(cmd), " ");
        AppendString(cmd, sizeof(cmd), f);
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "LINK", cmd, quals);
}
static const char* LinkCmd_GetVerb(ICommand *self) { (void)self; return "LINK"; }
static const char* LinkCmd_GetSummary(ICommand *self) { (void)self; return "Links object files and libraries via lld-link.exe or MSVC link.exe."; }
static const char* LinkCmd_GetHelp(ICommand *self) {
    (void)self;
    return "LINK obj-or-lib [...] [/EXECUTABLE=file] [/DEBUG] [/MAP[=file]] [/SHARE]\n"
           "     [/LIBPATH=dir] [/SUBSYSTEM=CONSOLE|WINDOWS] [/MSVC] [/LOG] [/DRYRUN]\n"
           "  Invokes lld-link.exe (default) or MSVC link.exe (/MSVC).";
}
static const ICommandVTable Link_VTable = { { NULL, NULL }, LinkCmd_Execute, LinkCmd_GetVerb, LinkCmd_GetSummary, LinkCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * LIBRARY Command (llvm-lib.exe / lib.exe)
 * ---------------------------------------------------------------------------- */
typedef struct LibraryCommand { struct ICommand base; } LibraryCommand;
static int LibraryCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: LIBRARY lib-file [obj-file...] [/CREATE|/LIST|/EXTRACT] [/OUTPUT=file] [/DRYRUN]");
        return 1;
    }
    bool msvc = quals->HasQualifier(quals, "MSVC");
    char tool[MAX_PATH];
    if (!DevTools_FindTool(msvc ? "lib.exe" : "llvm-lib.exe", msvc, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "Librarian (llvm-lib.exe / lib.exe) was not found");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    AppendString(cmd, sizeof(cmd), " /nologo");
    if (quals->HasQualifier(quals, "LIST")) {
        AppendString(cmd, sizeof(cmd), " /LIST");
    }
    if (quals->HasQualifier(quals, "EXTRACT")) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "LIBRARY /EXTRACT requires a library file and member name");
            return 1;
        }
        char f[MAX_PATH + 12];
        snprintf(f, sizeof(f), "/EXTRACT:%s", argv[2]);
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        DevTools_AppendQuoted(cmd, sizeof(cmd), argv[1]);
        return DevTools_RunOrDryRun(ctx, "LIBRARY", cmd, quals);
    }
    if (quals->HasQualifier(quals, "OUTPUT")) {
        char f[MAX_PATH + 8];
        snprintf(f, sizeof(f), "/OUT:%s", quals->GetQualifierValue(quals, "OUTPUT"));
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
    } else if ((quals->HasQualifier(quals, "CREATE") || quals->HasQualifier(quals, "REPLACE")) && argc >= 2) {
        char f[MAX_PATH + 8];
        snprintf(f, sizeof(f), "/OUT:%s", argv[1]);
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
        if (quals->HasQualifier(quals, "REPLACE") && GetFileAttributesA(argv[1]) != INVALID_FILE_ATTRIBUTES) {
            DevTools_AppendQuoted(cmd, sizeof(cmd), argv[1]);
        }
        for (int i = 2; i < argc; ++i) {
            if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
        return DevTools_RunOrDryRun(ctx, "LIBRARY", cmd, quals);
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "LIBRARY", cmd, quals);
}
static const char* LibraryCmd_GetVerb(ICommand *self) { (void)self; return "LIBRARY"; }
static const char* LibraryCmd_GetSummary(ICommand *self) { (void)self; return "Creates, lists, and extracts static libraries via llvm-lib.exe or lib.exe."; }
static const char* LibraryCmd_GetHelp(ICommand *self) {
    (void)self;
    return "LIBRARY lib-file [obj-file...] [/CREATE] [/LIST] [/EXTRACT] [/OUTPUT=file] [/MSVC] [/LOG] [/DRYRUN]\n"
           "  Invokes llvm-lib.exe (default) or MSVC lib.exe (/MSVC).";
}
static const ICommandVTable Library_VTable = { { NULL, NULL }, LibraryCmd_Execute, LibraryCmd_GetVerb, LibraryCmd_GetSummary, LibraryCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * DEBUG Command (lldb.exe)
 * ---------------------------------------------------------------------------- */
typedef struct DebugCommand { struct ICommand base; } DebugCommand;
static int DebugCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    char tool[MAX_PATH];
    if (!DevTools_FindTool("lldb.exe", false, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "lldb.exe was not found in LLVM bin or PATH");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    if (quals->HasQualifier(quals, "IDENTIFICATION")) {
        AppendString(cmd, sizeof(cmd), " -p ");
        AppendString(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "IDENTIFICATION"));
    } else if (argc > 1 && argv[1][0] != '/') {
        DevTools_AppendQuoted(cmd, sizeof(cmd), argv[1]);
        if (argc > 2) {
            AppendString(cmd, sizeof(cmd), " --");
            for (int i = 2; i < argc; ++i) DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    }
    return DevTools_RunOrDryRun(ctx, "DEBUG", cmd, quals);
}
static const char* DebugCmd_GetVerb(ICommand *self) { (void)self; return "DEBUG"; }
static const char* DebugCmd_GetSummary(ICommand *self) { (void)self; return "Launches the LLVM LLDB debugger on an executable or PID."; }
static const char* DebugCmd_GetHelp(ICommand *self) {
    (void)self;
    return "DEBUG [executable [args...]] [/IDENTIFICATION=pid] [/LOG] [/DRYRUN]\n"
           "  Invokes lldb.exe to debug an executable or attach to a running process ID.";
}
static const ICommandVTable Debug_VTable = { { NULL, NULL }, DebugCmd_Execute, DebugCmd_GetVerb, DebugCmd_GetSummary, DebugCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * MMS Command (nmake.exe / ninja.exe)
 * ---------------------------------------------------------------------------- */
typedef struct MmsCommand { struct ICommand base; } MmsCommand;
static int MmsCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    bool use_ninja = (GetFileAttributesA("build.ninja") != INVALID_FILE_ATTRIBUTES) &&
                     !quals->HasQualifier(quals, "DESCRIPTION") &&
                     !quals->HasQualifier(quals, "MACRO") &&
                     !quals->HasQualifier(quals, "MSVC");
    char tool[MAX_PATH];
    if (use_ninja && DevTools_FindTool("ninja.exe", false, tool, sizeof(tool))) {
        char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
        DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
        if (quals->HasQualifier(quals, "IGNORE")) AppendString(cmd, sizeof(cmd), " -k 0");
        if (quals->HasQualifier(quals, "VERIFY")) AppendString(cmd, sizeof(cmd), " -n");
        if (quals->HasQualifier(quals, "TARGET")) DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "TARGET"));
        for (int i = 1; i < argc; ++i) {
            if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
        return DevTools_RunOrDryRun(ctx, "MMS", cmd, quals);
    }
    if (!DevTools_FindTool("nmake.exe", true, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "nmake.exe (VS Build Tools) was not found");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    AppendString(cmd, sizeof(cmd), " /nologo");
    if (quals->HasQualifier(quals, "DESCRIPTION")) {
        AppendString(cmd, sizeof(cmd), " /f ");
        DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "DESCRIPTION"));
    }
    if (quals->HasQualifier(quals, "IGNORE")) AppendString(cmd, sizeof(cmd), " /i");
    if (quals->HasQualifier(quals, "VERIFY")) AppendString(cmd, sizeof(cmd), " /n");
    if (quals->HasQualifier(quals, "MACRO")) DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "MACRO"));
    if (quals->HasQualifier(quals, "TARGET")) DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "TARGET"));
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "MMS", cmd, quals);
}
static const char* MmsCmd_GetVerb(ICommand *self) { (void)self; return "MMS"; }
static const char* MmsCmd_GetSummary(ICommand *self) { (void)self; return "Runs build files via MSVC nmake.exe or ninja.exe."; }
static const char* MmsCmd_GetHelp(ICommand *self) {
    (void)self;
    return "MMS [target...] [/DESCRIPTION=makefile] [/TARGET=name] [/MACRO=def]\n"
           "    [/IGNORE] [/VERIFY] [/MSVC] [/LOG] [/DRYRUN]\n"
           "  DCL build runner mapped to MSVC nmake.exe (or ninja.exe if build.ninja is present).";
}
static const ICommandVTable Mms_VTable = { { NULL, NULL }, MmsCmd_Execute, MmsCmd_GetVerb, MmsCmd_GetSummary, MmsCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * RESOURCE Command (llvm-rc.exe / rc.exe)
 * ---------------------------------------------------------------------------- */
typedef struct ResourceCommand { struct ICommand base; } ResourceCommand;
static int ResourceCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: RESOURCE file.rc [/OUTPUT=file.res] [/INCLUDE=dir] [/DEFINE=sym] [/DRYRUN]");
        return 1;
    }
    bool msvc = quals->HasQualifier(quals, "MSVC");
    char tool[MAX_PATH];
    if (!DevTools_FindTool(msvc ? "rc.exe" : "llvm-rc.exe", msvc, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "Resource compiler (llvm-rc.exe / rc.exe) was not found");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    if (quals->HasQualifier(quals, "OUTPUT")) {
        AppendString(cmd, sizeof(cmd), " /fo ");
        DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OUTPUT"));
    }
    if (quals->HasQualifier(quals, "INCLUDE")) {
        AppendString(cmd, sizeof(cmd), " /i ");
        DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "INCLUDE"));
    }
    if (quals->HasQualifier(quals, "DEFINE")) {
        AppendString(cmd, sizeof(cmd), " /d ");
        DevTools_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "DEFINE"));
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "RESOURCE", cmd, quals);
}
static const char* ResourceCmd_GetVerb(ICommand *self) { (void)self; return "RESOURCE"; }
static const char* ResourceCmd_GetSummary(ICommand *self) { (void)self; return "Compiles Windows .rc resource scripts via llvm-rc.exe or rc.exe."; }
static const char* ResourceCmd_GetHelp(ICommand *self) {
    (void)self;
    return "RESOURCE file.rc [/OUTPUT=file.res] [/INCLUDE=dir] [/DEFINE=sym] [/MSVC] [/LOG] [/DRYRUN]\n"
           "  Compiles Windows resource files using llvm-rc.exe (default) or MSVC rc.exe (/MSVC).";
}
static const ICommandVTable Resource_VTable = { { NULL, NULL }, ResourceCmd_Execute, ResourceCmd_GetVerb, ResourceCmd_GetSummary, ResourceCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * FORMAT Command (clang-format.exe)
 * ---------------------------------------------------------------------------- */
typedef struct FormatCommand { struct ICommand base; } FormatCommand;
static int FormatCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: FORMAT source-file [...] [/INPLACE] [/STYLE=name] [/DRYRUN]");
        return 1;
    }
    char tool[MAX_PATH];
    if (!DevTools_FindTool("clang-format.exe", false, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "clang-format.exe was not found in LLVM bin or PATH");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    if (quals->HasQualifier(quals, "INPLACE")) AppendString(cmd, sizeof(cmd), " -i");
    if (quals->HasQualifier(quals, "STYLE")) {
        char f[64];
        snprintf(f, sizeof(f), " --style=%s", quals->GetQualifierValue(quals, "STYLE"));
        AppendString(cmd, sizeof(cmd), f);
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "FORMAT", cmd, quals);
}
static const char* FormatCmd_GetVerb(ICommand *self) { (void)self; return "FORMAT"; }
static const char* FormatCmd_GetSummary(ICommand *self) { (void)self; return "Formats C/C++ source files via clang-format.exe."; }
static const char* FormatCmd_GetHelp(ICommand *self) {
    (void)self;
    return "FORMAT source-file [...] [/INPLACE] [/STYLE=LLVM|Google|Chromium|Microsoft] [/LOG] [/DRYRUN]\n"
           "  Invokes clang-format.exe on the specified source files.";
}
static const ICommandVTable Format_VTable = { { NULL, NULL }, FormatCmd_Execute, FormatCmd_GetVerb, FormatCmd_GetSummary, FormatCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * TIDY Command (clang-tidy.exe)
 * ---------------------------------------------------------------------------- */
typedef struct TidyCommand { struct ICommand base; } TidyCommand;
static int TidyCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: TIDY source-file [...] [/CHECKS=expr] [/DRYRUN]");
        return 1;
    }
    char tool[MAX_PATH];
    if (!DevTools_FindTool("clang-tidy.exe", false, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "clang-tidy.exe was not found in LLVM bin or PATH");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    if (quals->HasQualifier(quals, "CHECKS")) {
        char f[MAX_PATH + 16];
        snprintf(f, sizeof(f), "--checks=%s", quals->GetQualifierValue(quals, "CHECKS"));
        DevTools_AppendQuoted(cmd, sizeof(cmd), f);
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "TIDY", cmd, quals);
}
static const char* TidyCmd_GetVerb(ICommand *self) { (void)self; return "TIDY"; }
static const char* TidyCmd_GetSummary(ICommand *self) { (void)self; return "Runs static analysis on C/C++ files via clang-tidy.exe."; }
static const char* TidyCmd_GetHelp(ICommand *self) {
    (void)self;
    return "TIDY source-file [...] [/CHECKS=expr] [/LOG] [/DRYRUN]\n"
           "  Invokes clang-tidy.exe on the specified source files.";
}
static const ICommandVTable Tidy_VTable = { { NULL, NULL }, TidyCmd_Execute, TidyCmd_GetVerb, TidyCmd_GetSummary, TidyCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * CMS Command (DECset Code Management System wrapper over git.exe)
 * ---------------------------------------------------------------------------- */
typedef struct CmsCommand { struct ICommand base; } CmsCommand;
static int CmsCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: CMS STATUS|HISTORY|DIFF|FETCH|RESERVE|REPLACE|CREATE [args...] [/DRYRUN]");
        return 1;
    }
    char tool[MAX_PATH];
    if (!DevTools_FindTool("git.exe", false, tool, sizeof(tool))) {
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "git.exe was not found in PATH");
        return 1;
    }
    char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
    DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
    const char *sub = argv[1];
    if (MatchesPrefix(sub, "STATUS") || MatchesPrefix(sub, "SHOW")) {
        AppendString(cmd, sizeof(cmd), " status -s");
    } else if (MatchesPrefix(sub, "HISTORY")) {
        AppendString(cmd, sizeof(cmd), " log --oneline -n 20");
    } else if (MatchesPrefix(sub, "DIFF")) {
        AppendString(cmd, sizeof(cmd), " diff");
    } else if (MatchesPrefix(sub, "FETCH")) {
        AppendString(cmd, sizeof(cmd), " pull");
    } else if (MatchesPrefix(sub, "RESERVE")) {
        AppendString(cmd, sizeof(cmd), " checkout");
    } else if (MatchesPrefix(sub, "REPLACE")) {
        AppendString(cmd, sizeof(cmd), " commit");
    } else if (MatchesPrefix(sub, "CREATE")) {
        AppendString(cmd, sizeof(cmd), " init");
    } else {
        DevTools_AppendQuoted(cmd, sizeof(cmd), sub);
    }
    for (int i = 2; i < argc; ++i) {
        if (argv[i][0] != '/') DevTools_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }
    return DevTools_RunOrDryRun(ctx, "CMS", cmd, quals);
}
static const char* CmsCmd_GetVerb(ICommand *self) { (void)self; return "CMS"; }
static const char* CmsCmd_GetSummary(ICommand *self) { (void)self; return "DECset CMS-style wrapper around git.exe."; }
static const char* CmsCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CMS <action> [args...] [/LOG] [/DRYRUN]\n"
           "  Actions: STATUS/SHOW, HISTORY, DIFF, FETCH (pull), RESERVE (checkout),\n"
           "           REPLACE (commit), CREATE (init). Other verbs pass directly to git.exe.";
}
static const ICommandVTable Cms_VTable = { { NULL, NULL }, CmsCmd_Execute, CmsCmd_GetVerb, CmsCmd_GetSummary, CmsCmd_GetHelp };


void RegisterDevToolsCommands(CommandRegistry *registry) {
    static CcCommand cc_cmd = { { &Cc_VTable, 1 } };
    static CxxCommand cxx_cmd = { { &Cxx_VTable, 1 } };
    static FortranCommand fortran_cmd = { { &Fortran_VTable, 1 } };
    static MacroCommand macro_cmd = { { &Macro_VTable, 1 } };
    static LinkCommand link_cmd = { { &Link_VTable, 1 } };
    static LibraryCommand library_cmd = { { &Library_VTable, 1 } };
    static DebugCommand debug_cmd = { { &Debug_VTable, 1 } };
    static MmsCommand mms_cmd = { { &Mms_VTable, 1 } };
    static ResourceCommand resource_cmd = { { &Resource_VTable, 1 } };
    static FormatCommand format_cmd = { { &Format_VTable, 1 } };
    static TidyCommand tidy_cmd = { { &Tidy_VTable, 1 } };
    static CmsCommand cms_cmd = { { &Cms_VTable, 1 } };
    registry->Register(registry, (ICommand*)&cc_cmd);
    registry->Register(registry, (ICommand*)&cxx_cmd);
    registry->Register(registry, (ICommand*)&fortran_cmd);
    registry->Register(registry, (ICommand*)&macro_cmd);
    registry->Register(registry, (ICommand*)&link_cmd);
    registry->Register(registry, (ICommand*)&library_cmd);
    registry->Register(registry, (ICommand*)&debug_cmd);
    registry->Register(registry, (ICommand*)&mms_cmd);
    registry->Register(registry, (ICommand*)&resource_cmd);
    registry->Register(registry, (ICommand*)&format_cmd);
    registry->Register(registry, (ICommand*)&tidy_cmd);
    registry->Register(registry, (ICommand*)&cms_cmd);
}