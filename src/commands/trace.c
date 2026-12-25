/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * Native Tracing & Filesystem Watch Module (100% pure Win32, zero wrappers)
 *   TRACE <pid> [/INTERVAL=ms] [/COUNT=n]      (Win32 I/O & process delta tracer)
 *   TRACE /DEBUG "exe [args]"                  (Win32 WaitForDebugEvent tracer)
 *   WATCHFILE [dir] [/SUBTREE] [/COUNT=n] [/DURATION=secs] [/FILTER=pat]
 *   (also invoked via SET WATCH FILE [dir] ...)
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "trace.h"
#include <conio.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

static unsigned long long FileTimeToU64(const FILETIME *ft) {
    return ((unsigned long long)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
}

static void PrintTimestamp(void) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    printf("[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}

/* ----------------------------------------------------------------------------
 * 1. Native Win32 Debug-Event Tracer (WaitForDebugEvent)
 * ---------------------------------------------------------------------------- */
static int TraceDebugCommand(ExecutionContext *ctx, const char *cmd_line) {
    char cmd_buf[WCL_MAX_INPUT];
    CopyString(cmd_buf, sizeof(cmd_buf), cmd_line);

    STARTUPINFOA si; PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcessA(NULL, cmd_buf, NULL, NULL, FALSE,
        DEBUG_ONLY_THIS_PROCESS | CREATE_NEW_PROCESS_GROUP, NULL, NULL, &si, &pi)) {
        ctx->PrintStatus(ctx, 'E', "TRACEFAIL", "Unable to launch target process under debug tracer");
        return 1;
    }

    int dll_count = 0, thread_count = 0, exc_count = 0;
    DWORD exit_code = 0;
    DEBUG_EVENT ev;
    bool done = false;

    PrintTimestamp();
    printf("TRACE_START pid=%lu cmd=%s\n", (unsigned long)pi.dwProcessId, cmd_line);

    while (!done && WaitForDebugEvent(&ev, 1000)) {
        DWORD cont = DBG_CONTINUE;
        switch (ev.dwDebugEventCode) {
        case CREATE_PROCESS_DEBUG_EVENT:
            PrintTimestamp();
            printf("CREATE_PROCESS pid=%lu tid=%lu\n",
                (unsigned long)ev.dwProcessId, (unsigned long)ev.dwThreadId);
            if (ev.u.CreateProcessInfo.hFile) CloseHandle(ev.u.CreateProcessInfo.hFile);
            break;
        case EXIT_PROCESS_DEBUG_EVENT:
            exit_code = ev.u.ExitProcess.dwExitCode;
            PrintTimestamp();
            printf("EXIT_PROCESS   pid=%lu exit=%lu\n",
                (unsigned long)ev.dwProcessId, (unsigned long)exit_code);
            done = true;
            break;
        case CREATE_THREAD_DEBUG_EVENT:
            thread_count++;
            PrintTimestamp();
            printf("CREATE_THREAD  tid=%lu\n", (unsigned long)ev.dwThreadId);
            break;
        case EXIT_THREAD_DEBUG_EVENT:
            PrintTimestamp();
            printf("EXIT_THREAD    tid=%lu exit=%lu\n",
                (unsigned long)ev.dwThreadId, (unsigned long)ev.u.ExitThread.dwExitCode);
            break;
        case LOAD_DLL_DEBUG_EVENT: {
            dll_count++;
            char dll_path[MAX_PATH] = "(unknown)";
            HANDLE hf = ev.u.LoadDll.hFile;
            if (hf) {
                DWORD n = GetFinalPathNameByHandleA(hf, dll_path, sizeof(dll_path) - 1, VOLUME_NAME_DOS);
                if (n > 0 && n < sizeof(dll_path)) {
                    if (strncmp(dll_path, "\\\\?\\", 4) == 0) {
                        memmove(dll_path, dll_path + 4, strlen(dll_path + 4) + 1);
                    }
                } else {
                    CopyString(dll_path, sizeof(dll_path), "(module)");
                }
                CloseHandle(hf);
            }
            PrintTimestamp();
            printf("LOAD_DLL       base=%p %s\n", ev.u.LoadDll.lpBaseOfDll, dll_path);
            break;
        }
        case UNLOAD_DLL_DEBUG_EVENT:
            PrintTimestamp();
            printf("UNLOAD_DLL     base=%p\n", ev.u.UnloadDll.lpBaseOfDll);
            break;
        case EXCEPTION_DEBUG_EVENT: {
            exc_count++;
            DWORD code = ev.u.Exception.ExceptionRecord.ExceptionCode;
            if (code == EXCEPTION_BREAKPOINT) {
                /* Initial loader breakpoint */
                cont = DBG_CONTINUE;
            } else {
                PrintTimestamp();
                printf("EXCEPTION      code=0x%08lX addr=%p %s\n",
                    (unsigned long)code,
                    ev.u.Exception.ExceptionRecord.ExceptionAddress,
                    ev.u.Exception.dwFirstChance ? "(first-chance)" : "(unhandled)");
                cont = DBG_EXCEPTION_NOT_HANDLED;
            }
            break;
        }
        case OUTPUT_DEBUG_STRING_EVENT: {
            SIZE_T read = 0;
            WORD slen = ev.u.DebugString.nDebugStringLength;
            if (slen > 0 && slen < 512 && !ev.u.DebugString.fUnicode) {
                char msg[512] = {0};
                if (ReadProcessMemory(pi.hProcess, ev.u.DebugString.lpDebugStringData, msg, slen, &read)) {
                    msg[read] = '\0';
                    PrintTimestamp();
                    printf("DEBUG_STRING   %s\n", msg);
                }
            }
            break;
        }
        default:
            break;
        }
        ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, cont);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    printf("%%TRACE-I-DONE, pid=%lu exit=%lu dlls=%d threads=%d exceptions=%d\n",
        (unsigned long)pi.dwProcessId, (unsigned long)exit_code, dll_count, thread_count, exc_count);
    return (int)exit_code;
}

/* ----------------------------------------------------------------------------
 * 2. Native Win32 I/O & Process Delta Tracer
 * ---------------------------------------------------------------------------- */
static int TraceProcessPid(ExecutionContext *ctx, DWORD pid, int interval_ms, int max_count) {
    HANDLE hp = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!hp) hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) {
        ctx->PrintStatus(ctx, 'E', "NOPROC", "Unable to open target process (check PID and permissions)");
        return 1;
    }

    IO_COUNTERS prev_io = {0}, curr_io = {0};
    FILETIME ct = {0}, et = {0}, prev_kt = {0}, prev_ut = {0}, curr_kt = {0}, curr_ut = {0};
    PROCESS_MEMORY_COUNTERS prev_mem = {0}, curr_mem = {0};
    prev_mem.cb = sizeof(prev_mem);
    curr_mem.cb = sizeof(curr_mem);

    GetProcessIoCounters(hp, &prev_io);
    GetProcessTimes(hp, &ct, &et, &prev_kt, &prev_ut);
    K32GetProcessMemoryInfo(hp, &prev_mem, sizeof(prev_mem));

    printf("Tracing PID %lu (interval=%dms, Q/ESC/Ctrl+C to stop)\n", (unsigned long)pid, interval_ms);
    printf("  %-12s  %7s  %7s  %9s  %9s  %7s  %7s  %7s\n",
        "Time", "RdOps", "WrOps", "RdKB", "WrKB", "Faults", "Handles", "CPUms");
    printf("  %-12s  %7s  %7s  %9s  %9s  %7s  %7s  %7s\n",
        "------------", "-------", "-------", "---------", "---------", "-------", "-------", "-------");

    int sample = 0;
    while (ctx->running && (max_count == 0 || sample < max_count)) {
        bool quit = false;
        int slices = interval_ms / 50;
        if (slices < 1) slices = 1;
        for (int s = 0; s < slices; ++s) {
            if (_kbhit()) {
                int ch = _getch();
                if (ch == 'q' || ch == 'Q' || ch == 27 || ch == 3) { quit = true; break; }
            }
            Sleep(50);
        }
        if (quit) break;

        DWORD exit_code = STILL_ACTIVE;
        GetExitCodeProcess(hp, &exit_code);
        GetProcessIoCounters(hp, &curr_io);
        GetProcessTimes(hp, &ct, &et, &curr_kt, &curr_ut);
        K32GetProcessMemoryInfo(hp, &curr_mem, sizeof(curr_mem));
        DWORD handles = 0;
        GetProcessHandleCount(hp, &handles);

        ULONGLONG rd_ops = curr_io.ReadOperationCount - prev_io.ReadOperationCount;
        ULONGLONG wr_ops = curr_io.WriteOperationCount - prev_io.WriteOperationCount;
        double rd_kb = (double)(curr_io.ReadTransferCount - prev_io.ReadTransferCount) / 1024.0;
        double wr_kb = (double)(curr_io.WriteTransferCount - prev_io.WriteTransferCount) / 1024.0;
        DWORD faults = curr_mem.PageFaultCount - prev_mem.PageFaultCount;
        double cpu_ms = (double)((FileTimeToU64(&curr_kt) - FileTimeToU64(&prev_kt)) +
                                 (FileTimeToU64(&curr_ut) - FileTimeToU64(&prev_ut))) / 10000.0;

        SYSTEMTIME st; GetLocalTime(&st);
        printf("  %02d:%02d:%02d.%03d  %7llu  %7llu  %9.2f  %9.2f  %7lu  %7lu  %7.1f\n",
            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
            (unsigned long long)rd_ops, (unsigned long long)wr_ops, rd_kb, wr_kb,
            (unsigned long)faults, (unsigned long)handles, cpu_ms);
        fflush(stdout);

        prev_io = curr_io;
        prev_kt = curr_kt;
        prev_ut = curr_ut;
        prev_mem = curr_mem;
        sample++;
        if (exit_code != STILL_ACTIVE) {
            printf("%%TRACE-I-EXITED, Process %lu exited with status %lu\n",
                (unsigned long)pid, (unsigned long)exit_code);
            break;
        }
    }
    CloseHandle(hp);
    return 0;
}

