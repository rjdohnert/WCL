/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * Public Native Module (DLL Plugin) ABI Header
 * ============================================================================ */

#ifndef WCL_MODULE_H
#define WCL_MODULE_H

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WCL_MODULE_ABI_VERSION 1

typedef struct WclModuleContext WclModuleContext;
typedef struct WclModuleRegistry WclModuleRegistry;

typedef struct WclModuleQualifierSpec {
    const char *name;
    unsigned int flags; /* 1=TAKES_VALUE, 2=REQUIRES_VAL, 4=NEGATABLE */
} WclModuleQualifierSpec;

typedef struct WclModuleQualifierList {
    int count;
    bool (*HasQualifier)(void *self, const char *name);
    const char* (*GetQualifierValue)(void *self, const char *name);
} WclModuleQualifierList;

typedef int (*WclModuleCommandFn)(
    WclModuleContext *ctx,
    int argc,
    char **argv,
    void *quals
);

typedef struct WclModuleCommandDef {
    const char *verb;
    const char *summary;
    const char *help;
    WclModuleCommandFn execute;
    const WclModuleQualifierSpec *qualifiers;
    size_t qualifier_count;
} WclModuleCommandDef;

typedef struct WclModuleApi {
    unsigned int abi_version;
    void (*PrintStatus)(WclModuleContext *ctx, char severity, const char *ident, const char *text);
    const char* (*GetSymbol)(WclModuleContext *ctx, const char *name);
    bool (*SetSymbol)(WclModuleContext *ctx, const char *name, const char *value);
    bool (*HasQualifier)(void *quals, const char *name);
    const char* (*GetQualifierValue)(void *quals, const char *name);
    bool (*RegisterCommand)(WclModuleRegistry *reg, const WclModuleCommandDef *def);
} WclModuleApi;

/* Exported by user DLL plugins:
 *   __declspec(dllexport) int WclModule_Init(const WclModuleApi *api, WclModuleRegistry *reg);
 *   __declspec(dllexport) void WclModule_Shutdown(void);   (optional)
 */
typedef int (*WclModuleInitFn)(const WclModuleApi *api, WclModuleRegistry *reg);
typedef void (*WclModuleShutdownFn)(void);

#ifdef __cplusplus
}
#endif

#endif /* WCL_MODULE_H */
