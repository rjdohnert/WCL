#define _CRT_SECURE_NO_WARNINGS
#include "sysinfo_native.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <lm.h>
#include <wtsapi32.h>
#include <psapi.h>
#include <powrprof.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <wlanapi.h>
#include <taskschd.h>
#include <ole2.h>
#include <oleauto.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <bluetoothapis.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "bthprops.lib")

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "wlanapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "taskschd.lib")

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "netapi32.lib")
#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")

/* Helpers */
static void SI_PrintErr(ExecutionContext *ctx, const char *code, const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    ctx->PrintStatus(ctx, 'E', code, msg);
}

static int SI_GetTopLimit(QualifierList *quals, int default_top) {
    if (!quals) return default_top;
    if (quals->HasQualifier(quals, "FULL")) return 0;
    const char *v = GetQualifierValueByPrefix(quals, "TOP");
    if (v && v[0]) return atoi(v);
    return default_top;
}

static bool SI_ContainsCI(const char *hay, const char *needle) {
    if (!needle || !needle[0]) return true;
    if (!hay) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; ++p) {
        if (_strnicmp(p, needle, nlen) == 0) return true;
    }
    return false;
}

static void SI_GetHostsPath(char *out, size_t out_size) {
    char sysdir[MAX_PATH] = "C:\\Windows\\System32";
    GetSystemDirectoryA(sysdir, sizeof(sysdir));
    snprintf(out, out_size, "%s\\drivers\\etc\\hosts", sysdir);
}

static bool SI_ConfirmAction(ExecutionContext *ctx, QualifierList *quals, const char *prompt) {
    if (!quals || !quals->HasQualifier(quals, "CONFIRM")) return true;
    return ConfirmMutation(ctx, "Set", prompt) > 0;
}

/* -------------------------------------------------------------------------
 * 1. SHOW STARTUP (Registry Run / RunOnce + Startup folders)
 * ------------------------------------------------------------------------- */
