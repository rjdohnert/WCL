#ifndef WCL_COMMANDS_DCL_EXTENDED_H
#define WCL_COMMANDS_DCL_EXTENDED_H

#include "../include/wcl_internal.h"
#include "../core/registry.h"

int ConnectCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int ExecutePipelineLine(ExecutionContext *ctx, CommandRegistry *registry, const char *pipeline_line);
void RegisterDclExtendedCommands(CommandRegistry *registry);

#endif /* WCL_COMMANDS_DCL_EXTENDED_H */
