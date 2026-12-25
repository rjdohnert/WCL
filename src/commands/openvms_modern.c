#define _CRT_SECURE_NO_WARNINGS
#include "openvms_modern.h"
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <ntsecapi.h>
#include <shellapi.h>

#pragma comment(lib, "wintrust.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")

/* -------------------------------------------------------------------------
 * 1. VERIFY <file> (Pure Win32 Authenticode verification via WinVerifyTrust)
 * ------------------------------------------------------------------------- */
typedef struct VerifyCommand { struct ICommand base; } VerifyCommand;

static int VerifyCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: VERIFY <file>");
        return 1;
    }
    const char *path = argv[1];
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
        char msg[320];
        snprintf(msg, sizeof(msg), "File not found: %s", path);
        ctx->PrintStatus(ctx, 'E', "NOFILE", msg);
        return 1;
    }
    wchar_t wpath[MAX_PATH] = {0};
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);

    WINTRUST_FILE_INFO fi;
    ZeroMemory(&fi, sizeof(fi));
    fi.cbStruct = sizeof(fi);
    fi.pcwszFilePath = wpath;

    WINTRUST_DATA wtd;
    ZeroMemory(&wtd, sizeof(wtd));
    wtd.cbStruct = sizeof(wtd);
    wtd.dwUIChoice = WTD_UI_NONE;
    wtd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wtd.dwUnionChoice = WTD_CHOICE_FILE;
    wtd.pFile = &fi;
    wtd.dwStateAction = WTD_STATEACTION_VERIFY;
    wtd.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;

    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    LONG status = WinVerifyTrust(NULL, &policy, &wtd);

    /* Extract signer subject name if embedded signature exists */
    char signer[256] = "(unavailable)";
    DWORD enc = 0, ctype = 0, ftype = 0;
    HCERTSTORE hStore = NULL;
    HCRYPTMSG hMsg = NULL;
    if (CryptQueryObject(CERT_QUERY_OBJECT_FILE, wpath,
            CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
            CERT_QUERY_FORMAT_FLAG_BINARY, 0,
            &enc, &ctype, &ftype, &hStore, &hMsg, NULL)) {
        DWORD sz = 0;
        if (CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, NULL, &sz) && sz > 0) {
            PCMSG_SIGNER_INFO si = (PCMSG_SIGNER_INFO)malloc(sz);
            if (si && CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, si, &sz)) {
                CERT_INFO ci;
                ZeroMemory(&ci, sizeof(ci));
                ci.Issuer = si->Issuer;
                ci.SerialNumber = si->SerialNumber;
                PCCERT_CONTEXT cert = CertFindCertificateInStore(
                    hStore, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0,
                    CERT_FIND_SUBJECT_CERT, &ci, NULL);
                if (cert) {
                    CertGetNameStringA(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, signer, sizeof(signer));
                    CertFreeCertificateContext(cert);
                }
            }
            free(si);
        }
        if (hMsg) CryptMsgClose(hMsg);
        if (hStore) CertCloseStore(hStore, 0);
    }

    wtd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(NULL, &policy, &wtd);

    const char *label = "INVALID";
    int rc = 1;
    if (status == ERROR_SUCCESS) { label = "VALID"; rc = 0; }
    else if (status == TRUST_E_NOSIGNATURE) { label = "NOT_SIGNED"; }
    else if (status == TRUST_E_EXPLICIT_DISTRUST) { label = "UNTRUSTED"; }
    else if (status == TRUST_E_SUBJECT_NOT_TRUSTED) { label = "NOT_TRUSTED"; }
    else if (status == CERT_E_EXPIRED) { label = "EXPIRED"; }

    printf("\nAuthenticode Verification:\n");
    printf("  File:    %s\n", path);
    printf("  Status:  %s (0x%08lX)\n", label, (unsigned long)status);
    printf("  Signer:  %s\n\n", signer);
    return rc;
}

