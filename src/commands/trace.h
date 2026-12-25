#ifndef WCL_COMMANDS_TRACE_H
#define WCL_COMMANDS_TRACE_H

#include "../include/wcl_internal.h"

int WatchDirectoryNative(ExecutionContext *ctx, const char *dir, QualifierList *quals);
void RegisterTraceCommands(CommandRegistry *registry);

#endif /* WCL_COMMANDS_TRACE_H */
