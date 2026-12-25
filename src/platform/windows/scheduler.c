#include "../../include/wcl_internal.h"
#include "scheduler.h"

typedef struct RunCommand {
    struct ICommand base;
} RunCommand;

bool AppendRepeated(char *dest, size_t capacity, char value, size_t count) {
    size_t length = strlen(dest);
    if (length >= capacity || count >= capacity - length) return false;
    memset(dest + length, value, count);
    dest[length + count] = '\0';
    return true;
}

bool AppendWindowsArgument(char *command_line, size_t capacity, const char *argument) {
    bool needs_quotes = !argument[0];
    for (const char *p = argument; *p; ++p) {
        if (isspace((unsigned char)*p) || *p == '"') {
            needs_quotes = true;
            break;
        }
    }
    if (!needs_quotes) return AppendString(command_line, capacity, argument);

    if (!AppendString(command_line, capacity, "\"")) return false;
    size_t backslashes = 0;
    for (const char *p = argument; *p; ++p) {
        if (*p == '\\') {
            backslashes++;
            continue;
        }
        if (*p == '"') {
            if (!AppendRepeated(command_line, capacity, '\\', backslashes * 2 + 1) ||
                !AppendString(command_line, capacity, "\"")) return false;
        } else {
            if (!AppendRepeated(command_line, capacity, '\\', backslashes) ||
                !AppendRepeated(command_line, capacity, *p, 1)) return false;
        }
        backslashes = 0;
    }
    return AppendRepeated(command_line, capacity, '\\', backslashes * 2) &&
        AppendString(command_line, capacity, "\"");
}

bool GetTaskSchedulerPath(char *path, size_t capacity) {
    UINT length = GetSystemDirectoryA(path, (UINT)capacity);
    if (!length || length >= capacity) return false;
    return AppendString(path, capacity, "\\schtasks.exe");
}

bool RunTaskSchedulerCommand(const char *arguments, char *output, size_t output_capacity,
    DWORD *exit_code) {
    if (!output_capacity) return false;
    output[0] = '\0';

    char scheduler_path[MAX_PATH];
    if (!GetTaskSchedulerPath(scheduler_path, sizeof(scheduler_path))) return false;
    char command_line[WCL_MAX_INPUT];
    command_line[0] = '\0';
    if (!AppendWindowsArgument(command_line, sizeof(command_line), scheduler_path) ||
        !AppendString(command_line, sizeof(command_line), " ") ||
        !AppendString(command_line, sizeof(command_line), arguments)) return false;

    SECURITY_ATTRIBUTES security = { sizeof(security), NULL, TRUE };
    HANDLE read_pipe = NULL;
    HANDLE write_pipe = NULL;
    if (!CreatePipe(&read_pipe, &write_pipe, &security, 0) ||
        !SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0)) {
        if (read_pipe) CloseHandle(read_pipe);
        if (write_pipe) CloseHandle(write_pipe);
        return false;
    }
    HANDLE null_input = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (null_input == INVALID_HANDLE_VALUE) {
        CloseHandle(read_pipe);
        CloseHandle(write_pipe);
        return false;
    }

    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = null_input;
    startup.hStdOutput = write_pipe;
    startup.hStdError = write_pipe;
    ZeroMemory(&process, sizeof(process));
    BOOL created = CreateProcessA(scheduler_path, command_line, NULL, NULL, TRUE,
        CREATE_NO_WINDOW, NULL, NULL, &startup, &process);
    CloseHandle(null_input);
    CloseHandle(write_pipe);
    if (!created) {
        CloseHandle(read_pipe);
        return false;
    }

    bool success = true;
    bool overflow = false;
    bool read_error = false;
    size_t written = 0;
    char buffer[2048];
    DWORD bytes_read = 0;
    for (;;) {
        if (!ReadFile(read_pipe, buffer, sizeof(buffer), &bytes_read, NULL)) {
            if (GetLastError() != ERROR_BROKEN_PIPE) read_error = true;
            break;
        }
        if (!bytes_read) break;
        size_t available = output_capacity - written - 1;
        size_t copy_length = bytes_read < available ? bytes_read : available;
        if (copy_length) {
            memcpy(output + written, buffer, copy_length);
            written += copy_length;
            output[written] = '\0';
        }
        if (copy_length < bytes_read) overflow = true;
    }
    if (read_error) success = false;

    DWORD wait_result = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD child_exit_code = 1;
    BOOL have_exit_code = wait_result == WAIT_OBJECT_0 &&
        GetExitCodeProcess(process.hProcess, &child_exit_code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    CloseHandle(read_pipe);
    if (!success || overflow || !have_exit_code) return false;
    *exit_code = child_exit_code;
    return true;
}

bool IsWclTaskName(const char *name) {
    if (name[0] == '\\') name++;
    if (_strnicmp(name, "WCL_", 4) == 0 && name[4] != '\0') return true;
    if (strlen(name) != 21 || _strnicmp(name, "WCL-", 4) != 0 || name[12] != '-') return false;
    for (size_t i = 4; i < 21; ++i) {
        if (i == 12) continue;
        if (!isxdigit((unsigned char)name[i])) return false;
    }
    return true;
}

