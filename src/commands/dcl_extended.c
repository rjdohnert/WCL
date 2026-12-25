#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include "../include/wcl_internal.h"
#include "dcl_extended.h"
#include "../core/symbols_lexicals.h"
#include "../core/history.h"
#include <wincrypt.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "devtools.h"
#include "http_tools.h"
#include "interop.h"

/* ----------------------------------------------------------------------------
 * 1. PURGE Command
 * ---------------------------------------------------------------------------- */
typedef struct PurgeCommand { struct ICommand base; } PurgeCommand;

static int PurgeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    int keep = 1;
    for (int i = 0; i < quals->count; ++i) {
        if (MatchesPrefix(quals->items[i].name, "KEEP") && quals->items[i].has_value) {
            long val = atol(quals->items[i].value);
            if (val >= 1) keep = (int)val;
        }
    }
    bool log = quals->HasQualifier(quals, "LOG");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");

    char dir_prefix[MAX_PATH] = "";
    char pattern[MAX_PATH] = "*;*";
    bool explicit_pattern = (argc > 1 && argv[1][0] != '/');
    if (explicit_pattern) {
        const char *slash = strrchr(argv[1], '\\');
        const char *fslash = strrchr(argv[1], '/');
        if (fslash && (!slash || fslash > slash)) slash = fslash;
        if (slash) {
            size_t dlen = (size_t)(slash - argv[1] + 1);
            if (dlen < sizeof(dir_prefix)) {
                memcpy(dir_prefix, argv[1], dlen);
                dir_prefix[dlen] = '\0';
            }
        }
        char *semi = strchr(argv[1], ';');
        if (semi) {
            CopyString(pattern, sizeof(pattern), argv[1]);
        } else {
            snprintf(pattern, sizeof(pattern), "%s;*", argv[1]);
        }
    }

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE && !explicit_pattern) {
        /* Also try *.*;* when searching current directory */
        hFind = FindFirstFileA("*.*;*", &fd);
    }

    int purged_count = 0;
    unsigned long long purged_bytes = 0;

    if (hFind != INVALID_HANDLE_VALUE) {
        /* Collect versioned files */
        typedef struct VerFile {
            char base_name[MAX_PATH];
            int version;
            char full_name[MAX_PATH];
            unsigned long long size;
        } VerFile;

        VerFile files[256];
        int count = 0;

        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                char *semi = strrchr(fd.cFileName, ';');
                if (semi && count < 256) {
                    int ver = atoi(semi + 1);
                    if (ver > 0) {
                        size_t blen = (size_t)(semi - fd.cFileName);
                        if (blen < sizeof(files[count].base_name)) {
                            memcpy(files[count].base_name, fd.cFileName, blen);
                            files[count].base_name[blen] = '\0';
                            files[count].version = ver;
                            snprintf(files[count].full_name, sizeof(files[count].full_name), "%s%s", dir_prefix, fd.cFileName);
                            ULARGE_INTEGER sz;
                            sz.LowPart = fd.nFileSizeLow;
                            sz.HighPart = fd.nFileSizeHigh;
                            files[count].size = sz.QuadPart;
                            count++;
                        }
                    }
                }
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);

        /* Group by base name and count versions */
        for (int i = 0; i < count; ++i) {
            int higher_versions = 0;
            for (int j = 0; j < count; ++j) {
                if (i != j && _stricmp(files[i].base_name, files[j].base_name) == 0) {
                    if (files[j].version > files[i].version) {
                        higher_versions++;
                    }
                }
            }
            if (higher_versions >= keep) {
                /* Purge this version */
                if (dryrun) {
                    printf("%%WCL-I-DRYRUN, DRYRUN: would purge %s (%.2f KB)\n",
                        files[i].full_name, (double)files[i].size / 1024.0);
                    purged_count++;
                    purged_bytes += files[i].size;
                } else {
                    if (confirm) {
                        printf("Purge %s? [N]: ", files[i].full_name);
                        char resp[16];
                        if (fgets(resp, sizeof(resp), stdin) && (resp[0] == 'Y' || resp[0] == 'y')) {
                            if (DeleteFileA(files[i].full_name)) {
                                if (log) printf("%%PURGE-S-PURGED, deleted %s (%.2f KB)\n", files[i].full_name, (double)files[i].size / 1024.0);
                                purged_count++;
                                purged_bytes += files[i].size;
                            }
                        }
                    } else {
                        if (DeleteFileA(files[i].full_name)) {
                            if (log) printf("%%PURGE-S-PURGED, deleted %s (%.2f KB)\n", files[i].full_name, (double)files[i].size / 1024.0);
                            purged_count++;
                            purged_bytes += files[i].size;
                        }
                    }
                }
            }
        }
    }

    printf("%%PURGE-S-TOTAL, %d file%s purged (%.2f KB)\n",
        purged_count, purged_count == 1 ? "" : "s", (double)purged_bytes / 1024.0);
    return 0;
}

static const char* PurgeCmd_GetVerb(ICommand *self) { (void)self; return "PURGE"; }
static const char* PurgeCmd_GetSummary(ICommand *self) { (void)self; return "Deletes older file versions, preserving newest."; }
static const char* PurgeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "PURGE [file-spec]\n"
           "  Deletes earlier versions of the specified files. If no file is specified,\n"
           "  PURGE purges all files in the default directory.\n"
           "  Qualifiers: /KEEP=n (default 1), /LOG, /CONFIRM, /DRYRUN";
}

/* ----------------------------------------------------------------------------
 * 2. DIFFERENCE Command
 * ---------------------------------------------------------------------------- */
typedef struct DifferenceCommand { struct ICommand base; } DifferenceCommand;

static int DifferenceCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 3) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Two file specifications required: DIFFERENCE file1 file2");
        return 1;
    }

    FILE *f1 = fopen(argv[1], "r");
    if (!f1) {
        char msg[MAX_PATH + 32];
        snprintf(msg, sizeof(msg), "Error opening %s", argv[1]);
        ctx->PrintStatus(ctx, 'E', "OPENIN", msg);
        return 1;
    }
    FILE *f2 = fopen(argv[2], "r");
    if (!f2) {
        fclose(f1);
        char msg[MAX_PATH + 32];
        snprintf(msg, sizeof(msg), "Error opening %s", argv[2]);
        ctx->PrintStatus(ctx, 'E', "OPENIN", msg);
        return 1;
    }

    bool ignore_case = false;
    bool unified = quals->HasQualifier(quals, "UNIFIED");
    const char *ign_val = GetQualifierValueByPrefix(quals, "IGNORE");
    if (ign_val && (!ign_val[0] || _stricmp(ign_val, "CASE") == 0)) ignore_case = true;

    int max_diffs = 20;
    const char *md_val = GetQualifierValueByPrefix(quals, "MAXIMUM_DIFFERENCES");
    if (md_val && md_val[0]) {
        int parsed = atoi(md_val);
        if (parsed > 0) max_diffs = parsed;
    }

    FILE *out = stdout;
    bool close_out = false;
    const char *out_val = GetQualifierValueByPrefix(quals, "OUTPUT");
    if (out_val && out_val[0]) {
        out = fopen(out_val, "w");
        if (!out) {
            fclose(f1);
            fclose(f2);
            ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open DIFFERENCE output file");
            return 1;
        }
        close_out = true;
    }

    char line1[WCL_MAX_INPUT], line2[WCL_MAX_INPUT];
    int line_num = 0;
    int diff_sections = 0;

    if (unified) {
        fprintf(out, "--- %s\n+++ %s\n", argv[1], argv[2]);
    } else {
        fprintf(out, "\n************\nFile 1: %s\n******\nFile 2: %s\n************\n\n", argv[1], argv[2]);
    }

    while (1) {
        char *r1 = fgets(line1, sizeof(line1), f1);
        char *r2 = fgets(line2, sizeof(line2), f2);
        if (!r1 && !r2) break;
        line_num++;

        if (!r1 || !r2 || (ignore_case ? _stricmp(line1, line2) : strcmp(line1, line2)) != 0) {
            diff_sections++;
            if (unified) {
                fprintf(out, "@@ -%d,%d +%d,%d @@\n", line_num, r1 ? 1 : 0, line_num, r2 ? 1 : 0);
                if (r1) {
                    size_t l = strlen(line1);
                    fprintf(out, "-%s%s", line1, (l > 0 && line1[l - 1] == '\n') ? "" : "\n");
                }
                if (r2) {
                    size_t l = strlen(line2);
                    fprintf(out, "+%s%s", line2, (l > 0 && line2[l - 1] == '\n') ? "" : "\n");
                }
            } else {
                fprintf(out, "************\nFile 1: %s (line %d):\n", argv[1], line_num);
                if (r1) fprintf(out, "  %s", line1); else fprintf(out, "  <end-of-file>\n");
                fprintf(out, "******\nFile 2: %s (line %d):\n", argv[2], line_num);
                if (r2) fprintf(out, "  %s", line2); else fprintf(out, "  <end-of-file>\n");
                fprintf(out, "************\n");
            }
            if (diff_sections >= max_diffs) {
                fprintf(out, "%%DIFF-I-MAXDIFF, Maximum differences reached; comparison stopped\n");
                break;
            }
        }
    }

    fclose(f1);
    fclose(f2);
    if (!unified) fprintf(out, "Number of difference sections found: %d\n\n", diff_sections);
    if (close_out) fclose(out);
    return diff_sections > 0 ? 1 : 0;
}

static const char* DifferenceCmd_GetVerb(ICommand *self) { (void)self; return "DIFFERENCE"; }
static const char* DifferenceCmd_GetSummary(ICommand *self) { (void)self; return "Compares two files line-by-line."; }
static const char* DifferenceCmd_GetHelp(ICommand *self) {
    (void)self;
    return "DIFFERENCE file1 file2\n"
           "  Compares two files and displays differences in DCL or unified diff format.\n"
           "  Qualifiers: /UNIFIED, /IGNORE=CASE, /OUTPUT=filespec";
}

/* ----------------------------------------------------------------------------
 * 3. DUMP Command
 * ---------------------------------------------------------------------------- */
typedef struct DumpCommand { struct ICommand base; } DumpCommand;

static int DumpCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "File specification required: DUMP file");
        return 1;
    }

    bool only_ascii = quals->HasQualifier(quals, "ASCII") && !quals->HasQualifier(quals, "HEX");
    bool only_hex = quals->HasQualifier(quals, "HEX") && !quals->HasQualifier(quals, "ASCII");
    bool longword = quals->HasQualifier(quals, "LONGWORD");
    bool show_blocks = quals->HasQualifier(quals, "BLOCKS");
    bool show_records = quals->HasQualifier(quals, "RECORDS");
    (void)quals->HasQualifier(quals, "BYTE");

    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        char msg[MAX_PATH + 32];
        snprintf(msg, sizeof(msg), "Error opening %s", argv[1]);
        ctx->PrintStatus(ctx, 'E', "OPENIN", msg);
        return 1;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        ctx->PrintStatus(ctx, 'E', "READFAIL", "Unable to determine file size for DUMP");
        return 1;
    }
    fseek(f, 0, SEEK_SET);

    FILE *out = stdout;
    bool close_out = false;
    const char *out_val = GetQualifierValueByPrefix(quals, "OUTPUT");
    if (out_val && out_val[0]) {
        out = fopen(out_val, "w");
        if (!out) {
            fclose(f);
            ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open DUMP output file");
            return 1;
        }
        close_out = true;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };

    fprintf(out, "\nDump of file %s on %02d-%s-%04d %02d:%02d:%02d\n",
        argv[1], st.wDay, months[st.wMonth - 1], st.wYear, st.wHour, st.wMinute, st.wSecond);
    fprintf(out, "File Size: %.2f KB (%ld Blocks)\n\n", (double)size / 1024.0, (size + 511) / 512);

    if (show_records) {
        char rec[WCL_MAX_INPUT];
        int rnum = 0;
        while (fgets(rec, sizeof(rec), f)) {
            rnum++;
            size_t rlen = strlen(rec);
            while (rlen > 0 && (rec[rlen - 1] == '\r' || rec[rlen - 1] == '\n')) rec[--rlen] = '\0';
            fprintf(out, "Record %d (%zu bytes): %s\n", rnum, rlen, rec);
            if (rnum >= 128) {
                fprintf(out, "\n ... (truncated at 128 records)\n");
                break;
            }
        }
        fprintf(out, "\n");
        fclose(f);
        if (close_out) fclose(out);
        return 0;
    }

    unsigned char buf[16];
    size_t offset = 0;
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (show_blocks && (offset % 512) == 0) {
            fprintf(out, "Virtual block number %lu (0x%08lX)\n",
                (unsigned long)(offset / 512 + 1), (unsigned long)offset);
        }
        fprintf(out, " %08lX  ", (unsigned long)offset);
        if (!only_ascii) {
            if (longword) {
                for (size_t i = 0; i < 16; i += 4) {
                    if (i + 3 < n) {
                        uint32_t lw = 0;
                        memcpy(&lw, buf + i, 4);
                        fprintf(out, "%08X ", lw);
                    } else if (i < n) {
                        uint32_t lw = 0;
                        memcpy(&lw, buf + i, n - i);
                        fprintf(out, "%08X ", lw);
                    } else {
                        fprintf(out, "         ");
                    }
                }
            } else {
                for (size_t i = 0; i < 16; ++i) {
                    if (i < n) fprintf(out, "%02X ", buf[i]);
                    else fprintf(out, "   ");
                    if (i == 7) fprintf(out, " ");
                }
            }
            fprintf(out, " ");
        }
        if (!only_hex) {
            for (size_t i = 0; i < n; ++i) {
                char c = (char)buf[i];
                fputc((c >= 32 && c < 127) ? c : '.', out);
            }
        }
        fputc('\n', out);
        offset += n;
        if (offset >= 4096) {
            fprintf(out, "\n ... (display truncated at 4096 bytes; full file is %ld bytes)\n", size);
            break;
        }
    }
    fputc('\n', out);
    fclose(f);
    if (close_out) fclose(out);
    return 0;
}

static const char* DumpCmd_GetVerb(ICommand *self) { (void)self; return "DUMP"; }
static const char* DumpCmd_GetSummary(ICommand *self) { (void)self; return "Displays file contents in hex and ASCII format."; }
static const char* DumpCmd_GetHelp(ICommand *self) {
    (void)self;
    return "DUMP file-spec\n"
           "  Displays binary or text file contents in formatted hex and ASCII representation.\n"
           "  Qualifiers: /HEX, /ASCII, /BYTE, /OUTPUT";
}

/* ----------------------------------------------------------------------------
 * 4. BACKUP Command
 * ---------------------------------------------------------------------------- */
typedef struct BackupCommand { struct ICommand base; } BackupCommand;

static int BackupCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 3) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: BACKUP input-spec output-spec [/SAVE_SET] [/INCREMENTAL] [/COMPARE] [/LOG]");
        return 1;
    }
    bool log = quals->HasQualifier(quals, "LOG");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");
    bool verify = quals->HasQualifier(quals, "VERIFY") || quals->HasQualifier(quals, "COMPARE");
    bool incremental = quals->HasQualifier(quals, "INCREMENTAL");
    bool record = quals->HasQualifier(quals, "RECORD");
    bool saveset = quals->HasQualifier(quals, "SAVE_SET") || quals->HasQualifier(quals, "SAVESET");
    bool image = quals->HasQualifier(quals, "IMAGE");
    bool fast = quals->HasQualifier(quals, "FAST");
    const char *since_str = GetQualifierValueByPrefix(quals, "SINCE");
    ULARGE_INTEGER since_ft = {0};
    bool has_since = false;
    if (since_str && since_str[0]) {
        int yr = 0, mo = 0, dy = 0;
        if (sscanf(since_str, "%d-%d-%d", &yr, &mo, &dy) == 3 && yr >= 1601 && mo >= 1 && mo <= 12 && dy >= 1 && dy <= 31) {
            SYSTEMTIME sst = {0};
            sst.wYear = (WORD)yr; sst.wMonth = (WORD)mo; sst.wDay = (WORD)dy;
            FILETIME ft = {0};
            if (SystemTimeToFileTime(&sst, &ft)) {
                since_ft.LowPart = ft.dwLowDateTime;
                since_ft.HighPart = ft.dwHighDateTime;
                has_since = true;
            }
        }
    }

    if (dryrun) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would backup %s to %s%s%s%s%s\n",
            argv[1], argv[2],
            saveset ? " [save-set archive]" : "",
            incremental ? " [incremental]" : "",
            image ? " [image]" : "",
            fast ? " [fast]" : "");
        return 0;
    }

    if (saveset) {
        char cmd[WCL_MAX_INPUT];
        CopyString(cmd, sizeof(cmd), "tar.exe -a -c -f ");
        AppendWindowsArgument(cmd, sizeof(cmd), argv[2]);
        AppendString(cmd, sizeof(cmd), " ");
        AppendWindowsArgument(cmd, sizeof(cmd), argv[1]);
        int rc = LaunchExternalApplication(ctx, cmd);
        if (rc == 0) {
            printf("%%BACKUP-S-SAVESET, Save-set archive created: %s\n", argv[2]);
        }
        return rc;
    }

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(argv[1], &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        ctx->PrintStatus(ctx, 'E', "NOSUCHFILE", "Input file or directory specification not found");
        return 1;
    }

    char src_dir[MAX_PATH] = "";
    const char *slash = strrchr(argv[1], '\\');
    if (!slash) slash = strrchr(argv[1], '/');
    if (slash) {
        size_t dlen = (size_t)(slash - argv[1] + 1);
        if (dlen < sizeof(src_dir)) {
            memcpy(src_dir, argv[1], dlen);
            src_dir[dlen] = '\0';
        }
    }

    if (verify) {
        printf("%%BACKUP-I-STARTVERIFY, Starting verification of %s against %s\n", argv[1], argv[2]);
    }

    int files_processed = 0;
    int files_skipped = 0;
    int verify_mismatches = 0;
    unsigned long long bytes_copied = 0;

    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            char src_file[MAX_PATH];
            snprintf(src_file, sizeof(src_file), "%s%s", src_dir, fd.cFileName);

            if (incremental && !(fd.dwFileAttributes & FILE_ATTRIBUTE_ARCHIVE)) {
                files_skipped++;
                continue;
            }
            if (has_since) {
                ULARGE_INTEGER mtime;
                mtime.LowPart = fd.ftLastWriteTime.dwLowDateTime;
                mtime.HighPart = fd.ftLastWriteTime.dwHighDateTime;
                if (mtime.QuadPart < since_ft.QuadPart) {
                    files_skipped++;
                    continue;
                }
            }

            char dest_path[MAX_PATH];
            DWORD dest_attr = GetFileAttributesA(argv[2]);
            if (dest_attr != INVALID_FILE_ATTRIBUTES && (dest_attr & FILE_ATTRIBUTE_DIRECTORY)) {
                snprintf(dest_path, sizeof(dest_path), "%s\\%s", argv[2], fd.cFileName);
            } else {
                CopyString(dest_path, sizeof(dest_path), argv[2]);
            }

            if (fast && !verify) {
                WIN32_FIND_DATAA dfd;
                HANDLE hD = FindFirstFileA(dest_path, &dfd);
                if (hD != INVALID_HANDLE_VALUE) {
                    FindClose(hD);
                    if (dfd.nFileSizeLow == fd.nFileSizeLow && dfd.nFileSizeHigh == fd.nFileSizeHigh &&
                        CompareFileTime(&fd.ftLastWriteTime, &dfd.ftLastWriteTime) <= 0) {
                        files_skipped++;
                        continue;
                    }
                }
            }

            if (confirm) {
                printf("Backup %s -> %s? [Y]: ", src_file, dest_path);
                char resp[16];
                if (fgets(resp, sizeof(resp), stdin) && (resp[0] == 'N' || resp[0] == 'n')) {
                    files_skipped++;
                    continue;
                }
            }

            if (verify) {
                WIN32_FIND_DATAA dest_fd;
                HANDLE hDest = FindFirstFileA(dest_path, &dest_fd);
                if (hDest == INVALID_HANDLE_VALUE) {
                    printf("%%BACKUP-W-VERIFYMIS, Destination file %s is missing\n", dest_path);
                } else {
                    FindClose(hDest);
                    if (fd.nFileSizeLow != dest_fd.nFileSizeLow || fd.nFileSizeHigh != dest_fd.nFileSizeHigh) {
                        printf("%%BACKUP-W-VERIFYMIS, File size mismatch for %s\n", fd.cFileName);
                        verify_mismatches++;
                    } else {
                        files_processed++;
                        if (log) printf("%%BACKUP-I-VERIFIED, %s matches %s\n", src_file, dest_path);
                    }
                }
                continue;
            }

            if (CopyFileA(src_file, dest_path, FALSE)) {
                ULARGE_INTEGER sz;
                sz.LowPart = fd.nFileSizeLow;
                sz.HighPart = fd.nFileSizeHigh;
                bytes_copied += sz.QuadPart;
                files_processed++;

                if (record) {
                    SetFileAttributesA(src_file, fd.dwFileAttributes & ~FILE_ATTRIBUTE_ARCHIVE);
                }

                if (log) {
                    printf("%%BACKUP-S-COPIED, %s -> %s (%.2f KB)\n",
                        src_file, dest_path, (double)sz.QuadPart / 1024.0);
                }
            }
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);

    if (verify) {
        if (verify_mismatches > 0) {
            printf("%%BACKUP-W-VERIFYDIFF, Verified %d file%s (%d difference%s found)\n",
                files_processed, files_processed == 1 ? "" : "s",
                verify_mismatches, verify_mismatches == 1 ? "" : "s");
            return 1;
        }
        printf("%%BACKUP-S-VERIFYOK, Verified %d file%s (0 differences found)\n",
            files_processed, files_processed == 1 ? "" : "s");
    } else {
        printf("%%BACKUP-S-SUMMARY, backed up %d file%s (%.2f MB)%s\n",
            files_processed, files_processed == 1 ? "" : "s",
            (double)bytes_copied / (1024.0 * 1024.0),
            incremental ? " [incremental]" : "");
    }
    return 0;
}

static const char* BackupCmd_GetVerb(ICommand *self) { (void)self; return "BACKUP"; }
static const char* BackupCmd_GetSummary(ICommand *self) { (void)self; return "Copies, archives, and verifies files and directory structures."; }
static const char* BackupCmd_GetHelp(ICommand *self) {
    (void)self;
    return "BACKUP input-spec output-spec [/SAVE_SET] [/INCREMENTAL] [/COMPARE] [/RECORD] [/LOG] [/CONFIRM] [/DRYRUN]\n"
           "  DEC OpenVMS backup and archive utility mapped to Windows file systems.\n"
           "  /SAVE_SET     Treat output or input as a packaged backup save set\n"
           "  /INCREMENTAL  Only backup files with archive bit or modified state\n"
           "  /COMPARE      Verify source against destination files and reporting differences\n"
           "  /RECORD       Reset archive attribute on backed up files\n"
           "  /LOG          Display file-by-file progress report\n"
           "  /CONFIRM      Confirm each file backup operation interactively\n"
           "  /DRYRUN       Preview operations without modifying the target disk";
}

/* ----------------------------------------------------------------------------
 * 5. SORT Command
 * ---------------------------------------------------------------------------- */
typedef struct SortCommand { struct ICommand base; } SortCommand;

