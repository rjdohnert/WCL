# WCL Architecture & Developer Guide

This document describes the internal architecture, subsystem boundaries, build workflow, and extension points of **Windows Command Language (WCL)** (`9.5-2026`).

---

## 1. Design Overview

WCL is a native Win32 console shell written in **C17** and compiled with **LLVM/Clang** into a single standalone executable (`build/wcl.exe`). It implements OpenVMS **DCL** command syntax, semantics, and scripting directly on top of Win32 APIs without POSIX emulation layers or managed runtimes.

Key architectural principles:

- **Single binary, zero external runtime dependencies:** Links only against standard Windows system libraries (`Iphlpapi`, `Ws2_32`, `Wininet`, `Advapi32`, `Winspool`).
- **C-style object model via VTables:** Shell commands implement a polymorphic `ICommand` interface (`ICommandVTable`) registered in a central `CommandRegistry`.
- **Encapsulated session state:** Runtime state (prompt, logical names, symbols, open file channels, search streams, background jobs, script call depth, console handles, status codes) lives in `ExecutionContext`.
- **Direct Win32 process & security hygiene:** External tools and helpers are invoked through `CreateProcessA` (with `CREATE_NO_WINDOW` where appropriate) instead of `system()` or `_popen()`. Secrets are scrubbed with `SecureZeroMemory`.
- **Unified safety model:** Mutating commands support consistent `/DRYRUN` and `/CONFIRM` qualifiers.

---

## 2. Repository Layout

| Path | Purpose |
| --- | --- |
| `src/app/main.c` | Entry point, command registration, `@procedure` batch mode, interactive REPL loop. |
| `src/include/wcl_internal.h` | Core constants, `IObject`/`ICommand` vtables, `QualifierSpec`, `ExecutionContext`, `CommandRegistry`, and `ParseWclPid`. |
| `src/include/wcl_module.h` | Public ABI v1 header for native DLL plugins (`WclModuleApi`, `WclModule_Init`, `WclModule_Shutdown`). |
| `src/core/` | Core shell engine: `preamble` (banner/init/context), `symbols_lexicals` (`F$*` lexicals & symbol tables), `context_files` (startup/context state), `registry` (verb resolution & qualifier validation), `parser_conditions` (lexer, wildcards, DCL condition evaluator), `execution` (dispatch, `CreatePipe` pipelines, external process launcher), `history` (line editing, `.wcl_history`, `wcl.ini`). |
| `src/commands/` | Built-in command families organized into standalone translation units (`directory`, `show`, `file_operations`, `process`, `file_channels`, `help`, `dcl_extended`, `http_tools`, `interop`, `cloud`, `devtools`, `monitor`, `modules`, `daily`, `trace`, `sysinfo_native`, `openvms_modern`). |
| `src/platform/windows/` | Windows-specific subsystems: `scheduler` (persistent batch queue & job tracking) and `volume_operations` (mounts, initialization, device ops). |
| `src/scripting/` | DCL `.COM` procedure engine (`procedure.c`): labels, `IF`/`ELSE`/`ENDIF`, `GOTO`, `GOSUB`/`RETURN`, `SUBROUTINE`/`CALL`, `ON` handlers, `DECK`/`EOD`. |
| `src/editor/` | Built-in full-screen VT editor `IRIS` (`iris.c`, `iris.h`), aliased as `EDIT`. |
| `src/tests/` | Automated regression suite (`regression.ps1`). |
| `examples/` | Sample `.wcl` script (`hello.wcl`) and native DLL plugin (`hello_mod.c`). |
| `build/sources.txt` | Single source manifest consumed by both `build.bat` and `build.ps1`. |
| `build.bat`, `build.ps1` | LLVM/Clang build scripts supporting Release, Debug, and ASan/UBSan builds. |
| `installer/` | Deployment scripts (`install.bat`, `install.ps1`) and packaged binary. |

---

## 3. High-Level Architecture

```mermaid
flowchart TD
    Main["src/app/main.c\nInitializeExecutionContext & Register*Commands"]
    Mode{"argc > 1 and @proc?"}
    Proc["scripting/procedure.c\nExecuteProcedure"]
    Init["core/history.c (History_Init)\ncommands/modules.c (AutoLoadUserModules)"]
    REPL["REPL Loop\nHistory_ReadLine -> History_Add"]
    Exec["core/execution.c\nExecuteCommandLine"]
    Parse["core/parser_conditions.c\nParseCommandLine & Condition Eval"]
    Sym["core/symbols_lexicals.c\nSymbols & F$* Lexicals"]
    Reg["core/registry.c\nRegistry_Resolve (exact / unique prefix)"]
    Val["core/registry.c\nQualifierList_Validate"]
    Cmd["ICommand::Execute\nBuilt-in / Module Command"]
    Ext["LaunchExternalApplication\nCreateProcessA / CreatePipe / PATHEXT"]
    Shut["History_Cleanup\nShutdownExecutionContext"]

    Main --> Mode
    Mode -- Yes --> Proc --> Shut
    Mode -- No --> Init --> REPL --> Exec
    Exec --> Sym
    Exec --> Parse
    Parse --> Reg
    Reg -- Found --> Val --> Cmd
    Reg -- Not found --> Ext
    Cmd --> REPL
    Ext --> REPL
    REPL -- "ctx.running == false / EOF" --> Shut
```