static const char* VerifyCmd_GetVerb(ICommand *self) { (void)self; return "VERIFY"; }
static const char* VerifyCmd_GetSummary(ICommand *self) { (void)self; return "Verifies a file's Authenticode digital signature natively."; }
static const char* VerifyCmd_GetHelp(ICommand *self) {
    (void)self;
    return "VERIFY <file>\n"
           "  Checks the Authenticode digital signature of an executable, DLL, or script using Win32\n"
           "  WinVerifyTrust (no PowerShell required). Reports status (VALID, NOT_SIGNED, EXPIRED,\n"
           "  UNTRUSTED, INVALID) and the embedded signer subject name.";
}
static const ICommandVTable VerifyCmd_VTable = { { NULL, NULL }, VerifyCmd_Execute, VerifyCmd_GetVerb, VerifyCmd_GetSummary, VerifyCmd_GetHelp };

/* -------------------------------------------------------------------------
 * 2. SYNTAX <script.wcl|.com> (Static DCL/WCL procedure validator)
 * ------------------------------------------------------------------------- */
typedef struct SyntaxCommand { struct ICommand base; } SyntaxCommand;

typedef struct RefLabel {
    char name[64];
    int line;
    bool is_call;
} RefLabel;

static bool Syn_IsIdentChar(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '$';
}