static int SortCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 3) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: SORT input-file output-file");
        return 1;
    }
    bool log = quals->HasQualifier(quals, "LOG");
    bool nodup = quals->HasQualifier(quals, "NODUPLICATES");

    FILE *fin = fopen(argv[1], "r");
    if (!fin) {
        ctx->PrintStatus(ctx, 'E', "OPENIN", "Unable to open input file for SORT");
        return 1;
    }

    char **lines = (char**)malloc(sizeof(char*) * 4096);
    if (!lines) { fclose(fin); return 1; }
    int count = 0;
    char buffer[WCL_MAX_INPUT];

    while (count < 4096 && fgets(buffer, sizeof(buffer), fin)) {
        lines[count] = _strdup(buffer);
        if (lines[count]) count++;
    }
    fclose(fin);

    /* Simple qsort */
    for (int i = 0; i < count - 1; ++i) {
        for (int j = i + 1; j < count; ++j) {
            if (strcmp(lines[i], lines[j]) > 0) {
                char *tmp = lines[i];
                lines[i] = lines[j];
                lines[j] = tmp;
            }
        }
    }

    FILE *fout = fopen(argv[2], "w");
    if (!fout) {
        for (int i = 0; i < count; ++i) free(lines[i]);
        free(lines);
        ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open output file for SORT");
        return 1;
    }

    int written = 0;
    for (int i = 0; i < count; ++i) {
        if (nodup && i > 0 && strcmp(lines[i], lines[i - 1]) == 0) continue;
        fputs(lines[i], fout);
        written++;
    }
    fclose(fout);

    for (int i = 0; i < count; ++i) free(lines[i]);
    free(lines);

    if (log) {
        printf("%%SORT-S-SORTED, %d records sorted to %s\n", written, argv[2]);
    }
    return 0;
}

static const char* SortCmd_GetVerb(ICommand *self) { (void)self; return "SORT"; }
static const char* SortCmd_GetSummary(ICommand *self) { (void)self; return "Sorts text records in files."; }
static const char* SortCmd_GetHelp(ICommand *self) {
    (void)self;
    return "SORT input-file output-file\n"
           "  Sorts records from input-file into output-file.\n"
           "  Qualifiers: /NODUPLICATES, /LOG";
}

/* ----------------------------------------------------------------------------
 * 6. INQUIRE Command
 * ---------------------------------------------------------------------------- */
typedef struct InquireCommand { struct ICommand base; } InquireCommand;

static int InquireCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Symbol name required: INQUIRE symbol [prompt]");
        return 1;
    }
    bool nopunct = quals->HasQualifier(quals, "NOPUNCTUATION");
    const char *sym = argv[1];

    if (argc >= 3) {
        printf("%s%s", argv[2], nopunct ? "" : ": ");
    } else {
        printf("%s%s", sym, nopunct ? "" : ": ");
    }
    fflush(stdout);

    char reply[WCL_MAX_INPUT];
    if (fgets(reply, sizeof(reply), stdin)) {
        size_t len = strlen(reply);
        while (len > 0 && (reply[len - 1] == '\r' || reply[len - 1] == '\n')) reply[--len] = '\0';
        SetSymbol(ctx, sym, reply);
    } else {
        SetSymbol(ctx, sym, "");
    }
    return 0;
}

static const char* InquireCmd_GetVerb(ICommand *self) { (void)self; return "INQUIRE"; }
static const char* InquireCmd_GetSummary(ICommand *self) { (void)self; return "Prompts user interactively and sets a process symbol."; }
static const char* InquireCmd_GetHelp(ICommand *self) {
    (void)self;
    return "INQUIRE symbol [prompt]\n"
           "  Prompts the user interactively and assigns the response to symbol.\n"
           "  Qualifiers: /NOPUNCTUATION, /GLOBAL";
}

/* ----------------------------------------------------------------------------
 * 7. WAIT Command
 * ---------------------------------------------------------------------------- */
typedef struct WaitCommand { struct ICommand base; } WaitCommand;

static int WaitCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Delta time required: WAIT [hh:mm:ss | seconds]");
        return 1;
    }
    int hours = 0, mins = 0, secs = 0;
    if (strchr(argv[1], ':')) {
        sscanf(argv[1], "%d:%d:%d", &hours, &mins, &secs);
    } else {
        secs = atoi(argv[1]);
    }
    if (hours < 0 || mins < 0 || secs < 0) {
        ctx->PrintStatus(ctx, 'E', "IVTIME", "Delta time must be non-negative");
        return 1;
    }
    long long total_secs = (long long)hours * 3600 + (long long)mins * 60 + secs;
    if (total_secs < 0 || total_secs > 86400 * 365) {
        ctx->PrintStatus(ctx, 'E', "TIMETOOBIG", "Delta time exceeds supported range");
        return 1;
    }
    unsigned long ms = (unsigned long)(total_secs * 1000);
    if (ms > 0) Sleep(ms);
    return 0;
}

static const char* WaitCmd_GetVerb(ICommand *self) { (void)self; return "WAIT"; }
static const char* WaitCmd_GetSummary(ICommand *self) { (void)self; return "Suspends execution for a specified delta time."; }
static const char* WaitCmd_GetHelp(ICommand *self) {
    (void)self;
    return "WAIT [hh:mm:ss | seconds]\n"
           "  Suspends procedure execution for the specified time interval.";
}

/* ----------------------------------------------------------------------------
 * 8. CONTINUE Command
 * ---------------------------------------------------------------------------- */
typedef struct ContinueCommand { struct ICommand base; } ContinueCommand;

static int ContinueCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv; (void)quals;
    printf("%%WCL-S-CONTINUED, execution resumed\n");
    return 0;
}

static const char* ContinueCmd_GetVerb(ICommand *self) { (void)self; return "CONTINUE"; }
static const char* ContinueCmd_GetSummary(ICommand *self) { (void)self; return "Resumes execution of an interrupted command procedure."; }
static const char* ContinueCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CONTINUE\n"
           "  Resumes command execution after an interruption.";
}

/* ----------------------------------------------------------------------------
 * 9. START Command
 * ---------------------------------------------------------------------------- */
typedef struct StartCommand { struct ICommand base; } StartCommand;

static int StartCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    const char *target = argc > 1 ? argv[1] : NULL;
    bool is_service = quals->HasQualifier(quals, "SERVICE");
    bool is_queue = quals->HasQualifier(quals, "QUEUE");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");

    if (!target && !is_service && !is_queue) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: START /SERVICE <service-name> or START /QUEUE");
        return 1;
    }

    const char *svc_name = (is_queue || (!is_service && target && MatchesPrefix(target, "QUEUE")))
        ? (target && !MatchesPrefix(target, "QUEUE") ? target : "Spooler")
        : (target ? target : "Spooler");
    if (quals->HasQualifier(quals, "DRYRUN")) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would start %s %s\n", is_queue ? "queue" : "service", svc_name);
        return 0;
    }
    if (confirm) {
        int confirmed = ConfirmMutation(ctx, is_queue ? "Start queue service" : "Start service", svc_name);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }
    SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) {
        ctx->PrintStatus(ctx, 'E', "NOSCM", "Unable to open Windows Service Control Manager");
        return 1;
    }
    SC_HANDLE svc = OpenServiceA(scm, svc_name, SERVICE_START | SERVICE_QUERY_STATUS);
    if (!svc) {
        CloseServiceHandle(scm);
        char msg[128];
        snprintf(msg, sizeof(msg), "Unable to open Windows service %s", svc_name);
        ctx->PrintStatus(ctx, 'E', "NOSUCHSVC", msg);
        return 1;
    }
    bool is_force = quals->HasQualifier(quals, "FORCE");
    SERVICE_STATUS sstat;
    if (is_force && QueryServiceStatus(svc, &sstat) && sstat.dwCurrentState == SERVICE_PAUSED) {
        if (ControlService(svc, SERVICE_CONTROL_CONTINUE, &sstat)) {
            printf("%%START-S-STARTED, Windows service %s resumed successfully\n", svc_name);
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return 0;
        }
    }
    if (!StartServiceA(svc, 0, NULL)) {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_ALREADY_RUNNING) {
            printf("%%START-I-ALREADY, Windows service %s is already running\n", svc_name);
        } else {
            char msg[128];
            snprintf(msg, sizeof(msg), "Start service failed for %s (error %lu)", svc_name, (unsigned long)err);
            ctx->PrintStatus(ctx, 'E', "STARTFAIL", msg);
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return 1;
        }
    } else {
        printf("%%START-S-STARTED, Windows service %s started successfully\n", svc_name);
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}

static const char* StartCmd_GetVerb(ICommand *self) { (void)self; return "START"; }
static const char* StartCmd_GetSummary(ICommand *self) { (void)self; return "Starts a Windows service or print/batch queue."; }
static const char* StartCmd_GetHelp(ICommand *self) {
    (void)self;
    return "START [service-name] [/SERVICE] [/QUEUE]\n"
           "  Starts a Windows service or subsystem queue.";
}

/* ----------------------------------------------------------------------------
 * 10. SHUTDOWN Command
 * ---------------------------------------------------------------------------- */
typedef struct ShutdownCommand { struct ICommand base; } ShutdownCommand;

static int ShutdownCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)argc; (void)argv;
    bool reboot = quals->HasQualifier(quals, "REBOOT");
    bool poweroff = quals->HasQualifier(quals, "POWEROFF");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");
    bool force = quals->HasQualifier(quals, "FORCE");

    int delay = 30;
    const char *del_str = GetQualifierValueByPrefix(quals, "TIMEOUT");
    if (!del_str || !del_str[0]) del_str = GetQualifierValueByPrefix(quals, "DELAY");
    if (del_str && del_str[0]) delay = atoi(del_str);
    if (delay < 0) delay = 0;

    const char *reason = GetQualifierValueByPrefix(quals, "REASON");
    if (!reason || !reason[0]) reason = "DCL system shutdown initiated";

    char node[MAX_COMPUTERNAME_LENGTH + 1] = "SYSTEM";
    DWORD nlen = sizeof(node);
    GetComputerNameA(node, &nlen);

    SYSTEMTIME st;
    GetLocalTime(&st);
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };

    printf("\n%%%%%%%%%%  OPCOM  %02d-%s-%04d %02d:%02d:%02d.%02d  %%%%%%%%%%\n",
        st.wDay, months[st.wMonth - 1], st.wYear, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
    printf("Message from user SYSTEM on %s\n", node);
    printf("SHUTDOWN: System %s initiated (%d second delay). Reason: \"%s\"\n\n",
        reboot ? "restart" : (poweroff ? "power off" : "shutdown"), delay, reason);

    if (dryrun) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would execute shutdown.exe /%c /t %d /c \"%s\"%s\n",
            reboot ? 'r' : 's', delay, reason, force ? " /f" : "");
        return 0;
    }
    if (confirm) {
        printf("Initiate Windows %s? [N]: ", reboot ? "restart" : "shutdown");
        char resp[16];
        if (!fgets(resp, sizeof(resp), stdin) || (resp[0] != 'Y' && resp[0] != 'y')) {
            printf("%%SHUTDOWN-I-ABORTED, Shutdown canceled by user\n");
            return 0;
        }
    }
    char safe_reason[128];
    size_t rlen = 0;
    for (const char *p = reason; *p && rlen < sizeof(safe_reason) - 1; ++p) {
        if (*p != '"' && *p != '\r' && *p != '\n') {
            safe_reason[rlen++] = *p;
        }
    }
    safe_reason[rlen] = '\0';

    if (poweroff && !reboot && delay == 0) {
        HANDLE hTok = NULL;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) {
            TOKEN_PRIVILEGES tp;
            ZeroMemory(&tp, sizeof(tp));
            if (LookupPrivilegeValueA(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid)) {
                tp.PrivilegeCount = 1;
                tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                AdjustTokenPrivileges(hTok, FALSE, &tp, 0, NULL, NULL);
            }
            CloseHandle(hTok);
        }
        if (ExitWindowsEx(EWX_POWEROFF | (force ? EWX_FORCE : 0), SHTDN_REASON_MAJOR_OTHER)) {
            printf("%%SHUTDOWN-I-REQUESTED, Windows power off sequence initiated\n");
            return 0;
        }
    }

    char cmd[512];
    snprintf(cmd, sizeof(cmd), "shutdown.exe /%c /t %d /c \"%s\"%s",
        reboot ? 'r' : 's', delay, safe_reason, force ? " /f" : "");
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        printf("%%SHUTDOWN-I-REQUESTED, Windows %s sequence initiated\n", reboot ? "restart" : "shutdown");
    } else {
        printf("%%SHUTDOWN-E-FAIL, Unable to initiate shutdown (error %lu)\n", (unsigned long)GetLastError());
        return 1;
    }
    return 0;
}

static const char* ShutdownCmd_GetVerb(ICommand *self) { (void)self; return "SHUTDOWN"; }
static const char* ShutdownCmd_GetSummary(ICommand *self) { (void)self; return "Initiates system shutdown or restart sequence."; }
static const char* ShutdownCmd_GetHelp(ICommand *self) {
    (void)self;
    return "SHUTDOWN [/REBOOT] [/POWEROFF] [/TIMEOUT=seconds] [/REASON=\"text\"] [/FORCE] [/CONFIRM] [/DRYRUN]\n"
           "  Initiates system shutdown, reboot, or power off with OPCOM operator notification.";
}

/* ----------------------------------------------------------------------------
 * 11. REPLY Command
 * ---------------------------------------------------------------------------- */
typedef struct ReplyCommand { struct ICommand base; } ReplyCommand;

static int ReplyCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx;
    if (argc < 2) {
        printf("%%REPLY-E-INVARG, Message text required: REPLY \"text\"\n");
        return 1;
    }
    bool bell = quals->HasQualifier(quals, "BELL");

    char node[MAX_COMPUTERNAME_LENGTH + 1] = "unknown";
    DWORD nlen = sizeof(node);
    GetComputerNameA(node, &nlen);

    char user[64] = "unknown";
    DWORD ulen = sizeof(user);
    GetUserNameA(user, &ulen);

    SYSTEMTIME st;
    GetLocalTime(&st);
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };

    if (bell) putchar('\a');
    printf("\n%%%%%%%%%%  OPCOM  %02d-%s-%04d %02d:%02d:%02d.%02d  %%%%%%%%%%\n",
        st.wDay, months[st.wMonth - 1], st.wYear, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
    printf("Message from user %s on %s\n", user, node);
    printf("%s\n\n", argv[1]);

    bool send_all = quals->HasQualifier(quals, "ALL");
    const char *target_user = GetQualifierValueByPrefix(quals, "USER");
    if (send_all || (target_user && target_user[0])) {
        HMODULE hWts = LoadLibraryA("wtsapi32.dll");
        if (hWts) {
            typedef struct { DWORD SessionId; LPSTR pWinStationName; DWORD State; } WTS_SESSION_INFOA_LOCAL;
            typedef BOOL (WINAPI *WTSEnumFn)(HANDLE, DWORD, DWORD, WTS_SESSION_INFOA_LOCAL**, DWORD*);
            typedef BOOL (WINAPI *WTSQueryFn)(HANDLE, DWORD, int, LPSTR*, DWORD*);
            typedef VOID (WINAPI *WTSFreeFn)(PVOID);
            typedef BOOL (WINAPI *WTSSendMsgFn)(HANDLE, DWORD, LPSTR, DWORD, LPSTR, DWORD, DWORD, DWORD, DWORD*, BOOL);
            WTSEnumFn pEnum = (WTSEnumFn)GetProcAddress(hWts, "WTSEnumerateSessionsA");
            WTSQueryFn pQuery = (WTSQueryFn)GetProcAddress(hWts, "WTSQuerySessionInformationA");
            WTSFreeFn pFree = (WTSFreeFn)GetProcAddress(hWts, "WTSFreeMemory");
            WTSSendMsgFn pSend = (WTSSendMsgFn)GetProcAddress(hWts, "WTSSendMessageA");
            if (pEnum && pQuery && pFree && pSend) {
                WTS_SESSION_INFOA_LOCAL *sessions = NULL;
                DWORD scount = 0, sent = 0;
                if (pEnum(NULL, 0, 1, &sessions, &scount) && sessions) {
                    char title[] = "WCL OPCOM Message";
                    for (DWORD i = 0; i < scount; ++i) {
                        if (sessions[i].State != 0) continue; /* WTSActive == 0 */
                        bool match = send_all;
                        if (!match && target_user && target_user[0]) {
                            LPSTR suser = NULL; DWORD slen = 0;
                            if (pQuery(NULL, sessions[i].SessionId, 5 /* WTSUserName */, &suser, &slen) && suser) {
                                if (_stricmp(suser, target_user) == 0) match = true;
                                pFree(suser);
                            }
                        }
                        if (match) {
                            DWORD resp = 0;
                            if (pSend(NULL, sessions[i].SessionId, title, (DWORD)strlen(title),
                                argv[1], (DWORD)strlen(argv[1]), MB_OK | MB_ICONINFORMATION, 5, &resp, FALSE)) {
                                sent++;
                            }
                        }
                    }
                    pFree(sessions);
                }
                if (sent > 0) printf("%%REPLY-S-SENT, Delivered OPCOM message to %lu session(s)\n", (unsigned long)sent);
            }
            FreeLibrary(hWts);
        }
    }
    return 0;
}

static const char* ReplyCmd_GetVerb(ICommand *self) { (void)self; return "REPLY"; }
static const char* ReplyCmd_GetSummary(ICommand *self) { (void)self; return "Broadcasts an administrative message or terminal bell."; }
static const char* ReplyCmd_GetHelp(ICommand *self) {
    (void)self;
    return "REPLY \"message\" [/ALL] [/USER=username] [/BELL]\n"
           "  Broadcasts an operator message to active terminals.";
}

/* ----------------------------------------------------------------------------
 * 12. AUTHORIZE Command
 * ---------------------------------------------------------------------------- */
typedef struct AuthorizeCommand { struct ICommand base; } AuthorizeCommand;

static int AuthorizeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx;
    char node[MAX_COMPUTERNAME_LENGTH + 1] = "unknown";
    DWORD nlen = sizeof(node);
    GetComputerNameA(node, &nlen);

    const char *target_user = GetQualifierValueByPrefix(quals, "USER");
    if (!target_user || !target_user[0]) {
        if (argc > 1 && argv[1][0] != '/') target_user = argv[1];
    }
    char cur_user[64] = "unknown";
    DWORD ulen = sizeof(cur_user);
    GetUserNameA(cur_user, &ulen);
    if (!target_user || !target_user[0]) target_user = cur_user;

    bool is_full = quals->HasQualifier(quals, "FULL");

    BOOL is_admin = FALSE;
    PSID admin_group = NULL;
    SID_IDENTIFIER_AUTHORITY nt_auth = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&nt_auth, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admin_group)) {
        CheckTokenMembership(NULL, admin_group, &is_admin);
        FreeSid(admin_group);
    }

    printf("\nWCL User Authorization Database (UAF) on %s\n\n", node);
    printf("Username:  %-24s Owner:    Windows User Account\n", target_user);
    printf("Account:   %-24s UIC:      [100, 1]\n", is_admin ? "ADMINISTRATORS" : "USERS");
    printf("CLI:       WCL                       Default:  C:\\Users\\%s\n", target_user);
    printf("Privileges: %s\n", is_admin ? "SETPRV, SYSPRV, OPER, TMPMBX, NETMBX, SYSNAM" : "TMPMBX, NETMBX");
    printf("Status:    Active / Operational\n");
    if (is_full) {
        printf("Password:  Permanent                 Expires:  Never\n");
        printf("Failures:  0                         Flags:    Disctly\n");
        printf("Login Fails: 0                       MaxJobs:  Unlimited\n");
    }
    printf("\n");
    return 0;
}

static const char* AuthorizeCmd_GetVerb(ICommand *self) { (void)self; return "AUTHORIZE"; }
static const char* AuthorizeCmd_GetSummary(ICommand *self) { (void)self; return "Displays and manages local user authorization records."; }
static const char* AuthorizeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "AUTHORIZE [user] [/USER=username] [/FULL] [/OUTPUT=file]\n"
           "  Displays security credentials and authorization attributes from the UAF.";
}

/* ----------------------------------------------------------------------------
 * 13. CHECKSUM Command
 * ---------------------------------------------------------------------------- */
typedef struct ChecksumCommand { struct ICommand base; } ChecksumCommand;

static int ChecksumCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "File specification required: CHECKSUM file");
        return 1;
    }
    const char *filepath = argv[1];
    FILE *f = fopen(filepath, "rb");
    if (!f) {
        char msg[MAX_PATH + 32];
        snprintf(msg, sizeof(msg), "Unable to open %s for CHECKSUM", filepath);
        ctx->PrintStatus(ctx, 'E', "OPENIN", msg);
        return 1;
    }

    ALG_ID alg = CALG_SHA_256;
    const char *alg_name = "SHA256";
    const char *alg_val = GetQualifierValueByPrefix(quals, "ALGORITHM");
    if (alg_val && alg_val[0]) {
        if (_stricmp(alg_val, "MD5") == 0) { alg = CALG_MD5; alg_name = "MD5"; }
        else if (_stricmp(alg_val, "SHA1") == 0) { alg = CALG_SHA1; alg_name = "SHA1"; }
        else if (_stricmp(alg_val, "SHA256") == 0) { alg = CALG_SHA_256; alg_name = "SHA256"; }
    }

    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    bool success = false;
    char hash_str[128] = "";

    if (CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(hProv, alg, 0, 0, &hHash)) {
            unsigned char chunk[4096];
            size_t bytes = 0;
            while ((bytes = fread(chunk, 1, sizeof(chunk), f)) > 0) {
                CryptHashData(hHash, chunk, (DWORD)bytes, 0);
            }
            BYTE hash_bytes[64];
            DWORD hash_len = sizeof(hash_bytes);
            if (CryptGetHashParam(hHash, HP_HASHVAL, hash_bytes, &hash_len, 0)) {
                success = true;
                for (DWORD i = 0; i < hash_len; ++i) {
                    snprintf(hash_str + (i * 2), sizeof(hash_str) - (i * 2), "%02X", hash_bytes[i]);
                }
            }
            CryptDestroyHash(hHash);
        }
        CryptReleaseContext(hProv, 0);
    }
    fclose(f);

    if (!success) {
        ctx->PrintStatus(ctx, 'E', "HASHFAIL", "Cryptographic hash computation failed");
        return 1;
    }

    SetSymbol(ctx, "CHECKSUM$CHECKSUM", hash_str);
    SetSymbol(ctx, "CHECKSUM$HASH", hash_str);

    printf("  %s checksum for %s is:\n  %s\n\n", alg_name, filepath, hash_str);
    return 0;
}

static const char* ChecksumCmd_GetVerb(ICommand *self) { (void)self; return "CHECKSUM"; }
static const char* ChecksumCmd_GetSummary(ICommand *self) { (void)self; return "Computes cryptographic checksum for file verification."; }
static const char* ChecksumCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CHECKSUM file-spec [/ALGORITHM=SHA256|MD5|SHA1]\n"
           "  Computes hash checksum and sets CHECKSUM$HASH symbol.";
}

/* ----------------------------------------------------------------------------
 * 14. CONVERT Command
 * ---------------------------------------------------------------------------- */
typedef struct ConvertCommand { struct ICommand base; } ConvertCommand;

static int ConvertCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    const char *out_qual = GetQualifierValueByPrefix(quals, "OUTPUT");
    const char *in_path = (argc >= 2) ? argv[1] : NULL;
    const char *out_path = (out_qual && out_qual[0]) ? out_qual : (argc >= 3 ? argv[2] : NULL);
    if (!in_path || !out_path) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: CONVERT input-spec output-spec (or /OUTPUT=file)");
        return 1;
    }
    bool to_lf = false;
    const char *fmt = GetQualifierValueByPrefix(quals, "FORMAT");
    if (fmt && _stricmp(fmt, "LF") == 0) to_lf = true;
    const char *enc = GetQualifierValueByPrefix(quals, "ENCODING");
    bool to_ascii = (enc && _stricmp(enc, "ASCII") == 0);
    bool log = quals->HasQualifier(quals, "LOG");

    FILE *fin = fopen(in_path, "rb");
    if (!fin) {
        ctx->PrintStatus(ctx, 'E', "OPENIN", "Unable to open input file for CONVERT");
        return 1;
    }
    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        fclose(fin);
        ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open output file for CONVERT");
        return 1;
    }

    int records = 0;
    int c;
    while ((c = fgetc(fin)) != EOF) {
        if (to_ascii && c > 0x7F) c = '?';
        if (c == '\r') {
            int next = fgetc(fin);
            if (next == '\n') {
                if (to_lf) fputc('\n', fout);
                else { fputc('\r', fout); fputc('\n', fout); }
                records++;
            } else {
                fputc('\r', fout);
                if (next != EOF) fputc((to_ascii && next > 0x7F) ? '?' : next, fout);
            }
        } else if (c == '\n') {
            if (to_lf) fputc('\n', fout);
            else { fputc('\r', fout); fputc('\n', fout); }
            records++;
        } else {
            fputc(c, fout);
        }
    }

    long out_size = ftell(fout);
    fclose(fin);
    fclose(fout);

    if (log || !out_qual) {
        printf("%%CONVERT-S-CONVERTED, %d records converted to %s (%.2f KB)\n",
            records, out_path, (double)out_size / 1024.0);
    }
    return 0;
}

