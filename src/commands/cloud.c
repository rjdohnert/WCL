/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * Cloud & Container Commands Module (standalone translation unit)
 *   CONTAINER (Docker / Podman / Compose)
 *   KUBE      (kubectl / Helm)
 *   AZURE     (az CLI)
 *   AWS       (aws CLI)
 *
 * Uses declarative QualifierSpec metadata, auto-detects native Windows CLIs
 * (PATH + standard install directories), supports /WSL fallback, /JSON,
 * /DRYRUN, /CONFIRM, and /LOG across all verbs.
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "cloud.h"

static void Cloud_AppendQuoted(char *dest, size_t cap, const char *arg) {
    if (!arg || !arg[0]) return;
    AppendString(dest, cap, " ");
    if (strchr(arg, ' ') && arg[0] != '"') {
        AppendString(dest, cap, "\"");
        AppendString(dest, cap, arg);
        AppendString(dest, cap, "\"");
    } else {
        AppendString(dest, cap, arg);
    }
}

static bool Cloud_FindTool(const char *exe_name, const char *const *extra_dirs,
    char *out_path, size_t cap) {
    if (!exe_name || !out_path || cap == 0) return false;
    out_path[0] = '\0';

    DWORD found = SearchPathA(NULL, exe_name, NULL, (DWORD)cap, out_path, NULL);
    if (found > 0 && found < cap) return true;

    if (extra_dirs) {
        for (int i = 0; extra_dirs[i]; ++i) {
            char cand[MAX_PATH];
            snprintf(cand, sizeof(cand), "%s\\%s", extra_dirs[i], exe_name);
            DWORD attr = GetFileAttributesA(cand);
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                CopyString(out_path, cap, cand);
                return true;
            }
        }
    }
    return false;
}

static bool Cloud_ResolvePrefix(const char *exe_name, const char *const *extra_dirs,
    bool use_wsl, bool dryrun, char *out_cmd, size_t cap, ExecutionContext *ctx) {
    if (use_wsl) {
        char wsl_path[MAX_PATH];
        if (!Cloud_FindTool("wsl.exe", NULL, wsl_path, sizeof(wsl_path))) {
            if (!dryrun) {
                ctx->PrintStatus(ctx, 'E', "NOTOOL", "wsl.exe was not found on PATH");
                return false;
            }
            CopyString(wsl_path, sizeof(wsl_path), "wsl.exe");
        }
        char base[64];
        CopyString(base, sizeof(base), exe_name);
        char *dot = strrchr(base, '.');
        if (dot) *dot = '\0';
        snprintf(out_cmd, cap, "\"%s\" %s", wsl_path, base);
        return true;
    }

    char found[MAX_PATH];
    if (Cloud_FindTool(exe_name, extra_dirs, found, sizeof(found))) {
        if (strchr(found, ' ')) snprintf(out_cmd, cap, "\"%s\"", found);
        else CopyString(out_cmd, cap, found);
        return true;
    }

    if (dryrun) {
        CopyString(out_cmd, cap, exe_name);
        return true;
    }

    char msg[160];
    snprintf(msg, sizeof(msg),
        "%s was not found on PATH or standard install dirs (install it or pass /WSL)", exe_name);
    ctx->PrintStatus(ctx, 'E', "NOTOOL", msg);
    return false;
}

static int Cloud_Exec(ExecutionContext *ctx, const char *verb, const char *cmd_line,
    bool is_mutating, const char *confirm_target, QualifierList *quals) {
    if (quals->HasQualifier(quals, "DRYRUN")) {
        char msg[WCL_MAX_INPUT];
        snprintf(msg, sizeof(msg), "%s -> %s", verb, cmd_line);
        ReportDryRun(ctx, "execute", msg);
        return 0;
    }
    if (is_mutating && quals->HasQualifier(quals, "CONFIRM")) {
        int confirmed = ConfirmMutation(ctx, verb, confirm_target ? confirm_target : "target");
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }
    if (ctx->verify_image || quals->HasQualifier(quals, "LOG")) {
        printf("  %s\n", cmd_line);
    }
    return LaunchExternalApplication(ctx, cmd_line);
}