bool ParseTaskCsvFirstField(const char *line, char *field, size_t capacity,
    const char **remaining) {
    if (!line[0] || !capacity) return false;
    size_t written = 0;
    const char *cursor = line;
    bool quoted = *cursor == '"';
    bool closed = false;
    if (quoted) cursor++;
    while (*cursor) {
        if (quoted && *cursor == '"' && cursor[1] == '"') {
            if (written + 1 >= capacity) return false;
            field[written++] = '"';
            cursor += 2;
            continue;
        }
        if (quoted && *cursor == '"') {
            closed = true;
            cursor++;
            break;
        }
        if (!quoted && *cursor == ',') break;
        if (written + 1 >= capacity) return false;
        field[written++] = *cursor++;
    }
    field[written] = '\0';
    if (quoted && !closed) return false;
    if (*cursor == ',') cursor++;
    *remaining = cursor;
    return true;
}

int ShowWclTaskQueue(ExecutionContext *ctx) {
    char output[65536];
    DWORD child_exit_code = 1;
    if (!RunTaskSchedulerCommand("/Query /FO CSV /NH", output, sizeof(output), &child_exit_code) ||
        child_exit_code != 0) {
        ctx->PrintStatus(ctx, 'E', "QUEUEFAIL", "Unable to retrieve Task Scheduler jobs");
        return 1;
    }

    printf("\nWCL scheduled tasks (task name and Windows scheduler details):\n");
    int displayed = 0;
    char *line = output;
    while (*line) {
        char *end = strchr(line, '\n');
        if (end) *end = '\0';
        size_t length = strlen(line);
        if (length && line[length - 1] == '\r') line[--length] = '\0';
        if (length) {
            char task_name[MAX_PATH];
            const char *details;
            if (ParseTaskCsvFirstField(line, task_name, sizeof(task_name), &details) &&
                IsWclTaskName(task_name)) {
                const char *display_name = task_name[0] == '\\' ? task_name + 1 : task_name;
                printf("  %-24s %s\n", display_name, details);
                displayed++;
            }
        }
        if (!end) break;
        line = end + 1;
    }
    if (!displayed) printf("  No WCL-created scheduled tasks found.\n");
    printf("\n");
    return 0;
}

int DeleteWclScheduledTask(ExecutionContext *ctx, const char *task_name) {
    const char *canonical_name = task_name[0] == '\\' ? task_name + 1 : task_name;
    char arguments[WCL_MAX_INPUT] = "/Delete /TN ";
    if (!AppendWindowsArgument(arguments, sizeof(arguments), canonical_name) ||
        !AppendString(arguments, sizeof(arguments), " /F")) {
        ctx->PrintStatus(ctx, 'E', "TASKDELFAIL", "Task Scheduler delete command exceeds the supported length");
        return 1;
    }

    char output[4096];
    DWORD child_exit_code = 1;
    if (!RunTaskSchedulerCommand(arguments, output, sizeof(output), &child_exit_code) ||
        child_exit_code != 0) {
        ctx->PrintStatus(ctx, 'E', "TASKDELFAIL", "Unable to delete the specified WCL scheduled task");
        return 1;
    }
    ctx->PrintStatus(ctx, 'S', "TASKDELETED", "Scheduled task deleted");
    return 0;
}

int RunCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Executable file specification required");
        return 1;
    }
    char executable[MAX_PATH];
    if (!ResolveFileSpecification(ctx, argv[1], false, executable, sizeof(executable))) {
        ctx->PrintStatus(ctx, 'E', "SPEC2LONG", "Expanded executable specification exceeds the supported length");
        return 1;
    }

    char command_line[WCL_MAX_INPUT];
    command_line[0] = '\0';
    if (!AppendWindowsArgument(command_line, sizeof(command_line), executable)) {
        ctx->PrintStatus(ctx, 'E', "RUNLONG", "Executable command line exceeds the supported length");
        return 1;
    }
    for (int i = 2; i < argc; ++i) {
        if (!AppendString(command_line, sizeof(command_line), " ") ||
            !AppendWindowsArgument(command_line, sizeof(command_line), argv[i])) {
            ctx->PrintStatus(ctx, 'E', "RUNLONG", "Executable command line exceeds the supported length");
            return 1;
        }
    }
    if (quals->HasQualifier(quals, "DRYRUN")) {
        ReportDryRun(ctx, "run executable", executable);
        return 0;
    }
    if (quals->HasQualifier(quals, "CONFIRM")) {
        int confirmed = ConfirmMutation(ctx, "Run executable", executable);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }

    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    ZeroMemory(&process, sizeof(process));
    if (!CreateProcessA(executable, command_line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) {
        ctx->PrintStatus(ctx, 'E', "RUNFAIL", "Unable to start the requested executable");
        return 1;
    }

    DWORD wait_result = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exit_code = 1;
    BOOL got_exit_code = wait_result == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    if (!got_exit_code) {
        ctx->PrintStatus(ctx, 'E', "RUNFAIL", "Unable to retrieve executable completion status");
        return 1;
    }
    return (int)exit_code;
}