static int SyntaxCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: SYNTAX <script.wcl|.com>");
        return 1;
    }
    const char *path = argv[1];
    FILE *f = fopen(path, "r");
    if (!f) {
        char msg[320];
        snprintf(msg, sizeof(msg), "Unable to open script: %s", path);
        ctx->PrintStatus(ctx, 'E', "OPENIN", msg);
        return 1;
    }

    char labels[256][64];
    int label_count = 0;
    RefLabel refs[256];
    int ref_count = 0;
    int if_stack[64];
    int if_depth = 0;
    int sub_stack[32];
    int sub_depth = 0;
    int errors = 0;
    int lineno = 0;
    char line[2048];

    while (fgets(line, sizeof(line), f)) {
        lineno++;
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '$') { p++; while (*p == ' ' || *p == '\t') p++; }
        if (*p == '\0' || *p == '\r' || *p == '\n' || *p == '!') continue;

        /* Trim trailing CR/LF */
        size_t len = strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == '\n')) p[--len] = '\0';

        /* Check balanced double quotes outside trailing comment */
        bool in_q = false;
        for (size_t i = 0; i < len; ++i) {
            if (p[i] == '"') in_q = !in_q;
            else if (p[i] == '!' && !in_q) break;
        }
        if (in_q) {
            printf("  [LINE %d] ERROR: Unclosed double quote\n", lineno);
            errors++;
        }

        /* Extract first token */
        char tok1[128] = "";
        size_t ti = 0;
        while (p[ti] && !isspace((unsigned char)p[ti]) && ti < sizeof(tok1) - 1) {
            tok1[ti] = p[ti]; ti++;
        }
        tok1[ti] = '\0';
        char *rest = p + ti;
        while (*rest == ' ' || *rest == '\t') rest++;

        /* Label definition: LABEL: */
        size_t tlen = strlen(tok1);
        if (tlen > 1 && tok1[tlen - 1] == ':') {
            tok1[tlen - 1] = '\0';
            if (label_count < 256) CopyString(labels[label_count++], sizeof(labels[0]), tok1);
            if (_strnicmp(rest, "SUBROUTINE", 10) == 0) {
                if (sub_depth < 32) sub_stack[sub_depth++] = lineno;
            }
            continue;
        }

        if (_stricmp(tok1, "SUBROUTINE") == 0) {
            if (sub_depth < 32) sub_stack[sub_depth++] = lineno;
        } else if (_stricmp(tok1, "ENDSUBROUTINE") == 0) {
            if (sub_depth <= 0) {
                printf("  [LINE %d] ERROR: ENDSUBROUTINE without matching SUBROUTINE\n", lineno);
                errors++;
            } else {
                sub_depth--;
            }
        } else if (_stricmp(tok1, "IF") == 0) {
            /* Block IF ends line with THEN (ignoring trailing comment outside quotes) */
            bool in_str = false;
            char *cmt = NULL;
            for (char *s = rest; *s; ++s) {
                if (*s == '"') in_str = !in_str;
                else if (*s == '!' && !in_str) { cmt = s; break; }
            }
            size_t rlen = cmt ? (size_t)(cmt - rest) : strlen(rest);
            while (rlen > 0 && isspace((unsigned char)rest[rlen - 1])) rlen--;
            if (rlen >= 4 && _strnicmp(rest + rlen - 4, "THEN", 4) == 0 &&
                (rlen == 4 || isspace((unsigned char)rest[rlen - 5]))) {
                if (if_depth < 64) if_stack[if_depth++] = lineno;
            }
        } else if (_stricmp(tok1, "ENDIF") == 0) {
            if (if_depth <= 0) {
                printf("  [LINE %d] ERROR: ENDIF without matching IF ... THEN\n", lineno);
                errors++;
            } else {
                if_depth--;
            }
        } else if (_stricmp(tok1, "GOTO") == 0 || _stricmp(tok1, "CALL") == 0) {
            char target[64] = "";
            size_t gi = 0;
            while (rest[gi] && Syn_IsIdentChar(rest[gi]) && gi < sizeof(target) - 1) {
                target[gi] = rest[gi]; gi++;
            }
            target[gi] = '\0';
            if (target[0] && ref_count < 256) {
                CopyString(refs[ref_count].name, sizeof(refs[0].name), target);
                refs[ref_count].line = lineno;
                refs[ref_count].is_call = (_stricmp(tok1, "CALL") == 0);
                ref_count++;
            }
        }
    }
    fclose(f);

    for (int i = 0; i < if_depth; ++i) {
        printf("  [LINE %d] ERROR: Unclosed IF ... THEN (missing ENDIF)\n", if_stack[i]);
        errors++;
    }
    for (int i = 0; i < sub_depth; ++i) {
        printf("  [LINE %d] ERROR: Unclosed SUBROUTINE (missing ENDSUBROUTINE)\n", sub_stack[i]);
        errors++;
    }
    for (int i = 0; i < ref_count; ++i) {
        bool found = false;
        for (int j = 0; j < label_count; ++j) {
            if (_stricmp(refs[i].name, labels[j]) == 0) { found = true; break; }
        }
        if (!found) {
            printf("  [LINE %d] ERROR: Undefined %s label '%s'\n",
                refs[i].line, refs[i].is_call ? "CALL" : "GOTO", refs[i].name);
            errors++;
        }
    }

    if (errors == 0) {
        printf("%%SYNTAX-S-OK, %s: %d line(s) checked, 0 error(s), %d label(s)\n", path, lineno, label_count);
        return 0;
    }
    printf("%%SYNTAX-E-FAIL, %s: %d error(s) found across %d line(s)\n", path, errors, lineno);
    return 1;
}

static const char* SyntaxCmd_GetVerb(ICommand *self) { (void)self; return "SYNTAX"; }
static const char* SyntaxCmd_GetSummary(ICommand *self) { (void)self; return "Statically validates a .wcl or .com script without executing it."; }
static const char* SyntaxCmd_GetHelp(ICommand *self) {
    (void)self;
    return "SYNTAX <script.wcl|.com>\n"
           "  Performs static checks on a WCL/DCL script: unclosed double quotes, unmatched\n"
           "  IF...THEN / ENDIF blocks, unmatched SUBROUTINE / ENDSUBROUTINE blocks, and\n"
           "  undefined GOTO / CALL label targets.";
}
static const ICommandVTable SyntaxCmd_VTable = { { NULL, NULL }, SyntaxCmd_Execute, SyntaxCmd_GetVerb, SyntaxCmd_GetSummary, SyntaxCmd_GetHelp };

/* -------------------------------------------------------------------------
 * 3. TCPIP (Unified modern OpenVMS TCP/IP facade over native Win32 built-ins)
 * ------------------------------------------------------------------------- */