/* ----------------------------------------------------------------------------
 * 1. CONTAINER Command (Docker / Podman / Compose)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kContainerQualifiers[] = {
    { "ALL",         QFLAG_NONE },
    { "NAME",        QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "PORT",        QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "VOLUME",      QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "DETACH",      QFLAG_NONE },
    { "INTERACTIVE", QFLAG_NONE },
    { "ENV",         QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "TAIL",        QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "FOLLOW",      QFLAG_NONE },
    { "TAG",         QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "FILE",        QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "PLATFORM",    QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "TARGET",      QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "NOCACHE",     QFLAG_NONE },
    { "JSON",        QFLAG_NONE },
    { "PODMAN",      QFLAG_NONE },
    { "WSL",         QFLAG_NONE },
    { "CONFIRM",     QFLAG_NONE },
    { "LOG",         QFLAG_NEGATABLE },
    { "DRYRUN",      QFLAG_NONE }
};

typedef struct ContainerCommand { struct ICommand base; } ContainerCommand;

static int ContainerCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG",
            "CONTAINER requires an action (LIST, IMAGES, RUN, START, STOP, RESTART, REMOVE, LOGS, EXEC, BUILD, PULL, PUSH, INSPECT, PRUNE, COMPOSE, NETWORK, VOLUME, STATS, TOP)");
        return 1;
    }

    static const char *const kDockerDirs[] = {
        "C:\\Program Files\\Docker\\Docker\\resources\\bin",
        NULL
    };
    static const char *const kPodmanDirs[] = {
        "C:\\Program Files\\RedHat\\Podman",
        NULL
    };

    bool use_wsl = quals->HasQualifier(quals, "WSL");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool want_podman = quals->HasQualifier(quals, "PODMAN");
    bool json = quals->HasQualifier(quals, "JSON");

    char prefix[MAX_PATH + 32];
    if (want_podman) {
        if (!Cloud_ResolvePrefix("podman.exe", kPodmanDirs, use_wsl, dryrun, prefix, sizeof(prefix), ctx))
            return 1;
    } else if (!use_wsl) {
        char probe[MAX_PATH];
        if (Cloud_FindTool("docker.exe", kDockerDirs, probe, sizeof(probe))) {
            Cloud_ResolvePrefix("docker.exe", kDockerDirs, false, dryrun, prefix, sizeof(prefix), ctx);
        } else if (Cloud_FindTool("podman.exe", kPodmanDirs, probe, sizeof(probe))) {
            Cloud_ResolvePrefix("podman.exe", kPodmanDirs, false, dryrun, prefix, sizeof(prefix), ctx);
        } else if (!Cloud_ResolvePrefix("docker.exe", kDockerDirs, false, dryrun, prefix, sizeof(prefix), ctx)) {
            return 1;
        }
    } else {
        if (!Cloud_ResolvePrefix("docker.exe", kDockerDirs, true, dryrun, prefix, sizeof(prefix), ctx))
            return 1;
    }

    const char *act = argv[1];
    char cmd[WCL_MAX_INPUT];
    CopyString(cmd, sizeof(cmd), prefix);
    bool mutating = false;
    const char *target = (argc >= 3) ? argv[2] : act;

    if (MatchesPrefix(act, "LIST") || _stricmp(act, "PS") == 0) {
        AppendString(cmd, sizeof(cmd), " ps");
        if (quals->HasQualifier(quals, "ALL")) AppendString(cmd, sizeof(cmd), " -a");
        if (json) AppendString(cmd, sizeof(cmd), " --format \"{{json .}}\"");
    } else if (MatchesPrefix(act, "IMAGES")) {
        AppendString(cmd, sizeof(cmd), " images");
        if (json) AppendString(cmd, sizeof(cmd), " --format \"{{json .}}\"");
    } else if (MatchesPrefix(act, "RUN")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " run");
        if (quals->HasQualifier(quals, "DETACH")) AppendString(cmd, sizeof(cmd), " -d");
        if (quals->HasQualifier(quals, "INTERACTIVE")) AppendString(cmd, sizeof(cmd), " -it");
        if (quals->HasQualifier(quals, "NAME")) {
            AppendString(cmd, sizeof(cmd), " --name");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "NAME"));
        }
        if (quals->HasQualifier(quals, "PORT")) {
            AppendString(cmd, sizeof(cmd), " -p");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "PORT"));
        }
        if (quals->HasQualifier(quals, "VOLUME")) {
            AppendString(cmd, sizeof(cmd), " -v");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "VOLUME"));
        }
        if (quals->HasQualifier(quals, "ENV")) {
            AppendString(cmd, sizeof(cmd), " -e");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "ENV"));
        }
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "START")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " start");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "STOP")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " stop");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "RESTART")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " restart");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "REMOVE") || _stricmp(act, "RM") == 0) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " rm -f");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "LOGS")) {
        AppendString(cmd, sizeof(cmd), " logs");
        if (quals->HasQualifier(quals, "FOLLOW")) AppendString(cmd, sizeof(cmd), " -f");
        if (quals->HasQualifier(quals, "TAIL")) {
            AppendString(cmd, sizeof(cmd), " --tail");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "TAIL"));
        }
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "EXEC")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " exec");
        if (quals->HasQualifier(quals, "INTERACTIVE")) AppendString(cmd, sizeof(cmd), " -it");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "BUILD")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " build");
        if (quals->HasQualifier(quals, "TAG")) {
            AppendString(cmd, sizeof(cmd), " -t");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "TAG"));
        }
        if (quals->HasQualifier(quals, "FILE")) {
            AppendString(cmd, sizeof(cmd), " -f");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "FILE"));
        }
        if (quals->HasQualifier(quals, "PLATFORM")) {
            AppendString(cmd, sizeof(cmd), " --platform");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "PLATFORM"));
        }
        if (quals->HasQualifier(quals, "TARGET")) {
            AppendString(cmd, sizeof(cmd), " --target");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "TARGET"));
        }
        if (quals->HasQualifier(quals, "NOCACHE")) {
            AppendString(cmd, sizeof(cmd), " --no-cache");
        }
        if (argc >= 3) {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            AppendString(cmd, sizeof(cmd), " .");
        }
    } else if (MatchesPrefix(act, "PULL")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " pull");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "PUSH")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " push");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "INSPECT")) {
        AppendString(cmd, sizeof(cmd), " inspect");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "PRUNE")) {
        mutating = true;
        target = "unused containers/images/volumes";
        AppendString(cmd, sizeof(cmd), " system prune -f");
        if (quals->HasQualifier(quals, "ALL")) AppendString(cmd, sizeof(cmd), " -a");
    } else if (MatchesPrefix(act, "COMPOSE")) {
        AppendString(cmd, sizeof(cmd), " compose");
        if (quals->HasQualifier(quals, "FILE")) {
            AppendString(cmd, sizeof(cmd), " -f");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "FILE"));
        }
        if (argc >= 3) {
            const char *sub = argv[2];
            if (MatchesPrefix(sub, "UP")) {
                mutating = true;
                AppendString(cmd, sizeof(cmd), " up");
                if (quals->HasQualifier(quals, "DETACH")) AppendString(cmd, sizeof(cmd), " -d");
            } else if (MatchesPrefix(sub, "DOWN")) {
                mutating = true;
                AppendString(cmd, sizeof(cmd), " down");
            } else if (MatchesPrefix(sub, "PS") || MatchesPrefix(sub, "LIST")) {
                AppendString(cmd, sizeof(cmd), " ps");
                if (json) AppendString(cmd, sizeof(cmd), " --format json");
            } else if (MatchesPrefix(sub, "LOGS")) {
                AppendString(cmd, sizeof(cmd), " logs");
                if (quals->HasQualifier(quals, "FOLLOW")) AppendString(cmd, sizeof(cmd), " -f");
                if (quals->HasQualifier(quals, "TAIL")) {
                    AppendString(cmd, sizeof(cmd), " --tail");
                    Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "TAIL"));
                }
            } else {
                Cloud_AppendQuoted(cmd, sizeof(cmd), sub);
            }
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            AppendString(cmd, sizeof(cmd), " ps");
        }
    } else if (MatchesPrefix(act, "NETWORK")) {
        AppendString(cmd, sizeof(cmd), " network");
        if (argc >= 3) {
            const char *sub = argv[2];
            if (MatchesPrefix(sub, "LIST") || _stricmp(sub, "LS") == 0) {
                AppendString(cmd, sizeof(cmd), " ls");
                if (json) AppendString(cmd, sizeof(cmd), " --format \"{{json .}}\"");
            } else if (MatchesPrefix(sub, "REMOVE") || _stricmp(sub, "RM") == 0) {
                mutating = true;
                AppendString(cmd, sizeof(cmd), " rm");
            } else if (MatchesPrefix(sub, "CREATE")) {
                mutating = true;
                AppendString(cmd, sizeof(cmd), " create");
            } else {
                Cloud_AppendQuoted(cmd, sizeof(cmd), sub);
            }
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            AppendString(cmd, sizeof(cmd), " ls");
        }
    } else if (MatchesPrefix(act, "VOLUME")) {
        AppendString(cmd, sizeof(cmd), " volume");
        if (argc >= 3) {
            const char *sub = argv[2];
            if (MatchesPrefix(sub, "LIST") || _stricmp(sub, "LS") == 0) {
                AppendString(cmd, sizeof(cmd), " ls");
                if (json) AppendString(cmd, sizeof(cmd), " --format \"{{json .}}\"");
            } else if (MatchesPrefix(sub, "REMOVE") || _stricmp(sub, "RM") == 0) {
                mutating = true;
                AppendString(cmd, sizeof(cmd), " rm");
            } else if (MatchesPrefix(sub, "CREATE")) {
                mutating = true;
                AppendString(cmd, sizeof(cmd), " create");
            } else {
                Cloud_AppendQuoted(cmd, sizeof(cmd), sub);
            }
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            AppendString(cmd, sizeof(cmd), " ls");
        }
    } else if (MatchesPrefix(act, "STATS")) {
        AppendString(cmd, sizeof(cmd), " stats --no-stream");
        if (json) AppendString(cmd, sizeof(cmd), " --format \"{{json .}}\"");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "TOP")) {
        AppendString(cmd, sizeof(cmd), " top");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else {
        for (int i = 1; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }

    return Cloud_Exec(ctx, "CONTAINER", cmd, mutating, target, quals);
}

static const char* ContainerCmd_GetVerb(ICommand *self) { (void)self; return "CONTAINER"; }
static const char* ContainerCmd_GetSummary(ICommand *self) { (void)self; return "Manages Docker/Podman containers, images, compose stacks, networks, and volumes."; }
static const char* ContainerCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CONTAINER <action> [args...] [/ALL] [/NAME=] [/PORT=] [/VOLUME=] [/ENV=] [/DETACH]\n"
           "          [/INTERACTIVE] [/TAIL=n] [/FOLLOW] [/TAG=] [/FILE=] [/PLATFORM=]\n"
           "          [/TARGET=] [/NOCACHE] [/JSON] [/PODMAN] [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]\n"
           "  Actions: LIST|PS, IMAGES, RUN, START, STOP, RESTART, REMOVE|RM, LOGS, EXEC,\n"
           "           BUILD, PULL, PUSH, INSPECT, PRUNE, COMPOSE [UP|DOWN|PS|LOGS],\n"
           "           NETWORK [LIST|CREATE|REMOVE], VOLUME [LIST|CREATE|REMOVE], STATS, TOP.";
}

static const ICommandVTable Container_VTable = {
    { NULL, NULL }, ContainerCmd_Execute, ContainerCmd_GetVerb,
    ContainerCmd_GetSummary, ContainerCmd_GetHelp,
    kContainerQualifiers, sizeof(kContainerQualifiers) / sizeof(kContainerQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 2. KUBE Command (kubectl / Helm)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kKubeQualifiers[] = {
    { "NAMESPACE", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "CONTEXT",   QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "ALL",       QFLAG_NONE },
    { "OUTPUT",    QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "JSON",      QFLAG_NONE },
    { "TAIL",      QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "FOLLOW",    QFLAG_NONE },
    { "CONTAINER", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "REPLICAS",  QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "WSL",       QFLAG_NONE },
    { "CONFIRM",   QFLAG_NONE },
    { "LOG",       QFLAG_NEGATABLE },
    { "DRYRUN",    QFLAG_NONE }
};

typedef struct KubeCommand { struct ICommand base; } KubeCommand;

static int KubeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG",
            "KUBE requires an action (GET, DESCRIBE, LOGS, APPLY, DELETE, EXEC, SCALE, CONTEXT, NAMESPACE, PORT_FORWARD, ROLLOUT, EVENTS, TOP, COPY, HELM)");
        return 1;
    }

    static const char *const kKubeDirs[] = {
        "C:\\Program Files\\Docker\\Docker\\resources\\bin",
        NULL
    };
    bool use_wsl = quals->HasQualifier(quals, "WSL");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool json = quals->HasQualifier(quals, "JSON");
    const char *act = argv[1];

    char cmd[WCL_MAX_INPUT];
    char prefix[MAX_PATH + 32];
    bool mutating = false;
    const char *target = (argc >= 3) ? argv[2] : act;

    if (MatchesPrefix(act, "HELM")) {
        if (!Cloud_ResolvePrefix("helm.exe", NULL, use_wsl, dryrun, prefix, sizeof(prefix), ctx))
            return 1;
        CopyString(cmd, sizeof(cmd), prefix);
        if (quals->HasQualifier(quals, "NAMESPACE")) {
            AppendString(cmd, sizeof(cmd), " -n");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "NAMESPACE"));
        }
        if (quals->HasQualifier(quals, "CONTEXT")) {
            AppendString(cmd, sizeof(cmd), " --kube-context");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "CONTEXT"));
        }
        if (argc >= 3 && (MatchesPrefix(argv[2], "INSTALL") || MatchesPrefix(argv[2], "UPGRADE") ||
            MatchesPrefix(argv[2], "UNINSTALL") || MatchesPrefix(argv[2], "DELETE"))) {
            mutating = true;
        }
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        if (json) AppendString(cmd, sizeof(cmd), " -o json");
        return Cloud_Exec(ctx, "KUBE HELM", cmd, mutating, target, quals);
    }

    if (!Cloud_ResolvePrefix("kubectl.exe", kKubeDirs, use_wsl, dryrun, prefix, sizeof(prefix), ctx))
        return 1;
    CopyString(cmd, sizeof(cmd), prefix);

    if (MatchesPrefix(act, "GET")) {
        AppendString(cmd, sizeof(cmd), " get");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "DESCRIBE")) {
        AppendString(cmd, sizeof(cmd), " describe");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "LOGS")) {
        AppendString(cmd, sizeof(cmd), " logs");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        if (quals->HasQualifier(quals, "FOLLOW")) AppendString(cmd, sizeof(cmd), " -f");
        if (quals->HasQualifier(quals, "TAIL")) {
            AppendString(cmd, sizeof(cmd), " --tail=");
            AppendString(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "TAIL"));
        }
        if (quals->HasQualifier(quals, "CONTAINER")) {
            AppendString(cmd, sizeof(cmd), " -c");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "CONTAINER"));
        }
    } else if (MatchesPrefix(act, "APPLY")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " apply -f");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "DELETE")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " delete");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "EXEC")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " exec -it");
        if (argc >= 3) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[2]);
        if (quals->HasQualifier(quals, "CONTAINER")) {
            AppendString(cmd, sizeof(cmd), " -c");
            Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "CONTAINER"));
        }
        if (argc >= 4) {
            AppendString(cmd, sizeof(cmd), " --");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (MatchesPrefix(act, "SCALE")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " scale");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        if (quals->HasQualifier(quals, "REPLICAS")) {
            AppendString(cmd, sizeof(cmd), " --replicas=");
            AppendString(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "REPLICAS"));
        }
    } else if (MatchesPrefix(act, "CONTEXT")) {
        if (argc >= 3) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " config use-context");
            Cloud_AppendQuoted(cmd, sizeof(cmd), argv[2]);
        } else {
            AppendString(cmd, sizeof(cmd), " config get-contexts");
        }
    } else if (MatchesPrefix(act, "NAMESPACE")) {
        if (argc >= 3) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " config set-context --current --namespace=");
            AppendString(cmd, sizeof(cmd), argv[2]);
        } else {
            AppendString(cmd, sizeof(cmd), " get namespaces");
        }
    } else if (MatchesPrefix(act, "PORT_FORWARD") || _stricmp(act, "PF") == 0) {
        AppendString(cmd, sizeof(cmd), " port-forward");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "ROLLOUT")) {
        AppendString(cmd, sizeof(cmd), " rollout");
        if (argc >= 3 && (MatchesPrefix(argv[2], "RESTART") || MatchesPrefix(argv[2], "UNDO"))) {
            mutating = true;
        }
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "EVENTS")) {
        AppendString(cmd, sizeof(cmd), " get events --sort-by=.lastTimestamp");
    } else if (MatchesPrefix(act, "TOP")) {
        AppendString(cmd, sizeof(cmd), " top");
        if (argc >= 3) {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            AppendString(cmd, sizeof(cmd), " pods");
        }
    } else if (MatchesPrefix(act, "COPY") || _stricmp(act, "CP") == 0) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " cp");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else {
        for (int i = 1; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }

    if (quals->HasQualifier(quals, "CONTEXT") && !MatchesPrefix(act, "CONTEXT")) {
        AppendString(cmd, sizeof(cmd), " --context");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "CONTEXT"));
    }
    if (quals->HasQualifier(quals, "ALL")) {
        AppendString(cmd, sizeof(cmd), " -A");
    } else if (quals->HasQualifier(quals, "NAMESPACE")) {
        AppendString(cmd, sizeof(cmd), " -n");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "NAMESPACE"));
    }
    if (json) {
        AppendString(cmd, sizeof(cmd), " -o json");
    } else if (quals->HasQualifier(quals, "OUTPUT")) {
        AppendString(cmd, sizeof(cmd), " -o");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OUTPUT"));
    }

    return Cloud_Exec(ctx, "KUBE", cmd, mutating, target, quals);
}

static const char* KubeCmd_GetVerb(ICommand *self) { (void)self; return "KUBE"; }
static const char* KubeCmd_GetSummary(ICommand *self) { (void)self; return "Manages Kubernetes clusters (kubectl) and Helm releases."; }
static const char* KubeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "KUBE <action> [args...] [/NAMESPACE=ns] [/CONTEXT=ctx] [/ALL] [/OUTPUT=fmt] [/JSON]\n"
           "     [/TAIL=n] [/FOLLOW] [/CONTAINER=c] [/REPLICAS=n] [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]\n"
           "  Actions: GET, DESCRIBE, LOGS, APPLY, DELETE, EXEC, SCALE, CONTEXT, NAMESPACE,\n"
           "           PORT_FORWARD|PF, ROLLOUT [STATUS|RESTART|UNDO], EVENTS, TOP, COPY|CP, HELM.";
}

static const ICommandVTable Kube_VTable = {
    { NULL, NULL }, KubeCmd_Execute, KubeCmd_GetVerb,
    KubeCmd_GetSummary, KubeCmd_GetHelp,
    kKubeQualifiers, sizeof(kKubeQualifiers) / sizeof(kKubeQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 3. AZURE Command (az CLI)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kAzureQualifiers[] = {
    { "DEVICE_CODE",  QFLAG_NONE },
    { "LOCATION",     QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "GROUP",        QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "SUBSCRIPTION", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "OUTPUT",       QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "JSON",         QFLAG_NONE },
    { "WSL",          QFLAG_NONE },
    { "CONFIRM",      QFLAG_NONE },
    { "LOG",          QFLAG_NEGATABLE },
    { "DRYRUN",       QFLAG_NONE }
};

typedef struct AzureCommand { struct ICommand base; } AzureCommand;

static int AzureCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG",
            "AZURE requires an action (LOGIN, LOGOUT, ACCOUNT, GROUP, VM, STORAGE, AKS, ACR, WEBAPP, FUNCTION, KEYVAULT, EXEC)");
        return 1;
    }

    static const char *const kAzDirs[] = {
        "C:\\Program Files\\Microsoft SDKs\\Azure\\CLI2\\wbin",
        "C:\\Program Files (x86)\\Microsoft SDKs\\Azure\\CLI2\\wbin",
        NULL
    };
    bool use_wsl = quals->HasQualifier(quals, "WSL");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool json = quals->HasQualifier(quals, "JSON");

    char prefix[MAX_PATH + 32];
    if (!Cloud_ResolvePrefix(use_wsl ? "az" : "az.cmd", kAzDirs, use_wsl, dryrun, prefix, sizeof(prefix), ctx))
        return 1;

    const char *act = argv[1];
    char cmd[WCL_MAX_INPUT];
    CopyString(cmd, sizeof(cmd), prefix);
    bool mutating = false;
    const char *target = (argc >= 3) ? argv[2] : act;

    if (MatchesPrefix(act, "LOGIN")) {
        AppendString(cmd, sizeof(cmd), " login");
        if (quals->HasQualifier(quals, "DEVICE_CODE")) AppendString(cmd, sizeof(cmd), " --use-device-code");
    } else if (MatchesPrefix(act, "LOGOUT")) {
        mutating = true;
        AppendString(cmd, sizeof(cmd), " logout");
    } else if (MatchesPrefix(act, "ACCOUNT")) {
        AppendString(cmd, sizeof(cmd), " account");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " list");
        } else if (argc > 2 && MatchesPrefix(argv[2], "SET")) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " set");
            if (quals->HasQualifier(quals, "SUBSCRIPTION")) {
                AppendString(cmd, sizeof(cmd), " --subscription");
                Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "SUBSCRIPTION"));
            }
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2) {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            AppendString(cmd, sizeof(cmd), " show");
        }
    } else if (MatchesPrefix(act, "GROUP")) {
        AppendString(cmd, sizeof(cmd), " group");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " list");
        } else if (argc > 2 && MatchesPrefix(argv[2], "DELETE")) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " delete --yes -n");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (MatchesPrefix(act, "VM")) {
        AppendString(cmd, sizeof(cmd), " vm");
        if (argc > 2 && (MatchesPrefix(argv[2], "START") || MatchesPrefix(argv[2], "STOP") ||
            MatchesPrefix(argv[2], "DEALLOCATE") || MatchesPrefix(argv[2], "RESTART") ||
            MatchesPrefix(argv[2], "DELETE"))) {
            mutating = true;
        }
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "STORAGE")) {
        AppendString(cmd, sizeof(cmd), " storage");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " blob list");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "UPLOAD")) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " blob upload");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "DOWNLOAD")) {
            AppendString(cmd, sizeof(cmd), " blob download");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "DELETE")) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " blob delete");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (MatchesPrefix(act, "AKS")) {
        AppendString(cmd, sizeof(cmd), " aks");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " list");
        } else if (argc > 2 && MatchesPrefix(argv[2], "CREDENTIALS") && argc >= 4) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " get-credentials");
            Cloud_AppendQuoted(cmd, sizeof(cmd), argv[3]);
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (MatchesPrefix(act, "ACR")) {
        AppendString(cmd, sizeof(cmd), " acr");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "WEBAPP")) {
        AppendString(cmd, sizeof(cmd), " webapp");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "FUNCTION")) {
        AppendString(cmd, sizeof(cmd), " functionapp");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "KEYVAULT")) {
        AppendString(cmd, sizeof(cmd), " keyvault");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "EXEC")) {
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else {
        for (int i = 1; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }

    if (quals->HasQualifier(quals, "GROUP")) {
        AppendString(cmd, sizeof(cmd), " --resource-group");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "GROUP"));
    }
    if (quals->HasQualifier(quals, "LOCATION")) {
        AppendString(cmd, sizeof(cmd), " --location");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "LOCATION"));
    }
    if (json) {
        AppendString(cmd, sizeof(cmd), " --output json");
    } else if (quals->HasQualifier(quals, "OUTPUT")) {
        AppendString(cmd, sizeof(cmd), " --output");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OUTPUT"));
    }
    return Cloud_Exec(ctx, "AZURE", cmd, mutating, target, quals);
}

static const char* AzureCmd_GetVerb(ICommand *self) { (void)self; return "AZURE"; }
static const char* AzureCmd_GetSummary(ICommand *self) { (void)self; return "Manages Microsoft Azure resources via the az CLI."; }
static const char* AzureCmd_GetHelp(ICommand *self) {
    (void)self;
    return "AZURE <action> [args...] [/GROUP=rg] [/LOCATION=loc] [/SUBSCRIPTION=sub] [/OUTPUT=fmt]\n"
           "      [/JSON] [/DEVICE_CODE] [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]\n"
           "  Actions: LOGIN, LOGOUT, ACCOUNT [LIST|SET], GROUP, VM, STORAGE [LIST|UPLOAD|DOWNLOAD|DELETE],\n"
           "           AKS [LIST|CREDENTIALS], ACR, WEBAPP, FUNCTION, KEYVAULT, EXEC.";
}

static const ICommandVTable Azure_VTable = {
    { NULL, NULL }, AzureCmd_Execute, AzureCmd_GetVerb,
    AzureCmd_GetSummary, AzureCmd_GetHelp,
    kAzureQualifiers, sizeof(kAzureQualifiers) / sizeof(kAzureQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 4. AWS Command (aws CLI)
 * ---------------------------------------------------------------------------- */