const char* RunCmd_GetVerb(ICommand *self) { (void)self; return "RUN"; }
const char* RunCmd_GetSummary(ICommand *self) { (void)self; return "Runs a Windows executable and waits for completion."; }
const char* RunCmd_GetHelp(ICommand *self) {
    (void)self;
    return "RUN executable [arguments...]\n"
           "  Starts a Windows executable directly, waits, and returns its exit status.\n"
           "  WCL extensions: /CONFIRM prompts Y/N; /NOCONFIRM is the default; /DRYRUN previews.\n"
           "  DCL process quotas, UIC, privilege, debug, and process-name qualifiers have no direct Windows mapping and are rejected.";
}

static const ICommandVTable RunCmd_VTable = {
    { NULL, NULL },
    RunCmd_Execute,
    RunCmd_GetVerb,
    RunCmd_GetSummary,
    RunCmd_GetHelp
};

/* ----------------------------------------------------------------------------
 * Built-in Command: SUBMIT (one-time, current-user Task Scheduler job)
 * ---------------------------------------------------------------------------- */
typedef struct SubmitCommand {
    struct ICommand base;
} SubmitCommand;

bool AppendXmlText(char *xml, size_t capacity, const char *text) {
    for (const char *p = text; *p; ++p) {
        const char *escaped = NULL;
        switch (*p) {
        case '&': escaped = "&amp;"; break;
        case '<': escaped = "&lt;"; break;
        case '>': escaped = "&gt;"; break;
        case '"': escaped = "&quot;"; break;
        case '\'': escaped = "&apos;"; break;
        default:
            if (!AppendRepeated(xml, capacity, *p, 1)) return false;
            continue;
        }
        if (!AppendString(xml, capacity, escaped)) return false;
    }
    return true;
}

bool WriteTaskXml(const char *path, const char *xml) {
    int wide_count = MultiByteToWideChar(CP_ACP, 0, xml, -1, NULL, 0);
    if (!wide_count) return false;
    wchar_t *wide_xml = (wchar_t*)calloc((size_t)wide_count, sizeof(wchar_t));
    if (!wide_xml) return false;
    if (!MultiByteToWideChar(CP_ACP, 0, xml, -1, wide_xml, wide_count)) {
        free(wide_xml);
        return false;
    }

    const unsigned char utf16le_bom[] = { 0xFF, 0xFE };
    FILE *file = NULL;
    bool success = fopen_s(&file, path, "wb") == 0;
    if (success) {
        size_t text_size = ((size_t)wide_count - 1) * sizeof(wchar_t);
        success = fwrite(utf16le_bom, 1, sizeof(utf16le_bom), file) == sizeof(utf16le_bom) &&
            fwrite(wide_xml, 1, text_size, file) == text_size;
        if (fclose(file) != 0) success = false;
    }
    free(wide_xml);
    return success;
}

bool ParseSubmitTime(const char *text, char *boundary, size_t boundary_capacity) {
    if (strlen(text) != 16 || text[4] != '-' || text[7] != '-' ||
        text[10] != 'T' || text[13] != ':') return false;
    for (size_t i = 0; i < 16; ++i) {
        if (i == 4 || i == 7 || i == 10 || i == 13) continue;
        if (!isdigit((unsigned char)text[i])) return false;
    }

    SYSTEMTIME local_time = {0};
    local_time.wYear = (WORD)((text[0] - '0') * 1000 + (text[1] - '0') * 100 +
        (text[2] - '0') * 10 + (text[3] - '0'));
    local_time.wMonth = (WORD)((text[5] - '0') * 10 + (text[6] - '0'));
    local_time.wDay = (WORD)((text[8] - '0') * 10 + (text[9] - '0'));
    local_time.wHour = (WORD)((text[11] - '0') * 10 + (text[12] - '0'));
    local_time.wMinute = (WORD)((text[14] - '0') * 10 + (text[15] - '0'));
    local_time.wSecond = 0;

    FILETIME validation_time;
    SYSTEMTIME utc_time;
    if (!SystemTimeToFileTime(&local_time, &validation_time) ||
        !TzSpecificLocalTimeToSystemTime(NULL, &local_time, &utc_time) ||
        !SystemTimeToFileTime(&utc_time, &validation_time)) return false;

    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER requested_value;
    ULARGE_INTEGER now_value;
    requested_value.LowPart = validation_time.dwLowDateTime;
    requested_value.HighPart = validation_time.dwHighDateTime;
    now_value.LowPart = now.dwLowDateTime;
    now_value.HighPart = now.dwHighDateTime;
    if (requested_value.QuadPart <= now_value.QuadPart) return false;

    int length = snprintf(boundary, boundary_capacity, "%.16s:00", text);
    return length >= 0 && (size_t)length < boundary_capacity;
}

