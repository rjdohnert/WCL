#ifndef WCL_COMMANDS_MODULES_H
#define WCL_COMMANDS_MODULES_H

#include "../include/wcl_internal.h"

void RegisterModuleCommand(CommandRegistry *registry);
void AutoLoadUserModules(ExecutionContext *ctx, CommandRegistry *registry);

#endif /* WCL_COMMANDS_MODULES_H */