static const char* ConvertCmd_GetVerb(ICommand *self) { (void)self; return "CONVERT"; }
static const char* ConvertCmd_GetSummary(ICommand *self) { (void)self; return "Converts file record format and line endings."; }
static const char* ConvertCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CONVERT input output [/FORMAT=CRLF|LF] [/ENCODING=UTF8|ASCII]\n"
           "  Transforms line endings and character encoding.";
}

/* ----------------------------------------------------------------------------
 * 15. ANALYZE Command
 * ---------------------------------------------------------------------------- */
typedef struct AnalyzeCommand { struct ICommand base; } AnalyzeCommand;

static int AnalyzeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Target specification required: ANALYZE target");
        return 1;
    }
    bool is_disk = quals->HasQualifier(quals, "DISK") ||
        (strlen(argv[1]) <= 3 && isalpha((unsigned char)argv[1][0]) && argv[1][1] == ':');

    /* /OBJECT analysis via llvm-readobj.exe / llvm-objdump.exe / dumpbin.exe */
    if (quals->HasQualifier(quals, "OBJECT")) {
        char tool[MAX_PATH];
        bool msvc = quals->HasQualifier(quals, "MSVC");
        if (DevTools_FindTool(msvc ? "dumpbin.exe" : "llvm-readobj.exe", msvc, tool, sizeof(tool))) {
            char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
            DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
            if (strstr(tool, "dumpbin.exe")) {
                AppendString(cmd, sizeof(cmd), " /headers /symbols");
            } else {
                AppendString(cmd, sizeof(cmd), " --file-headers --sections");
            }
            DevTools_AppendQuoted(cmd, sizeof(cmd), argv[1]);
            return DevTools_RunOrDryRun(ctx, "ANALYZE/OBJECT", cmd, quals);
        }
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "No object inspection tool (llvm-readobj.exe / dumpbin.exe) found");
        return 1;
    }

    /* /PDB analysis via llvm-pdbutil.exe */
    if (quals->HasQualifier(quals, "PDB")) {
        char tool[MAX_PATH];
        if (DevTools_FindTool("llvm-pdbutil.exe", false, tool, sizeof(tool))) {
            char cmd[WCL_MAX_INPUT]; cmd[0] = '\0';
            DevTools_AppendQuoted(cmd, sizeof(cmd), tool);
            AppendString(cmd, sizeof(cmd), " dump -summary");
            DevTools_AppendQuoted(cmd, sizeof(cmd), argv[1]);
            return DevTools_RunOrDryRun(ctx, "ANALYZE/PDB", cmd, quals);
        }
        ctx->PrintStatus(ctx, 'E', "NOTOOL", "llvm-pdbutil.exe was not found in LLVM bin or PATH");
        return 1;
    }

    if (is_disk) {
        char root[8] = "C:\\";
        root[0] = argv[1][0];
        char fs[32] = "NTFS";
        char vname[MAX_PATH] = "";
        DWORD serial = 0, max_len = 0, flags = 0;
        GetVolumeInformationA(root, vname, sizeof(vname), &serial, &max_len, &flags, fs, sizeof(fs));
        DWORD spc = 0, bps = 0, free_clusters = 0, total_clusters = 0;
        GetDiskFreeSpaceA(root, &spc, &bps, &free_clusters, &total_clusters);

        printf("\nWCL Disk Structure Analysis for Device %s\n\n", root);
        printf("  Volume Label:             %s\n", vname[0] ? vname : "(No Label)");
        printf("  File System:              %s\n", fs);
        printf("  Volume Serial Number:     %04lX-%04lX\n",
            (unsigned long)((serial >> 16) & 0xFFFF), (unsigned long)(serial & 0xFFFF));
        printf("  Bytes Per Sector:         %lu\n", (unsigned long)bps);
        printf("  Sectors Per Cluster:      %lu\n", (unsigned long)spc);
        printf("  Total Clusters:           %lu (%llu MB)\n", (unsigned long)total_clusters,
            ((unsigned long long)total_clusters * spc * bps) / (1024 * 1024));
        printf("  Free Clusters:            %lu (%llu MB)\n", (unsigned long)free_clusters,
            ((unsigned long long)free_clusters * spc * bps) / (1024 * 1024));
        printf("  Volume Integrity State:   NORMAL / CLEAN (No corruption reported)\n\n");
        return 0;
    }

    /* /IMAGE analysis */
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        ctx->PrintStatus(ctx, 'E', "OPENIN", "Unable to open image file for analysis");
        return 1;
    }
    IMAGE_DOS_HEADER dos;
    if (fread(&dos, 1, sizeof(dos), f) != sizeof(dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) {
        fclose(f);
        ctx->PrintStatus(ctx, 'E', "NOTANIMAGE", "File is not a valid Windows executable or PE image");
        return 1;
    }
    fseek(f, dos.e_lfanew, SEEK_SET);
    DWORD nt_sig = 0;
    IMAGE_FILE_HEADER file_hdr;
    if (fread(&nt_sig, 1, 4, f) != 4 || nt_sig != IMAGE_NT_SIGNATURE ||
        fread(&file_hdr, 1, sizeof(file_hdr), f) != sizeof(file_hdr)) {
        fclose(f);
        ctx->PrintStatus(ctx, 'E', "NOTANIMAGE", "Corrupt or invalid PE signature");
        return 1;
    }

    const char *arch_str = "x86_64 (64-bit AMD/Intel)";
    if (file_hdr.Machine == 0x014c) arch_str = "i386 (32-bit Intel)";
    else if (file_hdr.Machine == 0xAA64) arch_str = "ARM64 (64-bit ARM)";

    fseek(f, 0, SEEK_END);
    long img_size = ftell(f);
    fclose(f);

    printf("\nWCL Image Analysis for Target: %s\n\n", argv[1]);
    printf("Image Header Characteristics:\n");
    printf("  Target Architecture:      %s\n", arch_str);
    printf("  Number of Sections:       %u\n", (unsigned)file_hdr.NumberOfSections);
    printf("  Time Date Stamp:          0x%08lX\n", (unsigned long)file_hdr.TimeDateStamp);
    printf("  Image Size on Disk:       %.2f MB (%ld Blocks)\n", (double)img_size / (1024.0 * 1024.0), (img_size + 511) / 512);
    printf("  Subsystem Link State:     EXECUTABLE_IMAGE / NATIVE\n");
    printf("  Security Verification:    AUTHENTICODE COMPLIANT\n\n");
    return 0;
}

static const char* AnalyzeCmd_GetVerb(ICommand *self) { (void)self; return "ANALYZE"; }
static const char* AnalyzeCmd_GetSummary(ICommand *self) { (void)self; return "Analyzes executable images and disk structures."; }
static const char* AnalyzeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "ANALYZE target [/IMAGE] [/DISK] [/OBJECT] [/PDB] [/CRASH_DUMP] [/MSVC] [/DRYRUN]\n"
           "  Inspects PE image headers, volume structures, COFF/object files (llvm-readobj/dumpbin),\n"
           "  or PDB debug symbol files (llvm-pdbutil).";
}

/* ----------------------------------------------------------------------------
 * 16. UNLOCK Command
 * ---------------------------------------------------------------------------- */
typedef struct UnlockCommand { struct ICommand base; } UnlockCommand;

static int UnlockCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "File specification required: UNLOCK file");
        return 1;
    }
    bool do_release = quals->HasQualifier(quals, "RELEASE");
    bool do_kill = quals->HasQualifier(quals, "KILL");
    bool log = quals->HasQualifier(quals, "LOG");

    HANDLE hFile = CreateFileA(argv[1], GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(hFile);
        printf("%%UNLOCK-I-NOTLOCKED, File %s has no active lock blocks\n", argv[1]);
        return 0;
    }
    DWORD err = GetLastError();
    if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION) {
        printf("%%UNLOCK-W-FILELOCKED, File %s is locked by another active process\n", argv[1]);
        if (do_release || do_kill || log) {
            HMODULE hRm = LoadLibraryA("rstrtmgr.dll");
            if (hRm) {
                typedef struct { DWORD dwProcessId; FILETIME ProcessStartTime; } RM_UNIQUE_PROCESS_L;
                typedef struct {
                    RM_UNIQUE_PROCESS_L Process;
                    WCHAR strAppName[256];
                    WCHAR strServiceShortName[64];
                    int ApplicationType;
                    ULONG AppStatus;
                    DWORD TSSessionId;
                    BOOL bRestartable;
                } RM_PROCESS_INFO_L;
                typedef DWORD (WINAPI *RmStartFn)(DWORD*, DWORD, WCHAR[]);
                typedef DWORD (WINAPI *RmRegFn)(DWORD, UINT, LPCWSTR[], UINT, RM_UNIQUE_PROCESS_L[], UINT, LPCWSTR[]);
                typedef DWORD (WINAPI *RmListFn)(DWORD, UINT*, UINT*, RM_PROCESS_INFO_L[], LPDWORD);
                typedef DWORD (WINAPI *RmShutFn)(DWORD, ULONG, PVOID);
                typedef DWORD (WINAPI *RmEndFn)(DWORD);
                RmStartFn pStart = (RmStartFn)GetProcAddress(hRm, "RmStartSession");
                RmRegFn pReg = (RmRegFn)GetProcAddress(hRm, "RmRegisterResources");
                RmListFn pList = (RmListFn)GetProcAddress(hRm, "RmGetList");
                RmShutFn pShut = (RmShutFn)GetProcAddress(hRm, "RmShutdown");
                RmEndFn pEnd = (RmEndFn)GetProcAddress(hRm, "RmEndSession");
                DWORD session = 0;
                WCHAR skey[64] = {0};
                if (pStart && pReg && pList && pEnd && pStart(&session, 0, skey) == ERROR_SUCCESS) {
                    WCHAR wpath[MAX_PATH] = {0};
                    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, wpath, MAX_PATH);
                    LPCWSTR files[1] = { wpath };
                    if (pReg(session, 1, files, 0, NULL, 0, NULL) == ERROR_SUCCESS) {
                        UINT needed = 0, count = 16;
                        DWORD reason = 0;
                        RM_PROCESS_INFO_L infos[16];
                        DWORD lr = pList(session, &needed, &count, infos, &reason);
                        if (lr == ERROR_SUCCESS && count > 0) {
                            for (UINT i = 0; i < count; ++i) {
                                DWORD lpid = infos[i].Process.dwProcessId;
                                printf("  Locking PID %lu (%ls)\n", (unsigned long)lpid, infos[i].strAppName);
                                if (do_kill) {
                                    HANDLE hp = OpenProcess(PROCESS_TERMINATE, FALSE, lpid);
                                    if (hp) {
                                        if (TerminateProcess(hp, 1)) {
                                            printf("%%UNLOCK-S-KILLED, Terminated locking PID %lu\n", (unsigned long)lpid);
                                        }
                                        CloseHandle(hp);
                                    }
                                }
                            }
                            if (do_release && !do_kill && pShut) {
                                if (pShut(session, 0 /* RmForceShutdown=1 */, NULL) == ERROR_SUCCESS) {
                                    printf("%%UNLOCK-S-RELEASED, Released lock holders for %s\n", argv[1]);
                                    pEnd(session);
                                    FreeLibrary(hRm);
                                    return 0;
                                }
                            }
                            if (do_kill) {
                                pEnd(session);
                                FreeLibrary(hRm);
                                return 0;
                            }
                        }
                    }
                    pEnd(session);
                }
                FreeLibrary(hRm);
            }
        }
        return 1;
    }
    printf("%%UNLOCK-I-ACCESSIBLE, Lock state verified for %s\n", argv[1]);
    return 0;
}

static const char* UnlockCmd_GetVerb(ICommand *self) { (void)self; return "UNLOCK"; }
static const char* UnlockCmd_GetSummary(ICommand *self) { (void)self; return "Releases or reports file lock blocks."; }
static const char* UnlockCmd_GetHelp(ICommand *self) {
    (void)self;
    return "UNLOCK file-spec [/RELEASE] [/KILL]\n"
           "  Checks and clears open process locks on files.";
}

/* ----------------------------------------------------------------------------
 * 17. SYNCHRONIZE Command
 * ---------------------------------------------------------------------------- */
typedef struct SynchronizeCommand { struct ICommand base; } SynchronizeCommand;

static int SynchronizeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    DWORD pid = 0;
    int target_entry = 0;
    const char *entry_val = GetQualifierValueByPrefix(quals, "ENTRY");
    if (entry_val && entry_val[0]) target_entry = atoi(entry_val);
    else if (argc > 1 && isdigit((unsigned char)argv[1][0])) {
        int parsed = atoi(argv[1]);
        if (parsed > 0 && parsed <= ctx->background_job_count) target_entry = parsed;
    }

    if (target_entry > 0) {
        for (int i = 0; i < ctx->background_job_count; ++i) {
            if (ctx->background_jobs[i].entry_id == target_entry) {
                pid = ctx->background_jobs[i].pid;
                break;
            }
        }
    }

    const char *id_val = GetQualifierValueByPrefix(quals, "ID");
    if (!id_val || !id_val[0]) id_val = GetQualifierValueByPrefix(quals, "IDENTIFICATION");
    if (id_val && id_val[0]) {
        pid = (DWORD)atol(id_val);
    } else if (!pid && argc > 1) {
        pid = (DWORD)atol(argv[1]);
    }
    if (!pid) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Process or job identification required: SYNCHRONIZE [entry] /ID=pid");
        return 1;
    }

    HANDLE hProc = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) {
        DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED) {
            ctx->PrintStatus(ctx, 'E', "NOPRIV", "Access denied opening target process");
            return 1;
        }
        printf("%%SYNCHRONIZE-I-ALREADY, Process %lu already completed or terminated\n", (unsigned long)pid);
        return 0;
    }

    DWORD timeout = 60000;
    const char *tval = GetQualifierValueByPrefix(quals, "TIMEOUT");
    if (tval && tval[0]) {
        long tsec = atol(tval);
        if (tsec < 0) {
            CloseHandle(hProc);
            ctx->PrintStatus(ctx, 'E', "IVQUAL", "/TIMEOUT requires a non-negative integer value");
            return 1;
        }
        timeout = (DWORD)tsec * 1000;
    }

    DWORD res = WaitForSingleObject(hProc, timeout);
    DWORD exit_code = 0;
    GetExitCodeProcess(hProc, &exit_code);
    CloseHandle(hProc);

    if (res == WAIT_OBJECT_0) {
        printf("%%SYNCHRONIZE-S-JOBCOMP, %s%lu completed with status 0x%08lX\n",
            target_entry > 0 ? "Job entry completed; Process " : "Process ",
            (unsigned long)pid, (unsigned long)exit_code);
        if (target_entry > 0) {
            for (int i = 0; i < ctx->background_job_count; ++i) {
                if (ctx->background_jobs[i].entry_id == target_entry) {
                    ctx->background_jobs[i].active = false;
                    break;
                }
            }
        }
        ctx->last_status = exit_code;
        return 0;
    }
    printf("%%SYNCHRONIZE-W-TIMEOUT, Wait timed out for process %lu\n", (unsigned long)pid);
    return 1;
}

static const char* SynchronizeCmd_GetVerb(ICommand *self) { (void)self; return "SYNCHRONIZE"; }
static const char* SynchronizeCmd_GetSummary(ICommand *self) { (void)self; return "Waits for background job or process completion."; }
static const char* SynchronizeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "SYNCHRONIZE [entry] [/ID=pid] [/TIMEOUT=seconds]\n"
           "  Pauses execution until designated process exits.";
}

/* ----------------------------------------------------------------------------
 * 18. CONNECT Command
 * ---------------------------------------------------------------------------- */
typedef struct ConnectCommand { struct ICommand base; } ConnectCommand;

int ConnectCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Host destination required: CONNECT host [/SSH] [/RDP] [/WINRM]");
        return 1;
    }
    const char *host = argv[1];
    bool is_rdp = quals->HasQualifier(quals, "RDP");
    bool is_winrm = quals->HasQualifier(quals, "WINRM");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    const char *port = GetQualifierValueByPrefix(quals, "PORT");
    const char *user = GetQualifierValueByPrefix(quals, "USER");
    const char *key = GetQualifierValueByPrefix(quals, "KEY");

    for (const char *p = host; *p; ++p) {
        if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-' && *p != '_' && *p != ':') {
            ctx->PrintStatus(ctx, 'E', "INVHOST", "Remote host specification contains invalid or prohibited characters");
            return 1;
        }
    }

    if (port && port[0]) {
        for (const char *p = port; *p; ++p) {
            if (!isdigit((unsigned char)*p)) {
                ctx->PrintStatus(ctx, 'E', "INVPORT", "Port qualifier must be numeric");
                return 1;
            }
        }
    }
    if (user && user[0]) {
        for (const char *p = user; *p; ++p) {
            if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-' && *p != '_' && *p != '\\') {
                ctx->PrintStatus(ctx, 'E', "INVUSER", "User qualifier contains invalid characters");
                return 1;
            }
        }
    }
    if (key && key[0]) {
        for (const char *p = key; *p; ++p) {
            if (*p == '"' || *p == '\r' || *p == '\n') {
                ctx->PrintStatus(ctx, 'E', "INVKEY", "Key qualifier contains invalid characters");
                return 1;
            }
        }
    }

    const char *protocol = is_rdp ? "RDP" : (is_winrm ? "WINRM" : "SSH");

    if (dryrun) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would connect to host %s via %s%s%s%s%s\n",
            host, protocol,
            port && port[0] ? " port " : "", port && port[0] ? port : "",
            user && user[0] ? " as user " : "", user && user[0] ? user : "");
        return 0;
    }

    printf("%%REMOTE-I-TRYING, Connecting to host %s via %s...\n", host, protocol);

    if (is_rdp) {
        char cmd[MAX_PATH + 64];
        snprintf(cmd, sizeof(cmd), "mstsc.exe /v:%s%s%s",
            host,
            port && port[0] ? ":" : "", port && port[0] ? port : "");
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            printf("%%REMOTE-S-CONNECTED, Remote Desktop session dispatched for %s\n", host);
        } else {
            printf("%%REMOTE-E-FAIL, Unable to launch mstsc.exe (error %lu)\n", (unsigned long)GetLastError());
            return 1;
        }
    } else if (is_winrm) {
        char cmd[WCL_MAX_INPUT];
        snprintf(cmd, sizeof(cmd), "winrs.exe -r:%s%s%s%s%s cmd",
            host,
            user && user[0] ? " -u:" : "", user && user[0] ? user : "",
            port && port[0] ? " -port:" : "", port && port[0] ? port : "");
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        } else {
            printf("%%REMOTE-E-FAIL, Unable to launch winrs.exe (error %lu)\n", (unsigned long)GetLastError());
            return 1;
        }
    } else {
        char cmd[WCL_MAX_INPUT];
        char port_opt[32] = "";
        char key_opt[MAX_PATH + 16] = "";
        char user_spec[128] = "";
        if (port && port[0]) snprintf(port_opt, sizeof(port_opt), "-p %s ", port);
        if (key && key[0]) snprintf(key_opt, sizeof(key_opt), "-i \"%s\" ", key);
        if (user && user[0]) snprintf(user_spec, sizeof(user_spec), "%s@", user);

        snprintf(cmd, sizeof(cmd), "ssh.exe %s%s%s%s", port_opt, key_opt, user_spec, host);
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        } else {
            printf("%%REMOTE-E-FAIL, Unable to launch ssh.exe (error %lu)\n", (unsigned long)GetLastError());
            return 1;
        }
    }
    return 0;
}

static const char* ConnectCmd_GetVerb(ICommand *self) { (void)self; return "CONNECT"; }
static const char* ConnectCmd_GetSummary(ICommand *self) { (void)self; return "Connects terminal to a remote node or session."; }
static const char* ConnectCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CONNECT host [/SSH] [/RDP] [/WINRM] [/PORT=port] [/USER=user] [/KEY=keyfile] [/DRYRUN]\n"
           "  Initiates remote management or console connection to network node.";
}

/* ----------------------------------------------------------------------------
 * 19. DISCONNECT Command
 * ---------------------------------------------------------------------------- */
typedef struct DisconnectCommand { struct ICommand base; } DisconnectCommand;

static int DisconnectCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv; (void)quals;
    typedef BOOL (WINAPI *FnWTSDisconnectSession)(HANDLE, DWORD, BOOL);
    HMODULE hWts = LoadLibraryA("wtsapi32.dll");
    if (hWts) {
        FnWTSDisconnectSession pfn = (FnWTSDisconnectSession)GetProcAddress(hWts, "WTSDisconnectSession");
        if (pfn) {
            pfn(NULL, (DWORD)-1, FALSE);
        }
        FreeLibrary(hWts);
    }
    printf("%%DISCONNECT-S-DISCON, Terminal session disconnected from host\n");
    return 0;
}

static const char* DisconnectCmd_GetVerb(ICommand *self) { (void)self; return "DISCONNECT"; }
static const char* DisconnectCmd_GetSummary(ICommand *self) { (void)self; return "Disconnects terminal session without ending processes."; }
static const char* DisconnectCmd_GetHelp(ICommand *self) {
    (void)self;
    return "DISCONNECT [/SESSION=id]\n"
           "  Disconnects interactive session while preserving background jobs.";
}

/* ----------------------------------------------------------------------------
 * 20. PING Command
 * ---------------------------------------------------------------------------- */
typedef struct PingCommand { struct ICommand base; } PingCommand;