static void SI_DumpRunKey(HKEY root, const char *root_name, const char *subkey, int *total) {
    HKEY hk = NULL;
    if (RegOpenKeyExA(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return;
    DWORD idx = 0;
    char name[256];
    BYTE data[1024];
    for (;;) {
        DWORD nlen = sizeof(name), dlen = sizeof(data) - 1, type = 0;
        LONG rc = RegEnumValueA(hk, idx++, name, &nlen, NULL, &type, data, &dlen);
        if (rc != ERROR_SUCCESS) break;
        if (type == REG_SZ || type == REG_EXPAND_SZ) {
            data[dlen] = '\0';
            const char *scope = (root == HKEY_CURRENT_USER) ? "HKCU" : "HKLM";
            const char *tag = strstr(subkey, "RunOnce") ? "RunOnce" :
                              strstr(subkey, "WOW6432Node") ? "Run(32)" : "Run";
            printf("  %-5s %-8s %-26.26s %s\n", scope, tag, name, (char*)data);
            (*total)++;
        }
    }
    (void)root_name;
    RegCloseKey(hk);
}

static void SI_DumpStartupFolder(int csidl, const char *scope, int *total) {
    char dir[MAX_PATH] = "";
    if (!SHGetSpecialFolderPathA(NULL, dir, csidl, FALSE) || !dir[0]) return;
    char pat[MAX_PATH];
    snprintf(pat, sizeof(pat), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (_stricmp(fd.cFileName, "desktop.ini") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        printf("  %-5s %-8s %-26.26s %s\\%s\n", scope, "Folder", fd.cFileName, dir, fd.cFileName);
        (*total)++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

int SysInfo_ShowStartup(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    int total = 0;
    printf("\nStartup Commands:\n");
    printf("  %-5s %-8s %-26s %s\n", "Scope", "Source", "Name", "Command / Path");
    printf("  %-5s %-8s %-26s %s\n", "-----", "--------", "--------------------------", "------------------------------------");
    SI_DumpRunKey(HKEY_CURRENT_USER, "HKCU", "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", &total);
    SI_DumpRunKey(HKEY_CURRENT_USER, "HKCU", "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce", &total);
    SI_DumpRunKey(HKEY_LOCAL_MACHINE, "HKLM", "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", &total);
    SI_DumpRunKey(HKEY_LOCAL_MACHINE, "HKLM", "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce", &total);
    SI_DumpRunKey(HKEY_LOCAL_MACHINE, "HKLM", "SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Run", &total);
    SI_DumpStartupFolder(CSIDL_STARTUP, "USER", &total);
    SI_DumpStartupFolder(CSIDL_COMMON_STARTUP, "ALL", &total);
    printf("\nTotal: %d startup entry(ies)\n\n", total);
    return 0;
}

/* -------------------------------------------------------------------------
 * 2. SHOW SOFTWARE (Registry Uninstall keys, 64-bit + WOW6432Node + HKCU)
 * ------------------------------------------------------------------------- */
typedef struct SoftwareItem {
    char name[160];
    char version[48];
    char publisher[96];
} SoftwareItem;

static int SI_CmpSoftware(const void *a, const void *b) {
    return _stricmp(((const SoftwareItem*)a)->name, ((const SoftwareItem*)b)->name);
}

static void SI_ReadRegStr(HKEY hk, const char *val, char *out, size_t out_size) {
    out[0] = '\0';
    DWORD type = 0, len = (DWORD)(out_size - 1);
    if (RegQueryValueExA(hk, val, NULL, &type, (LPBYTE)out, &len) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        out[len] = '\0';
    } else {
        out[0] = '\0';
    }
}

static void SI_ScanUninstall(HKEY root, const char *subkey, const char *filter, SoftwareItem **list, size_t *count, size_t *cap) {
    HKEY hk = NULL;
    if (RegOpenKeyExA(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return;
    DWORD idx = 0;
    char sname[256];
    for (;;) {
        DWORD slen = sizeof(sname);
        if (RegEnumKeyExA(hk, idx++, sname, &slen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        HKEY sk = NULL;
        if (RegOpenKeyExA(hk, sname, 0, KEY_READ, &sk) != ERROR_SUCCESS) continue;
        char dname[160], ver[48], pub[96];
        SI_ReadRegStr(sk, "DisplayName", dname, sizeof(dname));
        if (dname[0] && SI_ContainsCI(dname, filter)) {
            SI_ReadRegStr(sk, "DisplayVersion", ver, sizeof(ver));
            SI_ReadRegStr(sk, "Publisher", pub, sizeof(pub));
            /* Deduplicate by DisplayName + Version */
            bool dup = false;
            for (size_t i = 0; i < *count; ++i) {
                if (_stricmp((*list)[i].name, dname) == 0 && _stricmp((*list)[i].version, ver) == 0) {
                    dup = true; break;
                }
            }
            if (!dup) {
                if (*count >= *cap) {
                    size_t nc = (*cap) ? (*cap) * 2 : 128;
                    SoftwareItem *tmp = (SoftwareItem*)realloc(*list, nc * sizeof(SoftwareItem));
                    if (!tmp) { RegCloseKey(sk); break; }
                    *list = tmp; *cap = nc;
                }
                CopyString((*list)[*count].name, sizeof((*list)[0].name), dname);
                CopyString((*list)[*count].version, sizeof((*list)[0].version), ver[0] ? ver : "-");
                CopyString((*list)[*count].publisher, sizeof((*list)[0].publisher), pub[0] ? pub : "-");
                (*count)++;
            }
        }
        RegCloseKey(sk);
    }
    RegCloseKey(hk);
}

int SysInfo_ShowSoftware(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx;
    const char *filter = (argc > 2 && argv[2][0] != '/') ? argv[2] : GetQualifierValueByPrefix(quals, "FILTER");
    int top_n = SI_GetTopLimit(quals, 40);
    SoftwareItem *list = NULL;
    size_t count = 0, cap = 0;
    SI_ScanUninstall(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", filter, &list, &count, &cap);
    SI_ScanUninstall(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", filter, &list, &count, &cap);
    SI_ScanUninstall(HKEY_CURRENT_USER, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", filter, &list, &count, &cap);
    if (count > 1) qsort(list, count, sizeof(SoftwareItem), SI_CmpSoftware);
    size_t show = (top_n > 0 && (size_t)top_n < count) ? (size_t)top_n : count;
    printf("\nInstalled Software (%zu of %zu matching):\n", show, count);
    printf("  %-42s %-18s %s\n", "Name", "Version", "Publisher");
    printf("  %-42s %-18s %s\n", "------------------------------------------", "------------------", "-------------------------");
    for (size_t i = 0; i < show; ++i) {
        printf("  %-42.42s %-18.18s %.30s\n", list[i].name, list[i].version, list[i].publisher);
    }
    printf("\nTotal: %zu package(s)\n\n", count);
    free(list);
    return 0;
}

/* -------------------------------------------------------------------------
 * 3. SHOW HOTFIX (CBS Packages Registry)
 * ------------------------------------------------------------------------- */
static int SI_CmpKb(const void *a, const void *b) {
    return _stricmp((const char*)b, (const char*)a);
}

int SysInfo_ShowHotfix(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv;
    int top_n = SI_GetTopLimit(quals, 25);
    HKEY hk = NULL;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
            "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\Packages",
            0, KEY_READ, &hk) != ERROR_SUCCESS) {
        SI_PrintErr(ctx, "REGFAIL", "Unable to open CBS Packages registry key");
        return 1;
    }
    char (*kbs)[32] = NULL;
    size_t count = 0, cap = 0;
    DWORD idx = 0;
    char sname[512];
    for (;;) {
        DWORD slen = sizeof(sname);
        if (RegEnumKeyExA(hk, idx++, sname, &slen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        const char *kb = NULL;
        for (const char *p = sname; *p; ++p) {
            if (_strnicmp(p, "KB", 2) == 0 && isdigit((unsigned char)p[2])) { kb = p; break; }
        }
        if (!kb) continue;
        char kbid[32] = "";
        size_t k = 0;
        kbid[k++] = 'K'; kbid[k++] = 'B';
        const char *q = kb + 2;
        while (*q && isdigit((unsigned char)*q) && k < sizeof(kbid) - 1) kbid[k++] = *q++;
        kbid[k] = '\0';
        if (k < 6) continue;
        bool dup = false;
        for (size_t i = 0; i < count; ++i) {
            if (_stricmp(kbs[i], kbid) == 0) { dup = true; break; }
        }
        if (!dup) {
            if (count >= cap) {
                size_t nc = cap ? cap * 2 : 64;
                char (*tmp)[32] = (char(*)[32])realloc(kbs, nc * sizeof(*kbs));
                if (!tmp) break;
                kbs = tmp; cap = nc;
            }
            CopyString(kbs[count++], sizeof(kbs[0]), kbid);
        }
    }
    RegCloseKey(hk);
    if (count > 1) qsort(kbs, count, sizeof(*kbs), SI_CmpKb);
    size_t show = (top_n > 0 && (size_t)top_n < count) ? (size_t)top_n : count;
    printf("\nInstalled Windows Hotfixes / KBs (%zu of %zu):\n", show, count);
    for (size_t i = 0; i < show; ++i) {
        printf("  %s\n", kbs[i]);
    }
    printf("\nTotal: %zu unique KB package(s)\n\n", count);
    free(kbs);
    return 0;
}

/* -------------------------------------------------------------------------
 * 4. SHOW DNS (GetAdaptersAddresses DNS server list)
 * ------------------------------------------------------------------------- */
static void SI_FormatSockAddr(const SOCKADDR *sa, char *out, size_t out_size) {
    out[0] = '\0';
    if (!sa) return;
    if (sa->sa_family == AF_INET) {
        inet_ntop(AF_INET, &((const SOCKADDR_IN*)sa)->sin_addr, out, (DWORD)out_size);
    } else if (sa->sa_family == AF_INET6) {
        inet_ntop(AF_INET6, &((const SOCKADDR_IN6*)sa)->sin6_addr, out, (DWORD)out_size);
    }
}

int SysInfo_ShowDns(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv; (void)quals;
    ULONG size = 16384;
    PIP_ADAPTER_ADDRESSES addrs = (PIP_ADAPTER_ADDRESSES)malloc(size);
    if (!addrs) return 1;
    ULONG rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, NULL, addrs, &size);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        free(addrs);
        addrs = (PIP_ADAPTER_ADDRESSES)malloc(size);
        if (!addrs) return 1;
        rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, NULL, addrs, &size);
    }
    if (rc != NO_ERROR) {
        free(addrs);
        SI_PrintErr(ctx, "DNSFAIL", "GetAdaptersAddresses failed (error %lu)", rc);
        return 1;
    }
    printf("\nDNS Servers by Network Adapter:\n");
    printf("  %-26s %-6s %s\n", "Adapter", "State", "DNS Servers");
    printf("  %-26s %-6s %s\n", "--------------------------", "------", "------------------------------------");
    int adapters = 0;
    for (PIP_ADAPTER_ADDRESSES a = addrs; a; a = a->Next) {
        if (!a->FirstDnsServerAddress) continue;
        char fname[128] = "";
        WideCharToMultiByte(CP_ACP, 0, a->FriendlyName, -1, fname, sizeof(fname), NULL, NULL);
        const char *st = (a->OperStatus == IfOperStatusUp) ? "Up" : "Down";
        char dns_list[256] = "";
        for (PIP_ADAPTER_DNS_SERVER_ADDRESS d = a->FirstDnsServerAddress; d; d = d->Next) {
            char ip[64];
            SI_FormatSockAddr(d->Address.lpSockaddr, ip, sizeof(ip));
            if (ip[0]) {
                if (dns_list[0]) strncat(dns_list, ", ", sizeof(dns_list) - strlen(dns_list) - 1);
                strncat(dns_list, ip, sizeof(dns_list) - strlen(dns_list) - 1);
            }
        }
        printf("  %-26.26s %-6s %s\n", fname, st, dns_list[0] ? dns_list : "(none)");
        adapters++;
    }
    printf("\nTotal: %d adapter(s) with DNS entries\n\n", adapters);
    free(addrs);
    return 0;
}

/* -------------------------------------------------------------------------
 * 5. SHOW ROUTES (GetIpForwardTable2 - IPv4 + IPv6)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowRoutes(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv;
    int top_n = SI_GetTopLimit(quals, 30);
    PMIB_IPFORWARD_TABLE2 table = NULL;
    DWORD rc = GetIpForwardTable2(AF_UNSPEC, &table);
    if (rc != NO_ERROR || !table) {
        SI_PrintErr(ctx, "ROUTEFAIL", "GetIpForwardTable2 failed (error %lu)", rc);
        return 1;
    }
    ULONG show = (top_n > 0 && (ULONG)top_n < table->NumEntries) ? (ULONG)top_n : table->NumEntries;
    printf("\nIP Routing Table (%lu of %lu routes):\n", show, table->NumEntries);
    printf("  %-28s %-24s %-8s %s\n", "Destination Prefix", "Next Hop", "Metric", "IfIndex");
    printf("  %-28s %-24s %-8s %s\n", "----------------------------", "------------------------", "--------", "-------");
    for (ULONG i = 0; i < show; ++i) {
        MIB_IPFORWARD_ROW2 *r = &table->Table[i];
        char dst[64] = "", nh[64] = "", pfx[80] = "";
        SI_FormatSockAddr((const SOCKADDR*)&r->DestinationPrefix.Prefix, dst, sizeof(dst));
        SI_FormatSockAddr((const SOCKADDR*)&r->NextHop, nh, sizeof(nh));
        snprintf(pfx, sizeof(pfx), "%s/%u", dst, (unsigned)r->DestinationPrefix.PrefixLength);
        printf("  %-28.28s %-24.24s %-8lu %lu\n",
            pfx, nh[0] ? nh : "On-link", (unsigned long)r->Metric, (unsigned long)r->InterfaceIndex);
    }
    printf("\nTotal: %lu route(s)\n\n", table->NumEntries);
    FreeMibTable(table);
    return 0;
}

/* -------------------------------------------------------------------------
 * 6. SHOW ARP (GetIpNetTable2 - IPv4 + IPv6 neighbor cache)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowArp(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv;
    int top_n = SI_GetTopLimit(quals, 30);
    PMIB_IPNET_TABLE2 table = NULL;
    DWORD rc = GetIpNetTable2(AF_UNSPEC, &table);
    if (rc != NO_ERROR || !table) {
        SI_PrintErr(ctx, "ARPFAIL", "GetIpNetTable2 failed (error %lu)", rc);
        return 1;
    }
    printf("\nNeighbor / ARP Cache:\n");
    printf("  %-28s %-19s %-12s %s\n", "IP Address", "MAC Address", "State", "IfIndex");
    printf("  %-28s %-19s %-12s %s\n", "----------------------------", "-------------------", "------------", "-------");
    ULONG shown = 0;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        MIB_IPNET_ROW2 *r = &table->Table[i];
        if (r->State == NlnsUnreachable) continue;
        if (top_n > 0 && shown >= (ULONG)top_n) break;
        char ip[64] = "", mac[32] = "-";
        SI_FormatSockAddr((const SOCKADDR*)&r->Address, ip, sizeof(ip));
        if (r->PhysicalAddressLength == 6) {
            snprintf(mac, sizeof(mac), "%02X-%02X-%02X-%02X-%02X-%02X",
                r->PhysicalAddress[0], r->PhysicalAddress[1], r->PhysicalAddress[2],
                r->PhysicalAddress[3], r->PhysicalAddress[4], r->PhysicalAddress[5]);
        }
        const char *st = (r->State == NlnsReachable) ? "Reachable" :
                         (r->State == NlnsStale) ? "Stale" :
                         (r->State == NlnsPermanent) ? "Permanent" :
                         (r->State == NlnsProbe) ? "Probe" : "Other";
        printf("  %-28.28s %-19s %-12s %lu\n", ip, mac, st, (unsigned long)r->InterfaceIndex);
        shown++;
    }
    printf("\nShown: %lu active neighbor(s) (%lu total entries)\n\n", shown, table->NumEntries);
    FreeMibTable(table);
    return 0;
}

/* -------------------------------------------------------------------------
 * 7. SHOW SHARES (NetShareEnum)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowShares(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv; (void)quals;
    PSHARE_INFO_2 buf = NULL;
    DWORD read = 0, total = 0, resume = 0;
    NET_API_STATUS rc = NetShareEnum(NULL, 2, (LPBYTE*)&buf, MAX_PREFERRED_LENGTH, &read, &total, &resume);
    if (rc != NERR_Success && rc != ERROR_MORE_DATA) {
        /* Fallback to level 1 if not elevated */
        PSHARE_INFO_1 buf1 = NULL;
        rc = NetShareEnum(NULL, 1, (LPBYTE*)&buf1, MAX_PREFERRED_LENGTH, &read, &total, &resume);
        if (rc != NERR_Success && rc != ERROR_MORE_DATA) {
            SI_PrintErr(ctx, "SHAREFAIL", "NetShareEnum failed (error %lu)", rc);
            return 1;
        }
        printf("\nSMB Shares (non-elevated view):\n");
        printf("  %-18s %-8s %s\n", "Share", "Type", "Remark");
        printf("  %-18s %-8s %s\n", "------------------", "--------", "------------------------------");
        for (DWORD i = 0; i < read; ++i) {
            char name[64] = "", rem[128] = "";
            WideCharToMultiByte(CP_ACP, 0, buf1[i].shi1_netname, -1, name, sizeof(name), NULL, NULL);
            if (buf1[i].shi1_remark)
                WideCharToMultiByte(CP_ACP, 0, buf1[i].shi1_remark, -1, rem, sizeof(rem), NULL, NULL);
            const char *t = (buf1[i].shi1_type & STYPE_SPECIAL) ? "Admin" :
                            (buf1[i].shi1_type == STYPE_PRINTQ) ? "Print" : "Disk";
            printf("  %-18.18s %-8s %s\n", name, t, rem);
        }
        NetApiBufferFree(buf1);
        printf("\nTotal: %lu share(s)\n\n", total);
        return 0;
    }
    printf("\nSMB Shares:\n");
    printf("  %-16s %-8s %-28s %s\n", "Share", "Type", "Path", "Remark");
    printf("  %-16s %-8s %-28s %s\n", "----------------", "--------", "----------------------------", "---------------------");
    for (DWORD i = 0; i < read; ++i) {
        char name[64] = "", path[MAX_PATH] = "", rem[128] = "";
        WideCharToMultiByte(CP_ACP, 0, buf[i].shi2_netname, -1, name, sizeof(name), NULL, NULL);
        if (buf[i].shi2_path)
            WideCharToMultiByte(CP_ACP, 0, buf[i].shi2_path, -1, path, sizeof(path), NULL, NULL);
        if (buf[i].shi2_remark)
            WideCharToMultiByte(CP_ACP, 0, buf[i].shi2_remark, -1, rem, sizeof(rem), NULL, NULL);
        const char *t = (buf[i].shi2_type & STYPE_SPECIAL) ? "Admin" :
                        (buf[i].shi2_type == STYPE_PRINTQ) ? "Print" : "Disk";
        printf("  %-16.16s %-8s %-28.28s %s\n", name, t, path[0] ? path : "-", rem);
    }
    NetApiBufferFree(buf);
    printf("\nTotal: %lu share(s)\n\n", total);
    return 0;
}

/* -------------------------------------------------------------------------
 * 8. SHOW SESSIONS (WTSEnumerateSessionsA + NetSessionEnum)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowSessions(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    PWTS_SESSION_INFOA wts = NULL;
    DWORD wts_count = 0;
    printf("\nInteractive / RDP Sessions:\n");
    printf("  %-6s %-14s %-12s %s\n", "ID", "Station", "State", "User");
    printf("  %-6s %-14s %-12s %s\n", "------", "--------------", "------------", "------------------------");
    if (WTSEnumerateSessionsA(WTS_CURRENT_SERVER_HANDLE, 0, 1, &wts, &wts_count)) {
        for (DWORD i = 0; i < wts_count; ++i) {
            const char *st = (wts[i].State == WTSActive) ? "Active" :
                             (wts[i].State == WTSConnected) ? "Connected" :
                             (wts[i].State == WTSDisconnected) ? "Disconn" :
                             (wts[i].State == WTSListen) ? "Listen" : "Idle";
            LPSTR user = NULL; DWORD ulen = 0;
            WTSQuerySessionInformationA(WTS_CURRENT_SERVER_HANDLE, wts[i].SessionId, WTSUserName, &user, &ulen);
            printf("  %-6lu %-14.14s %-12s %s\n",
                (unsigned long)wts[i].SessionId,
                wts[i].pWinStationName ? wts[i].pWinStationName : "-",
                st,
                (user && user[0]) ? user : "(none)");
            if (user) WTSFreeMemory(user);
        }
        WTSFreeMemory(wts);
    }
    PSESSION_INFO_10 smb = NULL;
    DWORD sread = 0, stot = 0, sres = 0;
    if (NetSessionEnum(NULL, NULL, NULL, 10, (LPBYTE*)&smb, MAX_PREFERRED_LENGTH, &sread, &stot, &sres) == NERR_Success && sread > 0) {
        printf("\nSMB Sessions:\n");
        printf("  %-22s %-20s %-8s %s\n", "Client", "User", "Active", "Idle(s)");
        for (DWORD i = 0; i < sread; ++i) {
            char cname[64] = "", uname[64] = "";
            if (smb[i].sesi10_cname) WideCharToMultiByte(CP_ACP, 0, smb[i].sesi10_cname, -1, cname, sizeof(cname), NULL, NULL);
            if (smb[i].sesi10_username) WideCharToMultiByte(CP_ACP, 0, smb[i].sesi10_username, -1, uname, sizeof(uname), NULL, NULL);
            printf("  %-22.22s %-20.20s %-8lu %lu\n", cname, uname, (unsigned long)smb[i].sesi10_time, (unsigned long)smb[i].sesi10_idle_time);
        }
        NetApiBufferFree(smb);
    }
    printf("\n");
    return 0;
}

/* -------------------------------------------------------------------------
 * 9. SHOW DRIVERS [filter] [/TOP=n] [/FULL] (SetupAPI PnP devices + kernel drivers)
 * ------------------------------------------------------------------------- */
static void SI_NormalizeDriverPath(const char *raw, char *out, size_t out_sz) {
    if (!raw || !out || out_sz == 0) return;
    if (_strnicmp(raw, "\\SystemRoot\\", 12) == 0) {
        char win_dir[MAX_PATH] = "C:\\Windows";
        GetWindowsDirectoryA(win_dir, sizeof(win_dir));
        snprintf(out, out_sz, "%s\\%s", win_dir, raw + 12);
    } else if (_strnicmp(raw, "\\??\\", 4) == 0) {
        snprintf(out, out_sz, "%s", raw + 4);
    } else {
        snprintf(out, out_sz, "%s", raw);
    }
}

static void SI_GetFileVersionStrings(const char *path, char *ver, size_t ver_sz,
                                     char *desc, size_t desc_sz) {
    if (ver && ver_sz) ver[0] = '\0';
    if (desc && desc_sz) desc[0] = '\0';
    if (!path || !path[0]) return;
    DWORD handle = 0;
    DWORD sz = GetFileVersionInfoSizeA(path, &handle);
    if (sz == 0 || sz > 262144) return;
    BYTE *data = (BYTE*)malloc(sz);
    if (!data) return;
    if (GetFileVersionInfoA(path, handle, sz, data)) {
        VS_FIXEDFILEINFO *ffi = NULL;
        UINT ffi_len = 0;
        if (ver && ver_sz && VerQueryValueA(data, "\\", (LPVOID*)&ffi, &ffi_len) && ffi && ffi_len >= sizeof(*ffi)) {
            snprintf(ver, ver_sz, "%u.%u.%u.%u",
                HIWORD(ffi->dwFileVersionMS), LOWORD(ffi->dwFileVersionMS),
                HIWORD(ffi->dwFileVersionLS), LOWORD(ffi->dwFileVersionLS));
        }
        if (desc && desc_sz) {
            struct LANGANDCODEPAGE { WORD wLanguage; WORD wCodePage; } *lpTranslate = NULL;
            UINT cbTranslate = 0;
            if (VerQueryValueA(data, "\\VarFileInfo\\Translation", (LPVOID*)&lpTranslate, &cbTranslate) &&
                cbTranslate >= sizeof(*lpTranslate)) {
                char sub[64];
                snprintf(sub, sizeof(sub), "\\StringFileInfo\\%04x%04x\\FileDescription",
                    lpTranslate[0].wLanguage, lpTranslate[0].wCodePage);
                char *str_val = NULL;
                UINT str_len = 0;
                if (VerQueryValueA(data, sub, (LPVOID*)&str_val, &str_len) && str_val && str_len > 0) {
                    snprintf(desc, desc_sz, "%s", str_val);
                }
            }
        }
    }
    free(data);
}

static void SI_ReadDriverClassMeta(const char *driver_key, char *inf, size_t inf_sz,
                                  char *ver, size_t ver_sz, char *date, size_t date_sz,
                                  char *prov, size_t prov_sz) {
    if (inf && inf_sz) inf[0] = '\0';
    if (ver && ver_sz) ver[0] = '\0';
    if (date && date_sz) date[0] = '\0';
    if (prov && prov_sz) prov[0] = '\0';
    if (!driver_key || !driver_key[0]) return;
    char reg_path[512];
    snprintf(reg_path, sizeof(reg_path), "SYSTEM\\CurrentControlSet\\Control\\Class\\%s", driver_key);
    HKEY hk = NULL;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, reg_path, 0, KEY_READ, &hk) != ERROR_SUCCESS) return;
    if (inf && inf_sz) SI_ReadRegStr(hk, "InfPath", inf, inf_sz);
    if (ver && ver_sz) SI_ReadRegStr(hk, "DriverVersion", ver, ver_sz);
    if (date && date_sz) SI_ReadRegStr(hk, "DriverDate", date, date_sz);
    if (prov && prov_sz) SI_ReadRegStr(hk, "ProviderName", prov, prov_sz);
    RegCloseKey(hk);
}

int SysInfo_ShowDrivers(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    bool full = quals && quals->HasQualifier(quals, "FULL");
    int top_n = SI_GetTopLimit(quals, full ? 0 : 40);
    const char *filter = (argc > 2 && argv[2][0] != '/') ? argv[2] : NULL;
    bool kernel_only = (filter && _stricmp(filter, "KERNEL") == 0);
    if (kernel_only) filter = (argc > 3 && argv[3][0] != '/') ? argv[3] : NULL;

    int devices_shown = 0;
    int devices_total = 0;
    int devices_problem = 0;

    if (!kernel_only) {
        HDEVINFO hDev = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
        if (hDev != INVALID_HANDLE_VALUE) {
            printf("\nPnP Devices & Bound Drivers%s%s%s:\n",
                filter ? " (filter: " : "", filter ? filter : "", filter ? ")" : "");
            if (!full) {
                printf("  %-34s %-14s %-16s %s\n", "Device", "Class", "Service/Driver", "Status");
                printf("  %-34s %-14s %-16s %s\n",
                    "----------------------------------", "--------------", "----------------", "----------");
            }
            SP_DEVINFO_DATA dev;
            dev.cbSize = sizeof(dev);
            for (DWORD i = 0; SetupDiEnumDeviceInfo(hDev, i, &dev); ++i) {
                char name[256] = "";
                char cls[64] = "-";
                char svc[64] = "-";
                char mfg[128] = "";
                char drv_key[128] = "";
                char hwid[256] = "";

                if (!SetupDiGetDeviceRegistryPropertyA(hDev, &dev, SPDRP_FRIENDLYNAME, NULL, (PBYTE)name, sizeof(name) - 1, NULL) || !name[0]) {
                    SetupDiGetDeviceRegistryPropertyA(hDev, &dev, SPDRP_DEVICEDESC, NULL, (PBYTE)name, sizeof(name) - 1, NULL);
                }
                if (!name[0]) CopyString(name, sizeof(name), "<unnamed device>");
                SetupDiGetDeviceRegistryPropertyA(hDev, &dev, SPDRP_CLASS, NULL, (PBYTE)cls, sizeof(cls) - 1, NULL);
                if (!cls[0]) CopyString(cls, sizeof(cls), "-");
                SetupDiGetDeviceRegistryPropertyA(hDev, &dev, SPDRP_SERVICE, NULL, (PBYTE)svc, sizeof(svc) - 1, NULL);
                if (!svc[0]) CopyString(svc, sizeof(svc), "-");
                SetupDiGetDeviceRegistryPropertyA(hDev, &dev, SPDRP_MFG, NULL, (PBYTE)mfg, sizeof(mfg) - 1, NULL);
                SetupDiGetDeviceRegistryPropertyA(hDev, &dev, SPDRP_DRIVER, NULL, (PBYTE)drv_key, sizeof(drv_key) - 1, NULL);
                SetupDiGetDeviceRegistryPropertyA(hDev, &dev, SPDRP_HARDWAREID, NULL, (PBYTE)hwid, sizeof(hwid) - 1, NULL);

                char inf[64] = "", drv_ver[64] = "", drv_date[32] = "", drv_prov[128] = "";
                if (full && drv_key[0]) {
                    SI_ReadDriverClassMeta(drv_key, inf, sizeof(inf), drv_ver, sizeof(drv_ver),
                        drv_date, sizeof(drv_date), drv_prov, sizeof(drv_prov));
                }

                if (filter && filter[0] &&
                    !SI_ContainsCI(name, filter) &&
                    !SI_ContainsCI(cls, filter) &&
                    !SI_ContainsCI(svc, filter) &&
                    !SI_ContainsCI(mfg, filter) &&
                    !SI_ContainsCI(inf, filter)) {
                    continue;
                }

                ULONG dn_status = 0, dn_problem = 0;
                char status_str[32] = "OK";
                if (CM_Get_DevNode_Status(&dn_status, &dn_problem, dev.DevInst, 0) == CR_SUCCESS) {
                    if (dn_problem != 0) {
                        devices_problem++;
                        if (dn_problem == CM_PROB_DISABLED) CopyString(status_str, sizeof(status_str), "Disabled");
                        else snprintf(status_str, sizeof(status_str), "ERR=%lu", (unsigned long)dn_problem);
                    } else if (!(dn_status & DN_STARTED) && (dn_status & DN_HAS_PROBLEM)) {
                        CopyString(status_str, sizeof(status_str), "Problem");
                    }
                }

                devices_total++;
                if (top_n > 0 && devices_shown >= top_n) continue;
                devices_shown++;

                if (full) {
                    printf("\n  Device:       %s\n", name);
                    printf("    Class:      %-18s Service: %s\n", cls, svc);
                    printf("    Status:     %-18s Manufacturer: %s\n", status_str, mfg[0] ? mfg : "-");
                    if (inf[0] || drv_ver[0] || drv_date[0] || drv_prov[0]) {
                        printf("    Driver:     INF=%s  Version=%s  Date=%s  Provider=%s\n",
                            inf[0] ? inf : "-", drv_ver[0] ? drv_ver : "-",
                            drv_date[0] ? drv_date : "-", drv_prov[0] ? drv_prov : "-");
                    }
                    if (hwid[0]) printf("    HardwareID: %s\n", hwid);
                } else {
                    printf("  %-34.34s %-14.14s %-16.16s %s\n", name, cls, svc, status_str);
                }
            }
            SetupDiDestroyDeviceInfoList(hDev);
            printf("\nDevices shown: %d of %d (%d with problems)\n", devices_shown, devices_total, devices_problem);
            if (!full && devices_total > devices_shown) {
                printf("  Tip: use SHOW DRIVERS /FULL for INF/version/provider/HWID, or /TOP=0 for all devices.\n");
            }
        } else {
            SI_PrintErr(ctx, "DRVFAIL", "SetupDiGetClassDevsA failed (error %lu)", GetLastError());
        }
    }

    if (full || kernel_only) {
        LPVOID drivers[1024];
        DWORD needed = 0;
        if (!EnumDeviceDrivers(drivers, sizeof(drivers), &needed)) {
            SI_PrintErr(ctx, "DRVFAIL", "EnumDeviceDrivers failed (error %lu)", GetLastError());
            return devices_total > 0 ? 0 : 1;
        }
        DWORD count = needed / sizeof(drivers[0]);
        int k_shown = 0, k_matched = 0;
        printf("\nLoaded Kernel Modules:\n");
        printf("  %-18s %-20s %-14s %s\n", "Base Address", "Module", "Version", "Description / Path");
        printf("  %-18s %-20s %-14s %s\n",
            "------------------", "--------------------", "--------------", "--------------------------------");
        for (DWORD i = 0; i < count; ++i) {
            char name[MAX_PATH] = "<unknown>";
            char raw_path[MAX_PATH] = "";
            char path[MAX_PATH] = "";
            char ver[48] = "-";
            char desc[128] = "";
            GetDeviceDriverBaseNameA(drivers[i], name, sizeof(name));
            if (GetDeviceDriverFileNameA(drivers[i], raw_path, sizeof(raw_path))) {
                SI_NormalizeDriverPath(raw_path, path, sizeof(path));
                SI_GetFileVersionStrings(path, ver, sizeof(ver), desc, sizeof(desc));
            }
            if (filter && filter[0] &&
                !SI_ContainsCI(name, filter) &&
                !SI_ContainsCI(desc, filter) &&
                !SI_ContainsCI(path, filter)) {
                continue;
            }
            k_matched++;
            if (top_n > 0 && k_shown >= top_n) continue;
            k_shown++;
            printf("  0x%016llX %-20.20s %-14.14s %s\n",
                (unsigned long long)(uintptr_t)drivers[i],
                name,
                ver[0] ? ver : "-",
                desc[0] ? desc : (path[0] ? path : "-"));
        }
        printf("\nKernel modules shown: %d of %d (%lu total loaded)\n\n", k_shown, k_matched, (unsigned long)count);
    } else {
        printf("  Tip: use SHOW DRIVERS KERNEL for loaded kernel modules.\n\n");
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * 10. SHOW EVENTLOG [System|Application|Security] [/COUNT=n]
 * ------------------------------------------------------------------------- */
int SysInfo_ShowEventLog(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    const char *log_name = (argc > 2 && argv[2][0] != '/') ? argv[2] : "System";
    int max_events = 15;
    const char *cv = GetQualifierValueByPrefix(quals, "COUNT");
    if (cv && cv[0]) max_events = atoi(cv);
    if (max_events <= 0) max_events = 15;

    HANDLE hLog = OpenEventLogA(NULL, log_name);
    if (!hLog) {
        SI_PrintErr(ctx, "EVTFAIL", "Cannot open event log '%s' (error %lu)", log_name, GetLastError());
        return 1;
    }
    BYTE buffer[65536];
    DWORD read = 0, needed = 0;
    int printed = 0;
    printf("\nEvent Log: %s (Latest %d)\n", log_name, max_events);
    printf("  %-19s %-9s %-8s %s\n", "Time (UTC)", "Level", "EventID", "Source");
    printf("  %-19s %-9s %-8s %s\n", "-------------------", "---------", "--------", "------------------------------");
    while (printed < max_events &&
           ReadEventLogA(hLog, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_BACKWARDS_READ, 0,
                         buffer, sizeof(buffer), &read, &needed)) {
        BYTE *ptr = buffer;
        while (ptr < buffer + read && printed < max_events) {
            if ((size_t)(buffer + read - ptr) < sizeof(EVENTLOGRECORD)) break;
            EVENTLOGRECORD *rec = (EVENTLOGRECORD*)ptr;
            if (rec->Length < sizeof(EVENTLOGRECORD) || (size_t)(buffer + read - ptr) < rec->Length) break;
            time_t t = (time_t)rec->TimeGenerated;
            struct tm gmt;
            char ts[32] = "unknown";
            if (gmtime_s(&gmt, &t) == 0) {
                strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &gmt);
            }
            const char *lvl = (rec->EventType == EVENTLOG_ERROR_TYPE) ? "Error" :
                              (rec->EventType == EVENTLOG_WARNING_TYPE) ? "Warning" :
                              (rec->EventType == EVENTLOG_AUDIT_FAILURE) ? "AuditFail" :
                              (rec->EventType == EVENTLOG_AUDIT_SUCCESS) ? "AuditOK" : "Info";
            const char *src = (const char*)(ptr + sizeof(EVENTLOGRECORD));
            printf("  %-19s %-9s %-8lu %.36s\n", ts, lvl, (unsigned long)(rec->EventID & 0xFFFF), src);
            printed++;
            ptr += rec->Length;
        }
    }
    CloseEventLog(hLog);
    printf("\nShown: %d event(s)\n\n", printed);
    return 0;
}

/* -------------------------------------------------------------------------
 * 11. SHOW POWER (GetSystemPowerStatus + PowerGetActiveScheme)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowPower(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    SYSTEM_POWER_STATUS sps;
    if (!GetSystemPowerStatus(&sps)) {
        SI_PrintErr(ctx, "PWRFAIL", "GetSystemPowerStatus failed (error %lu)", GetLastError());
        return 1;
    }
    const char *ac = (sps.ACLineStatus == 1) ? "Online (AC)" :
                     (sps.ACLineStatus == 0) ? "Offline (Battery)" : "Unknown";
    printf("\nPower Status:\n");
    printf("  AC Line:       %s\n", ac);
    if (sps.BatteryLifePercent == 255) {
        printf("  Battery:       No battery / Unknown\n");
    } else {
        printf("  Battery:       %u%% (%s)\n", (unsigned)sps.BatteryLifePercent,
            (sps.BatteryFlag & 8) ? "Charging" : "Not charging");
    }
    printf("  Battery Saver: %s\n", sps.SystemStatusFlag ? "On" : "Off");
    GUID *scheme = NULL;
    if (PowerGetActiveScheme(NULL, &scheme) == ERROR_SUCCESS && scheme) {
        UCHAR name_buf[256] = {0};
        DWORD nsz = sizeof(name_buf);
        if (PowerReadFriendlyName(NULL, scheme, NULL, NULL, name_buf, &nsz) == ERROR_SUCCESS) {
            char name[128] = "";
            WideCharToMultiByte(CP_ACP, 0, (LPCWSTR)name_buf, -1, name, sizeof(name), NULL, NULL);
            printf("  Active Scheme: %s\n", name);
        }
        LocalFree(scheme);
    }
    printf("\n");
    return 0;
}

/* -------------------------------------------------------------------------
 * 12. SHOW HOSTS (direct file read of drivers\etc\hosts)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowHosts(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv; (void)quals;
    char path[MAX_PATH];
    SI_GetHostsPath(path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f) {
        SI_PrintErr(ctx, "HOSTFAIL", "Cannot read %s", path);
        return 1;
    }
    printf("\nHosts File (%s):\n", path);
    char line[512];
    int count = 0;
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\r' || *p == '\n' || *p == '\0') continue;
        size_t len = strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == '\n')) p[--len] = '\0';
        printf("  %s\n", p);
        count++;
    }
    fclose(f);
    printf("\nTotal: %d active mapping(s)\n\n", count);
    return 0;
}

/* -------------------------------------------------------------------------
 * 13. SET CLIPBOARD <text...>
 * ------------------------------------------------------------------------- */
int SysInfo_SetClipboard(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 3) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET CLIPBOARD <text...>");
        return 1;
    }
    char text[4096] = "";
    for (int i = 2; i < argc; ++i) {
        if (i > 2) strncat(text, " ", sizeof(text) - strlen(text) - 1);
        strncat(text, argv[i], sizeof(text) - strlen(text) - 1);
    }
    if (quals && quals->HasQualifier(quals, "DRYRUN")) {
        ReportDryRun(ctx, "set clipboard", text);
        return 0;
    }
    if (!OpenClipboard(NULL)) {
        SI_PrintErr(ctx, "CLIPFAIL", "Unable to open clipboard (error %lu)", GetLastError());
        return 1;
    }
    if (!EmptyClipboard()) {
        DWORD err = GetLastError();
        CloseClipboard();
        SI_PrintErr(ctx, "CLIPFAIL", "Unable to clear clipboard (error %lu)", (unsigned long)err);
        return 1;
    }
    size_t len = strlen(text);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, len + 1);
    if (!hMem) {
        CloseClipboard();
        SI_PrintErr(ctx, "NOMEM", "Unable to allocate clipboard memory");
        return 1;
    }
    char *dst = (char*)GlobalLock(hMem);
    if (!dst) {
        GlobalFree(hMem);
        CloseClipboard();
        SI_PrintErr(ctx, "CLIPFAIL", "Unable to lock clipboard memory");
        return 1;
    }
    memcpy(dst, text, len + 1);
    GlobalUnlock(hMem);
    if (!SetClipboardData(CF_TEXT, hMem)) {
        DWORD err = GetLastError();
        GlobalFree(hMem);
        CloseClipboard();
        SI_PrintErr(ctx, "CLIPFAIL", "Unable to write clipboard (error %lu)", (unsigned long)err);
        return 1;
    }
    CloseClipboard();
    printf("%%SET-S-CLIPBOARD, Clipboard updated (%zu byte(s))\n", len);
    return 0;
}

/* -------------------------------------------------------------------------
 * 14. SET PRIORITY <pid> <IDLE|BELOW_NORMAL|NORMAL|ABOVE_NORMAL|HIGH|REALTIME>
 * ------------------------------------------------------------------------- */
int SysInfo_SetPriority(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET PRIORITY <pid> <IDLE|BELOW_NORMAL|NORMAL|ABOVE_NORMAL|HIGH|REALTIME>");
        return 1;
    }
    DWORD pid = 0;
    if (!ParseWclPid(argv[2], &pid)) { SI_PrintErr(ctx, "INVPID", "Invalid PID '%s'", argv[2]); return 1; }
    DWORD cls = 0;
    if (_stricmp(argv[3], "IDLE") == 0) cls = IDLE_PRIORITY_CLASS;
    else if (_stricmp(argv[3], "BELOW_NORMAL") == 0) cls = BELOW_NORMAL_PRIORITY_CLASS;
    else if (_stricmp(argv[3], "NORMAL") == 0) cls = NORMAL_PRIORITY_CLASS;
    else if (_stricmp(argv[3], "ABOVE_NORMAL") == 0) cls = ABOVE_NORMAL_PRIORITY_CLASS;
    else if (_stricmp(argv[3], "HIGH") == 0) cls = HIGH_PRIORITY_CLASS;
    else if (_stricmp(argv[3], "REALTIME") == 0) cls = REALTIME_PRIORITY_CLASS;
    else { SI_PrintErr(ctx, "INVPRI", "Unknown priority '%s'", argv[3]); return 1; }

    char desc[160];
    snprintf(desc, sizeof(desc), "set priority of PID %lu to %s", (unsigned long)pid, argv[3]);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set priority", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;
    HANDLE hProc = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!hProc) { SI_PrintErr(ctx, "NOPRIV", "Cannot open PID %lu (error %lu)", (unsigned long)pid, GetLastError()); return 1; }
    BOOL ok = SetPriorityClass(hProc, cls);
    DWORD err = GetLastError();
    CloseHandle(hProc);
    if (!ok) { SI_PrintErr(ctx, "PRIFAIL", "SetPriorityClass failed (error %lu)", err); return 1; }
    printf("%%SET-S-PRIORITY, PID %lu priority set to %s\n", (unsigned long)pid, argv[3]);
    return 0;
}

/* -------------------------------------------------------------------------
 * 15. SET AFFINITY <pid> <mask>
 * ------------------------------------------------------------------------- */
int SysInfo_SetAffinity(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET AFFINITY <pid> <hex-or-decimal-mask>");
        return 1;
    }
    DWORD pid = 0;
    DWORD_PTR mask = (DWORD_PTR)strtoull(argv[3], NULL, 0);
    if (!ParseWclPid(argv[2], &pid) || !mask) { SI_PrintErr(ctx, "INVARG", "PID and affinity mask must be positive"); return 1; }
    char desc[160];
    snprintf(desc, sizeof(desc), "set CPU affinity of PID %lu to 0x%llX", (unsigned long)pid, (unsigned long long)mask);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set affinity", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;
    HANDLE hProc = OpenProcess(PROCESS_SET_INFORMATION, FALSE, pid);
    if (!hProc) { SI_PrintErr(ctx, "NOPRIV", "Cannot open PID %lu (error %lu)", (unsigned long)pid, GetLastError()); return 1; }
    BOOL ok = SetProcessAffinityMask(hProc, mask);
    DWORD err = GetLastError();
    CloseHandle(hProc);
    if (!ok) { SI_PrintErr(ctx, "AFFFAIL", "SetProcessAffinityMask failed (error %lu)", err); return 1; }
    printf("%%SET-S-AFFINITY, PID %lu affinity set to 0x%llX\n", (unsigned long)pid, (unsigned long long)mask);
    return 0;
}