typedef struct TcpipCommand { struct ICommand base; } TcpipCommand;

static int TcpipCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) {
        printf("\nTCPIP Subcommands (native Win32 facade):\n");
        printf("  TCPIP SHOW INTERFACE      Network adapters and IP configuration\n");
        printf("  TCPIP SHOW ROUTE[S]       IPv4/IPv6 routing table\n");
        printf("  TCPIP SHOW DNS            Configured DNS servers per adapter\n");
        printf("  TCPIP SHOW ARP            IPv4/IPv6 neighbor/ARP cache\n");
        printf("  TCPIP SHOW SERVICE|PORTS  Listening TCP/UDP ports (IPv4 & IPv6)\n");
        printf("  TCPIP PING <host>         ICMP echo ping\n\n");
        return 0;
    }
    CommandRegistry *reg = (CommandRegistry*)ctx->registry;
    if (MatchesPrefix(argv[1], "PING") && argc >= 3) {
        char cmd[256];
        snprintf(cmd, sizeof(cmd), "PING %s", argv[2]);
        return ExecuteCommandLine(ctx, reg, cmd, false);
    }
    if (MatchesPrefix(argv[1], "SHOW") && argc >= 3) {
        if (MatchesPrefix(argv[2], "INTERFACE")) return ExecuteCommandLine(ctx, reg, "SHOW NETWORK", false);
        if (MatchesPrefix(argv[2], "ROUTE"))     return ExecuteCommandLine(ctx, reg, "SHOW ROUTES", false);
        if (MatchesPrefix(argv[2], "DNS"))       return ExecuteCommandLine(ctx, reg, "SHOW DNS", false);
        if (MatchesPrefix(argv[2], "ARP"))       return ExecuteCommandLine(ctx, reg, "SHOW ARP", false);
        if (MatchesPrefix(argv[2], "SERVICE") || MatchesPrefix(argv[2], "PORTS"))
            return ExecuteCommandLine(ctx, reg, "SHOW PORTS", false);
    }
    ctx->PrintStatus(ctx, 'E', "IVSUBVERB", "Unknown TCPIP subcommand; run TCPIP with no arguments for usage");
    return 1;
}

static const char* TcpipCmd_GetVerb(ICommand *self) { (void)self; return "TCPIP"; }
static const char* TcpipCmd_GetSummary(ICommand *self) { (void)self; return "Modern OpenVMS unified TCP/IP facade over native Win32 diagnostics."; }
static const char* TcpipCmd_GetHelp(ICommand *self) {
    (void)self;
    return "TCPIP SHOW <INTERFACE|ROUTES|DNS|ARP|SERVICES|PORTS> | TCPIP PING <host>\n"
           "  Unified OpenVMS-style entry point routing directly to WCL's pure-Win32 networking commands.";
}
static const ICommandVTable TcpipCmd_VTable = { { NULL, NULL }, TcpipCmd_Execute, TcpipCmd_GetVerb, TcpipCmd_GetSummary, TcpipCmd_GetHelp };

/* -------------------------------------------------------------------------
 * 4. SETAUDIT (Pure Win32 AuditQuerySystemPolicy — zero auditpol.exe)
 * ------------------------------------------------------------------------- */
typedef struct SetAuditCommand { struct ICommand base; } SetAuditCommand;