---

## 4. Core Data Structures & Interfaces

Defined in [wcl_internal.h](file:///E:/Github/WCL/src/include/wcl_internal.h):

### 4.1 `ICommand` and `ICommandVTable`
Every built-in and dynamically loaded command exposes an `ICommand` struct whose `vptr` points to a static `ICommandVTable`:

```c
typedef struct ICommandVTable {
    IObjectVTable base;
    int (*Execute)(ICommand *self, ExecutionContext *ctx,
                   int argc, char **argv, QualifierList *quals);
    const char* (*GetVerb)(ICommand *self);
    const char* (*GetSummary)(ICommand *self);
    const char* (*GetHelpTopic)(ICommand *self);
    const QualifierSpec *qualifiers;
    size_t qualifier_count;
} ICommandVTable;
```

- **Declarative qualifiers:** Newer commands attach a `QualifierSpec` array with `QFLAG_TAKES_VALUE`, `QFLAG_REQUIRES_VAL`, and `QFLAG_NEGATABLE` (`/NO...`). `QualifierList_Validate` checks these automatically before `Execute` is called.
- **Legacy validation:** Older commands without `qualifiers` fall through to the verb-specific allowlist in [registry.c](file:///E:/Github/WCL/src/core/registry.c). `SHOW` uses dedicated option/qualifier tables in `show.c`.

### 4.2 `CommandRegistry`
Fixed-capacity registry (`WCL_MAX_COMMANDS = 256`) supporting:
- `Register(self, cmd)` — appends an `ICommand *`.
- `Resolve(self, verb, &ambiguous)` — case-insensitive lookup where an **exact match** always wins; otherwise accepts a **minimum unique prefix** (`MatchesPrefix`). If multiple verbs share the prefix, `ambiguous` is set to `true` and `NULL` is returned.

### 4.3 `ExecutionContext`
Holds all mutable state for a shell session:

- **Limits:** `WCL_MAX_INPUT` (`2048`), `WCL_MAX_ARGS` (`64`), `WCL_MAX_QUALIFIERS` (`32`), `WCL_MAX_LOGICALS` (`128`), `WCL_MAX_SYMBOLS` (`128`), `WCL_MAX_CHANNELS` (`32`), `WCL_MAX_SEARCH_STREAMS` (`8`), `WCL_MAX_SCRIPT_DEPTH` (`8`).
- **Tables:** Logical name table (`logical_table`), symbol table (`symbols`), open file/socket channels (`channels`), background jobs (`background_jobs`), active `F$SEARCH` streams (`search_streams`).
- **Scripting & flow control:** `procedure_paths`, `script_depth`, `abort_on_error`, `procedure_exit_requested`, `verify_procedure`, `verify_image`, `last_severity`, `last_status`, `pending_branch_label`, `ctrl_y_requested`.
- **I/O & console:** `user_sys_output`, `user_sys_error`, `user_sys_input` (for `DEFINE/USER`), `hConsoleOut`, `hConsoleIn`, `default_text_attr`, original input/output code pages.
- **Methods:** `SetPrompt`, `SetLogical`, `GetLogical`, `PrintStatus` (formats `%WCL-<S>-<IDENT>, <text>`).

---

## 5. Startup & Command Execution Lifecycle

1. **Initialization ([main.c](file:///E:/Github/WCL/src/app/main.c)):**
   - `InitializeExecutionContext(&ctx)` sets defaults, captures console handles/attributes/code pages, and binds context methods.
   - `Register*Commands(&registry)` registers all 17 built-in command groups.
2. **Mode selection:**
   - If invoked as `wcl.exe @procedure [P1 ... P8]`, runs `ExecuteProcedure` non-interactively and shuts down.
   - Otherwise calls `History_Init` (loads `wcl.ini` and `.wcl_history`), `AutoLoadUserModules` (loads plugins from `%LOCALAPPDATA%\WCL\modules\`), prints the banner, and enters the REPL.
3. **Command execution (`ExecuteCommandLine`):**
   - Handles symbol substitution and lexical function evaluation (`F$*`).
   - Parses verb, positional parameters, and `/QUALIFIER[=value]` tokens via `ParseCommandLine`.
   - Resolves the verb via `Registry_Resolve`, validates qualifiers via `QualifierList_Validate`, and invokes `ICommand::Execute`.
   - If the verb is not registered in WCL, falls back to `LaunchExternalApplication` using `PATH`/`PATHEXT` resolution, safe quoting/escaping, Ctrl-C forwarding, and `$STATUS` capture.
   - `PIPE` connects arbitrary N-stage built-in and external commands over kernel pipes (`CreatePipe`).
4. **Shutdown:**
   - `History_Cleanup()` persists history state.
   - `ShutdownExecutionContext(&ctx)` cleans up channels, handles, and console state.

---

## 6. Subsystems Overview

| Subsystem | Files | Notes |
| --- | --- | --- |
| **Core & Registry** | `core/preamble.c`, `core/registry.c`, `core/parser_conditions.c`, `core/context_files.c` | Context lifecycle, exact/prefix verb matching, `QualifierSpec` validation, wildcard matching, DCL condition parsing. |
| **Symbols & Lexicals** | `core/symbols_lexicals.c` | Process symbol table and `F$*` lexical functions (string, path, time, system, `F$JSON`, `F$CLOUD`, etc.). |
| **Execution & Interop** | `core/execution.c`, `commands/interop.c`, `commands/http_tools.c` | `WclRunCapture`, streaming `CreatePipe` pipelines, `.BAT`/`.CMD`/`.PS1` execution, `SOURCE` env import, `CURL`/`WGET` wrappers. |
| **Scripting** | `scripting/procedure.c` | `.COM` procedure interpreter with labels, branching, `GOSUB`, `SUBROUTINE`/`CALL`, `ON` handlers, and `DECK`/`EOD`. |
| **System & Admin** | `commands/show.c`, `commands/directory.c`, `commands/file_operations.c`, `commands/file_channels.c`, `commands/process.c`, `commands/sysinfo_native.c`, `commands/openvms_modern.c` | `SHOW` dispatcher, NTFS file versioning, logical names, I/O channels, native Win32 system/device/registry queries. |
| **Scheduler & Volumes** | `platform/windows/scheduler.c`, `platform/windows/volume_operations.c` | Detached `SUBMIT` jobs persisted in `%LOCALAPPDATA%\WCL\jobs.dat`, `SHOW QUEUE`/`SYNCHRONIZE`/`CANCEL`, volume operations. |
| **Cloud & DevTools** | `commands/cloud.c`, `commands/devtools.c` | `CONTAINER`, `KUBE`, `AZURE`, `AWS` (unified `/JSON`), and LLVM/MSVC wrappers (`CC`, `CXX`, `LINK`, `LIBRARY`, `DEBUG`, etc.). |
| **Daily & Diagnostics** | `commands/daily.c`, `commands/trace.c`, `commands/monitor.c` | `CLIPBOARD`, `WHICH`, `PUSHD`/`POPD`/`STACK`, `TEE`, `WATCH`, `PACKAGE`, `TRACE`, `WATCHFILE`, and VT `MONITOR` dashboards. |
| **IRIS Editor** | `editor/iris.c`, `editor/iris.h` | Full-screen EVE/EDT-style editor with undo/redo, multi-buffer support, Win32 clipboard sync, `.jou` recovery journaling, syntax tinting, and `/SCRIPT` automation. |
| **User Modules** | `commands/modules.c`, `include/wcl_module.h` | Loads `.wclmod` script manifests and native DLL plugins (ABI v1) dynamically at startup or via `MODULE LOAD`. |

### Full-Screen VT Terminal Discipline (`IRIS`)
Full-screen interactive tools running inside Windows Terminal / ConPTY must enter the **alternate screen buffer** (`\x1b[?1049h\x1b[2J\x1b[H`) on startup and restore the main screen (`\x1b[0m\x1b[2J\x1b[H\x1b[?1049l\x1b[?25h`) on exit. Relying on `\x1b[2J` alone on the main buffer causes Windows Terminal to push editor frames into the user's scrollback buffer, leaving UI artifacts behind after exit.

---

## 7. Developer Guide

### 7.1 Prerequisites
- **LLVM Clang** (`C:\Program Files\LLVM\bin\clang.exe`, in `PATH`, or pointed to via `WCL_CLANG_PATH`).
- **Windows SDK / MSVC Build Tools** headers and libraries (available via Developer Command Prompt or `vcvars64.bat`).

### 7.2 Building from Source

From a **Developer Command Prompt** (or after calling `vcvars64.bat`):

```cmd
build.bat          :: Release build (-std=c17 -O2)
build.bat debug    :: Debug build (-g -O0)
build.bat asan     :: AddressSanitizer + UndefinedBehaviorSanitizer build
```

From PowerShell:

```powershell
.\build.ps1
.\build.ps1 -Debug
.\build.ps1 -ASan
```

Output is written to `build\wcl.exe`. If you add or remove a `.c` file under `src/`, update `build\sources.txt` so both build scripts pick it up.

### 7.3 Running Tests

```powershell
powershell -ExecutionPolicy Bypass -File src\tests\regression.ps1
```

Always run the regression suite after changing core parsing, registry resolution, qualifier validation, scripting, or built-in commands.

### 7.4 Adding a New Built-In Command

1. **Choose or create a module** in `src/commands/<feature>.c` and `.h`. If adding a new `.c` file, append its relative path (e.g., `commands\feature.c`) to `build\sources.txt`.
2. **Define declarative qualifiers** (preferred over adding new branches in `registry.c`):

```c
static const QualifierSpec kMyCmdQuals[] = {
    { "LOG",     QFLAG_NEGATABLE },
    { "OUTPUT",  QFLAG_REQUIRES_VAL },
    { "DRYRUN",  QFLAG_NONE },
    { "CONFIRM", QFLAG_NONE },
};
```

3. **Implement the `ICommand` callbacks and vtable**:

```c
typedef struct MyCommand { struct ICommand base; } MyCommand;

static int MyCmd_Execute(ICommand *self, ExecutionContext *ctx,
                         int argc, char **argv, QualifierList *quals) {
    (void)self;
    if (quals->HasQualifier(quals, "DRYRUN")) {
        ctx->PrintStatus(ctx, 'I', "DRYRUN", "Would run MYCMD");
        return 0;
    }
    /* ... implementation ... */
    return 0;
}

static const char* MyCmd_GetVerb(ICommand *self)    { (void)self; return "MYCMD"; }
static const char* MyCmd_GetSummary(ICommand *self) { (void)self; return "Short one-line summary."; }
static const char* MyCmd_GetHelp(ICommand *self)    { (void)self; return "MYCMD [arg] [/LOG] [/OUTPUT=file]"; }

static const ICommandVTable MyCmd_VTable = {
    { NULL, NULL },
    MyCmd_Execute,
    MyCmd_GetVerb,
    MyCmd_GetSummary,
    MyCmd_GetHelp,
    kMyCmdQuals,
    sizeof(kMyCmdQuals) / sizeof(kMyCmdQuals[0])
};

void RegisterMyCommands(CommandRegistry *registry) {
    static MyCommand cmd = { { &MyCmd_VTable, 1 } };
    registry->Register(registry, (ICommand*)&cmd);
}
```

4. **Register it in `src/app/main.c`** by including the header and calling `RegisterMyCommands(&registry);`.
5. **Check prefix collisions:** Make sure the verb name does not break existing unique abbreviations (e.g., `DIR` must stay uniquely mapped to `DIRECTORY`).
6. **Add regression coverage** in `src/tests/regression.ps1`.

### 7.5 Creating a Native DLL Module (ABI v1)

You can extend WCL without recompiling the shell by writing a DLL against [wcl_module.h](file:///E:/Github/WCL/src/include/wcl_module.h) (see [hello_mod.c](file:///E:/Github/WCL/examples/hello_mod.c)):

- Export `int WclModule_Init(const WclModuleApi *api, WclModuleRegistry *reg)`.
- Optionally export `void WclModule_Shutdown(void)`.
- Check `api->abi_version == WCL_MODULE_ABI_VERSION` before registering commands via `api->RegisterCommand(reg, &def)`.
- Compile with:

```cmd
clang -shared -Isrc/include examples/hello_mod.c -o hello_mod.dll
```

Load at runtime with `MODULE LOAD "hello_mod.dll"` or place it in `%LOCALAPPDATA%\WCL\modules\` for automatic startup loading.

---

## 8. Engineering Conventions

- **No `system()` or `_popen()`:** Use `CreateProcessA` (with `CREATE_NO_WINDOW` for silent helper calls) or `WclRunCapture`.
- **Safe failure & previews:** Mutating operations should support `/DRYRUN` and `/CONFIRM`.
- **Sensitive data:** Zero password buffers and credentials with `SecureZeroMemory`.
- **Handle & memory hygiene:** Always close Win32 `HANDLE`s and `SOCKET`s on every exit path, and keep `setvbuf` buffers in scope until flushed and reset.
- **Console mode restoration:** Save and restore console input/output modes (and alternate screen buffer for full-screen VT UIs) before returning to the REPL.
- **Build cleanliness:** Keep LLVM/Clang compilation warning-free and avoid unrequested modifications to `installer/wcl.exe` during normal development builds.