/* -------------------------------------------------------------------------
 * 16. SET TITLE <text...>
 * ------------------------------------------------------------------------- */
int SysInfo_SetTitle(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 3) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET TITLE <text...>");
        return 1;
    }
    char title[512] = "";
    for (int i = 2; i < argc; ++i) {
        if (i > 2) strncat(title, " ", sizeof(title) - strlen(title) - 1);
        strncat(title, argv[i], sizeof(title) - strlen(title) - 1);
    }
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set title", title); return 0; }
    if (!SetConsoleTitleA(title)) {
        SI_PrintErr(ctx, "TITLEFAIL", "SetConsoleTitleA failed (error %lu)", GetLastError());
        return 1;
    }
    printf("%%SET-S-TITLE, Console title updated to \"%s\"\n", title);
    return 0;
}

/* -------------------------------------------------------------------------
 * 17. SET HOSTS ADD <ip> <host> | REMOVE <host>
 * ------------------------------------------------------------------------- */
int SysInfo_SetHosts(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET HOSTS ADD <ip> <host> | REMOVE <host> [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    bool is_add = (_stricmp(argv[2], "ADD") == 0);
    bool is_rem = (_stricmp(argv[2], "REMOVE") == 0 || _stricmp(argv[2], "DELETE") == 0);
    if (!is_add && !is_rem) {
        SI_PrintErr(ctx, "INVOPT", "Expected ADD or REMOVE, got '%s'", argv[2]);
        return 1;
    }
    if (is_add && argc < 5) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET HOSTS ADD <ip> <host>");
        return 1;
    }
    char path[MAX_PATH];
    SI_GetHostsPath(path, sizeof(path));
    char desc[256];
    if (is_add) snprintf(desc, sizeof(desc), "append '%s %s' to %s", argv[3], argv[4], path);
    else snprintf(desc, sizeof(desc), "remove host '%s' from %s", argv[3], path);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set hosts", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;

    if (is_add) {
        FILE *f = fopen(path, "a");
        if (!f) { SI_PrintErr(ctx, "HOSTFAIL", "Cannot write %s (run elevated?)", path); return 1; }
        fprintf(f, "\n%s\t%s\n", argv[3], argv[4]);
        fclose(f);
        printf("%%SET-S-HOSTS, Added %s -> %s\n", argv[4], argv[3]);
        return 0;
    }
    /* REMOVE: atomic rewrite via temp file */
    char tmp[MAX_PATH];
    snprintf(tmp, sizeof(tmp), "%s.wcltmp", path);
    FILE *in = fopen(path, "r");
    FILE *out = fopen(tmp, "w");
    if (!in || !out) {
        if (in) fclose(in);
        if (out) fclose(out);
        SI_PrintErr(ctx, "HOSTFAIL", "Cannot update %s (run elevated?)", path);
        return 1;
    }
    char line[512];
    int removed = 0;
    size_t target_len = strlen(argv[3]);
    while (fgets(line, sizeof(line), in)) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        bool match = false;
        if (*p != '#' && *p != '\r' && *p != '\n' && *p != '\0' && target_len > 0) {
            /* Skip IP address token, then match whole hostname tokens */
            while (*p && !isspace((unsigned char)*p) && *p != '#') p++;
            while (*p && *p != '#') {
                while (*p && isspace((unsigned char)*p)) p++;
                if (*p == '#' || !*p) break;
                const char *tok = p;
                while (*p && !isspace((unsigned char)*p) && *p != '#') p++;
                size_t tlen = (size_t)(p - tok);
                if (tlen == target_len && _strnicmp(tok, argv[3], tlen) == 0) {
                    match = true;
                    break;
                }
            }
        }
        if (match) { removed++; continue; }
        fputs(line, out);
    }
    fclose(in); fclose(out);
    if (!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(tmp);
        SI_PrintErr(ctx, "HOSTFAIL", "MoveFileExA failed (error %lu)", GetLastError());
        return 1;
    }
    printf("%%SET-S-HOSTS, Removed %d line(s) matching '%s'\n", removed, argv[3]);
    return 0;
}