static int SetAuditCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)argc; (void)argv; (void)quals;
    GUID *cats = NULL;
    ULONG cat_count = 0;
    if (!AuditEnumerateCategories(&cats, &cat_count)) {
        char msg[160];
        snprintf(msg, sizeof(msg), "AuditEnumerateCategories failed (error %lu; run elevated?)", GetLastError());
        ctx->PrintStatus(ctx, 'E', "AUDFAIL", msg);
        return 1;
    }
    printf("\nWindows Security Audit Policy Categories (%lu):\n", (unsigned long)cat_count);
    printf("  %-36s %s\n", "Category", "Subcategory Policy Summary");
    printf("  %-36s %s\n", "------------------------------------", "------------------------------");
    for (ULONG i = 0; i < cat_count; ++i) {
        LPSTR cname = NULL;
        AuditLookupCategoryNameA(&cats[i], &cname);
        GUID *subs = NULL;
        ULONG sub_count = 0;
        ULONG ok_cnt = 0, fail_cnt = 0;
        if (AuditEnumerateSubCategories(&cats[i], FALSE, &subs, &sub_count) && sub_count > 0) {
            PAUDIT_POLICY_INFORMATION pol = NULL;
            if (AuditQuerySystemPolicy(subs, sub_count, &pol) && pol) {
                for (ULONG j = 0; j < sub_count; ++j) {
                    if (pol[j].AuditingInformation & POLICY_AUDIT_EVENT_SUCCESS) ok_cnt++;
                    if (pol[j].AuditingInformation & POLICY_AUDIT_EVENT_FAILURE) fail_cnt++;
                }
                AuditFree(pol);
            }
            AuditFree(subs);
        }
        printf("  %-36.36s %lu success, %lu failure (of %lu)\n",
            cname ? cname : "<category>",
            (unsigned long)ok_cnt, (unsigned long)fail_cnt, (unsigned long)sub_count);
        if (cname) AuditFree(cname);
    }
    AuditFree(cats);
    printf("\n");
    return 0;
}

static const char* SetAuditCmd_GetVerb(ICommand *self) { (void)self; return "SETAUDIT"; }
static const char* SetAuditCmd_GetSummary(ICommand *self) { (void)self; return "Displays native Windows Security Audit policy categories (no auditpol.exe)."; }
static const char* SetAuditCmd_GetHelp(ICommand *self) {
    (void)self;
    return "SETAUDIT\n"
           "  Queries Windows Security Audit policy via native Win32 AuditQuerySystemPolicy\n"
           "  (requires elevation for full subcategory policy details; zero external tools).";
}
static const ICommandVTable SetAuditCmd_VTable = { { NULL, NULL }, SetAuditCmd_Execute, SetAuditCmd_GetVerb, SetAuditCmd_GetSummary, SetAuditCmd_GetHelp };

/* -------------------------------------------------------------------------
 * 5. KEYSTORE (LIST | EXPIRING | EXPORT | IMPORT via crypt32.lib)
 * ------------------------------------------------------------------------- */
typedef struct KeystoreCommand { struct ICommand base; } KeystoreCommand;

static HCERTSTORE KS_OpenStore(QualifierList *quals, const char **out_name, bool *out_machine) {
    const char *store_name = GetQualifierValueByPrefix(quals, "STORE");
    if (!store_name || !store_name[0]) store_name = "MY";
    bool machine = quals && quals->HasQualifier(quals, "MACHINE");
    if (out_name) *out_name = store_name;
    if (out_machine) *out_machine = machine;
    if (machine) {
        wchar_t wstore[64] = {0};
        MultiByteToWideChar(CP_ACP, 0, store_name, -1, wstore, 64);
        return CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0,
            CERT_SYSTEM_STORE_LOCAL_MACHINE, wstore);
    }
    return CertOpenSystemStoreA(0, store_name);
}

static void KS_FormatThumbprint(PCCERT_CONTEXT cert, char *out, size_t out_size) {
    BYTE hash[20]; DWORD hlen = sizeof(hash);
    if (CertGetCertificateContextProperty(cert, CERT_HASH_PROP_ID, hash, &hlen)) {
        size_t pos = 0;
        for (DWORD i = 0; i < hlen && pos + 2 < out_size; ++i) {
            pos += (size_t)snprintf(out + pos, out_size - pos, "%02X", hash[i]);
        }
        out[pos] = '\0';
    } else {
        CopyString(out, out_size, "");
    }
}

