#ifndef WCL_SYSINFO_NATIVE_H
#define WCL_SYSINFO_NATIVE_H

#include "../include/wcl_internal.h"

/* Native pure-Win32 SHOW handlers (zero external tools / zero PowerShell) */
int SysInfo_ShowStartup(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowSoftware(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowHotfix(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowDns(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowRoutes(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowArp(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowShares(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowSessions(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowDrivers(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowEventLog(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowPower(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowHosts(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowBitlocker(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowSchedule(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowHardware(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowCertificates(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowTimezone(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowWifi(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowPath(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowUsb(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowBluetooth(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowTemp(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowTpm(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowSmb(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_ShowSecureBoot(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);

/* Native pure-Win32 SET handlers (zero external tools / zero PowerShell) */
int SysInfo_SetClipboard(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetPriority(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetAffinity(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetTitle(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetHosts(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetDns(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetPath(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetHidden(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetReadonly(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetPower(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetSchedule(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetUser(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetServices(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);
int SysInfo_SetProxy(ExecutionContext *ctx, int argc, char **argv, QualifierList *quals);

#endif