int CreateScheduledTask(ExecutionContext *ctx, const char *procedure, int parameter_count,
    char **parameters, const char *scheduled_time) {
    if (parameter_count > 8) {
        ctx->PrintStatus(ctx, 'E', "TOOMANYARG", "SUBMIT supports at most eight procedure parameters");
        return 1;
    }
    if (HasFileWildcard(procedure)) {
        ctx->PrintStatus(ctx, 'E', "BADSPEC", "SUBMIT requires one exact procedure file");
        return 1;
    }

    char procedure_path[MAX_PATH];
    if (!ResolveFileSpecification(ctx, procedure, false, procedure_path, sizeof(procedure_path))) {
        ctx->PrintStatus(ctx, 'E', "SPEC2LONG", "Procedure file specification exceeds the supported length");
        return 1;
    }
    char absolute_procedure[MAX_PATH];
    DWORD procedure_length = GetFullPathNameA(procedure_path, sizeof(absolute_procedure), absolute_procedure, NULL);
    if (!procedure_length || procedure_length >= sizeof(absolute_procedure)) {
        ctx->PrintStatus(ctx, 'E', "BADSPEC", "Unable to resolve the procedure file path");
        return 1;
    }
    DWORD procedure_attributes = GetFileAttributesA(absolute_procedure);
    if (procedure_attributes == INVALID_FILE_ATTRIBUTES ||
        (procedure_attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        ctx->PrintStatus(ctx, 'E', "PROCOPEN", "Command procedure file was not found");
        return 1;
    }

    char boundary[32];
    if (!ParseSubmitTime(scheduled_time, boundary, sizeof(boundary))) {
        ctx->PrintStatus(ctx, 'E', "BADTIME", "Use a valid future local time in YYYY-MM-DDTHH:MM format");
        return 1;
    }

    char executable[MAX_PATH];
    DWORD executable_length = GetModuleFileNameA(NULL, executable, sizeof(executable));
    if (!executable_length || executable_length >= sizeof(executable)) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to resolve the running WCL executable path");
        return 1;
    }
    char working_directory[MAX_PATH];
    DWORD working_length = GetCurrentDirectoryA(sizeof(working_directory), working_directory);
    if (!working_length || working_length >= sizeof(working_directory)) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to resolve the current working directory");
        return 1;
    }

    char task_arguments[WCL_MAX_INPUT];
    task_arguments[0] = '\0';
    char procedure_argument[MAX_PATH + 2];
    int procedure_arg_length = snprintf(procedure_argument, sizeof(procedure_argument), "@%s", absolute_procedure);
    if (procedure_arg_length < 0 || (size_t)procedure_arg_length >= sizeof(procedure_argument) ||
        !AppendWindowsArgument(task_arguments, sizeof(task_arguments), procedure_argument)) {
        ctx->PrintStatus(ctx, 'E', "SUBMITLONG", "Scheduled procedure arguments exceed the supported length");
        return 1;
    }
    for (int i = 0; i < parameter_count; ++i) {
        if (!AppendString(task_arguments, sizeof(task_arguments), " ") ||
            !AppendWindowsArgument(task_arguments, sizeof(task_arguments), parameters[i])) {
            ctx->PrintStatus(ctx, 'E', "SUBMITLONG", "Scheduled procedure arguments exceed the supported length");
            return 1;
        }
    }

    char username[256];
    char domain[256];
    DWORD username_length = GetEnvironmentVariableA("USERNAME", username, sizeof(username));
    DWORD domain_length = GetEnvironmentVariableA("USERDOMAIN", domain, sizeof(domain));
    if (!username_length || username_length >= sizeof(username)) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to identify the current Windows user");
        return 1;
    }
    char user_id[600];
    int user_id_length = domain_length && domain_length < sizeof(domain) ?
        snprintf(user_id, sizeof(user_id), "%s\\%s", domain, username) :
        snprintf(user_id, sizeof(user_id), "%s", username);
    if (user_id_length < 0 || (size_t)user_id_length >= sizeof(user_id)) {
        ctx->PrintStatus(ctx, 'E', "SUBMITLONG", "Current Windows user name exceeds the supported length");
        return 1;
    }

    char task_name[64];
    int task_name_length = snprintf(task_name, sizeof(task_name), "WCL-%08lX-%08lX",
        (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
    if (task_name_length < 0 || (size_t)task_name_length >= sizeof(task_name)) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to generate a scheduled task name");
        return 1;
    }

    char xml[WCL_MAX_INPUT * 8];
    xml[0] = '\0';
    bool xml_ok = AppendString(xml, sizeof(xml),
        "<?xml version=\"1.0\" encoding=\"UTF-16\"?>"
        "<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        "<RegistrationInfo><Description>WCL command procedure submitted by the current user.</Description></RegistrationInfo>"
        "<Triggers><TimeTrigger><StartBoundary>") &&
        AppendString(xml, sizeof(xml), boundary) &&
        AppendString(xml, sizeof(xml),
        "</StartBoundary><Enabled>true</Enabled></TimeTrigger></Triggers>"
        "<Principals><Principal id=\"Author\"><UserId>") &&
        AppendXmlText(xml, sizeof(xml), user_id) &&
        AppendString(xml, sizeof(xml),
        "</UserId><LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals>"
        "<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
        "<StartWhenAvailable>true</StartWhenAvailable><Enabled>true</Enabled><Hidden>false</Hidden>"
        "<ExecutionTimeLimit>PT72H</ExecutionTimeLimit><Priority>7</Priority></Settings>"
        "<Actions Context=\"Author\"><Exec><Command>") &&
        AppendXmlText(xml, sizeof(xml), executable) &&
        AppendString(xml, sizeof(xml), "</Command><Arguments>") &&
        AppendXmlText(xml, sizeof(xml), task_arguments) &&
        AppendString(xml, sizeof(xml), "</Arguments><WorkingDirectory>") &&
        AppendXmlText(xml, sizeof(xml), working_directory) &&
        AppendString(xml, sizeof(xml), "</WorkingDirectory></Exec></Actions></Task>");
    if (!xml_ok) {
        ctx->PrintStatus(ctx, 'E', "SUBMITLONG", "Task definition exceeds the supported size");
        return 1;
    }

    char temp_directory[MAX_PATH];
    DWORD temp_directory_length = GetTempPathA(sizeof(temp_directory), temp_directory);
    char xml_path[MAX_PATH];
    if (!temp_directory_length || temp_directory_length >= sizeof(temp_directory) ||
        !GetTempFileNameA(temp_directory, "wcl", 0, xml_path)) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to create a temporary Task Scheduler definition");
        return 1;
    }
    if (!WriteTaskXml(xml_path, xml)) {
        DeleteFileA(xml_path);
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to write the temporary Task Scheduler definition");
        return 1;
    }

    char system_directory[MAX_PATH];
    UINT system_length = GetSystemDirectoryA(system_directory, sizeof(system_directory));
    if (!system_length || system_length >= sizeof(system_directory) ||
        !AppendString(system_directory, sizeof(system_directory), "\\schtasks.exe")) {
        DeleteFileA(xml_path);
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to locate the Windows Task Scheduler utility");
        return 1;
    }

    char task_command[WCL_MAX_INPUT];
    task_command[0] = '\0';
    bool command_ok = AppendWindowsArgument(task_command, sizeof(task_command), system_directory) &&
        AppendString(task_command, sizeof(task_command), " /Create /TN ") &&
        AppendWindowsArgument(task_command, sizeof(task_command), task_name) &&
        AppendString(task_command, sizeof(task_command), " /XML ") &&
        AppendWindowsArgument(task_command, sizeof(task_command), xml_path);
    if (!command_ok) {
        DeleteFileA(xml_path);
        ctx->PrintStatus(ctx, 'E', "SUBMITLONG", "Task Scheduler command exceeds the supported length");
        return 1;
    }

    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    ZeroMemory(&process, sizeof(process));
    BOOL created = CreateProcessA(system_directory, task_command, NULL, NULL, FALSE, 0,
        NULL, NULL, &startup, &process);
    if (!created) {
        DeleteFileA(xml_path);
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to start the Windows Task Scheduler utility");
        return 1;
    }

    DWORD wait_result = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exit_code = 1;
    BOOL got_exit_code = wait_result == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    bool xml_removed = DeleteFileA(xml_path) != 0;
    if (!got_exit_code || exit_code != 0) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Windows Task Scheduler rejected the task definition");
        if (!xml_removed) ctx->PrintStatus(ctx, 'W', "TEMPLEFT", "Temporary task definition could not be removed");
        return 1;
    }
    if (!xml_removed) {
        ctx->PrintStatus(ctx, 'W', "TEMPLEFT", "Temporary task definition could not be removed");
    }
    printf("Task %s scheduled for %s (current user; run only while logged on).\n", task_name, scheduled_time);
    return 0;
}

