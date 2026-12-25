# Windows Command Language (WCL)

**Classic OpenVMS DCL elegance. Raw native Win32 speed. Zero bloat.**

> **Version:** `9.5-2026` · **License:** BSD 3-Clause · **Copyright:** © 2026 PC/OpenSystems LLC  
> **Supported Systems:** Windows 7 – 11 & Windows Server 2016 – 2025 (x64)

**WCL** is a fast, native, single-binary command shell that brings the discipline and muscle memory of **DIGITAL Command Language (DCL)** to modern Windows. Built directly on Win32 C APIs—with no POSIX emulation layers, no JVM, no .NET runtime startup lag, and zero external dependencies—WCL launches instantaneously and weighs in at **~860 KB**.

Whether you're running a sleek developer workstation on Windows 11 or administering a fleet of headless **Windows Server Core** nodes over SSH, WCL puts everything you need behind one crisp, predictable `$ ` prompt.

---

## Why WCL Shines on Windows Server Core

Windows Server Core strips away the GUI—which makes it fast, lean, and secure, *until* you need to inspect performance, edit a config file, check disk geometry, tweak the Registry, or manage scheduled jobs from a bare console.

**WCL turns Server Core into a complete, self-contained cockpit:**

- **One ~860 KB binary, zero runtime prerequisites:** Drop `wcl.exe` onto a freshly provisioned Server Core host—no PowerShell module downloads, no Node/Python installs, no GUI required.
- **Built-in real-time `MONITOR`:** Live, flicker-free VT performance dashboards (`SYSTEM`, `CPU`, `PROCESSES`, `DISK`, `PAGE`, `MODES`, `STATES`, `IO`) mapped straight to native Win32 counters—like having Task Manager and Resource Monitor inside SSH.
- **Built-in full-screen `IRIS` editor:** Edit `.ini`, `.json`, `.conf`, `.ps1`, `.bat`, and `.com` files directly in the terminal with syntax tinting, bracket matching, `CRLF`/`LF` preservation, undo/redo, crash-recovery `.jou` journaling, and adaptive full-width layout.
- **Instant admin visibility & control:** `SHOW DEVICES /FULL`, `SHOW DISKS`, `SHOW STORAGE`, `SHOW MEMORY /PAGE`, `SHOW REGISTRY`, `SHOW LICENSE` (live Windows activation status), `SHOW QUEUE`, `REGISTRY`, `SET SECURITY`, `SET NETWORK`, `SERVICE`, and `ERRORLOG`.
- **Fail-closed safety on production hosts:** Consistent `/DRYRUN` previews and interactive `/CONFIRM` prompts across mutating file, Registry, process, scheduler, and cloud verbs.
- **Works seamlessly over OpenSSH & Windows Terminal:** Clean ANSI/VT output, Ctrl-C child forwarding, and native `PATHEXT` resolution.

---

## Supported Operating Systems

| Platform | Supported Versions |
| --- | --- |
| **Desktop** | Windows 7, Windows 8.1, Windows 10, Windows 11 (x64) |
| **Server** | Windows Server 2016, 2019, 2022, 2025 (Desktop Experience & **Server Core**) |

---

## Headline Capabilities

### 1. Authentic DCL Core & Ergonomics
- Classic `$ ` prompt with case-insensitive verbs, parameters, slash-delimited `/QUALIFIERS`, and minimum unique prefix matching (`DIR` → `DIRECTORY`, `SET DEF` → `SET DEFAULT`).
- NTFS file versioning emulation (`report.txt;1`, `report.txt;2`) with `DIRECTORY`, `PURGE`, `COPY`, and `DELETE`.
- Process logical names and equivalence tables (`DEFINE`, `ASSIGN`, `DEASSIGN`, `SHOW LOGICAL`).
- Rich lexical function library (`F$PARSE`, `F$EXTRACT`, `F$GETDVI`, `F$GETQUI`, `F$TYPE`, `F$CVTIME`, `F$FAO`, `F$UNIQUE`, `F$CLOUD`, **`F$JSON`**, and more).
- Built-in command history, line editing, `wcl.ini` startup configuration, and `TYPE/PAGE` viewing (`TYPE/PAGE NL:` for instant screen clearing).

