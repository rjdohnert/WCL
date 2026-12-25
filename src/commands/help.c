#include "../include/wcl_internal.h"
#include "help.h"

typedef struct HelpCommand {
    struct ICommand base;
    CommandRegistry *registry;
} HelpCommand;

int HelpCmd_Execute(ICommand *self, ExecutionContext *ctx, int argc, char **argv, QualifierList *quals) {
    (void)quals;
    HelpCommand *hcmd = (HelpCommand*)self;

    if (argc == 1) {
        printf("\n===============================================================================\n");
        printf("                      WCL (WINDOWS COMMAND LANGUAGE) HELP                      \n");
        printf("===============================================================================\n\n");
        printf("WCL Version: %s\n\n", WCL_VERSION);
        printf("WCL is an object-oriented OpenVMS-style CLI shell tailored specifically for native\n");
        printf("Win32 administration. Commands and qualifiers can be uniquely abbreviated.\n");
        printf("Commands not built into WCL are launched via the Windows application search path.\n");
        printf("File specifications use ;N for an explicit version, ;0 or no version for the latest\n");
        printf("input version, and the next version for new output. Wildcards match all versions.\n");
        printf("Command procedures support @files, P1-P8 parameters, symbols, IF/ELSE/ENDIF,\n");
        printf("GOTO, GOSUB/RETURN, SUBROUTINE/ENDSUBROUTINE/CALL, DECK/EOD, and ON ERROR\n");
        printf("handlers. See HELP PROCEDURE.\n\n");
        printf("String & system lexical functions are available everywhere. See HELP LEXICAL.\n\n");
        printf("Available Commands:\n\n");

        for (int i = 0; i < hcmd->registry->count; ++i) {
            ICommand *c = hcmd->registry->commands[i];
            printf("  %-12s - %s\n", c->vptr->GetVerb(c), c->vptr->GetSummary(c));
        }
        printf("\nType \"HELP <command>\" for specific qualifier documentation and usage syntax.\n\n");
        return 0;
    }

    if (_stricmp(argv[1], "SHOW") == 0) {
        PrintShowCatalogHelp();
        return 0;
    }

    if (_stricmp(argv[1], "PROCEDURE") == 0 || _stricmp(argv[1], "SCRIPT") == 0) {
        printf("\nDCL COMMAND PROCEDURES\n\n"
               "  @file-spec [P1 ... P8]  Runs a text command procedure.\n"
               "  name = value            Assigns a process symbol.\n"
               "  &name                   Substitutes a symbol in command text.\n"
               "  'name'                  DCL symbol substitution; use ''name' inside a quoted string.\n"
               "  command -               A trailing hyphen continues a command on the next line.\n"
               "  label:                  Declares a branch target.\n"
               "  IF expr THEN command    Conditional execution; ELSE/ENDIF blocks are supported.\n"
               "  GOTO label              Branches to a procedure label.\n"
               "  GOSUB label / RETURN    Calls and returns from a procedure subroutine (shared P1-P8).\n"
               "  SUBROUTINE name / ENDSUBROUTINE  Declares a named subroutine with scoped P1-P8.\n"
               "  CALL name [P1 ... P8]   Invokes a SUBROUTINE with local P1-P8 parameters.\n"
               "  DECK [/DOLLARS=str] / EOD  Inline data block (pairs with CREATE, COPY SYS$INPUT, TYPE SYS$INPUT).\n"
               "  ON ERROR|WARNING|SEVERE_ERROR|CONTROL_Y GOTO label  Condition handlers.\n"
               "  ON ERROR|WARNING|SEVERE_ERROR|CONTROL_Y THEN cmd    Single-command handlers.\n"
               "  SET NOON / SET ON       Controls stop-on-error behavior.\n"
               "  SET VERIFY / SET NOVERIFY Displays or suppresses procedure command lines.\n\n"
               "  Conditions support DCL odd-integer and Y/T truth values, balanced parentheses,\n"
               "  numeric and string comparisons, .AND., .OR., and .NOT.\n"
               "  Limits: 8 nested procedures, 8 parameters, 4096 lines, and 2047 characters per command.\n\n"
               "  OPEN/READ input file; READ [/END_OF_FILE=lbl] [/ERROR=lbl] input rec; CLOSE input.\n"
               "  OPEN/WRITE output file; WRITE output \"a\" + \"b\" supports '+' concatenation.\n"
               "  Shell redirection: >, >>, <, 2>, 2>>, 2>&1 work on built-ins and external apps.\n"
               "  DCL redirection: DEFINE/USER SYS$OUTPUT file (or SYS$ERROR / SYS$INPUT) redirects the next command.\n"
               "  OPEN/NETWORK chan host:port connects to TCP network sockets for READ and WRITE.\n"
               "  INQUIRE symbol [prompt] prompts user interactively; WAIT delta-time pauses execution.\n\n"
               "  SPAWN/NOWAIT launches background jobs; SYNCHRONIZE [entry] waits for completion.\n"
               "  SUBMIT procedure P1 ... /AFTER=YYYY-MM-DDTHH:MM schedules a one-time local task for the current user.\n"
               "  SHOW QUEUE lists WCL tasks; DELETE/ENTRY task-id cancels one. See HELP SUBMIT.\n\n"
               "  F$ lexical functions can be used in assignments, conditions, and command text; see HELP LEXICAL.\n\n"
               "  Conditions support .EQ., .NE., .GT., .GE., .LT., .LE., .EQS., .NES.,\n"
               "  .AND., .OR., and .NOT. This is a DCL-compatible subset, not full VMS DCL.\n\n");
        return 0;
    }

    if (_stricmp(argv[1], "CLOUD") == 0 || _stricmp(argv[1], "CONTAINERS") == 0) {
        printf("\nWCL CLOUD & CONTAINER COMMANDS\n\n"
               "  CONTAINER   Docker / Podman wrapper (LIST, IMAGES, RUN, START, STOP, RESTART, REMOVE,\n"
               "              LOGS, EXEC, BUILD, PULL, PUSH, INSPECT, PRUNE). Pass /PODMAN or /WSL.\n"
               "  KUBE        Kubernetes wrapper via kubectl/helm (GET, DESCRIBE, LOGS, APPLY, DELETE,\n"
               "              EXEC, SCALE, CONTEXT, NAMESPACE, HELM). Pass /NAMESPACE=, /ALL, or /WSL.\n"
               "  AZURE       Microsoft Azure CLI wrapper (LOGIN, LOGOUT, ACCOUNT, GROUP, VM, STORAGE,\n"
               "              AKS, ACR, EXEC). Pass /GROUP=, /LOCATION=, /DEVICE_CODE, or /WSL.\n"
               "  AWS         Amazon Web Services CLI wrapper (IDENTITY, CONFIGURE, S3, EC2, EKS, ECR,\n"
               "              LAMBDA, EXEC). Pass /REGION=, /PAYLOAD=, or /WSL.\n\n"
               "  COPY supports s3:// and az:// URIs directly (e.g., COPY file.txt s3://bucket/key).\n"
               "  SHOW supports CONTAINER, KUBE, AZURE, and AWS status views.\n"
               "  F$CLOUD(item) queries AWS_REGION, AWS_PROFILE, AZURE_SUB, KUBE_CONTEXT,\n"
               "  KUBE_NAMESPACE, CONTAINER_ENGINE, and WSL_AVAILABLE.\n"
               "  All mutating commands support /CONFIRM and /DRYRUN.\n\n");
        return 0;
    }

    if (_stricmp(argv[1], "DEVTOOLS") == 0 || _stricmp(argv[1], "BUILD") == 0) {
        printf("\nWCL DEVELOPER TOOLS (LLVM/CLANG & VS BUILD TOOLS)\n\n"
               "  CC / CXX      Compile C/C++ via clang.exe / clang++.exe (or cl.exe with /MSVC).\n"
               "  FORTRAN       Compile Fortran via LLVM flang.exe.\n"
               "  MACRO         Assemble x64 assembly via llvm-ml64.exe (or ml64.exe with /MSVC).\n"
               "  LINK          Link objects/libs via lld-link.exe (or link.exe with /MSVC).\n"
               "  LIBRARY       Manage static libraries via llvm-lib.exe (or lib.exe with /MSVC).\n"
               "  DEBUG         Launch LLVM lldb.exe on an executable or /IDENTIFICATION=pid.\n"
               "  MMS           Run build files via nmake.exe or ninja.exe.\n"
               "  RESOURCE      Compile Windows .rc resources via llvm-rc.exe (or rc.exe with /MSVC).\n"
               "  FORMAT        Format C/C++ source files via clang-format.exe.\n"
               "  TIDY          Run static analysis via clang-tidy.exe.\n"
               "  CMS           DECset CMS-style wrapper around git.exe.\n"
               "  ANALYZE /OBJECT  Inspect COFF/object files via llvm-readobj.exe / dumpbin.exe.\n"
               "  ANALYZE /PDB     Inspect PDB symbol files via llvm-pdbutil.exe.\n\n"
               "  All developer commands support /DRYRUN to preview the underlying invocation.\n\n");
        return 0;
    }

    if (_stricmp(argv[1], "LEXICAL") == 0 || _stricmp(argv[1], "FUNCTIONS") == 0) {
        printf("\nDCL STRING & SYSTEM LEXICAL FUNCTIONS\n\n"
               "  F$LENGTH(string)                 Returns the string length.\n"
               "  F$EXTRACT(start,length,string)   Returns a zero-based substring.\n"
               "  F$LOCATE(substring,string)       Returns its zero-based position, or string length if absent.\n"
               "  F$ELEMENT(index,delimiter,string) Returns a zero-based element; returns delimiter if absent.\n"
               "  F$EDIT(string,edit-list)         Applies comma- or space-separated edit operations.\n"
               "  F$INTEGER(expression)            Converts a decimal expression to a signed 32-bit integer string.\n"
               "  F$STRING(expression)             Converts an integer expression to decimal text; string values pass through.\n"
               "  F$VERIFY([procedure[,image]])    Returns the previous procedure setting and optionally changes verification.\n"
               "  F$SEARCH(file-spec[,stream-id])  Returns the next matching file name, or an empty string.\n"
               "  F$ENVIRONMENT(item)              Returns supported process or procedure environment values.\n"
               "  F$TIME()                         Returns the current system timestamp in OpenVMS format.\n"
               "  F$PRIVILEGE(priv)                Returns TRUE if token holds privilege or ADMIN/ELEVATED state.\n"
               "  F$GETSYI(item)                   Returns Windows system info (NODENAME, VERSION, CPU_COUNT, TOTAL_PHYSICAL_MEM, FREE_RAM_MB, UPTIME, ARCH).\n"
               "  F$GETJPI([pid],item)             Returns process metrics (PID, USERNAME, IMAGENAME, WSSIZE, WSPEAK, CPU_TIME, MEM_BYTES, HANDLES).\n"
               "  F$GETDVI(device,item)            Returns drive metrics (FREE_MB, TOTAL_MB, FREEBLOCKS, MAXBLOCK, FS_TYPE, MOUNTED).\n"
               "  F$FILE_ATTRIBUTES(file,item)     Returns file attributes (SIZE, SIZE_KB, EOF, DIRECTORY, READONLY).\n"
               "  F$PARSE(file[,field])            Parses Windows path (DEVICE, DIRECTORY, NAME, TYPE).\n"
               "  F$TRNLNM(logical)                Translates a logical name or Windows environment variable.\n"
               "  F$REGISTRY(key,value[,default])  Reads a Windows Registry value (HKLM, HKCU, HKCR, HKU, HKCC).\n"
               "  F$TYPE(symbol)                   Returns \"INTEGER\", \"STRING\", or \"\" if undefined.\n"
               "  F$CVTIME([time[,fmt[,field]]])   Converts/formats timestamps (ABSOLUTE, COMPARISON; YEAR/MONTH/DAY/DATE/TIME/WEEKDAY).\n"
               "  F$USER()                         Returns current Windows DOMAIN\\User identity.\n"
               "  F$PROCESS()                      Returns current process image name.\n"
               "  F$DIRECTORY()                    Returns current working directory.\n"
               "  F$MODE()                         Returns \"INTERACTIVE\" or \"BATCH\".\n"
               "  F$MESSAGE(status)                Translates a Win32/status code into message text.\n"
               "  F$FAO(control[,arg1,...])        Formats output (!AS, !UL, !SL, !XL, !ZL, !AD, !%%T, !%%D, !/, !_, !!).\n"
               "  F$CVUI(bit,count,string)         Extracts an unsigned integer bit-field from string bytes.\n"
               "  F$CVSI(bit,count,string)         Extracts a signed integer bit-field from string bytes.\n"
               "  F$UNIQUE()                       Generates a unique GUID string.\n"
               "  F$GETQUI(item[,entry-id])        Queries print/job/task queue info (DEFAULT_PRINTER, PRINTER_COUNT, JOB_COUNT, TASK_COUNT, JOB_STATUS).\n"
               "  F$CLOUD(item)                    Queries cloud/container env (AWS_REGION, AWS_PROFILE, AZURE_SUB, KUBE_CONTEXT, KUBE_NAMESPACE, CONTAINER_ENGINE, WSL_AVAILABLE).\n"
               "  F$JSON(json_text,dot_path)       Extracts a value from JSON using dot/index paths (e.g., \"a.b.0.c\").\n"
               "  F$MATCH_WILD(string,pattern)     Matches a string against a DCL wildcard pattern (*, %%).\n"
               "  F$EXISTS(path)                   Returns TRUE if the file or directory exists.\n"
               "  F$DEVICE(spec) / F$PID([ctx])    Extracts device name or enumerates process IDs.\n"
               "  F$DELTA_TIME(t1,t2)              Returns elapsed difference between two timestamps.\n"
               "  F$CLIPBOARD()                    Reads current Windows clipboard text.\n"
               "  F$REPLACE(str,old,new)           Replaces all occurrences of old with new.\n"
               "  F$TRIM(str) / F$LOWER(str) / F$UPPER(str)  Whitespace trim and case conversion.\n"
               "  F$SPLIT_COUNT(delim,str)         Counts delimited fields in str.\n"
               "  F$INDEX(delim,str,item)          0-based index of item in delimited list (-1 if absent).\n"
               "  F$STARTSWITH(s,p) / F$ENDSWITH(s,p) / F$CONTAINS(s,sub)  Boolean string tests.\n"
               "  F$REVERSE(s) / F$PAD(s,w[,ch]) / F$REPEAT(s,n)           String formatting helpers.\n"
               "  F$REGEX_MATCH(str,pat)           Returns TRUE if regex pattern matches str.\n"
               "  F$REGEX_REPLACE(str,pat,repl)    Replaces all non-overlapping regex matches.\n"
               "  F$CSV(line,index)                0-based quote-aware CSV field extractor.\n"
               "  F$HASH(file[,alg])               File hash (SHA256 default, SHA1, MD5, SHA512).\n"
               "  F$SHA256_STR(str)                SHA-256 hex digest of a string.\n"
               "  F$READ_LINE(file,n) / F$READ_ALL(file) / F$LINE_COUNT(file)  Quick file I/O helpers.\n"
               "  F$REALPATH(p) / F$ABSOLUTE(p)    Canonical absolute path via GetFullPathNameA.\n"
               "  F$BASENAME(p) / F$DIRNAME(p) / F$EXTNAME(p) / F$JOIN_PATH(d,c)  Path helpers.\n"
               "  F$IS_DIR(p) / F$IS_FILE(p)       Checks whether path is a directory or file.\n"
               "  F$FILE_SIZE(file) / F$FILE_TIME(file[,which])  File size in bytes and local timestamp.\n"
               "  F$DISK_FREE(p) / F$DISK_TOTAL(p) Volume free/total bytes.\n"
               "  F$TEMP() / F$GETENV(name)        Active temp path and environment variable lookup.\n"
               "  F$BASE64(str[,ENCODE|DECODE])    Base64 encode/decode.\n"
               "  F$URLENCODE(str) / F$URLDECODE(str) / F$HTML_ESCAPE(str)  Encoding/escaping helpers.\n"
               "  F$HEX(int) / F$DEC(hex)          Decimal <-> hex conversion.\n"
               "  F$MIN(a,b) / F$MAX(a,b) / F$ABS(n) / F$CLAMP(n,lo,hi)    Integer math helpers.\n"
               "  F$RANDOM([min,max])              Cryptographic random integer (BCryptGenRandom).\n"
               "  F$UUID()                         Alias for F$UNIQUE().\n"
               "  F$HOSTNAME() / F$RESOLVE(host)   Local hostname and DNS lookup.\n"
               "  F$TIMESTAMP()                    Current Unix epoch seconds.\n"
               "  F$IS_ADMIN() / F$OS_VERSION() / F$ARCH()  Elevation, Windows build, and CPU arch.\n"
               "  F$EXIT_CODE() / F$STATUS()       Returns last command status ($STATUS).\n"
               "  F$CONTEXT(type,sym,item,val[,q]) Context filter for iteration (paired with F$PID).\n"
               "  F$CSID(sym)                      Local cluster node ID (\"0\" standalone).\n"
               "  F$SETPRV(priv_list)              Queries/toggles Windows token privileges.\n\n"
               "  F$EDIT supports UPCASE/UPPERCASE, LOWERCASE, TRIM, COLLAPSE (remove whitespace),\n"
               "  COMPRESS (reduce whitespace runs), and UNCOMMENT (remove text from ! onward).\n"
               "  F$ENVIRONMENT supports DEFAULT, INTERACTIVE, JOBTYPE, PROCEDURE, PROMPT,\n"
               "  VERIFY_PROCEDURE, and VERIFY_IMAGE.\n"
               "  F$SEARCH supports streams 0-7; an omitted stream-id selects stream 0. Each stream advances\n"
               "  independently and closes when exhausted or when a different specification is used.\n"
               "  Function arguments may be quoted; functions may be nested. Results are substituted\n"
               "  in command procedures, symbol assignments, conditions, and command text.\n\n"
               "  Example: count = F$LENGTH(\"hello\")\n"
               "           node = F$GETSYI(\"NODENAME\")\n"
               "           now = F$TIME()\n"
               "           free = F$GETDVI(\"C:\", \"FREE_MB\")\n"
               "           part = F$EXTRACT(1,3,\"hello\")\n"
               "           clean = F$EDIT(\"  Hello   WCL  \",\"TRIM,COMPRESS,UPCASE\")\n\n"
               "  This is a supported DCL-oriented subset for Windows administration.\n\n");
        return 0;
    }

    bool ambiguous = false;
    ICommand *target = hcmd->registry->Resolve(hcmd->registry, argv[1], &ambiguous);
    if (ambiguous) {
        ctx->PrintStatus(ctx, 'E', "AMBCMD", "Specified help topic is ambiguous");
        return 1;
    }
    if (!target) {
        ctx->PrintStatus(ctx, 'E', "NOTOPIC", "No help information available on requested subject");
        return 1;
    }

    printf("\n%s\n\n%s\n\n", target->vptr->GetVerb(target), target->vptr->GetHelpTopic(target));
    return 0;
}

const char* HelpCmd_GetVerb(ICommand *self) { (void)self; return "HELP"; }
const char* HelpCmd_GetSummary(ICommand *self) { (void)self; return "Displays online documentation on WCL and system commands."; }
const char* HelpCmd_GetHelp(ICommand *self) {
    (void)self;
    return "HELP [command-name | PROCEDURE | LEXICAL]\n"
           "  Displays built-in command documentation, command-procedure syntax, or lexical-function details.\n"
           "  DCL help-library selection, search, paging, and width qualifiers have no built-in Windows help-library mapping.";
}

static const ICommandVTable HelpCmd_VTable = {
    { NULL, NULL },
    HelpCmd_Execute,
    HelpCmd_GetVerb,
    HelpCmd_GetSummary,
    HelpCmd_GetHelp
};

void RegisterHelpCommand(CommandRegistry *registry) {
    static HelpCommand command = { { &HelpCmd_VTable, 1 }, NULL };
    command.registry = registry;
    registry->Register(registry, (ICommand*)&command);
}

/* ----------------------------------------------------------------------------
 * Utilities: Prefix Matching & Timestamp Formatting
 * ---------------------------------------------------------------------------- */