static int KeystoreCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    const char *sub = (argc > 1 && argv[1][0] != '/') ? argv[1] : "LIST";
    const char *store_name = "MY";
    bool machine = false;

    if (MatchesPrefix(sub, "LIST") || MatchesPrefix(sub, "EXPIRING")) {
        bool only_expiring = MatchesPrefix(sub, "EXPIRING");
        int days = 30;
        const char *dv = GetQualifierValueByPrefix(quals, "DAYS");
        if (dv && dv[0]) days = atoi(dv);
        if (days < 0) days = 30;

        HCERTSTORE hStore = KS_OpenStore(quals, &store_name, &machine);
        if (!hStore) {
            ctx->PrintStatus(ctx, 'E', "CERTFAIL", "Cannot open certificate store");
            return 1;
        }
        FILETIME ftNow;
        GetSystemTimeAsFileTime(&ftNow);
        ULARGE_INTEGER now_u;
        now_u.LowPart = ftNow.dwLowDateTime; now_u.HighPart = ftNow.dwHighDateTime;
        ULONGLONG horizon = now_u.QuadPart + ((ULONGLONG)days * 86400ULL * 10000000ULL);

        printf("\nKeystore %s (%s\\%s):\n",
            only_expiring ? "Expiring Certificates" : "Certificates",
            machine ? "LocalMachine" : "CurrentUser", store_name);
        printf("  %-12s %-18s %s\n", "Expires", "Thumbprint", "Subject");
        printf("  %-12s %-18s %s\n", "------------", "------------------", "------------------------------");
        PCCERT_CONTEXT cert = NULL;
        int count = 0;
        while ((cert = CertEnumCertificatesInStore(hStore, cert)) != NULL) {
            ULARGE_INTEGER exp_u;
            exp_u.LowPart = cert->pCertInfo->NotAfter.dwLowDateTime;
            exp_u.HighPart = cert->pCertInfo->NotAfter.dwHighDateTime;
            if (only_expiring && exp_u.QuadPart > horizon) continue;
            SYSTEMTIME st; FileTimeToSystemTime(&cert->pCertInfo->NotAfter, &st);
            char exp[24], tp[64], subj[128] = "<no subject>";
            snprintf(exp, sizeof(exp), "%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
            KS_FormatThumbprint(cert, tp, sizeof(tp));
            CertGetNameStringA(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, subj, sizeof(subj));
            printf("  %-12s %-18.16s %.40s\n", exp, tp, subj);
            count++;
        }
        CertCloseStore(hStore, 0);
        printf("\nTotal: %d certificate(s)%s\n\n", count,
            only_expiring ? " expiring/expired within threshold" : "");
        return 0;
    }

    if (MatchesPrefix(sub, "EXPORT")) {
        if (argc < 4) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: KEYSTORE EXPORT <thumbprint-prefix> <out.cer> [/STORE=MY] [/MACHINE]");
            return 1;
        }
        const char *tp_prefix = argv[2];
        const char *out_path = argv[3];
        if (quals->HasQualifier(quals, "DRYRUN")) {
            char desc[256];
            snprintf(desc, sizeof(desc), "export cert matching '%s' to '%s'", tp_prefix, out_path);
            ReportDryRun(ctx, "keystore export", desc);
            return 0;
        }
        HCERTSTORE hStore = KS_OpenStore(quals, &store_name, &machine);
        if (!hStore) { ctx->PrintStatus(ctx, 'E', "CERTFAIL", "Cannot open certificate store"); return 1; }
        PCCERT_CONTEXT cert = NULL;
        bool exported = false;
        while ((cert = CertEnumCertificatesInStore(hStore, cert)) != NULL) {
            char tp[64];
            KS_FormatThumbprint(cert, tp, sizeof(tp));
            if (_strnicmp(tp, tp_prefix, strlen(tp_prefix)) == 0) {
                FILE *f = fopen(out_path, "wb");
                if (!f) {
                    CertFreeCertificateContext(cert);
                    CertCloseStore(hStore, 0);
                    ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open output .cer file");
                    return 1;
                }
                fwrite(cert->pbCertEncoded, 1, cert->cbCertEncoded, f);
                fclose(f);
                printf("%%KEYSTORE-S-EXPORTED, Exported %s (%lu bytes) -> %s\n",
                    tp, (unsigned long)cert->cbCertEncoded, out_path);
                CertFreeCertificateContext(cert);
                exported = true;
                break;
            }
        }
        CertCloseStore(hStore, 0);
        if (!exported) { ctx->PrintStatus(ctx, 'E', "NOCERT", "No certificate matched thumbprint prefix"); return 1; }
        return 0;
    }

    if (MatchesPrefix(sub, "IMPORT")) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: KEYSTORE IMPORT <in.cer> [/STORE=MY] [/MACHINE] [/DRYRUN] [/CONFIRM]");
            return 1;
        }
        const char *in_path = argv[2];
        if (quals->HasQualifier(quals, "DRYRUN")) {
            char desc[256];
            snprintf(desc, sizeof(desc), "import certificate '%s' into store", in_path);
            ReportDryRun(ctx, "keystore import", desc);
            return 0;
        }
        if (quals->HasQualifier(quals, "CONFIRM")) {
            int confirmed = ConfirmMutation(ctx, "Import certificate", in_path);
            if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
        }
        FILE *f = fopen(in_path, "rb");
        if (!f) { ctx->PrintStatus(ctx, 'E', "OPENIN", "Unable to open certificate file"); return 1; }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > 65536) { fclose(f); ctx->PrintStatus(ctx, 'E', "INVCERT", "Invalid certificate size"); return 1; }
        BYTE *buf = (BYTE*)malloc((size_t)sz);
        if (!buf) { fclose(f); return 1; }
        size_t nread = fread(buf, 1, (size_t)sz, f);
        fclose(f);
        if (nread != (size_t)sz) {
            free(buf);
            ctx->PrintStatus(ctx, 'E', "READFAIL", "Unable to read full certificate file");
            return 1;
        }

        HCERTSTORE hStore = KS_OpenStore(quals, &store_name, &machine);
        if (!hStore) { free(buf); ctx->PrintStatus(ctx, 'E', "CERTFAIL", "Cannot open certificate store for write"); return 1; }
        BOOL ok = CertAddEncodedCertificateToStore(hStore, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING,
            buf, (DWORD)sz, CERT_STORE_ADD_REPLACE_EXISTING, NULL);
        free(buf);
        CertCloseStore(hStore, 0);
        if (!ok) { ctx->PrintStatus(ctx, 'E', "IMPFAIL", "CertAddEncodedCertificateToStore failed"); return 1; }
        printf("%%KEYSTORE-S-IMPORTED, Imported %s into %s\\%s\n",
            in_path, machine ? "LocalMachine" : "CurrentUser", store_name);
        return 0;
    }

    ctx->PrintStatus(ctx, 'E', "INVOPT", "Usage: KEYSTORE LIST|EXPIRING|EXPORT|IMPORT [...]");
    return 1;
}