static const QualifierSpec kAwsQualifiers[] = {
    { "REGION",  QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "PROFILE", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "OUTPUT",  QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "JSON",    QFLAG_NONE },
    { "PAYLOAD", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "WSL",     QFLAG_NONE },
    { "CONFIRM", QFLAG_NONE },
    { "LOG",     QFLAG_NEGATABLE },
    { "DRYRUN",  QFLAG_NONE }
};

typedef struct AwsCommand { struct ICommand base; } AwsCommand;

static int AwsCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG",
            "AWS requires an action (LOGIN, IDENTITY, CONFIGURE, S3, EC2, EKS, ECR, LAMBDA, LOGS, SECRETS, SSM, CFN|STACK, EXEC)");
        return 1;
    }

    static const char *const kAwsDirs[] = {
        "C:\\Program Files\\Amazon\\AWSCLIV2",
        NULL
    };
    bool use_wsl = quals->HasQualifier(quals, "WSL");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool json = quals->HasQualifier(quals, "JSON");

    char prefix[MAX_PATH + 32];
    if (!Cloud_ResolvePrefix("aws.exe", kAwsDirs, use_wsl, dryrun, prefix, sizeof(prefix), ctx))
        return 1;

    const char *act = argv[1];
    char cmd[WCL_MAX_INPUT];
    CopyString(cmd, sizeof(cmd), prefix);
    bool mutating = false;
    const char *target = (argc >= 3) ? argv[2] : act;

    if (MatchesPrefix(act, "LOGIN")) {
        AppendString(cmd, sizeof(cmd), " sso login");
    } else if (MatchesPrefix(act, "IDENTITY")) {
        AppendString(cmd, sizeof(cmd), " sts get-caller-identity");
    } else if (MatchesPrefix(act, "CONFIGURE")) {
        AppendString(cmd, sizeof(cmd), " configure");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (_stricmp(act, "S3") == 0) {
        AppendString(cmd, sizeof(cmd), " s3");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " ls");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "COPY")) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " cp");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "SYNC")) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " sync");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "PRESIGN")) {
            AppendString(cmd, sizeof(cmd), " presign");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "REMOVE")) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " rm");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (_stricmp(act, "EC2") == 0) {
        AppendString(cmd, sizeof(cmd), " ec2");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " describe-instances");
        } else if (argc > 2 && MatchesPrefix(argv[2], "START") && argc >= 4) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " start-instances --instance-ids");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "STOP") && argc >= 4) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " stop-instances --instance-ids");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else if (argc > 2 && MatchesPrefix(argv[2], "REBOOT") && argc >= 4) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " reboot-instances --instance-ids");
            for (int i = 3; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (_stricmp(act, "EKS") == 0) {
        AppendString(cmd, sizeof(cmd), " eks");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " list-clusters");
        } else if (argc > 2 && MatchesPrefix(argv[2], "KUBECONFIG") && argc >= 4) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " update-kubeconfig --name");
            Cloud_AppendQuoted(cmd, sizeof(cmd), argv[3]);
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (_stricmp(act, "ECR") == 0) {
        AppendString(cmd, sizeof(cmd), " ecr");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "LAMBDA")) {
        AppendString(cmd, sizeof(cmd), " lambda");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " list-functions");
        } else if (argc > 2 && MatchesPrefix(argv[2], "INVOKE") && argc >= 4) {
            mutating = true;
            AppendString(cmd, sizeof(cmd), " invoke --function-name");
            Cloud_AppendQuoted(cmd, sizeof(cmd), argv[3]);
            if (quals->HasQualifier(quals, "PAYLOAD")) {
                AppendString(cmd, sizeof(cmd), " --payload");
                Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "PAYLOAD"));
            }
            AppendString(cmd, sizeof(cmd), " response.json");
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (MatchesPrefix(act, "LOGS")) {
        AppendString(cmd, sizeof(cmd), " logs tail");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (MatchesPrefix(act, "SECRETS")) {
        AppendString(cmd, sizeof(cmd), " secretsmanager");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " list-secrets");
        } else if (argc > 2 && MatchesPrefix(argv[2], "GET") && argc >= 4) {
            AppendString(cmd, sizeof(cmd), " get-secret-value --secret-id");
            Cloud_AppendQuoted(cmd, sizeof(cmd), argv[3]);
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (_stricmp(act, "SSM") == 0) {
        AppendString(cmd, sizeof(cmd), " ssm");
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else if (_stricmp(act, "CFN") == 0 || MatchesPrefix(act, "STACK")) {
        AppendString(cmd, sizeof(cmd), " cloudformation");
        if (argc > 2 && MatchesPrefix(argv[2], "LIST")) {
            AppendString(cmd, sizeof(cmd), " list-stacks");
        } else {
            for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
        }
    } else if (MatchesPrefix(act, "EXEC")) {
        for (int i = 2; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    } else {
        for (int i = 1; i < argc; ++i) Cloud_AppendQuoted(cmd, sizeof(cmd), argv[i]);
    }

    if (quals->HasQualifier(quals, "REGION")) {
        AppendString(cmd, sizeof(cmd), " --region");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "REGION"));
    }
    if (quals->HasQualifier(quals, "PROFILE")) {
        AppendString(cmd, sizeof(cmd), " --profile");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "PROFILE"));
    }
    if (json) {
        AppendString(cmd, sizeof(cmd), " --output json");
    } else if (quals->HasQualifier(quals, "OUTPUT")) {
        AppendString(cmd, sizeof(cmd), " --output");
        Cloud_AppendQuoted(cmd, sizeof(cmd), quals->GetQualifierValue(quals, "OUTPUT"));
    }
    return Cloud_Exec(ctx, "AWS", cmd, mutating, target, quals);
}