/* -------------------------------------------------------------------------
 * 18. SET DNS <adapter> <ip1[,ip2]|DHCP> (Registry Tcpip\Interfaces\{GUID})
 * ------------------------------------------------------------------------- */
int SysInfo_SetDns(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET DNS <adapter-name> <ip1[,ip2]|DHCP> [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    const char *target = argv[2];
    const char *dns_val = (_stricmp(argv[3], "DHCP") == 0) ? "" : argv[3];
    char desc[256];
    snprintf(desc, sizeof(desc), "set DNS servers on '%s' to '%s'", target, dns_val[0] ? dns_val : "DHCP");
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set dns", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;

    ULONG size = 16384;
    PIP_ADAPTER_ADDRESSES addrs = (PIP_ADAPTER_ADDRESSES)malloc(size);
    if (!addrs) return 1;
    ULONG rc = GetAdaptersAddresses(AF_UNSPEC, 0, NULL, addrs, &size);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        free(addrs);
        addrs = (PIP_ADAPTER_ADDRESSES)malloc(size);
        if (!addrs) return 1;
        rc = GetAdaptersAddresses(AF_UNSPEC, 0, NULL, addrs, &size);
    }
    if (rc != NO_ERROR) { free(addrs); SI_PrintErr(ctx, "DNSFAIL", "GetAdaptersAddresses failed (%lu)", rc); return 1; }
    char guid[128] = "";
    for (PIP_ADAPTER_ADDRESSES a = addrs; a; a = a->Next) {
        char fname[128] = "";
        WideCharToMultiByte(CP_ACP, 0, a->FriendlyName, -1, fname, sizeof(fname), NULL, NULL);
        if (_stricmp(fname, target) == 0 || (a->AdapterName && _stricmp(a->AdapterName, target) == 0)) {
            CopyString(guid, sizeof(guid), a->AdapterName);
            break;
        }
    }
    free(addrs);
    if (!guid[0]) {
        SI_PrintErr(ctx, "NOADAPT", "Adapter '%s' not found", target);
        return 1;
    }
    char key[256];
    snprintf(key, sizeof(key), "SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\%s", guid);
    HKEY hk = NULL;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_SET_VALUE, &hk) != ERROR_SUCCESS) {
        SI_PrintErr(ctx, "NOPRIV", "Cannot open %s for write (run elevated?)", key);
        return 1;
    }
    LONG wrc = RegSetValueExA(hk, "NameServer", 0, REG_SZ, (const BYTE*)dns_val, (DWORD)(strlen(dns_val) + 1));
    RegCloseKey(hk);
    if (wrc != ERROR_SUCCESS) {
        SI_PrintErr(ctx, "REGFAIL", "RegSetValueExA failed (error %ld)", wrc);
        return 1;
    }
    HMODULE hDns = LoadLibraryA("dnsapi.dll");
    if (hDns) {
        typedef BOOL (WINAPI *DnsFlushResolverCacheFn)(VOID);
        DnsFlushResolverCacheFn pFlush = (DnsFlushResolverCacheFn)GetProcAddress(hDns, "DnsFlushResolverCache");
        if (pFlush) pFlush();
        FreeLibrary(hDns);
    }
    printf("%%SET-S-DNS, DNS for '%s' updated to %s (resolver cache flushed)\n", target, dns_val[0] ? dns_val : "DHCP");
    return 0;
}