static const QualifierSpec kTraceQualifiers[] = {
    { "DEBUG",    QFLAG_NONE },
    { "INTERVAL", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "COUNT",    QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL }
};
typedef struct TraceCommand { ICommand base; } TraceCommand;

static int TraceCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG",
            "Usage: TRACE <pid> [/INTERVAL=ms] [/COUNT=n]  |  TRACE /DEBUG \"exe [args]\"");
        return 1;
    }
    if (quals->HasQualifier(quals, "DEBUG")) {
        char cmd[WCL_MAX_INPUT];
        cmd[0] = '\0';
        if (argc == 2) {
            CopyString(cmd, sizeof(cmd), argv[1]);
        } else {
            for (int i = 1; i < argc; ++i) {
                if (cmd[0] && !AppendString(cmd, sizeof(cmd), " ")) break;
                if (!AppendWindowsArgument(cmd, sizeof(cmd), argv[i])) break;
            }
        }
        return TraceDebugCommand(ctx, cmd);
    }
    const char *arg = (_stricmp(argv[1], "PROCESS") == 0 && argc >= 3) ? argv[2] : argv[1];
    DWORD pid = 0;
    if (!ParseWclPid(arg, &pid)) {
        ctx->PrintStatus(ctx, 'E', "IVARG", "TRACE requires a PID (decimal or OpenVMS hex) or /DEBUG \"command\"");
        return 1;
    }
    int interval_ms = 500;
    if (quals->HasQualifier(quals, "INTERVAL")) {
        int v = atoi(quals->GetQualifierValue(quals, "INTERVAL"));
        if (v >= 50 && v <= 60000) interval_ms = v;
    }
    int count = 0;
    if (quals->HasQualifier(quals, "COUNT")) {
        int v = atoi(quals->GetQualifierValue(quals, "COUNT"));
        if (v >= 1) count = v;
    }
    return TraceProcessPid(ctx, pid, interval_ms, count);
}