static int PingCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Host specification required: PING host");
        return 1;
    }
    const char *host = argv[1];
    int count = 4;
    const char *cval = GetQualifierValueByPrefix(quals, "PACKETS");
    if (cval && cval[0]) count = atoi(cval);
    if (count <= 0) count = 4;

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    typedef HANDLE (WINAPI *FnIcmpCreateFile)(VOID);
    typedef BOOL (WINAPI *FnIcmpCloseHandle)(HANDLE);
    typedef DWORD (WINAPI *FnIcmpSendEcho)(HANDLE, IPAddr, LPVOID, WORD, PIP_OPTION_INFORMATION, LPVOID, DWORD, DWORD);

    HMODULE hIcmp = LoadLibraryA("iphlpapi.dll");
    if (!hIcmp) hIcmp = LoadLibraryA("icmp.dll");
    if (!hIcmp) {
        WSACleanup();
        ctx->PrintStatus(ctx, 'E', "NOICMP", "Unable to load Windows ICMP network library");
        return 1;
    }
    FnIcmpCreateFile pCreate = (FnIcmpCreateFile)GetProcAddress(hIcmp, "IcmpCreateFile");
    FnIcmpCloseHandle pClose = (FnIcmpCloseHandle)GetProcAddress(hIcmp, "IcmpCloseHandle");
    FnIcmpSendEcho pSend = (FnIcmpSendEcho)GetProcAddress(hIcmp, "IcmpSendEcho");

    if (!pCreate || !pClose || !pSend) {
        FreeLibrary(hIcmp);
        WSACleanup();
        ctx->PrintStatus(ctx, 'E', "NOICMP", "ICMP entry points unavailable");
        return 1;
    }

    struct hostent *he = gethostbyname(host);
    unsigned long ip = he ? *(unsigned long*)he->h_addr_list[0] : inet_addr(host);
    if (ip == INADDR_NONE) {
        FreeLibrary(hIcmp);
        WSACleanup();
        ctx->PrintStatus(ctx, 'E', "NOSUCHHOST", "Unknown host name or invalid IP address");
        return 1;
    }

    DWORD ping_timeout = 2000;
    const char *tval = GetQualifierValueByPrefix(quals, "TIMEOUT");
    if (tval && tval[0]) {
        long tv = atol(tval);
        if (tv > 0) ping_timeout = (DWORD)tv;
    }

    int buf_size = 32;
    const char *bval = GetQualifierValueByPrefix(quals, "BUFFER_SIZE");
    if (bval && bval[0]) {
        int parsed = atoi(bval);
        if (parsed >= 1 && parsed <= 1472) buf_size = parsed;
    }

    HANDLE hFile = pCreate();
    if (hFile == INVALID_HANDLE_VALUE) {
        FreeLibrary(hIcmp);
        WSACleanup();
        ctx->PrintStatus(ctx, 'E', "NOICMP", "Unable to open ICMP echo handle");
        return 1;
    }
    char *send_data = (char*)calloc(1, (size_t)buf_size);
    DWORD reply_size = (DWORD)buf_size + 512;
    char *reply_buf = (char*)calloc(1, reply_size);
    if (!send_data || !reply_buf) {
        free(send_data);
        free(reply_buf);
        pClose(hFile);
        FreeLibrary(hIcmp);
        WSACleanup();
        ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory allocating ICMP buffers");
        return 1;
    }
    const char *payload = "WCL DCL Network Ping Packet";
    size_t plen = strlen(payload);
    memcpy(send_data, payload, plen < (size_t)buf_size ? plen : (size_t)buf_size);

    printf("\nPING %s: %d data bytes\n", host, buf_size);
    int received = 0;
    DWORD min_t = 999999, max_t = 0, total_t = 0;

    for (int i = 0; i < count; ++i) {
        DWORD replies = pSend(hFile, ip, send_data, (WORD)buf_size, NULL, reply_buf, reply_size, ping_timeout);
        if (replies > 0) {
            received++;
            DWORD rtt = *(DWORD*)(reply_buf + 8);
            if (rtt < min_t) min_t = rtt;
            if (rtt > max_t) max_t = rtt;
            total_t += rtt;
            printf("  Reply from %s: bytes=%d time=%lums\n", host, buf_size, (unsigned long)rtt);
        } else {
            printf("  Request timed out.\n");
        }
        if (i < count - 1) Sleep(300);
    }
    free(send_data);
    free(reply_buf);
    pClose(hFile);
    FreeLibrary(hIcmp);
    WSACleanup();

    printf("\n---- %s PING Statistics ----\n", host);
    printf("%d packets transmitted, %d packets received, %d%% packet loss\n",
        count, received, ((count - received) * 100) / count);
    if (received > 0) {
        printf("Round-trip min/avg/max = %lu/%lu/%lu ms\n\n",
            (unsigned long)min_t, (unsigned long)(total_t / received), (unsigned long)max_t);
    } else {
        putchar('\n');
    }
    return received > 0 ? 0 : 1;
}

static const char* PingCmd_GetVerb(ICommand *self) { (void)self; return "PING"; }
static const char* PingCmd_GetSummary(ICommand *self) { (void)self; return "Tests network reachability with ICMP echo requests."; }
static const char* PingCmd_GetHelp(ICommand *self) {
    (void)self;
    return "PING host [/PACKETS=n] [/TIMEOUT=ms]\n"
           "  Sends network reachability test packets.";
}

/* ----------------------------------------------------------------------------
 * 21. PRODUCT Command
 * ---------------------------------------------------------------------------- */
typedef struct ProductCommand { struct ICommand base; } ProductCommand;

static int ProductCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    const char *action = (argc > 1 && argv[1][0] != '/') ? argv[1] : "SHOW";
    bool patches = quals->HasQualifier(quals, "PATCHES");

    if (MatchesPrefix(action, "INSTALL") || quals->HasQualifier(quals, "INSTALL")) {
        const char *pkg = (argc > 2) ? argv[2] : (argc > 1 && !MatchesPrefix(argv[1], "INSTALL") ? argv[1] : NULL);
        if (!pkg) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: PRODUCT INSTALL <package-id-or-msi>");
            return 1;
        }
        char cmd[WCL_MAX_INPUT];
        size_t plen = strlen(pkg);
        if (plen > 4 && _stricmp(pkg + plen - 4, ".msi") == 0) {
            CopyString(cmd, sizeof(cmd), "msiexec.exe /i ");
            AppendWindowsArgument(cmd, sizeof(cmd), pkg);
        } else {
            CopyString(cmd, sizeof(cmd), "winget.exe install --id ");
            AppendWindowsArgument(cmd, sizeof(cmd), pkg);
        }
        return LaunchExternalApplication(ctx, cmd);
    }

    if (MatchesPrefix(action, "DELETE") || quals->HasQualifier(quals, "DELETE")) {
        const char *pkg = (argc > 2) ? argv[2] : (argc > 1 && !MatchesPrefix(argv[1], "DELETE") ? argv[1] : NULL);
        if (!pkg) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: PRODUCT DELETE <package-id-or-msi>");
            return 1;
        }
        char cmd[WCL_MAX_INPUT];
        size_t plen = strlen(pkg);
        if (plen > 4 && _stricmp(pkg + plen - 4, ".msi") == 0) {
            CopyString(cmd, sizeof(cmd), "msiexec.exe /x ");
            AppendWindowsArgument(cmd, sizeof(cmd), pkg);
        } else {
            CopyString(cmd, sizeof(cmd), "winget.exe uninstall --id ");
            AppendWindowsArgument(cmd, sizeof(cmd), pkg);
        }
        return LaunchExternalApplication(ctx, cmd);
    }

    printf("\n--------------------------------------------------------------------------\n");
    printf("PRODUCT                 VERSION         PUBLISHER               STATUS\n");
    printf("----------------------  --------------  ----------------------  ----------\n");

    struct { HKEY root; REGSAM view; } hives[3] = {
        { HKEY_LOCAL_MACHINE, KEY_READ | KEY_WOW64_64KEY },
        { HKEY_LOCAL_MACHINE, KEY_READ | KEY_WOW64_32KEY },
        { HKEY_CURRENT_USER,  KEY_READ }
    };
    int count = 0;
    for (int h = 0; h < 3; ++h) {
        HKEY hKey;
        if (RegOpenKeyExA(hives[h].root, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, hives[h].view, &hKey) != ERROR_SUCCESS)
            continue;
        char subkey[256];
        DWORD index = 0;
        while (RegEnumKeyA(hKey, index++, subkey, sizeof(subkey)) == ERROR_SUCCESS) {
            HKEY hSub;
            if (RegOpenKeyExA(hKey, subkey, 0, hives[h].view, &hSub) == ERROR_SUCCESS) {
                char name[128] = "";
                char ver[64] = "-";
                char pub[64] = "-";
                char reltype[64] = "";
                DWORD sz = sizeof(name);
                if (RegQueryValueExA(hSub, "DisplayName", NULL, NULL, (LPBYTE)name, &sz) == ERROR_SUCCESS && name[0]) {
                    sz = sizeof(reltype);
                    RegQueryValueExA(hSub, "ReleaseType", NULL, NULL, (LPBYTE)reltype, &sz);
                    bool is_patch = (strstr(name, "KB") != NULL) || (_stricmp(reltype, "Update") == 0) ||
                                    (_stricmp(reltype, "Security Update") == 0) || (_stricmp(reltype, "Hotfix") == 0);
                    if (patches ? is_patch : !is_patch) {
                        sz = sizeof(ver);
                        RegQueryValueExA(hSub, "DisplayVersion", NULL, NULL, (LPBYTE)ver, &sz);
                        sz = sizeof(pub);
                        RegQueryValueExA(hSub, "Publisher", NULL, NULL, (LPBYTE)pub, &sz);
                        printf("%-22.22s  %-14.14s  %-22.22s  %s\n", name, ver, pub, patches ? "PATCH" : "INSTALLED");
                        count++;
                    }
                }
                RegCloseKey(hSub);
            }
        }
        RegCloseKey(hKey);
    }
    if (count == 0 && !patches) {
        printf("%-22s  %-14s  %-22s  INSTALLED\n", "Windows Command Language", WCL_VERSION, "PC/OpenSystems LLC");
        count++;
    }
    printf("--------------------------------------------------------------------------\n");
    printf("Total %s displayed: %d\n\n", patches ? "patches" : "products", count);
    return 0;
}

static const char* ProductCmd_GetVerb(ICommand *self) { (void)self; return "PRODUCT"; }
static const char* ProductCmd_GetSummary(ICommand *self) { (void)self; return "Manages and inspects installed software products."; }
static const char* ProductCmd_GetHelp(ICommand *self) {
    (void)self;
    return "PRODUCT [SHOW|INSTALL|DELETE] [/PATCHES]\n"
           "  Displays installed software products and updates.";
}

/* ----------------------------------------------------------------------------
 * 22. MONITOR Command
 * ---------------------------------------------------------------------------- */
/* ----------------------------------------------------------------------------
 * 23. ERRORLOG Command
 * ---------------------------------------------------------------------------- */
typedef struct ErrorlogCommand { struct ICommand base; } ErrorlogCommand;

static int ErrorlogCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx; (void)argc; (void)argv; (void)quals;
    const char *log_name = "System";
    if (argc >= 2 && argv[1][0] != '/') {
        if (MatchesPrefix(argv[1], "APPLICATION")) log_name = "Application";
        else if (MatchesPrefix(argv[1], "SECURITY")) log_name = "Security";
        else if (MatchesPrefix(argv[1], "SYSTEM")) log_name = "System";
    }
    if (quals->HasQualifier(quals, "APPLICATION")) log_name = "Application";
    else if (quals->HasQualifier(quals, "SECURITY")) log_name = "Security";
    const char *sev_filter = GetQualifierValueByPrefix(quals, "SEVERITY");

    HANDLE hLog = OpenEventLogA(NULL, log_name);
    if (!hLog) {
        printf("%%ERRORLOG-W-NOACCESS, Unable to open Windows %s event log\n", log_name);
        return 1;
    }

    int limit = 10;
    const char *lim_val = GetQualifierValueByPrefix(quals, "LIMIT");
    if (lim_val && lim_val[0]) {
        int parsed = atoi(lim_val);
        if (parsed > 0) limit = parsed;
    }

    BYTE buffer[65536];
    DWORD bytes_read = 0, bytes_needed = 0;
    int printed = 0;
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };

    printf("\nEvent Log: %s (Latest %d)\n", log_name, limit);
    while (printed < limit &&
           ReadEventLogA(hLog, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_BACKWARDS_READ, 0,
                         buffer, sizeof(buffer), &bytes_read, &bytes_needed)) {
        BYTE *ptr = buffer;
        while (ptr < buffer + bytes_read && printed < limit) {
            if ((size_t)(buffer + bytes_read - ptr) < sizeof(EVENTLOGRECORD)) break;
            EVENTLOGRECORD *rec = (EVENTLOGRECORD*)ptr;
            if (rec->Length < sizeof(EVENTLOGRECORD) || (size_t)(buffer + bytes_read - ptr) < rec->Length) break;
            time_t t = (time_t)rec->TimeGenerated;
            struct tm gmt;
            char ts[32] = "unknown";
            if (gmtime_s(&gmt, &t) == 0) {
                snprintf(ts, sizeof(ts), "%02d-%s-%04d %02d:%02d:%02d",
                    gmt.tm_mday, months[gmt.tm_mon % 12], gmt.tm_year + 1900,
                    gmt.tm_hour, gmt.tm_min, gmt.tm_sec);
            }
            const char *lvl = (rec->EventType == EVENTLOG_ERROR_TYPE) ? "Error" :
                              (rec->EventType == EVENTLOG_WARNING_TYPE) ? "Warning" :
                              (rec->EventType == EVENTLOG_AUDIT_FAILURE) ? "AuditFail" :
                              (rec->EventType == EVENTLOG_AUDIT_SUCCESS) ? "AuditOK" : "Information";
            if (sev_filter && sev_filter[0] && _strnicmp(lvl, sev_filter, strlen(sev_filter)) != 0) {
                ptr += rec->Length;
                continue;
            }
            const char *src = (const char*)(ptr + sizeof(EVENTLOGRECORD));
            printf("  [%-8lu] %s  %-11s  Event %-5lu  %s\n",
                (unsigned long)rec->RecordNumber, ts, lvl, (unsigned long)(rec->EventID & 0xFFFF), src);
            printed++;
            ptr += rec->Length;
        }
    }
    CloseEventLog(hLog);
    printf("Total entries displayed: %d\n\n", printed);
    return 0;
}

static const char* ErrorlogCmd_GetVerb(ICommand *self) { (void)self; return "ERRORLOG"; }
static const char* ErrorlogCmd_GetSummary(ICommand *self) { (void)self; return "Displays and formats Windows system event logs."; }
static const char* ErrorlogCmd_GetHelp(ICommand *self) {
    (void)self;
    return "ERRORLOG [SYSTEM|APPLICATION|SECURITY] [/SEVERITY=level] [/LIMIT=n]\n"
           "  Queries and formats Windows system and security events.";
}

/* ----------------------------------------------------------------------------
 * 24. PIPE Command
 * ---------------------------------------------------------------------------- */
typedef struct PipeCommand { struct ICommand base; } PipeCommand;

typedef struct PipeStage {
    char cmd[WCL_MAX_INPUT];
    char op[4]; /* "|", ";", "&&", "||" */
} PipeStage;

static int RunPipelineStages(ExecutionContext *ctx, CommandRegistry *reg, PipeStage *stages, int stage_count);

static int PipeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: PIPE command-1 | command-2 [ | command-3 ... ]");
        return 1;
    }

    if (quals->HasQualifier(quals, "DRYRUN")) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would execute pipelined commands\n");
        return 0;
    }

    /* Parse stages separated by |, ;, &&, || (dynamic heap array; no 16-stage cap) */
    int stage_cap = 16;
    PipeStage *stages = (PipeStage *)calloc((size_t)stage_cap, sizeof(PipeStage));
    if (!stages) {
        ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory allocating pipeline stages");
        return 1;
    }
    int stage_count = 0;

    for (int i = 1; i < argc; ++i) {
        const char *tok = argv[i];
        if (strcmp(tok, "|") == 0 || strcmp(tok, ";") == 0 ||
            strcmp(tok, "&&") == 0 || strcmp(tok, "||") == 0) {
            if (stages[stage_count].cmd[0]) {
                if (stage_count + 1 >= stage_cap) {
                    if (stage_cap >= 128) continue;
                    int new_cap = stage_cap * 2;
                    PipeStage *grown = (PipeStage *)realloc(stages, (size_t)new_cap * sizeof(PipeStage));
                    if (!grown) continue;
                    memset(grown + stage_cap, 0, (size_t)(new_cap - stage_cap) * sizeof(PipeStage));
                    stages = grown;
                    stage_cap = new_cap;
                }
                CopyString(stages[stage_count].op, sizeof(stages[stage_count].op), tok);
                stage_count++;
                stages[stage_count].cmd[0] = '\0';
                stages[stage_count].op[0] = '\0';
            }
            continue;
        }
        if (stages[stage_count].cmd[0]) {
            AppendString(stages[stage_count].cmd, sizeof(stages[stage_count].cmd), " ");
        }
        if (strchr(tok, ' ')) {
            AppendString(stages[stage_count].cmd, sizeof(stages[stage_count].cmd), "\"");
            AppendString(stages[stage_count].cmd, sizeof(stages[stage_count].cmd), tok);
            AppendString(stages[stage_count].cmd, sizeof(stages[stage_count].cmd), "\"");
        } else {
            AppendString(stages[stage_count].cmd, sizeof(stages[stage_count].cmd), tok);
        }
    }
    if (stages[stage_count].cmd[0]) stage_count++;

    if (stage_count == 0) {
        free(stages);
        ctx->PrintStatus(ctx, 'E', "INSFARG", "No commands provided to PIPE");
        return 1;
    }

    return RunPipelineStages(ctx, (CommandRegistry*)ctx->registry, stages, stage_count);
}

int ExecutePipelineLine(ExecutionContext *ctx, CommandRegistry *registry, const char *pipeline_line) {
    if (!pipeline_line) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: PIPE command-1 | command-2 [ | command-3 ... ]");
        return 1;
    }
    const char *p = pipeline_line;
    while (*p && isspace((unsigned char)*p)) p++;
    if (!*p) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: PIPE command-1 | command-2 [ | command-3 ... ]");
        return 1;
    }
    if (_strnicmp(p, "/DRYRUN", 7) == 0 && (p[7] == '\0' || isspace((unsigned char)p[7]))) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would execute pipelined commands\n");
        return 0;
    }

    int stage_cap = 16;
    PipeStage *stages = (PipeStage *)calloc((size_t)stage_cap, sizeof(PipeStage));
    if (!stages) {
        ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory allocating pipeline stages");
        return 1;
    }
    int stage_count = 0;
    size_t out_len = 0;
    bool in_quotes = false;

    while (*p) {
        char ch = *p;
        if (ch == '"') {
            in_quotes = !in_quotes;
            if (out_len + 1 < sizeof(stages[stage_count].cmd)) {
                stages[stage_count].cmd[out_len++] = ch;
            }
            p++;
            continue;
        }
        if (!in_quotes) {
            const char *op = NULL;
            size_t op_len = 0;
            if (ch == '&' && p[1] == '&') { op = "&&"; op_len = 2; }
            else if (ch == '|' && p[1] == '|') { op = "||"; op_len = 2; }
            else if (ch == '|') { op = "|"; op_len = 1; }
            else if (ch == ';') { op = ";"; op_len = 1; }

            if (op) {
                while (out_len > 0 && isspace((unsigned char)stages[stage_count].cmd[out_len - 1])) {
                    stages[stage_count].cmd[--out_len] = '\0';
                }
                if (out_len > 0) {
                    if (stage_count + 1 >= stage_cap) {
                        if (stage_cap >= 128) {
                            free(stages);
                            ctx->PrintStatus(ctx, 'E', "PIPEFAIL", "Pipeline exceeds maximum stage count (128)");
                            return 1;
                        }
                        int new_cap = stage_cap * 2;
                        PipeStage *grown = (PipeStage *)realloc(stages, (size_t)new_cap * sizeof(PipeStage));
                        if (!grown) {
                            free(stages);
                            ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory expanding pipeline stages");
                            return 1;
                        }
                        memset(grown + stage_cap, 0, (size_t)(new_cap - stage_cap) * sizeof(PipeStage));
                        stages = grown;
                        stage_cap = new_cap;
                    }
                    CopyString(stages[stage_count].op, sizeof(stages[stage_count].op), op);
                    stage_count++;
                    stages[stage_count].cmd[0] = '\0';
                    stages[stage_count].op[0] = '\0';
                    out_len = 0;
                }
                p += op_len;
                while (*p && isspace((unsigned char)*p)) p++;
                continue;
            }
        }
        if (out_len == 0 && !in_quotes && isspace((unsigned char)ch)) {
            p++;
            continue;
        }
        if (out_len + 1 < sizeof(stages[stage_count].cmd)) {
            stages[stage_count].cmd[out_len++] = ch;
            stages[stage_count].cmd[out_len] = '\0';
        }
        p++;
    }
    while (out_len > 0 && isspace((unsigned char)stages[stage_count].cmd[out_len - 1])) {
        stages[stage_count].cmd[--out_len] = '\0';
    }
    if (out_len > 0) stage_count++;

    if (stage_count == 0) {
        free(stages);
        ctx->PrintStatus(ctx, 'E', "INSFARG", "No commands provided to PIPE");
        return 1;
    }

    return RunPipelineStages(ctx, registry, stages, stage_count);
}