static bool GetJobsDatPath(char *out, size_t cap) {
    char base[MAX_PATH] = {0};
    if (!GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof(base))) return false;
    if (!AppendString(base, sizeof(base), "\\WCL")) return false;
    CreateDirectoryA(base, NULL);
    if (!AppendString(base, sizeof(base), "\\jobs.dat")) return false;
    CopyString(out, cap, base);
    return true;
}

static bool IsPidRunning(DWORD pid) {
    if (!pid) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD code = 0;
    BOOL ok = GetExitCodeProcess(h, &code);
    CloseHandle(h);
    return ok && code == STILL_ACTIVE;
}

int GetPersistedBatchJobsCount(bool prune) {
    char path[MAX_PATH];
    if (!GetJobsDatPath(path, sizeof(path))) return 0;
    FILE *f = NULL;
    if (fopen_s(&f, path, "r") != 0 || !f) return 0;
    char *kept[128];
    int kept_count = 0;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char copy[1024];
        CopyString(copy, sizeof(copy), line);
        char *ctx_tok = NULL;
        char *id_s = strtok_s(copy, "|", &ctx_tok);
        char *pid_s = strtok_s(NULL, "|", &ctx_tok);
        if (!id_s || !pid_s) continue;
        DWORD pid = (DWORD)strtoul(pid_s, NULL, 10);
        if (IsPidRunning(pid) && kept_count < 128) {
            kept[kept_count++] = _strdup(line);
        }
    }
    fclose(f);
    if (prune) {
        FILE *wf = NULL;
        if (fopen_s(&wf, path, "w") == 0 && wf) {
            for (int i = 0; i < kept_count; ++i) fputs(kept[i], wf);
            fclose(wf);
        }
    }
    for (int i = 0; i < kept_count; ++i) free(kept[i]);
    return kept_count;
}