### 2. Daily-Driver Windows Utilities
- **`CLIPBOARD [GET|SET|CLEAR]`** — native Win32 clipboard access that plugs straight into pipelines (`PIPE SHOW TIME | CLIPBOARD SET`).
- **`WHICH <cmd>`** — instantly shows whether a verb resolves to a WCL built-in, module verb, symbol alias, or exact `PATH`/`PATHEXT` binary.
- **`PUSHD` / `POPD` / `STACK`** — 32-deep directory stack (keeps `DIR` unambiguous for `DIRECTORY`).
- **`TEE <file> [/APPEND]`** — stream output to both stdout and a log file simultaneously.
- **`WATCH "cmd" [/INTERVAL=n]`** — repeat any WCL command with flicker-free VT refresh.
- **`PACKAGE`** — DCL wrapper over `winget.exe` (`LIST`, `SEARCH`, `INSTALL`, `UPGRADE`, `REMOVE`) with `/EXACT`, `/SOURCE=`, `/CONFIRM`, and `/DRYRUN`.
- **`CURL` & `WGET`** — built-in HTTP/HTTPS/FTP transfers powered by Windows' native `curl.exe`.
- **`PS "cmd" [/JSON]`** — seamless PowerShell bridge returning compact JSON ready for `F$JSON`.

### 3. First-Class Scripting, Pipelines & Batch Interop
- **Full `.COM` procedures:** `IF`/`ELSE`/`ENDIF`, `GOTO`, `GOSUB`/`RETURN`, `SUBROUTINE`/`ENDSUBROUTINE [status]`/`CALL`, scoped `ON ERROR|WARNING|SEVERE_ERROR|CONTROL_Y` handlers, `DECK`/`EOD`, and `-` line continuations.
- **Persistent batch queue:** Immediate `SUBMIT` jobs run detached with `<proc>.LOG` capture, `$ENTRY` tracking, and cross-session persistence in `%LOCALAPPDATA%\WCL\jobs.dat` reconciled by `SHOW QUEUE` / `SYNCHRONIZE` / `CANCEL`. Supports `/AFTER`, `/DAILY`, `/WEEKLY`, `/EVERY=mins`, `/PARAMETERS=(...)`, and `/LOG_FILE=`.
- **Native `.BAT` / `.CMD` / `.PS1` execution:** Unquoted `/switch` passthrough, spaces-safe outer quoting, metacharacter escaping (`&`, `|`, `^`, `%`) in unquoted arguments, `PATHEXT` lookup, Ctrl-C forwarding to child processes, and exact `ERRORLEVEL` in `$STATUS`.
- **`SOURCE "vcvarsall.bat" x64`:** Execute a toolchain batch script and import added, changed, *and removed* environment variables straight into WCL while preserving its exact exit code.
- **Streaming `CreatePipe` pipelines:** True kernel-pipe streaming for both all-external and arbitrary N-stage mixed built-in ↔ external chains (e.g., `PIPE SHOW TIME | findstr 202 | findstr 2026`), plus `>`, `>>`, `<`, `2>`, `2>>`, `2>&1`, and `DEFINE/USER SYS$OUTPUT|SYS$ERROR|SYS$INPUT`.

### 4. Cloud, Containers & Developer Tools
- **Cloud & Containers (`CONTAINER`, `KUBE`, `AZURE`, `AWS`):**
  - `CONTAINER`: `LIST`, `IMAGES`, `RUN`, `BUILD` (`/PLATFORM=`, `/TARGET=`, `/NOCACHE`), `COMPOSE UP|DOWN|PS|LOGS`, `NETWORK`, `VOLUME`, `STATS`, `TOP`, `PRUNE`, `/PODMAN`, `/WSL`.
  - `KUBE`: `GET`, `DESCRIBE`, `LOGS`, `APPLY`, `DELETE`, `EXEC`, `SCALE`, `PORT_FORWARD`, `ROLLOUT`, `EVENTS`, `TOP`, `COPY`, `CONTEXT`, `NAMESPACE`, `HELM`.
  - `AZURE`: `LOGIN`, `ACCOUNT [LIST|SET]`, `GROUP`, `VM`, `STORAGE [LIST|UPLOAD|DOWNLOAD|DELETE]`, `AKS`, `ACR`, `WEBAPP`, `FUNCTION`, `KEYVAULT`.
  - `AWS`: `LOGIN` (`sso login`), `IDENTITY`, `S3 [LIST|COPY|SYNC|PRESIGN|REMOVE]`, `EC2`, `EKS`, `ECR`, `LAMBDA`, `LOGS`, `SECRETS`, `SSM`, `CFN`/`STACK`.
  - Unified **`/JSON`** output across all four verbs, cloud `COPY` for `s3://` and `az://`, and `SHOW CONTAINER|KUBE|AZURE|AWS`.
- **Developer Tools (LLVM/Clang & VS Build Tools):** `CC`, `CXX`, `FORTRAN`, `MACRO`, `LINK`, `LIBRARY`, `DEBUG`, `MMS`, `RESOURCE`, `FORMAT`, `TIDY`, `CMS`, plus `ANALYZE /OBJECT` and `/PDB`.

