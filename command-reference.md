# WCL Built-in Command Reference Manual

> **Windows Command Language (WCL)**  
> **Reference Version:** 9.5-2026  
> **Format:** Alphabetical Command Reference  

---

## Command Quick Index

| Command | Category | Summary |
| :--- | :--- | :--- |
| [ALLOCATE](#allocate) | Storage | Allocates or reserves a logical drive or volume. |
| [ANALYZE](#analyze) | System Diagnostics | Analyzes crash dumps, disk structures, PE images, object files, or PDB symbols. |
| [APPEND](#append) | File Operations | Appends source file contents to an existing destination file. |
| [ASSIGN](#assign) | Environment | Creates or assigns a process logical name equivalence. |
| [ATTACH](#attach) | Process Control | Attaches to and waits on an active `SPAWN/NOWAIT` subprocess. |
| [AUTHORIZE](#authorize) | Security | Displays or inspects user security attributes and UAF credentials. |
| [BACKUP](#backup) | Storage & Archive | Copies, archives, and verifies files and directory structures. |
| [CANCEL](#cancel) | Job Scheduling | Cancels an active background job or Windows scheduled task. |
| [CC](#cc--cxx) | Developer Tools | Compiles C source files via `clang.exe` or MSVC `cl.exe`. |
| [CHECKSUM](#checksum) | Security & Integrity | Computes cryptographic SHA-256 or MD5 hashes of files. |
| [CLOSE](#close) | File Channels | Closes an active I/O channel opened via `OPEN`. |
| [CMS](#cms) | Developer Tools | DECset CMS-style wrapper around `git.exe`. |
| [CONNECT](#connect) | Remote Management | Connects terminal to a remote node via SSH, RDP, or WinRM. |
| [CONTINUE](#continue) | Script Control | Resumes execution of a paused procedure or loop. |
| [CONVERT](#convert) | File Operations | Converts file record formats, line endings, or character encodings. |
| [COPY](#copy) | File Operations | Copies one or more files to a destination specification. |
| [CREATE](#create) | File Operations | Creates a new text file interactively or creates a directory. |
| [CXX](#cc--cxx) | Developer Tools | Compiles C++ source files via `clang++.exe` or MSVC `cl.exe`. |
| [DEALLOCATE](#deallocate) | Storage | Releases a device reference (companion to `ALLOCATE`). |
| [DEASSIGN](#deassign) | Environment | Removes a previously assigned logical name. |
| [DEBUG](#debug) | Developer Tools | Launches LLVM `lldb.exe` on an executable or PID. |
| [DEFINE](#define) | Environment | Associates an equivalence string with a logical name. |
| [DELETE](#delete) | File Operations | Removes files, directory structures, or process symbols. |
| [DIFFERENCE](#difference) | File Operations | Compares two text files and displays line-by-line differences. |
| [DIRECTORY](#directory) | File Operations | Lists files, directories, sizes, versions, and attributes. |
| [DISCONNECT](#disconnect) | Remote Management | Disconnects an active remote console or terminal session. |
| [DISMOUNT](#dismount) | Storage | Dismounts or unbinds a disk volume or mapped drive. |
| [DUMP](#dump) | File Operations | Displays binary file contents in formatted hexadecimal and ASCII. |
| [ERRORLOG](#errorlog) | System Diagnostics | Displays recent Windows System, Application, or Security event logs. |
| [EXIT](#exit) | Script Control | Terminates the current command procedure with an exit status code. |
| [FORMAT](#format) | Developer Tools | Formats C/C++ source files via `clang-format.exe`. |
| [FORTRAN](#fortran) | Developer Tools | Compiles Fortran source files via LLVM `flang.exe`. |
| [HELP](#help) | System Information | Displays interactive help topics and qualifier syntax descriptions. |
| [INITIALIZE](#initialize) | Storage | Formats a volume or initializes disk partition metadata. |
| [INQUIRE](#inquire) | Script Control | Interactively prompts the operator and sets a symbol. |
| [IRIS](#iris) | Text Editor | Launches the integrated full-screen text editor (DEC EVE clone). |
| [LIBRARY](#library) | Developer Tools | Manages static libraries via `llvm-lib.exe` or MSVC `lib.exe`. |
| [LICENSE](#license) | System Information | Displays live Windows OS activation and license status. |
| [LINK](#link) | Developer Tools | Links object files and libraries via `lld-link.exe` or MSVC `link.exe`. |
| [LOGOUT](#logout) | Shell Control | Terminates the interactive WCL session and returns to Windows. |
| [MACRO](#macro) | Developer Tools | Assembles x64 assembly files via `llvm-ml64.exe` or `ml64.exe`. |
| [MERGE](#merge) | File Operations | Merges two or more pre-sorted text files into one output file. |
| [MESSAGE](#message) | System Diagnostics | Translates a Win32 or status code into its message text. |
| [MMS](#mms) | Developer Tools | Runs build files via MSVC `nmake.exe` or `ninja.exe`. |
| [MONITOR](#monitor) | System Diagnostics | Displays real-time CPU, memory, and I/O utilization counters. |
| [MOUNT](#mount) | Storage | Mounts a volume or assigns a drive letter to a block device. |
| [OPEN](#open) | File Channels | Opens a file stream and assigns it to a logical channel name. |
| [PING](#ping) | Networking | Sends ICMP echo requests to verify remote node connectivity. |
| [PIPE](#pipe) | Shell Execution | Connects commands with standard I/O pipes and conditionals. |
| [PRINT](#print) | Spooling | Submits a document to the Windows Print Spooler queue. |
| [PRODUCT](#product) | Package Management | Queries installed software, MSI packages, or Windows updates. |
| [PURGE](#purge) | File Operations | Deletes superseded versions of files, preserving the latest. |
| [READ](#read) | File Channels | Reads a record from an open file channel into a DCL symbol. |
| [RECALL](#recall) | History & Editing | Recalls and re-executes previous command lines from history. |
| [REGISTRY](#registry) | System Administration | Views, edits, creates, deletes, and exports Windows Registry keys and values. |
| [RENAME](#rename) | File Operations | Renames or moves a file or directory. |
| [REPLY](#reply) | Operations | Broadcasts an administrative message or rings terminal bells. |
| [REQUEST](#request) | Operations | Sends an OPCOM-style operator request message (companion to `REPLY`). |
| [RESOURCE](#resource) | Developer Tools | Compiles Windows `.rc` resource scripts via `llvm-rc.exe` or `rc.exe`. |
| [RUN](#run) | Process Control | Launches an external binary executable. |
| [SEARCH](#search) | File Operations | Searches files or standard input for text strings. |
| [SET](#set) | Environment | Sets shell options, prompt, verification, host, or clock time. |
| [SHOW](#show) | System Information | Displays reports on system, process, device, and network status. |
| [SHUTDOWN](#shutdown) | Operations | Initiates controlled system shutdown, restart, or power-off. |
| [SORT](#sort) | File Operations | Sorts records from an input file into an output file. |
| [SPAWN](#spawn) | Process Control | Forks execution into a Win32 subprocess and waits for completion. |
| [START](#start) | Subsystem Control | Starts a Windows service or print/batch queue. |
| [STOP](#stop) | Process Control | Terminates an identified process by image name or PID. |
| [SUBMIT](#submit) | Job Scheduling | Enqueues a `.COM` script into the Windows Task Scheduler. |
| [SYNCHRONIZE](#synchronize) | Process Control | Waits for completion of a scheduled batch job. |
| [TIDY](#tidy) | Developer Tools | Runs static analysis on C/C++ files via `clang-tidy.exe`. |
| [TYPE](#type) | File Operations | Displays the text contents of one or more files. |
| [UNLOCK](#unlock) | File Operations | Clears stale file locks or closes abandoned file handles. |
| [WAIT](#wait) | Script Control | Delays procedure execution for a specified time interval. |
| [WRITE](#write) | File Channels | Writes text or symbol values to standard output or a channel. |

---

## Detailed Command Specifications

---

### ALLOCATE
**Syntax:** `ALLOCATE device-name [logical-name]`  
**Summary:** Reserves a logical device or volume.  
* **Qualifiers:**  
  * `/GENERIC` — Allocates any available device of the requested class.  
* **Windows Mapping:** Validates local drive letter availability and mounts.  
* **Example:**  
  ```dcl
  $ ALLOCATE E:
  ```

---

### ANALYZE
**Syntax:** `ANALYZE [/CRASH] [/SYSTEM] [/DISK=drive]`  
**Summary:** Inspects system crash dump files, disk integrity, or memory structures.  
* **Qualifiers:**  
  * `/CRASH` — Scans `%SystemRoot%\MEMORY.DMP` and Minidumps.  
  * `/DISK=drive` — Inspects volume geometry and NTFS cluster health.  
  * `/SYSTEM` — Analyzes kernel architecture and OS builds.  
* **Example:**  
  ```dcl
  $ ANALYZE /CRASH
  $ ANALYZE /DISK=C:
  ```

---

### APPEND
**Syntax:** `APPEND source-spec destination-spec`  
**Summary:** Appends the contents of one or more source files to the end of a destination file.  
* **Qualifiers:**  
  * `/LOG` — Reports each file appended.  
  * `/CONFIRM` — Prompts for confirmation before appending.  
* **Example:**  
  ```dcl
  $ APPEND log1.txt combined.txt /LOG
  ```

---

### ASSIGN / DEFINE
**Syntax:** `ASSIGN equivalence-string logical-name`  
**Syntax:** `DEFINE logical-name equivalence-string`  
**Summary:** Maps a logical name to a path or string definition.  
* **Qualifiers:**  
  * `/SYSTEM` — Sets system-level equivalence.  
  * `/PROCESS` — Sets process-level equivalence (default).  
* **Example:**  
  ```dcl
  $ DEFINE TOOLS C:\Tools\Bin
  $ DIRECTORY TOOLS:
  ```

---

### ATTACH
**Syntax:** `ATTACH [entry-id | command-name]`  
**Summary:** Attaches to and waits on an active `SPAWN/NOWAIT` subprocess.  
* **Behavior:** Connects to the matching background job (or the first active job if omitted), waits for completion, and prints the exit status.
* **Example:**  
  ```dcl
  $ SPAWN/NOWAIT "ping -n 5 localhost"
  $ ATTACH 1
  ```

---

### AUTHORIZE
**Syntax:** `AUTHORIZE [username] [/FULL] [/USER=username]`  
**Summary:** Displays OpenVMS User Authorization File (UAF) security records mapped to Windows accounts.  
* **Qualifiers:**  
  * `/FULL` — Displays extended password policy, security privileges, and UIC.  
  * `/USER=name` — Selects target Windows user account.  
* **Example:**  
  ```dcl
  $ AUTHORIZE /FULL
  $ AUTHORIZE Administrator
  ```

---

### BACKUP
**Syntax:** `BACKUP input-spec output-spec`  
**Summary:** Comprehensive backup, archiving, and verification utility.  
* **Qualifiers:**  
  * `/INCREMENTAL` — Copies only files with the archive attribute set.  
  * `/RECORD` — Clears archive bits after successful backup.  
  * `/COMPARE` or `/VERIFY` — Verifies destination files against sources.  
  * `/SAVE_SET` — Packages output directory as a backup archive.  
  * `/LOG` — Displays progress for every file backed up.  
  * `/CONFIRM` — Prompts before backing up each file.  
  * `/DRYRUN` — Previews backup operations without writing files.  
* **Example:**  
  ```dcl
  $ BACKUP C:\Source\*.* D:\Backup\ /INCREMENTAL /RECORD /LOG
  $ BACKUP C:\Source\*.* D:\Backup\ /COMPARE
  ```

---

### CANCEL
**Syntax:** `CANCEL entry-id|task-name [/CONFIRM] [/DRYRUN]`  
**Summary:** Cancels a WCL background job or Windows scheduled task.  
* **Qualifiers:**  
  * `/CONFIRM` — Prompts interactively before cancelling.  
  * `/DRYRUN` — Previews cancellation without terminating jobs or deleting tasks.  
* **Example:**  
  ```dcl
  $ CANCEL 1 /DRYRUN
  $ CANCEL WCL_NightlyBackup /CONFIRM
  ```

---

### CHECKSUM
**Syntax:** `CHECKSUM file-spec [/ALGORITHM=SHA256|MD5] [/LOG]`  
**Summary:** Computes cryptographic hashes and stores the result in the `$CHECKSUM` symbol.  
* **Qualifiers:**  
  * `/ALGORITHM=type` — Selects cryptographic hash algorithm (default: `SHA256`).  
  * `/LOG` — Prints the hash output to console.  
* **Example:**  
  ```dcl
  $ CHECKSUM wcl.exe /ALGORITHM=SHA256 /LOG
  $ WRITE SYS$OUTPUT "Hash: " + $CHECKSUM
  ```

---

### CLOSE
**Syntax:** `CLOSE channel-name [/DISPOSITION=KEEP|DELETE]`  
**Summary:** Closes an open I/O channel.  
* **Qualifiers:**  
  * `/DISPOSITION=DELETE` — Deletes the underlying file upon closure.  
  * `/DISPOSITION=KEEP` — Preserves the file (default).  
* **Example:**  
  ```dcl
  $ CLOSE DATA_FILE
  $ CLOSE TEMP_STREAM /DISPOSITION=DELETE
  ```

---

### COMPRESS
**Syntax:** `COMPRESS file-spec [/ZIP=archive.zip] [/NTFS] [/LOG] [/CONFIRM] [/DRYRUN]`  
**Summary:** Compresses files into zip archives or applies transparent NTFS file-system compression.  
* **Qualifiers:**  
  * `/ZIP=archive.zip` — Creates or adds files to a specified ZIP archive.  
  * `/NTFS` — Applies native NTFS file compression on the target file.  
  * `/LOG` — Displays progress messages as each file is compressed.  
  * `/CONFIRM` — Prompts before compressing each target.  
  * `/DRYRUN` — Previews compression without altering files on disk.  
* **Example:**  
  ```dcl
  $ COMPRESS logs\*.log /ZIP=logs_archive.zip /LOG
  $ COMPRESS database.mdf /NTFS
  ```

---

### CONNECT
**Syntax:** `CONNECT host [/SSH] [/RDP] [/WINRM] [/PORT=port] [/USER=user] [/KEY=keyfile]`  
**Summary:** Initiates remote terminal or desktop connections.  
* **Qualifiers:**  
  * `/SSH` — Launches OpenSSH client connection (default).  
  * `/RDP` — Dispatches Remote Desktop Client (`mstsc.exe`).  
  * `/WINRM` — Connects via Windows Remote Shell (`winrs.exe`).  
  * `/PORT=p` — Custom TCP port number.  
  * `/USER=u` — Username for authentication.  
  * `/KEY=k` — Private key file path.  
  * `/DRYRUN` — Previews connection string without launching.  
* **Example:**  
  ```dcl
  $ CONNECT server01.corp /SSH /USER=admin /PORT=2222
  $ CONNECT workstation05 /RDP
  ```

---

### COPY
**Syntax:** `COPY source-spec destination-spec`  
**Summary:** Copies local files or downloads remote HTTP/HTTPS/FTP network resources directly to target directories.  
* **Qualifiers:**  
  * `/CONFIRM` — Prompts for approval before each file copy or download.  
  * `/LOG` — Displays progress messages and byte counts.  
  * `/DRYRUN` — Previews the copy or download action without modifying disks.  
* **Example:**  
  ```dcl
  $ COPY *.c backup\ /LOG
  $ COPY data.txt archive.txt /CONFIRM
  $ COPY https://raw.githubusercontent.com/curl/curl/master/README.md curl_readme.txt /LOG
  $ COPY https://example.com/dist/package.zip [.DOWNLOADS]
  ```

---

### CREATE
**Syntax:** `CREATE [file-spec | dir-spec]`  
**Summary:** Interactively creates a new text file from console input or creates a directory.  
* **Qualifiers:**  
  * `/DIRECTORY` — Creates a directory instead of a file.  
  * `/LOG` — Confirms creation.  
  * `/CONFIRM` — Prompts before directory creation.  
* **Example:**  
  ```dcl
  $ CREATE /DIRECTORY [.BUILD.OBJ]
  $ CREATE notes.txt
  (Type lines, end with Ctrl+Z)
  ```

---

### DEALLOCATE
**Syntax:** `DEALLOCATE device [/ALL] [/DRYRUN]`  
**Summary:** Releases a device reference (companion to `ALLOCATE`).  
* **Windows Mapping:** Verifies the drive letter is present and reports that no exclusive device lease was held.
* **Example:**  
  ```dcl
  $ DEALLOCATE E: /DRYRUN
  ```

---

### DELETE
**Syntax:** `DELETE file-spec`  
**Summary:** Deletes one or more files or process symbols.  
* **Qualifiers:**  
  * `/SYMBOL` — Deletes a symbol name instead of a file (`DELETE/SYMBOL name`).  
  * `/CONFIRM` — Prompts before deleting each file.  
  * `/LOG` — Reports each deleted file.  
  * `/DRYRUN` — Previews deletion without touching disk.  
* **Example:**  
  ```dcl
  $ DELETE *.tmp;* /LOG /CONFIRM
  $ DELETE /SYMBOL MY_VAR
  ```

---

### DECRYPT
**Syntax:** `DECRYPT input-file [output-file] [/KEY=key] [/DPAPI] [/LOG] [/CONFIRM] [/DRYRUN]`  
**Summary:** Decrypts files protected by WCL `ENCRYPT` using 256-bit AES or Windows DPAPI.  
* **Qualifiers:**  
  * `/KEY=passphrase` — Secret decryption passphrase used to derive the 256-bit AES key.  
  * `/OUTPUT=file` — Explicit output file destination (defaults to stripping `.enc`).  
  * `/DPAPI` — Uses Windows Data Protection API (machine/user identity).  
  * `/LOG` — Reports decrypted file metrics and byte sizes.  
  * `/CONFIRM` — Prompts before decrypting.  
  * `/DRYRUN` — Previews action without creating decrypted files.  
* **Example:**  
  ```dcl
  $ DECRYPT secret_backup.enc /KEY="CorpPass2026" /LOG
  $ DECRYPT tokens.enc /DPAPI
  ```

---

### DIFFERENCE
**Syntax:** `DIFFERENCE file1 file2 [/OUTPUT=out]`  
**Summary:** Compares two text files line by line and highlights differences.  
* **Qualifiers:**  
  * `/OUTPUT=file` — Redirects difference listing to a file.  
* **Example:**  
  ```dcl
  $ DIFFERENCE config.old config.new
  ```

---

### DIRECTORY
**Syntax:** `DIRECTORY [file-spec]`  
**Summary:** Displays directory listings with OpenVMS formatting and Windows metrics.  
* **Qualifiers:**  
  * `/FULL` — Comprehensive listing including version, sizes, dates, and attributes.  
  * `/SIZE` — Displays allocated file sizes in KB/MB.  
  * `/DATE` — Shows modification and creation timestamps.  
  * `/SECURITY` — Shows file ownership and Windows ACLs.  
  * `/OUTPUT=file` — Redirects output to a file.  
  * `/PAGE` — Paginates output screen by screen.  
* **Example:**  
  ```dcl
  $ DIRECTORY /SIZE /DATE
  $ DIRECTORY /FULL src\*.c
  ```

---

### DUMP
**Syntax:** `DUMP file-spec [/HEX] [/ASCII] [/RECORDS=count]`  
**Summary:** Displays file contents in formatted hex and ASCII representations.  
* **Qualifiers:**  
  * `/RECORDS=n` — Dumps only the first $n$ 512-byte blocks.  
* **Example:**  
  ```dcl
  $ DUMP kernel32.dll /RECORDS=2
  ```

---

### ERRORLOG
**Syntax:** `ERRORLOG [/SYSTEM] [/APPLICATION] [/SECURITY] [/COUNT=n]`  
**Summary:** Displays recent Windows Event Log error records.  
* **Qualifiers:**  
  * `/SYSTEM` — Reads Windows System log (default).  
  * `/APPLICATION` — Reads Application event log.  
  * `/COUNT=n` — Number of recent records to display (default: 10).  
* **Example:**  
  ```dcl
  $ ERRORLOG /SYSTEM /COUNT=5
  ```

---

### ENCRYPT
**Syntax:** `ENCRYPT input-file [output-file] [/KEY=key] [/DPAPI] [/LOG] [/CONFIRM] [/DRYRUN]`  
**Summary:** Encrypts sensitive files using 256-bit AES authenticated stream or Windows DPAPI.  
* **Qualifiers:**  
  * `/KEY=passphrase` — Secret encryption passphrase used to derive 256-bit AES key.  
  * `/OUTPUT=file` — Explicit output file destination (defaults to `input-file.enc`).  
  * `/DPAPI` — Uses Windows Data Protection API tied to Windows user credentials.  
  * `/LOG` — Reports encrypted file metrics and sizes.  
  * `/CONFIRM` — Prompts before encrypting.  
  * `/DRYRUN` — Previews action without creating encrypted files.  
* **Example:**  
  ```dcl
  $ ENCRYPT credentials.txt /KEY="SuperSecretKey!" /LOG
  $ ENCRYPT api_token.json /DPAPI
  ```

---

### EXPAND
**Syntax:** `EXPAND archive.zip [/DESTINATION=dir] [/NTFS] [/LOG] [/CONFIRM] [/DRYRUN]`  
**Summary:** Extracts ZIP archives into a target directory or decompresses NTFS files.  
* **Qualifiers:**  
  * `/DESTINATION=path` — Specifies output extraction folder (defaults to current directory).  
  * `/NTFS` — Removes NTFS compression from target file.  
  * `/LOG` — Reports each extracted file.  
  * `/CONFIRM` — Prompts before extracting files.  
  * `/DRYRUN` — Previews archive contents without writing files to disk.  
* **Example:**  
  ```dcl
  $ EXPAND release.zip /DESTINATION=C:\Deploy /LOG
  $ EXPAND database.mdf /NTFS
  ```

---

### HELP
**Syntax:** `HELP [topic]`  
**Summary:** Interactive DEC-style help subsystem.  
* **Example:**  
  ```dcl
  $ HELP
  $ HELP BACKUP
  $ HELP SHOW SYSTEM
  ```

---

### INQUIRE
**Syntax:** `INQUIRE symbol [prompt]`  
**Summary:** Prompts the user interactively and sets a process symbol to the response.  
* **Qualifiers:**  
  * `/NOPUNCTUATION` — Suppresses the default trailing colon `:`.  
* **Example:**  
  ```dcl
  $ INQUIRE TARGET_IP "Enter destination node"
  $ WRITE SYS$OUTPUT "Target selected: " + TARGET_IP
  ```

---

### IRIS
**Syntax:** `IRIS [file-spec] [/READONLY] [/OUTPUT=out]`  
**Summary:** Full-screen visual text editor clone of DEC EVE / TPU.  
* **Qualifiers:**  
  * `/READONLY` — Opens file in read-only view mode.  
  * `/OUTPUT=out` — Saves buffer under another filename.  
* **Key Bindings:**  
  * `Ctrl+B` — Command Prompt (`Command: `)  
  * `Ctrl+S` — Save  
  * `Ctrl+Z` — Save & Exit  
  * `Ctrl+Q` — Quit without saving  
  * `Ctrl+G` — Help  
* **Example:**  
  ```dcl
  $ IRIS main.c
  ```

---

### LICENSE
**Syntax:** `LICENSE [STATUS|LIST] [/FULL|/BRIEF] [/NOOUTPUT]`  
**Summary:** Displays live Windows OS activation and license status (standalone verb equivalent to `SHOW LICENSE`).  
* **Qualifiers:**  
  * `/FULL` — Includes licensing channel, edition mask, masked partial product key, assigned processors, and CPU architecture.  
  * `/BRIEF` — Prints only the license status summary table.  
  * `/NOOUTPUT` — Suppresses output.  
* **Example:**  
  ```dcl
  $ LICENSE
  $ LICENSE STATUS /FULL
  ```

---

### MERGE
**Syntax:** `MERGE input-file1 input-file2 [input-fileN...] output-file [/NODUPLICATES] [/LOG] [/DRYRUN]`  
**Summary:** Performs a k-way merge of two or more pre-sorted text files (companion to `SORT`).  
* **Qualifiers:**  
  * `/NODUPLICATES` — Suppresses consecutive duplicate records.  
  * `/LOG` — Reports total merged record count.  
  * `/DRYRUN` — Previews the merge target without creating the output file.  
* **Example:**  
  ```dcl
  $ MERGE part1.txt part2.txt combined.txt /NODUPLICATES /LOG
  ```

---

### MESSAGE
**Syntax:** `MESSAGE [status-code]`  
**Summary:** Translates a decimal or `0x`-hex Win32 status code into its system message text. Defaults to the current `$STATUS` / last Win32 error value when omitted.  
* **Example:**  
  ```dcl
  $ MESSAGE 0
  $ MESSAGE 0x5
  ```

---

### MONITOR
**Syntax:** `MONITOR [class[,...]] [/qualifiers]`  
**Summary:** Displays real-time dynamic system performance counters authentic to OpenVMS MONITOR.  
* **Classes:**
  * `SYSTEM` — Real-time system performance overview dashboard (default)
  * `CPU` (or `CPUS`) — Multiprocessor per-core utilization and mode breakdown
  * `PROCESSES` — Top active process resource consumers
  * `DISK` (or `DISKS`) — Disk capacity, utilization, and volume statistics
  * `PAGE` (or `PAGING` / `MEMORY`) — Physical memory, commit limits, cache, and page fault rates
  * `MODES` — Processor execution modes (Kernel, User, Idle, Interrupt)
  * `STATES` — Process scheduler states (CUR, COM, LEF, HIB, MWAIT, SUSP)
  * `IO` — Direct and buffered I/O operation rates
  * `ALL` — Tabular summary of all system metrics
* **Qualifiers:**  
  * `/INTERVAL=s` — Refresh and collection interval in seconds (default: 3).  
  * `/COUNT=n` — Number of display iterations (default: continuous in interactive console; 1 in batch/pipeline).  
  * `/CURRENT` — Displays current interval statistics with horizontal bar graphs (default).  
  * `/AVERAGE` — Displays cumulative session average statistics.  
  * `/MINIMUM` — Displays minimum observed statistics.  
  * `/MAXIMUM` — Displays maximum peak statistics.  
  * `/ALL` — Displays structured statistical table with CUR, AVE, MIN, MAX columns.  
  * `/TOPCPU` — (PROCESSES class) Sorts top processes by CPU utilization (default).  
  * `/TOPFAULT` — (PROCESSES class) Sorts top processes by page fault rate.  
  * `/TOPDIO` — (PROCESSES class) Sorts top processes by Direct I/O rate.  
  * `/TOPBIO` — (PROCESSES class) Sorts top processes by Buffered I/O rate.  
  * `/OUTPUT=filespec` — Directs monitor output to a report file.  
  * `/RECORD=filespec` — Records live performance frames to a log file.  
  * `/PLAYBACK=filespec` — Replays previously recorded performance data from a file.  
  * `/SUMMARY` — Outputs cumulative statistical summary report at session completion.  
  * `/NODISPLAY` — Suppresses terminal screen output (used with `/RECORD` or `/OUTPUT`).  
  * `/COMMENT="text"` — Annotates the monitor session with header text.  
  * `/VIEWING_TIME=s` — Sets monitoring session duration in seconds.  
  * `/DRYRUN` — Previews monitor session configuration without sampling.  
  * `/CONFIRM` — Prompts interactively before starting monitor session.  
* **Interactive Navigation Keys:**  
  * `Q` / `ESC` / `Ctrl+C` — Quit monitor and return to DCL prompt.  
  * `Space` — Force immediate screen refresh.  
  * `S` — Switch to SYSTEM view.  
  * `C` — Switch to CPU view.  
  * `P` — Switch to PROCESSES view.  
  * `D` — Switch to DISK view.  
  * `M` — Switch to PAGE / MEMORY view.  
  * `O` — Switch to MODES view.  
  * `T` — Switch to STATES view.  
  * `I` — Switch to IO view.  
  * `A` — Switch to ALL view.  
* **Examples:**  
  ```dcl
  $ MONITOR
  $ MONITOR CPU /INTERVAL=1 /COUNT=10
  $ MONITOR PROCESSES /TOPCPU /INTERVAL=2
  $ MONITOR /RECORD=SYS_PERF.DAT /INTERVAL=1 /COUNT=5
  $ MONITOR /PLAYBACK=SYS_PERF.DAT /INTERVAL=1
  $ MONITOR /OUTPUT=MONITOR_REPORT.TXT /SUMMARY /COUNT=3
  ```

---

### MOUNT / DISMOUNT
**Syntax:** `MOUNT drive-letter /DEVICE=path`  
**Syntax:** `DISMOUNT drive-letter`  
**Summary:** Mounts or unmounts Windows drives and volume links.  
* **Example:**  
  ```dcl
  $ MOUNT X: /DEVICE=\\server\share
  $ DISMOUNT X:
  ```

---

### OPEN / READ / WRITE
**Syntax:** 
* `OPEN[/READ][/WRITE|/APPEND] channel file-spec`  
* `OPEN[/READ][/WRITE] /NETWORK channel host:port`  
* `READ channel destination-symbol`  
* `WRITE channel-or-SYS$OUTPUT data`  
* `CLOSE channel [/DISPOSITION=KEEP|DELETE]`  

**Summary:** Record and network stream I/O operations on file channels and TCP sockets.  
* **Qualifiers for OPEN:**  
  * `/READ` — Opens file or socket for reading (default).  
  * `/WRITE` — Creates or truncates file, or connects socket for writing.  
  * `/APPEND` — Opens file for appending records.  
  * `/NETWORK` or `/SOCKET` — Connects to a remote TCP socket stream (`host:port`).  
* **Example:**  
  ```dcl
  $ OPEN/READ IN_FILE data.txt
  $ READ IN_FILE LINE
  $ WRITE SYS$OUTPUT "Read: " + LINE
  $ CLOSE IN_FILE

  $ ! TCP Socket Stream Communication
  $ OPEN/WRITE /NETWORK HTTP_SOCK "api.example.com:80"
  $ WRITE HTTP_SOCK "GET / HTTP/1.1"
  $ WRITE HTTP_SOCK "Host: api.example.com"
  $ WRITE HTTP_SOCK ""
  $ READ HTTP_SOCK RESPONSE
  $ WRITE SYS$OUTPUT "Server Response: " + RESPONSE
  $ CLOSE HTTP_SOCK
  ```

---

### PIPE
**Syntax:** `[PIPE] command-1 | command-2 [ | command-3 ... ]`  
**Summary:** Executes pipelined DCL commands with standard I/O redirection. Bare pipelines (e.g., `DIRECTORY | WC`) work directly without the `PIPE` prefix, and per-stage qualifiers are preserved.  
* **Operators:**  
  * `|` — Connects standard output of stage $N$ to standard input of stage $N+1$.  
  * `;` — Sequential command execution.  
  * `&&` — Conditional execution on success.  
  * `||` — Conditional execution on failure.  
* **Example:**  
  ```dcl
  $ PIPE SHOW SYSTEM | SEARCH SYS$INPUT wcl
  $ PIPE SHOW USERS | TYPE SYS$INPUT /TAIL=5
  ```

---

### PURGE
**Syntax:** `PURGE [file-spec] [/KEEP=n] [/LOG] [/CONFIRM] [/DRYRUN]`  
**Summary:** Deletes older versions of files, retaining only the $n$ highest versions.  
* **Qualifiers:**  
  * `/KEEP=n` — Number of latest versions to keep (default: 1).  
  * `/LOG` — Lists purged files.  
  * `/CONFIRM` — Prompts before deleting each file.  
  * `/DRYRUN` — Previews purged files without deletion.  
* **Example:**  
  ```dcl
  $ PURGE *.txt /KEEP=2 /LOG
  ```

---

### RECALL
**Syntax:** `RECALL [command-number | prefix-string | /ALL | /PAGE | /ERASE]`  
**Summary:** Recalls and displays or executes previous command lines from the persistent interactive history buffer.  
* **Qualifiers & Arguments:**  
  * `command-number` — Recalls and re-executes the command at the given index (e.g. `RECALL 1`).  
  * `prefix-string` — Recalls and executes the most recent command beginning with that string (e.g. `RECALL DIR`).  
  * `/ALL` — Displays all remembered command lines with their numerical indices.  
  * `/PAGE` — Displays remembered commands with terminal pagination.  
  * `/ERASE` — Clears the active history memory buffer.  
* **Example:**  
  ```dcl
  $ RECALL /ALL
  $ RECALL 4
  $ RECALL SHOW
  ```

---

### REGISTRY
**Syntax:** 
* `REGISTRY SHOW [key-path] [/VALUE=name] [/VALUES] [/PAGE]`
* `REGISTRY SET <key-path> /VALUE=name /DATA=data [/TYPE=SZ|DWORD|EXPAND_SZ] [/LOG] [/CONFIRM] [/DRYRUN]`
* `REGISTRY CREATE <key-path> [/LOG] [/DRYRUN]`
* `REGISTRY DELETE <key-path> [/VALUE=name] [/TREE] [/CONFIRM] [/DRYRUN] [/LOG]`
* `REGISTRY EXPORT <key-path> <file.reg> [/LOG] [/DRYRUN]`
* `REGISTRY IMPORT <file.reg> [/LOG] [/CONFIRM] [/DRYRUN]`

**Summary:** Views, creates, edits, deletes, exports, and imports Windows Registry keys and values with authentic OpenVMS DCL grammar and safety controls.

* **Root Hive Aliases:**
  * `HKLM` — `HKEY_LOCAL_MACHINE`
  * `HKCU` — `HKEY_CURRENT_USER`
  * `HKCR` — `HKEY_CLASSES_ROOT`
  * `HKU` — `HKEY_USERS`
  * `HKCC` — `HKEY_CURRENT_CONFIG`

* **Qualifiers:**
  * `/VALUE=name` — Specifies the value entry name to query, set, or delete.
  * `/VALUES` — Lists all value entries under the specified key with types and data.
  * `/DATA=string` — Value data to write (supports strings, decimal integers, or hex with `0x`).
  * `/TYPE=SZ|DWORD|EXPAND_SZ` — Registry value type (default: `SZ`).
  * `/TREE` — Recursively deletes a registry subkey hierarchy.
  * `/PAGE` — Paginates output when viewing keys or values.
  * `/LOG` — Displays status confirmation on modifications.
  * `/CONFIRM` — Prompts the operator before creating, setting, deleting, or importing.
  * `/DRYRUN` — Previews registry modifications without changing system state.

* **Example:**
  ```dcl
  $ REGISTRY SHOW "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion" /VALUE="ProductName"
  $ REGISTRY SHOW HKCU\Software\AppData /VALUES
  $ REGISTRY CREATE HKCU\Software\MyCompany\MyApp /LOG
  $ REGISTRY SET HKCU\Software\MyCompany\MyApp /VALUE="LogLevel" /DATA=2 /TYPE=DWORD /LOG
  $ REGISTRY DELETE HKCU\Software\MyCompany\MyApp /TREE /CONFIRM /LOG
  $ REGISTRY EXPORT HKCU\Software\MyCompany myapp.reg /LOG
  $ REGISTRY IMPORT myapp.reg /CONFIRM /LOG
  ```

---

### RENAME
**Syntax:** `RENAME source-spec destination-spec`  
**Summary:** Renames or moves files and directories.  
* **Qualifiers:**  
  * `/LOG` — Confirms rename operation.  
  * `/CONFIRM` — Prompts before rename.  
* **Example:**  
  ```dcl
  $ RENAME oldname.txt newname.txt /LOG
  ```

---

### REQUEST
**Syntax:** `REQUEST message-text [/TO=target] [/BELL]`  
**Summary:** Displays an OPCOM-style operator request message (companion to `REPLY`).  
* **Qualifiers:**  
  * `/TO=target` — Names the target operator group (default: `OPERATORS`).  
  * `/BELL` — Emits a console bell alert.  
* **Example:**  
  ```dcl
  $ REQUEST "Backup tape ready" /TO=OPS /BELL
  ```

---

### SEARCH (alias: GREP)
**Syntax:** `SEARCH [file-spec] pattern` (or `GREP [file-spec] pattern`)  
**Summary:** Searches files or `SYS$INPUT` (piped stdin) for lines matching a literal or regular-expression pattern. Omitting `file-spec` reads from piped stdin automatically and suppresses the summary footer.  
* **Qualifiers:**  
  * `/EXACT` — Case-sensitive matching (default: case-insensitive).  
  * `/REGEX` — Enables regular-expression matching (`.`, `^`, `$`, `*`, `+`, `?`, `[abc]`, `[^abc]`, `[a-z]`, `\d`, `\w`, `\s`).  
  * `/INVERT` | `/MATCH=NOR` — Outputs non-matching lines.  
  * `/BEFORE=n` — Displays `n` lines of leading context before each match.  
  * `/AFTER=n` — Displays `n` lines of trailing context after each match.  
  * `/CONTEXT=n` — Displays `n` lines before and after each match.  
  * `/COUNT` — Prints only the count of matching lines per file.  
  * `/FILES` — Prints only the names of files containing at least one match.  
  * `/ONLY_MATCH` — Prints only the matched substring(s) per line.  
  * `/RECURSIVE` — Recursively scans subdirectories matching the file pattern.  
  * `/NUMBERS` — Displays source line numbers.  
  * `/HEADING` | `/NOHEADING` — Forces or suppresses file header banners.  
  * `/SKIP=n` | `/LIMIT=n` — Skips or caps displayed matching records.  
  * `/SUMMARY` | `/NOSUMMARY` | `/QUIET` — Controls the summary footer (`Found N matching record(s).`).  
  * `/OUTPUT=file` — Redirects match results from one exact input file to a file.  
* **Example:**  
  ```dcl
  $ SEARCH *.c "CreateProcess" /NUMBERS
  $ DIRECTORY | SEARCH .EXE
  $ SEARCH app.log "err[0-9]+" /REGEX /CONTEXT=2
  $ DIRECTORY | GREP .EXE
  $ SEARCH *.c "TODO" /RECURSIVE /COUNT
  ```

---

### SET
**Syntax:** `SET option [arguments...]`  
**Summary:** Modifies session attributes and control parameters.  
* **Subcommands:**  
  * `SET DEFAULT path` — Changes working directory.  
  * `SET PROMPT "text"` — Changes command line prompt.  
  * `SET NOON` / `SET ON` — Controls abort-on-error behavior in scripts.  
  * `SET VERIFY` / `SET NOVERIFY` — Toggles script line echoing.  
  * `SET TIME /SYNC` — Synchronizes system clock via Windows Time service.  
  * `SET HOST hostname` — Alias for `CONNECT hostname`.  
  * `SET FILE file-spec [/PROTECTION=(S:...,O:...,G:...,W:...)] [/COMPRESS|/NOCOMPRESS] [/LOG]` — Sets file permissions, NTFS compression, or access control.  
  * `SET PROCESS [/PRIORITY=NORMAL|HIGH|IDLE|REALTIME] [/AFFINITY=mask] [/SUSPEND|/RESUME] [/IDENTIFICATION=pid | name]` — Controls process priority, core affinity, and scheduling state.  
  * `SET TERMINAL [/WIDTH=col] [/PAGE=lines] [/TITLE="text"] [/WRAP|/NOWRAP]` — Configures console buffer width, window title, page size, and autowrap.  
  * `SET PASSWORD [username] [/NEW="pwd"] [/GENERATE] [/DOMAIN=dom] [/LOG]` — Sets account password, prompts masked interactively, or generates cryptographically secure passwords.  
  * `SET SECURITY file /ACL="user:perm" [/CONFIRM] [/DRYRUN]` (alias: `SET PROTECTION`) — Grants NTFS ACL permissions via `icacls`.  
  * `SET NETWORK adapter ENABLE|DISABLE [/CONFIRM] [/DRYRUN]` — Enables or disables a Windows network adapter via `netsh`.  
  * `SET QUEUE|ENTRY name-or-id [ENABLE|DISABLE|HOLD|RELEASE] [/PRIORITY=n] [/CONFIRM] [/DRYRUN]` — Enables/disables WCL scheduled tasks via `schtasks` or updates active background job priority.  
  * `SET SYMBOL name value [/DRYRUN]` — Defines or updates a process symbol.  
  * `SET KEY key-name definition [/DRYRUN]` — Stores a console key binding as a `WCL$KEY_<name>` logical.  
* **Example:**  
  ```dcl
  $ SET DEFAULT E:\Github\WCL
  $ SET PROMPT "VMS$ "
  $ SET TERMINAL /TITLE="Production Shell" /WRAP
  $ SET FILE data.txt /PROTECTION=(S:RWED,O:RWED,G:RE,W:RE) /LOG
  $ SET SECURITY report.txt /ACL="Users:RX" /CONFIRM
  $ SET NETWORK "Ethernet" DISABLE /DRYRUN
  $ SET QUEUE WCL_Task DISABLE /DRYRUN
  $ SET ENTRY 1 /PRIORITY=10
  $ SET SYMBOL MY_FLAG TRUE
  $ SET KEY F5 "SHOW SYSTEM"
  $ SET PROCESS /PRIORITY=HIGH /IDENTIFICATION=1420
  $ SET PASSWORD /GENERATE
  $ SET PASSWORD admin /NEW="P@ssw0rd2026!" /LOG
  $ SET TIME /SYNC
  ```

---

### SHOW
**Syntax:** `SHOW item [sub-options...]`  
**Summary:** Primary query command for system status and environment state.  

| Subcommand | Information Displayed |
| :--- | :--- |
| `SHOW AUDIT` | Windows Security event log availability and audit policies. |
| `SHOW CLUSTER` | Windows Domain and Active Directory membership. |
| `SHOW CPU` | Processor topology, cores, sockets, affinity, and load. |
| `SHOW DEFAULT` | Current working drive and directory path. |
| `SHOW DEVICES` | Mounted disk drives, file system types, and capacity. |
| `SHOW DUMP_OPTIONS` | Windows crash dump configuration and registry settings. |
| `SHOW ERRORLOG` | Recent critical event log entries. |
| `SHOW INTRUSION` | Authentic Intrusion Detection Database table mapped to Windows failed logons (Event ID 4625). |
| `SHOW LICENSE` | Live Windows OS activation status (via CIM `SoftwareLicensingProduct`), licensing channel, masked partial product key, edition, and allocated cores. |
| `SHOW LOGICAL` | Process and system logical name tables. |
| `SHOW MEMORY` | Physical RAM, paging file usage, commit charges, and cache. |
| `SHOW NETWORK` | Network adapter addresses, IPv4/IPv6 status, gateways, DNS. |
| `SHOW PRINTER` | Print Spooler queues, driver models, and port mappings. |
| `SHOW PROCESS` | Current shell process ID, handles, threads, and memory. |
| `SHOW PROTECTION` | Default ACL inheritance and current directory rights. |
| `SHOW QUEUE` | Windows services and print spooler batch queues. |
| `SHOW QUOTA` | User disk quotas and memory commit limits. |
| `SHOW REGISTRY` | Windows Registry key values, data types, and subkeys (alias for `REGISTRY SHOW`). |
| `SHOW ROOT` | Windows directory, System32, and WCL image locations. |
| `SHOW STATUS` | Completion status of the most recently executed command. |
| `SHOW SYMBOL` | Active process and global symbols. |
| `SHOW SYSTEM` | Full running process table with PIDs, image names, and memory. |
| `SHOW TERMINAL` | Console window buffer dimensions, colors, and VT mode. |
| `SHOW TIME` | Current system date and wall-clock time. |
| `SHOW USERS` | Logged-in interactive and remote terminal sessions. |
| `SHOW VERSION` | WCL and Windows kernel version strings. |
| `SHOW WORKING_SET`| WCL process working set size and page limits. |

* **Example:**  
  ```dcl
  $ SHOW SYSTEM
  $ SHOW MEMORY /FULL
  $ SHOW NETWORK /IP
  $ SHOW USERS
  ```

---

### SHUTDOWN
**Syntax:** `SHUTDOWN [/REBOOT] [/POWEROFF] [/TIMEOUT=seconds] [/REASON="text"] [/FORCE] [/CONFIRM] [/DRYRUN]`  
**Summary:** Initiates a controlled Windows operating system shutdown or reboot.  
* **Qualifiers:**  
  * `/REBOOT` — Restarts the computer after shutdown.  
  * `/POWEROFF` — Powers off system hardware.  
  * `/TIMEOUT=s` — Delay timer in seconds (default: 30).  
  * `/REASON="text"` — Message broadcast to users.  
  * `/FORCE` — Closes running applications without waiting.  
  * `/CONFIRM` — Prompts operator before initiating.  
  * `/DRYRUN` — Previews shutdown parameters safely.  
* **Example:**  
  ```dcl
  $ SHUTDOWN /REBOOT /TIMEOUT=60 /REASON="Routine Maintenance"
  ```

---

### SORT
**Syntax:** `SORT input-file output-file [/NODUPLICATES] [/LOG]`  
**Summary:** Sorts text records from an input file into an output file.  
* **Qualifiers:**  
  * `/NODUPLICATES` — Discards duplicate lines.  
  * `/LOG` — Reports record count sorted.  
* **Example:**  
  ```dcl
  $ SORT names.txt sorted_names.txt /NODUPLICATES /LOG
  ```

---

### SPAWN / RUN
**Syntax:** `SPAWN [command-line] [/NOWAIT] [/CONFIRM] [/DRYRUN]`  
**Syntax:** `RUN executable-path`  
**Summary:** Forks and launches a Win32 executable subprocess or asynchronous background job.  
* **Qualifiers for SPAWN:**  
  * `/NOWAIT` — Asynchronous execution; creates a background job entry, immediately returns the Entry ID, and proceeds without blocking.  
  * `/CONFIRM` — Prompts before launching.  
  * `/DRYRUN` — Previews subprocess command line.  
* **Example:**  
  ```dcl
  $ SPAWN notepad.exe notes.txt
  $ SPAWN/NOWAIT "powershell.exe -File long_task.ps1"
  $ SHOW QUEUE /BATCH
  $ SYNCHRONIZE 1
  $ RUN C:\Windows\System32\calc.exe
  ```

---

### START / STOP / KILL
**Syntax:** `START [service-name] [/SERVICE] [/QUEUE]`  
**Syntax:** `STOP process-name | /IDENTIFICATION=pid`  
**Syntax:** `KILL [-9] <pid | 0xHEX | 0000HEX | image-name> [/FORCE] [/CONFIRM] [/DRYRUN]`  
**Summary:** Starts Windows background services or terminates running processes. Both `STOP /IDENTIFICATION` and `KILL` accept decimal PIDs, `0x`-hex PIDs, and 8-digit OpenVMS hex PIDs copied directly from `SHOW SYSTEM` or `MONITOR` (e.g., `00002408`, `00000CA8`).  
* **Example:**  
  ```dcl
  $ START Spooler /SERVICE
  $ STOP /IDENTIFICATION=4210 /CONFIRM
  $ STOP /IDENTIFICATION=00000CA8
  $ STOP notepad.exe
  $ KILL 00002408
  $ KILL -9 0x1B68 /DRYRUN
  ```

---

### SUBMIT
**Syntax:** `SUBMIT procedure [P1 ... P8] [/PARAMETERS=(p1,p2,...)] [/AFTER=YYYY-MM-DDTHH:MM] [/DAILY] [/WEEKLY] [/EVERY=minutes] [/NAME=jobname] [/LOG_FILE=file|/NOLOG_FILE] [/PRIORITY=n] [/HOLD] [/CONFIRM] [/DRYRUN]`  
**Summary:** Submits a command procedure immediately as a detached batch job (persisted in `%LOCALAPPDATA%\WCL\jobs.dat` and reconciled by `SHOW QUEUE` / `CANCEL`) or schedules a one-time/recurring job via Windows Task Scheduler.  
* **Qualifiers:**  
  * `/AFTER=time` (or `/AT=time`) — One-time execution time in `YYYY-MM-DDTHH:MM` format.  
  * `/DAILY`, `/WEEKLY`, `/EVERY=minutes` — Recurring Task Scheduler schedule (supports `/PARAMETERS` and `/LOG_FILE`).  
  * `/PARAMETERS=(p1,p2,...)` — Parameters passed to the procedure as `P1`..`P8`.  
  * `/NAME=jobname` — Custom job/task name.  
  * `/LOG_FILE=file` | `/NOLOG_FILE` — Override or suppress output log capture.  
  * `/PRIORITY=n`, `/HOLD`, `/CONFIRM`, `/DRYRUN`.  
* **Example:**  
  ```dcl
  $ SUBMIT DAILY_BACKUP.COM /DAILY /PARAMETERS=(full,prod) /LOG_FILE=backup.log /NAME=NIGHTLY
  ```

---

### TYPE
**Syntax:** `TYPE file-spec [/OUTPUT[=filespec] | /NOOUTPUT] [/TAIL[=count]] [/CONFIRM] [/PAGE[=mode]] [/NOPAGE]`  
**Summary:** Displays the contents of text files to standard output.  
* **Qualifiers:**  
  * `/PAGE[=CLEAR_SCREEN|SCROLL|SAVE[=n]]` — Displays output one screenful at a time. Defaults to `CLEAR_SCREEN`. `SAVE` retains up to $n$ pages (1–5) with backward navigation. `TYPE/PAGE NL:` clears the screen.  
  * `/NOPAGE` — Disables paged display.  
  * `/TAIL=n` — Displays only the trailing $n$ lines (1 to 10,000).  
  * `/OUTPUT=file` — Redirects text to output file (cannot be combined with `/PAGE`).  
  * `/NOOUTPUT` — Suppresses output display.  
  * `/CONFIRM` — Prompts before typing each file.  
* **Example:**  
  ```dcl
  $ TYPE server.log /TAIL=20
  $ TYPE/PAGE server.log
  $ TYPE/PAGE NL:                ! Clears the terminal screen (similar to CLS)
  $ TYPE SYS$INPUT
  ```

---

### WAIT
**Syntax:** `WAIT [hh:mm:ss | seconds]`  
**Summary:** Pauses execution for a specified duration.  
* **Example:**  
  ```dcl
  $ WAIT 00:00:05
  $ WAIT 10
  ```

---

## Developer Tools (LLVM/Clang & VS Build Tools)

All developer tool commands auto-locate executables in `C:\Program Files\LLVM\bin`, `PATH`, and installed VS Build Tools (`MSVC\*\bin\HostX64\x64`), and support `/DRYRUN` and `/LOG`.

### CC / CXX
`CC|CXX source-file [...] [/OBJECT=file] [/INCLUDE=dir] [/DEFINE=sym] [/OPTIMIZE|/NOOPTIMIZE] [/DEBUG] [/WARNINGS] [/STANDARD=std] [/PREPROCESS] [/MSVC] [/LOG] [/DRYRUN]`  
Compiles C/C++ source files via `clang.exe`/`clang++.exe` (default) or MSVC `cl.exe` (`/MSVC`).

### FORTRAN
`FORTRAN source-file [...] [/OBJECT=file] [/INCLUDE=dir] [/OPTIMIZE] [/DEBUG] [/LOG] [/DRYRUN]`  
Compiles Fortran source files via LLVM `flang.exe`.

### MACRO
`MACRO asm-file [/OBJECT=file] [/INCLUDE=dir] [/DEBUG] [/MSVC] [/LOG] [/DRYRUN]`  
Assembles x64 assembly via `llvm-ml64.exe` (default) or MSVC `ml64.exe` (`/MSVC`).

### LINK
`LINK obj-or-lib [...] [/EXECUTABLE=file] [/DEBUG] [/MAP[=file]] [/SHARE] [/LIBPATH=dir] [/SUBSYSTEM=CONSOLE|WINDOWS] [/MSVC] [/LOG] [/DRYRUN]`  
Links object files and libraries via `lld-link.exe` (default) or MSVC `link.exe` (`/MSVC`).

### LIBRARY
`LIBRARY lib-file [obj-file...] [/CREATE] [/LIST] [/EXTRACT] [/OUTPUT=file] [/MSVC] [/LOG] [/DRYRUN]`  
Manages static libraries via `llvm-lib.exe` (default) or MSVC `lib.exe` (`/MSVC`).

### DEBUG
`DEBUG [executable [args...]] [/IDENTIFICATION=pid] [/LOG] [/DRYRUN]`  
Launches LLVM `lldb.exe` on an executable or attaches to a running process ID.

### MMS
`MMS [target...] [/DESCRIPTION=makefile] [/TARGET=name] [/MACRO=def] [/IGNORE] [/VERIFY] [/MSVC] [/LOG] [/DRYRUN]`  
Runs build files via MSVC `nmake.exe` (or `ninja.exe` when `build.ninja` is present).

### RESOURCE
`RESOURCE file.rc [/OUTPUT=file.res] [/INCLUDE=dir] [/DEFINE=sym] [/MSVC] [/LOG] [/DRYRUN]`  
Compiles Windows `.rc` resource scripts via `llvm-rc.exe` (default) or MSVC `rc.exe` (`/MSVC`).

### FORMAT
`FORMAT source-file [...] [/INPLACE] [/STYLE=name] [/LOG] [/DRYRUN]`  
Formats C/C++ source files via `clang-format.exe`.

### TIDY
`TIDY source-file [...] [/CHECKS=expr] [/LOG] [/DRYRUN]`  
Runs static analysis via `clang-tidy.exe`.

### CMS
`CMS STATUS|SHOW|HISTORY|DIFF|FETCH|RESERVE|REPLACE|CREATE [args...] [/LOG] [/DRYRUN]`  
DECset CMS-style wrapper around `git.exe`.

---

## Cloud & Container Commands

All cloud/container commands auto-detect native Windows CLIs on `PATH` and standard install directories, support `/WSL` fallback (`wsl.exe <tool>`), `/LOG`, fail-closed `/CONFIRM`, and `/DRYRUN` preview even when the underlying CLI is not yet installed.

### CONTAINER
`CONTAINER LIST|IMAGES|RUN|START|STOP|RESTART|REMOVE|LOGS|EXEC|BUILD|PULL|PUSH|INSPECT|PRUNE|COMPOSE|NETWORK|VOLUME|STATS|TOP [args...] [/ALL] [/NAME=] [/PORT=] [/VOLUME=] [/ENV=] [/DETACH] [/INTERACTIVE] [/TAIL=n] [/FOLLOW] [/TAG=] [/FILE=] [/PLATFORM=] [/TARGET=] [/NOCACHE] [/JSON] [/PODMAN] [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]`  
Docker/Podman container, image, compose (`UP|DOWN|PS|LOGS`), network, volume, and live stats management.

### KUBE
`KUBE GET|DESCRIBE|LOGS|APPLY|DELETE|EXEC|SCALE|CONTEXT|NAMESPACE|PORT_FORWARD|ROLLOUT|EVENTS|TOP|COPY|HELM [args...] [/NAMESPACE=ns] [/CONTEXT=ctx] [/ALL] [/OUTPUT=fmt] [/JSON] [/TAIL=n] [/FOLLOW] [/CONTAINER=c] [/REPLICAS=n] [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]`  
Kubernetes cluster and Helm chart management.

### AZURE
`AZURE LOGIN|LOGOUT|ACCOUNT|GROUP|VM|STORAGE|AKS|ACR|WEBAPP|FUNCTION|KEYVAULT|EXEC [args...] [/GROUP=rg] [/LOCATION=loc] [/SUBSCRIPTION=sub] [/OUTPUT=fmt] [/JSON] [/DEVICE_CODE] [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]`  
Microsoft Azure resource management via `az` (including `STORAGE LIST|UPLOAD|DOWNLOAD|DELETE` and `ACCOUNT LIST|SET`).

### AWS
`AWS LOGIN|IDENTITY|CONFIGURE|S3|EC2|EKS|ECR|LAMBDA|LOGS|SECRETS|SSM|CFN|STACK|EXEC [args...] [/REGION=r] [/PROFILE=p] [/OUTPUT=fmt] [/JSON] [/PAYLOAD=file] [/WSL] [/CONFIRM] [/DRYRUN] [/LOG]`  
Amazon Web Services resource management via `aws` (including `S3 SYNC|PRESIGN`, `SECRETS LIST|GET`, and `LOGIN` for `aws sso login`).

**Integrations:**
* `COPY` supports `s3://...` and `az://...` cloud storage URIs.
* `SHOW CONTAINER`, `SHOW KUBE`, `SHOW AZURE`, and `SHOW AWS` display CLI availability and active environment settings.
* `F$CLOUD(item)` returns `AWS_REGION`, `AWS_PROFILE`, `AZURE_SUB`, `KUBE_CONTEXT`, `KUBE_NAMESPACE`, `CONTAINER_ENGINE`, or `WSL_AVAILABLE`.

---

## HTTP Transfer Commands

### CURL
`CURL "url" [/METHOD=GET|POST|PUT|DELETE|PATCH|HEAD] [/OUTPUT=file] [/HEADER="Name: Value"] [/DATA=text|@file] [/USER="u:p"] [/TIMEOUT=secs] [/FOLLOW] [/HEAD] [/INCLUDE] [/INSECURE] [/SILENT] [/VERBOSE] [/RESUME] [/PROXY=url] [/LOG] [/DRYRUN]`  
Full-featured HTTP/HTTPS/FTP client powered by Windows built-in `curl.exe`. Supports multiple `/HEADER` qualifiers. Quote URLs containing `//`.

### WGET
`WGET "url" [/OUTPUT=file] [/RESUME] [/HEADER="Name: Value"] [/USER="u:p"] [/TIMEOUT=secs] [/INSECURE] [/SILENT] [/VERBOSE] [/PROXY=url] [/LOG] [/DRYRUN]`  
File downloader powered by Windows built-in `curl.exe`. Follows redirects automatically and saves to the remote filename unless `/OUTPUT` is specified.

### PS
`PS "powershell-command" [/JSON] [/LOG] [/DRYRUN]`  
Executes a PowerShell command inside WCL pipelines. `/JSON` pipes output through `ConvertTo-Json -Compress` for use with `F$JSON(json_text, "dot.path")`.

### SOURCE
`SOURCE "script.bat" [args...] [/LOG] [/DRYRUN]`  
Runs a `.BAT`/`.CMD` script via `cmd.exe`, imports added/changed/removed environment variables into WCL, suppresses noisy script stdout/stderr cleanly, and preserves `cmd.exe`'s exact exit code in `$STATUS`.

### SHOW DISKS / SHOW STORAGE
Aliases for `SHOW DEVICES` (supports `/FULL`, `/SERVED`, and drive filters like `SHOW DISKS C: /FULL`).

### SHOW THREADS
`SHOW THREADS [pid] [/TOP=n] [/FULL]`  
Lists the top processes sorted descending by thread count (default top 20; `/FULL` shows all) using Win32 ToolHelp snapshots. When `<pid>` is provided, lists each individual thread (`TID`, `BasePri`, `OwnerPID`) belonging to that process.

### SHOW HANDLECOUNT / SHOW HANDLES
`SHOW HANDLECOUNT [pid] [/TOP=n] [/FULL]` (alias: `SHOW HANDLES`)  
Lists the top processes sorted descending by open Win32 handle count via `GetProcessHandleCount()` (marking protected/inaccessible processes as `(denied)`). When `<pid>` is provided, reports that process's exact handle count, thread count, and image name.

### Native Pure-Win32 `SHOW` Extensions (Zero PowerShell / Zero External Wrappers)
| Command | Qualifiers / Arguments | Win32 Source |
| :--- | :--- | :--- |
| `SHOW STARTUP` | — | Registry `HKCU`/`HKLM\...\Run`, `RunOnce`, `WOW6432Node`, Startup folders |
| `SHOW SOFTWARE` | `[filter] [/FILTER=pat] [/TOP=n] [/FULL]` | Registry 64-bit, 32-bit, and `HKCU` `Uninstall` keys |
| `SHOW HOTFIX` | `[/TOP=n] [/FULL]` | Registry `Component Based Servicing\Packages` (`KB*` packages) |
| `SHOW DNS` | — | `GetAdaptersAddresses` DNS server list per adapter (IPv4 & IPv6) |
| `SHOW ROUTES` | `[/TOP=n] [/FULL]` | `GetIpForwardTable2` IPv4 & IPv6 routing table |
| `SHOW ARP` | `[/TOP=n] [/FULL]` | `GetIpNetTable2` IPv4 & IPv6 neighbor/ARP cache |
| `SHOW SHARES` | — | `NetShareEnum` local SMB shares (level 2, level 1 fallback) |
| `SHOW SESSIONS` | — | `WTSEnumerateSessionsA` (interactive/RDP) + `NetSessionEnum` (SMB) |
| `SHOW DRIVERS` | `[/TOP=n] [/FULL]` | `EnumDeviceDrivers` + `GetDeviceDriverBaseNameA` |
| `SHOW EVENTLOG` | `[System\|Application\|Security] [/COUNT=n]` | `OpenEventLogA` + `ReadEventLogA` |
| `SHOW POWER` | — | `GetSystemPowerStatus` + `PowerGetActiveScheme` |
| `SHOW HOSTS` | — | Direct read of `%SystemRoot%\System32\drivers\etc\hosts` |
| `SHOW BITLOCKER` | — | `FindFirstVolumeA` + `GetVolumeInformationA` + BitLocker `BootStatus` |
| `SHOW SCHEDULE` | `[/TOP=n] [/FULL]` | Native Task Scheduler COM (`ITaskService`) |
| `SHOW HARDWARE` | — | `GetSystemInfo` + `GlobalMemoryStatusEx` + BIOS/CPU/OS Registry |
| `SHOW CERTIFICATES` / `SHOW CERTIFICATE` | `[/STORE=MY\|Root\|CA] [/MACHINE] [/TOP=n] [/FULL]` | `CertOpenSystemStoreA` / `CertEnumCertificatesInStore` (`crypt32.lib`) |
| `SHOW TIMEZONE` | — | `GetDynamicTimeZoneInformation` |
| `SHOW WIFI` | — | Native WLAN API (`WlanOpenHandle`, `WlanQueryInterface`) |
| `SHOW PATH` | — | Splits `PATH` and flags `[OK]` vs `[MISSING]` directories |
| `SHOW USB` | `[/TOP=n] [/FULL]` | Connected USB devices via `SetupDiGetClassDevsA` (`setupapi.lib`) |
| `SHOW BLUETOOTH` | `[/TOP=n] [/FULL]` | Local Bluetooth radios and paired/connected devices (`bthprops.lib`) |
| `SHOW TEMP` | — | Active temp paths, free space, and Windows known folders (`SHGetKnownFolderPath`) |
| `SHOW TPM` | — | TPM presence, spec version, interface type, and revision (dynamic `tbs.dll` → `Tbsi_GetDeviceInfo`) |
| `SHOW SMB` | — | Active SMB sessions and open shared files (`NetSessionEnum` / `NetFileEnum`, `netapi32.lib`) |
| `SHOW SECUREBOOT` | — | Firmware type (`GetFirmwareType`: UEFI/BIOS) and `UEFISecureBootEnabled` registry state |

### Native Pure-Win32 `SET` Extensions (Zero PowerShell / Zero External Wrappers)
| Command | Arguments & Qualifiers | Win32 API |
| :--- | :--- | :--- |
| `SET CLIPBOARD` | `<text...> [/DRYRUN]` | `OpenClipboard` / `SetClipboardData(CF_TEXT)` |
| `SET PRIORITY` | `<pid> <IDLE\|BELOW_NORMAL\|NORMAL\|ABOVE_NORMAL\|HIGH\|REALTIME> [/DRYRUN] [/CONFIRM]` | `OpenProcess` + `SetPriorityClass` |
| `SET AFFINITY` | `<pid> <hex-or-dec-mask> [/DRYRUN] [/CONFIRM]` | `OpenProcess` + `SetProcessAffinityMask` |
| `SET TITLE` | `<text...> [/DRYRUN]` | `SetConsoleTitleA` |
| `SET HOSTS` | `ADD <ip> <host> \| REMOVE <host> [/DRYRUN] [/CONFIRM]` | Atomic temp-file + `MoveFileExA` |
| `SET DNS` | `<adapter> <ip1[,ip2]\|DHCP> [/DRYRUN] [/CONFIRM]` | Registry `Tcpip\Parameters\Interfaces\{GUID}` (`NameServer`) |
| `SET PATH` | `ADD\|REMOVE <dir> [/DRYRUN] [/CONFIRM]` | Registry `HKCU\Environment` (`Path`) + `WM_SETTINGCHANGE` broadcast |
| `SET HIDDEN` | `<file> ON\|OFF [/DRYRUN] [/CONFIRM]` | `SetFileAttributesA(FILE_ATTRIBUTE_HIDDEN)` |
| `SET READONLY` | `<file> ON\|OFF [/DRYRUN] [/CONFIRM]` | `SetFileAttributesA(FILE_ATTRIBUTE_READONLY)` |
| `SET POWER` | `<BALANCED\|HIGH\|SAVER> [/DRYRUN] [/CONFIRM]` | `PowerSetActiveScheme` (`powrprof.lib`) |
| `SET SCHEDULE` | `<task> <ENABLE\|DISABLE\|RUN\|STOP\|DELETE> [/DRYRUN] [/CONFIRM]` | Native Task Scheduler COM (`ITaskService` / `IRegisteredTask`) |
| `SET USER` | `<username> <ENABLE\|DISABLE> [/DRYRUN] [/CONFIRM]` | `NetUserGetInfo` / `NetUserSetInfo` (`UF_ACCOUNTDISABLE`, `netapi32.lib`) |
| `SET SERVICES` | `<name> <START\|STOP\|AUTO\|MANUAL\|DISABLED> [/DRYRUN] [/CONFIRM]` | `OpenSCManagerA` / `OpenServiceA` / `StartServiceA` / `ControlService` / `ChangeServiceConfigA` (`advapi32.lib`) |
| `SET PROXY` | `<host:port\|OFF> [/BYPASS=list] [/DRYRUN] [/CONFIRM]` | Registry `HKCU\...\Internet Settings` + dynamic `wininet.dll` → `InternetSetOptionA` |

---

## Daily-Driver Utilities

### CLIPBOARD
`CLIPBOARD [GET | SET [text] | CLEAR] [/LOG]`  
Reads, writes (from argument or piped stdin), or clears the Windows clipboard.

### WHICH (aliases: WHERE, WHENCE)
`WHICH <command>` | `WHERE <command>` | `WHENCE <command>`  
Shows whether a command resolves to a WCL built-in/module verb, ambiguous prefix, symbol alias, or exact `PATH`/`PATHEXT` executable.

### FILEINFO
`FILEINFO <path> [/JSON]`  
Displays `stat`-style native Win32 metadata for a file, directory, or reparse point: type, byte size, 512-byte blocks, KB/MB/GB breakdown (1024-based), attribute flags & hex mask, hard-link count, volume serial number, file ID (index), and Created/Modified/Accessed timestamps. With `/JSON`, emits compact single-line JSON (`size`, `size_kb`, `size_mb`, `size_gb`, UTC ISO-8601 timestamps) ready for `F$JSON`.

### PWD / SHOW LOCATION / SET LOCATION / CD
`PWD` | `SHOW LOCATION [/TRANSLATION_ATTRIBUTES]` | `SET LOCATION <dir>` | `CD [dir]`  
Prints or changes the current Windows working directory (`SHOW LOCATION` is an alias for `SHOW DEFAULT`; `PWD` is its standalone short alias; `SET LOCATION` and `CD` are aliases for `SET DEFAULT`; `CD` with no argument prints the current directory).

### PUSHD / POPD / STACK
`PUSHD [directory]` | `POPD` | `STACK [/CLEAR]`  
Manages a 32-deep directory stack without colliding with DCL's `DIR` (`DIRECTORY`) abbreviation.

### TEE
`TEE <file> [/APPEND]`  
Streams stdin to both stdout and `<file>`.

### WATCH
`WATCH "command" [/INTERVAL=secs] [/COUNT=n]`  
Re-runs `<command>` every N seconds (default 2) with flicker-free VT refresh (`Q`, `ESC`, or `Ctrl+C` to quit).

### PACKAGE
`PACKAGE LIST|SEARCH|INSTALL|UPGRADE|REMOVE [args...] [/EXACT] [/SOURCE=src] [/CONFIRM] [/DRYRUN] [/LOG]`  
DCL wrapper for Microsoft Windows Package Manager (`winget.exe`).

### CLEAR / CLS
`CLEAR | CLS`  
Clears the terminal screen and moves the cursor to home.

### BENCH
`BENCH "command"`  
Measures elapsed wall-clock execution time (ms and seconds) and exit status using `QueryPerformanceCounter`.

### TREE
`TREE [dir] [/DEPTH=n] [/SIZE]`  
Displays a compact ASCII directory tree with optional depth limit and file sizes.

### PORT
`PORT [LIST | <port>] [/KILL] [/CONFIRM] [/DRYRUN]`  
Lists IPv4 and IPv6 listening TCP ports and owning PIDs via `GetExtendedTcpTable`, with optional `/KILL` + `/CONFIRM`.

### UUID
`UUID`  
Generates a cryptographically random RFC 4122 version 4 UUID.

### HASH
`HASH <file> [/ALG=SHA256|SHA1|MD5] [/VERIFY=expected]`  
Computes or verifies cryptographic file digests via Windows CryptoAPI.

### WC
`WC [file]`  
Counts lines, words, and bytes in `[file]` or piped stdin.

### HEAD / TAIL
`HEAD [file] [/LINES=n]` | `TAIL [file] [/LINES=n] [/FOLLOW]`  
Displays the first or last N lines (default 10) of `[file]` or piped stdin. `TAIL /FOLLOW` streams newly appended lines until `Q`, `ESC`, or `Ctrl+C`.

### ENV
`ENV [LIST | GET <name> | SET <name> <value> | DELETE <name>]`  
Lists, reads, sets, or deletes process-level Windows environment variables.

### UPTIME
`UPTIME`  
Displays elapsed days and `HH:MM:SS` since Windows booted.

### SLEEP
`SLEEP <seconds>`  
Pauses execution for the specified number of seconds (supports decimals).

### SERVICE
`SERVICE LIST | STATUS|START|STOP|RESTART <name> [/CONFIRM] [/DRYRUN]`  
Native Win32 Service Control Manager utility.

### WHOAMI
`WHOAMI [/FULL]`  
Displays `DOMAIN\USER`; `/FULL` adds SID and elevation status.

### TOUCH
`TOUCH <file> [...]`  
Creates missing files or updates their last-write timestamp to now.

### ECHO
`ECHO [text...]`  
Writes text followed by newline to stdout (pipeline-friendly companion to `WRITE SYS$OUTPUT`).

### WSL
`WSL LIST|STATUS|RUN|SHELL|START|STOP|SHUTDOWN|SET_DEFAULT|UPDATE [args...] [/DISTRO=name] [/USER=u] [/CONFIRM] [/DRYRUN] [/LOG]`  
Manages Windows Subsystem for Linux distributions and commands. Also supports `SHOW WSL`, `wsl://distro/path` (`\\wsl.localhost\distro\path`), and `F$PARSE(path, "WSL"|"WINDOWS")`.

### TRACE
`TRACE <pid> [/INTERVAL=ms] [/COUNT=n]` | `TRACE /DEBUG "exe [args]"`  
100% native Win32 tracer (no external tools): streams process I/O/fault/handle/CPU deltas, or uses `WaitForDebugEvent` to log process, thread, DLL path, exception, and debug-string events.

### WATCHFILE / SET WATCH FILE
`WATCHFILE [dir] [/SUBTREE] [/COUNT=n] [/DURATION=secs] [/FILTER=pattern]`  
100% native Win32 real-time filesystem watcher (`ReadDirectoryChangesW`) printing `CREATED`, `DELETED`, `MODIFIED`, and `RENAMED` events.

### VERIFY
`VERIFY <file>`  
Pure Win32 Authenticode digital signature verification (`WinVerifyTrust` / `CryptQueryObject`). Reports `VALID`, `NOT_SIGNED`, `EXPIRED`, `UNTRUSTED`, or `INVALID` plus the embedded signer subject name.

### SYNTAX
`SYNTAX <script.wcl|.com>`  
Statically validates a `.wcl` or `.com` procedure without executing it: checks unclosed double quotes, unmatched `IF ... THEN` / `ENDIF`, unmatched `SUBROUTINE` / `ENDSUBROUTINE`, and undefined `GOTO` / `CALL` labels.

### TCPIP
`TCPIP SHOW <INTERFACE|ROUTES|DNS|ARP|SERVICES|PORTS> | TCPIP PING <host>`  
Modern OpenVMS unified TCP/IP facade routing directly to WCL's pure-Win32 networking diagnostics.

### SETAUDIT
`SETAUDIT`  
Queries Windows Security Audit policy categories natively via `AuditEnumerateCategories` and `AuditQuerySystemPolicy` (zero `auditpol.exe`).

### KEYSTORE
`KEYSTORE LIST [/STORE=MY|Root|CA] [/MACHINE]` | `KEYSTORE EXPIRING [/DAYS=30]` | `KEYSTORE EXPORT <thumbprint-prefix> <out.cer>` | `KEYSTORE IMPORT <in.cer> [/DRYRUN] [/CONFIRM]`  
Manages Windows X.509 certificate stores natively via `crypt32.lib`.

### ELEVATE
`ELEVATE [executable [args...]] [/DRYRUN]`  
Triggers a Windows UAC elevation prompt via `ShellExecuteExA("runas")` to launch the specified executable (or a new elevated WCL console when omitted).

*(Also added: `READ /TIMEOUT=n` / `/TIME_OUT=n` with `/PROMPT=`, `DIFFERENCE /UNIFIED`, pure-C native ZIP writer/reader in `COMPRESS` / `EXPAND`, `DELETE /DIRECTORY`, `DELETE /TREE`, and `MKDIR` / `RMDIR [/TREE]`.)*

---

## User Modules

### MODULE
`MODULE LIST | INFO <name> | LOAD <path-or-name> | UNLOAD <name> [/LOG] [/DRYRUN]`  
Loads, inspects, and unloads user-defined command modules:
* **Script modules (`.wclmod`)**: Key/value manifest (`name=`, `version=`, `description=`, `verb=VERB|script|summary`). Place in `%LOCALAPPDATA%\WCL\modules\` to auto-load at startup.
* **Native DLL plugins (`.dll`)**: Compiled against `src/include/wcl_module.h` (`WCL_MODULE_ABI_VERSION 1`), exporting `WclModule_Init` and optional `WclModule_Shutdown`. See `examples/hello_mod.c`.

---

## Stream Filters (`SED`, `AWK`) & Extended Lexicals

### SED
`SED "s/pattern/replacement/[g][i]" [file]` | `SED old new [file] [/REGEX] [/EXACT]`  
Stream substitution filter reusing WCL's compact regex engine and `F$REPLACE`-style substitution. Reads from `[file]` or piped stdin. Supports any delimiter after `s` (e.g., `s|old|new|g`).

### AWK
`AWK "[/regex/] {print $1, $2 ...}" [file] [/DELIM=c]`  
Field-splitting stream filter printing selected fields (`$0`..`$N`, `NR`, `NF`) from `[file]` or piped stdin. Splits on whitespace by default, or `/DELIM=c` (e.g., `/DELIM=,` for CSV).

### Extended Lexical Functions
| Lexical | Purpose |
| :--- | :--- |
| `F$REPLACE(string, old, new)` | Replaces all occurrences of `old` with `new` |
| `F$TRIM(string)` | Trims leading and trailing whitespace |
| `F$SPLIT_COUNT(delim, string)` | Counts delimited fields |
| `F$REGEX_MATCH(string, pattern)` | Returns `"TRUE"` or `"FALSE"` |
| `F$REGEX_REPLACE(string, pattern, repl)` | Replaces all non-overlapping regex matches |
| `F$CSV(line, index)` | 0-based quote-aware CSV field extraction |
| `F$HASH(filespec [, alg])` | File digest (`SHA256` default, `SHA1`, `MD5`, `SHA512`) |
| `F$READ_LINE(filespec, line_num)` | Reads a 1-based line from a file |
| `F$LINE_COUNT(filespec)` | Counts lines in a file |
| `F$REALPATH(filespec)` / `F$ABSOLUTE(path)` | Canonical path via `GetFullPathNameA` |
| `F$FILE_SIZE(filespec)` | File size in bytes |
| `F$TEMP()` | Active temp directory path |
| `F$BASE64(string [, "ENCODE"\|"DECODE"])` | Base64 encode/decode |
| `F$URLENCODE(string)` | URL query percent-encoding |
| `F$RANDOM([min, max])` | Cryptographic random integer (`BCryptGenRandom`) |
| `F$GETENV(name)` | Reads a Windows environment variable |
| `F$HOSTNAME()` | DNS/computer hostname |
| `F$RESOLVE(hostname)` | DNS lookup returning resolved IPv4/IPv6 address |
| `F$TIMESTAMP()` | Current Unix epoch seconds |
| `F$CONTEXT(type, ctx_sym, item, val [, qual])` | Stores a context filter for iteration (paired with `F$PID`) |
| `F$CSID(ctx_sym)` | Returns local cluster node ID (`"0"` standalone) |
| `F$SETPRV(priv_list)` | Queries/toggles Windows token privileges (`DEBUG`, `BACKUP`, `RESTORE`, `SHUTDOWN`, `TIMEZONE`, `NO*`) |
| `F$LOWER(string)` / `F$UPPER(string)` | Lowercase / uppercase string conversion |
| `F$STARTSWITH(str, prefix)` / `F$ENDSWITH(str, suffix)` | Boolean prefix / suffix test (`"TRUE"` / `"FALSE"`) |
| `F$CONTAINS(str, substr)` | Boolean substring test (`"TRUE"` / `"FALSE"`) |
| `F$REVERSE(string)` | Reverses a string |
| `F$PAD(string, width [, char])` | Right-pads (`width > 0`) or left-pads (`width < 0`) a string |
| `F$REPEAT(string, count)` | Repeats a string `count` times |
| `F$INDEX(delim, string, item)` | 0-based index of `item` in delimited list (`-1` if missing) |
| `F$IS_DIR(path)` / `F$IS_FILE(path)` | Checks whether `path` is a directory or regular file |
| `F$BASENAME(path)` / `F$DIRNAME(path)` / `F$EXTNAME(path)` | Extracts file name, parent directory, or extension |
| `F$JOIN_PATH(dir, child)` | Joins path segments cleanly with a single backslash |
| `F$READ_ALL(filespec)` | Reads a small file (up to `WCL_MAX_INPUT`) into a symbol |
| `F$FILE_TIME(filespec [, "MODIFIED"\|"CREATED"\|"ACCESSED"])` | Formatted local file timestamp (`YYYY-MM-DD HH:MM:SS`) |
| `F$DISK_FREE(path)` / `F$DISK_TOTAL(path)` | Volume free / total bytes (`GetDiskFreeSpaceExA`) |
| `F$HEX(int)` / `F$DEC(hex_str)` | Decimal ↔ uppercase hex conversion |
| `F$MIN(a, b)` / `F$MAX(a, b)` / `F$ABS(n)` / `F$CLAMP(n, lo, hi)` | Integer math helpers |
| `F$UUID()` | Alias for `F$UNIQUE()` (generates a GUID) |
| `F$URLDECODE(string)` | Decodes URL percent-encoding and `+` spaces |
| `F$HTML_ESCAPE(string)` | Escapes `&`, `<`, `>`, `"`, `'` for HTML output |
| `F$IS_ADMIN()` | Returns `"TRUE"` if running elevated, else `"FALSE"` |
| `F$EXIT_CODE()` / `F$STATUS()` | Returns last command status (`$STATUS`) |
| `F$OS_VERSION()` | Windows version/build string (e.g., `6.3.26100`) |
| `F$ARCH()` | OS/CPU architecture (`x64`, `ARM64`, `x86`) |
| `F$SHA256_STR(string)` | Computes SHA-256 hex digest of a string directly |
