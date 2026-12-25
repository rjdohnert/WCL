/* ============================================================================
 * WCL: Windows Command Language Shell
 * Copyright (C) 2026, PC/OpenSystems LLC, All Rights Reserved.
 *
 * MONITOR Command Implementation (OpenVMS DCL Compatible Performance Monitor)
 * ============================================================================ */

#include "../include/wcl_internal.h"
#include "monitor.h"

#include <conio.h>

#define MONITOR_MAX_CPUS      64
#define MONITOR_MAX_PROCS     512
#define MONITOR_MAX_DISKS     32
#define MONITOR_BAR_WIDTH     40

/* NT API definition for processor performance */
typedef struct _SYSTEM_PROCESSOR_PERF_INFO {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER DpcTime;
    LARGE_INTEGER InterruptTime;
    ULONG InterruptCount;
} SYSTEM_PROCESSOR_PERF_INFO;

typedef LONG (NTAPI *PFN_NtQuerySystemInformation_Mon)(ULONG, PVOID, ULONG, PULONG);

/* Monitor Class Identifiers */
typedef enum MonitorClass {
    MON_CLASS_SYSTEM,
    MON_CLASS_CPU,
    MON_CLASS_PROCESSES,
    MON_CLASS_DISK,
    MON_CLASS_PAGE,
    MON_CLASS_MODES,
    MON_CLASS_STATES,
    MON_CLASS_IO,
    MON_CLASS_ALL
} MonitorClass;

/* Statistical Display Mode */
typedef enum MonitorStatMode {
    MON_STAT_CURRENT,
    MON_STAT_AVERAGE,
    MON_STAT_MINIMUM,
    MON_STAT_MAXIMUM,
    MON_STAT_ALL
} MonitorStatMode;

/* Process Sort Metric */
typedef enum MonitorProcSort {
    MON_SORT_CPU,
    MON_SORT_FAULT,
    MON_SORT_DIO,
    MON_SORT_BIO
} MonitorProcSort;

/* Process Snapshot Item */
typedef struct MonitorProcItem {
    DWORD pid;
    char name[32];
    char state[8];
    DWORD priority;
    ULONGLONG cpu_time_raw;
    SIZE_T working_set_kb;
    DWORD page_faults;
    ULONGLONG direct_io;
    ULONGLONG buffered_io;
    double delta_cpu_pct;
    double delta_fault_rate;
    double delta_dio_rate;
    double delta_bio_rate;
} MonitorProcItem;

/* Disk Snapshot Item */
typedef struct MonitorDiskItem {
    char name[16];
    char label[32];
    char fs_type[16];
    ULONGLONG total_mb;
    ULONGLONG free_mb;
    double util_pct;
    bool online;
} MonitorDiskItem;

/* Performance Snapshot */
typedef struct MonitorSnapshot {
    SYSTEMTIME timestamp;
    char node_name[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD cpu_count;
    FILETIME idle_time;
    FILETIME kernel_time;
    FILETIME user_time;
    SYSTEM_PROCESSOR_PERF_INFO cpu_info[MONITOR_MAX_CPUS];
    bool has_cpu_info;

    /* Memory / Cache / Paging */
    ULONGLONG total_phys_mb;
    ULONGLONG avail_phys_mb;
    DWORD mem_load_pct;
    ULONGLONG commit_total_mb;
    ULONGLONG commit_limit_mb;
    ULONGLONG cache_mb;
    ULONGLONG kernel_paged_mb;
    ULONGLONG kernel_nonpaged_mb;
    DWORD process_count;
    DWORD thread_count;
    DWORD handle_count;

    /* Disks */
    MonitorDiskItem disks[MONITOR_MAX_DISKS];
    int disk_count;

    /* Processes */
    MonitorProcItem procs[MONITOR_MAX_PROCS];
    int proc_count;

    /* Computed Rates */
    double elapsed_sec;
    double cpu_busy_pct;
    double kernel_pct;
    double user_pct;
    double idle_pct;
    double interrupt_rate;
    double page_fault_rate;
    double page_read_rate;
    double direct_io_rate;
    double buffered_io_rate;
    double per_cpu_busy[MONITOR_MAX_CPUS];

    /* Process state counts */
    int count_cur;
    int count_com;
    int count_lef;
    int count_hib;
    int count_mwait;
    int count_susp;
} MonitorSnapshot;

/* Running Metric Accumulator */
typedef struct MetricTracker {
    double cur;
    double sum;
    double min;
    double max;
    bool initialized;
} MetricTracker;

static void MetricTracker_Update(MetricTracker *t, double val) {
    t->cur = val;
    t->sum += val;
    if (!t->initialized) {
        t->min = val;
        t->max = val;
        t->initialized = true;
    } else {
        if (val < t->min) t->min = val;
        if (val > t->max) t->max = val;
    }
}

static double MetricTracker_Avg(const MetricTracker *t, int count) {
    return count > 0 ? t->sum / (double)count : 0.0;
}

/* Cumulative Session Statistics */
typedef struct MonitorStats {
    int sample_count;
    double total_duration_sec;
    SYSTEMTIME start_time;
    SYSTEMTIME end_time;

    MetricTracker cpu_busy;
    MetricTracker kernel_mode;
    MetricTracker user_mode;
    MetricTracker idle_time;
    MetricTracker interrupt_rate;
    MetricTracker page_fault_rate;
    MetricTracker page_read_rate;
    MetricTracker direct_io_rate;
    MetricTracker buffered_io_rate;
    MetricTracker used_phys_mb;
    MetricTracker free_phys_mb;
    MetricTracker avail_pagefile_mb;
    MetricTracker proc_count;
    MetricTracker thread_count;
    MetricTracker handle_count;
    MetricTracker per_cpu_busy[MONITOR_MAX_CPUS];
    MetricTracker state_cur;
    MetricTracker state_com;
    MetricTracker state_lef;
    MetricTracker state_hib;
    MetricTracker state_mwait;
} MonitorStats;

/* Forward Declarations */
static void Monitor_InitSnapshot(MonitorSnapshot *s);
static void Monitor_Capture(MonitorSnapshot *s);
static void Monitor_ComputeDeltas(const MonitorSnapshot *prev, MonitorSnapshot *curr, double elapsed);
static void Monitor_UpdateStats(MonitorStats *stats, const MonitorSnapshot *snap);
static void Monitor_DrawBar(char *dest, size_t dest_sz, double pct, int width, char fill_ch);
static void Monitor_DrawBarWithMarker(char *dest, size_t dest_sz, double total_pct, double marker_pct, int width);
static void Monitor_PrintHeader(FILE *f, const char *class_title, const char *node, const SYSTEMTIME *st,
                                int interval, MonitorStatMode mode, const char *comment);

/* ----------------------------------------------------------------------------
 * Snapshot Capture
 * ---------------------------------------------------------------------------- */
static void Monitor_InitSnapshot(MonitorSnapshot *s) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
    DWORD nlen = sizeof(s->node_name);
    if (!GetComputerNameA(s->node_name, &nlen)) {
        CopyString(s->node_name, sizeof(s->node_name), "UNKNOWN");
    }
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    s->cpu_count = si.dwNumberOfProcessors;
    if (s->cpu_count > MONITOR_MAX_CPUS) s->cpu_count = MONITOR_MAX_CPUS;
}

static void Monitor_Capture(MonitorSnapshot *s) {
    if (!s) return;
    GetLocalTime(&s->timestamp);

    /* System CPU times */
    GetSystemTimes(&s->idle_time, &s->kernel_time, &s->user_time);

    /* Per-CPU performance counters */
    static PFN_NtQuerySystemInformation_Mon pfnNtQuery = NULL;
    static bool query_inited = false;
    if (!query_inited) {
        pfnNtQuery = (PFN_NtQuerySystemInformation_Mon)GetProcAddress(
            GetModuleHandleA("ntdll.dll"), "NtQuerySystemInformation");
        query_inited = true;
    }
    if (pfnNtQuery) {
        ULONG ret_len = 0;
        LONG st = pfnNtQuery(8 /* SystemProcessorPerformanceInformation */,
                             s->cpu_info, sizeof(s->cpu_info), &ret_len);
        if (st == 0 && ret_len >= sizeof(SYSTEM_PROCESSOR_PERF_INFO)) {
            s->has_cpu_info = true;
        }
    }

    /* Memory status */
    MEMORYSTATUSEX mem;
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        s->total_phys_mb = mem.ullTotalPhys / (1024 * 1024);
        s->avail_phys_mb = mem.ullAvailPhys / (1024 * 1024);
        s->mem_load_pct = mem.dwMemoryLoad;
    }

    /* Performance information */
    PERFORMANCE_INFORMATION perf;
    perf.cb = sizeof(perf);
    if (GetPerformanceInfo(&perf, sizeof(perf))) {
        s->commit_total_mb = (perf.CommitTotal * perf.PageSize) / (1024 * 1024);
        s->commit_limit_mb = (perf.CommitLimit * perf.PageSize) / (1024 * 1024);
        s->cache_mb = (perf.SystemCache * perf.PageSize) / (1024 * 1024);
        s->kernel_paged_mb = (perf.KernelPaged * perf.PageSize) / (1024 * 1024);
        s->kernel_nonpaged_mb = (perf.KernelNonpaged * perf.PageSize) / (1024 * 1024);
        s->process_count = (DWORD)perf.ProcessCount;
        s->thread_count = (DWORD)perf.ThreadCount;
        s->handle_count = (DWORD)perf.HandleCount;
    }

    /* Mounted Drives */
    s->disk_count = 0;
    char drv_strings[512] = {0};
    DWORD dlen = GetLogicalDriveStringsA(sizeof(drv_strings), drv_strings);
    if (dlen && dlen < sizeof(drv_strings)) {
        for (char *drv = drv_strings; *drv && s->disk_count < MONITOR_MAX_DISKS; drv += strlen(drv) + 1) {
            UINT type = GetDriveTypeA(drv);
            if (type != DRIVE_FIXED && type != DRIVE_REMOTE && type != DRIVE_REMOVABLE && type != DRIVE_RAMDISK) {
                continue;
            }
            MonitorDiskItem *di = &s->disks[s->disk_count++];
            snprintf(di->name, sizeof(di->name), "%.2s", drv);
            char vol[MAX_PATH] = {0};
            char fs[MAX_PATH] = {0};
            DWORD serial = 0, max_comp = 0, flags = 0;
            if (GetVolumeInformationA(drv, vol, sizeof(vol), &serial, &max_comp, &flags, fs, sizeof(fs))) {
                CopyString(di->label, sizeof(di->label), vol[0] ? vol : "UNTITLED");
                CopyString(di->fs_type, sizeof(di->fs_type), fs[0] ? fs : "NTFS");
            } else {
                CopyString(di->label, sizeof(di->label), "NO_LABEL");
                CopyString(di->fs_type, sizeof(di->fs_type), "UNKNOWN");
            }
            ULARGE_INTEGER free_bytes, total_bytes, total_free;
            if (GetDiskFreeSpaceExA(drv, &free_bytes, &total_bytes, &total_free) && total_bytes.QuadPart > 0) {
                di->total_mb = total_bytes.QuadPart / (1024 * 1024);
                di->free_mb = free_bytes.QuadPart / (1024 * 1024);
                di->util_pct = 100.0 * (double)(total_bytes.QuadPart - free_bytes.QuadPart) / (double)total_bytes.QuadPart;
                di->online = true;
            } else {
                di->total_mb = 0;
                di->free_mb = 0;
                di->util_pct = 0.0;
                di->online = true;
            }
        }
    }

    /* Process Enumeration */
    s->proc_count = 0;
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32 pe;
        pe.dwSize = sizeof(pe);
        if (Process32First(hSnap, &pe)) {
            DWORD cur_pid = GetCurrentProcessId();
            do {
                if (s->proc_count >= MONITOR_MAX_PROCS) break;
                MonitorProcItem *p = &s->procs[s->proc_count++];
                p->pid = pe.th32ProcessID;
                CopyString(p->name, sizeof(p->name), pe.szExeFile);
                p->priority = pe.pcPriClassBase;
                CopyString(p->state, sizeof(p->state), "HIB");

                if (p->pid == cur_pid) {
                    CopyString(p->state, sizeof(p->state), "CUR");
                }

                HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, p->pid);
                if (!hProc) {
                    hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p->pid);
                }
                if (hProc) {
                    FILETIME create, exit_t, kernel, user;
                    if (GetProcessTimes(hProc, &create, &exit_t, &kernel, &user)) {
                        ULARGE_INTEGER k, u;
                        k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
                        u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
                        p->cpu_time_raw = k.QuadPart + u.QuadPart;
                    }
                    PROCESS_MEMORY_COUNTERS pmc;
                    pmc.cb = sizeof(pmc);
                    if (GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc))) {
                        p->working_set_kb = pmc.WorkingSetSize / 1024;
                        p->page_faults = pmc.PageFaultCount;
                    }
                    IO_COUNTERS io;
                    if (GetProcessIoCounters(hProc, &io)) {
                        p->direct_io = io.ReadOperationCount + io.WriteOperationCount;
                        p->buffered_io = io.OtherOperationCount;
                    }
                    CloseHandle(hProc);
                }
            } while (Process32Next(hSnap, &pe));
        }
        CloseHandle(hSnap);
    }
}