static const char* AwsCmd_GetVerb(ICommand *self) { (void)self; return "AWS"; }
static const char* AwsCmd_GetSummary(ICommand *self) { (void)self; return "Manages Amazon Web Services resources via the aws CLI."; }
static const char* AwsCmd_GetHelp(ICommand *self) {
    (void)self;
    return "AWS <action> [args...] [/REGION=r] [/PROFILE=p] [/OUTPUT=fmt] [/JSON] [/PAYLOAD=file]\n"
           "    [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]\n"
           "  Actions: LOGIN, IDENTITY, CONFIGURE, S3 [LIST|COPY|SYNC|PRESIGN|REMOVE],\n"
           "           EC2 [LIST|START|STOP|REBOOT], EKS [LIST|KUBECONFIG], ECR,\n"
           "           LAMBDA [LIST|INVOKE], LOGS, SECRETS [LIST|GET], SSM, CFN|STACK, EXEC.";
}

static const ICommandVTable Aws_VTable = {
    { NULL, NULL }, AwsCmd_Execute, AwsCmd_GetVerb,
    AwsCmd_GetSummary, AwsCmd_GetHelp,
    kAwsQualifiers, sizeof(kAwsQualifiers) / sizeof(kAwsQualifiers[0])
};

void RegisterCloudCommands(CommandRegistry *registry) {
    static ContainerCommand container_cmd = { { &Container_VTable, 1 } };
    static KubeCommand kube_cmd = { { &Kube_VTable, 1 } };
    static AzureCommand azure_cmd = { { &Azure_VTable, 1 } };
    static AwsCommand aws_cmd = { { &Aws_VTable, 1 } };
    registry->Register(registry, (ICommand*)&container_cmd);
    registry->Register(registry, (ICommand*)&kube_cmd);
    registry->Register(registry, (ICommand*)&azure_cmd);
    registry->Register(registry, (ICommand*)&aws_cmd);
}