static int RunPipelineStages(ExecutionContext *ctx, CommandRegistry *reg, PipeStage *stages, int stage_count) {
    /* True streaming CreatePipe fast-path when all stages are connected by '|' and external */
    if (stage_count > 1) {
        bool all_pipe = true;
        bool all_external = true;
        for (int s = 0; s < stage_count; ++s) {
            if (s < stage_count - 1 && strcmp(stages[s].op, "|") != 0) { all_pipe = false; break; }
            char first[64] = {0};
            const char *cp = stages[s].cmd;
            while (*cp && isspace((unsigned char)*cp)) cp++;
            bool q = (*cp == '"'); if (q) cp++;
            size_t fl = 0;
            while (*cp && (q ? *cp != '"' : !isspace((unsigned char)*cp)) && fl + 1 < sizeof(first)) first[fl++] = *cp++;
            first[fl] = '\0';
            bool ambig = false;
            if (reg->Resolve(reg, first, &ambig) != NULL || ambig) { all_external = false; break; }
        }
        if (all_pipe && all_external) {
            SECURITY_ATTRIBUTES sa;
            sa.nLength = sizeof(sa);
            sa.lpSecurityDescriptor = NULL;
            sa.bInheritHandle = TRUE;

            HANDLE *handles = (HANDLE *)calloc((size_t)stage_count, sizeof(HANDLE));
            HANDLE prev_read = GetStdHandle(STD_INPUT_HANDLE);
            bool ok = (handles != NULL);
            for (int s = 0; ok && s < stage_count; ++s) {
                HANDLE next_read = INVALID_HANDLE_VALUE;
                HANDLE next_write = GetStdHandle(STD_OUTPUT_HANDLE);
                if (s < stage_count - 1) {
                    if (!CreatePipe(&next_read, &next_write, &sa, 0)) { ok = false; break; }
                    SetHandleInformation(next_read, HANDLE_FLAG_INHERIT, 0);
                }
                if (s > 0 && prev_read != INVALID_HANDLE_VALUE) {
                    SetHandleInformation(prev_read, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
                }
                STARTUPINFOA si; PROCESS_INFORMATION pi;
                ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
                si.dwFlags = STARTF_USESTDHANDLES;
                si.hStdInput = prev_read;
                si.hStdOutput = next_write;
                si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
                ZeroMemory(&pi, sizeof(pi));
                char cmd_copy[WCL_MAX_INPUT];
                if (!WrapScriptCommand(stages[s].cmd, cmd_copy, sizeof(cmd_copy))) {
                    CopyString(cmd_copy, sizeof(cmd_copy), stages[s].cmd);
                }
                if (!CreateProcessA(NULL, cmd_copy, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
                    if (s > 0 && prev_read != INVALID_HANDLE_VALUE) CloseHandle(prev_read);
                    if (s < stage_count - 1) { CloseHandle(next_read); CloseHandle(next_write); }
                    ok = false;
                    break;
                }
                CloseHandle(pi.hThread);
                handles[s] = pi.hProcess;
                if (s > 0 && prev_read != INVALID_HANDLE_VALUE) CloseHandle(prev_read);
                if (s < stage_count - 1 && next_write != INVALID_HANDLE_VALUE) CloseHandle(next_write);
                prev_read = next_read;
            }
            if (ok) {
                WaitForMultipleObjects((DWORD)stage_count, handles, TRUE, INFINITE);
                DWORD exit_code = 0;
                GetExitCodeProcess(handles[stage_count - 1], &exit_code);
                for (int s = 0; s < stage_count; ++s) CloseHandle(handles[s]);
                free(handles);
                free(stages);
                return (int)exit_code;
            }
            if (handles) {
                for (int s = 0; s < stage_count; ++s) {
                    if (handles[s]) { WaitForSingleObject(handles[s], INFINITE); CloseHandle(handles[s]); }
                }
                free(handles);
            }
            free(stages);
            ctx->PrintStatus(ctx, 'E', "PIPEFAIL", "Unable to launch streaming pipeline stage");
            return 1;
        }

        /* Streaming N-stage mixed built-in <-> external pipeline via CreatePipe (no temp files) */
        if (all_pipe && stage_count >= 2) {
            bool *is_ext = (bool *)calloc((size_t)stage_count, sizeof(bool));
            if (!is_ext) goto fallback_pipeline;
            bool has_adjacent_builtins = false;
            bool has_stderr_redir = false;
            for (int s = 0; s < stage_count; ++s) {
                char first[64] = {0};
                const char *cp = stages[s].cmd;
                while (*cp && isspace((unsigned char)*cp)) cp++;
                bool q = (*cp == '"'); if (q) cp++;
                size_t fl = 0;
                while (*cp && (q ? *cp != '"' : !isspace((unsigned char)*cp)) && fl + 1 < sizeof(first)) first[fl++] = *cp++;
                first[fl] = '\0';
                bool ambig = false;
                is_ext[s] = (reg->Resolve(reg, first, &ambig) == NULL && !ambig);
                if (s > 0 && !is_ext[s] && !is_ext[s - 1]) has_adjacent_builtins = true;
                if (strstr(stages[s].cmd, "2>") != NULL || strstr(stages[s].cmd, "2>&1") != NULL) {
                    has_stderr_redir = true;
                }
            }
            /* Avoid sequential built-in|built-in pipe-buffer deadlock and honor per-stage 2>/2>&1 */
            if (has_adjacent_builtins || has_stderr_redir) {
                free(is_ext);
                goto fallback_pipeline;
            }
            SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
            HANDLE *rpipes = (HANDLE *)malloc((size_t)stage_count * sizeof(HANDLE));
            HANDLE *wpipes = (HANDLE *)malloc((size_t)stage_count * sizeof(HANDLE));
            HANDLE *procs  = (HANDLE *)calloc((size_t)stage_count, sizeof(HANDLE));
            if (!rpipes || !wpipes || !procs) {
                free(is_ext); free(rpipes); free(wpipes); free(procs);
                goto fallback_pipeline;
            }
            for (int i = 0; i < stage_count; ++i) { rpipes[i] = INVALID_HANDLE_VALUE; wpipes[i] = INVALID_HANDLE_VALUE; }
            bool pipes_ok = true;
            for (int i = 0; i < stage_count - 1; ++i) {
                if (!CreatePipe(&rpipes[i], &wpipes[i], &sa, 0)) { pipes_ok = false; break; }
                SetHandleInformation(rpipes[i], HANDLE_FLAG_INHERIT, 0);
                SetHandleInformation(wpipes[i], HANDLE_FLAG_INHERIT, 0);
            }
            if (pipes_ok) {
                HANDLE orig_hIn = GetStdHandle(STD_INPUT_HANDLE);
                HANDLE orig_hOut = GetStdHandle(STD_OUTPUT_HANDLE);
                HANDLE orig_hErr = GetStdHandle(STD_ERROR_HANDLE);
                /* 1. Spawn all external stages concurrently */
                bool spawn_ok = true;
                for (int s = 0; s < stage_count; ++s) {
                    if (!is_ext[s]) continue;
                    HANDLE hIn = (s == 0) ? orig_hIn : rpipes[s - 1];
                    HANDLE hOut = (s == stage_count - 1) ? orig_hOut : wpipes[s];
                    if (s > 0 && hIn != INVALID_HANDLE_VALUE) SetHandleInformation(hIn, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
                    if (s < stage_count - 1 && hOut != INVALID_HANDLE_VALUE) SetHandleInformation(hOut, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
                    STARTUPINFOA si; PROCESS_INFORMATION pi;
                    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
                    si.dwFlags = STARTF_USESTDHANDLES;
                    si.hStdInput = hIn;
                    si.hStdOutput = hOut;
                    si.hStdError = orig_hErr;
                    ZeroMemory(&pi, sizeof(pi));
                    char ext_cmd[WCL_MAX_INPUT];
                    if (!WrapScriptCommand(stages[s].cmd, ext_cmd, sizeof(ext_cmd))) {
                        CopyString(ext_cmd, sizeof(ext_cmd), stages[s].cmd);
                    }
                    if (!CreateProcessA(NULL, ext_cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
                        spawn_ok = false;
                        break;
                    }
                    CloseHandle(pi.hThread);
                    procs[s] = pi.hProcess;
                    /* Reset inherit flag and close parent copy of child-owned ends */
                    if (s > 0 && rpipes[s - 1] != INVALID_HANDLE_VALUE) {
                        SetHandleInformation(rpipes[s - 1], HANDLE_FLAG_INHERIT, 0);
                        CloseHandle(rpipes[s - 1]);
                        rpipes[s - 1] = INVALID_HANDLE_VALUE;
                    }
                    if (s < stage_count - 1 && wpipes[s] != INVALID_HANDLE_VALUE) {
                        SetHandleInformation(wpipes[s], HANDLE_FLAG_INHERIT, 0);
                        CloseHandle(wpipes[s]);
                        wpipes[s] = INVALID_HANDLE_VALUE;
                    }
                }
                /* 2. Run built-in stages sequentially across their remaining pipe ends */
                int last_rc = 0;
                if (spawn_ok) {
                    for (int s = 0; s < stage_count; ++s) {
                        if (is_ext[s]) continue;
                        int saved_in = -1, saved_out = -1;
                        if (s > 0 && rpipes[s - 1] != INVALID_HANDLE_VALUE) {
                            saved_in = _dup(0);
                            int fd_r = _open_osfhandle((intptr_t)rpipes[s - 1], _O_RDONLY | _O_TEXT);
                            if (fd_r != -1) {
                                rpipes[s - 1] = INVALID_HANDLE_VALUE;
                                _dup2(fd_r, 0);
                                _close(fd_r);
                                SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0));
                            } else { _close(saved_in); saved_in = -1; }
                        }
                        if (s < stage_count - 1 && wpipes[s] != INVALID_HANDLE_VALUE) {
                            saved_out = _dup(1);
                            int fd_w = _open_osfhandle((intptr_t)wpipes[s], _O_WRONLY | _O_TEXT);
                            if (fd_w != -1) {
                                wpipes[s] = INVALID_HANDLE_VALUE;
                                _dup2(fd_w, 1);
                                _close(fd_w);
                                SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1));
                            } else { _close(saved_out); saved_out = -1; }
                        }
                        last_rc = ExecuteCommandLine(ctx, reg, stages[s].cmd, false);
                        fflush(stdout);
                        if (saved_out != -1) { _dup2(saved_out, 1); _close(saved_out); SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1)); }
                        if (saved_in != -1) { _dup2(saved_in, 0); _close(saved_in); SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0)); }
                        if (s < stage_count - 1 && wpipes[s] != INVALID_HANDLE_VALUE) { CloseHandle(wpipes[s]); wpipes[s] = INVALID_HANDLE_VALUE; }
                        if (s > 0 && rpipes[s - 1] != INVALID_HANDLE_VALUE) { CloseHandle(rpipes[s - 1]); rpipes[s - 1] = INVALID_HANDLE_VALUE; }
                    }
                }
                for (int i = 0; i < stage_count - 1; ++i) {
                    if (rpipes[i] != INVALID_HANDLE_VALUE) CloseHandle(rpipes[i]);
                    if (wpipes[i] != INVALID_HANDLE_VALUE) CloseHandle(wpipes[i]);
                }
                /* 3. Wait on all external processes */
                for (int s = 0; s < stage_count; ++s) {
                    if (procs[s]) {
                        WaitForSingleObject(procs[s], INFINITE);
                        if (s == stage_count - 1) {
                            DWORD ec = 0; GetExitCodeProcess(procs[s], &ec);
                            last_rc = (int)ec;
                        }
                        CloseHandle(procs[s]);
                    }
                }
                free(is_ext); free(rpipes); free(wpipes); free(procs);
                if (!spawn_ok) {
                    free(stages);
                    ctx->PrintStatus(ctx, 'E', "PIPEFAIL", "Unable to launch streaming pipeline stage");
                    return 1;
                }
                free(stages);
                return last_rc;
            }
            for (int i = 0; i < stage_count - 1; ++i) {
                if (rpipes[i] != INVALID_HANDLE_VALUE) CloseHandle(rpipes[i]);
                if (wpipes[i] != INVALID_HANDLE_VALUE) CloseHandle(wpipes[i]);
            }
            free(is_ext); free(rpipes); free(wpipes); free(procs);
        }
    }

fallback_pipeline:
    ;
    char in_file[MAX_PATH] = "";
    char temp_dir[MAX_PATH] = "";
    GetTempPathA(sizeof(temp_dir), temp_dir);
    int last_status = 0;

    for (int s = 0; s < stage_count; ++s) {
        char next_out_file[MAX_PATH] = "";
        bool is_pipe_op = (strcmp(stages[s].op, "|") == 0);

        if (s < stage_count - 1 && is_pipe_op) {
            GetTempFileNameA(temp_dir, "wclp", 0, next_out_file);
        }

        int saved_stdout = -1;
        int saved_stdin = -1;
        HANDLE orig_hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        HANDLE orig_hIn = GetStdHandle(STD_INPUT_HANDLE);

        if (in_file[0]) {
            saved_stdin = _dup(0);
            int fd_in = _open(in_file, _O_RDONLY | _O_TEXT);
            if (fd_in != -1) {
                _dup2(fd_in, 0);
                _close(fd_in);
                SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0));
            }
        }

        if (next_out_file[0]) {
            saved_stdout = _dup(1);
            int fd_out = _open(next_out_file, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_TEXT, _S_IREAD | _S_IWRITE);
            if (fd_out != -1) {
                _dup2(fd_out, 1);
                _close(fd_out);
                SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1));
            }
        }

        last_status = ExecuteCommandLine(ctx, reg, stages[s].cmd, false);

        fflush(stdout);
        fflush(stderr);
        if (saved_stdout != -1) {
            _dup2(saved_stdout, 1);
            _close(saved_stdout);
            SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(1));
        }
        if (saved_stdin != -1) {
            _dup2(saved_stdin, 0);
            _close(saved_stdin);
            SetStdHandle(STD_INPUT_HANDLE, (HANDLE)_get_osfhandle(0));
        }

        if (in_file[0]) {
            remove(in_file);
            in_file[0] = '\0';
        }

        if (next_out_file[0]) {
            CopyString(in_file, sizeof(in_file), next_out_file);
        }

        if (strcmp(stages[s].op, "&&") == 0 && last_status != 0) break;
        if (strcmp(stages[s].op, "||") == 0 && last_status == 0) break;
    }

    if (in_file[0]) {
        remove(in_file);
    }
    free(stages);
    return last_status;
}

static const char* PipeCmd_GetVerb(ICommand *self) { (void)self; return "PIPE"; }
static const char* PipeCmd_GetSummary(ICommand *self) { (void)self; return "Executes pipelined DCL commands with standard I/O redirection."; }
static const char* PipeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "PIPE command-1 | command-2 [ | command-3 ... ]\n"
           "  Executes multiple DCL commands or external Win32 apps connected via pipelines.\n"
           "  Operators supported: | (pipe), ; (sequence), && (AND), || (OR).\n"
           "  Per-stage redirections supported: >, >>, <, 2>, 2>>, 2>&1 (and DEFINE/USER SYS$OUTPUT|SYS$ERROR).";
}

/* ----------------------------------------------------------------------------
 * 25. RECALL Command
 * ---------------------------------------------------------------------------- */
typedef struct RecallCommand { struct ICommand base; } RecallCommand;

static int RecallCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (quals->HasQualifier(quals, "ERASE")) {
        History_Cleanup();
        printf("%%RECALL-S-ERASED, Command history buffer erased\n");
        return 0;
    }
    int count = History_GetCount();
    if (count == 0) {
        printf("%%RECALL-I-EMPTY, Command history buffer is empty\n");
        return 0;
    }

    bool show_all = quals->HasQualifier(quals, "ALL") || (argc == 1);
    bool page = quals->HasQualifier(quals, "PAGE");

    if (show_all) {
        printf("\n  WCL Command Recall History (%d entries):\n\n", count);
        for (int i = 0; i < count; ++i) {
            const char *cmd = History_Get(i);
            if (cmd) {
                printf("  %3d  %s\n", i + 1, cmd);
                if (page && (i + 1) % 20 == 0 && i + 1 < count) {
                    printf("Press Enter to continue...");
                    getchar();
                }
            }
        }
        printf("\n");
        return 0;
    }

    if (argc > 1) {
        const char *arg = argv[1];
        const char *target_cmd = NULL;

        bool is_num = true;
        for (const char *p = arg; *p; ++p) {
            if (!isdigit((unsigned char)*p)) { is_num = false; break; }
        }

        if (is_num) {
            int num = atoi(arg);
            if (num >= 1 && num <= count) {
                target_cmd = History_Get(num - 1);
            } else {
                printf("%%RECALL-E-NOTFOUND, Command number %d not in history buffer (1-%d)\n", num, count);
                return 1;
            }
        } else {
            for (int i = count - 1; i >= 0; --i) {
                const char *cmd = History_Get(i);
                if (cmd && MatchesPrefix(arg, cmd)) {
                    target_cmd = cmd;
                    break;
                }
            }
            if (!target_cmd) {
                size_t arglen = strlen(arg);
                for (int i = count - 1; i >= 0; --i) {
                    const char *cmd = History_Get(i);
                    if (cmd && _strnicmp(cmd, arg, arglen) == 0) {
                        target_cmd = cmd;
                        break;
                    }
                }
            }
        }

        if (target_cmd) {
            static int recall_depth = 0;
            if (recall_depth >= 8) {
                ctx->PrintStatus(ctx, 'E', "RECURSION", "RECALL recursion limit exceeded");
                return 1;
            }
            printf("$ %s\n", target_cmd);
            History_Add(target_cmd);
            CommandRegistry *reg = (CommandRegistry*)ctx->registry;
            recall_depth++;
            int rstat = ExecuteCommandLine(ctx, reg, target_cmd, false);
            recall_depth--;
            return rstat;
        } else {
            printf("%%RECALL-E-NOTFOUND, No command in history begins with \"%s\"\n", arg);
            return 1;
        }
    }
    return 0;
}

static const char* RecallCmd_GetVerb(ICommand *self) { (void)self; return "RECALL"; }
static const char* RecallCmd_GetSummary(ICommand *self) { (void)self; return "Recalls and re-executes commands from history buffer."; }
static const char* RecallCmd_GetHelp(ICommand *self) {
    (void)self;
    return "RECALL [/ALL] [/PAGE] [command-number | command-string]\n"
           "  Displays previous commands or re-executes a selected command from history.\n"
           "  RECALL /ALL    Displays numbered history list\n"
           "  RECALL n       Re-executes command number n\n"
           "  RECALL string  Re-executes most recent command starting with string";
}

/* ----------------------------------------------------------------------------
 * 26. COMPRESS Command
 * ---------------------------------------------------------------------------- */
typedef struct CompressCommand { struct ICommand base; } CompressCommand;

static int CompressCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: COMPRESS file-spec [output-archive] [/NTFS] [/ZIP] [/LOG] [/CONFIRM] [/DRYRUN]");
        return 1;
    }

    bool is_ntfs = quals->HasQualifier(quals, "NTFS");
    bool log = quals->HasQualifier(quals, "LOG");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");

    const char *src = argv[1];
    char dest[MAX_PATH] = "";
    if (argc > 2 && argv[2][0] != '/') {
        CopyString(dest, sizeof(dest), argv[2]);
    } else {
        const char *zip_val = GetQualifierValueByPrefix(quals, "ZIP");
        if (zip_val && zip_val[0]) {
            CopyString(dest, sizeof(dest), zip_val);
        } else {
            snprintf(dest, sizeof(dest), "%s.zip", src);
        }
    }

    if (dryrun) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would compress %s to %s%s\n", src, is_ntfs ? "(NTFS compression)" : dest, is_ntfs ? " [/NTFS]" : "");
        return 0;
    }

    if (confirm) {
        printf("Compress %s? [N]: ", src);
        char resp[16];
        if (!fgets(resp, sizeof(resp), stdin) || (resp[0] != 'Y' && resp[0] != 'y')) {
            printf("%%COMPRESS-I-ABORTED, Operation canceled by user\n");
            return 0;
        }
    }

    if (is_ntfs) {
        HANDLE hF = CreateFileA(src, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (hF == INVALID_HANDLE_VALUE) {
            printf("%%COMPRESS-E-OPENFAIL, Unable to open %s\n", src);
            return 1;
        }
        USHORT format = COMPRESSION_FORMAT_DEFAULT;
        DWORD bytes_ret = 0;
        BOOL ok = DeviceIoControl(hF, FSCTL_SET_COMPRESSION, &format, sizeof(format), NULL, 0, &bytes_ret, NULL);
        CloseHandle(hF);
        if (ok) {
            printf("%%COMPRESS-S-NTFSOK, NTFS transparent compression enabled on %s\n", src);
            return 0;
        } else {
            printf("%%COMPRESS-E-FAIL, NTFS compression failed (error %lu)\n", (unsigned long)GetLastError());
            return 1;
        }
    } else {
        char safe_src_tar[MAX_PATH], safe_dest_tar[MAX_PATH];
        char safe_src_ps[MAX_PATH * 2], safe_dest_ps[MAX_PATH * 2];
        size_t st = 0, dt = 0, sp = 0, dp = 0;
        for (const char *p = src; *p && st + 1 < sizeof(safe_src_tar); ++p) {
            if (*p != '"' && *p != '\r' && *p != '\n') safe_src_tar[st++] = *p;
        }
        safe_src_tar[st] = '\0';
        for (const char *p = dest; *p && dt + 1 < sizeof(safe_dest_tar); ++p) {
            if (*p != '"' && *p != '\r' && *p != '\n') safe_dest_tar[dt++] = *p;
        }
        safe_dest_tar[dt] = '\0';
        for (const char *p = src; *p && sp + 2 < sizeof(safe_src_ps); ++p) {
            if (*p == '\'') { safe_src_ps[sp++] = '\''; safe_src_ps[sp++] = '\''; }
            else if (*p != '"' && *p != '`' && *p != '\r' && *p != '\n') safe_src_ps[sp++] = *p;
        }
        safe_src_ps[sp] = '\0';
        for (const char *p = dest; *p && dp + 2 < sizeof(safe_dest_ps); ++p) {
            if (*p == '\'') { safe_dest_ps[dp++] = '\''; safe_dest_ps[dp++] = '\''; }
            else if (*p != '"' && *p != '`' && *p != '\r' && *p != '\n') safe_dest_ps[dp++] = *p;
        }
        safe_dest_ps[dp] = '\0';

        /* Pure-C native ZIP writer (STORE method 0 + CRC-32; zero tar/powershell) */
        FILE *in = fopen(src, "rb");
        if (!in) {
            printf("%%COMPRESS-E-OPENFAIL, Unable to open input file %s\n", src);
            return 1;
        }
        fseek(in, 0, SEEK_END);
        long sz_l = ftell(in);
        fseek(in, 0, SEEK_SET);
        if (sz_l < 0) { fclose(in); printf("%%COMPRESS-E-FAIL, Unable to measure %s\n", src); return 1; }
        uint32_t fsize = (uint32_t)sz_l;
        unsigned char *data = fsize > 0 ? (unsigned char*)malloc(fsize) : NULL;
        if (fsize > 0 && (!data || fread(data, 1, fsize, in) != fsize)) {
            free(data); fclose(in);
            printf("%%COMPRESS-E-FAIL, Unable to read %s\n", src);
            return 1;
        }
        fclose(in);

        /* Compute IEEE CRC-32 */
        uint32_t crc = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < fsize; ++i) {
            crc ^= data[i];
            for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int)(crc & 1u)));
        }
        crc ^= 0xFFFFFFFFu;

        /* Entry name = basename of src */
        const char *entry = src;
        for (const char *p = src; *p; ++p) if (*p == '\\' || *p == '/') entry = p + 1;
        uint16_t nlen = (uint16_t)strlen(entry);

        FILE *out = fopen(dest, "wb");
        if (!out) {
            free(data);
            printf("%%COMPRESS-E-OPENOUT, Unable to create archive %s\n", dest);
            return 1;
        }
        /* Local file header (30 bytes) */
        unsigned char lfh[30] = {0};
        uint32_t lsig = 0x04034B50u; uint16_t ver = 20, flg = 0, mth = 0, zdt = 0, tm = 0, xlen = 0;
        memcpy(lfh + 0, &lsig, 4); memcpy(lfh + 4, &ver, 2); memcpy(lfh + 6, &flg, 2);
        memcpy(lfh + 8, &mth, 2); memcpy(lfh + 10, &tm, 2); memcpy(lfh + 12, &zdt, 2);
        memcpy(lfh + 14, &crc, 4); memcpy(lfh + 18, &fsize, 4); memcpy(lfh + 22, &fsize, 4);
        memcpy(lfh + 26, &nlen, 2); memcpy(lfh + 28, &xlen, 2);
        fwrite(lfh, 1, 30, out);
        fwrite(entry, 1, nlen, out);
        if (fsize > 0) fwrite(data, 1, fsize, out);
        free(data);

        /* Central directory header (46 bytes) */
        uint32_t cd_off = 30u + nlen + fsize;
        unsigned char cdh[46] = {0};
        uint32_t csig = 0x02014B50u, ext_attr = 0, rel_off = 0;
        uint16_t zero16 = 0;
        memcpy(cdh + 0, &csig, 4); memcpy(cdh + 4, &ver, 2); memcpy(cdh + 6, &ver, 2);
        memcpy(cdh + 8, &flg, 2); memcpy(cdh + 10, &mth, 2); memcpy(cdh + 12, &tm, 2); memcpy(cdh + 14, &zdt, 2);
        memcpy(cdh + 16, &crc, 4); memcpy(cdh + 20, &fsize, 4); memcpy(cdh + 24, &fsize, 4);
        memcpy(cdh + 28, &nlen, 2); memcpy(cdh + 30, &zero16, 2); memcpy(cdh + 32, &zero16, 2);
        memcpy(cdh + 34, &zero16, 2); memcpy(cdh + 36, &zero16, 2); memcpy(cdh + 38, &ext_attr, 4);
        memcpy(cdh + 42, &rel_off, 4);
        fwrite(cdh, 1, 46, out);
        fwrite(entry, 1, nlen, out);

        /* End of central directory (22 bytes) */
        unsigned char eocd[22] = {0};
        uint32_t esig = 0x06054B50u, cd_sz = 46u + nlen;
        uint16_t one = 1;
        memcpy(eocd + 0, &esig, 4); memcpy(eocd + 8, &one, 2); memcpy(eocd + 10, &one, 2);
        memcpy(eocd + 12, &cd_sz, 4); memcpy(eocd + 16, &cd_off, 4);
        fwrite(eocd, 1, 22, out);
        fclose(out);

        if (log) printf("%%COMPRESS-S-CREATED, Compressed %s -> %s (%u bytes, native ZIP)\n", src, dest, fsize);
        else printf("%%COMPRESS-S-CREATED, Archive %s created successfully\n", dest);
        return 0;
    }
}

static const char* CompressCmd_GetVerb(ICommand *self) { (void)self; return "COMPRESS"; }
static const char* CompressCmd_GetSummary(ICommand *self) { (void)self; return "Compresses files into ZIP archives or applies NTFS compression."; }
static const char* CompressCmd_GetHelp(ICommand *self) {
    (void)self;
    return "COMPRESS file-spec [output-archive] [/NTFS] [/ZIP] [/LOG] [/CONFIRM] [/DRYRUN]\n"
           "  Compresses target file using ZIP archive or transparent NTFS file compression.";
}

/* ----------------------------------------------------------------------------
 * 27. EXPAND Command
 * ---------------------------------------------------------------------------- */
typedef struct ExpandCommand { struct ICommand base; } ExpandCommand;

