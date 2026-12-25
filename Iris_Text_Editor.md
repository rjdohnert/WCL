# IRIS Text Editor — Complete User Guide

**Version:** WCL `9.5-2026`  
**Copyright:** © PC/OpenSystems LLC. All rights reserved.  
**Inspired by:** OpenVMS DEC EVE / TPU screen-oriented editor  

---

## Table of Contents

1. [Overview](#1-overview)
2. [Launching IRIS (`IRIS` / `EDIT`)](#2-launching-iris-iris--edit)
3. [Screen Layout & Status Bar](#3-screen-layout--status-bar)
4. [Complete Keybinding Reference](#4-complete-keybinding-reference)
5. [Mouse Support](#5-mouse-support)
6. [EVE Command Prompt (`Esc` / `Ctrl+B`)](#6-eve-command-prompt-esc--ctrlb)
7. [Multiple Buffers & Switching](#7-multiple-buffers--switching)
8. [Selection, Clipboard & Win32 Integration](#8-selection-clipboard--win32-integration)
9. [Find, Replace & Search Highlighting](#9-find-replace--search-highlighting)
10. [Undo, Redo & Safety Features](#10-undo-redo--safety-features)
11. [Visual Features & Language Awareness](#11-visual-features--language-awareness)
12. [Line Wrapping & Line Endings (`CRLF` / `LF`)](#12-line-wrapping--line-endings-crlf--lf)
13. [Automation & Batch Scripting (`/SCRIPT=`)](#13-automation--batch-scripting-script)
14. [Troubleshooting & Tips](#14-troubleshooting--tips)

---

## 1. Overview

**IRIS** is the built-in full-screen text editor shipped inside `wcl.exe`. It requires no external runtimes, works out of the box on **Windows 7 – 11** and **Windows Server 2016 – 2025** (including **Server Core**), and blends classic OpenVMS **DEC EVE / TPU** workflows with modern terminal conveniences:

- Zero-dependency Win32 console rendering with live resize adaptation
- Accurate **tab-aware cursor math** and optional **soft line wrapping** (`Alt+W`)
- Multi-buffer editing (up to **8** open buffers) with keyboard switching
- Win32 system clipboard synchronization (`Ctrl+C`, `Ctrl+K`, `Ctrl+Y`)
- 32-level Undo / Redo (automatically capped on files > 10,000 lines to keep memory flat)
- Automatic `.jou` crash-recovery journal with startup recovery prompt
- External file-change detection before overwriting on disk
- Comment & string highlighting, matching bracket indicator, search hit highlighting, and trailing-whitespace markers
- Full EVE command prompt (`Esc` / `Ctrl+B`) with command history
- Non-interactive batch automation via `/SCRIPT=file.iris`

---

## 2. Launching IRIS (`IRIS` / `EDIT`)

You can invoke the editor using either **`IRIS`** or its OpenVMS alias **`EDIT`**:

```dcl
$ IRIS
$ IRIS notes.txt
$ EDIT C:\Projects\app.wcl
$ EDIT config.ini /READONLY
$ IRIS report.txt /SCRIPT=transform.iris /OUTPUT=report_clean.txt
```

### Command Qualifiers

| Qualifier | Description |
| :--- | :--- |
| `[file-spec]` | File to open or create. Defaults to `MAIN.TXT` if omitted. |
| `/READONLY` | Opens the buffer in read-only mode (`[RO]` shown in status bar). All edits and undo pushes are blocked. |
| `/SCRIPT=<file>` | Runs an IRIS automation script non-interactively against the buffer, then saves and exits. |
| `/OUTPUT=<file>` | Saves the resulting buffer to a different file path on exit (ideal with `/SCRIPT=`). |
| `/IRIS`, `/TPU`, `/EVE` | Accepted compatibility qualifiers on `EDIT`. |

### Non-Interactive / Pipe Mode
If `IRIS` is invoked when `stdin` is redirected (not an interactive console), it skips the TUI, runs `/SCRIPT=` if provided, writes `/OUTPUT=` (or the target file), and exits cleanly with `%IRIS-S-BATCH`.

---

## 3. Screen Layout & Status Bar

IRIS adapts dynamically to any terminal size and refreshes immediately on window resize:

```text
   1  $! deploy.wcl - Example script
   2  $ WRITE SYS$OUTPUT "Deploying..."
~
 Buffer: deploy.wcl [1/2]  Modified  Insert  CRLF  WRAP   Line: 2/2  Col: 34  [1/3]
 [Ctrl+S Save] [Ctrl+F Find] [Ctrl+H Repl] [Ctrl+L Goto] [Alt+W Wrap] [Ctrl+G Help] [Esc Cmd] [Ctrl+Z Exit]
```

### Status Bar Indicators

| Indicator | Meaning |
| :--- | :--- |
| `Buffer: <name>` | Active buffer filename. |
| `[1/2]` | Active buffer index and total open buffers (shown when > 1 buffer is open). |
| `Modified` / `Saved` | Whether the active buffer has unsaved changes. |
| `[RO]` | Read-only mode (`/READONLY`). |
| `Insert` / `Overstrk` | Current typing mode (toggled with `Insert`). |
| `CRLF` / `LF` | Line ending format preserved from the file (or set via `SET CRLF` / `SET LF`). |
| `WRAP` | Soft line wrapping is enabled (`Alt+W` or `SET WRAP`). |
| `Line: X/Y  Col: Z` | Current 1-based line number, total lines, and **visual** column (tab-aware). |
| `[i/n]` | Current search match index out of total matches when a search term is active. |

### Bottom Line
- Displays transient status/error messages after an action (e.g., `42 lines written to app.wcl (CRLF)`).
- When idle, shows the quick keybinding hint strip matching the exact active bindings.

---

## 4. Complete Keybinding Reference

### File & Session Controls

| Key | Action |
| :--- | :--- |
| `Ctrl+S` | Quick Save active buffer to disk (removes `.jou` journal on success). |
| `Ctrl+Z` | Save active buffer and exit back to WCL (classic OpenVMS EVE behavior). |
| `Ctrl+Q` | Quit without saving. Prompts if **any** open buffer (active or background) has unsaved edits. |
| `Ctrl+G` | Toggle the built-in Help screen (`Esc` or `Enter` returns to buffer). |
| `Esc` or `Ctrl+B` | Open the EVE `Command:` prompt at the bottom of the screen. |

### Cursor Navigation

| Key | Action |
| :--- | :--- |
| `↑` / `↓` | Move up / down one line, clamping to EOL while remembering your preferred visual column. |
| `←` / `→` | Move left / right one character. |
| `Ctrl+←` / `Ctrl+→` | Jump backward / forward by word. |
| `Home` / `End` | Jump to start / end of current line. |
| `Ctrl+Home` / `Ctrl+End` | Jump to top / bottom of buffer. |
| `Page Up` / `Page Down` | Scroll up / down by one screen height (retaining preferred column). |
| `Ctrl+L` | Open the **Go to line:** prompt (digits only; `Esc`/`Ctrl+C`/`Ctrl+G` cancels). |

### Editing & History

| Key | Action |
| :--- | :--- |
| `Enter` | Split line with **auto-indent** (preserves leading spaces/tabs from the current line). |
| `Tab` | Insert a tab character (displayed on 4-column tab stops). |
| `Backspace` | Delete character before cursor, or join with previous line at column 0. |
| `Delete` | Delete character at cursor, or join with next line at end of line. |
| `Insert` | Toggle `Insert` / `Overstrk` (overstrike) mode. |
| `Ctrl+U` | Undo last change (up to 32 snapshots). |
| `Ctrl+R` | Redo last undone change. |

### Selection & Clipboard

| Key | Action |
| :--- | :--- |
| `Ctrl+A` | Toggle selection mark at the current cursor position (move cursor to highlight). |
| `Ctrl+C` | Copy selected text (or current line if no selection) to pasteboard & Win32 clipboard. |
| `Ctrl+K` | Cut (Kill) selected text or current line to pasteboard & Win32 clipboard. |
| `Ctrl+Y` | Paste (Yank) from Win32 clipboard (or internal pasteboard) at cursor. |

### Search, Replace & View

| Key | Action |
| :--- | :--- |
| `Ctrl+F` | Open interactive **Find:** prompt (case-insensitive, wraps around). |
| `F3` or `Ctrl+N` | Find Next occurrence of the last search string. |
| `Ctrl+H` | Open interactive **Replace find:** → **Replace with:** prompts (replaces all occurrences). |
| `Alt+W` | Toggle soft line wrapping (`WRAP` indicator in status bar; continuation rows marked with `>`). |

### Buffer Switching

| Key | Action |
| :--- | :--- |
| `Alt+→` / `Ctrl+Tab` | Switch to the next open buffer. |
| `Alt+←` / `Ctrl+Shift+Tab` | Switch to the previous open buffer. |

---

## 5. Mouse Support

IRIS enables full Win32 console mouse input:

- **Left-click:** Positions the cursor at the exact clicked character (tab-aware).
- **Left-click & drag:** Highlights and selects text live as you drag across characters and lines.
- **Mouse wheel:** Scrolls the viewport up/down 3 lines at a time.

---

## 6. EVE Command Prompt (`Esc` / `Ctrl+B`)

Press **`Esc`** or **`Ctrl+B`** to open the `Command:` prompt. Use **`↑` / `↓`** to cycle through the last **16** commands. Press `Esc`, `Ctrl+C`, or `Ctrl+G` to cancel.

Command verbs accept unambiguous prefixes (for example, `REP` for `REPLACE`).

| Command | Arguments | Description |
| :--- | :--- | :--- |
| `OPEN` / `GET` | `<filespec>` | Load a file into the current buffer. |
| `SAVE` / `WRITE` | `[filespec]` | Save the buffer to disk (updates target filename if given). |
| `RENAME` | `<filespec>` | Rename the active buffer's target filename without saving yet. |
| `SELECT` | — | Start selection mark at the current cursor position. |
| `COPY` | — | Copy selection (or current line) to pasteboard & Win32 clipboard. |
| `CUT` / `REMOVE` | — | Cut selection (or current line) to pasteboard & Win32 clipboard. |
| `PASTE` | — | Paste clipboard contents at cursor. |
| `INSERT` | `[text \| HERE]` | Insert literal text at cursor, or paste clipboard if `HERE`/omitted. |
| `FIND` | `<text>` | Case-insensitive forward search (wraps around). |
| `REPLACE` | `<old> <new>` | Replace all occurrences of `<old>` with `<new>` across the buffer. |
| `UNDO` / `REDO` | — | Undo or redo the last editing change. |
| `TOP` / `BOTTOM` | — | Jump to the first or last line of the buffer. |
| `GOTO` / `LINE` | `<number>` | Jump to 1-based line `<number>`. |
| `SET` | `WRAP` / `NOWRAP` | Enable or disable soft line wrapping. |
| `SET` | `CRLF` / `LF` | Change the line-ending format used when saving. |
| `BUFFER` | `[filespec]` | Show active buffer info, switch to an already-open buffer, or open a new buffer slot. |
| `NEXT` | — | Cycle to the next open buffer. |
| `SCRIPT` | `<file.iris>` | Execute an IRIS automation script file on the current buffer. |
| `EVAL` | `<command>` | Evaluate a single IRIS command line dynamically. |
| `EXIT` | — | Save the active buffer and exit IRIS. |
| `QUIT` | — | Exit IRIS immediately without saving. |
| `HELP` | — | Display a summary of built-in commands on the message line. |

### Quoted Arguments
Arguments containing spaces can be wrapped in double quotes:

```text
Command: REPLACE "old value" "new value"
Command: OPEN "C:\My Docs\notes.txt"
```

---

## 7. Multiple Buffers & Switching

IRIS supports up to **8** buffers simultaneously in one session:

1. Press `Esc` and run `BUFFER other.txt` (if already open, switches to it; otherwise loads it into a new buffer slot).
2. The status bar displays `[1/2]`, `[2/2]`, etc.
3. Switch instantaneously with:
   - `Alt+→` or `Ctrl+Tab` (next buffer)
   - `Alt+←` or `Ctrl+Shift+Tab` (previous buffer)
   - `Esc` → `NEXT`
4. When pressing **`Ctrl+Q`**, IRIS checks **every** open buffer and warns you how many have unsaved changes before discarding anything.

---

## 8. Selection, Clipboard & Win32 Integration

- Selection works with both keyboard (`Ctrl+A` + arrows) and mouse drag.
- Selected cells render in reverse video.
- `Ctrl+C` and `Ctrl+K` write to both IRIS's internal pasteboard and the **Windows system clipboard (`CF_TEXT`)**, so you can copy directly between IRIS, Windows Terminal, Notepad, VS Code, or your browser.
- `Ctrl+Y` reads from the Windows clipboard first, falling back to the internal pasteboard if empty.

---

## 9. Find, Replace & Search Highlighting

- Press **`Ctrl+F`** (or `Esc` → `FIND text`) to search case-insensitively forward with wrap-around.
- Every visible occurrence of the active search string is highlighted (black on yellow).
- The status bar displays `[current/total]` match counts (e.g., `[2/7]`).
- Press **`F3`** or **`Ctrl+N`** to jump to the next match.
- Press **`Ctrl+H`** (or `Esc` → `REPLACE old new`) to replace all occurrences across the buffer in a single undoable step.

---

## 10. Undo, Redo & Safety Features

### 32-Level Undo / Redo
- Every edit records a snapshot before modifying the buffer (up to **32** levels).
- For files exceeding **10,000 lines**, undo snapshotting pauses automatically to keep editing responsive and memory usage flat.

### Crash-Recovery Journal (`.jou`)
- Every **20** edits to a modified buffer, IRIS writes a recovery journal to `<filename>.jou`.
- Saving the file (`Ctrl+S` or `Ctrl+Z`) deletes `<filename>.jou` automatically.
- If IRIS is reopened on a file that still has a `.jou` journal on disk, it prompts before entering the editor:
  ```text
  %IRIS-W-JOURNAL, Recovery journal found: app.wcl.jou
  Recover unsaved changes from journal? [Y/N]:
  ```
  Choosing `Y` restores the journal contents, keeps the original target filename, and marks the buffer `Modified` so you can review and save with `Ctrl+S`.

### External Modification Warning
- IRIS records the file's last-write timestamp when loading or saving.
- If another program modifies the file on disk while you are editing it, pressing **`Ctrl+S`** warns:
  ```text
  WARNING: File changed on disk! Press Ctrl+S again to overwrite.
  ```
  Pressing `Ctrl+S` a second time confirms the overwrite intentionally.

### Unsaved Multi-Buffer Exit Guard
- Pressing **`Ctrl+Q`** checks all open buffers and requires explicit `Y` confirmation before discarding unsaved edits.

---

## 11. Visual Features & Language Awareness

- **Line-number gutter:** Current line number is highlighted in bright white; inactive lines are muted gray. Wrapped continuation rows display `>`.
- **Comment highlighting (green):** Automatic line-comment detection based on file extension:
  - `.wcl`, `.com`: `!` or `$ !`
  - `.ps1`, `.py`, `.sh`, `.yaml`, `.yml`, `.toml`: `#`
  - `.ini`, `.cfg`: `#` or `;`
  - `.bat`, `.cmd`: `REM ` or `::`
  - `.c`, `.h`, `.cpp`: `//`, `/*`, or leading `*`
  - `.md`: `>` blockquotes or `<!--` comments
- **String highlighting (yellow):** Double-quoted strings (`"..."`) outside comments.
- **Matching bracket highlight (bold cyan):** Placing the cursor on `(`, `)`, `[`, `]`, `{`, or `}` highlights both the bracket and its matching partner (scans up to 4,096 characters).
- **Trailing whitespace markers:** Trailing spaces at the end of a line render as dim dots (`.`) so stray whitespace is easy to spot.

---

## 12. Line Wrapping & Line Endings (`CRLF` / `LF`)

### Soft Line Wrapping
- Press **`Alt+W`** (or `Esc` → `SET WRAP` / `SET NOWRAP`) to toggle soft line wrapping.
- When **enabled** (`WRAP` in the status bar): long lines wrap across multiple screen rows at the right edge, with `>` in the gutter on continuation rows.
- When **disabled**: lines scroll horizontally as you move past the right edge of the window.

### Line Endings
- When loading a file, IRIS detects whether it uses Windows **`CRLF`** (`\r\n`) or Unix **`LF`** (`\n`) and preserves that format on save.
- To convert a file's line endings:
  ```text
  Command: SET LF
  Command: SAVE
  ```
  or `Command: SET CRLF`.

---

## 13. Automation & Batch Scripting (`/SCRIPT=`)

IRIS can transform files non-interactively using `.iris` command scripts—one command per line, with `!` for comments.

### Example Script (`normalize.iris`)
```text
! normalize.iris - Clean up legacy template files
REPLACE "http://" "https://"
REPLACE "v9.2-2026" "v9.5-2026"
SET LF
TOP
```

### Running the Script from WCL
```dcl
$ IRIS template.txt /SCRIPT=normalize.iris /OUTPUT=template_out.txt
```

You can also run a script interactively from inside IRIS:
```text
Command: SCRIPT normalize.iris
```

---

## 14. Troubleshooting & Tips

| Situation | Solution |
| :--- | :--- |
| **`Ctrl+S` or `Ctrl+Z` doesn't reach IRIS** | IRIS disables `ENABLE_PROCESSED_INPUT` so XOFF (`Ctrl+S`) and EOF (`Ctrl+Z`) pass straight to the editor. If running inside a nested PTY wrapper that intercepts flow control, use `Esc` → `SAVE` or `Esc` → `EXIT`. |
| **Want modern quit vs EVE save-and-exit?** | Remember: **`Ctrl+Z`** saves and exits; **`Ctrl+Q`** quits without saving (with confirmation if modified). |
| **Line endings changed unexpectedly?** | Check `CRLF` / `LF` in the status bar; switch anytime with `Esc` → `SET CRLF` or `SET LF`. |
| **File changed externally while editing** | IRIS warns on the first `Ctrl+S`. Press `Ctrl+S` again to overwrite, or `Esc` → `SAVE newname.txt` to save a copy. |
| **Recovering after a crash** | Reopen the same filename in IRIS; if `<file>.jou` exists, enter `Y` at the `%IRIS-W-JOURNAL` prompt. |
| **Large files (> 10,000 lines)** | IRIS disables undo snapshotting automatically above 10,000 lines so navigation and edits stay fast. |
