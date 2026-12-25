/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * User Module System (Script .wclmod manifests + Native DLL Plugins)
 *   MODULE LOAD <path-or-name> [/LOG] [/DRYRUN]
 *   MODULE UNLOAD <name> [/LOG] [/DRYRUN]
 *   MODULE LIST
 *   MODULE INFO <name>
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "../include/wcl_module.h"
#include "modules.h"

#define WCL_MAX_MODULES      32
#define WCL_MAX_MODULE_VERBS 128

typedef enum WclModuleKind {
    MOD_KIND_SCRIPT = 0,
    MOD_KIND_DLL    = 1
} WclModuleKind;

typedef struct LoadedModule {
    bool active;
    WclModuleKind kind;
    char name[64];
    char version[32];
    char description[256];
    char path[MAX_PATH];
    HMODULE dll_handle;
    WclModuleShutdownFn shutdown_fn;
    int verb_count;
    char verbs[32][64];
} LoadedModule;

typedef struct ScriptVerbCommand {
    ICommand base;
    ICommandVTable vtable;
    int module_index;
    char verb[64];
    char target[MAX_PATH];
    char summary[256];
    char help[512];
    bool active;
} ScriptVerbCommand;

typedef struct DllVerbCommand {
    ICommand base;
    ICommandVTable vtable;
    int module_index;
    char verb[64];
    char summary[256];
    char help[512];
    WclModuleCommandFn execute;
    QualifierSpec qualifiers[16];
    size_t qualifier_count;
    bool active;
} DllVerbCommand;

static LoadedModule g_modules[WCL_MAX_MODULES];
static ScriptVerbCommand g_script_verbs[WCL_MAX_MODULE_VERBS];
static DllVerbCommand g_dll_verbs[WCL_MAX_MODULE_VERBS];
static int g_loading_module_index = -1;

/* --- Host API wrappers for Native DLL Plugins --- */
static void Host_PrintStatus(WclModuleContext *ctx, char severity, const char *ident, const char *text) {
    ExecutionContext *ectx = (ExecutionContext*)ctx;
    if (ectx && ectx->PrintStatus) ectx->PrintStatus(ectx, severity, ident, text);
}

static const char* Host_GetSymbol(WclModuleContext *ctx, const char *name) {
    return GetSymbol((ExecutionContext*)ctx, name);
}

static bool Host_SetSymbol(WclModuleContext *ctx, const char *name, const char *value) {
    return SetSymbol((ExecutionContext*)ctx, name, value);
}

static bool Host_HasQualifier(void *quals, const char *name) {
    QualifierList *q = (QualifierList*)quals;
    return (q && q->HasQualifier) ? q->HasQualifier(q, name) : false;
}

static const char* Host_GetQualifierValue(void *quals, const char *name) {
    QualifierList *q = (QualifierList*)quals;
    return (q && q->GetQualifierValue) ? q->GetQualifierValue(q, name) : NULL;
}

static int DllVerb_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    DllVerbCommand *cmd = (DllVerbCommand*)self;
    if (!cmd || !cmd->execute) return 1;
    return cmd->execute((WclModuleContext*)ctx, argc, argv, (void*)quals);
}

static const char* DllVerb_GetVerb(ICommand *self) { return ((DllVerbCommand*)self)->verb; }
static const char* DllVerb_GetSummary(ICommand *self) { return ((DllVerbCommand*)self)->summary; }
static const char* DllVerb_GetHelp(ICommand *self) { return ((DllVerbCommand*)self)->help; }