### 5. Integrated `MONITOR` & `IRIS` Editor
- **`MONITOR`:** Real-time flicker-free performance dashboards (`SYSTEM`, `CPU`, `PROCESSES`, `DISK`, `PAGE`, `MODES`, `STATES`, `IO`, `ALL`) with `/INTERVAL`, `/COUNT`, `/SUMMARY`, `/RECORD`, and `/PLAYBACK`.
- **`IRIS` (EVE/EDT-style editor):** Adaptive full-width status bar (`CRLF`/`LF`, `[RO]`, `WRAP`, buffer index `[1/2]`, search hit count `[k/N]`), keybind hint strip, live resize, syntax tinting, matching brackets, trailing-whitespace markers, Win32 clipboard sync (`Ctrl+C`/`X`/`V`), interactive Replace (`Ctrl+H`), undo/redo, multi-buffer (`BUFFER`/`NEXT`), `.jou` crash-recovery journaling, external file-change warning on save, and headless `/SCRIPT` automation.

### 6. User Modules (`.wclmod` & Native DLL Plugins)
Extend WCL with your own commands—no core recompilation needed:
- **Script Modules (`.wclmod`):** Zero-compiler manifests mapping custom verbs to `.com`, `.bat`, `.cmd`, or `.ps1` files. Drop into `%LOCALAPPDATA%\WCL\modules\` to auto-load at startup.
- **Native DLL Plugins (ABI v1):** Include `src/include/wcl_module.h`, export `WclModule_Init`, compile with `clang -shared`, and load dynamically via `MODULE LOAD "myplugin.dll"`. See `examples/hello_mod.c`.

---

## Security & Engineering Quality

- **Zero `system()` or `_popen()` calls** anywhere in `src\`—all privileged/system helpers invoke executables directly via `CreateProcessA` with `CREATE_NO_WINDOW`.
- **Credential scrubbing** via `SecureZeroMemory` in `SET PASSWORD`.
- **Zero-warning LLVM/Clang build** with audited C heap allocations and balanced Win32 handle management.
- **455/455 automated regression tests passing** (`src\tests\regression.ps1`).
- **Clean modular architecture:** standalone translation units (`cloud.c`, `devtools.c`, `monitor.c`, `http_tools.c`, `interop.c`, `modules.c`, `daily.c`) with declarative `QualifierSpec` validation.

---

## Quick Start

### Build from Source
Requires LLVM `clang.exe` (in `C:\Program Files\LLVM\bin` or `PATH`):
```cmd
build.bat
```
or in PowerShell:
```powershell
.\build.ps1
```
Output: `build\wcl.exe` (built from the single source manifest `build\sources.txt`).

### Install
Install to `C:\Program Files\wcl\bin`, update system `PATH`, and add a Windows Terminal profile:
- Run `installer\install.bat` (or `installer\install.ps1` from an elevated PowerShell prompt).
- Portable deployment: copy `installer\wcl.exe` directly to any Windows or Server Core host.

### Run the Regression Suite
```powershell
powershell -ExecutionPolicy Bypass -File src\tests\regression.ps1
```

---

## Taste of WCL

```dcl
  Windows Command Language Shell
  WCL Version: 9.5-2026
  Copyright (C) PC/OpenSystems LLC.  All rights reserved.
  Type "HELP" for command descriptions or "LOGOUT" to return to Windows.

$ SHOW DEVICES /FULL
$ SHOW LICENSE
$ MONITOR SYSTEM /INTERVAL=1
$ IRIS config.ini
$ SOURCE "C:\VS\VC\Auxiliary\Build\vcvarsall.bat" x64
$ CC main.c /OPTIMIZE /DEBUG /EXECUTABLE=main.exe
$ KUBE GET pods /NAMESPACE=prod /JSON
$ AWS S3 LIST s3://my-bucket/ /REGION=us-east-1
$ PIPE SHOW TIME | TEE session.log | CLIPBOARD SET
$ MODULE LIST
$ LOGOUT
```

---

## Documentation

- **[User Guide](USER_GUIDE.md)** — Complete walkthrough, `wcl.ini` config, scripting, `IRIS`, `MONITOR`, and **Section 13: User Modules**.
- **[Command Reference](command-reference.md)** — Full syntax, qualifiers, and examples for every built-in verb.
- **[Native Module ABI](src/include/wcl_module.h)** & **[Sample DLL Plugin](examples/hello_mod.c)** — Build your own WCL extensions in C/C++.

---

## License

WCL is open-source software licensed under the [BSD 3-Clause License](LICENSE).
