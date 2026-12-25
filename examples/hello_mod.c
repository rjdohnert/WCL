/* Example WCL Native DLL Module (compile with: clang -shared -Isrc/include examples/hello_mod.c -o hello_mod.dll) */
#include <stdio.h>
#include "wcl_module.h"

static const WclModuleApi *g_api = NULL;

static int Hello_Execute(WclModuleContext *ctx, int argc, char **argv, void *quals) {
    (void)ctx; (void)quals;
    const char *who = (argc >= 2 && argv[1][0] != '/') ? argv[1] : "World";
    printf("HELLO_MOD: Hello, %s!\n", who);
    fflush(stdout);
    return 0;
}

static const WclModuleQualifierSpec kHelloQuals[] = {
    { "LOG", 4 /* QFLAG_NEGATABLE */ }
};

__declspec(dllexport) int WclModule_Init(const WclModuleApi *api, WclModuleRegistry *reg) {
    if (!api || api->abi_version != WCL_MODULE_ABI_VERSION) return 1;
    g_api = api;
    WclModuleCommandDef def = {
        "HELLO",
        "Sample native DLL plugin greeting command.",
        "HELLO [name] [/LOG]\n  Prints a greeting from hello_mod.dll.",
        Hello_Execute,
        kHelloQuals,
        1
    };
    return api->RegisterCommand(reg, &def) ? 0 : 1;
}

__declspec(dllexport) void WclModule_Shutdown(void) {
    g_api = NULL;
}