static bool Host_RegisterCommand(WclModuleRegistry *reg, const WclModuleCommandDef *def) {
    CommandRegistry *creg = (CommandRegistry*)reg;
    if (!creg || !def || !def->verb || !def->verb[0] || !def->execute) return false;
    if (creg->count >= WCL_MAX_COMMANDS) return false;

    int slot = -1;
    for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
        if (!g_dll_verbs[i].active) { slot = i; break; }
    }
    if (slot < 0) return false;

    DllVerbCommand *cmd = &g_dll_verbs[slot];
    ZeroMemory(cmd, sizeof(*cmd));
    cmd->active = true;
    cmd->module_index = g_loading_module_index;
    CopyString(cmd->verb, sizeof(cmd->verb), def->verb);
    CopyString(cmd->summary, sizeof(cmd->summary), def->summary ? def->summary : "User DLL module command.");
    CopyString(cmd->help, sizeof(cmd->help), def->help ? def->help : cmd->summary);
    cmd->execute = def->execute;

    size_t qcount = def->qualifier_count;
    if (qcount > 16) qcount = 16;
    for (size_t i = 0; i < qcount; ++i) {
        cmd->qualifiers[i].name = _strdup(def->qualifiers[i].name ? def->qualifiers[i].name : "");
        cmd->qualifiers[i].flags = def->qualifiers[i].flags;
    }
    cmd->qualifier_count = qcount;

    cmd->vtable.Execute = DllVerb_Execute;
    cmd->vtable.GetVerb = DllVerb_GetVerb;
    cmd->vtable.GetSummary = DllVerb_GetSummary;
    cmd->vtable.GetHelpTopic = DllVerb_GetHelp;
    cmd->vtable.qualifiers = (qcount > 0) ? cmd->qualifiers : NULL;
    cmd->vtable.qualifier_count = qcount;

    cmd->base.vptr = &cmd->vtable;
    cmd->base.ref_count = 1;

    creg->Register(creg, (ICommand*)cmd);
    if (g_loading_module_index >= 0 && g_loading_module_index < WCL_MAX_MODULES) {
        LoadedModule *m = &g_modules[g_loading_module_index];
        if (m->verb_count < 32) {
            CopyString(m->verbs[m->verb_count++], sizeof(m->verbs[0]), cmd->verb);
        }
    }
    return true;
}

static const WclModuleApi g_module_api = {
    WCL_MODULE_ABI_VERSION,
    Host_PrintStatus,
    Host_GetSymbol,
    Host_SetSymbol,
    Host_HasQualifier,
    Host_GetQualifierValue,
    Host_RegisterCommand
};

/* --- Script Verb Wrapper (.wclmod) --- */
static int ScriptVerb_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)quals;
    ScriptVerbCommand *cmd = (ScriptVerbCommand*)self;
    if (!cmd || !cmd->target[0]) return 1;

    size_t tlen = strlen(cmd->target);
    if (tlen > 4 && (_stricmp(cmd->target + tlen - 4, ".com") == 0 ||
                     _stricmp(cmd->target + tlen - 4, ".wcl") == 0)) {
        return ExecuteProcedure(ctx, (CommandRegistry*)ctx->registry, cmd->target, argc - 1, argv + 1);
    }

    char line[WCL_MAX_INPUT];
    snprintf(line, sizeof(line), "\"%s\"", cmd->target);
    for (int i = 1; i < argc; ++i) {
        AppendString(line, sizeof(line), " ");
        if (strchr(argv[i], ' ')) {
            AppendString(line, sizeof(line), "\"");
            AppendString(line, sizeof(line), argv[i]);
            AppendString(line, sizeof(line), "\"");
        } else {
            AppendString(line, sizeof(line), argv[i]);
        }
    }
    return LaunchExternalApplication(ctx, line);
}

static const char* ScriptVerb_GetVerb(ICommand *self) { return ((ScriptVerbCommand*)self)->verb; }
static const char* ScriptVerb_GetSummary(ICommand *self) { return ((ScriptVerbCommand*)self)->summary; }
static const char* ScriptVerb_GetHelp(ICommand *self) { return ((ScriptVerbCommand*)self)->help; }

static bool EndsWithCI(const char *s, const char *suffix) {
    if (!s || !suffix) return false;
    size_t sl = strlen(s), sufl = strlen(suffix);
    return sl >= sufl && _stricmp(s + sl - sufl, suffix) == 0;
}

static int FindFreeModuleSlot(void) {
    for (int i = 0; i < WCL_MAX_MODULES; ++i) {
        if (!g_modules[i].active) return i;
    }
    return -1;
}

static int FindModuleByName(const char *name) {
    for (int i = 0; i < WCL_MAX_MODULES; ++i) {
        if (g_modules[i].active && _stricmp(g_modules[i].name, name) == 0) return i;
    }
    return -1;
}