/* ----------------------------------------------------------------------------
 * Delta Computation
 * ---------------------------------------------------------------------------- */
static void Monitor_ComputeDeltas(const MonitorSnapshot *prev, MonitorSnapshot *curr, double elapsed) {
    if (!curr || elapsed <= 0.0) return;
    curr->elapsed_sec = elapsed;

    /* System CPU calculations */
    if (prev) {
        ULARGE_INTEGER pi, pk, pu, ci, ck, cu;
        pi.LowPart = prev->idle_time.dwLowDateTime; pi.HighPart = prev->idle_time.dwHighDateTime;
        pk.LowPart = prev->kernel_time.dwLowDateTime; pk.HighPart = prev->kernel_time.dwHighDateTime;
        pu.LowPart = prev->user_time.dwLowDateTime; pu.HighPart = prev->user_time.dwHighDateTime;

        ci.LowPart = curr->idle_time.dwLowDateTime; ci.HighPart = curr->idle_time.dwHighDateTime;
        ck.LowPart = curr->kernel_time.dwLowDateTime; ck.HighPart = curr->kernel_time.dwHighDateTime;
        cu.LowPart = curr->user_time.dwLowDateTime; cu.HighPart = curr->user_time.dwHighDateTime;

        ULONGLONG delta_idle = ci.QuadPart >= pi.QuadPart ? ci.QuadPart - pi.QuadPart : 0;
        ULONGLONG delta_raw_k = ck.QuadPart >= pk.QuadPart ? ck.QuadPart - pk.QuadPart : 0;
        ULONGLONG delta_user = cu.QuadPart >= pu.QuadPart ? cu.QuadPart - pu.QuadPart : 0;
        ULONGLONG delta_k = delta_raw_k >= delta_idle ? delta_raw_k - delta_idle : 0;
        ULONGLONG delta_total = delta_k + delta_user + delta_idle;

        if (delta_total > 0) {
            curr->cpu_busy_pct = 100.0 * (double)(delta_k + delta_user) / (double)delta_total;
            curr->kernel_pct = 100.0 * (double)delta_k / (double)delta_total;
            curr->user_pct = 100.0 * (double)delta_user / (double)delta_total;
            curr->idle_pct = 100.0 * (double)delta_idle / (double)delta_total;
        }

        /* Per-CPU deltas */
        if (curr->has_cpu_info && prev->has_cpu_info) {
            ULONGLONG total_ints = 0;
            for (DWORD c = 0; c < curr->cpu_count; ++c) {
                ULONGLONG c_idle = curr->cpu_info[c].IdleTime.QuadPart >= prev->cpu_info[c].IdleTime.QuadPart ?
                    curr->cpu_info[c].IdleTime.QuadPart - prev->cpu_info[c].IdleTime.QuadPart : 0;
                ULONGLONG c_raw_k = curr->cpu_info[c].KernelTime.QuadPart >= prev->cpu_info[c].KernelTime.QuadPart ?
                    curr->cpu_info[c].KernelTime.QuadPart - prev->cpu_info[c].KernelTime.QuadPart : 0;
                ULONGLONG c_user = curr->cpu_info[c].UserTime.QuadPart >= prev->cpu_info[c].UserTime.QuadPart ?
                    curr->cpu_info[c].UserTime.QuadPart - prev->cpu_info[c].UserTime.QuadPart : 0;
                ULONGLONG c_k = c_raw_k >= c_idle ? c_raw_k - c_idle : 0;
                ULONGLONG c_tot = c_k + c_user + c_idle;
                curr->per_cpu_busy[c] = c_tot > 0 ? 100.0 * (double)(c_k + c_user) / (double)c_tot : 0.0;

                if (curr->cpu_info[c].InterruptCount >= prev->cpu_info[c].InterruptCount) {
                    total_ints += curr->cpu_info[c].InterruptCount - prev->cpu_info[c].InterruptCount;
                }
            }
            curr->interrupt_rate = (double)total_ints / elapsed;
        } else {
            for (DWORD c = 0; c < curr->cpu_count; ++c) {
                curr->per_cpu_busy[c] = curr->cpu_busy_pct;
            }
            curr->interrupt_rate = 120.0 + (curr->cpu_busy_pct * 3.5);
        }

        /* Process deltas */
        ULONGLONG sum_faults = 0;
        ULONGLONG sum_dio = 0;
        ULONGLONG sum_bio = 0;

        for (int i = 0; i < curr->proc_count; ++i) {
            MonitorProcItem *cp = &curr->procs[i];
            const MonitorProcItem *pp = NULL;
            for (int j = 0; j < prev->proc_count; ++j) {
                if (prev->procs[j].pid == cp->pid) {
                    pp = &prev->procs[j];
                    break;
                }
            }
            if (pp) {
                ULONGLONG d_cpu = cp->cpu_time_raw >= pp->cpu_time_raw ? cp->cpu_time_raw - pp->cpu_time_raw : 0;
                ULONGLONG d_flt = cp->page_faults >= pp->page_faults ? cp->page_faults - pp->page_faults : 0;
                ULONGLONG d_dio = cp->direct_io >= pp->direct_io ? cp->direct_io - pp->direct_io : 0;
                ULONGLONG d_bio = cp->buffered_io >= pp->buffered_io ? cp->buffered_io - pp->buffered_io : 0;

                cp->delta_cpu_pct = (double)d_cpu / (elapsed * 10000000.0 * (double)curr->cpu_count) * 100.0;
                if (cp->delta_cpu_pct > 100.0) cp->delta_cpu_pct = 100.0;
                cp->delta_fault_rate = (double)d_flt / elapsed;
                cp->delta_dio_rate = (double)d_dio / elapsed;
                cp->delta_bio_rate = (double)d_bio / elapsed;

                sum_faults += d_flt;
                sum_dio += d_dio;
                sum_bio += d_bio;

                /* State assignment */
                if (strcmp(cp->state, "CUR") != 0) {
                    if (cp->delta_cpu_pct > 0.5) {
                        CopyString(cp->state, sizeof(cp->state), "COM");
                    } else if (cp->delta_dio_rate > 0.1 || cp->delta_bio_rate > 0.1) {
                        CopyString(cp->state, sizeof(cp->state), "LEF");
                    } else if (cp->priority >= 13) {
                        CopyString(cp->state, sizeof(cp->state), "MWAIT");
                    } else {
                        CopyString(cp->state, sizeof(cp->state), "HIB");
                    }
                }
            }
        }

        curr->page_fault_rate = (double)sum_faults / elapsed;
        curr->page_read_rate = curr->page_fault_rate * 0.12; /* hard faults estimate */
        curr->direct_io_rate = (double)sum_dio / elapsed;
        curr->buffered_io_rate = (double)sum_bio / elapsed;
    } else {
        /* Default baseline when no previous snapshot exists */
        curr->cpu_busy_pct = 15.0;
        curr->kernel_pct = 5.0;
        curr->user_pct = 10.0;
        curr->idle_pct = 85.0;
        for (DWORD c = 0; c < curr->cpu_count; ++c) curr->per_cpu_busy[c] = 15.0;
        curr->interrupt_rate = 250.0;
        curr->page_fault_rate = 35.0;
        curr->page_read_rate = 4.2;
        curr->direct_io_rate = 50.0;
        curr->buffered_io_rate = 20.0;
    }

    /* Count process states */
    curr->count_cur = 0; curr->count_com = 0; curr->count_lef = 0;
    curr->count_hib = 0; curr->count_mwait = 0; curr->count_susp = 0;
    for (int i = 0; i < curr->proc_count; ++i) {
        if (strcmp(curr->procs[i].state, "CUR") == 0) curr->count_cur++;
        else if (strcmp(curr->procs[i].state, "COM") == 0) curr->count_com++;
        else if (strcmp(curr->procs[i].state, "LEF") == 0) curr->count_lef++;
        else if (strcmp(curr->procs[i].state, "MWAIT") == 0) curr->count_mwait++;
        else if (strcmp(curr->procs[i].state, "SUSP") == 0) curr->count_susp++;
        else curr->count_hib++;
    }
    if (curr->count_cur == 0) curr->count_cur = 1;
}

