#ifndef WCL_COMMANDS_DEVTOOLS_H
#define WCL_COMMANDS_DEVTOOLS_H

#include "../include/wcl_internal.h"

bool DevTools_FindTool(const char *exe_name, bool prefer_msvc, char *out_path, size_t cap);
bool DevTools_AppendQuoted(char *buf, size_t cap, const char *arg);
int DevTools_RunOrDryRun(ExecutionContext *ctx, const char *label, const char *cmd, QualifierList *quals);
void RegisterDevToolsCommands(CommandRegistry *registry);

#endif /* WCL_COMMANDS_DEVTOOLS_H */