static void RemoveCommandPtrFromRegistry(CommandRegistry *reg, const ICommand *target) {
    if (!reg || !target) return;
    for (int i = 0; i < reg->count; ++i) {
        if (reg->commands[i] == target) {
            for (int j = i; j < reg->count - 1; ++j) {
                reg->commands[j] = reg->commands[j + 1];
            }
            reg->commands[--reg->count] = NULL;
            return;
        }
    }
}

static void RemoveModuleVerbsFromRegistry(CommandRegistry *reg, int mslot, WclModuleKind kind) {
    if (!reg) return;
    if (kind == MOD_KIND_SCRIPT) {
        for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
            if (g_script_verbs[i].active && g_script_verbs[i].module_index == mslot) {
                RemoveCommandPtrFromRegistry(reg, (ICommand*)&g_script_verbs[i]);
            }
        }
    } else {
        for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
            if (g_dll_verbs[i].active && g_dll_verbs[i].module_index == mslot) {
                RemoveCommandPtrFromRegistry(reg, (ICommand*)&g_dll_verbs[i]);
            }
        }
    }
}

static bool ResolveModulePath(ExecutionContext *ctx, const char *spec, char *out, size_t cap) {
    if (ResolveFileSpecification(ctx, spec, false, out, cap) &&
        GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    char base[MAX_PATH] = {0};
    if (GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof(base))) {
        char cand[MAX_PATH];
        snprintf(cand, sizeof(cand), "%s\\WCL\\modules\\%s.wclmod", base, spec);
        if (GetFileAttributesA(cand) != INVALID_FILE_ATTRIBUTES) { CopyString(out, cap, cand); return true; }
        snprintf(cand, sizeof(cand), "%s\\WCL\\modules\\%s\\module.wclmod", base, spec);
        if (GetFileAttributesA(cand) != INVALID_FILE_ATTRIBUTES) { CopyString(out, cap, cand); return true; }
        snprintf(cand, sizeof(cand), "%s\\WCL\\modules\\%s.dll", base, spec);
        if (GetFileAttributesA(cand) != INVALID_FILE_ATTRIBUTES) { CopyString(out, cap, cand); return true; }
    }
    return false;
}