bool CancelPersistedBatchJob(int entry_id) {
    if (entry_id <= 0) return false;
    char path[MAX_PATH];
    if (!GetJobsDatPath(path, sizeof(path))) return false;
    FILE *f = NULL;
    if (fopen_s(&f, path, "r") != 0 || !f) return false;
    char *kept[128];
    int kept_count = 0;
    bool cancelled = false;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char copy[1024];
        CopyString(copy, sizeof(copy), line);
        char *ctx_tok = NULL;
        char *id_s = strtok_s(copy, "|", &ctx_tok);
        char *pid_s = strtok_s(NULL, "|", &ctx_tok);
        if (!id_s || !pid_s) continue;
        int id = atoi(id_s);
        DWORD pid = (DWORD)strtoul(pid_s, NULL, 10);
        if (id == entry_id && !cancelled) {
            HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
            if (h) { TerminateProcess(h, 1); CloseHandle(h); cancelled = true; }
            continue;
        }
        if (IsPidRunning(pid) && kept_count < 128) {
            kept[kept_count++] = _strdup(line);
        }
    }
    fclose(f);
    FILE *wf = NULL;
    if (fopen_s(&wf, path, "w") == 0 && wf) {
        for (int i = 0; i < kept_count; ++i) fputs(kept[i], wf);
        fclose(wf);
    }
    for (int i = 0; i < kept_count; ++i) free(kept[i]);
    return cancelled;
}

static void PersistImmediateJob(int entry_id, DWORD pid, const char *job_name, const char *log_path) {
    char base[MAX_PATH];
    if (!GetJobsDatPath(base, sizeof(base))) return;
    FILE *f = NULL;
    if (fopen_s(&f, base, "a") != 0 || !f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(f, "%d|%lu|%04d-%02d-%02dT%02d:%02d:%02d|%s|%s\n",
        entry_id, (unsigned long)pid,
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
        job_name ? job_name : "", log_path ? log_path : "");
    fclose(f);
}

static int SubmitRecurringTask(ExecutionContext *ctx, const char *proc_spec,
    const char *schedule, const char *modifier, int param_count, char **params, QualifierList *quals) {
    char proc_path[MAX_PATH];
    if (!ResolveFileSpecification(ctx, proc_spec, false, proc_path, sizeof(proc_path))) {
        ctx->PrintStatus(ctx, 'E', "BADSPEC", "Unable to resolve procedure file specification");
        return 1;
    }
    char wcl_exe[MAX_PATH];
    if (!GetModuleFileNameA(NULL, wcl_exe, sizeof(wcl_exe))) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to locate WCL executable");
        return 1;
    }
    char task_name[128];
    if (quals->HasQualifier(quals, "NAME")) {
        snprintf(task_name, sizeof(task_name), "WCL_%s", quals->GetQualifierValue(quals, "NAME"));
    } else {
        snprintf(task_name, sizeof(task_name), "WCL_REC_%lu", (unsigned long)GetTickCount64());
    }
    char tr_cmd[WCL_MAX_INPUT];
    snprintf(tr_cmd, sizeof(tr_cmd), "\\\"%s\\\" \\\"@%s\\\"", wcl_exe, proc_path);
    for (int i = 0; i < param_count && i < 8; ++i) {
        AppendString(tr_cmd, sizeof(tr_cmd), " ");
        if (strchr(params[i], ' ')) {
            AppendString(tr_cmd, sizeof(tr_cmd), "\\\"");
            AppendString(tr_cmd, sizeof(tr_cmd), params[i]);
            AppendString(tr_cmd, sizeof(tr_cmd), "\\\"");
        } else {
            AppendString(tr_cmd, sizeof(tr_cmd), params[i]);
        }
    }
    if (quals->HasQualifier(quals, "LOG_FILE")) {
        AppendString(tr_cmd, sizeof(tr_cmd), " >> \\\"");
        AppendString(tr_cmd, sizeof(tr_cmd), quals->GetQualifierValue(quals, "LOG_FILE"));
        AppendString(tr_cmd, sizeof(tr_cmd), "\\\" 2>&1");
    }
    char cmd[WCL_MAX_INPUT];
    if (modifier && modifier[0]) {
        snprintf(cmd, sizeof(cmd),
            "schtasks /create /tn \"%s\" /tr \"%s\" /sc %s /mo %s /f",
            task_name, tr_cmd, schedule, modifier);
    } else {
        snprintf(cmd, sizeof(cmd),
            "schtasks /create /tn \"%s\" /tr \"%s\" /sc %s /f",
            task_name, tr_cmd, schedule);
    }
    if (quals->HasQualifier(quals, "DRYRUN")) {
        ReportDryRun(ctx, "execute", cmd);
        return 0;
    }
    return LaunchExternalApplication(ctx, cmd);
}

