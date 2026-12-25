@echo off
setlocal
set "ROOT=%~dp0"

if defined WCL_CLANG_PATH (
    set "CLANG=%WCL_CLANG_PATH%"
) else if exist "C:\Program Files\LLVM\bin\clang.exe" (
    set "CLANG=C:\Program Files\LLVM\bin\clang.exe"
) else (
    where clang.exe >nul 2>nul
    if errorlevel 1 (
        echo clang.exe was not found. Install LLVM or set WCL_CLANG_PATH.
        exit /b 1
    )
    set "CLANG=clang.exe"
)

if not exist "%ROOT%build" mkdir "%ROOT%build"

set "BUILD_FLAGS=-fcolor-diagnostics -fansi-escape-codes -std=c17 -O2"
if /i "%~1"=="asan" (
    echo Building with AddressSanitizer and UndefinedBehaviorSanitizer...
    set "BUILD_FLAGS=-fcolor-diagnostics -fansi-escape-codes -std=c17 -g -fsanitize=address,undefined -fno-omit-frame-pointer -O1"
)
if /i "%~1"=="/asan" (
    echo Building with AddressSanitizer and UndefinedBehaviorSanitizer...
    set "BUILD_FLAGS=-fcolor-diagnostics -fansi-escape-codes -std=c17 -g -fsanitize=address,undefined -fno-omit-frame-pointer -O1"
)
if /i "%~1"=="debug" (
    echo Building Debug target...
    set "BUILD_FLAGS=-fcolor-diagnostics -fansi-escape-codes -std=c17 -g -O0"
)
if /i "%~1"=="/debug" (
    echo Building Debug target...
    set "BUILD_FLAGS=-fcolor-diagnostics -fansi-escape-codes -std=c17 -g -O0"
)

setlocal enabledelayedexpansion
set "SRC_LIST="
for /f "usebackq tokens=*" %%F in ("%ROOT%build\sources.txt") do (
    set "SRC_LIST=!SRC_LIST! "%ROOT%src\%%F""
)
"%CLANG%" %BUILD_FLAGS% %SRC_LIST% -o "%ROOT%build\wcl.exe"
endlocal & if errorlevel 1 exit /b %errorlevel%
if errorlevel 1 exit /b %errorlevel%
echo Built "%ROOT%build\wcl.exe"
exit /b 0