static int LoadScriptModule(ExecutionContext *ctx, CommandRegistry *reg, const char *path, bool log) {
    int mslot = FindFreeModuleSlot();
    if (mslot < 0) {
        ctx->PrintStatus(ctx, 'E', "MODLIMIT", "Maximum number of loaded modules reached");
        return 1;
    }
    FILE *f = NULL;
    if (fopen_s(&f, path, "r") != 0 || !f) {
        ctx->PrintStatus(ctx, 'E', "OPENIN", "Unable to open module manifest");
        return 1;
    }

    char dir[MAX_PATH];
    CopyString(dir, sizeof(dir), path);
    char *slash = strrchr(dir, '\\');
    if (slash) *slash = '\0';
    else dir[0] = '\0';

    LoadedModule *m = &g_modules[mslot];
    ZeroMemory(m, sizeof(*m));
    m->kind = MOD_KIND_SCRIPT;
    CopyString(m->path, sizeof(m->path), path);
    CopyString(m->version, sizeof(m->version), "1.0");

    /* Default module name from filename */
    const char *base = slash ? slash + 1 : path;
    CopyString(m->name, sizeof(m->name), base);
    char *dot = strrchr(m->name, '.');
    if (dot) *dot = '\0';

    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        char *t = TrimWhitespace(line);
        if (!t[0] || t[0] == '#' || t[0] == '!') continue;

        if (_strnicmp(t, "name=", 5) == 0) {
            CopyString(m->name, sizeof(m->name), TrimWhitespace(t + 5));
        } else if (_strnicmp(t, "version=", 8) == 0) {
            CopyString(m->version, sizeof(m->version), TrimWhitespace(t + 8));
        } else if (_strnicmp(t, "description=", 12) == 0) {
            CopyString(m->description, sizeof(m->description), TrimWhitespace(t + 12));
        } else if (_strnicmp(t, "verb=", 5) == 0) {
            char buf[1024];
            CopyString(buf, sizeof(buf), TrimWhitespace(t + 5));
            char *sctx = NULL;
            char *vname = strtok_s(buf, "|", &sctx);
            char *vtarget = strtok_s(NULL, "|", &sctx);
            char *vsum = strtok_s(NULL, "|", &sctx);
            if (!vname || !vtarget) continue;
            vname = TrimWhitespace(vname);
            vtarget = TrimWhitespace(vtarget);
            if (reg->count >= WCL_MAX_COMMANDS) continue;

            int vslot = -1;
            for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
                if (!g_script_verbs[i].active) { vslot = i; break; }
            }
            if (vslot < 0) continue;

            ScriptVerbCommand *cmd = &g_script_verbs[vslot];
            ZeroMemory(cmd, sizeof(*cmd));
            cmd->active = true;
            cmd->module_index = mslot;
            CopyString(cmd->verb, sizeof(cmd->verb), vname);
            if (vtarget[0] && (vtarget[1] == ':' || vtarget[0] == '\\')) {
                CopyString(cmd->target, sizeof(cmd->target), vtarget);
            } else if (dir[0]) {
                snprintf(cmd->target, sizeof(cmd->target), "%s\\%s", dir, vtarget);
            } else {
                CopyString(cmd->target, sizeof(cmd->target), vtarget);
            }
            CopyString(cmd->summary, sizeof(cmd->summary), vsum ? TrimWhitespace(vsum) : "User script module command.");
            snprintf(cmd->help, sizeof(cmd->help), "%s [P1 ... P8]\n  %s\n  Module: %s (%s)",
                cmd->verb, cmd->summary, m->name, cmd->target);

            cmd->vtable.Execute = ScriptVerb_Execute;
            cmd->vtable.GetVerb = ScriptVerb_GetVerb;
            cmd->vtable.GetSummary = ScriptVerb_GetSummary;
            cmd->vtable.GetHelpTopic = ScriptVerb_GetHelp;
            cmd->base.vptr = &cmd->vtable;
            cmd->base.ref_count = 1;

            reg->Register(reg, (ICommand*)cmd);
            if (m->verb_count < 32) {
                CopyString(m->verbs[m->verb_count++], sizeof(m->verbs[0]), cmd->verb);
            }
        }
    }
    fclose(f);

    if (FindModuleByName(m->name) >= 0) {
        /* Duplicate module name: clean up only this module's verbs */
        RemoveModuleVerbsFromRegistry(reg, mslot, MOD_KIND_SCRIPT);
        for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
            if (g_script_verbs[i].active && g_script_verbs[i].module_index == mslot) {
                g_script_verbs[i].active = false;
            }
        }
        ZeroMemory(m, sizeof(*m));
        ctx->PrintStatus(ctx, 'E', "MODDUP", "A module with that name is already loaded");
        return 1;
    }

    m->active = true;
    if (log) {
        printf("%%MODULE-S-LOADED, Loaded script module %s v%s (%d verb(s)) from %s\n",
            m->name, m->version, m->verb_count, path);
    }
    return 0;
}

static int LoadDllModule(ExecutionContext *ctx, CommandRegistry *reg, const char *path, bool log) {
    int mslot = FindFreeModuleSlot();
    if (mslot < 0) {
        ctx->PrintStatus(ctx, 'E', "MODLIMIT", "Maximum number of loaded modules reached");
        return 1;
    }
    HMODULE h = LoadLibraryA(path);
    if (!h) {
        ctx->PrintStatus(ctx, 'E', "MODLOAD", "Unable to load native DLL module");
        return 1;
    }
    WclModuleInitFn init_fn = (WclModuleInitFn)GetProcAddress(h, "WclModule_Init");
    if (!init_fn) {
        FreeLibrary(h);
        ctx->PrintStatus(ctx, 'E', "MODENTRY", "DLL module does not export WclModule_Init");
        return 1;
    }
    WclModuleShutdownFn shut_fn = (WclModuleShutdownFn)GetProcAddress(h, "WclModule_Shutdown");

    LoadedModule *m = &g_modules[mslot];
    ZeroMemory(m, sizeof(*m));
    m->kind = MOD_KIND_DLL;
    m->dll_handle = h;
    m->shutdown_fn = shut_fn;
    CopyString(m->path, sizeof(m->path), path);
    CopyString(m->version, sizeof(m->version), "1.0");
    CopyString(m->description, sizeof(m->description), "Native DLL plugin");

    const char *slash = strrchr(path, '\\');
    CopyString(m->name, sizeof(m->name), slash ? slash + 1 : path);
    char *dot = strrchr(m->name, '.');
    if (dot) *dot = '\0';

    if (FindModuleByName(m->name) >= 0) {
        FreeLibrary(h);
        ZeroMemory(m, sizeof(*m));
        ctx->PrintStatus(ctx, 'E', "MODDUP", "A module with that name is already loaded");
        return 1;
    }

    g_loading_module_index = mslot;
    int rc = init_fn(&g_module_api, (WclModuleRegistry*)reg);
    g_loading_module_index = -1;

    if (rc != 0) {
        RemoveModuleVerbsFromRegistry(reg, mslot, MOD_KIND_DLL);
        for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
            if (g_dll_verbs[i].active && g_dll_verbs[i].module_index == mslot) {
                for (size_t q = 0; q < g_dll_verbs[i].qualifier_count; ++q) {
                    free((void*)g_dll_verbs[i].qualifiers[q].name);
                }
                g_dll_verbs[i].active = false;
            }
        }
        FreeLibrary(h);
        ZeroMemory(m, sizeof(*m));
        ctx->PrintStatus(ctx, 'E', "MODINIT", "Native DLL module WclModule_Init returned non-zero status");
        return 1;
    }

    m->active = true;
    if (log) {
        printf("%%MODULE-S-LOADED, Loaded DLL module %s (%d verb(s)) from %s\n",
            m->name, m->verb_count, path);
    }
    return 0;
}