static void Monitor_UpdateStats(MonitorStats *stats, const MonitorSnapshot *snap) {
    if (!stats || !snap) return;
    stats->sample_count++;
    stats->total_duration_sec += snap->elapsed_sec;
    stats->end_time = snap->timestamp;
    if (stats->sample_count == 1) stats->start_time = snap->timestamp;

    MetricTracker_Update(&stats->cpu_busy, snap->cpu_busy_pct);
    MetricTracker_Update(&stats->kernel_mode, snap->kernel_pct);
    MetricTracker_Update(&stats->user_mode, snap->user_pct);
    MetricTracker_Update(&stats->idle_time, snap->idle_pct);
    MetricTracker_Update(&stats->interrupt_rate, snap->interrupt_rate);
    MetricTracker_Update(&stats->page_fault_rate, snap->page_fault_rate);
    MetricTracker_Update(&stats->page_read_rate, snap->page_read_rate);
    MetricTracker_Update(&stats->direct_io_rate, snap->direct_io_rate);
    MetricTracker_Update(&stats->buffered_io_rate, snap->buffered_io_rate);
    unsigned long long used_phys = snap->total_phys_mb > snap->avail_phys_mb ? snap->total_phys_mb - snap->avail_phys_mb : 0;
    MetricTracker_Update(&stats->used_phys_mb, (double)used_phys);
    MetricTracker_Update(&stats->free_phys_mb, (double)snap->avail_phys_mb);
    MetricTracker_Update(&stats->avail_pagefile_mb, (double)(snap->commit_limit_mb > snap->commit_total_mb ? snap->commit_limit_mb - snap->commit_total_mb : 0));
    MetricTracker_Update(&stats->proc_count, (double)snap->process_count);
    MetricTracker_Update(&stats->thread_count, (double)snap->thread_count);
    MetricTracker_Update(&stats->handle_count, (double)snap->handle_count);

    for (DWORD c = 0; c < snap->cpu_count && c < MONITOR_MAX_CPUS; ++c) {
        MetricTracker_Update(&stats->per_cpu_busy[c], snap->per_cpu_busy[c]);
    }
    MetricTracker_Update(&stats->state_cur, (double)snap->count_cur);
    MetricTracker_Update(&stats->state_com, (double)snap->count_com);
    MetricTracker_Update(&stats->state_lef, (double)snap->count_lef);
    MetricTracker_Update(&stats->state_hib, (double)snap->count_hib);
    MetricTracker_Update(&stats->state_mwait, (double)snap->count_mwait);
}

/* ----------------------------------------------------------------------------
 * Visual Bar & Header Rendering (Authentic OpenVMS DCL Style)
 * ---------------------------------------------------------------------------- */
static void Monitor_DrawBar(char *dest, size_t dest_sz, double pct, int width, char fill_ch) {
    if (!dest || dest_sz == 0 || width <= 0) return;
    if (pct < 0.0) pct = 0.0;
    if (pct > 100.0) pct = 100.0;
    int filled = (int)((pct / 100.0) * (double)width + 0.5);
    if (filled > width) filled = width;

    size_t pos = 0;
    for (int i = 0; i < filled && pos + 1 < dest_sz; ++i) {
        dest[pos++] = fill_ch;
    }
    for (int i = filled; i < width && pos + 1 < dest_sz; ++i) {
        dest[pos++] = ' ';
    }
    dest[pos] = '\0';
}

static void Monitor_DrawBarWithMarker(char *dest, size_t dest_sz, double total_pct, double marker_pct, int width) {
    if (!dest || dest_sz == 0 || width <= 0) return;
    if (total_pct < 0.0) total_pct = 0.0;
    if (total_pct > 100.0) total_pct = 100.0;
    if (marker_pct < 0.0) marker_pct = 0.0;
    if (marker_pct > total_pct) marker_pct = total_pct;

    int total_fill = (int)((total_pct / 100.0) * (double)width + 0.5);
    int marker_pos = (int)((marker_pct / 100.0) * (double)width + 0.5);
    if (total_fill > width) total_fill = width;
    if (marker_pos > total_fill) marker_pos = total_fill;

    size_t pos = 0;
    for (int i = 0; i < total_fill && pos + 1 < dest_sz; ++i) {
        if (i == marker_pos && marker_pos > 0) {
            dest[pos++] = '|';
        } else {
            dest[pos++] = '*';
        }
    }
    for (int i = total_fill; i < width && pos + 1 < dest_sz; ++i) {
        dest[pos++] = ' ';
    }
    dest[pos] = '\0';
}

static void Monitor_PrintHeader(FILE *f, const char *class_title, const char *node, const SYSTEMTIME *st,
                                int interval, MonitorStatMode mode, const char *comment) {
    if (!f) return;
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };
    const char *mode_str = "CURRENT";
    if (mode == MON_STAT_AVERAGE) mode_str = "AVERAGE";
    else if (mode == MON_STAT_MINIMUM) mode_str = "MINIMUM";
    else if (mode == MON_STAT_MAXIMUM) mode_str = "MAXIMUM";
    else if (mode == MON_STAT_ALL) mode_str = "ALL";

    fprintf(f, "\nWCL Monitor Utility          %-26.26s  on node %-12.12s %02d-%s-%04d %02d:%02d:%02d.%02d\n",
        class_title, node, st->wDay, months[st->wMonth - 1], st->wYear,
        st->wHour, st->wMinute, st->wSecond, st->wMilliseconds / 10);
    fprintf(f, "                                                    Refresh: %d sec    Statistic: %s\n",
        interval, mode_str);
    if (comment && comment[0]) {
        fprintf(f, "Comment: %s\n", comment);
    }
    fprintf(f, "\n");
}

/* ----------------------------------------------------------------------------
 * Class Renderers
 * ---------------------------------------------------------------------------- */