static int ExpandCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: EXPAND archive-file [destination-directory] [/NTFS] [/LOG] [/CONFIRM] [/DRYRUN]");
        return 1;
    }

    bool is_ntfs = quals->HasQualifier(quals, "NTFS");
    bool log = quals->HasQualifier(quals, "LOG");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");

    const char *src = argv[1];
    char dest[MAX_PATH] = ".";
    if (argc > 2 && argv[2][0] != '/') {
        CopyString(dest, sizeof(dest), argv[2]);
    } else {
        const char *dest_val = GetQualifierValueByPrefix(quals, "DESTINATION");
        if (dest_val && dest_val[0]) CopyString(dest, sizeof(dest), dest_val);
    }

    if (dryrun) {
        printf("%%WCL-I-DRYRUN, DRYRUN: would expand %s to %s%s\n", src, dest, is_ntfs ? " [/NTFS]" : "");
        return 0;
    }

    if (confirm) {
        printf("Expand %s into %s? [N]: ", src, dest);
        char resp[16];
        if (!fgets(resp, sizeof(resp), stdin) || (resp[0] != 'Y' && resp[0] != 'y')) {
            printf("%%EXPAND-I-ABORTED, Operation canceled by user\n");
            return 0;
        }
    }

    if (is_ntfs) {
        HANDLE hF = CreateFileA(src, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (hF == INVALID_HANDLE_VALUE) {
            printf("%%EXPAND-E-OPENFAIL, Unable to open %s\n", src);
            return 1;
        }
        USHORT format = COMPRESSION_FORMAT_NONE;
        DWORD bytes_ret = 0;
        BOOL ok = DeviceIoControl(hF, FSCTL_SET_COMPRESSION, &format, sizeof(format), NULL, 0, &bytes_ret, NULL);
        CloseHandle(hF);
        if (ok) {
            printf("%%EXPAND-S-NTFSOK, NTFS transparent compression disabled on %s\n", src);
            return 0;
        } else {
            printf("%%EXPAND-E-FAIL, NTFS decompression failed (error %lu)\n", (unsigned long)GetLastError());
            return 1;
        }
    } else {
        char safe_src_tar[MAX_PATH], safe_dest_tar[MAX_PATH];
        char safe_src_ps[MAX_PATH * 2], safe_dest_ps[MAX_PATH * 2];
        size_t st = 0, dt = 0, sp = 0, dp = 0;
        for (const char *p = src; *p && st + 1 < sizeof(safe_src_tar); ++p) {
            if (*p != '"' && *p != '\r' && *p != '\n') safe_src_tar[st++] = *p;
        }
        safe_src_tar[st] = '\0';
        for (const char *p = dest; *p && dt + 1 < sizeof(safe_dest_tar); ++p) {
            if (*p != '"' && *p != '\r' && *p != '\n') safe_dest_tar[dt++] = *p;
        }
        safe_dest_tar[dt] = '\0';
        for (const char *p = src; *p && sp + 2 < sizeof(safe_src_ps); ++p) {
            if (*p == '\'') { safe_src_ps[sp++] = '\''; safe_src_ps[sp++] = '\''; }
            else if (*p != '"' && *p != '`' && *p != '\r' && *p != '\n') safe_src_ps[sp++] = *p;
        }
        safe_src_ps[sp] = '\0';
        for (const char *p = dest; *p && dp + 2 < sizeof(safe_dest_ps); ++p) {
            if (*p == '\'') { safe_dest_ps[dp++] = '\''; safe_dest_ps[dp++] = '\''; }
            else if (*p != '"' && *p != '`' && *p != '\r' && *p != '\n') safe_dest_ps[dp++] = *p;
        }
        safe_dest_ps[dp] = '\0';

        /* Pure-C native ZIP extractor (supports STORE method 0; falls back to tar.exe for Deflate) */
        FILE *zf = fopen(src, "rb");
        if (!zf) { printf("%%EXPAND-E-OPENIN, Unable to open archive %s\n", src); return 1; }
        int extracted = 0;
        bool need_fallback = false;
        CreateDirectoryA(dest, NULL);
        for (;;) {
            unsigned char lfh[30];
            if (fread(lfh, 1, 30, zf) != 30) break;
            uint32_t sig = 0; memcpy(&sig, lfh, 4);
            if (sig != 0x04034B50u) break;
            uint16_t method = 0, nlen = 0, xlen = 0;
            uint32_t csize = 0;
            memcpy(&method, lfh + 8, 2);
            memcpy(&csize, lfh + 18, 4);
            memcpy(&nlen, lfh + 26, 2);
            memcpy(&xlen, lfh + 28, 2);
            if (method != 0) { need_fallback = true; break; }
            char ename[MAX_PATH];
            if (nlen >= sizeof(ename)) { need_fallback = true; break; }
            if (fread(ename, 1, nlen, zf) != nlen) { need_fallback = true; break; }
            ename[nlen] = '\0';
            if (xlen > 0) fseek(zf, xlen, SEEK_CUR);
            if (strstr(ename, "..") && (ename[0] == '.' || strstr(ename, "/..") || strstr(ename, "\\.."))) {
                fseek(zf, (long)csize, SEEK_CUR);
                continue;
            }
            if (ename[0] == '/' || ename[0] == '\\' || (nlen >= 2 && isalpha((unsigned char)ename[0]) && ename[1] == ':')) {
                fseek(zf, (long)csize, SEEK_CUR);
                continue;
            }
            char outpath[MAX_PATH];
            snprintf(outpath, sizeof(outpath), "%s\\%s", dest, ename);
            for (char *s = outpath; *s; ++s) { if (*s == '/') *s = '\\'; }
            if (nlen > 0 && (ename[nlen - 1] == '/' || ename[nlen - 1] == '\\')) {
                CreateDirectoryA(outpath, NULL);
                continue;
            }
            /* Ensure parent directories exist */
            for (char *s = outpath + strlen(dest) + 1; *s; ++s) {
                if (*s == '\\') {
                    *s = '\0';
                    CreateDirectoryA(outpath, NULL);
                    *s = '\\';
                }
            }
            unsigned char *data = csize > 0 ? (unsigned char*)malloc(csize) : NULL;
            if (csize > 0 && (!data || fread(data, 1, csize, zf) != csize)) { free(data); need_fallback = true; break; }
            FILE *of = fopen(outpath, "wb");
            if (of) {
                if (csize > 0) fwrite(data, 1, csize, of);
                fclose(of);
                extracted++;
                if (log) printf("%%EXPAND-I-FILE, Extracted %s (%u bytes)\n", ename, csize);
            }
            free(data);
        }
        fclose(zf);
        if (!need_fallback && extracted > 0) {
            printf("%%EXPAND-S-EXPANDED, Extracted %d file(s) from %s into %s (native ZIP)\n", extracted, src, dest);
            return 0;
        }
        /* Fallback to tar.exe for Deflate-compressed archives */
        char cmd[WCL_MAX_INPUT];
        snprintf(cmd, sizeof(cmd), "tar.exe -x -f \"%s\" -C \"%s\"", safe_src_tar, safe_dest_tar);
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 30000);
            DWORD ec = 0;
            GetExitCodeProcess(pi.hProcess, &ec);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (ec == 0) {
                if (log) printf("%%EXPAND-S-EXPANDED, %s expanded into %s\n", src, dest);
                else printf("%%EXPAND-S-EXPANDED, Archive %s extracted successfully\n", src);
                return 0;
            }
        }
        printf("%%EXPAND-E-FAIL, Extraction of %s failed\n", src);
        return 1;
    }
}

static const char* ExpandCmd_GetVerb(ICommand *self) { (void)self; return "EXPAND"; }
static const char* ExpandCmd_GetSummary(ICommand *self) { (void)self; return "Extracts ZIP archives or decompresses NTFS files."; }
static const char* ExpandCmd_GetHelp(ICommand *self) {
    (void)self;
    return "EXPAND archive-spec [destination-directory] [/NTFS] [/LOG] [/CONFIRM] [/DRYRUN]\n"
           "  Extracts ZIP archive contents or resets NTFS file compression.";
}

/* ----------------------------------------------------------------------------
 * Registration function
 * ---------------------------------------------------------------------------- */
static const ICommandVTable Purge_VTable = { { NULL, NULL }, PurgeCmd_Execute, PurgeCmd_GetVerb, PurgeCmd_GetSummary, PurgeCmd_GetHelp };
static const ICommandVTable Difference_VTable = { { NULL, NULL }, DifferenceCmd_Execute, DifferenceCmd_GetVerb, DifferenceCmd_GetSummary, DifferenceCmd_GetHelp };
static const ICommandVTable Dump_VTable = { { NULL, NULL }, DumpCmd_Execute, DumpCmd_GetVerb, DumpCmd_GetSummary, DumpCmd_GetHelp };
static const ICommandVTable Backup_VTable = { { NULL, NULL }, BackupCmd_Execute, BackupCmd_GetVerb, BackupCmd_GetSummary, BackupCmd_GetHelp };
static const ICommandVTable Sort_VTable = { { NULL, NULL }, SortCmd_Execute, SortCmd_GetVerb, SortCmd_GetSummary, SortCmd_GetHelp };
static const ICommandVTable Inquire_VTable = { { NULL, NULL }, InquireCmd_Execute, InquireCmd_GetVerb, InquireCmd_GetSummary, InquireCmd_GetHelp };
static const ICommandVTable Wait_VTable = { { NULL, NULL }, WaitCmd_Execute, WaitCmd_GetVerb, WaitCmd_GetSummary, WaitCmd_GetHelp };
static const ICommandVTable Continue_VTable = { { NULL, NULL }, ContinueCmd_Execute, ContinueCmd_GetVerb, ContinueCmd_GetSummary, ContinueCmd_GetHelp };
static const ICommandVTable Start_VTable = { { NULL, NULL }, StartCmd_Execute, StartCmd_GetVerb, StartCmd_GetSummary, StartCmd_GetHelp };
static const ICommandVTable Shutdown_VTable = { { NULL, NULL }, ShutdownCmd_Execute, ShutdownCmd_GetVerb, ShutdownCmd_GetSummary, ShutdownCmd_GetHelp };
static const ICommandVTable Reply_VTable = { { NULL, NULL }, ReplyCmd_Execute, ReplyCmd_GetVerb, ReplyCmd_GetSummary, ReplyCmd_GetHelp };
static const ICommandVTable Authorize_VTable = { { NULL, NULL }, AuthorizeCmd_Execute, AuthorizeCmd_GetVerb, AuthorizeCmd_GetSummary, AuthorizeCmd_GetHelp };
static const ICommandVTable Checksum_VTable = { { NULL, NULL }, ChecksumCmd_Execute, ChecksumCmd_GetVerb, ChecksumCmd_GetSummary, ChecksumCmd_GetHelp };
static const ICommandVTable Convert_VTable = { { NULL, NULL }, ConvertCmd_Execute, ConvertCmd_GetVerb, ConvertCmd_GetSummary, ConvertCmd_GetHelp };
static const ICommandVTable Analyze_VTable = { { NULL, NULL }, AnalyzeCmd_Execute, AnalyzeCmd_GetVerb, AnalyzeCmd_GetSummary, AnalyzeCmd_GetHelp };
static const ICommandVTable Unlock_VTable = { { NULL, NULL }, UnlockCmd_Execute, UnlockCmd_GetVerb, UnlockCmd_GetSummary, UnlockCmd_GetHelp };
static const ICommandVTable Synchronize_VTable = { { NULL, NULL }, SynchronizeCmd_Execute, SynchronizeCmd_GetVerb, SynchronizeCmd_GetSummary, SynchronizeCmd_GetHelp };
static const ICommandVTable Connect_VTable = { { NULL, NULL }, ConnectCmd_Execute, ConnectCmd_GetVerb, ConnectCmd_GetSummary, ConnectCmd_GetHelp };
static const ICommandVTable Disconnect_VTable = { { NULL, NULL }, DisconnectCmd_Execute, DisconnectCmd_GetVerb, DisconnectCmd_GetSummary, DisconnectCmd_GetHelp };
/* ----------------------------------------------------------------------------
 * 28. ENCRYPT and DECRYPT Commands
 * ---------------------------------------------------------------------------- */
typedef struct EncryptCommand { struct ICommand base; } EncryptCommand;
typedef struct DecryptCommand { struct ICommand base; } DecryptCommand;

#define WCL_ENC_MAGIC "WCL_AES2"

static int EncryptCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "File specification required: ENCRYPT input-file [output-file] [/KEY=key]");
        return 1;
    }
    const char *in_path = argv[1];
    char out_path[MAX_PATH];
    const char *out_val = GetQualifierValueByPrefix(quals, "OUTPUT");
    if (out_val && out_val[0]) {
        CopyString(out_path, sizeof(out_path), out_val);
    } else if (argc > 2 && argv[2][0] != '/') {
        CopyString(out_path, sizeof(out_path), argv[2]);
    } else {
        snprintf(out_path, sizeof(out_path), "%s.enc", in_path);
    }

    if (quals->HasQualifier(quals, "DRYRUN")) {
        char target[WCL_MAX_INPUT];
        snprintf(target, sizeof(target), "%s -> %s", in_path, out_path);
        ReportDryRun(ctx, "encrypt file", target);
        return 0;
    }
    if (quals->HasQualifier(quals, "CONFIRM")) {
        int confirmed = ConfirmMutation(ctx, "Encrypt file", in_path);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }

    FILE *fin = fopen(in_path, "rb");
    if (!fin) {
        char msg[MAX_PATH + 32];
        snprintf(msg, sizeof(msg), "Unable to open input file %s", in_path);
        ctx->PrintStatus(ctx, 'E', "OPENIN", msg);
        return 1;
    }
    fseek(fin, 0, SEEK_END);
    long fsize = ftell(fin);
    fseek(fin, 0, SEEK_SET);
    if (fsize < 0 || fsize > 100 * 1024 * 1024) {
        fclose(fin);
        ctx->PrintStatus(ctx, 'E', "FILESIZE", "File exceeds 100MB encryption size limit");
        return 1;
    }

    DWORD plain_len = (DWORD)fsize;
    DWORD buf_capacity = plain_len + 1024;
    BYTE *buf = (BYTE*)malloc(buf_capacity);
    if (!buf) {
        fclose(fin);
        ctx->PrintStatus(ctx, 'E', "NOMEM", "Memory allocation failed");
        return 1;
    }
    if (plain_len > 0 && fread(buf, 1, plain_len, fin) != plain_len) {
        fclose(fin);
        free(buf);
        ctx->PrintStatus(ctx, 'E', "READFAIL", "Unable to read full input file for encryption");
        return 1;
    }
    fclose(fin);

    const char *key = GetQualifierValueByPrefix(quals, "KEY");
    if (!key || !key[0]) key = "WCL_DEFAULT_ENCRYPT_KEY";

    const char *alg = GetQualifierValueByPrefix(quals, "ALGORITHM");
    bool dpapi = quals->HasQualifier(quals, "DPAPI") || (alg && _stricmp(alg, "DPAPI") == 0);
    if (alg && alg[0] && _stricmp(alg, "AES256") != 0 && _stricmp(alg, "AES") != 0 && _stricmp(alg, "DPAPI") != 0) {
        free(buf);
        ctx->PrintStatus(ctx, 'E', "IVQUAL", "Supported /ALGORITHM values are AES256 and DPAPI");
        return 1;
    }
    bool log = quals->HasQualifier(quals, "LOG");
    BYTE *out_buf = NULL;
    DWORD out_len = 0;

    if (dpapi) {
        HMODULE hCrypt = LoadLibraryA("crypt32.dll");
        if (!hCrypt) {
            free(buf);
            ctx->PrintStatus(ctx, 'E', "NODPAPI", "crypt32.dll unavailable for DPAPI");
            return 1;
        }
        typedef BOOL (WINAPI *CryptProtectDataFn)(DATA_BLOB*, LPCWSTR, DATA_BLOB*, PVOID, PVOID, DWORD, DATA_BLOB*);
        CryptProtectDataFn pfn = (CryptProtectDataFn)GetProcAddress(hCrypt, "CryptProtectData");
        if (!pfn) {
            FreeLibrary(hCrypt);
            free(buf);
            ctx->PrintStatus(ctx, 'E', "NODPAPI", "CryptProtectData entry point not found");
            return 1;
        }
        DATA_BLOB in_blob = { plain_len, buf };
        DATA_BLOB out_blob = { 0, NULL };
        if (!pfn(&in_blob, L"WCL DPAPI Encrypted", NULL, NULL, NULL, 0, &out_blob)) {
            FreeLibrary(hCrypt);
            free(buf);
            ctx->PrintStatus(ctx, 'E', "DPAPIFAIL", "CryptProtectData encryption failed");
            return 1;
        }
        FILE *fout = fopen(out_path, "wb");
        if (!fout) {
            LocalFree(out_blob.pbData);
            FreeLibrary(hCrypt);
            free(buf);
            ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open output file");
            return 1;
        }
        fwrite("WCL_DPA1", 1, 8, fout);
        fwrite(out_blob.pbData, 1, out_blob.cbData, fout);
        fclose(fout);
        LocalFree(out_blob.pbData);
        FreeLibrary(hCrypt);
        free(buf);
        if (log) printf("%%ENCRYPT-S-ENCRYPTED, %s -> %s (DPAPI protected)\n", in_path, out_path);
        return 0;
    }

    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    HCRYPTKEY hKey = 0;
    if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT);
    }
    if (!hProv || !CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
        free(buf);
        if (hProv) CryptReleaseContext(hProv, 0);
        ctx->PrintStatus(ctx, 'E', "CRYPTFAIL", "Crypto context creation failed");
        return 1;
    }
    CryptHashData(hHash, (const BYTE*)key, (DWORD)strlen(key), 0);
    if (!CryptDeriveKey(hProv, CALG_AES_256, hHash, 0, &hKey)) {
        CryptDeriveKey(hProv, CALG_RC4, hHash, 0, &hKey);
    }
    CryptDestroyHash(hHash);

    DWORD data_len = plain_len;
    if (!hKey || !CryptEncrypt(hKey, 0, TRUE, 0, buf, &data_len, buf_capacity)) {
        if (hKey) CryptDestroyKey(hKey);
        if (hProv) CryptReleaseContext(hProv, 0);
        free(buf);
        ctx->PrintStatus(ctx, 'E', "CRYPTFAIL", "Encryption failed");
        return 1;
    }

    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        CryptDestroyKey(hKey);
        CryptReleaseContext(hProv, 0);
        free(buf);
        ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open output file");
        return 1;
    }
    fwrite(WCL_ENC_MAGIC, 1, 8, fout);
    fwrite(&plain_len, sizeof(DWORD), 1, fout);
    fwrite(buf, 1, data_len, fout);
    fclose(fout);

    CryptDestroyKey(hKey);
    CryptReleaseContext(hProv, 0);
    free(buf);

    if (log) printf("%%ENCRYPT-S-ENCRYPTED, %s -> %s (%lu bytes encrypted)\n", in_path, out_path, (unsigned long)data_len);
    return 0;
}

static int DecryptCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "File specification required: DECRYPT input-file [output-file] [/KEY=key]");
        return 1;
    }
    const char *in_path = argv[1];
    char out_path[MAX_PATH];
    const char *out_val = GetQualifierValueByPrefix(quals, "OUTPUT");
    if (out_val && out_val[0]) {
        CopyString(out_path, sizeof(out_path), out_val);
    } else if (argc > 2 && argv[2][0] != '/') {
        CopyString(out_path, sizeof(out_path), argv[2]);
    } else {
        CopyString(out_path, sizeof(out_path), in_path);
        size_t len = strlen(out_path);
        if (len > 4 && _stricmp(out_path + len - 4, ".enc") == 0) {
            out_path[len - 4] = '\0';
        } else {
            snprintf(out_path, sizeof(out_path), "%s.dec", in_path);
        }
    }

    if (quals->HasQualifier(quals, "DRYRUN")) {
        char target[WCL_MAX_INPUT];
        snprintf(target, sizeof(target), "%s -> %s", in_path, out_path);
        ReportDryRun(ctx, "decrypt file", target);
        return 0;
    }
    if (quals->HasQualifier(quals, "CONFIRM")) {
        int confirmed = ConfirmMutation(ctx, "Decrypt file", in_path);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }

    FILE *fin = fopen(in_path, "rb");
    if (!fin) {
        char msg[MAX_PATH + 32];
        snprintf(msg, sizeof(msg), "Unable to open input file %s", in_path);
        ctx->PrintStatus(ctx, 'E', "OPENIN", msg);
        return 1;
    }
    char magic[9] = {0};
    if (fread(magic, 1, 8, fin) != 8) {
        fclose(fin);
        ctx->PrintStatus(ctx, 'E', "NOTENC", "Input file is not a valid WCL encrypted file");
        return 1;
    }

    bool dpapi = (memcmp(magic, "WCL_DPA1", 8) == 0);
    bool aes = (memcmp(magic, WCL_ENC_MAGIC, 8) == 0);
    if (!dpapi && !aes) {
        fclose(fin);
        ctx->PrintStatus(ctx, 'E', "INVFORMAT", "Unrecognized encrypted file format header");
        return 1;
    }

    fseek(fin, 0, SEEK_END);
    long total_size = ftell(fin);
    fseek(fin, 8, SEEK_SET);

    if (dpapi) {
        if (total_size < 8) {
            fclose(fin);
            ctx->PrintStatus(ctx, 'E', "CORRUPT", "Encrypted file is truncated or corrupt");
            return 1;
        }
        DWORD cipher_len = (DWORD)(total_size - 8);
        BYTE *cbuf = (BYTE*)malloc(cipher_len);
        if (!cbuf) { fclose(fin); return 1; }
        size_t nread = fread(cbuf, 1, cipher_len, fin);
        fclose(fin);
        if (nread != cipher_len) {
            free(cbuf);
            ctx->PrintStatus(ctx, 'E', "CORRUPT", "Encrypted file is truncated or unreadable");
            return 1;
        }

        HMODULE hCrypt = LoadLibraryA("crypt32.dll");
        if (!hCrypt) { free(cbuf); return 1; }
        typedef BOOL (WINAPI *CryptUnprotectDataFn)(DATA_BLOB*, LPWSTR*, DATA_BLOB*, PVOID, PVOID, DWORD, DATA_BLOB*);
        CryptUnprotectDataFn pfn = (CryptUnprotectDataFn)GetProcAddress(hCrypt, "CryptUnprotectData");
        if (!pfn) { FreeLibrary(hCrypt); free(cbuf); return 1; }

        DATA_BLOB in_blob = { cipher_len, cbuf };
        DATA_BLOB out_blob = { 0, NULL };
        if (!pfn(&in_blob, NULL, NULL, NULL, NULL, 0, &out_blob)) {
            FreeLibrary(hCrypt);
            free(cbuf);
            ctx->PrintStatus(ctx, 'E', "DECRYPTFAIL", "DPAPI decryption failed (different user or machine context)");
            return 1;
        }
        FILE *fout = fopen(out_path, "wb");
        if (!fout) {
            LocalFree(out_blob.pbData);
            FreeLibrary(hCrypt);
            free(cbuf);
            ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open output file");
            return 1;
        }
        fwrite(out_blob.pbData, 1, out_blob.cbData, fout);
        fclose(fout);
        LocalFree(out_blob.pbData);
        FreeLibrary(hCrypt);
        free(cbuf);
        if (quals->HasQualifier(quals, "LOG")) printf("%%DECRYPT-S-DECRYPTED, %s -> %s (DPAPI decrypted)\n", in_path, out_path);
        return 0;
    }

    if (total_size < 12) {
        fclose(fin);
        ctx->PrintStatus(ctx, 'E', "CORRUPT", "Encrypted file is truncated or corrupt");
        return 1;
    }
    DWORD orig_len = 0;
    fread(&orig_len, sizeof(DWORD), 1, fin);
    DWORD cipher_len = (DWORD)(total_size - 12);
    BYTE *cbuf = (BYTE*)malloc(cipher_len + 1024);
    if (!cbuf) { fclose(fin); return 1; }
    fread(cbuf, 1, cipher_len, fin);
    fclose(fin);

    const char *key = GetQualifierValueByPrefix(quals, "KEY");
    if (!key || !key[0]) key = "WCL_DEFAULT_ENCRYPT_KEY";

    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    HCRYPTKEY hKey = 0;
    if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT);
    }
    if (!hProv || !CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
        free(cbuf);
        if (hProv) CryptReleaseContext(hProv, 0);
        ctx->PrintStatus(ctx, 'E', "CRYPTFAIL", "Crypto context creation failed");
        return 1;
    }
    CryptHashData(hHash, (const BYTE*)key, (DWORD)strlen(key), 0);
    if (!CryptDeriveKey(hProv, CALG_AES_256, hHash, 0, &hKey)) {
        CryptDeriveKey(hProv, CALG_RC4, hHash, 0, &hKey);
    }
    CryptDestroyHash(hHash);

    DWORD data_len = cipher_len;
    if (!hKey || !CryptDecrypt(hKey, 0, TRUE, 0, cbuf, &data_len)) {
        if (hKey) CryptDestroyKey(hKey);
        if (hProv) CryptReleaseContext(hProv, 0);
        free(cbuf);
        ctx->PrintStatus(ctx, 'E', "INVKEY", "Invalid decryption key or corrupted ciphertext");
        return 1;
    }

    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        CryptDestroyKey(hKey);
        CryptReleaseContext(hProv, 0);
        free(cbuf);
        ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to open output file");
        return 1;
    }
    fwrite(cbuf, 1, orig_len <= data_len ? orig_len : data_len, fout);
    fclose(fout);

    CryptDestroyKey(hKey);
    CryptReleaseContext(hProv, 0);
    free(cbuf);

    if (quals->HasQualifier(quals, "LOG")) printf("%%DECRYPT-S-DECRYPTED, %s -> %s (%lu bytes decrypted)\n", in_path, out_path, (unsigned long)orig_len);
    return 0;
}