static int SubmitImmediateJob(ExecutionContext *ctx, const char *proc_spec,
    int param_count, char **params, QualifierList *quals) {
    char proc_path[MAX_PATH];
    if (!ResolveFileSpecification(ctx, proc_spec, false, proc_path, sizeof(proc_path))) {
        ctx->PrintStatus(ctx, 'E', "BADSPEC", "Unable to resolve procedure file specification");
        return 1;
    }
    if (GetFileAttributesA(proc_path) == INVALID_FILE_ATTRIBUTES) {
        ctx->PrintStatus(ctx, 'E', "FNF", "Procedure file not found");
        return 1;
    }

    char wcl_exe[MAX_PATH];
    if (!GetModuleFileNameA(NULL, wcl_exe, sizeof(wcl_exe))) {
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to locate WCL executable");
        return 1;
    }

    /* Determine log file (default <proc>.LOG unless /NOLOG_FILE) */
    bool no_log = quals->HasQualifier(quals, "NOLOG_FILE");
    char log_path[MAX_PATH] = {0};
    if (!no_log) {
        if (quals->HasQualifier(quals, "LOG_FILE")) {
            CopyString(log_path, sizeof(log_path), quals->GetQualifierValue(quals, "LOG_FILE"));
        } else {
            CopyString(log_path, sizeof(log_path), proc_path);
            char *semi = strrchr(log_path, ';');
            if (semi) *semi = '\0';
            char *dot = strrchr(log_path, '.');
            char *slash = strrchr(log_path, '\\');
            if (dot && (!slash || dot > slash)) *dot = '\0';
            AppendString(log_path, sizeof(log_path), ".LOG");
        }
    }

    char job_name[128];
    if (quals->HasQualifier(quals, "NAME")) {
        CopyString(job_name, sizeof(job_name), quals->GetQualifierValue(quals, "NAME"));
    } else {
        const char *base = strrchr(proc_path, '\\');
        CopyString(job_name, sizeof(job_name), base ? base + 1 : proc_path);
    }

    if (quals->HasQualifier(quals, "HOLD")) {
        printf("%%SUBMIT-I-HELD, Job %s placed on hold (no process started)\n", job_name);
        return 0;
    }

    char cmd[WCL_MAX_INPUT];
    snprintf(cmd, sizeof(cmd), "\"%s\" \"@%s\"", wcl_exe, proc_path);
    for (int i = 0; i < param_count && i < 8; ++i) {
        AppendString(cmd, sizeof(cmd), " ");
        if (strchr(params[i], ' ')) {
            AppendString(cmd, sizeof(cmd), "\"");
            AppendString(cmd, sizeof(cmd), params[i]);
            AppendString(cmd, sizeof(cmd), "\"");
        } else {
            AppendString(cmd, sizeof(cmd), params[i]);
        }
    }

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    HANDLE hLog = INVALID_HANDLE_VALUE;
    if (!no_log && log_path[0]) {
        hLog = CreateFileA(log_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    if (hLog != INVALID_HANDLE_VALUE) {
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = hLog;
        si.hStdError = hLog;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }

    DWORD pri_flags = 0;
    if (quals->HasQualifier(quals, "PRIORITY")) {
        long p = atol(quals->GetQualifierValue(quals, "PRIORITY"));
        if (p <= 4) pri_flags = IDLE_PRIORITY_CLASS;
        else if (p >= 13) pri_flags = HIGH_PRIORITY_CLASS;
        else if (p >= 10) pri_flags = ABOVE_NORMAL_PRIORITY_CLASS;
        else if (p <= 6) pri_flags = BELOW_NORMAL_PRIORITY_CLASS;
    }

    if (!CreateProcessA(NULL, cmd, NULL, NULL, hLog != INVALID_HANDLE_VALUE,
        pri_flags | CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        if (hLog != INVALID_HANDLE_VALUE) CloseHandle(hLog);
        ctx->PrintStatus(ctx, 'E', "SUBMITFAIL", "Unable to launch immediate batch procedure");
        return 1;
    }
    if (hLog != INVALID_HANDLE_VALUE) CloseHandle(hLog);
    CloseHandle(pi.hThread);

    int entry_id = ctx->background_job_count + 1;
    if (ctx->background_job_count < 32) {
        WclBackgroundJob *job = &ctx->background_jobs[ctx->background_job_count++];
        job->entry_id = entry_id;
        job->pid = pi.dwProcessId;
        job->hProcess = pi.hProcess;
        CopyString(job->command, sizeof(job->command), job_name);
        GetLocalTime(&job->started);
        job->active = true;
    } else {
        CloseHandle(pi.hProcess);
    }

    char entry_str[16];
    snprintf(entry_str, sizeof(entry_str), "%d", entry_id);
    SetSymbol(ctx, "$ENTRY", entry_str);
    PersistImmediateJob(entry_id, pi.dwProcessId, job_name, no_log ? "" : log_path);

    if (no_log) {
        printf("Job %s (queue SYS$BATCH, entry %d) started on PID %lu\n",
            job_name, entry_id, (unsigned long)pi.dwProcessId);
    } else {
        printf("Job %s (queue SYS$BATCH, entry %d) started on PID %lu (log: %s)\n",
            job_name, entry_id, (unsigned long)pi.dwProcessId, log_path);
    }
    return 0;
}

int SubmitCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "SUBMIT requires a procedure file specification");
        return 1;
    }
    /* Parse optional /PARAMETERS=(p1,p2,...) before dispatch */
    int eff_argc = argc - 2;
    char *eff_argv_buf[8] = {0};
    char **eff_argv = argv + 2;
    if (quals->HasQualifier(quals, "PARAMETERS")) {
        const char *pv = quals->GetQualifierValue(quals, "PARAMETERS");
        if (pv && pv[0]) {
            char tmp[MAX_PATH];
            CopyString(tmp, sizeof(tmp), pv);
            char *s = tmp;
            if (*s == '(') s++;
            size_t tlen = strlen(s);
            if (tlen > 0 && s[tlen - 1] == ')') s[tlen - 1] = '\0';
            int cnt = 0;
            char *strtok_ctx = NULL;
            char *tok = strtok_s(s, ",", &strtok_ctx);
            while (tok && cnt < 8) {
                eff_argv_buf[cnt++] = _strdup(TrimWhitespace(tok));
                tok = strtok_s(NULL, ",", &strtok_ctx);
            }
            if (cnt > 0) { eff_argc = cnt; eff_argv = eff_argv_buf; }
        }
    }

    /* Check recurring schedule qualifiers (/DAILY, /WEEKLY, /EVERY=mins) */
    if (quals->HasQualifier(quals, "DAILY")) {
        int rrc = SubmitRecurringTask(ctx, argv[1], "DAILY", NULL, eff_argc, eff_argv, quals);
        for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
        return rrc;
    }
    if (quals->HasQualifier(quals, "WEEKLY")) {
        int rrc = SubmitRecurringTask(ctx, argv[1], "WEEKLY", NULL, eff_argc, eff_argv, quals);
        for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
        return rrc;
    }
    if (quals->HasQualifier(quals, "EVERY")) {
        const char *ev = quals->GetQualifierValue(quals, "EVERY");
        int rrc = SubmitRecurringTask(ctx, argv[1], "MINUTE", (ev && ev[0]) ? ev : "60", eff_argc, eff_argv, quals);
        for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
        return rrc;
    }

    const char *scheduled_time = NULL;
    for (int i = 0; i < quals->count; ++i) {
        if (MatchesPrefix(quals->items[i].name, "AT") ||
            MatchesPrefix(quals->items[i].name, "AFTER")) {
            scheduled_time = quals->items[i].value;
            break;
        }
    }
    if (scheduled_time) {
        char boundary[32];
        if (!ParseSubmitTime(scheduled_time, boundary, sizeof(boundary))) {
            for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
            ctx->PrintStatus(ctx, 'E', "BADTIME", "Use a valid future local time in YYYY-MM-DDTHH:MM format");
            return 1;
        }
        if (quals->HasQualifier(quals, "DRYRUN")) {
            for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
            ReportDryRun(ctx, "schedule procedure", argv[1]);
            return 0;
        }
        if (quals->HasQualifier(quals, "CONFIRM")) {
            int confirmed = ConfirmMutation(ctx, "Schedule procedure", argv[1]);
            if (confirmed <= 0) {
                for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
                return confirmed < 0 ? 1 : 0;
            }
        }
        int crc = CreateScheduledTask(ctx, argv[1], eff_argc, eff_argv, scheduled_time);
        for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
        return crc;
    }

    /* Immediate batch execution */
    if (quals->HasQualifier(quals, "DRYRUN")) {
        ReportDryRun(ctx, "submit immediate batch job", argv[1]);
        for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
        return 0;
    }
    if (quals->HasQualifier(quals, "CONFIRM")) {
        int confirmed = ConfirmMutation(ctx, "Submit batch procedure", argv[1]);
        if (confirmed <= 0) {
            for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
            return confirmed < 0 ? 1 : 0;
        }
    }
    int rc = SubmitImmediateJob(ctx, argv[1], eff_argc, eff_argv, quals);
    for (int i = 0; i < 8; ++i) free(eff_argv_buf[i]);
    return rc;
}