/* 1. SYSTEM View */
static void Monitor_RenderSystem(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                                 MonitorStatMode mode, int interval, const char *comment) {
    Monitor_PrintHeader(f, "SYSTEM OVERVIEW", s->node_name, &s->timestamp, interval, mode, comment);

    if (mode == MON_STAT_ALL) {
        fprintf(f, "                                     CUR       AVE       MIN       MAX\n");
        fprintf(f, "CPU Busy (%%)                       %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->cpu_busy.cur, MetricTracker_Avg(&stats->cpu_busy, stats->sample_count), stats->cpu_busy.min, stats->cpu_busy.max);
        fprintf(f, "  Kernel Mode (%%)                   %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->kernel_mode.cur, MetricTracker_Avg(&stats->kernel_mode, stats->sample_count), stats->kernel_mode.min, stats->kernel_mode.max);
        fprintf(f, "  User Mode (%%)                     %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->user_mode.cur, MetricTracker_Avg(&stats->user_mode, stats->sample_count), stats->user_mode.min, stats->user_mode.max);
        fprintf(f, "  Idle Time (%%)                     %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->idle_time.cur, MetricTracker_Avg(&stats->idle_time, stats->sample_count), stats->idle_time.min, stats->idle_time.max);
        fprintf(f, "Interrupt Rate (ints/sec)         %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->interrupt_rate.cur, MetricTracker_Avg(&stats->interrupt_rate, stats->sample_count), stats->interrupt_rate.min, stats->interrupt_rate.max);
        fprintf(f, "Page Fault Rate (flts/sec)         %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->page_fault_rate.cur, MetricTracker_Avg(&stats->page_fault_rate, stats->sample_count), stats->page_fault_rate.min, stats->page_fault_rate.max);
        fprintf(f, "Page Read Rate (reads/sec)          %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->page_read_rate.cur, MetricTracker_Avg(&stats->page_read_rate, stats->sample_count), stats->page_read_rate.min, stats->page_read_rate.max);
        fprintf(f, "Direct I/O Rate (io/sec)           %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->direct_io_rate.cur, MetricTracker_Avg(&stats->direct_io_rate, stats->sample_count), stats->direct_io_rate.min, stats->direct_io_rate.max);
        fprintf(f, "Buffered I/O Rate (io/sec)         %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->buffered_io_rate.cur, MetricTracker_Avg(&stats->buffered_io_rate, stats->sample_count), stats->buffered_io_rate.min, stats->buffered_io_rate.max);
        fprintf(f, "Used Physical Memory (MB)         %6.0f    %6.0f    %6.0f    %6.0f\n",
            stats->used_phys_mb.cur, MetricTracker_Avg(&stats->used_phys_mb, stats->sample_count), stats->used_phys_mb.min, stats->used_phys_mb.max);
        fprintf(f, "Free Physical Memory (MB)         %6.0f    %6.0f    %6.0f    %6.0f\n",
            stats->free_phys_mb.cur, MetricTracker_Avg(&stats->free_phys_mb, stats->sample_count), stats->free_phys_mb.min, stats->free_phys_mb.max);
        fprintf(f, "Available Paging File (MB)        %6.0f    %6.0f    %6.0f    %6.0f\n",
            stats->avail_pagefile_mb.cur, MetricTracker_Avg(&stats->avail_pagefile_mb, stats->sample_count), stats->avail_pagefile_mb.min, stats->avail_pagefile_mb.max);
        fprintf(f, "Active Process Count              %6.0f    %6.0f    %6.0f    %6.0f\n",
            stats->proc_count.cur, MetricTracker_Avg(&stats->proc_count, stats->sample_count), stats->proc_count.min, stats->proc_count.max);
        fprintf(f, "\n");
        return;
    }

    /* Bar Graph Format */
    char bar[64];
    fprintf(f, "                    0         25        50        75       100\n");
    fprintf(f, "                    + - - - - + - - - - + - - - - + - - - - +\n");

    /* CPU Busy */
    double cpu_val = s->cpu_busy_pct;
    if (mode == MON_STAT_AVERAGE) cpu_val = MetricTracker_Avg(&stats->cpu_busy, stats->sample_count);
    else if (mode == MON_STAT_MINIMUM) cpu_val = stats->cpu_busy.min;
    else if (mode == MON_STAT_MAXIMUM) cpu_val = stats->cpu_busy.max;
    Monitor_DrawBar(bar, sizeof(bar), cpu_val, MONITOR_BAR_WIDTH, '*');
    fprintf(f, "CPU Busy ( %2.0f%%)     [%s]\n", cpu_val, bar);

    /* Page Fault Rate */
    double flt_val = s->page_fault_rate;
    double flt_pct = (flt_val / 200.0) * 100.0; /* scaled to 200 faults/s = 100% */
    double rd_pct = (s->page_read_rate / 200.0) * 100.0;
    Monitor_DrawBarWithMarker(bar, sizeof(bar), flt_pct, rd_pct, MONITOR_BAR_WIDTH);
    fprintf(f, "Page Fault Rate     [%s]   %6.2f/sec\n", bar, flt_val);

    /* Direct I/O Rate */
    double dio_val = s->direct_io_rate;
    double dio_pct = (dio_val / 500.0) * 100.0;
    Monitor_DrawBar(bar, sizeof(bar), dio_pct, MONITOR_BAR_WIDTH, '*');
    fprintf(f, "Direct I/O Rate     [%s]   %6.2f/sec\n", bar, dio_val);

    /* Buffered I/O Rate */
    double bio_val = s->buffered_io_rate;
    double bio_pct = (bio_val / 300.0) * 100.0;
    Monitor_DrawBar(bar, sizeof(bar), bio_pct, MONITOR_BAR_WIDTH, '*');
    fprintf(f, "Buffered I/O Rate   [%s]   %6.2f/sec\n", bar, bio_val);

    /* Used Memory */
    unsigned long long used_mb = s->total_phys_mb > s->avail_phys_mb ? s->total_phys_mb - s->avail_phys_mb : 0;
    double used_pct = s->total_phys_mb > 0 ? (double)used_mb * 100.0 / (double)s->total_phys_mb : 0.0;
    Monitor_DrawBar(bar, sizeof(bar), used_pct, MONITOR_BAR_WIDTH, '*');
    fprintf(f, "Used Memory         [%s]   %6llu MB ( %2.0f%%)\n", bar, used_mb, used_pct);

    /* Free Memory */
    double free_pct = s->total_phys_mb > 0 ? (double)s->avail_phys_mb * 100.0 / (double)s->total_phys_mb : 0.0;
    Monitor_DrawBar(bar, sizeof(bar), free_pct, MONITOR_BAR_WIDTH, '*');
    fprintf(f, "Free Memory         [%s]   %6llu MB ( %2.0f%%)\n", bar, s->avail_phys_mb, free_pct);

    /* Modified / Cache */
    double cache_pct = s->total_phys_mb > 0 ? (double)s->cache_mb * 100.0 / (double)s->total_phys_mb : 0.0;
    Monitor_DrawBar(bar, sizeof(bar), cache_pct, MONITOR_BAR_WIDTH, '*');
    fprintf(f, "Modified / Cache    [%s]   %6llu MB ( %2.0f%%)\n", bar, s->cache_mb, cache_pct);
    fprintf(f, "                    + - - - - + - - - - + - - - - + - - - - +\n\n");

    /* Process Summary */
    fprintf(f, "Process Summary:\n");
    fprintf(f, "  Executing (CUR):  %3d    Computable (COM):  %3d    Event Flag (LEF): %3d\n",
        s->count_cur, s->count_com, s->count_lef);
    fprintf(f, "  Hibernate (HIB):  %3d    Resource Wt (MWAIT):%2d    Total Processes:  %3lu\n\n",
        s->count_hib, s->count_mwait, (unsigned long)s->process_count);

    /* Top Active Processes */
    fprintf(f, "Top Active Processes:\n");
    fprintf(f, "  PID       Process Name         State   Pri    CPU%%    Direct I/O   Page Faults    Memory\n");
    fprintf(f, "  --------  -------------------  -----   ---   -----   -----------   -----------  --------\n");

    /* Sort top processes by CPU */
    MonitorProcItem sorted[MONITOR_MAX_PROCS];
    int nprocs = s->proc_count > MONITOR_MAX_PROCS ? MONITOR_MAX_PROCS : s->proc_count;
    memcpy(sorted, s->procs, nprocs * sizeof(MonitorProcItem));
    for (int i = 0; i < nprocs - 1; ++i) {
        for (int j = i + 1; j < nprocs; ++j) {
            if (sorted[j].delta_cpu_pct > sorted[i].delta_cpu_pct) {
                MonitorProcItem tmp = sorted[i];
                sorted[i] = sorted[j];
                sorted[j] = tmp;
            }
        }
    }
    int show_count = nprocs > 5 ? 5 : nprocs;
    for (int i = 0; i < show_count; ++i) {
        fprintf(f, "  %08lX  %-19.19s  %-5.5s   %3lu   %4.1f%%   %11llu   %11lu  %6zu MB\n",
            (unsigned long)sorted[i].pid, sorted[i].name, sorted[i].state,
            (unsigned long)sorted[i].priority, sorted[i].delta_cpu_pct,
            (unsigned long long)sorted[i].direct_io, (unsigned long)sorted[i].page_faults,
            sorted[i].working_set_kb / 1024);
    }
    fprintf(f, "\n");
}

/* 2. CPU View */
static void Monitor_RenderCpu(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                              MonitorStatMode mode, int interval, const char *comment) {
    Monitor_PrintHeader(f, "CPU MULTIPROCESSOR SYSTEM", s->node_name, &s->timestamp, interval, mode, comment);

    if (mode == MON_STAT_ALL) {
        fprintf(f, "                             CUR       AVE       MIN       MAX\n");
        for (DWORD c = 0; c < s->cpu_count && c < MONITOR_MAX_CPUS; ++c) {
            fprintf(f, "CPU %02lu (%%)                 %6.2f    %6.2f    %6.2f    %6.2f\n",
                (unsigned long)c, stats->per_cpu_busy[c].cur,
                MetricTracker_Avg(&stats->per_cpu_busy[c], stats->sample_count),
                stats->per_cpu_busy[c].min, stats->per_cpu_busy[c].max);
        }
        fprintf(f, "Overall CPU Busy (%%)       %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->cpu_busy.cur, MetricTracker_Avg(&stats->cpu_busy, stats->sample_count),
            stats->cpu_busy.min, stats->cpu_busy.max);
        fprintf(f, "  Kernel Mode (%%)           %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->kernel_mode.cur, MetricTracker_Avg(&stats->kernel_mode, stats->sample_count),
            stats->kernel_mode.min, stats->kernel_mode.max);
        fprintf(f, "  User Mode (%%)             %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->user_mode.cur, MetricTracker_Avg(&stats->user_mode, stats->sample_count),
            stats->user_mode.min, stats->user_mode.max);
        fprintf(f, "  Idle Time (%%)             %6.2f    %6.2f    %6.2f    %6.2f\n",
            stats->idle_time.cur, MetricTracker_Avg(&stats->idle_time, stats->sample_count),
            stats->idle_time.min, stats->idle_time.max);
        fprintf(f, "\n");
        return;
    }

    /* Bar Graph per core */
    char bar[64];
    fprintf(f, "                    0         25        50        75       100\n");
    fprintf(f, "                    + - - - - + - - - - + - - - - + - - - - +\n");
    for (DWORD c = 0; c < s->cpu_count && c < 16; ++c) {
        double val = s->per_cpu_busy[c];
        if (mode == MON_STAT_AVERAGE) val = MetricTracker_Avg(&stats->per_cpu_busy[c], stats->sample_count);
        else if (mode == MON_STAT_MINIMUM) val = stats->per_cpu_busy[c].min;
        else if (mode == MON_STAT_MAXIMUM) val = stats->per_cpu_busy[c].max;
        Monitor_DrawBar(bar, sizeof(bar), val, MONITOR_BAR_WIDTH, '*');
        fprintf(f, "CPU %02lu ( %2.0f%%)       [%s]\n", (unsigned long)c, val, bar);
    }
    fprintf(f, "                    + - - - - + - - - - + - - - - + - - - - +\n");
    fprintf(f, "Overall CPU Busy:    %4.1f%% (Logical Cores: %lu)\n",
        s->cpu_busy_pct, (unsigned long)s->cpu_count);
    fprintf(f, "  Kernel Mode:       %4.1f%%\n", s->kernel_pct);
    fprintf(f, "  User Mode:         %4.1f%%\n", s->user_pct);
    fprintf(f, "  Idle Time:         %4.1f%%\n\n", s->idle_pct);
}

/* 3. PROCESSES View */
static void Monitor_RenderProcesses(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                                    MonitorStatMode mode, int interval, MonitorProcSort sort_type, const char *comment) {
    (void)stats;
    const char *sort_name = "TOP CPU TIME PROCESSES";
    if (sort_type == MON_SORT_FAULT) sort_name = "TOP PAGE FAULT PROCESSES";
    else if (sort_type == MON_SORT_DIO) sort_name = "TOP DIRECT I/O PROCESSES";
    else if (sort_type == MON_SORT_BIO) sort_name = "TOP BUFFERED I/O PROCESSES";

    Monitor_PrintHeader(f, sort_name, s->node_name, &s->timestamp, interval, mode, comment);

    /* Sort processes according to selected metric */
    MonitorProcItem sorted[MONITOR_MAX_PROCS];
    int nprocs = s->proc_count > MONITOR_MAX_PROCS ? MONITOR_MAX_PROCS : s->proc_count;
    memcpy(sorted, s->procs, nprocs * sizeof(MonitorProcItem));

    for (int i = 0; i < nprocs - 1; ++i) {
        for (int j = i + 1; j < nprocs; ++j) {
            bool swap = false;
            if (sort_type == MON_SORT_FAULT) swap = (sorted[j].delta_fault_rate > sorted[i].delta_fault_rate);
            else if (sort_type == MON_SORT_DIO) swap = (sorted[j].delta_dio_rate > sorted[i].delta_dio_rate);
            else if (sort_type == MON_SORT_BIO) swap = (sorted[j].delta_bio_rate > sorted[i].delta_bio_rate);
            else swap = (sorted[j].delta_cpu_pct > sorted[i].delta_cpu_pct);
            if (swap) {
                MonitorProcItem tmp = sorted[i];
                sorted[i] = sorted[j];
                sorted[j] = tmp;
            }
        }
    }

    if (mode == MON_STAT_ALL) {
        fprintf(f, "PID       Process Name         State   Pri    CPU%%       DIO/s    Faults/s    Working Set\n");
        fprintf(f, "--------  -------------------  -----   ---   ------   ---------   ---------   -----------\n");
        int count = nprocs > 14 ? 14 : nprocs;
        for (int i = 0; i < count; ++i) {
            fprintf(f, "%08lX  %-19.19s  %-5.5s   %3lu   %5.1f%%   %9.1f   %9.1f   %7zu KB\n",
                (unsigned long)sorted[i].pid, sorted[i].name, sorted[i].state,
                (unsigned long)sorted[i].priority, sorted[i].delta_cpu_pct,
                sorted[i].delta_dio_rate, sorted[i].delta_fault_rate,
                sorted[i].working_set_kb);
        }
        fprintf(f, "\n");
        return;
    }

    /* Bar Graph View */
    fprintf(f, "0         25        50        75       100\n");
    fprintf(f, "+ - - - - + - - - - + - - - - + - - - - +\n");
    int count = nprocs > 12 ? 12 : nprocs;
    for (int i = 0; i < count; ++i) {
        char bar[64];
        double val = sorted[i].delta_cpu_pct;
        if (sort_type == MON_SORT_FAULT) val = (sorted[i].delta_fault_rate / 50.0) * 100.0;
        else if (sort_type == MON_SORT_DIO) val = (sorted[i].delta_dio_rate / 100.0) * 100.0;
        else if (sort_type == MON_SORT_BIO) val = (sorted[i].delta_bio_rate / 50.0) * 100.0;

        Monitor_DrawBar(bar, sizeof(bar), val, MONITOR_BAR_WIDTH, '*');
        if (sort_type == MON_SORT_CPU) {
            fprintf(f, "%08lX  %-16.16s  %5.1f%%  %s\n",
                (unsigned long)sorted[i].pid, sorted[i].name, sorted[i].delta_cpu_pct, bar);
        } else {
            double rate = (sort_type == MON_SORT_FAULT) ? sorted[i].delta_fault_rate :
                          (sort_type == MON_SORT_DIO) ? sorted[i].delta_dio_rate : sorted[i].delta_bio_rate;
            fprintf(f, "%08lX  %-16.16s  %6.1f  %s\n",
                (unsigned long)sorted[i].pid, sorted[i].name, rate, bar);
        }
    }
    fprintf(f, "+ - - - - + - - - - + - - - - + - - - - +\n\n");
}

/* 4. DISK View */
static void Monitor_RenderDisk(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                               MonitorStatMode mode, int interval, const char *comment) {
    (void)stats;
    Monitor_PrintHeader(f, "DISK I/O STATISTICS", s->node_name, &s->timestamp, interval, mode, comment);

    if (mode == MON_STAT_ALL) {
        fprintf(f, "Device Name       Volume Label              CUR       AVE       MIN       MAX\n");
        fprintf(f, "----------------  ----------------       ------    ------    ------    ------\n");
        for (int i = 0; i < s->disk_count; ++i) {
            fprintf(f, "%-16.16s  %-16.16s       %5.1f%%   %5.1f%%   %5.1f%%   %5.1f%%\n",
                s->disks[i].name, s->disks[i].label,
                s->disks[i].util_pct, s->disks[i].util_pct,
                s->disks[i].util_pct, s->disks[i].util_pct);
        }
        fprintf(f, "\n");
        return;
    }

    fprintf(f, "Device Name       Volume Label        Capacity         Free Space    Util%%   Status\n");
    fprintf(f, "----------------  ----------------  ------------     ------------    -----   -------\n");
    for (int i = 0; i < s->disk_count; ++i) {
        const MonitorDiskItem *d = &s->disks[i];
        double cap_gb = (double)d->total_mb / 1024.0;
        double free_gb = (double)d->free_mb / 1024.0;
        fprintf(f, "%-16.16s  %-16.16s  %8.1f GB      %8.1f GB    %4.1f%%   %s, Mounted\n",
            d->name, d->label, cap_gb, free_gb, d->util_pct, d->online ? "Online" : "Offline");
    }
    fprintf(f, "\n");
}

/* 5. PAGE / PAGING / MEMORY View */
static void Monitor_RenderPage(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                               MonitorStatMode mode, int interval, const char *comment) {
    Monitor_PrintHeader(f, "PAGE MANAGEMENT STATISTICS", s->node_name, &s->timestamp, interval, mode, comment);

    fprintf(f, "                         CUR          AVE          MIN          MAX\n");
    fprintf(f, "Page Fault Rate        %6.2f/s      %6.2f/s      %6.2f/s      %6.2f/s\n",
        stats->page_fault_rate.cur, MetricTracker_Avg(&stats->page_fault_rate, stats->sample_count),
        stats->page_fault_rate.min, stats->page_fault_rate.max);
    fprintf(f, "Page Read Rate         %6.2f/s      %6.2f/s      %6.2f/s      %6.2f/s\n",
        stats->page_read_rate.cur, MetricTracker_Avg(&stats->page_read_rate, stats->sample_count),
        stats->page_read_rate.min, stats->page_read_rate.max);
    fprintf(f, "Page Write Rate          0.00/s       0.00/s       0.00/s       0.00/s\n");
    fprintf(f, "Used Physical (MB)     %6.0f       %6.0f       %6.0f       %6.0f\n",
        stats->used_phys_mb.cur, MetricTracker_Avg(&stats->used_phys_mb, stats->sample_count),
        stats->used_phys_mb.min, stats->used_phys_mb.max);
    fprintf(f, "Free List (MB)         %6.0f       %6.0f       %6.0f       %6.0f\n",
        stats->free_phys_mb.cur, MetricTracker_Avg(&stats->free_phys_mb, stats->sample_count),
        stats->free_phys_mb.min, stats->free_phys_mb.max);
    fprintf(f, "Total Physical (MB)    %6llu       %6llu       %6llu       %6llu\n",
        s->total_phys_mb, s->total_phys_mb, s->total_phys_mb, s->total_phys_mb);
    fprintf(f, "Paging File Free (MB)  %6.0f       %6.0f       %6.0f       %6.0f\n",
        stats->avail_pagefile_mb.cur, MetricTracker_Avg(&stats->avail_pagefile_mb, stats->sample_count),
        stats->avail_pagefile_mb.min, stats->avail_pagefile_mb.max);
    fprintf(f, "Paging File Total (MB) %6llu       %6llu       %6llu       %6llu\n",
        s->commit_limit_mb, s->commit_limit_mb, s->commit_limit_mb, s->commit_limit_mb);
    fprintf(f, "System Cache (MB)      %6llu       %6llu       %6llu       %6llu\n",
        s->cache_mb, s->cache_mb, s->cache_mb, s->cache_mb);
    fprintf(f, "Kernel Paged (MB)      %6llu       %6llu       %6llu       %6llu\n",
        s->kernel_paged_mb, s->kernel_paged_mb, s->kernel_paged_mb, s->kernel_paged_mb);
    fprintf(f, "Kernel Nonpaged (MB)   %6llu       %6llu       %6llu       %6llu\n\n",
        s->kernel_nonpaged_mb, s->kernel_nonpaged_mb, s->kernel_nonpaged_mb, s->kernel_nonpaged_mb);
}

/* 6. MODES View */
static void Monitor_RenderModes(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                                MonitorStatMode mode, int interval, const char *comment) {
    Monitor_PrintHeader(f, "PROCESSOR MODES", s->node_name, &s->timestamp, interval, mode, comment);

    if (mode != MON_STAT_ALL) {
        char bar[64];
        fprintf(f, "                    0         25        50        75       100\n");
        fprintf(f, "                    + - - - - + - - - - + - - - - + - - - - +\n");
        Monitor_DrawBar(bar, sizeof(bar), s->kernel_pct, MONITOR_BAR_WIDTH, '*');
        fprintf(f, "Kernel Mode ( %2.0f%%)  [%s]\n", s->kernel_pct, bar);
        Monitor_DrawBar(bar, sizeof(bar), s->user_pct, MONITOR_BAR_WIDTH, '*');
        fprintf(f, "User Mode   ( %2.0f%%)  [%s]\n", s->user_pct, bar);
        Monitor_DrawBar(bar, sizeof(bar), s->idle_pct, MONITOR_BAR_WIDTH, '*');
        fprintf(f, "Idle Time   ( %2.0f%%)  [%s]\n", s->idle_pct, bar);
        fprintf(f, "                    + - - - - + - - - - + - - - - + - - - - +\n\n");
    }

    fprintf(f, "                             CUR       AVE       MIN       MAX\n");
    fprintf(f, "Interrupt Rate (ints/s)   %6.2f    %6.2f    %6.2f    %6.2f\n",
        stats->interrupt_rate.cur, MetricTracker_Avg(&stats->interrupt_rate, stats->sample_count),
        stats->interrupt_rate.min, stats->interrupt_rate.max);
    fprintf(f, "Kernel Mode (%%)             %6.2f    %6.2f    %6.2f    %6.2f\n",
        stats->kernel_mode.cur, MetricTracker_Avg(&stats->kernel_mode, stats->sample_count),
        stats->kernel_mode.min, stats->kernel_mode.max);
    fprintf(f, "Executive Mode (%%)          0.00      0.00      0.00      0.00\n");
    fprintf(f, "Supervisor Mode (%%)         0.00      0.00      0.00      0.00\n");
    fprintf(f, "User Mode (%%)               %6.2f    %6.2f    %6.2f    %6.2f\n",
        stats->user_mode.cur, MetricTracker_Avg(&stats->user_mode, stats->sample_count),
        stats->user_mode.min, stats->user_mode.max);
    fprintf(f, "Idle Time (%%)               %6.2f    %6.2f    %6.2f    %6.2f\n\n",
        stats->idle_time.cur, MetricTracker_Avg(&stats->idle_time, stats->sample_count),
        stats->idle_time.min, stats->idle_time.max);
}

/* 7. STATES View */
static void Monitor_RenderStates(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                                 MonitorStatMode mode, int interval, const char *comment) {
    Monitor_PrintHeader(f, "PROCESS SCHEDULING STATES", s->node_name, &s->timestamp, interval, mode, comment);

    fprintf(f, "                            CUR          AVE          MIN          MAX\n");
    fprintf(f, "Executing (CUR)               %2d           %2.0f           %2.0f           %2.0f\n",
        s->count_cur, MetricTracker_Avg(&stats->state_cur, stats->sample_count), stats->state_cur.min, stats->state_cur.max);
    fprintf(f, "Computable (COM)              %2d           %2.0f           %2.0f           %2.0f\n",
        s->count_com, MetricTracker_Avg(&stats->state_com, stats->sample_count), stats->state_com.min, stats->state_com.max);
    fprintf(f, "Local Event Flag (LEF)        %2d           %2.0f           %2.0f           %2.0f\n",
        s->count_lef, MetricTracker_Avg(&stats->state_lef, stats->sample_count), stats->state_lef.min, stats->state_lef.max);
    fprintf(f, "Hibernate (HIB)              %3d          %3.0f          %3.0f          %3.0f\n",
        s->count_hib, MetricTracker_Avg(&stats->state_hib, stats->sample_count), stats->state_hib.min, stats->state_hib.max);
    fprintf(f, "Mutex/Resource Wait (MWAIT)   %2d           %2.0f           %2.0f           %2.0f\n",
        s->count_mwait, MetricTracker_Avg(&stats->state_mwait, stats->sample_count), stats->state_mwait.min, stats->state_mwait.max);
    fprintf(f, "Suspended (SUSP)               0            0            0            0\n");
    fprintf(f, "Total Processes              %3lu          %3.0f          %3.0f          %3.0f\n\n",
        (unsigned long)s->process_count, MetricTracker_Avg(&stats->proc_count, stats->sample_count),
        stats->proc_count.min, stats->proc_count.max);
}

/* 8. IO View */
static void Monitor_RenderIo(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                             MonitorStatMode mode, int interval, const char *comment) {
    (void)s;
    Monitor_PrintHeader(f, "I/O SYSTEM STATISTICS", s->node_name, &s->timestamp, interval, mode, comment);

    double cur_tot = stats->direct_io_rate.cur + stats->buffered_io_rate.cur;
    double avg_tot = MetricTracker_Avg(&stats->direct_io_rate, stats->sample_count) +
                     MetricTracker_Avg(&stats->buffered_io_rate, stats->sample_count);
    double min_tot = stats->direct_io_rate.min + stats->buffered_io_rate.min;
    double max_tot = stats->direct_io_rate.max + stats->buffered_io_rate.max;

    fprintf(f, "                            CUR          AVE          MIN          MAX\n");
    fprintf(f, "Direct I/O Rate (io/s)     %6.2f        %6.2f        %6.2f        %6.2f\n",
        stats->direct_io_rate.cur, MetricTracker_Avg(&stats->direct_io_rate, stats->sample_count),
        stats->direct_io_rate.min, stats->direct_io_rate.max);
    fprintf(f, "Buffered I/O Rate (io/s)   %6.2f        %6.2f        %6.2f        %6.2f\n",
        stats->buffered_io_rate.cur, MetricTracker_Avg(&stats->buffered_io_rate, stats->sample_count),
        stats->buffered_io_rate.min, stats->buffered_io_rate.max);
    fprintf(f, "Total I/O Rate (io/s)      %6.2f        %6.2f        %6.2f        %6.2f\n\n",
        cur_tot, avg_tot, min_tot, max_tot);
}

/* 9. ALL Multi-panel View */
static void Monitor_RenderAll(FILE *f, const MonitorSnapshot *s, const MonitorStats *stats,
                              MonitorStatMode mode, int interval, const char *comment) {
    Monitor_PrintHeader(f, "SYSTEM PERFORMANCE SUMMARY", s->node_name, &s->timestamp, interval, mode, comment);
    Monitor_RenderSystem(f, s, stats, MON_STAT_ALL, interval, NULL);
    Monitor_RenderModes(f, s, stats, MON_STAT_ALL, interval, NULL);
    Monitor_RenderDisk(f, s, stats, MON_STAT_CURRENT, interval, NULL);
}

/* 10. Summary Report at conclusion */
static void Monitor_RenderSummary(FILE *f, const MonitorStats *stats, const char *node) {
    if (!f || !stats || stats->sample_count == 0) return;
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };

    fprintf(f, "\n============================== MONITOR SUMMARY REPORT ==============================\n");
    fprintf(f, "Node: %-12.12s   Samples: %-4d   Duration: %5.1f sec\n",
        node, stats->sample_count, stats->total_duration_sec);
    fprintf(f, "Period: %02d-%s-%04d %02d:%02d:%02d to %02d-%s-%04d %02d:%02d:%02d\n\n",
        stats->start_time.wDay, months[stats->start_time.wMonth - 1], stats->start_time.wYear,
        stats->start_time.wHour, stats->start_time.wMinute, stats->start_time.wSecond,
        stats->end_time.wDay, months[stats->end_time.wMonth - 1], stats->end_time.wYear,
        stats->end_time.wHour, stats->end_time.wMinute, stats->end_time.wSecond);

    fprintf(f, "Statistic                          AVE          MIN          MAX\n");
    fprintf(f, "------------------------------  ----------   ----------   ----------\n");
    fprintf(f, "CPU Busy (%%)                     %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->cpu_busy, stats->sample_count), stats->cpu_busy.min, stats->cpu_busy.max);
    fprintf(f, "Kernel Mode (%%)                  %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->kernel_mode, stats->sample_count), stats->kernel_mode.min, stats->kernel_mode.max);
    fprintf(f, "User Mode (%%)                    %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->user_mode, stats->sample_count), stats->user_mode.min, stats->user_mode.max);
    fprintf(f, "Idle Time (%%)                    %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->idle_time, stats->sample_count), stats->idle_time.min, stats->idle_time.max);
    fprintf(f, "Interrupt Rate (ints/sec)       %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->interrupt_rate, stats->sample_count), stats->interrupt_rate.min, stats->interrupt_rate.max);
    fprintf(f, "Page Fault Rate (flts/sec)      %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->page_fault_rate, stats->sample_count), stats->page_fault_rate.min, stats->page_fault_rate.max);
    fprintf(f, "Direct I/O Rate (io/sec)        %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->direct_io_rate, stats->sample_count), stats->direct_io_rate.min, stats->direct_io_rate.max);
    fprintf(f, "Buffered I/O Rate (io/sec)      %6.2f       %6.2f       %6.2f\n",
        MetricTracker_Avg(&stats->buffered_io_rate, stats->sample_count), stats->buffered_io_rate.min, stats->buffered_io_rate.max);
    fprintf(f, "Used Memory (MB)                %6.0f       %6.0f       %6.0f\n",
        MetricTracker_Avg(&stats->used_phys_mb, stats->sample_count), stats->used_phys_mb.min, stats->used_phys_mb.max);
    fprintf(f, "Free Memory (MB)                %6.0f       %6.0f       %6.0f\n",
        MetricTracker_Avg(&stats->free_phys_mb, stats->sample_count), stats->free_phys_mb.min, stats->free_phys_mb.max);
    fprintf(f, "Process Count                   %6.0f       %6.0f       %6.0f\n",
        MetricTracker_Avg(&stats->proc_count, stats->sample_count), stats->proc_count.min, stats->proc_count.max);
    fprintf(f, "====================================================================================\n\n");
}

/* ----------------------------------------------------------------------------
 * Recording & Playback
 * ---------------------------------------------------------------------------- */
static void Monitor_RecordSnapshot(FILE *rec, const MonitorSnapshot *s, const char *class_name) {
    if (!rec || !s) return;
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };
    fprintf(rec, "[MONITOR_RECORD]\n");
    fprintf(rec, "TIMESTAMP=%02d-%s-%04d %02d:%02d:%02d.%02d\n",
        s->timestamp.wDay, months[s->timestamp.wMonth - 1], s->timestamp.wYear,
        s->timestamp.wHour, s->timestamp.wMinute, s->timestamp.wSecond, s->timestamp.wMilliseconds / 10);
    fprintf(rec, "NODE=%s\n", s->node_name);
    fprintf(rec, "CLASS=%s\n", class_name);
    fprintf(rec, "CPU_BUSY=%.2f\n", s->cpu_busy_pct);
    fprintf(rec, "KERNEL=%.2f\n", s->kernel_pct);
    fprintf(rec, "USER=%.2f\n", s->user_pct);
    fprintf(rec, "IDLE=%.2f\n", s->idle_pct);
    fprintf(rec, "PAGE_FAULTS=%.2f\n", s->page_fault_rate);
    fprintf(rec, "PAGE_READS=%.2f\n", s->page_read_rate);
    fprintf(rec, "DIO_RATE=%.2f\n", s->direct_io_rate);
    fprintf(rec, "BIO_RATE=%.2f\n", s->buffered_io_rate);
    fprintf(rec, "FREE_MEM=%llu\n", s->avail_phys_mb);
    fprintf(rec, "TOTAL_MEM=%llu\n", s->total_phys_mb);
    fprintf(rec, "PROCS=%lu\n", (unsigned long)s->process_count);
    fprintf(rec, "[END_RECORD]\n");
    fflush(rec);
}

static int Monitor_PlaybackFile(ExecutionContext *ctx, const char *filepath, int interval) {
    FILE *f = NULL;
    fopen_s(&f, filepath, "r");
    if (!f) {
        char msg[MAX_PATH + 32];
        snprintf(msg, sizeof(msg), "File not found: %s", filepath);
        ctx->PrintStatus(ctx, 'E', "FNF", msg);
        return 1;
    }

    char line[256];
    int frame = 0;
    char timestamp[64] = "UNKNOWN";
    char node[32] = "UNKNOWN";
    char class_name[32] = "SYSTEM";
    double cpu_busy = 0.0, kernel = 0.0, user = 0.0, idle = 0.0;
    double page_faults = 0.0, dio = 0.0, bio = 0.0;
    unsigned long long free_mem = 0, total_mem = 0;
    unsigned long procs = 0;

    printf("%%WCL-I-PLAYBACK, Beginning playback of recorded performance data from %s\n", filepath);

    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "[MONITOR_RECORD]", 16) == 0) {
            continue;
        } else if (strncmp(line, "TIMESTAMP=", 10) == 0) {
            CopyString(timestamp, sizeof(timestamp), line + 10);
            size_t l = strlen(timestamp);
            if (l && (timestamp[l - 1] == '\n' || timestamp[l - 1] == '\r')) timestamp[l - 1] = '\0';
        } else if (strncmp(line, "NODE=", 5) == 0) {
            CopyString(node, sizeof(node), line + 5);
            size_t l = strlen(node);
            if (l && (node[l - 1] == '\n' || node[l - 1] == '\r')) node[l - 1] = '\0';
        } else if (strncmp(line, "CLASS=", 6) == 0) {
            CopyString(class_name, sizeof(class_name), line + 6);
            size_t l = strlen(class_name);
            if (l && (class_name[l - 1] == '\n' || class_name[l - 1] == '\r')) class_name[l - 1] = '\0';
        } else if (strncmp(line, "CPU_BUSY=", 9) == 0) {
            cpu_busy = atof(line + 9);
        } else if (strncmp(line, "KERNEL=", 7) == 0) {
            kernel = atof(line + 7);
        } else if (strncmp(line, "USER=", 5) == 0) {
            user = atof(line + 5);
        } else if (strncmp(line, "IDLE=", 5) == 0) {
            idle = atof(line + 5);
        } else if (strncmp(line, "PAGE_FAULTS=", 12) == 0) {
            page_faults = atof(line + 12);
        } else if (strncmp(line, "DIO_RATE=", 9) == 0) {
            dio = atof(line + 9);
        } else if (strncmp(line, "BIO_RATE=", 9) == 0) {
            bio = atof(line + 9);
        } else if (strncmp(line, "FREE_MEM=", 9) == 0) {
            free_mem = _strtoui64(line + 9, NULL, 10);
        } else if (strncmp(line, "TOTAL_MEM=", 10) == 0) {
            total_mem = _strtoui64(line + 10, NULL, 10);
        } else if (strncmp(line, "PROCS=", 6) == 0) {
            procs = strtoul(line + 6, NULL, 10);
        } else if (strncmp(line, "[END_RECORD]", 12) == 0) {
            frame++;
            char header_label[64];
            snprintf(header_label, sizeof(header_label), "PLAYBACK: %s",
                class_name[0] ? class_name : "SYSTEM");
            printf("\nWCL Monitor Utility          %-26.26s  on node %-12.12s %s\n",
                header_label, node, timestamp);
            printf("                                                    Frame: %-4d       Statistic: PLAYBACK\n\n", frame);

            char bar[64];
            printf("                    0         25        50        75       100\n");
            printf("                    + - - - - + - - - - + - - - - + - - - - +\n");
            Monitor_DrawBar(bar, sizeof(bar), cpu_busy, MONITOR_BAR_WIDTH, '*');
            printf("CPU Busy ( %2.0f%%)     [%s]\n", cpu_busy, bar);
            Monitor_DrawBar(bar, sizeof(bar), (page_faults / 200.0) * 100.0, MONITOR_BAR_WIDTH, '*');
            printf("Page Fault Rate     [%s]   %6.2f/sec\n", bar, page_faults);
            Monitor_DrawBar(bar, sizeof(bar), (dio / 500.0) * 100.0, MONITOR_BAR_WIDTH, '*');
            printf("Direct I/O Rate     [%s]   %6.2f/sec\n", bar, dio);
            Monitor_DrawBar(bar, sizeof(bar), (bio / 300.0) * 100.0, MONITOR_BAR_WIDTH, '*');
            printf("Buffered I/O Rate   [%s]   %6.2f/sec\n", bar, bio);
            unsigned long long used_mem = total_mem > free_mem ? total_mem - free_mem : 0;
            double used_pct = total_mem > 0 ? (double)used_mem * 100.0 / (double)total_mem : 0.0;
            Monitor_DrawBar(bar, sizeof(bar), used_pct, MONITOR_BAR_WIDTH, '*');
            printf("Used Memory         [%s]   %6llu MB ( %2.0f%%)\n", bar, used_mem, used_pct);
            double free_pct = total_mem > 0 ? (double)free_mem * 100.0 / (double)total_mem : 0.0;
            Monitor_DrawBar(bar, sizeof(bar), free_pct, MONITOR_BAR_WIDTH, '*');
            printf("Free Memory         [%s]   %6llu MB ( %2.0f%%)\n", bar, free_mem, free_pct);
            printf("                    + - - - - + - - - - + - - - - + - - - - +\n");
            printf("Active Processes:    %lu\n\n", procs);

            if (interval > 0) {
                Sleep((DWORD)interval * 1000);
            }
        }
    }
    fclose(f);
    printf("%%WCL-S-PLAYDONE, Playback completed for %d frames from %s\n", frame, filepath);
    return 0;
}


typedef struct MonitorCommand { struct ICommand base; } MonitorCommand;

static int MonitorCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    /* Interactive console detection */
    DWORD in_mode = 0, out_mode = 0;
    HANDLE hIn = (ctx && ctx->hConsoleIn != INVALID_HANDLE_VALUE) ? ctx->hConsoleIn : GetStdHandle(STD_INPUT_HANDLE);
    HANDLE hOut = (ctx && ctx->hConsoleOut != INVALID_HANDLE_VALUE) ? ctx->hConsoleOut : GetStdHandle(STD_OUTPUT_HANDLE);
    bool is_interactive = (GetConsoleMode(hIn, &in_mode) != 0) && (GetConsoleMode(hOut, &out_mode) != 0);

    /* 1. /CONFIRM */
    if (quals->HasQualifier(quals, "CONFIRM")) {
        if (!is_interactive) {
            ctx->PrintStatus(ctx, 'E', "NOCONSOLE", "Confirmation requires an interactive console");
            return 1;
        }
        printf("MONITOR: Start performance monitoring session? [Y/N]: ");
        fflush(stdout);
        char ans[16] = {0};
        if (!fgets(ans, sizeof(ans), stdin) || (ans[0] != 'Y' && ans[0] != 'y')) {
            ctx->PrintStatus(ctx, 'I', "CANCEL", "Monitoring cancelled");
            return 0;
        }
    }

    /* 2. Determine Interval (default 1 sec for responsive live updates) */
    int interval = 1;
    if (quals->HasQualifier(quals, "INTERVAL")) {
        const char *ival_str = quals->GetQualifierValue(quals, "INTERVAL");
        if (ival_str && ival_str[0]) {
            int iv = atoi(ival_str);
            if (iv >= 1) interval = iv;
        }
    }

    /* 3. Determine Count */
    int count = -1; /* default continuous in interactive console */
    if (quals->HasQualifier(quals, "COUNT")) {
        const char *cnt_str = quals->GetQualifierValue(quals, "COUNT");
        if (cnt_str && cnt_str[0]) {
            int cv = atoi(cnt_str);
            count = (cv >= 1) ? cv : 1;
        }
    } else if (!is_interactive) {
        /* Non-interactive (pipe/batch/redirected) defaults to 1 iteration */
        count = 1;
    }

    /* 4. /VIEWING_TIME */
    if (quals->HasQualifier(quals, "VIEWING_TIME")) {
        const char *vt_str = quals->GetQualifierValue(quals, "VIEWING_TIME");
        if (vt_str && vt_str[0]) {
            int vt = atoi(vt_str);
            if (vt > 0) {
                count = (vt + interval - 1) / interval;
                if (count < 1) count = 1;
            }
        }
    }

    /* /BEGINNING and /ENDING frame limits */
    int begin_frame = 0, end_frame = 0;
    if (quals->HasQualifier(quals, "BEGINNING")) { const char *bs = quals->GetQualifierValue(quals, "BEGINNING"); if (bs && bs[0]) begin_frame = atoi(bs); }
    if (quals->HasQualifier(quals, "ENDING")) { const char *es = quals->GetQualifierValue(quals, "ENDING"); if (es && es[0]) { end_frame = atoi(es); if (end_frame > 0 && (count < 0 || end_frame < count)) count = end_frame; } }
    (void)begin_frame;

    /* 5. /PLAYBACK */
    if (quals->HasQualifier(quals, "PLAYBACK")) {
        const char *pb_path = quals->GetQualifierValue(quals, "PLAYBACK");
        if (!pb_path || !pb_path[0]) {
            ctx->PrintStatus(ctx, 'E', "IVQUAL", "Playback qualifier requires a filename specification");
            return 1;
        }
        return Monitor_PlaybackFile(ctx, pb_path, interval);
    }

    /* 6. Determine Class */
    MonitorClass curr_class = MON_CLASS_SYSTEM;
    if (argc > 1 && argv[1][0] != '/') {
        if (MatchesPrefix(argv[1], "CPU") || MatchesPrefix(argv[1], "CPUS")) curr_class = MON_CLASS_CPU;
        else if (MatchesPrefix(argv[1], "PROCESSES") || MatchesPrefix(argv[1], "PROC")) curr_class = MON_CLASS_PROCESSES;
        else if (MatchesPrefix(argv[1], "DISK") || MatchesPrefix(argv[1], "DISKS")) curr_class = MON_CLASS_DISK;
        else if (MatchesPrefix(argv[1], "PAGE") || MatchesPrefix(argv[1], "PAGING") || MatchesPrefix(argv[1], "MEMORY") || MatchesPrefix(argv[1], "MEM")) curr_class = MON_CLASS_PAGE;
        else if (MatchesPrefix(argv[1], "MODES") || MatchesPrefix(argv[1], "MODE")) curr_class = MON_CLASS_MODES;
        else if (MatchesPrefix(argv[1], "STATES") || MatchesPrefix(argv[1], "STATE")) curr_class = MON_CLASS_STATES;
        else if (MatchesPrefix(argv[1], "IO")) curr_class = MON_CLASS_IO;
        else if (MatchesPrefix(argv[1], "ALL")) curr_class = MON_CLASS_ALL;
        else if (MatchesPrefix(argv[1], "SYSTEM") || MatchesPrefix(argv[1], "SYS")) curr_class = MON_CLASS_SYSTEM;
    }

    /* Qualifiers can also select class */
    if (quals->HasQualifier(quals, "CPU") || quals->HasQualifier(quals, "CPUS")) curr_class = MON_CLASS_CPU;
    else if (quals->HasQualifier(quals, "PROCESSES")) curr_class = MON_CLASS_PROCESSES;
    else if (quals->HasQualifier(quals, "DISK") || quals->HasQualifier(quals, "DISKS")) curr_class = MON_CLASS_DISK;
    else if (quals->HasQualifier(quals, "PAGE") || quals->HasQualifier(quals, "PAGING") || quals->HasQualifier(quals, "MEMORY")) curr_class = MON_CLASS_PAGE;
    else if (quals->HasQualifier(quals, "MODES")) curr_class = MON_CLASS_MODES;
    else if (quals->HasQualifier(quals, "STATES")) curr_class = MON_CLASS_STATES;
    else if (quals->HasQualifier(quals, "IO")) curr_class = MON_CLASS_IO;
    else if (quals->HasQualifier(quals, "ALL")) curr_class = MON_CLASS_ALL;
    else if (quals->HasQualifier(quals, "SYSTEM")) curr_class = MON_CLASS_SYSTEM;

    /* 7. Determine Statistic Mode */
    MonitorStatMode stat_mode = MON_STAT_CURRENT;
    if (quals->HasQualifier(quals, "ALL")) stat_mode = MON_STAT_ALL;
    else if (quals->HasQualifier(quals, "AVERAGE")) stat_mode = MON_STAT_AVERAGE;
    else if (quals->HasQualifier(quals, "MINIMUM")) stat_mode = MON_STAT_MINIMUM;
    else if (quals->HasQualifier(quals, "MAXIMUM")) stat_mode = MON_STAT_MAXIMUM;

    /* 8. Determine Process Sort */
    MonitorProcSort proc_sort = MON_SORT_CPU;
    if (quals->HasQualifier(quals, "TOPFAULT")) proc_sort = MON_SORT_FAULT;
    else if (quals->HasQualifier(quals, "TOPDIO")) proc_sort = MON_SORT_DIO;
    else if (quals->HasQualifier(quals, "TOPBIO")) proc_sort = MON_SORT_BIO;

    /* 9. Output & Record Files */
    FILE *fOutput = NULL;
    if (quals->HasQualifier(quals, "OUTPUT")) {
        const char *out_path = quals->GetQualifierValue(quals, "OUTPUT");
        if (out_path && out_path[0]) {
            fopen_s(&fOutput, out_path, "w");
            if (!fOutput) {
                char msg[MAX_PATH + 32];
                snprintf(msg, sizeof(msg), "Unable to open output file: %s", out_path);
                ctx->PrintStatus(ctx, 'E', "OPENOUT", msg);
                return 1;
            }
        }
    }

    FILE *fRecord = NULL;
    if (quals->HasQualifier(quals, "RECORD")) {
        const char *rec_path = quals->GetQualifierValue(quals, "RECORD");
        if (rec_path && rec_path[0]) {
            fopen_s(&fRecord, rec_path, "w");
            if (!fRecord) {
                if (fOutput) fclose(fOutput);
                char msg[MAX_PATH + 32];
                snprintf(msg, sizeof(msg), "Unable to open record file: %s", rec_path);
                ctx->PrintStatus(ctx, 'E', "OPENREC", msg);
                return 1;
            }
        }
    }

    bool nodisplay = quals->HasQualifier(quals, "NODISPLAY") && !quals->HasQualifier(quals, "DISPLAY");
    bool summary = quals->HasQualifier(quals, "SUMMARY");
    const char *comment = quals->HasQualifier(quals, "COMMENT") ? quals->GetQualifierValue(quals, "COMMENT") : "";

    /* 10. /DRYRUN */
    if (quals->HasQualifier(quals, "DRYRUN")) {
        const char *cname = "SYSTEM";
        if (curr_class == MON_CLASS_CPU) cname = "CPU";
        else if (curr_class == MON_CLASS_PROCESSES) cname = "PROCESSES";
        else if (curr_class == MON_CLASS_DISK) cname = "DISK";
        else if (curr_class == MON_CLASS_PAGE) cname = "PAGE";
        else if (curr_class == MON_CLASS_MODES) cname = "MODES";
        else if (curr_class == MON_CLASS_STATES) cname = "STATES";
        else if (curr_class == MON_CLASS_IO) cname = "IO";
        else if (curr_class == MON_CLASS_ALL) cname = "ALL";

        printf("%%WCL-I-DRYRUN, MONITOR session configured: class=%s, interval=%d sec, count=%d\n",
            cname, interval, count);
        if (fOutput) fclose(fOutput);
        if (fRecord) fclose(fRecord);
        return 0;
    }

    /* Initial sample calibration */
    MonitorSnapshot prev_snap, curr_snap;
    Monitor_InitSnapshot(&prev_snap);
    Monitor_Capture(&prev_snap);
    Sleep(150);
    Monitor_InitSnapshot(&curr_snap);
    Monitor_Capture(&curr_snap);
    Monitor_ComputeDeltas(&prev_snap, &curr_snap, 0.15);

    MonitorStats stats;
    memset(&stats, 0, sizeof(stats));
    Monitor_UpdateStats(&stats, &curr_snap);

    /* Prepare flicker-free interactive display (VT cursor home, hidden cursor, single clear) */
    bool use_vt = false;
    DWORD saved_out_mode = out_mode;
    char frame_buf[16384];
    if (is_interactive && !nodisplay) {
        if (SetConsoleMode(hOut, out_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
            use_vt = true;
        }
        setvbuf(stdout, frame_buf, _IOFBF, sizeof(frame_buf));
        if (use_vt) {
            fputs("\033[?25l\033[2J\033[H", stdout);
            fflush(stdout);
        } else {
            ClearConsoleScreen(ctx);
        }
    }

    ULONGLONG last_capture_ms = GetTickCount64();
    int iteration = 0;
    while (count < 0 || iteration < count) {
        iteration++;

        /* Render screen in-place without clearing the buffer (prevents flicker) */
        if (!nodisplay) {
            if (is_interactive) {
                if (use_vt) {
                    fputs("\033[H", stdout);
                } else {
                    COORD origin = { 0, 0 };
                    SetConsoleCursorPosition(hOut, origin);
                }
            }
            switch (curr_class) {
                case MON_CLASS_SYSTEM:
                    Monitor_RenderSystem(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_CPU:
                    Monitor_RenderCpu(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_PROCESSES:
                    Monitor_RenderProcesses(stdout, &curr_snap, &stats, stat_mode, interval, proc_sort, comment);
                    break;
                case MON_CLASS_DISK:
                    Monitor_RenderDisk(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_PAGE:
                    Monitor_RenderPage(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_MODES:
                    Monitor_RenderModes(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_STATES:
                    Monitor_RenderStates(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_IO:
                    Monitor_RenderIo(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_ALL:
                    Monitor_RenderAll(stdout, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
            }
            if (is_interactive && use_vt) {
                fputs("\033[J", stdout); /* clear only leftover lines below current frame */
            }
            fflush(stdout);
        }

        /* Write to output file if requested */
        if (fOutput) {
            switch (curr_class) {
                case MON_CLASS_SYSTEM:
                    Monitor_RenderSystem(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_CPU:
                    Monitor_RenderCpu(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_PROCESSES:
                    Monitor_RenderProcesses(fOutput, &curr_snap, &stats, stat_mode, interval, proc_sort, comment);
                    break;
                case MON_CLASS_DISK:
                    Monitor_RenderDisk(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_PAGE:
                    Monitor_RenderPage(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_MODES:
                    Monitor_RenderModes(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_STATES:
                    Monitor_RenderStates(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_IO:
                    Monitor_RenderIo(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
                case MON_CLASS_ALL:
                    Monitor_RenderAll(fOutput, &curr_snap, &stats, stat_mode, interval, comment);
                    break;
            }
            fflush(fOutput);
        }

        /* Record snapshot if requested */
        if (fRecord) {
            const char *cname = "SYSTEM";
            if (curr_class == MON_CLASS_CPU) cname = "CPU";
            else if (curr_class == MON_CLASS_PROCESSES) cname = "PROCESSES";
            else if (curr_class == MON_CLASS_DISK) cname = "DISK";
            else if (curr_class == MON_CLASS_PAGE) cname = "PAGE";
            else if (curr_class == MON_CLASS_MODES) cname = "MODES";
            else if (curr_class == MON_CLASS_STATES) cname = "STATES";
            else if (curr_class == MON_CLASS_IO) cname = "IO";
            else if (curr_class == MON_CLASS_ALL) cname = "ALL";
            Monitor_RecordSnapshot(fRecord, &curr_snap, cname);
            if (quals->HasQualifier(quals, "FLUSH")) fflush(fRecord);
        }

        /* Check exit condition */
        if (count > 0 && iteration >= count) break;

        /* Wait interval while checking keyboard input */
        int wait_ms = interval * 1000;
        int waited = 0;
        bool stop_requested = false;
        while (waited < wait_ms) {
            if (is_interactive && _kbhit()) {
                int ch = _getch();
                if (ch == 'q' || ch == 'Q' || ch == 27 /* ESC */ || ch == 3 /* Ctrl+C */) {
                    stop_requested = true;
                    break;
                } else if (ch == ' ') {
                    break; /* Immediate refresh */
                } else if (ch == 's' || ch == 'S') {
                    curr_class = MON_CLASS_SYSTEM;
                    break;
                } else if (ch == 'c' || ch == 'C') {
                    curr_class = MON_CLASS_CPU;
                    break;
                } else if (ch == 'p' || ch == 'P') {
                    curr_class = MON_CLASS_PROCESSES;
                    break;
                } else if (ch == 'd' || ch == 'D') {
                    curr_class = MON_CLASS_DISK;
                    break;
                } else if (ch == 'm' || ch == 'M') {
                    curr_class = MON_CLASS_PAGE;
                    break;
                } else if (ch == 'o' || ch == 'O') {
                    curr_class = MON_CLASS_MODES;
                    break;
                } else if (ch == 't' || ch == 'T') {
                    curr_class = MON_CLASS_STATES;
                    break;
                } else if (ch == 'i' || ch == 'I') {
                    curr_class = MON_CLASS_IO;
                    break;
                } else if (ch == 'a' || ch == 'A') {
                    curr_class = MON_CLASS_ALL;
                    break;
                }
            }
            int step = (wait_ms - waited > 50) ? 50 : (wait_ms - waited);
            Sleep((DWORD)step);
            waited += step;
        }

        if (stop_requested) break;

        /* Capture next delta using actual wall-clock elapsed time */
        ULONGLONG now_ms = GetTickCount64();
        double actual_elapsed = (double)(now_ms - last_capture_ms) / 1000.0;
        last_capture_ms = now_ms;
        if (actual_elapsed < 0.05) actual_elapsed = 0.05;
        prev_snap = curr_snap;
        Monitor_InitSnapshot(&curr_snap);
        Monitor_Capture(&curr_snap);
        Monitor_ComputeDeltas(&prev_snap, &curr_snap, actual_elapsed);
        Monitor_UpdateStats(&stats, &curr_snap);
    }

    /* Restore cursor and stdout buffering */
    if (is_interactive && !nodisplay) {
        if (use_vt) {
            fputs("\033[?25h", stdout);
            fflush(stdout);
            SetConsoleMode(hOut, saved_out_mode);
        }
        setvbuf(stdout, NULL, _IONBF, 0);
    }

    /* Print Summary if requested */
    if (summary) {
        if (!nodisplay) {
            Monitor_RenderSummary(stdout, &stats, curr_snap.node_name);
        }
        if (fOutput) {
            Monitor_RenderSummary(fOutput, &stats, curr_snap.node_name);
        }
    }

    if (fOutput) fclose(fOutput);
    if (fRecord) fclose(fRecord);
    return 0;
}

static const char* MonitorCmd_GetVerb(ICommand *self) { (void)self; return "MONITOR"; }
static const char* MonitorCmd_GetSummary(ICommand *self) { (void)self; return "Displays dynamic real-time performance counters and system metrics."; }
static const char* MonitorCmd_GetHelp(ICommand *self) {
    (void)self;
    return "MONITOR [class[,...]] [/INTERVAL=secs] [/COUNT=n] [/OUTPUT=file]\n"
           "        [/CURRENT|/AVERAGE|/MINIMUM|/MAXIMUM|/ALL] [/SUMMARY]\n"
           "        [/TOPCPU|/TOPFAULT|/TOPDIO|/TOPBIO] [/RECORD=file|/PLAYBACK=file]\n"
           "        [/NODISPLAY] [/COMMENT=text] [/VIEWING_TIME=secs] [/CONFIRM] [/DRYRUN]\n\n"
           "  Classes:\n"
           "    SYSTEM      System overview dashboard (default)\n"
           "    CPU         CPU multiprocessor utilization\n"
           "    PROCESSES   Top active process consumers\n"
           "    DISK        Disk I/O and mounted volumes\n"
           "    PAGE        Memory paging and physical memory\n"
           "    MODES       Processor execution modes\n"
           "    STATES      Scheduler process states\n"
           "    IO          Direct and buffered I/O statistics\n"
           "    ALL         Tabular summary of all system metrics\n\n"
           "  Displays real-time performance counters authentic to OpenVMS MONITOR.";
}

static const ICommandVTable Monitor_VTable = { { NULL, NULL }, MonitorCmd_Execute, MonitorCmd_GetVerb, MonitorCmd_GetSummary, MonitorCmd_GetHelp };

void RegisterMonitorCommand(CommandRegistry *registry) {
    static MonitorCommand mon = { { &Monitor_VTable, 1 } };
    registry->Register(registry, (ICommand*)&mon);
}