/* -------------------------------------------------------------------------
 * 19. SHOW BITLOCKER (Native volume enum + FVE registry status)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowBitlocker(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv; (void)quals;
    char vol[MAX_PATH];
    HANDLE hFind = FindFirstVolumeA(vol, sizeof(vol));
    if (hFind == INVALID_HANDLE_VALUE) {
        SI_PrintErr(ctx, "VOLFAIL", "FindFirstVolumeA failed (error %lu)", GetLastError());
        return 1;
    }
    DWORD fve_flag = 0;
    bool has_fve = false;
    HKEY hk = NULL;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\BitLocker\\Status", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        DWORD sz = sizeof(fve_flag), type = 0;
        if (RegQueryValueExA(hk, "BootStatus", NULL, &type, (LPBYTE)&fve_flag, &sz) == ERROR_SUCCESS && type == REG_DWORD) {
            has_fve = true;
        }
        RegCloseKey(hk);
    }
    printf("\nVolumes & BitLocker Status (non-WMI native view):\n");
    printf("  %-10s %-8s %-10s %-10s %s\n", "Mount", "FS", "Size(GB)", "Free(GB)", "Label / Volume GUID");
    printf("  %-10s %-8s %-10s %-10s %s\n", "----------", "--------", "----------", "----------", "--------------------------------");
    int count = 0;
    do {
        char paths[MAX_PATH] = "";
        DWORD plen = 0;
        GetVolumePathNamesForVolumeNameA(vol, paths, sizeof(paths), &plen);
        const char *mount = paths[0] ? paths : "(unmounted)";
        char label[64] = "", fs[32] = "-";
        GetVolumeInformationA(vol, label, sizeof(label), NULL, NULL, NULL, fs, sizeof(fs));
        ULARGE_INTEGER free_b = {0}, total_b = {0};
        double tot_gb = 0.0, free_gb = 0.0;
        if (GetDiskFreeSpaceExA(vol, &free_b, &total_b, NULL)) {
            tot_gb = (double)total_b.QuadPart / (1024.0 * 1024.0 * 1024.0);
            free_gb = (double)free_b.QuadPart / (1024.0 * 1024.0 * 1024.0);
        }
        printf("  %-10.10s %-8.8s %10.1f %10.1f %s\n",
            mount, fs, tot_gb, free_gb, label[0] ? label : vol);
        count++;
    } while (FindNextVolumeA(hFind, vol, sizeof(vol)));
    FindClose(hFind);
    printf("\nBitLocker BootStatus: %s\n", has_fve ? (fve_flag ? "Protected/Active" : "Not protected / Inactive") : "Requires elevation or unavailable");
    printf("Total: %d volume(s)\n\n", count);
    return 0;
}

/* -------------------------------------------------------------------------
 * 20. SHOW SCHEDULE (Native Task Scheduler COM ITaskService)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowSchedule(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv;
    int top_n = SI_GetTopLimit(quals, 25);
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    bool need_uninit = SUCCEEDED(hr);
    if (hr == RPC_E_CHANGED_MODE) need_uninit = false;

    ITaskService *svc = NULL;
    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void**)&svc);
    if (FAILED(hr) || !svc) {
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "TSFAIL", "Cannot create Task Scheduler COM instance (0x%08lX)", (unsigned long)hr);
        return 1;
    }
    VARIANT empty; VariantInit(&empty);
    hr = svc->lpVtbl->Connect(svc, empty, empty, empty, empty);
    if (FAILED(hr)) {
        svc->lpVtbl->Release(svc);
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "TSFAIL", "Task Scheduler Connect failed (0x%08lX)", (unsigned long)hr);
        return 1;
    }
    ITaskFolder *root = NULL;
    BSTR bpath = SysAllocString(L"\\");
    hr = svc->lpVtbl->GetFolder(svc, bpath, &root);
    SysFreeString(bpath);
    if (FAILED(hr) || !root) {
        svc->lpVtbl->Release(svc);
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "TSFAIL", "GetFolder(\\) failed (0x%08lX)", (unsigned long)hr);
        return 1;
    }
    IRegisteredTaskCollection *tasks = NULL;
    hr = root->lpVtbl->GetTasks(root, TASK_ENUM_HIDDEN, &tasks);
    if (FAILED(hr) || !tasks) {
        root->lpVtbl->Release(root);
        svc->lpVtbl->Release(svc);
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "TSFAIL", "GetTasks failed (0x%08lX)", (unsigned long)hr);
        return 1;
    }
    LONG count = 0;
    tasks->lpVtbl->get_Count(tasks, &count);
    LONG show = (top_n > 0 && top_n < count) ? top_n : count;
    printf("\nWindows Scheduled Tasks (Root \\, %ld of %ld):\n", show, count);
    printf("  %-40s %-10s %s\n", "Task Name", "State", "LastResult");
    printf("  %-40s %-10s %s\n", "----------------------------------------", "----------", "----------");
    for (LONG i = 1; i <= show; ++i) {
        VARIANT idx; VariantInit(&idx); idx.vt = VT_I4; idx.lVal = i;
        IRegisteredTask *t = NULL;
        if (SUCCEEDED(tasks->lpVtbl->get_Item(tasks, idx, &t)) && t) {
            BSTR bname = NULL;
            TASK_STATE st = TASK_STATE_UNKNOWN;
            LONG last_rc = 0;
            t->lpVtbl->get_Name(t, &bname);
            t->lpVtbl->get_State(t, &st);
            t->lpVtbl->get_LastTaskResult(t, &last_rc);
            char name[128] = "<unknown>";
            if (bname) {
                WideCharToMultiByte(CP_ACP, 0, bname, -1, name, sizeof(name), NULL, NULL);
                SysFreeString(bname);
            }
            const char *sstr = (st == TASK_STATE_READY) ? "Ready" :
                               (st == TASK_STATE_RUNNING) ? "Running" :
                               (st == TASK_STATE_DISABLED) ? "Disabled" :
                               (st == TASK_STATE_QUEUED) ? "Queued" : "Unknown";
            printf("  %-40.40s %-10s 0x%08lX\n", name, sstr, (unsigned long)last_rc);
            t->lpVtbl->Release(t);
        }
    }
    printf("\nTotal: %ld root task(s)\n\n", count);
    tasks->lpVtbl->Release(tasks);
    root->lpVtbl->Release(root);
    svc->lpVtbl->Release(svc);
    if (need_uninit) CoUninitialize();
    return 0;
}

/* -------------------------------------------------------------------------
 * 21. SHOW HARDWARE (BIOS, CPU, RAM, OS Build — pure Win32 + Registry)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowHardware(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    char cpu[160] = "<unknown>", bios_vendor[96] = "-", bios_ver[96] = "-", board[128] = "-", os_name[128] = "-";
    char os_build[32] = "-";
    HKEY hk = NULL;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        SI_ReadRegStr(hk, "ProcessorNameString", cpu, sizeof(cpu));
        RegCloseKey(hk);
    }
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        SI_ReadRegStr(hk, "BIOSVendor", bios_vendor, sizeof(bios_vendor));
        SI_ReadRegStr(hk, "BIOSVersion", bios_ver, sizeof(bios_ver));
        SI_ReadRegStr(hk, "BaseBoardProduct", board, sizeof(board));
        RegCloseKey(hk);
    }
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        SI_ReadRegStr(hk, "ProductName", os_name, sizeof(os_name));
        SI_ReadRegStr(hk, "CurrentBuild", os_build, sizeof(os_build));
        RegCloseKey(hk);
    }
    SYSTEM_INFO si; GetSystemInfo(&si);
    MEMORYSTATUSEX ms;
    ZeroMemory(&ms, sizeof(ms));
    ms.dwLength = sizeof(ms);
    if (!GlobalMemoryStatusEx(&ms)) {
        ms.ullTotalPhys = 0;
        ms.ullAvailPhys = 0;
    }
    printf("\nHardware & Platform Summary:\n");
    printf("  OS:            %s (Build %s)\n", os_name[0] ? os_name : "Windows", os_build[0] ? os_build : "-");
    printf("  Architecture:  %s (%lu logical cores)\n",
        (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) ? "x64 (AMD64)" :
        (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) ? "ARM64" : "x86",
        (unsigned long)si.dwNumberOfProcessors);
    printf("  CPU:           %s\n", cpu);
    printf("  Memory:        %.1f GB total (%.1f GB available)\n",
        (double)ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0),
        (double)ms.ullAvailPhys / (1024.0 * 1024.0 * 1024.0));
    printf("  Motherboard:   %s\n", board[0] ? board : "-");
    printf("  BIOS:          %s %s\n\n", bios_vendor[0] ? bios_vendor : "-", bios_ver[0] ? bios_ver : "-");
    return 0;
}

/* -------------------------------------------------------------------------
 * 22. SHOW CERTIFICATES (crypt32.lib)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowCertificates(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv;
    const char *store_name = GetQualifierValueByPrefix(quals, "STORE");
    if (!store_name || !store_name[0]) store_name = "MY";
    int top_n = SI_GetTopLimit(quals, 25);
    HCERTSTORE hStore = NULL;
    if (quals && quals->HasQualifier(quals, "MACHINE")) {
        wchar_t wstore[64] = {0};
        if (MultiByteToWideChar(CP_ACP, 0, store_name, -1, wstore, 64) == 0) {
            SI_PrintErr(ctx, "CERTFAIL", "Certificate store name exceeds maximum supported length");
            return 1;
        }
        hStore = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0,
            CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_READONLY_FLAG, wstore);
    } else {
        hStore = CertOpenSystemStoreA(0, store_name);
    }
    if (!hStore) {
        SI_PrintErr(ctx, "CERTFAIL", "Cannot open certificate store '%s' (error %lu)", store_name, GetLastError());
        return 1;
    }
    printf("\nCertificates (%s\\%s):\n", (quals && quals->HasQualifier(quals, "MACHINE")) ? "LocalMachine" : "CurrentUser", store_name);
    printf("  %-12s %-20s %s\n", "Expires", "Thumbprint", "Subject");
    printf("  %-12s %-20s %s\n", "------------", "--------------------", "------------------------------------");
    PCCERT_CONTEXT cert = NULL;
    int total = 0, shown = 0;
    while ((cert = CertEnumCertificatesInStore(hStore, cert)) != NULL) {
        total++;
        if (top_n > 0 && shown >= top_n) continue;
        char subject[128] = "<no subject>";
        CertGetNameStringA(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, subject, sizeof(subject));
        SYSTEMTIME st; FileTimeToSystemTime(&cert->pCertInfo->NotAfter, &st);
        char exp[24]; snprintf(exp, sizeof(exp), "%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
        BYTE hash[20]; DWORD hlen = sizeof(hash);
        char tp[48] = "-";
        if (CertGetCertificateContextProperty(cert, CERT_HASH_PROP_ID, hash, &hlen) && hlen >= 8) {
            snprintf(tp, sizeof(tp), "%02X%02X%02X%02X%02X%02X%02X%02X...",
                hash[0], hash[1], hash[2], hash[3], hash[4], hash[5], hash[6], hash[7]);
        }
        printf("  %-12s %-20s %.44s\n", exp, tp, subject);
        shown++;
    }
    CertCloseStore(hStore, 0);
    printf("\nShown: %d of %d certificate(s)\n\n", shown, total);
    return 0;
}

/* -------------------------------------------------------------------------
 * 23. SHOW TIMEZONE (GetDynamicTimeZoneInformation)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowTimezone(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    DYNAMIC_TIME_ZONE_INFORMATION dtzi;
    ZeroMemory(&dtzi, sizeof(dtzi));
    DWORD state = GetDynamicTimeZoneInformation(&dtzi);
    if (state == TIME_ZONE_ID_INVALID) {
        SI_PrintErr(ctx, "TZFAIL", "GetDynamicTimeZoneInformation failed (error %lu)", GetLastError());
        return 1;
    }
    char key[128] = "", std[128] = "", dlt[128] = "";
    WideCharToMultiByte(CP_ACP, 0, dtzi.TimeZoneKeyName, -1, key, sizeof(key), NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, dtzi.StandardName, -1, std, sizeof(std), NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, dtzi.DaylightName, -1, dlt, sizeof(dlt), NULL, NULL);
    LONG active_bias = dtzi.Bias + ((state == TIME_ZONE_ID_DAYLIGHT) ? dtzi.DaylightBias : dtzi.StandardBias);
    LONG total_min = -active_bias;
    printf("\nTime Zone:\n");
    printf("  Key Name:     %s\n", key[0] ? key : std);
    printf("  Standard:     %s\n", std);
    printf("  Daylight:     %s (%s)\n", dlt, (state == TIME_ZONE_ID_DAYLIGHT) ? "Active" : "Inactive");
    printf("  UTC Offset:   UTC%+03ld:%02ld\n\n", total_min / 60, labs(total_min % 60));
    return 0;
}

/* -------------------------------------------------------------------------
 * 24. SHOW WIFI (Native WLAN API wlanapi.lib)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowWifi(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv; (void)quals;
    DWORD neg_ver = 0;
    HANDLE hWlan = NULL;
    DWORD rc = WlanOpenHandle(2, NULL, &neg_ver, &hWlan);
    if (rc != ERROR_SUCCESS || !hWlan) {
        SI_PrintErr(ctx, "NOWLAN", "WLAN AutoConfig service unavailable (error %lu)", rc);
        return 1;
    }
    PWLAN_INTERFACE_INFO_LIST if_list = NULL;
    rc = WlanEnumInterfaces(hWlan, NULL, &if_list);
    if (rc != ERROR_SUCCESS || !if_list) {
        WlanCloseHandle(hWlan, NULL);
        SI_PrintErr(ctx, "WLANFAIL", "WlanEnumInterfaces failed (error %lu)", rc);
        return 1;
    }
    printf("\nWi-Fi Interfaces (%lu):\n", (unsigned long)if_list->dwNumberOfItems);
    for (DWORD i = 0; i < if_list->dwNumberOfItems; ++i) {
        PWLAN_INTERFACE_INFO info = &if_list->InterfaceInfo[i];
        char desc[160] = "";
        WideCharToMultiByte(CP_ACP, 0, info->strInterfaceDescription, -1, desc, sizeof(desc), NULL, NULL);
        const char *st = (info->isState == wlan_interface_state_connected) ? "Connected" :
                         (info->isState == wlan_interface_state_disconnected) ? "Disconnected" : "Other";
        printf("  Interface: %s [%s]\n", desc, st);
        if (info->isState == wlan_interface_state_connected) {
            DWORD data_size = 0;
            PWLAN_CONNECTION_ATTRIBUTES conn = NULL;
            WLAN_OPCODE_VALUE_TYPE op_type = wlan_opcode_value_type_invalid;
            if (WlanQueryInterface(hWlan, &info->InterfaceGuid, wlan_intf_opcode_current_connection,
                                   NULL, &data_size, (PVOID*)&conn, &op_type) == ERROR_SUCCESS && conn) {
                char ssid[64] = "";
                ULONG slen = conn->wlanAssociationAttributes.dot11Ssid.uSSIDLength;
                if (slen > 32) slen = 32;
                memcpy(ssid, conn->wlanAssociationAttributes.dot11Ssid.ucSSID, slen);
                ssid[slen] = '\0';
                printf("    SSID:   %s\n", ssid);
                printf("    Signal: %lu%%\n", (unsigned long)conn->wlanAssociationAttributes.wlanSignalQuality);
                WlanFreeMemory(conn);
            }
        }
    }
    printf("\n");
    WlanFreeMemory(if_list);
    WlanCloseHandle(hWlan, NULL);
    return 0;
}

/* -------------------------------------------------------------------------
 * 25. SHOW PATH (Pretty-print PATH and flag missing dirs)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowPath(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    DWORD needed = GetEnvironmentVariableA("PATH", NULL, 0);
    if (!needed) { printf("\nPATH is empty.\n\n"); return 0; }
    char *buf = (char*)malloc(needed + 1);
    if (!buf) return 1;
    GetEnvironmentVariableA("PATH", buf, needed + 1);
    printf("\nPATH Entries:\n");
    int idx = 0, missing = 0;
    char *ctx_tok = NULL;
    for (char *tok = strtok_s(buf, ";", &ctx_tok); tok; tok = strtok_s(NULL, ";", &ctx_tok)) {
        DWORD attr = GetFileAttributesA(tok);
        bool ok = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
        if (!ok) missing++;
        printf("  %2d. [%-7s] %s\n", ++idx, ok ? "OK" : "MISSING", tok);
    }
    printf("\nTotal: %d entry(ies) (%d missing)\n\n", idx, missing);
    free(buf);
    return 0;
}

/* -------------------------------------------------------------------------
 * 26. SET PATH ADD|REMOVE <dir> (HKCU\Environment + WM_SETTINGCHANGE)
 * ------------------------------------------------------------------------- */