static const char* KeystoreCmd_GetVerb(ICommand *self) { (void)self; return "KEYSTORE"; }
static const char* KeystoreCmd_GetSummary(ICommand *self) { (void)self; return "Manages Windows X.509 certificate stores natively via crypt32.lib."; }
static const char* KeystoreCmd_GetHelp(ICommand *self) {
    (void)self;
    return "KEYSTORE LIST [/STORE=MY|Root|CA] [/MACHINE]\n"
           "  KEYSTORE EXPIRING [/DAYS=30] [/STORE=MY] [/MACHINE]\n"
           "  KEYSTORE EXPORT <thumbprint-prefix> <out.cer> [/STORE=MY] [/MACHINE] [/DRYRUN]\n"
           "  KEYSTORE IMPORT <in.cer> [/STORE=MY] [/MACHINE] [/DRYRUN] [/CONFIRM]";
}
static const ICommandVTable KeystoreCmd_VTable = { { NULL, NULL }, KeystoreCmd_Execute, KeystoreCmd_GetVerb, KeystoreCmd_GetSummary, KeystoreCmd_GetHelp };

/* -------------------------------------------------------------------------
 * 6. ELEVATE [exe [args...]] [/DRYRUN] (Pure Win32 ShellExecuteExA "runas")
 * ------------------------------------------------------------------------- */