static const char* TraceCmd_GetVerb(ICommand *self) { (void)self; return "TRACE"; }
static const char* TraceCmd_GetSummary(ICommand *self) { (void)self; return "Native Win32 process I/O delta and debug-event tracer."; }
static const char* TraceCmd_GetHelp(ICommand *self) {
    (void)self;
    return "TRACE <pid> [/INTERVAL=ms] [/COUNT=n]\n"
           "TRACE /DEBUG \"exe [args]\"\n"
           "  Without /DEBUG: streams live I/O ops, bytes, faults, handles, and CPU deltas.\n"
           "  With /DEBUG:    uses WaitForDebugEvent to log process/thread/DLL/exception events.";
}
static const ICommandVTable Trace_VTable = {
    { NULL, NULL }, TraceCmd_Execute, TraceCmd_GetVerb, TraceCmd_GetSummary, TraceCmd_GetHelp,
    kTraceQualifiers, sizeof(kTraceQualifiers) / sizeof(kTraceQualifiers[0])
};

/* ----------------------------------------------------------------------------
 * 3. Native Filesystem Watcher (ReadDirectoryChangesW)
 * ---------------------------------------------------------------------------- */
int WatchDirectoryNative(ExecutionContext *ctx, const char *dir_arg, QualifierList *quals) {
    char dir[MAX_PATH];
    if (dir_arg && dir_arg[0]) {
        if (!ResolveFileSpecification(ctx, dir_arg, false, dir, sizeof(dir))) CopyString(dir, sizeof(dir), dir_arg);
    } else {
        GetCurrentDirectoryA(sizeof(dir), dir);
    }

    bool subtree = quals && quals->HasQualifier(quals, "SUBTREE");
    int max_events = 0;
    if (quals && quals->HasQualifier(quals, "COUNT")) {
        int v = atoi(quals->GetQualifierValue(quals, "COUNT"));
        if (v >= 1) max_events = v;
    }
    int max_secs = 0;
    if (quals && quals->HasQualifier(quals, "DURATION")) {
        int v = atoi(quals->GetQualifierValue(quals, "DURATION"));
        if (v >= 1) max_secs = v;
    }
    const char *filter = (quals && quals->HasQualifier(quals, "FILTER"))
        ? quals->GetQualifierValue(quals, "FILTER") : NULL;

    HANDLE hDir = CreateFileA(dir, FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (hDir == INVALID_HANDLE_VALUE) {
        ctx->PrintStatus(ctx, 'E', "WATCHFAIL", "Unable to open directory for native filesystem watch");
        return 1;
    }

    HANDLE hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!hEvent) { CloseHandle(hDir); return 1; }

    BYTE buffer[8192];
    OVERLAPPED ov;
    DWORD filter_flags = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                         FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
    int events_seen = 0;
    ULONGLONG start_ms = GetTickCount64();

    printf("Watching %s%s (Q/ESC/Ctrl+C to stop)\n", dir, subtree ? " (recursive)" : "");
    fflush(stdout);

    bool stop = false;
    while (!stop && ctx->running) {
        ZeroMemory(&ov, sizeof(ov));
        ov.hEvent = hEvent;
        ResetEvent(hEvent);
        DWORD bytes = 0;
        if (!ReadDirectoryChangesW(hDir, buffer, sizeof(buffer), subtree ? TRUE : FALSE,
            filter_flags, &bytes, &ov, NULL)) {
            break;
        }
        while (!stop && ctx->running) {
            DWORD wr = WaitForSingleObject(hEvent, 100);
            if (wr == WAIT_OBJECT_0) {
                if (!GetOverlappedResult(hDir, &ov, &bytes, FALSE)) { stop = true; break; }
                FILE_NOTIFY_INFORMATION *fni = (FILE_NOTIFY_INFORMATION*)buffer;
                for (;;) {
                    char fname[MAX_PATH] = {0};
                    int wlen = (int)(fni->FileNameLength / sizeof(WCHAR));
                    WideCharToMultiByte(CP_ACP, 0, fni->FileName, wlen, fname, sizeof(fname) - 1, NULL, NULL);
                    if (!filter || MatchesWildcard(filter, fname)) {
                        const char *action = "CHANGED";
                        if (fni->Action == FILE_ACTION_ADDED) action = "CREATED";
                        else if (fni->Action == FILE_ACTION_REMOVED) action = "DELETED";
                        else if (fni->Action == FILE_ACTION_MODIFIED) action = "MODIFIED";
                        else if (fni->Action == FILE_ACTION_RENAMED_OLD_NAME) action = "RENAMED_OLD";
                        else if (fni->Action == FILE_ACTION_RENAMED_NEW_NAME) action = "RENAMED_NEW";
                        PrintTimestamp();
                        printf("%-12s  %s\n", action, fname);
                        fflush(stdout);
                        events_seen++;
                        if (max_events > 0 && events_seen >= max_events) { stop = true; break; }
                    }
                    if (fni->NextEntryOffset == 0) break;
                    fni = (FILE_NOTIFY_INFORMATION*)((BYTE*)fni + fni->NextEntryOffset);
                }
                break;
            }
            if (_kbhit()) {
                int ch = _getch();
                if (ch == 'q' || ch == 'Q' || ch == 27 || ch == 3) { stop = true; break; }
            }
            if (max_secs > 0 && (GetTickCount64() - start_ms) >= (ULONGLONG)max_secs * 1000ULL) {
                stop = true;
                break;
            }
        }
        if (stop) CancelIo(hDir);
    }

    CloseHandle(hEvent);
    CloseHandle(hDir);
    printf("%%WATCH-I-DONE, %d filesystem event(s) observed\n", events_seen);
    return 0;
}