int SysInfo_SetPath(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET PATH ADD|REMOVE <dir> [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    bool is_add = (_stricmp(argv[2], "ADD") == 0);
    bool is_rem = (_stricmp(argv[2], "REMOVE") == 0 || _stricmp(argv[2], "DELETE") == 0);
    if (!is_add && !is_rem) {
        SI_PrintErr(ctx, "INVOPT", "Expected ADD or REMOVE, got '%s'", argv[2]);
        return 1;
    }
    char desc[512];
    snprintf(desc, sizeof(desc), "%s '%s' %s user PATH", is_add ? "add" : "remove", argv[3], is_add ? "to" : "from");
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set path", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;

    HKEY hk = NULL;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Environment", 0, KEY_READ | KEY_SET_VALUE, &hk) != ERROR_SUCCESS) {
        SI_PrintErr(ctx, "REGFAIL", "Cannot open HKCU\\Environment");
        return 1;
    }
    DWORD type = 0, len = 0;
    RegQueryValueExA(hk, "Path", NULL, &type, NULL, &len);
    char *cur = (char*)calloc(len + strlen(argv[3]) + 16, 1);
    if (!cur) { RegCloseKey(hk); return 1; }
    if (len > 0) RegQueryValueExA(hk, "Path", NULL, &type, (LPBYTE)cur, &len);

    char *out = (char*)calloc(len + strlen(argv[3]) + 16, 1);
    if (!out) { free(cur); RegCloseKey(hk); return 1; }
    bool found = false;
    char *tok_ctx = NULL;
    for (char *tok = strtok_s(cur, ";", &tok_ctx); tok; tok = strtok_s(NULL, ";", &tok_ctx)) {
        if (_stricmp(tok, argv[3]) == 0) {
            found = true;
            if (is_rem) continue;
        }
        if (out[0]) strcat(out, ";");
        strcat(out, tok);
    }
    if (is_add && !found) {
        if (out[0]) strcat(out, ";");
        strcat(out, argv[3]);
    }
    LONG wrc = RegSetValueExA(hk, "Path", 0, REG_EXPAND_SZ, (const BYTE*)out, (DWORD)(strlen(out) + 1));
    RegCloseKey(hk);
    free(cur); free(out);
    if (wrc != ERROR_SUCCESS) {
        SI_PrintErr(ctx, "REGFAIL", "RegSetValueExA failed (error %ld)", wrc);
        return 1;
    }
    DWORD_PTR res = 0;
    SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)"Environment", SMTO_ABORTIFHUNG, 1000, &res);
    printf("%%SET-S-PATH, User PATH updated (%s '%s')\n", is_add ? "added" : "removed", argv[3]);
    return 0;
}

/* -------------------------------------------------------------------------
 * 27 & 28. SET HIDDEN / SET READONLY <file> ON|OFF
 * ------------------------------------------------------------------------- */
static int SI_SetFileAttrFlag(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals, DWORD flag, const char *label) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET %s <file> ON|OFF [/DRYRUN] [/CONFIRM]", label);
        return 1;
    }
    bool on = (_stricmp(argv[3], "ON") == 0 || _stricmp(argv[3], "TRUE") == 0 || _stricmp(argv[3], "1") == 0);
    bool off = (_stricmp(argv[3], "OFF") == 0 || _stricmp(argv[3], "FALSE") == 0 || _stricmp(argv[3], "0") == 0);
    if (!on && !off) {
        SI_PrintErr(ctx, "INVOPT", "Expected ON or OFF, got '%s'", argv[3]);
        return 1;
    }
    char desc[512];
    snprintf(desc, sizeof(desc), "set %s %s on '%s'", label, on ? "ON" : "OFF", argv[2]);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set attribute", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;
    DWORD attr = GetFileAttributesA(argv[2]);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        SI_PrintErr(ctx, "NOFILE", "File not found: %s", argv[2]);
        return 1;
    }
    if (on) attr |= flag; else attr &= ~flag;
    if (!SetFileAttributesA(argv[2], attr)) {
        SI_PrintErr(ctx, "ATTRFAIL", "SetFileAttributesA failed (error %lu)", GetLastError());
        return 1;
    }
    printf("%%SET-S-%s, %s set to %s on %s\n", label, label, on ? "ON" : "OFF", argv[2]);
    return 0;
}

int SysInfo_SetHidden(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    return SI_SetFileAttrFlag(ctx, argc, argv, quals, FILE_ATTRIBUTE_HIDDEN, "HIDDEN");
}

int SysInfo_SetReadonly(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    return SI_SetFileAttrFlag(ctx, argc, argv, quals, FILE_ATTRIBUTE_READONLY, "READONLY");
}

/* -------------------------------------------------------------------------
 * 29. SET POWER <BALANCED|HIGH|SAVER>
 * ------------------------------------------------------------------------- */
int SysInfo_SetPower(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 3) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET POWER <BALANCED|HIGH|SAVER> [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    static const GUID kBalanced = { 0x381b4222, 0xf694, 0x41f0, { 0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e } };
    static const GUID kHigh     = { 0x8c5e7fda, 0xe8bf, 0x4a96, { 0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c } };
    static const GUID kSaver    = { 0xa1841308, 0x3541, 0x4fab, { 0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a } };
    const GUID *scheme = NULL;
    const char *name = argv[2];
    if (MatchesPrefix(argv[2], "BALANCED")) scheme = &kBalanced;
    else if (MatchesPrefix(argv[2], "HIGH") || MatchesPrefix(argv[2], "PERF")) scheme = &kHigh;
    else if (MatchesPrefix(argv[2], "SAVER") || MatchesPrefix(argv[2], "LOW")) scheme = &kSaver;
    else {
        SI_PrintErr(ctx, "INVPWR", "Unknown power scheme '%s' (use BALANCED, HIGH, or SAVER)", argv[2]);
        return 1;
    }
    char desc[160];
    snprintf(desc, sizeof(desc), "switch active power scheme to %s", name);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set power", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;
    DWORD rc = PowerSetActiveScheme(NULL, scheme);
    if (rc != ERROR_SUCCESS) {
        SI_PrintErr(ctx, "PWRFAIL", "PowerSetActiveScheme failed (error %lu)", rc);
        return 1;
    }
    printf("%%SET-S-POWER, Active power scheme set to %s\n", name);
    return 0;
}

/* -------------------------------------------------------------------------
 * 30. SET SCHEDULE <task> ENABLE|DISABLE|RUN|STOP|DELETE (pure COM)
 * ------------------------------------------------------------------------- */
int SysInfo_SetSchedule(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET SCHEDULE <task-name> <ENABLE|DISABLE|RUN|STOP|DELETE> [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    const char *task_name = argv[2];
    const char *action = argv[3];
    bool is_enable  = MatchesPrefix(action, "ENABLE");
    bool is_disable = MatchesPrefix(action, "DISABLE");
    bool is_run     = MatchesPrefix(action, "RUN");
    bool is_stop    = MatchesPrefix(action, "STOP");
    bool is_delete  = MatchesPrefix(action, "DELETE") || MatchesPrefix(action, "REMOVE");
    if (!is_enable && !is_disable && !is_run && !is_stop && !is_delete) {
        SI_PrintErr(ctx, "INVACT", "Unknown action '%s' (use ENABLE, DISABLE, RUN, STOP, or DELETE)", action);
        return 1;
    }
    char desc[320];
    snprintf(desc, sizeof(desc), "%s scheduled task '%s'", action, task_name);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set schedule", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    bool need_uninit = SUCCEEDED(hr);
    if (hr == RPC_E_CHANGED_MODE) need_uninit = false;

    ITaskService *svc = NULL;
    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void**)&svc);
    if (FAILED(hr) || !svc) {
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "TSFAIL", "Cannot create Task Scheduler COM instance (0x%08lX)", (unsigned long)hr);
        return 1;
    }
    VARIANT empty; VariantInit(&empty);
    hr = svc->lpVtbl->Connect(svc, empty, empty, empty, empty);
    if (FAILED(hr)) {
        svc->lpVtbl->Release(svc);
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "TSFAIL", "Task Scheduler Connect failed (0x%08lX)", (unsigned long)hr);
        return 1;
    }
    ITaskFolder *root = NULL;
    BSTR bfolder = SysAllocString(L"\\");
    hr = svc->lpVtbl->GetFolder(svc, bfolder, &root);
    SysFreeString(bfolder);
    if (FAILED(hr) || !root) {
        svc->lpVtbl->Release(svc);
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "TSFAIL", "GetFolder(\\) failed (0x%08lX)", (unsigned long)hr);
        return 1;
    }

    wchar_t wname[256] = {0};
    MultiByteToWideChar(CP_ACP, 0, task_name, -1, wname, 256);
    BSTR bname = SysAllocString(wname);

    if (is_delete) {
        hr = root->lpVtbl->DeleteTask(root, bname, 0);
        SysFreeString(bname);
        root->lpVtbl->Release(root);
        svc->lpVtbl->Release(svc);
        if (need_uninit) CoUninitialize();
        if (FAILED(hr)) {
            SI_PrintErr(ctx, "TSFAIL", "DeleteTask('%s') failed (0x%08lX)", task_name, (unsigned long)hr);
            return 1;
        }
        printf("%%SET-S-SCHEDULE, Deleted scheduled task '%s'\n", task_name);
        return 0;
    }

    IRegisteredTask *task = NULL;
    hr = root->lpVtbl->GetTask(root, bname, &task);
    SysFreeString(bname);
    if (FAILED(hr) || !task) {
        root->lpVtbl->Release(root);
        svc->lpVtbl->Release(svc);
        if (need_uninit) CoUninitialize();
        SI_PrintErr(ctx, "NOTASK", "Scheduled task '%s' not found in root \\ (0x%08lX)", task_name, (unsigned long)hr);
        return 1;
    }

    if (is_enable || is_disable) {
        hr = task->lpVtbl->put_Enabled(task, is_enable ? VARIANT_TRUE : VARIANT_FALSE);
    } else if (is_run) {
        IRunningTask *running = NULL;
        hr = task->lpVtbl->Run(task, empty, &running);
        if (running) running->lpVtbl->Release(running);
    } else if (is_stop) {
        hr = task->lpVtbl->Stop(task, 0);
    }

    task->lpVtbl->Release(task);
    root->lpVtbl->Release(root);
    svc->lpVtbl->Release(svc);
    if (need_uninit) CoUninitialize();

    if (FAILED(hr)) {
        SI_PrintErr(ctx, "TSFAIL", "SET SCHEDULE %s on '%s' failed (0x%08lX)", action, task_name, (unsigned long)hr);
        return 1;
    }
    printf("%%SET-S-SCHEDULE, Task '%s' %s completed\n", task_name, action);
    return 0;
}