typedef struct ElevateCommand { struct ICommand base; } ElevateCommand;

static int ElevateCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    char self_exe[MAX_PATH] = "wcl.exe";
    GetModuleFileNameA(NULL, self_exe, sizeof(self_exe));

    const char *file = self_exe;
    char params[WCL_MAX_INPUT] = "";
    if (argc >= 2 && argv[1][0] != '/') {
        file = argv[1];
        for (int i = 2; i < argc; ++i) {
            if (argv[i][0] == '/' && _stricmp(argv[i], "/DRYRUN") == 0) continue;
            if (params[0]) strncat(params, " ", sizeof(params) - strlen(params) - 1);
            bool need_q = (strchr(argv[i], ' ') != NULL);
            if (need_q) strncat(params, "\"", sizeof(params) - strlen(params) - 1);
            strncat(params, argv[i], sizeof(params) - strlen(params) - 1);
            if (need_q) strncat(params, "\"", sizeof(params) - strlen(params) - 1);
        }
    }

    if (quals && quals->HasQualifier(quals, "DRYRUN")) {
        char desc[WCL_MAX_INPUT];
        snprintf(desc, sizeof(desc), "launch elevated (runas): %s%s%s",
            file, params[0] ? " " : "", params);
        ReportDryRun(ctx, "elevate", desc);
        return 0;
    }

    SHELLEXECUTEINFOA sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.lpVerb = "runas";
    sei.lpFile = file;
    sei.lpParameters = params[0] ? params : NULL;
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExA(&sei)) {
        DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) {
            ctx->PrintStatus(ctx, 'W', "UACCANCEL", "Elevation cancelled by user");
            return 1;
        }
        char msg[256];
        snprintf(msg, sizeof(msg), "ShellExecuteExA(runas) failed for '%s' (Win32 error %lu)",
            file, (unsigned long)err);
        ctx->PrintStatus(ctx, 'E', "ELEVFAIL", msg);
        return 1;
    }
    printf("%%ELEVATE-S-LAUNCHED, Elevated process started: %s\n", file);
    return 0;
}

static const char* ElevateCmd_GetVerb(ICommand *self) { (void)self; return "ELEVATE"; }
static const char* ElevateCmd_GetSummary(ICommand *self) { (void)self; return "Launches WCL or an executable elevated via UAC (runas)."; }
static const char* ElevateCmd_GetHelp(ICommand *self) {
    (void)self;
    return "ELEVATE [executable [args...]] [/DRYRUN]\n"
           "  Triggers a Windows UAC prompt via ShellExecuteExA(\"runas\") to launch the specified\n"
           "  executable (or a new elevated WCL console when no target is given).";
}
static const ICommandVTable ElevateCmd_VTable = { { NULL, NULL }, ElevateCmd_Execute, ElevateCmd_GetVerb, ElevateCmd_GetSummary, ElevateCmd_GetHelp };

void RegisterOpenVmsModernCommands(CommandRegistry *registry) {
    static VerifyCommand verify = { { &VerifyCmd_VTable, 1 } };
    static SyntaxCommand syntax = { { &SyntaxCmd_VTable, 1 } };
    static TcpipCommand tcpip = { { &TcpipCmd_VTable, 1 } };
    static SetAuditCommand setaudit = { { &SetAuditCmd_VTable, 1 } };
    static KeystoreCommand keystore = { { &KeystoreCmd_VTable, 1 } };
    static ElevateCommand elevate = { { &ElevateCmd_VTable, 1 } };
    registry->Register(registry, (ICommand*)&verify);
    registry->Register(registry, (ICommand*)&syntax);
    registry->Register(registry, (ICommand*)&tcpip);
    registry->Register(registry, (ICommand*)&setaudit);
    registry->Register(registry, (ICommand*)&keystore);
    registry->Register(registry, (ICommand*)&elevate);
}