const char* SubmitCmd_GetVerb(ICommand *self) { (void)self; return "SUBMIT"; }
const char* SubmitCmd_GetSummary(ICommand *self) { (void)self; return "Submits a command procedure immediately or via Windows Task Scheduler."; }
const char* SubmitCmd_GetHelp(ICommand *self) {
    (void)self;
    return "SUBMIT procedure [P1 ... P8] [/PARAMETERS=(p1,p2,...)]\n"
           "       [/AFTER=YYYY-MM-DDTHH:MM] [/DAILY] [/WEEKLY] [/EVERY=minutes]\n"
           "       [/NAME=jobname] [/LOG_FILE=file|/NOLOG_FILE] [/PRIORITY=n] [/HOLD]\n"
           "       [/CONFIRM] [/DRYRUN]\n"
           "  Without a schedule qualifier, launches procedure immediately as a detached batch job\n"
           "  (setting $ENTRY and recording to %LOCALAPPDATA%\\WCL\\jobs.dat), capturing stdout/stderr\n"
           "  to <procedure>.LOG unless /NOLOG_FILE or /LOG_FILE is specified.\n"
           "  With /AFTER (or /AT), /DAILY, /WEEKLY, or /EVERY=minutes, creates a Windows Task\n"
           "  Scheduler task for the current user.\n"
           "  Use SHOW QUEUE / SYNCHRONIZE '$ENTRY' / CANCEL to monitor or manage batch jobs.";
}

static const ICommandVTable SubmitCmd_VTable = {
    { NULL, NULL },
    SubmitCmd_Execute,
    SubmitCmd_GetVerb,
    SubmitCmd_GetSummary,
    SubmitCmd_GetHelp
};

void RegisterSchedulerCommands(CommandRegistry *registry) {
    static RunCommand run = { { &RunCmd_VTable, 1 } };
    static SubmitCommand submit = { { &SubmitCmd_VTable, 1 } };
    registry->Register(registry, (ICommand*)&run);
    registry->Register(registry, (ICommand*)&submit);
}