/* -------------------------------------------------------------------------
 * 31. SHOW USB (SetupDiGetClassDevsA — setupapi.lib)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowUsb(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv;
    int top_n = SI_GetTopLimit(quals, 30);
    HDEVINFO devs = SetupDiGetClassDevsA(NULL, "USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (devs == INVALID_HANDLE_VALUE) {
        SI_PrintErr(ctx, "USBFAIL", "SetupDiGetClassDevsA failed (error %lu)", GetLastError());
        return 1;
    }
    printf("\nConnected USB Devices:\n");
    printf("  %-44s %s\n", "Device Description", "Manufacturer");
    printf("  %-44s %s\n", "--------------------------------------------", "----------------------------");
    SP_DEVINFO_DATA info;
    info.cbSize = sizeof(info);
    int total = 0, shown = 0;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devs, i, &info); ++i) {
        char desc[256] = "", mfg[128] = "-";
        DWORD reg_type = 0;
        if (!SetupDiGetDeviceRegistryPropertyA(devs, &info, SPDRP_FRIENDLYNAME, &reg_type, (PBYTE)desc, sizeof(desc) - 1, NULL) || !desc[0]) {
            SetupDiGetDeviceRegistryPropertyA(devs, &info, SPDRP_DEVICEDESC, &reg_type, (PBYTE)desc, sizeof(desc) - 1, NULL);
        }
        if (!desc[0]) CopyString(desc, sizeof(desc), "<USB device>");
        SetupDiGetDeviceRegistryPropertyA(devs, &info, SPDRP_MFG, &reg_type, (PBYTE)mfg, sizeof(mfg) - 1, NULL);
        total++;
        if (top_n > 0 && shown >= top_n) continue;
        printf("  %-44.44s %.32s\n", desc, mfg[0] ? mfg : "-");
        shown++;
    }
    SetupDiDestroyDeviceInfoList(devs);
    printf("\nShown: %d of %d USB device(s)\n\n", shown, total);
    return 0;
}

/* -------------------------------------------------------------------------
 * 32. SHOW BLUETOOTH (BluetoothFindFirstRadio / BluetoothFindFirstDevice)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowBluetooth(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv;
    int top_n = SI_GetTopLimit(quals, 30);
    BLUETOOTH_FIND_RADIO_PARAMS rparams = { sizeof(rparams) };
    HANDLE hRadio = NULL;
    HBLUETOOTH_RADIO_FIND hRFind = BluetoothFindFirstRadio(&rparams, &hRadio);
    printf("\nBluetooth Radios:\n");
    int radios = 0;
    if (hRFind) {
        do {
            BLUETOOTH_RADIO_INFO rinfo; rinfo.dwSize = sizeof(rinfo);
            if (BluetoothGetRadioInfo(hRadio, &rinfo) == ERROR_SUCCESS) {
                char name[256] = "";
                WideCharToMultiByte(CP_ACP, 0, rinfo.szName, -1, name, sizeof(name), NULL, NULL);
                printf("  [%d] %s (%02X:%02X:%02X:%02X:%02X:%02X)\n",
                    ++radios, name[0] ? name : "Bluetooth Radio",
                    rinfo.address.rgBytes[5], rinfo.address.rgBytes[4], rinfo.address.rgBytes[3],
                    rinfo.address.rgBytes[2], rinfo.address.rgBytes[1], rinfo.address.rgBytes[0]);
            }
            CloseHandle(hRadio);
        } while (BluetoothFindNextRadio(hRFind, &hRadio));
        BluetoothFindRadioClose(hRFind);
    } else {
        printf("  (no active Bluetooth radio found)\n");
    }

    printf("\nPaired / Remembered Bluetooth Devices:\n");
    printf("  %-32s %-19s %s\n", "Name", "Address", "State");
    printf("  %-32s %-19s %s\n", "--------------------------------", "-------------------", "------------------");
    BLUETOOTH_DEVICE_SEARCH_PARAMS dparams;
    ZeroMemory(&dparams, sizeof(dparams));
    dparams.dwSize = sizeof(dparams);
    dparams.fReturnAuthenticated = TRUE;
    dparams.fReturnRemembered = TRUE;
    dparams.fReturnConnected = TRUE;
    dparams.fReturnUnknown = FALSE;
    dparams.fIssueInquiry = FALSE;
    BLUETOOTH_DEVICE_INFO dinfo;
    ZeroMemory(&dinfo, sizeof(dinfo));
    dinfo.dwSize = sizeof(dinfo);
    HBLUETOOTH_DEVICE_FIND hDFind = BluetoothFindFirstDevice(&dparams, &dinfo);
    int total = 0, shown = 0;
    if (hDFind) {
        do {
            total++;
            if (top_n > 0 && shown >= top_n) continue;
            char name[256] = "";
            WideCharToMultiByte(CP_ACP, 0, dinfo.szName, -1, name, sizeof(name), NULL, NULL);
            char addr[24];
            snprintf(addr, sizeof(addr), "%02X:%02X:%02X:%02X:%02X:%02X",
                dinfo.Address.rgBytes[5], dinfo.Address.rgBytes[4], dinfo.Address.rgBytes[3],
                dinfo.Address.rgBytes[2], dinfo.Address.rgBytes[1], dinfo.Address.rgBytes[0]);
            const char *st = dinfo.fConnected ? "Connected" :
                             dinfo.fAuthenticated ? "Paired" : "Remembered";
            printf("  %-32.32s %-19s %s\n", name[0] ? name : "<unnamed>", addr, st);
            shown++;
        } while (BluetoothFindNextDevice(hDFind, &dinfo));
        BluetoothFindDeviceClose(hDFind);
    }
    printf("\nTotal: %d radio(s), %d device(s) shown (%d total)\n\n", radios, shown, total);
    return 0;
}

/* -------------------------------------------------------------------------
 * 33. SET USER <username> ENABLE|DISABLE (NetUserGetInfo/NetUserSetInfo)
 * ------------------------------------------------------------------------- */
int SysInfo_SetUser(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET USER <username> <ENABLE|DISABLE> [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    const char *username = argv[2];
    const char *action = argv[3];
    bool is_enable = MatchesPrefix(action, "ENABLE");
    bool is_disable = MatchesPrefix(action, "DISABLE");
    if (!is_enable && !is_disable) {
        SI_PrintErr(ctx, "INVACT", "Expected ENABLE or DISABLE, got '%s'", action);
        return 1;
    }
    char desc[256];
    snprintf(desc, sizeof(desc), "%s local user account '%s'", is_enable ? "ENABLE" : "DISABLE", username);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set user", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;

    wchar_t wuser[256] = {0};
    MultiByteToWideChar(CP_ACP, 0, username, -1, wuser, 256);

    PUSER_INFO_1 info = NULL;
    NET_API_STATUS rc = NetUserGetInfo(NULL, wuser, 1, (LPBYTE*)&info);
    if (rc != NERR_Success || !info) {
        SI_PrintErr(ctx, "NOUSER", "Cannot query local user '%s' (NetUserGetInfo error %lu)", username, (unsigned long)rc);
        return 1;
    }
    DWORD flags = info->usri1_flags;
    NetApiBufferFree(info);

    if (is_disable) flags |= UF_ACCOUNTDISABLE;
    else flags &= ~UF_ACCOUNTDISABLE;

    USER_INFO_1008 u1008;
    u1008.usri1008_flags = flags;
    DWORD parm_err = 0;
    rc = NetUserSetInfo(NULL, wuser, 1008, (LPBYTE)&u1008, &parm_err);
    if (rc != NERR_Success) {
        SI_PrintErr(ctx, "USERFAIL", "NetUserSetInfo failed for '%s' (error %lu; run elevated?)", username, (unsigned long)rc);
        return 1;
    }
    printf("%%SET-S-USER, Local user '%s' %s\n", username, is_enable ? "enabled" : "disabled");
    return 0;
}

/* -------------------------------------------------------------------------
 * 34. SHOW TEMP (Temp directory & Windows known folders via SHGetKnownFolderPath)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowTemp(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    char temp_path[MAX_PATH] = "";
    char env_temp[MAX_PATH] = "";
    char env_tmp[MAX_PATH] = "";
    GetTempPathA((DWORD)sizeof(temp_path), temp_path);
    GetEnvironmentVariableA("TEMP", env_temp, (DWORD)sizeof(env_temp));
    GetEnvironmentVariableA("TMP", env_tmp, (DWORD)sizeof(env_tmp));

    printf("\nTemp & Special Folders (pure Win32):\n\n");
    printf("  %-18s %s\n", "Active Temp Path:", temp_path[0] ? temp_path : "<none>");
    if (env_temp[0]) printf("  %-18s %s\n", "TEMP env:", env_temp);
    if (env_tmp[0])  printf("  %-18s %s\n", "TMP env:", env_tmp);

    if (temp_path[0]) {
        ULARGE_INTEGER free_avail, total_bytes, total_free;
        if (GetDiskFreeSpaceExA(temp_path, &free_avail, &total_bytes, &total_free)) {
            double free_gb = (double)free_avail.QuadPart / (1024.0 * 1024.0 * 1024.0);
            double total_gb = (double)total_bytes.QuadPart / (1024.0 * 1024.0 * 1024.0);
            printf("  %-18s %.2f GB free / %.2f GB total\n", "Temp Volume:", free_gb, total_gb);
        }
    }

    printf("\n  Known Folders:\n");
    typedef struct FolderEntry { const char *label; const KNOWNFOLDERID *id; } FolderEntry;
    const FolderEntry folders[] = {
        { "Profile",      &FOLDERID_Profile },
        { "Desktop",      &FOLDERID_Desktop },
        { "Documents",    &FOLDERID_Documents },
        { "Downloads",    &FOLDERID_Downloads },
        { "AppData",      &FOLDERID_RoamingAppData },
        { "LocalAppData", &FOLDERID_LocalAppData },
        { "ProgramData",  &FOLDERID_ProgramData },
        { "Startup",      &FOLDERID_Startup }
    };
    for (size_t i = 0; i < sizeof(folders) / sizeof(folders[0]); ++i) {
        PWSTR wpath = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(folders[i].id, 0, NULL, &wpath)) && wpath) {
            char path[MAX_PATH] = "";
            WideCharToMultiByte(CP_ACP, 0, wpath, -1, path, (int)sizeof(path), NULL, NULL);
            printf("  %-18s %s\n", folders[i].label, path);
            CoTaskMemFree(wpath);
        }
    }
    printf("\n");
    return 0;
}

/* -------------------------------------------------------------------------
 * 35. SHOW TPM (via dynamic tbs.dll -> Tbsi_GetDeviceInfo)
 * ------------------------------------------------------------------------- */
typedef struct WclTpmDeviceInfo {
    UINT32 structVersion;
    UINT32 tpmVersion;
    UINT32 tpmInterfaceType;
    UINT32 tpmImpRevision;
} WclTpmDeviceInfo;

typedef UINT32 (WINAPI *PFN_Tbsi_GetDeviceInfo)(UINT32 size, PVOID info);

int SysInfo_ShowTpm(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)argc; (void)argv; (void)quals;
    HMODULE hTbs = LoadLibraryA("tbs.dll");
    if (!hTbs) {
        SI_PrintErr(ctx, "NOTBS", "Unable to load tbs.dll (error %lu)", (unsigned long)GetLastError());
        return 1;
    }
    PFN_Tbsi_GetDeviceInfo pGetInfo = (PFN_Tbsi_GetDeviceInfo)GetProcAddress(hTbs, "Tbsi_GetDeviceInfo");
    if (!pGetInfo) {
        FreeLibrary(hTbs);
        SI_PrintErr(ctx, "NOTBS", "Tbsi_GetDeviceInfo not available on this Windows version");
        return 1;
    }

    WclTpmDeviceInfo info;
    ZeroMemory(&info, sizeof(info));
    UINT32 rc = pGetInfo((UINT32)sizeof(info), &info);
    FreeLibrary(hTbs);

    printf("\nTrusted Platform Module (TPM) Status:\n\n");
    if (rc == 0x8028400FU) { /* TBS_E_TPM_NOT_FOUND */
        printf("  TPM Present:       NO (not detected)\n\n");
        return 0;
    }
    if (rc != 0) {
        printf("  TPM Query Status:  Error 0x%08lX (run elevated or check BIOS)\n\n", (unsigned long)rc);
        return 0;
    }

    const char *ver = (info.tpmVersion == 1) ? "1.2" :
                      (info.tpmVersion == 2) ? "2.0" : "Unknown";
    const char *iface = (info.tpmInterfaceType == 1) ? "MMIO (TIS)" :
                        (info.tpmInterfaceType == 2) ? "I2C" :
                        (info.tpmInterfaceType == 3) ? "CRB" : "Unknown";
    printf("  TPM Present:       YES\n");
    printf("  Spec Version:      %s (raw %lu)\n", ver, (unsigned long)info.tpmVersion);
    printf("  Interface Type:    %s (raw %lu)\n", iface, (unsigned long)info.tpmInterfaceType);
    printf("  Impl Revision:     0x%08lX\n\n", (unsigned long)info.tpmImpRevision);
    return 0;
}