static int UnloadModule(ExecutionContext *ctx, CommandRegistry *reg, const char *name, bool log) {
    int idx = FindModuleByName(name);
    if (idx < 0) {
        ctx->PrintStatus(ctx, 'E', "NOMOD", "No loaded module matches that name");
        return 1;
    }
    LoadedModule *m = &g_modules[idx];
    RemoveModuleVerbsFromRegistry(reg, idx, m->kind);
    if (m->kind == MOD_KIND_SCRIPT) {
        for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
            if (g_script_verbs[i].active && g_script_verbs[i].module_index == idx) {
                g_script_verbs[i].active = false;
            }
        }
    } else {
        for (int i = 0; i < WCL_MAX_MODULE_VERBS; ++i) {
            if (g_dll_verbs[i].active && g_dll_verbs[i].module_index == idx) {
                for (size_t q = 0; q < g_dll_verbs[i].qualifier_count; ++q) {
                    free((void*)g_dll_verbs[i].qualifiers[q].name);
                }
                g_dll_verbs[i].active = false;
            }
        }
        if (m->shutdown_fn) m->shutdown_fn();
        if (m->dll_handle) FreeLibrary(m->dll_handle);
    }
    char saved_name[64];
    CopyString(saved_name, sizeof(saved_name), m->name);
    ZeroMemory(m, sizeof(*m));
    if (log) {
        printf("%%MODULE-S-UNLOADED, Unloaded module %s\n", saved_name);
    }
    return 0;
}

void AutoLoadUserModules(ExecutionContext *ctx, CommandRegistry *registry) {
    char base[MAX_PATH] = {0};
    if (!GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof(base))) return;
    char pattern[MAX_PATH];
    snprintf(pattern, sizeof(pattern), "%s\\WCL\\modules\\*.wclmod", base);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char full[MAX_PATH];
        snprintf(full, sizeof(full), "%s\\WCL\\modules\\%s", base, fd.cFileName);
        LoadScriptModule(ctx, registry, full, false);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static const QualifierSpec kModuleQualifiers[] = {
    { "LOG",    QFLAG_NEGATABLE },
    { "DRYRUN", QFLAG_NONE }
};

typedef struct ModuleCommand { ICommand base; } ModuleCommand;