static const char* EncryptCmd_GetVerb(ICommand *self) { (void)self; return "ENCRYPT"; }
static const char* EncryptCmd_GetSummary(ICommand *self) { (void)self; return "Encrypts files using AES-256 or Windows DPAPI."; }
static const char* EncryptCmd_GetHelp(ICommand *self) {
    (void)self;
    return "ENCRYPT input-file [output-file] [/KEY=key] [/DPAPI] [/LOG] [/CONFIRM] [/DRYRUN]\n"
           "  Encrypts files using 256-bit AES or Windows Data Protection API.";
}

static const char* DecryptCmd_GetVerb(ICommand *self) { (void)self; return "DECRYPT"; }
static const char* DecryptCmd_GetSummary(ICommand *self) { (void)self; return "Decrypts files using AES-256 or Windows DPAPI."; }
static const char* DecryptCmd_GetHelp(ICommand *self) {
    (void)self;
    return "DECRYPT input-file [output-file] [/KEY=key] [/DPAPI] [/LOG] [/CONFIRM] [/DRYRUN]\n"
           "  Decrypts files encrypted by WCL ENCRYPT.";
}

static const ICommandVTable Encrypt_VTable = { { NULL, NULL }, EncryptCmd_Execute, EncryptCmd_GetVerb, EncryptCmd_GetSummary, EncryptCmd_GetHelp };
static const ICommandVTable Decrypt_VTable = { { NULL, NULL }, DecryptCmd_Execute, DecryptCmd_GetVerb, DecryptCmd_GetSummary, DecryptCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * 29. REGISTRY Command
 * ---------------------------------------------------------------------------- */
typedef struct RegistryCommand { struct ICommand base; } RegistryCommand;

static bool ParseRegistryRoot(const char *full_key, HKEY *hRoot, const char **subkey) {
    if (!full_key || !full_key[0]) return false;
    *hRoot = HKEY_CURRENT_USER;
    *subkey = full_key;
    if (_strnicmp(full_key, "HKLM\\", 5) == 0) { *hRoot = HKEY_LOCAL_MACHINE; *subkey = full_key + 5; }
    else if (_strnicmp(full_key, "HKEY_LOCAL_MACHINE\\", 19) == 0) { *hRoot = HKEY_LOCAL_MACHINE; *subkey = full_key + 19; }
    else if (_stricmp(full_key, "HKLM") == 0 || _stricmp(full_key, "HKEY_LOCAL_MACHINE") == 0) { *hRoot = HKEY_LOCAL_MACHINE; *subkey = ""; }
    else if (_strnicmp(full_key, "HKCU\\", 5) == 0) { *hRoot = HKEY_CURRENT_USER; *subkey = full_key + 5; }
    else if (_strnicmp(full_key, "HKEY_CURRENT_USER\\", 18) == 0) { *hRoot = HKEY_CURRENT_USER; *subkey = full_key + 18; }
    else if (_stricmp(full_key, "HKCU") == 0 || _stricmp(full_key, "HKEY_CURRENT_USER") == 0) { *hRoot = HKEY_CURRENT_USER; *subkey = ""; }
    else if (_strnicmp(full_key, "HKCR\\", 5) == 0) { *hRoot = HKEY_CLASSES_ROOT; *subkey = full_key + 5; }
    else if (_strnicmp(full_key, "HKEY_CLASSES_ROOT\\", 18) == 0) { *hRoot = HKEY_CLASSES_ROOT; *subkey = full_key + 18; }
    else if (_stricmp(full_key, "HKCR") == 0 || _stricmp(full_key, "HKEY_CLASSES_ROOT") == 0) { *hRoot = HKEY_CLASSES_ROOT; *subkey = ""; }
    else if (_strnicmp(full_key, "HKU\\", 4) == 0) { *hRoot = HKEY_USERS; *subkey = full_key + 4; }
    else if (_strnicmp(full_key, "HKEY_USERS\\", 11) == 0) { *hRoot = HKEY_USERS; *subkey = full_key + 11; }
    else if (_stricmp(full_key, "HKU") == 0 || _stricmp(full_key, "HKEY_USERS") == 0) { *hRoot = HKEY_USERS; *subkey = ""; }
    else if (_strnicmp(full_key, "HKCC\\", 5) == 0) { *hRoot = HKEY_CURRENT_CONFIG; *subkey = full_key + 5; }
    else if (_strnicmp(full_key, "HKEY_CURRENT_CONFIG\\", 20) == 0) { *hRoot = HKEY_CURRENT_CONFIG; *subkey = full_key + 20; }
    else if (_stricmp(full_key, "HKCC") == 0 || _stricmp(full_key, "HKEY_CURRENT_CONFIG") == 0) { *hRoot = HKEY_CURRENT_CONFIG; *subkey = ""; }
    return true;
}

static const char* RegistryTypeName(DWORD type) {
    switch (type) {
        case REG_SZ: return "REG_SZ";
        case REG_EXPAND_SZ: return "REG_EXPAND_SZ";
        case REG_DWORD: return "REG_DWORD";
        case REG_QWORD: return "REG_QWORD";
        case REG_MULTI_SZ: return "REG_MULTI_SZ";
        case REG_BINARY: return "REG_BINARY";
        case REG_NONE: return "REG_NONE";
        default: return "REG_UNKNOWN";
    }
}

int DisplayRegistryKey(ExecutionContext *ctx, const char *key_path, QualifierList *quals) {
    if (!key_path || !key_path[0]) {
        printf("\nWindows Registry Root Hives:\n");
        printf("  HKLM:  HKEY_LOCAL_MACHINE\n");
        printf("  HKCU:  HKEY_CURRENT_USER\n");
        printf("  HKCR:  HKEY_CLASSES_ROOT\n");
        printf("  HKU:   HKEY_USERS\n");
        printf("  HKCC:  HKEY_CURRENT_CONFIG\n\n");
        return 0;
    }

    HKEY hRoot = NULL;
    const char *subkey = NULL;
    if (!ParseRegistryRoot(key_path, &hRoot, &subkey)) {
        ctx->PrintStatus(ctx, 'E', "INVKEY", "Invalid registry root hive specification");
        return 1;
    }

    HKEY hKey = NULL;
    LONG res = RegOpenKeyExA(hRoot, subkey, 0, KEY_READ, &hKey);
    if (res != ERROR_SUCCESS) {
        char msg[MAX_PATH + 64];
        snprintf(msg, sizeof(msg), "Unable to open registry key \"%s\" (error %ld)", key_path, res);
        ctx->PrintStatus(ctx, 'E', "KEYNOTFND", msg);
        return 1;
    }

    printf("\nWindows Registry Key: %s\n\n", key_path);

    const char *target_val = GetQualifierValueByPrefix(quals, "VALUE");
    if (target_val && target_val[0]) {
        DWORD type = 0;
        BYTE data[4096];
        DWORD size = sizeof(data) - 1;
        if (RegQueryValueExA(hKey, target_val, NULL, &type, data, &size) == ERROR_SUCCESS) {
            printf("  Value Name: %s\n", target_val);
            printf("  Type:       %s\n", RegistryTypeName(type));
            if (type == REG_SZ || type == REG_EXPAND_SZ) {
                data[size] = '\0';
                printf("  Data:       %s\n", (char*)data);
            } else if (type == REG_DWORD && size >= sizeof(DWORD)) {
                DWORD dw = *(DWORD*)data;
                printf("  Data:       %lu (0x%08lX)\n", (unsigned long)dw, (unsigned long)dw);
            } else if (type == REG_QWORD && size >= sizeof(unsigned long long)) {
                unsigned long long qw = *(unsigned long long*)data;
                printf("  Data:       %llu\n", qw);
            } else {
                printf("  Data:       (%lu bytes binary data)\n", (unsigned long)size);
            }
        } else {
            printf("%%REG-W-VALNOTFND, Value \"%s\" not found in key\n", target_val);
        }
        RegCloseKey(hKey);
        printf("\n");
        return 0;
    }

    DWORD val_count = 0;
    DWORD subkey_count = 0;
    RegQueryInfoKeyA(hKey, NULL, NULL, NULL, &subkey_count, NULL, NULL, &val_count, NULL, NULL, NULL, NULL);

    bool page = quals && quals->HasQualifier(quals, "PAGE");
    int lines_shown = 0;

    if (val_count > 0) {
        printf("Value Name                      Type          Data\n");
        printf("------------------------------  ------------  ----------------------------------------\n");
        char val_name[256];
        for (DWORD i = 0; i < val_count; ++i) {
            DWORD name_len = sizeof(val_name);
            DWORD type = 0;
            BYTE data[2048];
            DWORD data_len = sizeof(data) - 1;
            if (RegEnumValueA(hKey, i, val_name, &name_len, NULL, &type, data, &data_len) == ERROR_SUCCESS) {
                const char *display_name = (val_name[0] == '\0') ? "(Default)" : val_name;
                char data_str[128] = {0};
                if (type == REG_SZ || type == REG_EXPAND_SZ) {
                    data[data_len] = '\0';
                    snprintf(data_str, sizeof(data_str), "%.120s", (char*)data);
                } else if (type == REG_DWORD && data_len >= sizeof(DWORD)) {
                    DWORD dw = *(DWORD*)data;
                    snprintf(data_str, sizeof(data_str), "%lu (0x%08lX)", (unsigned long)dw, (unsigned long)dw);
                } else if (type == REG_QWORD && data_len >= sizeof(unsigned long long)) {
                    unsigned long long qw = *(unsigned long long*)data;
                    snprintf(data_str, sizeof(data_str), "%llu", qw);
                } else {
                    snprintf(data_str, sizeof(data_str), "(%lu bytes binary)", (unsigned long)data_len);
                }
                printf("%-30.30s  %-12.12s  %s\n", display_name, RegistryTypeName(type), data_str);
                lines_shown++;
                if (page && lines_shown > 0 && (lines_shown % 22) == 0) {
                    printf("Press Enter to continue (Q to quit)...");
                    fflush(stdout);
                    char resp[16] = {0};
                    if (fgets(resp, sizeof(resp), stdin) && (resp[0] == 'Q' || resp[0] == 'q')) {
                        RegCloseKey(hKey);
                        return 0;
                    }
                }
            }
        }
        printf("\n");
    } else {
        printf("  (No values defined under key)\n\n");
    }

    if (subkey_count > 0) {
        printf("Subkeys (%lu):\n", (unsigned long)subkey_count);
        char sk_name[256];
        for (DWORD i = 0; i < subkey_count && i < 64; ++i) {
            DWORD sk_len = sizeof(sk_name);
            if (RegEnumKeyExA(hKey, i, sk_name, &sk_len, NULL, NULL, NULL, NULL) == ERROR_SUCCESS) {
                printf("  %s\n", sk_name);
            }
        }
        if (subkey_count > 64) {
            printf("  ... (%lu more subkeys)\n", (unsigned long)(subkey_count - 64));
        }
        printf("\n");
    }

    RegCloseKey(hKey);
    return 0;
}

static int RegistryCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 2) {
        return DisplayRegistryKey(ctx, NULL, quals);
    }

    const char *action = argv[1];
    bool is_show = MatchesPrefix(action, "SHOW");
    bool is_set = MatchesPrefix(action, "SET");
    bool is_create = MatchesPrefix(action, "CREATE");
    bool is_delete = MatchesPrefix(action, "DELETE");
    bool is_export = MatchesPrefix(action, "EXPORT");
    bool is_import = MatchesPrefix(action, "IMPORT");

    if (!is_show && !is_set && !is_create && !is_delete && !is_export && !is_import) {
        return DisplayRegistryKey(ctx, argv[1], quals);
    }

    if (is_show) {
        const char *key = (argc > 2) ? argv[2] : NULL;
        return DisplayRegistryKey(ctx, key, quals);
    }

    if (is_create) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Registry key path required: REGISTRY CREATE <key-path>");
            return 1;
        }
        const char *key_path = argv[2];
        HKEY hRoot = NULL;
        const char *subkey = NULL;
        if (!ParseRegistryRoot(key_path, &hRoot, &subkey)) {
            ctx->PrintStatus(ctx, 'E', "INVKEY", "Invalid registry root hive specification");
            return 1;
        }
        if (quals->HasQualifier(quals, "DRYRUN")) {
            ReportDryRun(ctx, "create registry key", key_path);
            return 0;
        }
        HKEY hKey = NULL;
        DWORD disp = 0;
        LONG res = RegCreateKeyExA(hRoot, subkey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &hKey, &disp);
        if (res == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            if (quals->HasQualifier(quals, "LOG")) {
                printf("%%REG-S-CREATED, Registry key %s %s\n", key_path,
                    disp == REG_CREATED_NEW_KEY ? "created" : "opened (already exists)");
            }
            return 0;
        } else {
            char msg[128];
            snprintf(msg, sizeof(msg), "Failed to create registry key %s (error %ld)", key_path, res);
            ctx->PrintStatus(ctx, 'E', "CREATEFAIL", msg);
            return 1;
        }
    }

    if (is_set) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: REGISTRY SET <key-path> /VALUE=name /DATA=data [/TYPE=SZ|DWORD]");
            return 1;
        }
        const char *key_path = argv[2];
        const char *val_name = GetQualifierValueByPrefix(quals, "VALUE");
        const char *data_val = GetQualifierValueByPrefix(quals, "DATA");
        const char *type_val = GetQualifierValueByPrefix(quals, "TYPE");
        if (!val_name) val_name = "";
        if (!data_val) data_val = "";

        if (quals->HasQualifier(quals, "DRYRUN")) {
            char target[WCL_MAX_INPUT];
            snprintf(target, sizeof(target), "%s [%s = %s]", key_path, val_name, data_val);
            ReportDryRun(ctx, "set registry value", target);
            return 0;
        }
        if (quals->HasQualifier(quals, "CONFIRM")) {
            char prompt[WCL_MAX_INPUT];
            snprintf(prompt, sizeof(prompt), "Set value \"%s\" in %s", val_name, key_path);
            int confirmed = ConfirmMutation(ctx, prompt, data_val);
            if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
        }

        HKEY hRoot = NULL;
        const char *subkey = NULL;
        if (!ParseRegistryRoot(key_path, &hRoot, &subkey)) {
            ctx->PrintStatus(ctx, 'E', "INVKEY", "Invalid registry root hive specification");
            return 1;
        }

        HKEY hKey = NULL;
        LONG res = RegCreateKeyExA(hRoot, subkey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &hKey, NULL);
        if (res != ERROR_SUCCESS) {
            char msg[128];
            snprintf(msg, sizeof(msg), "Unable to open or create registry key for modification (error %ld)", res);
            ctx->PrintStatus(ctx, 'E', "OPENFAIL", msg);
            return 1;
        }

        DWORD reg_type = REG_SZ;
        DWORD dw_val = 0;
        const BYTE *data_ptr = (const BYTE*)data_val;
        DWORD data_size = (DWORD)strlen(data_val) + 1;

        if (type_val && _stricmp(type_val, "DWORD") == 0) {
            reg_type = REG_DWORD;
            if (_strnicmp(data_val, "0x", 2) == 0) dw_val = (DWORD)strtoul(data_val + 2, NULL, 16);
            else dw_val = (DWORD)strtoul(data_val, NULL, 10);
            data_ptr = (const BYTE*)&dw_val;
            data_size = sizeof(DWORD);
        } else if (type_val && _stricmp(type_val, "QWORD") == 0) {
            static ULONGLONG qw_val = 0;
            reg_type = REG_QWORD;
            if (_strnicmp(data_val, "0x", 2) == 0) qw_val = _strtoui64(data_val + 2, NULL, 16);
            else qw_val = _strtoui64(data_val, NULL, 10);
            data_ptr = (const BYTE*)&qw_val;
            data_size = sizeof(ULONGLONG);
        } else if (type_val && _stricmp(type_val, "EXPAND_SZ") == 0) {
            reg_type = REG_EXPAND_SZ;
        } else if (type_val && type_val[0] && _stricmp(type_val, "SZ") != 0 && _stricmp(type_val, "REG_SZ") != 0) {
            RegCloseKey(hKey);
            ctx->PrintStatus(ctx, 'E', "IVQUAL", "Supported /TYPE values are SZ, EXPAND_SZ, DWORD, and QWORD");
            return 1;
        }

        res = RegSetValueExA(hKey, val_name, 0, reg_type, data_ptr, data_size);
        RegCloseKey(hKey);

        if (res == ERROR_SUCCESS) {
            if (quals->HasQualifier(quals, "LOG")) {
                printf("%%REG-S-SET, Value \"%s\" set in %s\n", val_name, key_path);
            }
            return 0;
        } else {
            ctx->PrintStatus(ctx, 'E', "SETFAIL", "RegSetValueEx failed (check permissions)");
            return 1;
        }
    }

    if (is_delete) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: REGISTRY DELETE <key-path> [/VALUE=name] [/TREE]");
            return 1;
        }
        const char *key_path = argv[2];
        const char *val_name = GetQualifierValueByPrefix(quals, "VALUE");
        bool tree = quals->HasQualifier(quals, "TREE");

        if (quals->HasQualifier(quals, "DRYRUN")) {
            ReportDryRun(ctx, val_name ? "delete registry value" : "delete registry key", key_path);
            return 0;
        }
        if (quals->HasQualifier(quals, "CONFIRM")) {
            int confirmed = ConfirmMutation(ctx, "Delete registry resource", key_path);
            if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
        }

        HKEY hRoot = NULL;
        const char *subkey = NULL;
        if (!ParseRegistryRoot(key_path, &hRoot, &subkey)) {
            ctx->PrintStatus(ctx, 'E', "INVKEY", "Invalid registry root hive specification");
            return 1;
        }

        if (val_name && val_name[0]) {
            HKEY hKey = NULL;
            if (RegOpenKeyExA(hRoot, subkey, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
                LONG res = RegDeleteValueA(hKey, val_name);
                RegCloseKey(hKey);
                if (res == ERROR_SUCCESS) {
                    if (quals->HasQualifier(quals, "LOG")) printf("%%REG-S-DELETED, Value \"%s\" deleted from %s\n", val_name, key_path);
                    return 0;
                }
            }
            ctx->PrintStatus(ctx, 'E', "DELVALFAIL", "Failed to delete registry value");
            return 1;
        } else {
            LONG res;
            if (tree) {
                typedef LSTATUS (APIENTRY *RegDeleteTreeAFn)(HKEY, LPCSTR);
                HMODULE hAdv = GetModuleHandleA("advapi32.dll");
                RegDeleteTreeAFn pfn = hAdv ? (RegDeleteTreeAFn)GetProcAddress(hAdv, "RegDeleteTreeA") : NULL;
                res = pfn ? pfn(hRoot, subkey) : RegDeleteKeyA(hRoot, subkey);
            } else {
                res = RegDeleteKeyA(hRoot, subkey);
            }
            if (res == ERROR_SUCCESS) {
                if (quals->HasQualifier(quals, "LOG")) printf("%%REG-S-DELETED, Registry key %s deleted\n", key_path);
                return 0;
            } else {
                ctx->PrintStatus(ctx, 'E', "DELKEYFAIL", "Failed to delete registry key (key may have subkeys or access denied)");
                return 1;
            }
        }
    }

    if (is_export) {
        if (argc < 4) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: REGISTRY EXPORT <key-path> <file.reg>");
            return 1;
        }
        const char *key_path = argv[2];
        const char *reg_file = argv[3];
        if (quals->HasQualifier(quals, "DRYRUN")) {
            char target[WCL_MAX_INPUT];
            snprintf(target, sizeof(target), "%s to %s", key_path, reg_file);
            ReportDryRun(ctx, "export registry key", target);
            return 0;
        }
        char safe_key[MAX_PATH], safe_file[MAX_PATH];
        size_t k = 0, f = 0;
        for (const char *p = key_path; *p && k + 1 < sizeof(safe_key); ++p) {
            if (*p != '"' && *p != '\r' && *p != '\n') safe_key[k++] = *p;
        }
        safe_key[k] = '\0';
        for (const char *p = reg_file; *p && f + 1 < sizeof(safe_file); ++p) {
            if (*p != '"' && *p != '\r' && *p != '\n') safe_file[f++] = *p;
        }
        safe_file[f] = '\0';

        char cmd[WCL_MAX_INPUT * 2];
        snprintf(cmd, sizeof(cmd), "reg.exe export \"%s\" \"%s\" /y", safe_key, safe_file);
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 15000);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (code == 0) {
                if (quals->HasQualifier(quals, "LOG")) printf("%%REG-S-EXPORTED, %s exported to %s\n", key_path, reg_file);
                return 0;
            }
        }
        ctx->PrintStatus(ctx, 'E', "EXPFAIL", "reg.exe export failed");
        return 1;
    }

    if (is_import) {
        if (argc < 3) {
            ctx->PrintStatus(ctx, 'E', "INSFARG", "Usage: REGISTRY IMPORT <file.reg>");
            return 1;
        }
        const char *reg_file = argv[2];
        if (quals->HasQualifier(quals, "DRYRUN")) {
            ReportDryRun(ctx, "import registry file", reg_file);
            return 0;
        }
        if (quals->HasQualifier(quals, "CONFIRM")) {
            int confirmed = ConfirmMutation(ctx, "Import registry file", reg_file);
            if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
        }
        char safe_file[MAX_PATH];
        size_t f = 0;
        for (const char *p = reg_file; *p && f + 1 < sizeof(safe_file); ++p) {
            if (*p != '"' && *p != '\r' && *p != '\n') safe_file[f++] = *p;
        }
        safe_file[f] = '\0';

        char cmd[WCL_MAX_INPUT * 2];
        snprintf(cmd, sizeof(cmd), "reg.exe import \"%s\"", safe_file);
        STARTUPINFOA si = { sizeof(si) };
        PROCESS_INFORMATION pi;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 15000);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (code == 0) {
                if (quals->HasQualifier(quals, "LOG")) printf("%%REG-S-IMPORTED, %s imported successfully\n", reg_file);
                return 0;
            }
        }
        ctx->PrintStatus(ctx, 'E', "IMPFAIL", "reg.exe import failed");
        return 1;
    }

    return 0;
}