/* -------------------------------------------------------------------------
 * 36. SHOW SMB (active SMB sessions & open shared files via NetSessionEnum/NetFileEnum)
 * ------------------------------------------------------------------------- */
int SysInfo_ShowSmb(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    printf("\nSMB Sessions & Open Shared Files:\n\n");

    PSESSION_INFO_10 sess = NULL;
    DWORD read = 0, total = 0, resume = 0;
    NET_API_STATUS rc = NetSessionEnum(NULL, NULL, NULL, 10, (LPBYTE*)&sess, MAX_PREFERRED_LENGTH, &read, &total, &resume);
    printf("  Active Sessions:\n");
    if (rc == NERR_Success) {
        if (read == 0) {
            printf("    (none)\n");
        } else {
            printf("    %-24s %-20s %-10s %s\n", "Client", "User", "Active(s)", "Idle(s)");
            printf("    %-24s %-20s %-10s %s\n", "------", "----", "---------", "-------");
            for (DWORD i = 0; i < read; ++i) {
                char client[128] = "", user[128] = "";
                if (sess[i].sesi10_cname)
                    WideCharToMultiByte(CP_ACP, 0, sess[i].sesi10_cname, -1, client, (int)sizeof(client), NULL, NULL);
                if (sess[i].sesi10_username)
                    WideCharToMultiByte(CP_ACP, 0, sess[i].sesi10_username, -1, user, (int)sizeof(user), NULL, NULL);
                printf("    %-24.24s %-20.20s %-10lu %lu\n", client, user,
                    (unsigned long)sess[i].sesi10_time, (unsigned long)sess[i].sesi10_idle_time);
            }
        }
        if (sess) NetApiBufferFree(sess);
    } else if (rc == ERROR_ACCESS_DENIED) {
        printf("    Access denied (run elevated to view SMB sessions)\n");
    } else {
        printf("    Unable to query SMB sessions (error %lu)\n", (unsigned long)rc);
    }

    PFILE_INFO_3 files = NULL;
    DWORD_PTR file_resume = 0;
    read = 0; total = 0;
    rc = NetFileEnum(NULL, NULL, NULL, 3, (LPBYTE*)&files, MAX_PREFERRED_LENGTH, &read, &total, &file_resume);
    printf("\n  Open Shared Files:\n");
    if (rc == NERR_Success) {
        if (read == 0) {
            printf("    (none)\n");
        } else {
            printf("    %-8s %-20s %-6s %s\n", "ID", "User", "Locks", "Path");
            printf("    %-8s %-20s %-6s %s\n", "--", "----", "-----", "----");
            for (DWORD i = 0; i < read; ++i) {
                char user[128] = "", path[MAX_PATH] = "";
                if (files[i].fi3_username)
                    WideCharToMultiByte(CP_ACP, 0, files[i].fi3_username, -1, user, (int)sizeof(user), NULL, NULL);
                if (files[i].fi3_pathname)
                    WideCharToMultiByte(CP_ACP, 0, files[i].fi3_pathname, -1, path, (int)sizeof(path), NULL, NULL);
                printf("    %-8lu %-20.20s %-6lu %s\n",
                    (unsigned long)files[i].fi3_id, user, (unsigned long)files[i].fi3_num_locks, path);
            }
        }
        if (files) NetApiBufferFree(files);
    } else if (rc == ERROR_ACCESS_DENIED) {
        printf("    Access denied (run elevated to view open SMB files)\n");
    } else {
        printf("    Unable to query open SMB files (error %lu)\n", (unsigned long)rc);
    }
    printf("\n");
    return 0;
}

/* -------------------------------------------------------------------------
 * 37. SHOW SECUREBOOT (UEFI Secure Boot status via Registry + GetFirmwareType)
 * ------------------------------------------------------------------------- */
typedef BOOL (WINAPI *PFN_GetFirmwareType)(PFIRMWARE_TYPE type);

int SysInfo_ShowSecureBoot(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)ctx; (void)argc; (void)argv; (void)quals;
    printf("\nFirmware & Secure Boot Status:\n\n");

    const char *fw_str = "Unknown";
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    if (hK32) {
        PFN_GetFirmwareType pFw = (PFN_GetFirmwareType)GetProcAddress(hK32, "GetFirmwareType");
        FIRMWARE_TYPE ft = FirmwareTypeUnknown;
        if (pFw && pFw(&ft)) {
            if (ft == FirmwareTypeUefi) fw_str = "UEFI";
            else if (ft == FirmwareTypeBios) fw_str = "Legacy BIOS";
        }
    }
    printf("  Firmware Type:     %s\n", fw_str);

    DWORD enabled = 0;
    DWORD size = sizeof(enabled);
    LONG rc = RegGetValueA(HKEY_LOCAL_MACHINE,
        "SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State",
        "UEFISecureBootEnabled", RRF_RT_REG_DWORD, NULL, &enabled, &size);
    if (rc == ERROR_SUCCESS) {
        printf("  Secure Boot:       %s\n\n", enabled ? "ENABLED" : "DISABLED");
    } else if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) {
        printf("  Secure Boot:       NOT SUPPORTED (key not present)\n\n");
    } else {
        printf("  Secure Boot:       Unable to query (error %ld)\n\n", rc);
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * 38. SET SERVICES <name> <START|STOP|AUTO|MANUAL|DISABLED> [/DRYRUN] [/CONFIRM]
 * ------------------------------------------------------------------------- */
int SysInfo_SetServices(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 4) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET SERVICES <name> <START|STOP|AUTO|MANUAL|DISABLED> [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    const char *svc_name = argv[2];
    const char *action = argv[3];

    bool do_start = MatchesPrefix(action, "START");
    bool do_stop = MatchesPrefix(action, "STOP");
    bool do_auto = MatchesPrefix(action, "AUTO");
    bool do_manual = MatchesPrefix(action, "MANUAL") || MatchesPrefix(action, "DEMAND");
    bool do_disabled = MatchesPrefix(action, "DISABLED");

    if (!do_start && !do_stop && !do_auto && !do_manual && !do_disabled) {
        SI_PrintErr(ctx, "INVACT", "Expected START, STOP, AUTO, MANUAL, or DISABLED, got '%s'", action);
        return 1;
    }

    const char *label = do_start ? "START" : do_stop ? "STOP" :
                        do_auto ? "AUTO" : do_manual ? "MANUAL" : "DISABLED";
    char desc[256];
    snprintf(desc, sizeof(desc), "%s service '%s'", label, svc_name);
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set services", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;

    DWORD access = (do_start ? SERVICE_START : 0) |
                   (do_stop ? SERVICE_STOP : 0) |
                   ((do_auto || do_manual || do_disabled) ? SERVICE_CHANGE_CONFIG : 0) |
                   SERVICE_QUERY_STATUS;

    SC_HANDLE hScm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hScm) {
        SI_PrintErr(ctx, "SCMFAIL", "Unable to open Service Control Manager (error %lu; run elevated?)",
            (unsigned long)GetLastError());
        return 1;
    }
    SC_HANDLE hSvc = OpenServiceA(hScm, svc_name, access);
    if (!hSvc) {
        DWORD err = GetLastError();
        CloseServiceHandle(hScm);
        SI_PrintErr(ctx, "SVCFAIL", "Unable to open service '%s' (error %lu; run elevated?)",
            svc_name, (unsigned long)err);
        return 1;
    }

    BOOL ok = FALSE;
    DWORD err = 0;
    if (do_start) {
        ok = StartServiceA(hSvc, 0, NULL);
        if (!ok) err = GetLastError();
    } else if (do_stop) {
        SERVICE_STATUS st;
        ok = ControlService(hSvc, SERVICE_CONTROL_STOP, &st);
        if (!ok) err = GetLastError();
    } else {
        DWORD start_type = do_auto ? SERVICE_AUTO_START :
                           do_manual ? SERVICE_DEMAND_START : SERVICE_DISABLED;
        ok = ChangeServiceConfigA(hSvc, SERVICE_NO_CHANGE, start_type, SERVICE_NO_CHANGE,
            NULL, NULL, NULL, NULL, NULL, NULL, NULL);
        if (!ok) err = GetLastError();
    }

    CloseServiceHandle(hSvc);
    CloseServiceHandle(hScm);

    if (!ok) {
        SI_PrintErr(ctx, "SVCFAIL", "Failed to set service '%s' to %s (error %lu)",
            svc_name, label, (unsigned long)err);
        return 1;
    }
    printf("%%SET-S-SERVICES, Service '%s' -> %s\n", svc_name, label);
    return 0;
}

/* -------------------------------------------------------------------------
 * 39. SET PROXY <host:port|url|OFF> [/BYPASS=list] [/DRYRUN] [/CONFIRM]
 * ------------------------------------------------------------------------- */
typedef BOOL (WINAPI *PFN_InternetSetOptionA)(LPVOID hInternet, DWORD option, LPVOID buf, DWORD len);

int SysInfo_SetProxy(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    if (argc < 3) {
        SI_PrintErr(ctx, "INSFARG", "Usage: SET PROXY <host:port|OFF> [/BYPASS=list] [/DRYRUN] [/CONFIRM]");
        return 1;
    }
    const char *target = argv[2];
    bool disable = (_stricmp(target, "OFF") == 0 ||
                    _stricmp(target, "DISABLE") == 0 ||
                    _stricmp(target, "NONE") == 0);
    const char *bypass = quals ? GetQualifierValueByPrefix(quals, "BYPASS") : NULL;

    char desc[512];
    if (disable) {
        snprintf(desc, sizeof(desc), "disable WinINET system proxy");
    } else if (bypass && bypass[0]) {
        snprintf(desc, sizeof(desc), "enable WinINET proxy '%s' (bypass: %s)", target, bypass);
    } else {
        snprintf(desc, sizeof(desc), "enable WinINET proxy '%s'", target);
    }
    if (quals && quals->HasQualifier(quals, "DRYRUN")) { ReportDryRun(ctx, "set proxy", desc); return 0; }
    if (!SI_ConfirmAction(ctx, quals, desc)) return 0;

    HKEY hKey = NULL;
    LONG rc = RegCreateKeyExA(HKEY_CURRENT_USER,
        "Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings",
        0, NULL, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &hKey, NULL);
    if (rc != ERROR_SUCCESS || !hKey) {
        SI_PrintErr(ctx, "REGFAIL", "Unable to open Internet Settings key (error %ld)", rc);
        return 1;
    }

    DWORD enable = disable ? 0 : 1;
    rc = RegSetValueExA(hKey, "ProxyEnable", 0, REG_DWORD, (const BYTE*)&enable, sizeof(enable));
    if (rc == ERROR_SUCCESS && !disable) {
        rc = RegSetValueExA(hKey, "ProxyServer", 0, REG_SZ,
            (const BYTE*)target, (DWORD)(strlen(target) + 1));
    }
    if (rc == ERROR_SUCCESS && bypass && bypass[0]) {
        rc = RegSetValueExA(hKey, "ProxyOverride", 0, REG_SZ,
            (const BYTE*)bypass, (DWORD)(strlen(bypass) + 1));
    }
    RegCloseKey(hKey);

    if (rc != ERROR_SUCCESS) {
        SI_PrintErr(ctx, "REGFAIL", "Unable to write proxy settings (error %ld)", rc);
        return 1;
    }

    /* Notify WinINET / browsers of the setting change (INTERNET_OPTION_SETTINGS_CHANGED=39, REFRESH=37) */
    HMODULE hWininet = LoadLibraryA("wininet.dll");
    if (hWininet) {
        PFN_InternetSetOptionA pOpt = (PFN_InternetSetOptionA)GetProcAddress(hWininet, "InternetSetOptionA");
        if (pOpt) {
            pOpt(NULL, 39, NULL, 0);
            pOpt(NULL, 37, NULL, 0);
        }
        FreeLibrary(hWininet);
    }

    if (disable) {
        printf("%%SET-S-PROXY, System proxy disabled\n");
    } else {
        printf("%%SET-S-PROXY, System proxy set to %s\n", target);
    }
    return 0;
}