static int ModuleCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    CommandRegistry *reg = (CommandRegistry*)ctx->registry;
    bool log = true;
    for (int i = 0; i < quals->count; ++i) {
        if (MatchesPrefix(quals->items[i].name, "LOG")) log = true;
        else if (MatchesPrefix(quals->items[i].name, "NOLOG")) log = false;
    }
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    const char *action = (argc >= 2) ? argv[1] : "LIST";

    if (MatchesPrefix(action, "LIST")) {
        int count = 0;
        printf("\nLoaded WCL Modules:\n");
        printf("  %-18s %-7s %-8s %5s  %s\n", "Name", "Type", "Version", "Verbs", "Path");
        printf("  %-18s %-7s %-8s %5s  %s\n", "------------------", "-------", "--------", "-----", "----");
        for (int i = 0; i < WCL_MAX_MODULES; ++i) {
            if (!g_modules[i].active) continue;
            printf("  %-18.18s %-7s %-8.8s %5d  %s\n",
                g_modules[i].name,
                g_modules[i].kind == MOD_KIND_DLL ? "DLL" : "SCRIPT",
                g_modules[i].version,
                g_modules[i].verb_count,
                g_modules[i].path);
            count++;
        }
        if (count == 0) printf("  (no user modules loaded)\n");
        printf("\n");
        return 0;
    }

    if (MatchesPrefix(action, "LOAD")) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: MODULE LOAD <path-or-name> [/LOG] [/DRYRUN]");
            return 1;
        }
        char resolved[MAX_PATH];
        if (!ResolveModulePath(ctx, argv[2], resolved, sizeof(resolved))) {
            ctx->PrintStatus(ctx, 'E', "FNF", "Module file not found");
            return 1;
        }
        if (dryrun) {
            ReportDryRun(ctx, "load module", resolved);
            return 0;
        }
        if (EndsWithCI(resolved, ".dll")) {
            return LoadDllModule(ctx, reg, resolved, log);
        }
        return LoadScriptModule(ctx, reg, resolved, log);
    }

    if (MatchesPrefix(action, "UNLOAD")) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: MODULE UNLOAD <name> [/LOG] [/DRYRUN]");
            return 1;
        }
        if (dryrun) {
            ReportDryRun(ctx, "unload module", argv[2]);
            return 0;
        }
        return UnloadModule(ctx, reg, argv[2], log);
    }

    if (MatchesPrefix(action, "INFO")) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: MODULE INFO <name>");
            return 1;
        }
        int idx = FindModuleByName(argv[2]);
        if (idx < 0) {
            ctx->PrintStatus(ctx, 'E', "NOMOD", "No loaded module matches that name");
            return 1;
        }
        LoadedModule *m = &g_modules[idx];
        printf("\nModule:      %s (v%s, %s)\n", m->name, m->version,
            m->kind == MOD_KIND_DLL ? "Native DLL" : "Script Manifest");
        printf("Path:        %s\n", m->path);
        if (m->description[0]) printf("Description: %s\n", m->description);
        printf("Verbs (%d):  ", m->verb_count);
        for (int i = 0; i < m->verb_count; ++i) {
            printf("%s%s", i ? ", " : "", m->verbs[i]);
        }
        printf("\n\n");
        return 0;
    }

    ctx->PrintStatus(ctx, 'E', "IVSUBVERB", "Unknown MODULE action (use LOAD, UNLOAD, LIST, or INFO)");
    return 1;
}

static const char* ModuleCmd_GetVerb(ICommand *self) { (void)self; return "MODULE"; }
static const char* ModuleCmd_GetSummary(ICommand *self) { (void)self; return "Loads, unloads, and inspects user script (.wclmod) and native DLL modules."; }
static const char* ModuleCmd_GetHelp(ICommand *self) {
    (void)self;
    return "MODULE LIST | INFO <name> | LOAD <path-or-name> | UNLOAD <name> [/LOG] [/DRYRUN]\n"
           "  Script modules (.wclmod) map custom verbs to .COM/.BAT/.PS1 scripts.\n"
           "  Native DLL plugins export WclModule_Init (ABI v1; see src/include/wcl_module.h).\n"
           "  Place .wclmod files in %LOCALAPPDATA%\\WCL\\modules\\ to auto-load at startup.";
}

static const ICommandVTable Module_VTable = {
    { NULL, NULL },
    ModuleCmd_Execute,
    ModuleCmd_GetVerb,
    ModuleCmd_GetSummary,
    ModuleCmd_GetHelp,
    kModuleQualifiers,
    sizeof(kModuleQualifiers) / sizeof(kModuleQualifiers[0])
};

void RegisterModuleCommand(CommandRegistry *registry) {
    static ModuleCommand mod = { { &Module_VTable, 1 } };
    registry->Register(registry, (ICommand*)&mod);
}