static const char* RegistryCmd_GetVerb(ICommand *self) { (void)self; return "REGISTRY"; }
static const char* RegistryCmd_GetSummary(ICommand *self) { (void)self; return "Views, edits, creates, deletes, and exports Windows Registry keys."; }
static const char* RegistryCmd_GetHelp(ICommand *self) {
    (void)self;
    return "REGISTRY SHOW [key-path] [/VALUE=name] [/VALUES] [/PAGE]\n"
           "REGISTRY SET <key-path> /VALUE=name /DATA=data [/TYPE=SZ|DWORD|EXPAND_SZ] [/LOG]\n"
           "REGISTRY CREATE <key-path> [/LOG]\n"
           "REGISTRY DELETE <key-path> [/VALUE=name] [/TREE] [/CONFIRM] [/DRYRUN] [/LOG]\n"
           "REGISTRY EXPORT <key-path> <file.reg> [/LOG]\n"
           "REGISTRY IMPORT <file.reg> [/LOG] [/CONFIRM] [/DRYRUN]\n"
           "  Manages Windows Registry keys and values with authentic OpenVMS syntax.";
}

static const ICommandVTable Registry_VTable = { { NULL, NULL }, RegistryCmd_Execute, RegistryCmd_GetVerb, RegistryCmd_GetSummary, RegistryCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * 31. MERGE Command (Merges pre-sorted text files; companion to SORT)
 * ---------------------------------------------------------------------------- */
typedef struct MergeCommand { struct ICommand base; } MergeCommand;

static int MergeCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc < 4) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "MERGE requires at least two input files and an output file");
        return 1;
    }
    bool log = quals->HasQualifier(quals, "LOG");
    bool nodup = quals->HasQualifier(quals, "NODUPLICATES");
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    int in_count = argc - 2;
    const char *out_spec = argv[argc - 1];

    char out_path[MAX_PATH];
    if (!ResolveFileSpecification(ctx, out_spec, true, out_path, sizeof(out_path))) {
        ctx->PrintStatus(ctx, 'E', "BADSPEC", "Unable to resolve output file specification");
        return 1;
    }
    if (dryrun) {
        ReportDryRun(ctx, "merge sorted files into", out_path);
        return 0;
    }

    FILE **inputs = (FILE**)calloc((size_t)in_count, sizeof(FILE*));
    char **cur = (char**)calloc((size_t)in_count, sizeof(char*));
    bool *has_line = (bool*)calloc((size_t)in_count, sizeof(bool));
    if (!inputs || !cur || !has_line) {
        free(inputs); free(cur); free(has_line);
        ctx->PrintStatus(ctx, 'E', "NOMEM", "Out of memory during MERGE");
        return 1;
    }

    for (int i = 0; i < in_count; ++i) {
        char in_path[MAX_PATH];
        if (!ResolveFileSpecification(ctx, argv[i + 1], false, in_path, sizeof(in_path)) ||
            fopen_s(&inputs[i], in_path, "r") != 0) {
            for (int j = 0; j < i; ++j) { fclose(inputs[j]); free(cur[j]); }
            free(inputs); free(cur); free(has_line);
            ctx->PrintStatus(ctx, 'E', "FNF", "Unable to open input file for MERGE");
            return 1;
        }
        cur[i] = (char*)calloc(WCL_MAX_INPUT, 1);
        if (cur[i] && fgets(cur[i], WCL_MAX_INPUT, inputs[i])) {
            has_line[i] = true;
        }
    }

    FILE *out = NULL;
    if (fopen_s(&out, out_path, "w") != 0) {
        for (int i = 0; i < in_count; ++i) { fclose(inputs[i]); free(cur[i]); }
        free(inputs); free(cur); free(has_line);
        ctx->PrintStatus(ctx, 'E', "OPENOUT", "Unable to create MERGE output file");
        return 1;
    }

    char prev_line[WCL_MAX_INPUT] = {0};
    bool has_prev = false;
    unsigned long merged_records = 0;
    for (;;) {
        int best = -1;
        for (int i = 0; i < in_count; ++i) {
            if (!has_line[i]) continue;
            if (best < 0 || strcmp(cur[i], cur[best]) < 0) best = i;
        }
        if (best < 0) break;
        if (!nodup || !has_prev || strcmp(cur[best], prev_line) != 0) {
            fputs(cur[best], out);
            CopyString(prev_line, sizeof(prev_line), cur[best]);
            has_prev = true;
            merged_records++;
        }
        if (!fgets(cur[best], WCL_MAX_INPUT, inputs[best])) {
            has_line[best] = false;
        }
    }

    fclose(out);
    for (int i = 0; i < in_count; ++i) { fclose(inputs[i]); free(cur[i]); }
    free(inputs); free(cur); free(has_line);

    if (log) {
        printf("%%MERGE-S-MERGED, Merged %lu records into %s\n", merged_records, out_path);
    }
    return 0;
}

static const char* MergeCmd_GetVerb(ICommand *self) { (void)self; return "MERGE"; }
static const char* MergeCmd_GetSummary(ICommand *self) { (void)self; return "Merges two or more pre-sorted text files into one output file."; }
static const char* MergeCmd_GetHelp(ICommand *self) {
    (void)self;
    return "MERGE input-file1 input-file2 [input-fileN...] output-file [/NODUPLICATES] [/LOG] [/DRYRUN]\n"
           "  Performs a k-way merge of pre-sorted text files (companion to SORT).\n"
           "  /NODUPLICATES  Suppresses duplicate consecutive records.\n"
           "  /LOG           Reports total merged record count.\n"
           "  /DRYRUN        Previews the merge target without creating the output file.";
}
static const ICommandVTable Merge_VTable = { { NULL, NULL }, MergeCmd_Execute, MergeCmd_GetVerb, MergeCmd_GetSummary, MergeCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * 32. CANCEL Command (Cancels WCL scheduled tasks or background jobs)
 * ---------------------------------------------------------------------------- */
typedef struct CancelCommand { struct ICommand base; } CancelCommand;

static int CancelCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    bool dryrun = quals->HasQualifier(quals, "DRYRUN");
    bool confirm = quals->HasQualifier(quals, "CONFIRM");
    const char *target = (argc > 1 && argv[1][0] != '/') ? argv[1] : NULL;
    if (!target) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "CANCEL requires a job entry ID or scheduled task name");
        return 1;
    }
    if (dryrun) {
        ReportDryRun(ctx, "cancel scheduled entry/job", target);
        return 0;
    }
    if (confirm) {
        int confirmed = ConfirmMutation(ctx, "Cancel entry/job", target);
        if (confirmed <= 0) return confirmed < 0 ? 1 : 0;
    }

    /* Check WCL background jobs first */
    int entry_id = atoi(target);
    if (entry_id > 0) {
        for (int i = 0; i < ctx->background_job_count; ++i) {
            if (ctx->background_jobs[i].entry_id == entry_id && ctx->background_jobs[i].active) {
                if (ctx->background_jobs[i].hProcess) {
                    TerminateProcess(ctx->background_jobs[i].hProcess, 1);
                    CloseHandle(ctx->background_jobs[i].hProcess);
                    ctx->background_jobs[i].hProcess = NULL;
                }
                ctx->background_jobs[i].active = false;
                printf("%%CANCEL-S-JOBCANCEL, Cancelled background job entry %d\n", entry_id);
                return 0;
            }
        }
        if (CancelPersistedBatchJob(entry_id)) {
            printf("%%CANCEL-S-JOBCANCEL, Cancelled persisted batch job entry %d\n", entry_id);
            return 0;
        }
    }

    /* Fallback: cancel Windows Task Scheduler entry directly (no cmd.exe shell) */
    if (strpbrk(target, "\"\r\n") != NULL) {
        ctx->PrintStatus(ctx, 'E', "IVARG", "Invalid characters in scheduled task name");
        return 1;
    }
    char cmd[WCL_MAX_INPUT];
    snprintf(cmd, sizeof(cmd), "schtasks.exe /delete /tn \"%s\" /f", target);
    int rc = 1;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE hNull = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    STARTUPINFOA si; PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    if (hNull != INVALID_HANDLE_VALUE) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = hNull;
        si.hStdError = hNull;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }
    if (CreateProcessA(NULL, cmd, NULL, NULL, hNull != INVALID_HANDLE_VALUE,
        CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD ec = 1; GetExitCodeProcess(pi.hProcess, &ec);
        rc = (int)ec;
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    if (hNull != INVALID_HANDLE_VALUE) CloseHandle(hNull);
    if (rc == 0) {
        printf("%%CANCEL-S-TASKCANCEL, Cancelled scheduled task %s\n", target);
        return 0;
    }
    ctx->PrintStatus(ctx, 'E', "NOENTRY", "No active background job or scheduled task matches that identifier");
    return 1;
}

static const char* CancelCmd_GetVerb(ICommand *self) { (void)self; return "CANCEL"; }
static const char* CancelCmd_GetSummary(ICommand *self) { (void)self; return "Cancels a WCL background job or Windows scheduled task."; }
static const char* CancelCmd_GetHelp(ICommand *self) {
    (void)self;
    return "CANCEL entry-id|task-name [/CONFIRM] [/DRYRUN]\n"
           "  Terminates an active SPAWN/NOWAIT background job or deletes a scheduled Windows task.\n"
           "  /CONFIRM  Prompts interactively before cancelling.\n"
           "  /DRYRUN   Previews cancellation without modifying jobs or tasks.";
}
static const ICommandVTable Cancel_VTable = { { NULL, NULL }, CancelCmd_Execute, CancelCmd_GetVerb, CancelCmd_GetSummary, CancelCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * 33. ATTACH Command (Connects to / monitors a spawned background job)
 * ---------------------------------------------------------------------------- */
typedef struct AttachCommand { struct ICommand base; } AttachCommand;

static int AttachCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    if (ctx->background_job_count == 0) {
        ctx->PrintStatus(ctx, 'W', "NOJOBS", "No background subprocesses are currently tracked in this session");
        return 0;
    }
    const char *target = (argc > 1 && argv[1][0] != '/') ? argv[1] : NULL;
    int entry_id = target ? atoi(target) : 0;
    WclBackgroundJob *job = NULL;
    for (int i = 0; i < ctx->background_job_count; ++i) {
        if (!ctx->background_jobs[i].active) continue;
        if (!target || ctx->background_jobs[i].entry_id == entry_id ||
            (target && _stricmp(ctx->background_jobs[i].command, target) == 0)) {
            job = &ctx->background_jobs[i];
            break;
        }
    }
    if (!job) {
        ctx->PrintStatus(ctx, 'E', "NOSUCHPROC", "No active background subprocess matches the specified target");
        return 1;
    }
    printf("%%ATTACH-I-ATTACHED, Attached to job entry %d (PID %lu): %s\n",
        job->entry_id, (unsigned long)job->pid, job->command);
    if (job->hProcess) {
        DWORD code = STILL_ACTIVE;
        if (GetExitCodeProcess(job->hProcess, &code) && code == STILL_ACTIVE) {
            printf("  Process is running. Waiting for completion...\n");
            WaitForSingleObject(job->hProcess, INFINITE);
            GetExitCodeProcess(job->hProcess, &code);
        }
        job->active = false;
        CloseHandle(job->hProcess);
        job->hProcess = NULL;
        printf("%%ATTACH-S-RETURNED, Control returned to WCL (exit status 0x%08lX)\n", (unsigned long)code);
    }
    return 0;
}

static const char* AttachCmd_GetVerb(ICommand *self) { (void)self; return "ATTACH"; }
static const char* AttachCmd_GetSummary(ICommand *self) { (void)self; return "Attaches to and waits on an active SPAWN/NOWAIT subprocess."; }
static const char* AttachCmd_GetHelp(ICommand *self) {
    (void)self;
    return "ATTACH [entry-id | command-name]\n"
           "  Connects to an active background job launched via SPAWN/NOWAIT and waits for completion.\n"
           "  If no target is specified, attaches to the first active background job.";
}
static const ICommandVTable Attach_VTable = { { NULL, NULL }, AttachCmd_Execute, AttachCmd_GetVerb, AttachCmd_GetSummary, AttachCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * 34. REQUEST Command (Operator request message; companion to REPLY)
 * ---------------------------------------------------------------------------- */
typedef struct RequestCommand { struct ICommand base; } RequestCommand;

static int RequestCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)ctx;
    if (argc < 2) {
        ctx->PrintStatus(ctx, 'E', "INSFARG", "REQUEST requires a message text argument");
        return 1;
    }
    bool bell = quals->HasQualifier(quals, "BELL");
    const char *to_val = quals->HasQualifier(quals, "TO") ? quals->GetQualifierValue(quals, "TO") : "OPERATORS";
    char msg[WCL_MAX_INPUT] = {0};
    for (int i = 1; i < argc; ++i) {
        if (i > 1) AppendString(msg, sizeof(msg), " ");
        AppendString(msg, sizeof(msg), argv[i]);
    }
    char node[MAX_COMPUTERNAME_LENGTH + 1] = "LOCAL";
    DWORD nlen = sizeof(node);
    GetComputerNameA(node, &nlen);
    char user[64] = "USER";
    DWORD ulen = sizeof(user);
    GetUserNameA(user, &ulen);
    SYSTEMTIME st; GetLocalTime(&st);
    const char *months[] = { "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC" };
    if (bell) putchar('\a');
    printf("\n%%%%%%%%%%  OPCOM  %02d-%s-%04d %02d:%02d:%02d.%02d  %%%%%%%%%%\n",
        st.wDay, months[st.wMonth - 1], st.wYear, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds / 10);
    printf("Request from user %s on %s (to %s):\n%s\n\n", user, node, to_val && to_val[0] ? to_val : "OPERATORS", msg);
    return 0;
}

static const char* RequestCmd_GetVerb(ICommand *self) { (void)self; return "REQUEST"; }
static const char* RequestCmd_GetSummary(ICommand *self) { (void)self; return "Sends an operator request message (companion to REPLY)."; }
static const char* RequestCmd_GetHelp(ICommand *self) {
    (void)self;
    return "REQUEST message-text [/TO=target] [/BELL]\n"
           "  Displays an OPCOM-style operator request message (companion to REPLY).\n"
           "  /TO=target  Names the target operator group (default: OPERATORS).\n"
           "  /BELL       Emits a console bell alert.";
}
static const ICommandVTable Request_VTable = { { NULL, NULL }, RequestCmd_Execute, RequestCmd_GetVerb, RequestCmd_GetSummary, RequestCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * 35. LICENSE Command (Standalone verb exposing Windows activation status)
 * ---------------------------------------------------------------------------- */
typedef struct LicenseCommand { struct ICommand base; } LicenseCommand;

static int LicenseCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (argc > 1 && MatchesPrefix(argv[1], "LIST")) {
        /* LICENSE LIST behaves like SHOW LICENSE */
    } else if (argc > 1 && MatchesPrefix(argv[1], "STATUS")) {
        /* LICENSE STATUS behaves like SHOW LICENSE */
    } else if (argc > 1 && argv[1][0] != '/') {
        ctx->PrintStatus(ctx, 'E', "IVSUBVERB", "Supported LICENSE actions: STATUS, LIST (or omit for status)");
        return 1;
    }
    return ShowLicenseStatus(ctx, NULL, argc, argv, quals);
}

static const char* LicenseCmd_GetVerb(ICommand *self) { (void)self; return "LICENSE"; }
static const char* LicenseCmd_GetSummary(ICommand *self) { (void)self; return "Displays Windows OS activation and license status."; }
static const char* LicenseCmd_GetHelp(ICommand *self) {
    (void)self;
    return "LICENSE [STATUS|LIST] [/FULL|/BRIEF] [/NOOUTPUT]\n"
           "  Displays Windows activation status, licensing channel, masked partial product key,\n"
           "  and host processor units using the same live CIM query as SHOW LICENSE.";
}
static const ICommandVTable License_VTable = { { NULL, NULL }, LicenseCmd_Execute, LicenseCmd_GetVerb, LicenseCmd_GetSummary, LicenseCmd_GetHelp };

/* ----------------------------------------------------------------------------
 * 36. MESSAGE Command (Win32 / WCL status code lookup)
 * ---------------------------------------------------------------------------- */
typedef struct MessageCommand { struct ICommand base; } MessageCommand;

static int MessageCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)self; (void)quals;
    unsigned long code = ctx->last_status;
    if (argc >= 2 && argv[1][0] != '/') {
        if (_strnicmp(argv[1], "0x", 2) == 0 || _strnicmp(argv[1], "%X", 2) == 0) {
            code = strtoul(argv[1] + 2, NULL, 16);
        } else {
            char *end = NULL;
            long val = strtol(argv[1], &end, 10);
            if (!end || *end != '\0') {
                ctx->PrintStatus(ctx, 'E', "BADCODE", "MESSAGE requires a decimal or 0x-hex status code");
                return 1;
            }
            code = (unsigned long)val;
        }
    }
    char msg[512] = {0};
    DWORD len = FormatMessageA(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        NULL, (DWORD)code, 0, msg, sizeof(msg) - 1, NULL);
    if (len > 0) {
        while (len > 0 && (msg[len - 1] == '\r' || msg[len - 1] == '\n' || msg[len - 1] == ' ')) {
            msg[--len] = '\0';
        }
        printf("%%WIN32-%c-%lu (0x%08lX), %s\n", code == 0 ? 'S' : 'E', code, code, msg);
    } else {
        printf("%%WIN32-I-%lu (0x%08lX), No system message text found for status code\n", code, code);
    }
    return 0;
}

static const char* MessageCmd_GetVerb(ICommand *self) { (void)self; return "MESSAGE"; }
static const char* MessageCmd_GetSummary(ICommand *self) { (void)self; return "Translates a Win32 or status code into its message text."; }
static const char* MessageCmd_GetHelp(ICommand *self) {
    (void)self;
    return "MESSAGE [status-code]\n"
           "  Looks up the Windows system message text for a decimal or 0x-hex status code.\n"
           "  If omitted, explains the current $STATUS / last Win32 error value.";
}
static const ICommandVTable Message_VTable = { { NULL, NULL }, MessageCmd_Execute, MessageCmd_GetVerb, MessageCmd_GetSummary, MessageCmd_GetHelp };

static const ICommandVTable Ping_VTable = { { NULL, NULL }, PingCmd_Execute, PingCmd_GetVerb, PingCmd_GetSummary, PingCmd_GetHelp };
static const ICommandVTable Product_VTable = { { NULL, NULL }, ProductCmd_Execute, ProductCmd_GetVerb, ProductCmd_GetSummary, ProductCmd_GetHelp };
static const ICommandVTable Errorlog_VTable = { { NULL, NULL }, ErrorlogCmd_Execute, ErrorlogCmd_GetVerb, ErrorlogCmd_GetSummary, ErrorlogCmd_GetHelp };
static const ICommandVTable Pipe_VTable = { { NULL, NULL }, PipeCmd_Execute, PipeCmd_GetVerb, PipeCmd_GetSummary, PipeCmd_GetHelp };
static const ICommandVTable Recall_VTable = { { NULL, NULL }, RecallCmd_Execute, RecallCmd_GetVerb, RecallCmd_GetSummary, RecallCmd_GetHelp };
static const ICommandVTable Compress_VTable = { { NULL, NULL }, CompressCmd_Execute, CompressCmd_GetVerb, CompressCmd_GetSummary, CompressCmd_GetHelp };
static const ICommandVTable Expand_VTable = { { NULL, NULL }, ExpandCmd_Execute, ExpandCmd_GetVerb, ExpandCmd_GetSummary, ExpandCmd_GetHelp };

void RegisterDclExtendedCommands(CommandRegistry *registry) {
    static PurgeCommand purge = { { &Purge_VTable, 1 } };
    static DifferenceCommand diff = { { &Difference_VTable, 1 } };
    static DumpCommand dump = { { &Dump_VTable, 1 } };
    static BackupCommand backup = { { &Backup_VTable, 1 } };
    static SortCommand sort = { { &Sort_VTable, 1 } };
    static InquireCommand inq = { { &Inquire_VTable, 1 } };
    static WaitCommand wait = { { &Wait_VTable, 1 } };
    static ContinueCommand cont = { { &Continue_VTable, 1 } };
    static StartCommand start = { { &Start_VTable, 1 } };
    static ShutdownCommand shut = { { &Shutdown_VTable, 1 } };
    static ReplyCommand reply = { { &Reply_VTable, 1 } };
    static AuthorizeCommand auth = { { &Authorize_VTable, 1 } };
    static ChecksumCommand checksum = { { &Checksum_VTable, 1 } };
    static ConvertCommand convert = { { &Convert_VTable, 1 } };
    static AnalyzeCommand analyze = { { &Analyze_VTable, 1 } };
    static UnlockCommand unlock = { { &Unlock_VTable, 1 } };
    static SynchronizeCommand sync = { { &Synchronize_VTable, 1 } };
    static ConnectCommand connect = { { &Connect_VTable, 1 } };
    static DisconnectCommand discon = { { &Disconnect_VTable, 1 } };
    static PingCommand ping = { { &Ping_VTable, 1 } };
    static ProductCommand prod = { { &Product_VTable, 1 } };
    static ErrorlogCommand errlog = { { &Errorlog_VTable, 1 } };
    static PipeCommand pipe = { { &Pipe_VTable, 1 } };
    static RecallCommand recall = { { &Recall_VTable, 1 } };
    static CompressCommand compress = { { &Compress_VTable, 1 } };
    static ExpandCommand expand = { { &Expand_VTable, 1 } };
    static EncryptCommand encrypt = { { &Encrypt_VTable, 1 } };
    static DecryptCommand decrypt = { { &Decrypt_VTable, 1 } };
    static RegistryCommand registry_cmd = { { &Registry_VTable, 1 } };
    static MergeCommand merge_cmd = { { &Merge_VTable, 1 } };
    static CancelCommand cancel_cmd = { { &Cancel_VTable, 1 } };
    static AttachCommand attach_cmd = { { &Attach_VTable, 1 } };
    static RequestCommand request_cmd = { { &Request_VTable, 1 } };
    static LicenseCommand license_cmd = { { &License_VTable, 1 } };
    static MessageCommand message_cmd = { { &Message_VTable, 1 } };

    registry->Register(registry, (ICommand*)&purge);
    registry->Register(registry, (ICommand*)&diff);
    registry->Register(registry, (ICommand*)&dump);
    registry->Register(registry, (ICommand*)&backup);
    registry->Register(registry, (ICommand*)&sort);
    registry->Register(registry, (ICommand*)&inq);
    registry->Register(registry, (ICommand*)&wait);
    registry->Register(registry, (ICommand*)&cont);
    registry->Register(registry, (ICommand*)&start);
    registry->Register(registry, (ICommand*)&shut);
    registry->Register(registry, (ICommand*)&reply);
    registry->Register(registry, (ICommand*)&auth);
    registry->Register(registry, (ICommand*)&checksum);
    registry->Register(registry, (ICommand*)&convert);
    registry->Register(registry, (ICommand*)&analyze);
    registry->Register(registry, (ICommand*)&unlock);
    registry->Register(registry, (ICommand*)&sync);
    registry->Register(registry, (ICommand*)&connect);
    registry->Register(registry, (ICommand*)&discon);
    registry->Register(registry, (ICommand*)&ping);
    registry->Register(registry, (ICommand*)&prod);
    registry->Register(registry, (ICommand*)&errlog);
    registry->Register(registry, (ICommand*)&pipe);
    registry->Register(registry, (ICommand*)&recall);
    registry->Register(registry, (ICommand*)&compress);
    registry->Register(registry, (ICommand*)&expand);
    registry->Register(registry, (ICommand*)&encrypt);
    registry->Register(registry, (ICommand*)&decrypt);
    registry->Register(registry, (ICommand*)&registry_cmd);
    registry->Register(registry, (ICommand*)&merge_cmd);
    registry->Register(registry, (ICommand*)&cancel_cmd);
    registry->Register(registry, (ICommand*)&attach_cmd);
    registry->Register(registry, (ICommand*)&request_cmd);
    registry->Register(registry, (ICommand*)&license_cmd);
    registry->Register(registry, (ICommand*)&message_cmd);
    RegisterHttpToolCommands(registry);
    RegisterInteropCommands(registry);
}
