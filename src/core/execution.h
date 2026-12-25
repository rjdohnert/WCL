#ifndef WCL_CORE_EXECUTION_H
#define WCL_CORE_EXECUTION_H

#include "../include/wcl_internal.h"

bool WrapScriptCommand(const char *raw_cmd, char *wrapped, size_t cap);
bool WclRunCapture(const char *app_path, const char *command_line,
                   bool merge_stderr, char *output, size_t output_capacity,
                   DWORD *exit_code);
int LaunchExternalApplication(ExecutionContext *ctx, const char *command);
int ExecuteCommandLine(ExecutionContext *ctx, CommandRegistry *registry, const char *line, bool from_script);

#endif /* WCL_CORE_EXECUTION_H */