static const QualifierSpec kWatchFileQualifiers[] = {
    { "SUBTREE",  QFLAG_NONE },
    { "COUNT",    QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "DURATION", QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL },
    { "FILTER",   QFLAG_TAKES_VALUE | QFLAG_REQUIRES_VAL }
};
typedef struct WatchFileCommand { ICommand base; } WatchFileCommand;

static int WatchFileCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    return WatchDirectoryNative(ctx, argc >= 2 ? argv[1] : NULL, quals);
}
static const char* WatchFileCmd_GetVerb(ICommand *self) { (void)self; return "WATCHFILE"; }
static const char* WatchFileCmd_GetSummary(ICommand *self) { (void)self; return "Native Win32 real-time filesystem watcher (ReadDirectoryChangesW)."; }
static const char* WatchFileCmd_GetHelp(ICommand *self) {
    (void)self;
    return "WATCHFILE [dir] [/SUBTREE] [/COUNT=n] [/DURATION=secs] [/FILTER=pattern]\n"
           "  Streams live CREATED/DELETED/MODIFIED/RENAMED events (also via SET WATCH FILE).";
}
static const ICommandVTable WatchFile_VTable = {
    { NULL, NULL }, WatchFileCmd_Execute, WatchFileCmd_GetVerb, WatchFileCmd_GetSummary, WatchFileCmd_GetHelp,
    kWatchFileQualifiers, sizeof(kWatchFileQualifiers) / sizeof(kWatchFileQualifiers[0])
};

void RegisterTraceCommands(CommandRegistry *registry) {
    static TraceCommand trace = { { &Trace_VTable, 1 } };
    static WatchFileCommand wf = { { &WatchFile_VTable, 1 } };
    registry->Register(registry, (ICommand*)&trace);
    registry->Register(registry, (ICommand*)&wf);
}
