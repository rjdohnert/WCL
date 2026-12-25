param(
    [switch]$SkipBuild,
    [string]$ClangPath = "C:\Program Files\LLVM\bin\clang.exe"
)

$ErrorActionPreference = "Stop"
$sourceRoot = Split-Path -Parent $PSScriptRoot
$repoRoot = Split-Path -Parent $sourceRoot
$sourcesFile = Join-Path $repoRoot "build\sources.txt"
$sourceFiles = Get-Content -LiteralPath $sourcesFile |
    Where-Object { $_.Trim() -and -not $_.Trim().StartsWith("#") } |
    ForEach-Object { Join-Path $sourceRoot $_.Trim() }
$tempRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("wcl-regression-" + [guid]::NewGuid().ToString("N"))
$procedureRoot = Join-Path $tempRoot "procedures"
$fixtureRoot = Join-Path $tempRoot "fixtures"
$executable = Join-Path $tempRoot "wcl-regression.exe"
$script:passed = 0
$script:failed = 0
$script:failures = New-Object System.Collections.Generic.List[string]

function Assert-True {
    param([string]$Name, [bool]$Condition, [string]$Details)
    if ($Condition) {
        $script:passed++
        Write-Host "PASS $Name"
    } else {
        $script:failed++
        $script:failures.Add("$Name -- $Details")
        Write-Host "FAIL $Name -- $Details"
    }
}

function Invoke-Procedure {
    param([string]$Name, [string[]]$Commands, [string[]]$Parameters = @())
    $procedure = Join-Path $procedureRoot ($Name + ".com")
    [System.IO.File]::WriteAllLines($procedure, $Commands, [System.Text.Encoding]::ASCII)
    $processArguments = @("@$procedure") + $Parameters
    $prevEAP = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $outputLines = & $executable @processArguments 2>&1
        $exitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $prevEAP
    }
    return [pscustomobject]@{
        ExitCode = $exitCode
        Output = ($outputLines | Out-String)
    }
}

function Assert-Procedure {
    param(
        [string]$Name,
        [string[]]$Commands,
        [int]$ExpectedExitCode = 0,
        [string]$ExpectedOutput = $null,
        [string]$ForbiddenOutput = $null,
        [string[]]$Parameters = @()
    )
    $result = Invoke-Procedure $Name $Commands $Parameters
    $ok = $result.ExitCode -eq $ExpectedExitCode
    if ($ExpectedOutput) {
        $ok = $ok -and $result.Output -match $ExpectedOutput
    }
    if ($ForbiddenOutput) {
        $ok = $ok -and $result.Output -notmatch $ForbiddenOutput
    }
    $details = "exit=$($result.ExitCode), output=$($result.Output.Trim())"
    Assert-True $Name $ok $details
    return $result
}

try {
    New-Item -ItemType Directory -Path $procedureRoot -Force | Out-Null
    New-Item -ItemType Directory -Path $fixtureRoot -Force | Out-Null

    if (-not $SkipBuild) {
        if (-not (Test-Path -LiteralPath $ClangPath)) {
            $clangCommand = Get-Command clang.exe -ErrorAction SilentlyContinue
            if (-not $clangCommand) {
                throw "clang.exe was not found. Pass -ClangPath or install LLVM."
            }
            $ClangPath = $clangCommand.Source
        }
        $buildOutput = & $ClangPath -fcolor-diagnostics -fansi-escape-codes -std=c17 -g @sourceFiles -o $executable 2>&1
        $buildExitCode = $LASTEXITCODE
        $buildText = $buildOutput | Out-String
        Assert-True "clang build" ($buildExitCode -eq 0) "exit=$buildExitCode $buildText"
        if ($buildExitCode -ne 0) {
            throw "Build failed; regression suite cannot run."
        }
    } else {
        $candidate = Join-Path $sourceRoot "wcl.exe"
        if (-not (Test-Path -LiteralPath $candidate)) {
            throw "No existing wcl.exe found for -SkipBuild."
        }
        Copy-Item -LiteralPath $candidate -Destination $executable
    }

    $builtIns = @(
        "HELP", "DIRECTORY", "SHOW", "TYPE", "COPY", "DELETE", "RENAME", "CREATE",
        "SEARCH", "DEFINE", "ASSIGN", "DEASSIGN", "SET", "SPAWN", "RUN", "STOP", "SUBMIT",
        "OPEN", "READ", "CLOSE", "APPEND", "PRINT", "WRITE", "EXIT", "LOGOUT",
        "ALLOCATE", "MOUNT", "DISMOUNT", "INITIALIZE"
    )
    $helpResult = Assert-Procedure "help-catalog" @("HELP") 0 "Available Commands"
    Assert-True "help reports WCL version" ($helpResult.Output -match "WCL Version: 9\.5-2026") `
        "HELP did not report WCL version 9.5-2026"
    foreach ($verb in $builtIns) {
        Assert-True "help lists $verb" ($helpResult.Output -match "(?m)^\s+$([regex]::Escape($verb))\s+-") `
            "HELP output did not list $verb"
    }
    foreach ($verb in $builtIns | Where-Object { $_ -ne "HELP" }) {
        Assert-Procedure "help-$($verb.ToLowerInvariant())" @("HELP $verb") 0
    }

    $sizeRoot = Join-Path $fixtureRoot "sizes"
    $hiddenRoot = Join-Path $fixtureRoot "hidden"
    $ioRoot = Join-Path $fixtureRoot "io"
    New-Item -ItemType Directory -Path $sizeRoot, $hiddenRoot, $ioRoot -Force | Out-Null
    [System.IO.File]::WriteAllBytes((Join-Path $sizeRoot "zero.bin"), [byte[]]@())
    [System.IO.File]::WriteAllBytes((Join-Path $sizeRoot "one.bin"), [byte[]]@(1))
    [System.IO.File]::WriteAllBytes((Join-Path $sizeRoot "512.bin"), [byte[]]::new(512))
    [System.IO.File]::WriteAllBytes((Join-Path $sizeRoot "513.bin"), [byte[]]::new(513))
    [System.IO.File]::WriteAllText((Join-Path $hiddenRoot "visible.txt"), "visible")
    $hiddenFile = Join-Path $hiddenRoot "hidden.txt"
    [System.IO.File]::WriteAllText($hiddenFile, "hidden")
    (Get-Item -LiteralPath $hiddenFile).Attributes = [System.IO.FileAttributes]::Hidden
    $hiddenDirectory = Join-Path $hiddenRoot "hidden-dir"
    New-Item -ItemType Directory -Path $hiddenDirectory | Out-Null
    (Get-Item -LiteralPath $hiddenDirectory).Attributes = [System.IO.FileAttributes]::Hidden -bor [System.IO.FileAttributes]::Directory
    $sourceFilePath = Join-Path $ioRoot "source.txt"
    $targetFilePath = Join-Path $ioRoot "target.txt"
    [System.IO.File]::WriteAllText($sourceFilePath, "alpha`r`nbeta`r`ngamma`r`n")
    [System.IO.File]::WriteAllText($targetFilePath, "existing`r`n")

    $sizeListing = Assert-Procedure "directory-sizes" @("DIRECTORY `"$sizeRoot`"") 0 "1.00 KB"
    foreach ($size in @("zero.bin", "one.bin", "512.bin", "513.bin")) {
        Assert-True "directory lists $size" ($sizeListing.Output -match [regex]::Escape($size)) "file missing from DIRECTORY"
    }
    foreach ($expected in @("zero.bin\s+0 KB", "one.bin\s+0.01 KB", "512.bin\s+0.50 KB", "513.bin\s+0.50 KB")) {
        Assert-True "directory exact size row $expected" ($sizeListing.Output -match $expected) "exact size row missing"
    }
    $fullListing = Assert-Procedure "directory-full-sizes" @("DIRECTORY `"$sizeRoot`" /FULL") 0 "0.50 KB"
    $defaultHidden = Assert-Procedure "directory-hidden-default" @("DIRECTORY `"$hiddenRoot`"") 0 "visible.txt" "hidden.txt|hidden-dir"
    $allHidden = Assert-Procedure "directory-all-hidden" @("DIRECTORY `"$hiddenRoot`" /ALL") 0 "hidden.txt"
    Assert-True "directory /ALL includes hidden directory" ($allHidden.Output -match "hidden-dir") "hidden directory was not listed"
    $versionRoot = Join-Path $fixtureRoot "versions"
    New-Item -ItemType Directory -Path $versionRoot -Force | Out-Null
    foreach ($version in 1..3) {
        [System.IO.File]::WriteAllText((Join-Path $versionRoot "sample.txt;$version"), "version $version")
    }
    $limitedVersions = Assert-Procedure "directory-version-limit" @(
        "DIRECTORY `"$versionRoot\sample.txt`" /VERSIONS=2"
    ) 0 "sample.txt;3" "sample.txt;1"
    Assert-True "directory /VERSIONS includes second latest" ($limitedVersions.Output -match "sample.txt;2") `
        "second latest version was not listed"
    Assert-Procedure "directory-invalid-version-limit" @(
        "DIRECTORY `"$versionRoot\sample.txt`" /VERSIONS=0"
    ) 1 "BADVERSIONS"

    Assert-Procedure "show-time" @("SHOW TIME") 0 "\d{2}-[A-Z]{3}-\d{4}"
    $memoryReport = Assert-Procedure "show-memory-default-all" @("SHOW MEMORY") 0 "System Memory Resources"
    Assert-True "show memory default includes all standard sections" (
        $memoryReport.Output -match "Physical Memory Usage" -and
        $memoryReport.Output -match "Cache Usage" -and
        $memoryReport.Output -match "Slot Usage" -and
        $memoryReport.Output -match "Dynamic Memory Usage" -and
        $memoryReport.Output -match "Paging File Usage" -and
        $memoryReport.Output -notmatch "Windows mapping|maps to Windows"
    ) "SHOW MEMORY did not include its default DCL report sections"
    Assert-Procedure "show-process" @("SHOW PROCESS") 0 "Process Name"
    Assert-Procedure "show-system" @("SHOW SYSTEM") 0 "Grand total:"
    $systemReport = Assert-Procedure "show-system-release-version" @("SHOW SYSTEM") 0 "Windows release:"
    Assert-True "show system includes OS version" ($systemReport.Output -match "OS version: \d+\.\d+\.\d+") `
        "SHOW SYSTEM omitted the Windows OS version"
    $cacheReport = Assert-Procedure "show-memory-cache" @("SHOW MEMORY /CACHE") 0 "Cache Usage"
    Assert-True "show memory cache selects cache section" (
        $cacheReport.Output -notmatch "Physical Memory Usage|Slot Usage|Dynamic Memory Usage|Paging File Usage"
    ) "SHOW MEMORY/CACHE included unrelated report sections"
    $poolReport = Assert-Procedure "show-memory-pool" @("SHOW MEMORY /POOL") 0 "Dynamic Memory Usage"
    Assert-True "show memory pool selects pool section" (
        $poolReport.Output -notmatch "Physical Memory Usage|Cache Usage|Slot Usage|Paging File Usage"
    ) "SHOW MEMORY/POOL included unrelated report sections"
    Assert-Procedure "show-memory-files" @("SHOW MEMORY /FILES") 0 "Paging File Usage"
    Assert-Procedure "show-memory-slots" @("SHOW MEMORY /SLOTS") 0 "Slot Usage"
    Assert-Procedure "show-memory-physical-pages" @("SHOW MEMORY /PHYSICAL_PAGES") 0 "Physical Memory Usage"
    Assert-Procedure "show-memory-reserved" @("SHOW MEMORY /RESERVED") 0 "Reserved Memory"
    Assert-Procedure "show-memory-bitmap" @("SHOW MEMORY /BITMAP") 0 "Memory Bitmap"
    Assert-Procedure "show-memory-buffer-objects" @("SHOW MEMORY /BUFFER_OBJECTS") 0 "Buffer Objects"
    Assert-Procedure "show-memory-gh-regions" @("SHOW MEMORY /GH_REGIONS") 0 "Granularity Hint Regions"
    Assert-Procedure "show-memory-full-pool" @("SHOW MEMORY /POOL /FULL") 0 "Total kernel memory:"
    Assert-Procedure "show-memory-full-files" @("SHOW MEMORY /FILES /FULL") 0 "Peak usage:"
    Assert-Procedure "show-memory-full-cache" @("SHOW MEMORY /CACHE /FULL") 0 "Configured cache limits|Configured minimum"
    $memoryFullDefault = Assert-Procedure "show-memory-full-default" @("SHOW MEMORY /FULL") 0 "Paging File Usage"
    Assert-True "show memory full alone adds no section detail" (
        $memoryFullDefault.Output -notmatch "Total kernel memory:|Peak usage:|Configured minimum"
    ) "SHOW MEMORY/FULL without a section qualifier should not expand sections"
    Assert-Procedure "show-memory-units" @("SHOW MEMORY /CACHE /UNITS") 0 "bytes"
    Assert-Procedure "show-memory-page" @("SHOW MEMORY /PAGE") 0 "System Memory Resources"
    Assert-Procedure "show-memory-page-save-search" @(
        "SHOW MEMORY /PAGE=SAVE=5 /SEARCH=cache /EXACT /HIGHLIGHT=REVERSE"
    ) 0 "Cache Usage"
    Assert-Procedure "show-memory-page-save-quoted-search" @(
        'SHOW MEMORY /PAGE=SAVE /SEARCH="Cache Usage"'
    ) 0 "Cache Usage"
    Assert-Procedure "show-memory-page-save-abbreviations" @(
        'SHOW MEMORY /PA=SAVE=5 /SEA="Cache Usage"'
    ) 0 "Cache Usage"
    Assert-Procedure "show-memory-page-scroll" @("SHOW MEMORY /PAGE=SCROLL") 0 "System Memory Resources"
    Assert-Procedure "show-memory-page-clear" @("SHOW MEMORY /PAGE=CLEAR_SCREEN") 0 "System Memory Resources"
    Assert-Procedure "show-memory-wrap-requires-save" @("SHOW MEMORY /WRAP") 1 "IVQUAL"
    Assert-Procedure "show-memory-wrap" @("SHOW MEMORY /PAGE=SAVE /WRAP") 0 "System Memory Resources"
    Assert-Procedure "show-memory-nowrap" @("SHOW MEMORY /PAGE=SAVE /NOWRAP") 0 "System Memory Resources"
    Assert-Procedure "show-memory-nooutput" @("SHOW MEMORY /NOOUTPUT") 0 $null `
        "System Memory Resources|Physical Memory Usage|Cache Usage"
    Assert-Procedure "show-memory-page-redirect-conflict" @("SHOW MEMORY /PAGE /OUTPUT=memory.txt") 1 "IVQUAL"
    Assert-Procedure "show-memory-search-requires-page-save" @("SHOW MEMORY /SEARCH=cache") 1 "IVQUAL"
    Assert-Procedure "show-memory-invalid-page-mode" @("SHOW MEMORY /PAGE=UNKNOWN") 1 "IVQUAL"
    Assert-Procedure "show-memory-invalid-save-count" @("SHOW MEMORY /PAGE=SAVE=0") 1 "IVQUAL"
    Assert-Procedure "show-memory-all" @("SHOW MEMORY /ALL") 0 "Paging File Usage"
    Assert-Procedure "show-network" @("SHOW NETWORK") 0 "Internet \(Windows-reported\)"
    Assert-Procedure "show-devices" @("SHOW DEVICES") 0 "Device"
    Assert-Procedure "show-time-difference" @("SHOW TIME /DIFF") 0 "Local-to-UTC difference:"
    $showReportSpec = Join-Path $ioRoot "show-time.txt"
    $showReportPath = Join-Path $ioRoot "show-time.txt;1"
    Assert-Procedure "show-output-file" @("SHOW TIME /OUTPUT=$showReportSpec") 0
    Assert-True "show output contains report" ([System.IO.File]::ReadAllText($showReportPath) -match "\d{2}-[A-Z]{3}-\d{4}") `
        "SHOW/OUTPUT did not write the report"
    $memoryOutputSpec = Join-Path $ioRoot "memory-report.txt"
    $memoryOutputPath = Join-Path $ioRoot "memory-report.txt;1"
    Assert-Procedure "show-memory-output-pool" @(
        "SHOW MEMORY /POOL /OUTPUT=$memoryOutputSpec"
    ) 0
    $memoryOutput = [System.IO.File]::ReadAllText($memoryOutputPath)
    Assert-True "show memory output preserves selected section" (
        $memoryOutput -match "Dynamic Memory Usage" -and
        $memoryOutput -notmatch "Cache Usage|Paging File Usage"
    ) "SHOW MEMORY/OUTPUT did not preserve the /POOL selection"
    Assert-Procedure "show-logical" @(
        "DEFINE WCL_REGRESSION_LOGICAL C:\wcl-regression",
        "SHOW LOGICAL WCL_REGRESSION_LOGICAL"
    ) 0 "WCL_REGRESSION_LOGICAL"
    Assert-Procedure "show-symbol" @("SHOW SYMBOL") 0

    Assert-Procedure "type-tail" @("TYPE `"$sourceFilePath`" /TAIL=2") 0 "beta" "alpha"
    $typeOutputSpec = Join-Path $ioRoot "type-output.txt"
    $typeOutputPath = Join-Path $ioRoot "type-output.txt;1"
    Assert-Procedure "type-output-file" @("TYPE `"$sourceFilePath`" /OUTPUT=$typeOutputSpec") 0
    Assert-True "type output contents" ([System.IO.File]::ReadAllText($typeOutputPath) -eq
        [System.IO.File]::ReadAllText($sourceFilePath)) "TYPE/OUTPUT did not preserve file contents"
    Assert-Procedure "type-nooutput" @("TYPE `"$sourceFilePath`" /NOOUTPUT") 0 $null "alpha|beta|gamma"
    $typePageNl = Assert-Procedure "type-page-nl" @("TYPE/PAGE NL:") 0
    Assert-True "type-page-nl clears screen" ($typePageNl.Output.Contains([char]27 + "[2J")) "TYPE/PAGE NL: did not emit clear screen sequence"
    Assert-Procedure "type-nl" @("TYPE NL:") 0
    Assert-Procedure "type-page-nla0" @("TYPE/PAGE NLA0:") 0
    Assert-Procedure "type-page-file" @("TYPE/PAGE `"$sourceFilePath`"") 0 "alpha"
    Assert-Procedure "type-page-clear-screen" @("TYPE/PAGE=CLEAR_SCREEN `"$sourceFilePath`"") 0 "alpha"
    Assert-Procedure "type-page-scroll" @("TYPE/PAGE=SCROLL `"$sourceFilePath`"") 0 "alpha"
    Assert-Procedure "type-nopage" @("TYPE/NOPAGE `"$sourceFilePath`"") 0 "alpha"
    Assert-Procedure "type-page-output-conflict" @("TYPE/PAGE/OUTPUT=$typeOutputSpec `"$sourceFilePath`"") 1 "IVQUAL"
    Assert-Procedure "type-page-invalid-mode" @("TYPE/PAGE=INVALID `"$sourceFilePath`"") 1 "IVQUAL"
    $copyPreview = Assert-Procedure "copy-dryrun" @("COPY `"$sourceFilePath`" `"$targetFilePath`" /DRYRUN") 0 "DRYRUN"
    Assert-True "copy dry-run leaves target unchanged" ([System.IO.File]::ReadAllText($targetFilePath) -eq "existing`r`n") "target changed during dry-run"
    Assert-Procedure "append-dryrun" @("APPEND `"$sourceFilePath`" `"$targetFilePath`" /DRYRUN") 0 "DRYRUN"
    Assert-True "append dry-run leaves target unchanged" ([System.IO.File]::ReadAllText($targetFilePath) -eq "existing`r`n") "target changed during dry-run"
    $renameTarget = Join-Path $ioRoot "renamed.txt"
    Assert-Procedure "rename-dryrun" @("RENAME `"$sourceFilePath`" `"$renameTarget`" /DRYRUN") 0 "DRYRUN"
    Assert-True "rename dry-run preserves source" (Test-Path -LiteralPath $sourceFilePath) "source missing after dry-run"
    Assert-True "rename dry-run does not create target" (-not (Test-Path -LiteralPath $renameTarget)) "target created during dry-run"
    Assert-Procedure "delete-dryrun" @("DELETE `"$sourceFilePath`" /DRYRUN") 0 "DRYRUN"
    Assert-True "delete dry-run preserves source" (Test-Path -LiteralPath $sourceFilePath) "source deleted during dry-run"
    $newFile = Join-Path $ioRoot "created.txt"
    Assert-Procedure "create-dryrun" @("CREATE `"$newFile`" /DRYRUN") 0 "DRYRUN"
    Assert-True "create dry-run creates no file" (-not (Test-Path -LiteralPath $newFile)) "file created during dry-run"
    Assert-Procedure "search-dryrun" @("SEARCH `"$sourceFilePath`" beta /DRYRUN") 0 "DRYRUN" "alpha|beta|gamma"
    Assert-Procedure "search-limits" @("SEARCH `"$sourceFilePath`" a /SKIP=1 /LIMIT=1 /NUMBERS") 0 "beta"
    Assert-Procedure "search-exact-numbered-heading" @(
        "SEARCH `"$sourceFilePath`" beta /EXACT /NUMBERS /HEADING"
    ) 0 "(?s)source\.txt.*2\s+beta"
    Assert-Procedure "search-nooutput" @(
        "SEARCH `"$sourceFilePath`" beta /NOOUTPUT"
    ) 0 "Found 1 matching record" "beta"
    $searchOutputSpec = Join-Path $ioRoot "search-output.txt"
    $searchOutputPath = Join-Path $ioRoot "search-output.txt;1"
    Assert-Procedure "search-output-file" @(
        "SEARCH `"$sourceFilePath`" beta /OUTPUT=$searchOutputSpec"
    ) 0
    Assert-True "search output contents" ([System.IO.File]::ReadAllText($searchOutputPath) -match "beta") `
        "SEARCH/OUTPUT did not write matching records"
    Assert-Procedure "search-invalid-skip" @(
        "SEARCH `"$sourceFilePath`" beta /SKIP=bad"
    ) 1 "IVQUAL"

    $copyLoggedPath = Join-Path $ioRoot "copy-logged.txt;1"
    Assert-Procedure "copy-log" @(
        "COPY `"$sourceFilePath`" `"$copyLoggedPath`" /LOG"
    ) 0 "copied to"
    Assert-True "copy log creates destination" (Test-Path -LiteralPath $copyLoggedPath) `
        "COPY/LOG did not create its destination"
    $appendTargetPath = Join-Path $ioRoot "append-logged.txt"
    [System.IO.File]::WriteAllText($appendTargetPath, "before`r`n")
    Assert-Procedure "append-log" @(
        "APPEND `"$sourceFilePath`" `"$appendTargetPath`" /LOG"
    ) 0 "appended to"
    Assert-True "append adds source data" ([System.IO.File]::ReadAllText($appendTargetPath) -match "(?s)before.*alpha") `
        "APPEND did not append source data"
    $renameSourcePath = Join-Path $ioRoot "rename-source.txt"
    $renameLoggedPath = Join-Path $ioRoot "rename-logged.txt;1"
    [System.IO.File]::WriteAllText($renameSourcePath, "rename me")
    Assert-Procedure "rename-log" @(
        "RENAME `"$renameSourcePath`" `"$renameLoggedPath`" /LOG"
    ) 0 "renamed to"
    Assert-True "rename moves source" (-not (Test-Path -LiteralPath $renameSourcePath) -and
        (Test-Path -LiteralPath $renameLoggedPath)) "RENAME did not move the file"
    $deleteLoggedPath = Join-Path $ioRoot "delete-logged.txt"
    [System.IO.File]::WriteAllText($deleteLoggedPath, "delete me")
    Assert-Procedure "delete-log" @(
        "DELETE `"$deleteLoggedPath`" /LOG"
    ) 0 "deleted"
    Assert-True "delete removes target" (-not (Test-Path -LiteralPath $deleteLoggedPath)) `
        "DELETE did not remove the file"
    $createDirectory = Join-Path $ioRoot "created-directory"
    Assert-Procedure "create-directory-log" @(
        "CREATE `"$createDirectory`" /DIRECTORY /LOG"
    ) 0 "created"
    Assert-True "create directory qualifier" (Test-Path -LiteralPath $createDirectory -PathType Container) `
        "CREATE/DIRECTORY did not create a directory"
    $printPreview = Assert-Procedure "print-dryrun" @(
        "PRINT `"$sourceFilePath`" /DRYRUN"
    ) 0 "DRYRUN"
    Assert-True "print dry-run does not invoke print" ($printPreview.Output -match "no change was made") `
        "PRINT/DRYRUN did not report a non-mutating preview"

    $definedName = "WCL_REGRESSION_LOGICAL"
    $defineResult = Assert-Procedure "define-dryrun" @(
        "DEFINE $definedName C:\wcl-regression /DRYRUN",
        "SHOW LOGICAL $definedName"
    ) 1 "DRYRUN"
    $deassignResult = Assert-Procedure "deassign-dryrun" @(
        "DEFINE $definedName C:\wcl-regression",
        "DEASSIGN $definedName /DRYRUN",
        "SHOW LOGICAL $definedName"
    ) 0 $definedName
    Assert-True "define dry-run does not define logical" ($defineResult.Output -match "No logical names matched") "logical was created during dry-run"
    Assert-True "deassign dry-run preserves logical" ($deassignResult.Output -match $definedName) "logical missing after dry-run"

    $confirmResult = Assert-Procedure "delete-confirm-noninteractive" @("DELETE `"$sourceFilePath`" /CONFIRM") 1 "NOCONSOLE"
    Assert-True "confirmation fails closed" (Test-Path -LiteralPath $sourceFilePath) "target changed without interactive confirmation"
    Assert-Procedure "initialize-system-volume-dryrun" @(
        "INITIALIZE $($env:SystemDrive)\ /DRYRUN"
    ) 1 "SYSTEMVOLUME|BADDEVICE"

    $readTest = Assert-Procedure "open-read-write-close" @(
        "OPEN/READ INPUT `"$sourceFilePath`"",
        "READ INPUT RECORD",
        "CLOSE INPUT",
        "OPEN/WRITE OUTPUT `"$((Join-Path $ioRoot "written.txt"))`"",
        "WRITE OUTPUT `"regression-output`"",
        "CLOSE OUTPUT",
        "TYPE `"$((Join-Path $ioRoot "written.txt"))`""
    ) 0 "regression-output"
    $appendChannelPath = Join-Path $ioRoot "channel-append.txt"
    [System.IO.File]::WriteAllText($appendChannelPath, "existing`r`n")
    Assert-Procedure "open-append-channel" @(
        "OPEN/APPEND APPEND_CHANNEL `"$appendChannelPath`"",
        'WRITE APPEND_CHANNEL "appended-record"',
        "CLOSE APPEND_CHANNEL"
    ) 0
    Assert-True "OPEN/APPEND appends records" ([System.IO.File]::ReadAllText($appendChannelPath) -match
        "(?s)existing.*appended-record") "OPEN/APPEND did not append"
    $dispositionDeletePath = Join-Path $ioRoot "close-disposition-delete.txt;1"
    Assert-Procedure "close-disposition-delete" @(
        "OPEN/WRITE DELETE_CHANNEL `"$dispositionDeletePath`"",
        'WRITE DELETE_CHANNEL "temporary-record"',
        "CLOSE DELETE_CHANNEL /DISPOSITION=DELETE"
    ) 0
    Assert-True "CLOSE disposition deletes output" (-not (Test-Path -LiteralPath $dispositionDeletePath)) `
        "CLOSE/DISPOSITION=DELETE did not remove the file"

    Write-Host ""
    Write-Host "Procedure control-flow regressions:"
    Assert-Procedure "procedure-if-else-and-string-condition" @(
        'IF 1 .EQ. 1 THEN',
        'WRITE SYS$OUTPUT IF_TRUE',
        'ELSE',
        'WRITE SYS$OUTPUT IF_FALSE',
        'ENDIF',
        'IF "left" .EQS. "left" THEN',
        'WRITE SYS$OUTPUT STRING_TRUE',
        'ENDIF'
    ) 0 "IF_TRUE" "IF_FALSE"
    Assert-Procedure "procedure-dcl-truth-values" @(
        'IF 2 THEN',
        'WRITE SYS$OUTPUT WRONG_EVEN_TRUE',
        'ELSE',
        'WRITE SYS$OUTPUT EVEN_FALSE',
        'ENDIF',
        'IF 3 THEN',
        'WRITE SYS$OUTPUT ODD_TRUE',
        'ENDIF',
        'IF "no" THEN',
        'WRITE SYS$OUTPUT WRONG_NO_TRUE',
        'ELSE',
        'WRITE SYS$OUTPUT NO_FALSE',
        'ENDIF',
        'IF "yes" THEN',
        'WRITE SYS$OUTPUT YES_TRUE',
        'ENDIF',
        'IF "FALSE" THEN',
        'WRITE SYS$OUTPUT WRONG_FALSE_TRUE',
        'ELSE',
        'WRITE SYS$OUTPUT FALSE_FALSE',
        'ENDIF'
    ) 0 'EVEN_FALSE\s+ODD_TRUE\s+NO_FALSE\s+YES_TRUE\s+FALSE_FALSE' 'WRONG_'
    Assert-Procedure "procedure-parenthesized-conditions" @(
        'IF (1 .EQ. 1) .AND. (2 .EQ. 2) THEN',
        'WRITE SYS$OUTPUT GROUPED_AND',
        'ELSE',
        'WRITE SYS$OUTPUT WRONG_AND',
        'ENDIF',
        'IF ((1 .EQ. 0) .OR. (3 .EQ. 3)) THEN',
        'WRITE SYS$OUTPUT GROUPED_OR',
        'ENDIF'
    ) 0 'GROUPED_AND' 'WRONG_AND'
    Assert-Procedure "procedure-condition-overflow" @(
        'IF 999999999999999999999999 .EQ. 1 THEN',
        'WRITE SYS$OUTPUT WRONG_OVERFLOW'
    ) 1 'PROCCOND'
    $quotedApostropheCommand = 'WRITE SYS$OUTPUT "Hello ' + "''" + "VALUE'" + '"'
    Assert-Procedure "procedure-apostrophe-substitution" @(
        'VALUE = "World"',
        "WRITE SYS$OUTPUT 'VALUE'",
        $quotedApostropheCommand,
        'WRITE SYS$OUTPUT "&&VALUE"'
    ) 0 'World\s+Hello World\s+&VALUE'
    Assert-Procedure "procedure-line-continuation" @(
        'WRITE SYS$OUTPUT "continued" -',
        '$ "command"',
        'WRITE SYS$OUTPUT "second" -',
        '    "continuation"'
    ) 0 'continued command\s+second continuation'
    Assert-Procedure "procedure-unfinished-continuation" @(
        'WRITE SYS$OUTPUT unfinished -'
    ) 1 'PROCREAD'
    $loopResult = Assert-Procedure "procedure-goto-loop" @(
        'count = 0',
        'loop:',
        'IF count .EQ. 3 THEN GOTO done',
        'count = &count + 1',
        'GOTO loop',
        'done:',
        'WRITE SYS$OUTPUT count'
    ) 0 '3'
    Assert-Procedure "procedure-gosub-return" @(
        'GOSUB subroutine',
        'WRITE SYS$OUTPUT AFTER_SUBROUTINE',
        'EXIT 0',
        'subroutine:',
        'WRITE SYS$OUTPUT IN_SUBROUTINE',
        'RETURN'
    ) 0 'IN_SUBROUTINE' 'UNREACHABLE'
    Assert-Procedure "procedure-gosub-restores-if" @(
        'IF 1 .EQ. 1 THEN',
        'GOSUB nested',
        'WRITE SYS$OUTPUT IF_RESTORED',
        'ELSE',
        'WRITE SYS$OUTPUT WRONG_BRANCH',
        'ENDIF',
        'EXIT 0',
        'nested:',
        'WRITE SYS$OUTPUT IN_NESTED',
        'RETURN'
    ) 0 'IF_RESTORED' 'WRONG_BRANCH'
    Assert-Procedure "procedure-error-goto" @(
        'ON ERROR GOTO recovered',
        'WCL_COMMAND_THAT_DOES_NOT_EXIST',
        'WRITE SYS$OUTPUT WRONG_CONTINUATION',
        'recovered:',
        'WRITE SYS$OUTPUT ERROR_RECOVERED'
    ) 0 'ERROR_RECOVERED' 'WRONG_CONTINUATION'
    Assert-Procedure "procedure-error-then" @(
        'ON ERROR THEN WRITE SYS$OUTPUT ERROR_HANDLER_RAN',
        'WCL_COMMAND_THAT_DOES_NOT_EXIST',
        'WRITE SYS$OUTPUT PROCEDURE_CONTINUED'
    ) 0 'ERROR_HANDLER_RAN' 'WCL_COMMAND_THAT_DOES_NOT_EXIST'
    Assert-Procedure "procedure-set-noon" @(
        'SET NOON',
        'WCL_COMMAND_THAT_DOES_NOT_EXIST',
        'WRITE SYS$OUTPUT CONTINUED_AFTER_ERROR'
    ) 0 'CONTINUED_AFTER_ERROR'
    Assert-Procedure "procedure-set-verify" @(
        'WRITE SYS$OUTPUT BEFORE_VERIFY',
        'SET VERIFY',
        'WRITE SYS$OUTPUT VERIFY_ON',
        'SET NOVERIFY',
        'WRITE SYS$OUTPUT VERIFY_OFF'
    ) 0 '\$\s+WRITE SYS\$OUTPUT VERIFY_ON\s+VERIFY_ON\s+\$\s+SET NOVERIFY\s+VERIFY_OFF' '\$\s+WRITE SYS\$OUTPUT VERIFY_OFF'
    Assert-Procedure "procedure-verify-lexical" @(
        'WRITE SYS$OUTPUT F$VERIFY()',
        'WRITE SYS$OUTPUT F$VERIFY(1)',
        'WRITE SYS$OUTPUT F$ENVIRONMENT("VERIFY_PROCEDURE")',
        'OLD = F$VERIFY(0)',
        'WRITE SYS$OUTPUT OLD',
        'WRITE SYS$OUTPUT F$VERIFY(,1)',
        'WRITE SYS$OUTPUT F$ENVIRONMENT("VERIFY_IMAGE")',
        'IMAGE_OLD = F$VERIFY(,0)',
        'WRITE SYS$OUTPUT F$ENVIRONMENT("VERIFY_IMAGE")'
    ) 0 '0\s+0\s+\$\s+WRITE SYS\$OUTPUT F\$ENVIRONMENT\("VERIFY_PROCEDURE"\)\s+1\s+\$\s+OLD = F\$VERIFY\(0\)\s+1\s+0\s+1\s+0'
    Assert-Procedure "procedure-set-ambiguous-abbreviation" @(
        'SET N'
    ) 1 'AMBIG'
    Assert-Procedure "procedure-return-status" @(
        'RETURN 17'
    ) 17

    $childProcedure = Join-Path $procedureRoot "nested-child.com"
    [System.IO.File]::WriteAllLines($childProcedure, @('WRITE SYS$OUTPUT P1'), [System.Text.Encoding]::ASCII)
    $nestedChildCall = '@"' + $childProcedure + '" "child-value"'
    Assert-Procedure "procedure-nested-parameter-scope" @(
        'WRITE SYS$OUTPUT P1',
        $nestedChildCall,
        'WRITE SYS$OUTPUT P1'
    ) 0 'parent-value\s+child-value\s+parent-value' $null -Parameters @('parent-value')
    Assert-Procedure "procedure-parameter-limit" @(
        'WRITE SYS$OUTPUT P1'
    ) 1 'PROCLIMIT' $null -Parameters @('1','2','3','4','5','6','7','8','9')

    $cleanupFile = Join-Path $ioRoot "nested-channel-cleanup.txt"
    $cleanupChild = Join-Path $procedureRoot "nested-channel-child.com"
    [System.IO.File]::WriteAllLines($cleanupChild, @(
        "OPEN/WRITE CHILD `"$cleanupFile`"",
        'WRITE CHILD "nested-cleanup-record"'
    ), [System.Text.Encoding]::ASCII)
    $cleanupCall = '@"' + $cleanupChild + '"'
    Assert-Procedure "procedure-nested-channel-cleanup" @(
        $cleanupCall,
        "OPEN/READ CHECK `"$cleanupFile`"",
        'READ CHECK VALUE',
        'WRITE SYS$OUTPUT VALUE',
        'CLOSE CHECK'
    ) 0 'nested-cleanup-record'

    for ($index = 0; $index -lt 9; $index++) {
        $chainPath = Join-Path $procedureRoot ("depth-{0}.com" -f $index)
        if ($index -lt 8) {
            $nextPath = Join-Path $procedureRoot ("depth-{0}.com" -f ($index + 1))
            [System.IO.File]::WriteAllLines($chainPath, @('@"' + $nextPath + '"'), [System.Text.Encoding]::ASCII)
        } else {
            [System.IO.File]::WriteAllLines($chainPath, @('WRITE SYS$OUTPUT DEPTH_LIMIT_REACHED'), [System.Text.Encoding]::ASCII)
        }
    }
    Assert-Procedure "procedure-nesting-limit" @(
        '@"' + (Join-Path $procedureRoot "depth-0.com") + '"'
    ) 1 'PROCLIMIT'

    Assert-Procedure "external-path-launch" @("where.exe cmd.exe") 0 "cmd.exe"
    Assert-Procedure "invalid-qualifier" @("DIRECTORY `"$sizeRoot`" /BOGUS") 1 "IVQUAL"
    Assert-Procedure "invalid-type-qualifier" @("TYPE `"$sourceFilePath`" /BOGUS") 1 "IVQUAL"
    Assert-Procedure "invalid-search-qualifier" @("SEARCH `"$sourceFilePath`" beta /BOGUS") 1 "IVQUAL"
    Assert-Procedure "invalid-copy-qualifier" @("COPY `"$sourceFilePath`" `"$targetFilePath`" /BOGUS") 1 "IVQUAL"
    Assert-Procedure "invalid-open-qualifier" @("OPEN/BOGUS INPUT `"$sourceFilePath`"") 1 "IVQUAL"
    Assert-Procedure "invalid-show-qualifier" @("SHOW PROCESS /BOGUS") 1 "IVQUAL"
    Assert-Procedure "invalid-set-subcommand" @("SET BOGUS VALUE") 1 "IVSUBVERB"
    Assert-Procedure "directory-command-abbreviation" @("DIR `"$sizeRoot`"") 0 "zero.bin"
    Assert-Procedure "invalid-argument" @("COPY") 1 "INSFARG"
    Assert-Procedure "stop-requires-target" @("STOP") 1 "IVQUAL"
    Assert-Procedure "stop-invalid-process-id" @("STOP/ID=0") 1 "IVQUAL"
    Assert-Procedure "stop-missing-process-name" @("STOP WCL_NO_SUCH_PROCESS.exe") 1 "NOPROCESS"
    $pwshBin = if (Test-Path (Join-Path $PSHOME "pwsh.exe")) { (Join-Path $PSHOME "pwsh.exe") } else { (Join-Path $PSHOME "powershell.exe") }
    $stopTarget = Start-Process -FilePath $pwshBin `
        -ArgumentList @("-NoProfile", "-Command", "Start-Sleep -Seconds 30") `
        -PassThru -WindowStyle Hidden
    try {
        Assert-Procedure "stop-ambiguous-image-name" @("STOP $($stopTarget.ProcessName).exe /DRYRUN") 1 "AMBIGPROC"
        Assert-Procedure "stop-dryrun" @("STOP/ID=$($stopTarget.Id) /DRYRUN") 0 "DRYRUN"
        $stopTarget.Refresh()
        Assert-True "stop dry-run preserves process" (-not $stopTarget.HasExited) `
            "STOP/DRYRUN terminated the target process"
        Assert-Procedure "stop-confirm-noninteractive" @(
            "STOP/ID=$($stopTarget.Id) /CONFIRM"
        ) 1 "NOCONSOLE"
        $stopTarget.Refresh()
        Assert-True "stop confirmation fails closed" (-not $stopTarget.HasExited) `
            "STOP/CONFIRM terminated a process without interactive confirmation"
        Assert-Procedure "stop-by-id" @("STOP/ID=$($stopTarget.Id)") 0 "PROCESSSTOP"
        Assert-True "stop-by-id terminates target" ($stopTarget.WaitForExit(5000)) `
            "STOP/ID did not terminate the target process"
    } finally {
        $stopTarget.Refresh()
        if (-not $stopTarget.HasExited) {
            Stop-Process -Id $stopTarget.Id -Force
        }
    }
    $stopName = "wcl-stop-target-$([guid]::NewGuid().ToString('N')).exe"
    $stopNamePath = Join-Path $tempRoot $stopName
    Copy-Item -LiteralPath $executable -Destination $stopNamePath
    $stopNameStart = New-Object System.Diagnostics.ProcessStartInfo
    $stopNameStart.FileName = $stopNamePath
    $stopNameStart.UseShellExecute = $false
    $stopNameStart.CreateNoWindow = $true
    $stopNameStart.RedirectStandardInput = $true
    $stopNameStart.RedirectStandardOutput = $true
    $stopNameStart.RedirectStandardError = $true
    $stopNameTarget = [System.Diagnostics.Process]::Start($stopNameStart)
    try {
        Assert-Procedure "stop-by-image-name" @("STOP $stopName") 0 "PROCESSSTOP"
        Assert-True "stop-by-name terminates target" ($stopNameTarget.WaitForExit(5000)) `
            "STOP by image name did not terminate the target process"
    } finally {
        $stopNameTarget.Refresh()
        if (-not $stopNameTarget.HasExited) {
            $stopNameTarget.Kill()
            $stopNameTarget.WaitForExit(5000) | Out-Null
        }
    }
    Assert-Procedure "run-dryrun" @("RUN `"$env:ComSpec`" /DRYRUN") 0 "DRYRUN"
    Assert-Procedure "spawn-dryrun" @("SPAWN /DRYRUN") 0 "DRYRUN"
    Assert-Procedure "submit-dryrun" @(
        "SUBMIT `"$childProcedure`" /AFTER=2099-12-31T23:59 /DRYRUN"
    ) 0 "DRYRUN"

    # MONITOR Tests
    Assert-Procedure "monitor-default" @("MONITOR") 0 "SYSTEM OVERVIEW"
    Assert-Procedure "monitor-cpu" @("MONITOR CPU") 0 "CPU MULTIPROCESSOR SYSTEM"
    Assert-Procedure "monitor-processes" @("MONITOR PROCESSES") 0 "TOP CPU TIME PROCESSES"
    Assert-Procedure "monitor-disk" @("MONITOR DISK") 0 "DISK I/O STATISTICS"
    Assert-Procedure "monitor-page" @("MONITOR PAGE") 0 "PAGE MANAGEMENT STATISTICS"
    Assert-Procedure "monitor-modes" @("MONITOR MODES") 0 "PROCESSOR MODES"
    Assert-Procedure "monitor-states" @("MONITOR STATES") 0 "PROCESS SCHEDULING STATES"
    Assert-Procedure "monitor-io" @("MONITOR IO") 0 "I/O SYSTEM STATISTICS"
    Assert-Procedure "monitor-all" @("MONITOR ALL") 0 "SYSTEM PERFORMANCE SUMMARY"
    Assert-Procedure "monitor-dryrun" @("MONITOR CPU /INTERVAL=2 /COUNT=5 /DRYRUN") 0 "DRYRUN"
    Assert-Procedure "monitor-confirm-noninteractive" @("MONITOR /CONFIRM") 1 "NOCONSOLE"
    Assert-Procedure "monitor-summary" @("MONITOR /INTERVAL=1 /COUNT=2 /SUMMARY") 0 "MONITOR SUMMARY REPORT"

    $monOutFile = Join-Path $tempRoot "mon_out.txt"
    Assert-Procedure "monitor-output" @("MONITOR /OUTPUT=`"$monOutFile`" /INTERVAL=1 /COUNT=1 /NODISPLAY") 0
    Assert-True "monitor output file created" (Test-Path -LiteralPath $monOutFile) "MONITOR /OUTPUT did not create report file"

    $monRecFile = Join-Path $tempRoot "mon_rec.dat"
    Assert-Procedure "monitor-record" @("MONITOR /RECORD=`"$monRecFile`" /INTERVAL=1 /COUNT=1 /NODISPLAY") 0
    Assert-True "monitor record file created" (Test-Path -LiteralPath $monRecFile) "MONITOR /RECORD did not create log file"
    Assert-Procedure "monitor-playback" @("MONITOR /PLAYBACK=`"$monRecFile`" /INTERVAL=0") 0 "PLAYBACK: SYSTEM"

    # New Lexical Functions Tests
    Assert-Procedure "lexical-type" @(
        "n = 42",
        "s = `"hello`"",
        "t1 = F`$TYPE(`"n`")",
        "t2 = F`$TYPE(`"s`")",
        "t3 = F`$TYPE(`"missing_sym`")",
        "WRITE SYS`$OUTPUT `"T1=''t1' T2=''t2' T3=[''t3']`""
    ) 0 "T1=INTEGER T2=STRING T3=\[\]"
    Assert-Procedure "lexical-cvtime" @(
        "d = F`$CVTIME(`"24-DEC-2026 16:30:00.00`", `"COMPARISON`", `"DATE`")",
        "y = F`$CVTIME(`"24-DEC-2026 16:30:00.00`", `"ABSOLUTE`", `"YEAR`")",
        "WRITE SYS`$OUTPUT `"''d' Y=''y'`""
    ) 0 "2026-12-24 Y=2026"
    Assert-Procedure "lexical-user-proc-dir-mode" @(
        "u = F`$USER()",
        "p = F`$PROCESS()",
        "d = F`$DIRECTORY()",
        "m = F`$MODE()",
        "WRITE SYS`$OUTPUT `"U=''u' P=''p' D=''d' M=''m'`""
    ) 0 "M=BATCH"
    Assert-Procedure "lexical-message" @(
        "WRITE SYS`$OUTPUT F`$MESSAGE(0)"
    ) 0 "%WIN32-S-0"
    Assert-Procedure "lexical-fao" @(
        "out = F`$FAO(`"VAL=!AS NUM=!4ZL HEX=!XL`", `"OK`", 7, 255)",
        "WRITE SYS`$OUTPUT out"
    ) 0 "VAL=OK NUM=0007 HEX=FF"
    Assert-Procedure "lexical-cvui-cvsi" @(
        "u = F`$CVUI(0, 8, `"A`")",
        "s = F`$CVSI(0, 8, `"A`")",
        "WRITE SYS`$OUTPUT `"U=''u' S=''s'`""
    ) 0 "U=65 S=65"
    Assert-Procedure "lexical-unique" @(
        "g = F`$UNIQUE()",
        "WRITE SYS`$OUTPUT g"
    ) 0 "[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}"
    Assert-Procedure "lexical-getqui" @(
        "j = F`$GETQUI(`"JOB_COUNT`")",
        "WRITE SYS`$OUTPUT `"JOBS=''j'`""
    ) 0 "JOBS=\d+"

    # SUBROUTINE / CALL / ENDSUBROUTINE & DECK / EOD Tests
    Assert-Procedure "procedure-subroutine-call" @(
        "`$ P1 = `"OUTER`"",
        "`$ CALL GREET `"WORLD`" `"42`"",
        "`$ WRITE SYS`$OUTPUT `"AFTER=''P1'`"",
        "`$ EXIT",
        "`$ GREET: SUBROUTINE",
        "`$ WRITE SYS`$OUTPUT `"SUB=''P1':''P2'`"",
        "`$ ENDSUBROUTINE"
    ) 0 "SUB=WORLD:42[\s\S]*AFTER=OUTER"
    Assert-Procedure "procedure-deck-eod" @(
        "`$ TYPE SYS`$INPUT",
        "`$ DECK",
        "INLINE_DECK_LINE_1",
        "INLINE_DECK_LINE_2",
        "`$ EOD"
    ) 0 "INLINE_DECK_LINE_1[\s\S]*INLINE_DECK_LINE_2"

    # New Verbs Tests
    Assert-Procedure "deallocate-dryrun" @("DEALLOCATE C: /DRYRUN") 0 "DRYRUN"
    $m1 = Join-Path $fixtureRoot "merge1.txt"
    $m2 = Join-Path $fixtureRoot "merge2.txt"
    $mout = Join-Path $fixtureRoot "merged.txt"
    [System.IO.File]::WriteAllLines($m1, @("apple", "cherry"), [System.Text.Encoding]::ASCII)
    [System.IO.File]::WriteAllLines($m2, @("banana", "cherry", "date"), [System.Text.Encoding]::ASCII)
    Assert-Procedure "merge-files" @("MERGE `"$m1`" `"$m2`" `"$mout`" /NODUPLICATES /LOG") 0 "Merged 4 records"
    $moutVersioned = "$mout;1"
    $moutActual = if (Test-Path -LiteralPath $moutVersioned) { $moutVersioned } else { $mout }
    Assert-True "merge output sorted deduped" ((Get-Content -LiteralPath $moutActual) -join "," -eq "apple,banana,cherry,date") "MERGE output mismatch"
    Assert-Procedure "cancel-dryrun" @("CANCEL 99 /DRYRUN") 0 "DRYRUN"
    Assert-Procedure "attach-nojobs" @("ATTACH") 0 "NOJOBS"
    Assert-Procedure "request-message" @("REQUEST `"Backup ready`" /TO=OPS") 0 "OPCOM[\s\S]*Backup ready"
    Assert-Procedure "license-verb" @("LICENSE /BRIEF") 0 "WINDOWS_OS"
    Assert-Procedure "message-verb" @("MESSAGE 0") 0 "%WIN32-S-0"

    # New SET Subcommands Tests
    Assert-Procedure "set-security-dryrun" @("SET SECURITY `"$m1`" /ACL=`"Users:RX`" /DRYRUN") 0 "DRYRUN"
    Assert-Procedure "set-network-dryrun" @("SET NETWORK `"Ethernet`" DISABLE /DRYRUN") 0 "DRYRUN"
    Assert-Procedure "set-queue-dryrun" @("SET QUEUE WCL_TEST DISABLE /DRYRUN") 0 "DRYRUN"
    Assert-Procedure "set-symbol" @("SET SYMBOL TEST_S HELLO", "WRITE SYS`$OUTPUT TEST_S") 0 "HELLO"
    Assert-Procedure "set-key" @("SET KEY F5 `"SHOW TIME`"") 0 "KEYDEF"

    # Internal HELP Check
    Assert-Procedure "help-lexical-new" @("HELP LEXICAL") 0 "F\`$FAO[\s\S]*F\`$UNIQUE[\s\S]*F\`$GETQUI"
    Assert-Procedure "help-procedure-new" @("HELP PROCEDURE") 0 "SUBROUTINE[\s\S]*DECK \[/DOLLARS=str\] / EOD"
    Assert-Procedure "help-merge" @("HELP MERGE") 0 "MERGE input-file1"
    Assert-Procedure "help-message" @("HELP MESSAGE") 0 "MESSAGE \[status-code\]"

    # Redirection & Scripting Improvements Tests
    $redirOut = Join-Path $fixtureRoot "redir_out.txt"
    $redirErr = Join-Path $fixtureRoot "redir_err.txt"
    Assert-Procedure "redir-stdout-append" @(
        "WRITE SYS`$OUTPUT `"FIRST`" > `"$redirOut`"",
        "WRITE SYS`$OUTPUT `"SECOND`" >> `"$redirOut`""
    ) 0
    Assert-True "redir stdout append contents" ((Get-Content -LiteralPath $redirOut) -join "," -eq "FIRST,SECOND") "stdout redirection mismatch"

    Assert-Procedure "redir-stderr" @(
        "DELETE `"$fixtureRoot\no_such_file_xyz.tmp`" 2> `"$redirErr`""
    ) 1
    Assert-True "redir stderr captured" ((Get-Content -LiteralPath $redirErr -Raw) -match "%WCL-E-") "stderr redirection did not capture error"

    $userOut = Join-Path $fixtureRoot "def_user_out.txt"
    Assert-Procedure "define-user-sysoutput" @(
        "DEFINE/USER SYS`$OUTPUT `"$userOut`"",
        "WRITE SYS`$OUTPUT `"CAPTURED_VIA_DEFINE_USER`"",
        "WRITE SYS`$OUTPUT `"BACK_TO_CONSOLE`""
    ) 0 "BACK_TO_CONSOLE"
    Assert-True "define/user redirected once" ((Get-Content -LiteralPath $userOut -Raw) -match "CAPTURED_VIA_DEFINE_USER") "DEFINE/USER SYS`$OUTPUT failed"

    $extOut = Join-Path $fixtureRoot "ext_redir.txt"
    Assert-Procedure "external-handle-inherit" @(
        "`"$env:ComSpec`" /c echo EXT_OK > `"$extOut`""
    ) 0
    Assert-True "external process stdout inherited" ((Get-Content -LiteralPath $extOut -Raw) -match "EXT_OK") "CreateProcessA did not inherit redirected stdout"

    Assert-Procedure "write-plus-concat" @(
        "CNT = 7",
        "WRITE SYS`$OUTPUT `"Count: `" + CNT"
    ) 0 "Count: 7"

    $eofFile = Join-Path $fixtureRoot "eof_lines.txt"
    [System.IO.File]::WriteAllLines($eofFile, @("L1", "L2"), [System.Text.Encoding]::ASCII)
    Assert-Procedure "read-eof-branch" @(
        "`$ OPEN/READ CH `"$eofFile`"",
        "`$ LOOP:",
        "`$ READ/END_OF_FILE=DONE CH REC",
        "`$ WRITE SYS`$OUTPUT `"R=`" + REC",
        "`$ GOTO LOOP",
        "`$ DONE:",
        "`$ CLOSE CH",
        "`$ WRITE SYS`$OUTPUT `"EOF_REACHED`""
    ) 0 "R=L1[\s\S]*R=L2[\s\S]*EOF_REACHED"

    Assert-Procedure "deck-dollars" @(
        "`$ TYPE SYS`$INPUT",
        "`$ DECK /DOLLARS=END_HERE",
        "`$ LITERAL_DOLLAR_DATA",
        "END_HERE"
    ) 0 "LITERAL_DOLLAR_DATA"

    Assert-Procedure "on-warning-handler" @(
        "`$ ON WARNING THEN WRITE SYS`$OUTPUT `"WARN_HANDLED`"",
        "`$ ATTACH"
    ) 0 "NOJOBS"

    # Developer Tools Tests (DRYRUN + HELP DEVTOOLS)
    Assert-Procedure "help-devtools" @("HELP DEVTOOLS") 0 "CC / CXX[\s\S]*LINK[\s\S]*LIBRARY[\s\S]*MMS[\s\S]*CMS"
    Assert-Procedure "dev-cc-dryrun" @("CC main.c /OBJECT=main.obj /OPTIMIZE /DEBUG /STANDARD=c17 /DRYRUN") 0 "clang\.exe"
    Assert-Procedure "dev-cc-msvc-dryrun" @("CC main.c /OBJECT=main.obj /MSVC /DRYRUN") 0 "cl\.exe"
    Assert-Procedure "dev-cxx-dryrun" @("CXX app.cpp /OBJECT=app.obj /STANDARD=c++20 /DRYRUN") 0 "clang\+\+\.exe"
    Assert-Procedure "dev-fortran-dryrun" @("FORTRAN test.f90 /OBJECT=test.obj /DRYRUN") 0 "flang\.exe"
    Assert-Procedure "dev-macro-dryrun" @("MACRO test.asm /OBJECT=test.obj /DRYRUN") 0 "llvm-ml64\.exe"
    Assert-Procedure "dev-link-dryrun" @("LINK main.obj /EXECUTABLE=app.exe /DEBUG /SUBSYSTEM=CONSOLE /DRYRUN") 0 "lld-link\.exe"
    Assert-Procedure "dev-link-msvc-dryrun" @("LINK main.obj /EXECUTABLE=app.exe /MSVC /DRYRUN") 0 "link\.exe"
    Assert-Procedure "dev-library-dryrun" @("LIBRARY mylib.lib main.obj /CREATE /DRYRUN") 0 "llvm-lib\.exe"
    Assert-Procedure "dev-library-msvc-dryrun" @("LIBRARY mylib.lib main.obj /CREATE /MSVC /DRYRUN") 0 "lib\.exe"
    Assert-Procedure "dev-debug-dryrun" @("DEBUG app.exe /DRYRUN") 0 "lldb\.exe"
    Assert-Procedure "dev-mms-dryrun" @("MMS /DESCRIPTION=Makefile /DRYRUN") 0 "nmake\.exe"
    Assert-Procedure "dev-resource-dryrun" @("RESOURCE app.rc /OUTPUT=app.res /DRYRUN") 0 "llvm-rc\.exe"
    Assert-Procedure "dev-format-dryrun" @("FORMAT main.c /INPLACE /STYLE=LLVM /DRYRUN") 0 "clang-format\.exe"
    Assert-Procedure "dev-tidy-dryrun" @("TIDY main.c /DRYRUN") 0 "clang-tidy\.exe"
    Assert-Procedure "dev-cms-dryrun" @("CMS STATUS /DRYRUN") 0 "git\.exe"
    Assert-Procedure "dev-analyze-object-dryrun" @("ANALYZE main.obj /OBJECT /DRYRUN") 0 "llvm-readobj\.exe"
    Assert-Procedure "dev-analyze-pdb-dryrun" @("ANALYZE app.pdb /PDB /DRYRUN") 0 "llvm-pdbutil\.exe"

    # Cloud & Container Tests
    Assert-Procedure "help-cloud" @("HELP CLOUD") 0 "CONTAINER[\s\S]*KUBE[\s\S]*AZURE[\s\S]*AWS[\s\S]*F\`$CLOUD"
    Assert-Procedure "cloud-container-list-dryrun" @("CONTAINER LIST /ALL /DRYRUN") 0 "docker\.exe ps -a"
    Assert-Procedure "cloud-container-run-dryrun" @("CONTAINER RUN nginx /NAME=web /PORT=8080:80 /DETACH /DRYRUN") 0 "run -d --name web -p 8080:80 nginx"
    Assert-Procedure "cloud-container-podman-wsl" @("CONTAINER LIST /PODMAN /WSL /DRYRUN") 0 "wsl\.exe`" podman ps"
    Assert-Procedure "cloud-container-confirm-noninteractive" @("CONTAINER PRUNE /CONFIRM") 1 "NOCONSOLE|NOTOOL"
    Assert-Procedure "cloud-kube-get-dryrun" @("KUBE GET pods /NAMESPACE=prod /OUTPUT=wide /DRYRUN") 0 "kubectl\.exe get pods -n prod -o wide"
    Assert-Procedure "cloud-kube-scale-dryrun" @("KUBE SCALE `"deployment/api`" /REPLICAS=3 /NAMESPACE=prod /DRYRUN") 0 "scale deployment/api --replicas=3 -n prod"
    Assert-Procedure "cloud-kube-helm-dryrun" @("KUBE HELM list /NAMESPACE=prod /DRYRUN") 0 "helm\.exe -n prod list"
    Assert-Procedure "cloud-azure-vm-dryrun" @("AZURE VM LIST /GROUP=my-rg /DRYRUN") 0 "az\.cmd vm LIST --resource-group my-rg"
    Assert-Procedure "cloud-azure-aks-dryrun" @("AZURE AKS CREDENTIALS my-cluster /GROUP=my-rg /DRYRUN") 0 "get-credentials my-cluster --resource-group my-rg"
    Assert-Procedure "cloud-aws-s3-dryrun" @("AWS S3 LIST `"s3://my-bucket/`" /REGION=us-east-1 /DRYRUN") 0 "aws\.exe s3 ls s3://my-bucket/ --region us-east-1"
    Assert-Procedure "cloud-aws-eks-dryrun" @("AWS EKS KUBECONFIG my-cluster /REGION=us-west-2 /DRYRUN") 0 "update-kubeconfig --name my-cluster --region us-west-2"
    Assert-Procedure "cloud-copy-s3-dryrun" @("COPY local.txt `"s3://my-bucket/local.txt`" /DRYRUN") 0 "aws\.exe s3 cp"
    Assert-Procedure "cloud-copy-az-dryrun" @("COPY local.txt `"az://my-cont/local.txt`" /DRYRUN") 0 "az\.cmd storage blob upload"
    Assert-Procedure "cloud-show-container" @("SHOW CONTAINER") 0 "Container Runtime Status"
    Assert-Procedure "cloud-show-kube" @("SHOW KUBE") 0 "Kubernetes CLI Status"
    Assert-Procedure "cloud-show-azure" @("SHOW AZURE") 0 "Azure CLI Status"
    Assert-Procedure "cloud-show-aws" @("SHOW AWS") 0 "AWS CLI Status"
    Assert-Procedure "cloud-lexical-fcloud" @(
        "w = F`$CLOUD(`"WSL_AVAILABLE`")",
        "e = F`$CLOUD(`"CONTAINER_ENGINE`")",
        "WRITE SYS`$OUTPUT `"WSL=`" + w + `" ENG=`" + e"
    ) 0 "WSL=TRUE ENG="

    # HTTP Tools Tests (CURL & WGET)
    Assert-Procedure "http-help-curl" @("HELP CURL") 0 "CURL `"url`""
    Assert-Procedure "http-help-wget" @("HELP WGET") 0 "WGET `"url`""
    Assert-Procedure "http-curl-dryrun" @(
        "CURL `"https://api.example.com/items`" /METHOD=POST /HEADER=`"Content-Type: application/json`" /HEADER=`"X-Test: 1`" /DATA=`"hello`" /FOLLOW /SILENT /DRYRUN"
    ) 0 "curl\.exe.*-L -X POST -d hello -sS -H `"Content-Type: application/json`" -H `"X-Test: 1`" https://api\.example\.com/items"
    Assert-Procedure "http-wget-dryrun" @(
        "WGET `"https://example.com/app.zip`" /OUTPUT=app.zip /RESUME /TIMEOUT=30 /SILENT /DRYRUN"
    ) 0 "curl\.exe.*-L -o app\.zip -sS -C - --max-time 30 https://example\.com/app\.zip"

    # Batch Scripting Tests (Immediate SUBMIT + native .BAT execution)
    Assert-Procedure "submit-immediate-dryrun" @(
        "SUBMIT `"$childProcedure`" /NAME=MYJOB /LOG_FILE=my.log /PRIORITY=6 /DRYRUN"
    ) 0 "DRYRUN: would submit immediate batch job"
    Assert-Procedure "submit-hold" @(
        "SUBMIT `"$childProcedure`" /NAME=HELDJOB /HOLD"
    ) 0 "HELDJOB placed on hold"

    $batFile = Join-Path $fixtureRoot "hello.bat"
    $batOut = Join-Path $fixtureRoot "bat_out.txt"
    [System.IO.File]::WriteAllLines($batFile, @("@echo off", "echo BAT_SCRIPT_OK %1"), [System.Text.Encoding]::ASCII)
    Assert-Procedure "run-bat-file" @(
        "`"$batFile`" ARG1 > `"$batOut`""
    ) 0
    Assert-True "bat script output captured" ((Get-Content -LiteralPath $batOut -Raw) -match "BAT_SCRIPT_OK ARG1") "native .bat execution failed"

    # URI unquoted scheme://, F$JSON, and PS bridge tests
    Assert-Procedure "uri-unquoted-s3" @("AWS S3 LIST s3://my-bucket/ /REGION=us-east-1 /DRYRUN") 0 "aws\.exe s3 ls s3://my-bucket/ --region us-east-1"
    Assert-Procedure "uri-unquoted-az" @("COPY local.txt az://my-cont/local.txt /DRYRUN") 0 "az\.cmd storage blob upload"
    Assert-Procedure "uri-unquoted-curl" @("CURL https://example.com/test /HEAD /DRYRUN") 0 "curl\.exe -I https://example\.com/test"
    Assert-Procedure "lexical-fjson" @(
        "n = F`$JSON(`"{`"`"user`"`":{`"`"name`"`":`"`"Alice`"`",`"`"ids`"`":[10,20,30]}}`", `"user.name`")",
        "v = F`$JSON(`"{`"`"user`"`":{`"`"name`"`":`"`"Alice`"`",`"`"ids`"`":[10,20,30]}}`", `"user.ids.1`")",
        "WRITE SYS`$OUTPUT `"N=''n' V=''v'`""
    ) 0 "N=Alice V=20"
    Assert-Procedure "ps-bridge-dryrun" @("PS `"Get-Date`" /JSON /DRYRUN") 0 "powershell\.exe.*ConvertTo-Json -Compress"
    Assert-Procedure "ps-bridge-live" @("PS `"Write-Output WCL_PS_OK`"") 0 "WCL_PS_OK"

    # QualifierSpec, IRIS /SCRIPT, and streaming PIPE tests
    Assert-Procedure "qualspec-ps-reject-bad" @("PS `"Get-Date`" /BOGUS") 1 "IVQUAL"
    Assert-Procedure "qualspec-curl-require-val" @("CURL https://example.com /METHOD") 1 "IVQUAL"
    Assert-Procedure "qualspec-wget-nolog" @("WGET https://example.com/a.zip /NOLOG /DRYRUN") 0 "curl\.exe"

    $irisSrc = Join-Path $fixtureRoot "iris_src.txt"
    $irisScript = Join-Path $fixtureRoot "iris_cmds.eve"
    $irisOut = Join-Path $fixtureRoot "iris_out.txt"
    [System.IO.File]::WriteAllLines($irisSrc, @("hello world", "second line"), [System.Text.Encoding]::ASCII)
    [System.IO.File]::WriteAllLines($irisScript, @(
        "FIND WORLD",
        "REPLACE world WCL",
        "LINE 2",
        "INSERT EDITED_",
        "UNDO",
        "REDO",
        "SAVE `"$irisOut`"",
        "EXIT"
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "iris-script-edit" @("IRIS `"$irisSrc`" /SCRIPT=`"$irisScript`" /OUTPUT=`"$irisOut`"") 0
    $irisText = Get-Content -LiteralPath $irisOut -Raw
    Assert-True "iris script replace & undo/redo" ($irisText -match "hello WCL" -and $irisText -match "EDITED_second line") "IRIS /SCRIPT output mismatch: $irisText"

    Assert-Procedure "pipe-streaming-external" @(
        "PIPE `"$env:ComSpec`" `"/c`" echo STREAM_PIPE_OK | findstr STREAM_PIPE_OK"
    ) 0 "STREAM_PIPE_OK"

    # Batch scripting & .BAT/.CMD improvements
    $srcBat = Join-Path $fixtureRoot "set_env.bat"
    [System.IO.File]::WriteAllLines($srcBat, @(
        "@echo off",
        "set WCL_SOURCED_VAR=OK_123"
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "source-bat-env" @(
        "SOURCE `"$srcBat`"",
        "v = F`$TRNLNM(`"WCL_SOURCED_VAR`")",
        "WRITE SYS`$OUTPUT `"SOURCED=`" + v"
    ) 0 "SOURCED=OK_123"

    $spaceDir = Join-Path $fixtureRoot "dir with spaces"
    New-Item -ItemType Directory -Path $spaceDir -Force | Out-Null
    $switchBat = Join-Path $spaceDir "switch_test.bat"
    [System.IO.File]::WriteAllLines($switchBat, @(
        "@echo off",
        "echo SW=%~1 ARG=%~2",
        "exit /b 7"
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "bat-switches-quoting-errorlevel" @(
        "SET NOON",
        "`"$switchBat`" /verbose `"arg 1`"",
        "WRITE SYS`$OUTPUT `"RC=`" + F`$STRING(`$STATUS)"
    ) 0 "SW=/verbose ARG=arg 1"
    Assert-Procedure "bat-exact-errorlevel" @(
        "SET NOON",
        "`"$switchBat`" /verbose `"arg 1`"",
        "WRITE SYS`$OUTPUT `"RC=`" + F`$STRING(`$STATUS)"
    ) 0 "RC=7"

    Assert-Procedure "subroutine-scoped-on-error-and-status" @(
        "ON ERROR THEN GOTO CALLER_ERR",
        "CALL WORKER",
        "WRITE SYS`$OUTPUT `"AFTER_CALL=`" + F`$STRING(`$STATUS)",
        "EXIT 0",
        "CALLER_ERR:",
        "WRITE SYS`$OUTPUT `"CALLER_HANDLER_HIT`"",
        "EXIT 0",
        "WORKER: SUBROUTINE",
        "  ON ERROR THEN GOTO WORKER_ERR",
        "  TYPE `"nonexistent_file_wcl_subtest.xyz`"",
        "WORKER_ERR:",
        "  WRITE SYS`$OUTPUT `"WORKER_HANDLER_HIT`"",
        "  ENDSUBROUTINE 42",
        "ENDSUBROUTINE"
    ) 0 "WORKER_HANDLER_HIT[\s\S]*AFTER_CALL=42" "CALLER_HANDLER_HIT"

    Assert-Procedure "submit-daily-dryrun" @(
        "SUBMIT `"$childProcedure`" /DAILY /NAME=DLYJOB /DRYRUN"
    ) 0 "schtasks /create.*/sc DAILY"
    Assert-Procedure "submit-every-dryrun" @(
        "SUBMIT `"$childProcedure`" /EVERY=30 /NAME=EVJOB /DRYRUN"
    ) 0 "schtasks /create.*/sc MINUTE /mo 30"
    Assert-Procedure "submit-parameters-dryrun" @(
        "SUBMIT `"$childProcedure`" /PARAMETERS=(a,b) /DRYRUN"
    ) 0 "DRYRUN: would submit immediate batch job"

    $srcArgBat = Join-Path $fixtureRoot "source_args.bat"
    [System.IO.File]::WriteAllLines($srcArgBat, @(
        "@echo off",
        "echo STDERR_NOISE 1>&2",
        "set WCL_ARG_VAR=%~1",
        "set WCL_TO_UNSET="
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "source-bat-args-and-unset" @(
        "SOURCE `"$srcArgBat`" VAL_999",
        "v = F`$TRNLNM(`"WCL_ARG_VAR`")",
        "WRITE SYS`$OUTPUT `"ARGVAR=`" + v"
    ) 0 "ARGVAR=VAL_999"

    $srcFailBat = Join-Path $fixtureRoot "source_fail.bat"
    [System.IO.File]::WriteAllLines($srcFailBat, @(
        "@echo off",
        "exit /b 5"
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "source-bat-exact-exitcode" @(
        "SET NOON",
        "SOURCE `"$srcFailBat`"",
        "WRITE SYS`$OUTPUT `"SRC_RC=`" + F`$STRING(`$STATUS)"
    ) 0 "SRC_RC=5"

    Assert-Procedure "submit-recurring-params-and-log-dryrun" @(
        "SUBMIT `"$childProcedure`" /DAILY /PARAMETERS=(alpha,beta) /LOG_FILE=rec.log /NAME=RECPAR /DRYRUN"
    ) 0 "alpha beta.*rec\.log"

    Assert-Procedure "show-queue-persisted" @("SHOW QUEUE") 0 "WCL\`$BATCH"

    # Discoverability aliases, .BAT metacharacter escaping, and mixed streaming PIPE
    Assert-Procedure "show-disks-alias" @("SHOW DISKS") 0 "Device"
    Assert-Procedure "show-storage-alias" @("SHOW STORAGE") 0 "Device"

    $metaBat = Join-Path $fixtureRoot "meta_echo.bat"
    [System.IO.File]::WriteAllLines($metaBat, @(
        "@echo off",
        "setlocal enabledelayedexpansion",
        "set `"X=%~1`"",
        "echo META=!X!"
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "bat-escape-metachars" @(
        "`"$metaBat`" a|echo INJECTED"
    ) 0 "META=a\|echo" "INJECTED\r?\n"

    Assert-Procedure "pipe-streaming-mixed" @(
        "PIPE SHOW TIME | findstr 202"
    ) 0 "202"
    Assert-Procedure "pipe-streaming-mixed-3stage" @(
        "PIPE SHOW TIME | findstr 202 | findstr 2026"
    ) 0 "2026"

    # User Module System (.wclmod script module + native DLL plugin)
    Assert-Procedure "module-list-empty" @("MODULE LIST") 0 "Loaded WCL Modules"

    $modDir = Join-Path $fixtureRoot "usermod"
    New-Item -ItemType Directory -Path $modDir -Force | Out-Null
    $modProc = Join-Path $modDir "greet.com"
    [System.IO.File]::WriteAllLines($modProc, @(
        '$ WRITE SYS$OUTPUT "GREET_MOD: Hi " + P1'
    ), [System.Text.Encoding]::ASCII)
    $modFile = Join-Path $modDir "greet.wclmod"
    [System.IO.File]::WriteAllLines($modFile, @(
        "name=GREETMOD",
        "version=1.2",
        "description=Sample script module",
        "verb=MYGREET|greet.com|Greets someone by name"
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "module-script-lifecycle" @(
        "MODULE LOAD `"$modFile`"",
        "MYGREET Alice",
        "MODULE INFO GREETMOD",
        "MODULE UNLOAD GREETMOD"
    ) 0 "GREET_MOD: Hi Alice[\s\S]*Sample script module[\s\S]*UNLOADED"

    $dllPath = Join-Path $fixtureRoot "hello_mod.dll"
    $exampleSrc = Join-Path $repoRoot "examples\hello_mod.c"
    $incDir = Join-Path $repoRoot "src\include"
    & $ClangPath -shared -I $incDir $exampleSrc -o $dllPath
    Assert-True "compile hello_mod.dll" ($LASTEXITCODE -eq 0 -and (Test-Path -LiteralPath $dllPath)) "failed to compile example DLL plugin"
    Assert-Procedure "module-dll-lifecycle" @(
        "MODULE LOAD `"$dllPath`"",
        "HELLO WCL",
        "MODULE INFO hello_mod",
        "MODULE UNLOAD hello_mod"
    ) 0 "HELLO_MOD: Hello, WCL![\s\S]*Native DLL[\s\S]*UNLOADED"

    # Expanded Cloud & Container commands (standalone cloud.c + QualifierSpec)
    Assert-Procedure "cloud-container-compose-dryrun" @("CONTAINER COMPOSE UP /DETACH /FILE=compose.yml /DRYRUN") 0 "compose -f compose\.yml up -d"
    Assert-Procedure "cloud-container-build-flags-dryrun" @("CONTAINER BUILD /TAG=app:1 /PLATFORM=`"linux/amd64`" /TARGET=prod /NOCACHE /DRYRUN") 0 "--platform linux/amd64 --target prod --no-cache"
    Assert-Procedure "cloud-container-network-json-dryrun" @("CONTAINER NETWORK LIST /JSON /DRYRUN") 0 "network ls --format"
    Assert-Procedure "cloud-container-stats-dryrun" @("CONTAINER STATS /JSON /DRYRUN") 0 "stats --no-stream --format"
    Assert-Procedure "cloud-kube-port-forward-dryrun" @("KUBE PORT_FORWARD `"pod/web`" 8080:80 /NAMESPACE=dev /DRYRUN") 0 "port-forward pod/web 8080:80 -n dev"
    Assert-Procedure "cloud-kube-rollout-dryrun" @("KUBE ROLLOUT RESTART `"deployment/api`" /NAMESPACE=prod /CONTEXT=eks-prod /DRYRUN") 0 "rollout RESTART deployment/api --context eks-prod -n prod"
    Assert-Procedure "cloud-kube-events-json-dryrun" @("KUBE EVENTS /JSON /DRYRUN") 0 "get events --sort-by=\.lastTimestamp -o json"
    Assert-Procedure "cloud-kube-copy-dryrun" @("KUBE COPY `"pod/web:/tmp/a.log`" a.log /DRYRUN") 0 "cp pod/web:/tmp/a\.log a\.log"
    Assert-Procedure "cloud-azure-storage-list-dryrun" @("AZURE STORAGE LIST /OUTPUT=tsv /DRYRUN") 0 "storage blob list --output tsv"
    Assert-Procedure "cloud-azure-webapp-json-dryrun" @("AZURE WEBAPP list /GROUP=rg1 /JSON /DRYRUN") 0 "webapp list --resource-group rg1 --output json"
    Assert-Procedure "cloud-azure-account-set-dryrun" @("AZURE ACCOUNT SET /SUBSCRIPTION=sub-123 /DRYRUN") 0 "account set --subscription sub-123"
    Assert-Procedure "cloud-aws-login-profile-dryrun" @("AWS LOGIN /PROFILE=dev /DRYRUN") 0 "sso login --profile dev"
    Assert-Procedure "cloud-aws-logs-dryrun" @("AWS LOGS `"/aws/lambda/fn`" /REGION=us-east-1 /DRYRUN") 0 "logs tail /aws/lambda/fn --region us-east-1"
    Assert-Procedure "cloud-aws-secrets-json-dryrun" @("AWS SECRETS GET my-secret /JSON /DRYRUN") 0 "secretsmanager get-secret-value --secret-id my-secret --output json"
    Assert-Procedure "cloud-aws-s3-sync-dryrun" @("AWS S3 SYNC localdir `"s3://bucket/dir`" /PROFILE=ops /DRYRUN") 0 "s3 sync localdir s3://bucket/dir --profile ops"

    # Daily Driver Quick Wins (CLIPBOARD, WHICH, PUSHD/POPD/DIRS, TEE, WATCH, PACKAGE)
    Assert-Procedure "daily-which-builtin" @("WHICH SHOW") 0 "WCL built-in/module command"
    Assert-Procedure "daily-which-path" @("WHICH cmd") 0 "cmd\.exe"
    Assert-Procedure "daily-pushd-popd-dirs" @(
        "PUSHD `"$fixtureRoot`"",
        "STACK",
        "POPD"
    ) 0 "0:.*fixtures"
    $teeFile = Join-Path $fixtureRoot "tee_out.txt"
    Assert-Procedure "daily-tee-pipe" @(
        "PIPE SHOW TIME | TEE `"$teeFile`""
    ) 0 "202"
    Assert-True "tee wrote file" ((Get-Content -LiteralPath $teeFile -Raw) -match "202") "TEE output file missing timestamp"
    Assert-Procedure "daily-watch-count" @("WATCH `"SHOW TIME`" /INTERVAL=1 /COUNT=1") 0 "Every 1s: SHOW TIME"
    Assert-Procedure "daily-package-search-dryrun" @("PACKAGE SEARCH `"Git.Git`" /EXACT /SOURCE=winget /DRYRUN") 0 "search Git\.Git --exact --source winget"
    Assert-Procedure "daily-clipboard-set-get" @(
        "CLIPBOARD SET WCL_CLIP_TEST_42",
        "CLIPBOARD GET"
    ) 0 "WCL_CLIP_TEST_42"

    # New F$ lexical functions (39 total)
    Assert-Procedure "lexical-fmatch-wild" @(
        "a = F`$MATCH_WILD(`"report.log`", `"*.log`")",
        "b = F`$MATCH_WILD(`"report.txt`", `"*.log`")",
        "WRITE SYS`$OUTPUT a + `",`" + b"
    ) 0 "TRUE,FALSE"
    Assert-Procedure "lexical-fexists" @(
        "WRITE SYS`$OUTPUT F`$EXISTS(`"$sourceFilePath`") + `",`" + F`$EXISTS(`"Z:\no_such_file_xyz.bin`")"
    ) 0 "TRUE,FALSE"
    Assert-Procedure "lexical-fdevice" @(
        "WRITE SYS`$OUTPUT F`$DEVICE(`"FIXED`")"
    ) 0 "C:\\"
    Assert-Procedure "lexical-fpid" @(
        "WRITE SYS`$OUTPUT `"CNT=`" + F`$PID(`"COUNT`")"
    ) 0 "CNT=[1-9]"
    Assert-Procedure "lexical-fdelta-time" @(
        "d = F`$DELTA_TIME(`"08:00:00`", `"09:30:15`")",
        "WRITE SYS`$OUTPUT d"
    ) 0 "01:30:15"
    Assert-Procedure "lexical-fclipboard" @(
        "CLIPBOARD SET LEX_CLIP_99",
        "WRITE SYS`$OUTPUT F`$CLIPBOARD()"
    ) 0 "LEX_CLIP_99"

    # Quick wins batch 2: CLEAR/CLS, BENCH, TREE, PORT, UUID, HASH
    Assert-Procedure "daily-clear" @("CLEAR") 0
    Assert-Procedure "daily-cls" @("CLS") 0
    Assert-Procedure "daily-bench" @("BENCH `"SHOW TIME`"") 0 "BENCH-I-ELAPSED"
    Assert-Procedure "daily-tree" @("TREE `"$fixtureRoot`" /DEPTH=1 /SIZE") 0 "fixtures"
    Assert-Procedure "daily-port-list" @("PORT LIST") 0 "Port"
    Assert-Procedure "daily-uuid" @("UUID") 0 "[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}"
    $hashFile = Join-Path $fixtureRoot "hash_me.txt"
    [System.IO.File]::WriteAllText($hashFile, "hello", [System.Text.Encoding]::ASCII)
    Assert-Procedure "daily-hash-verify" @(
        "HASH `"$hashFile`" /ALG=SHA256 /VERIFY=2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"
    ) 0 "HASH-S-VERIFIED"

    # Quick wins batch 3: WC, HEAD, TAIL, ENV, UPTIME, SLEEP
    $linesFile = Join-Path $fixtureRoot "lines.txt"
    [System.IO.File]::WriteAllLines($linesFile, @("one two", "three", "four five six"), [System.Text.Encoding]::ASCII)
    Assert-Procedure "daily-wc" @("WC `"$linesFile`"") 0 "3\s+6\s+"
    Assert-Procedure "daily-head" @("HEAD `"$linesFile`" /LINES=1") 0 "one two" "four five"
    Assert-Procedure "daily-tail" @("TAIL `"$linesFile`" /LINES=1") 0 "four five six" "one two"
    Assert-Procedure "daily-env-set-get" @(
        "ENV SET WCL_TEST_ENV HELLO_ENV",
        "ENV GET WCL_TEST_ENV",
        "ENV DELETE WCL_TEST_ENV"
    ) 0 "HELLO_ENV"
    Assert-Procedure "daily-uptime" @("UPTIME") 0 "System uptime:"
    Assert-Procedure "daily-sleep" @("SLEEP 0.05") 0

    # Quick wins batch 4: SERVICE, WHOAMI, TOUCH, ECHO (with 256-slot registry)
    Assert-Procedure "daily-service-status" @("SERVICE STATUS Spooler") 0 "Spooler:"
    Assert-Procedure "daily-whoami-full" @("WHOAMI /FULL") 0 "Elevation:"
    $touchFile = Join-Path $fixtureRoot "touched.tmp"
    Assert-Procedure "daily-touch" @("TOUCH `"$touchFile`"") 0
    Assert-True "touch created file" (Test-Path -LiteralPath $touchFile) "TOUCH did not create file"
    Assert-Procedure "daily-echo-pipe" @("PIPE ECHO WCL_ECHO_OK | findstr WCL_ECHO_OK") 0 "WCL_ECHO_OK"

    # SHOW alias commands (ENVIRONMENT, SERVICES, PORTS, MODULES, UPTIME, VERSION)
    Assert-Procedure "show-environment" @("SHOW ENVIRONMENT") 0 "PATH="
    Assert-Procedure "show-services" @("SHOW SERVICES") 0 "Spooler"
    Assert-Procedure "show-ports" @("SHOW PORTS") 0 "Port"
    Assert-Procedure "show-modules" @("SHOW MODULES") 0 "Loaded WCL Modules"
    Assert-Procedure "show-uptime" @("SHOW UPTIME") 0 "System uptime:"
    Assert-Procedure "show-version" @("SHOW VERSION") 0 "WCL Version: 9\.5-2026"

    # SET ENVIRONMENT & SET CONTROL
    Assert-Procedure "set-environment" @(
        "SET ENVIRONMENT WCL_SE_VAR SE_OK_77",
        "ENV GET WCL_SE_VAR"
    ) 0 "SE_OK_77"
    Assert-Procedure "set-control-toggle" @(
        "SET NOCONTROL",
        "SET CONTROL"
    ) 0 "disabled[\s\S]*enabled"

    # VMS bracket path & VMS-to-UNC (DECnet node::share:[dir]file) translation
    $vmsSub = Join-Path $fixtureRoot "vmsdir\sub"
    New-Item -ItemType Directory -Path $vmsSub -Force | Out-Null
    $vmsFile = Join-Path $vmsSub "hello.txt"
    [System.IO.File]::WriteAllText($vmsFile, "VMS_PATH_OK`r`n", [System.Text.Encoding]::ASCII)
    Assert-Procedure "vms-bracket-relative-subdir" @(
        "SET DEFAULT `"$fixtureRoot`"",
        "TYPE [.vmsdir.sub]hello.txt"
    ) 0 "VMS_PATH_OK"
    Assert-Procedure "vms-bracket-parent" @(
        "SET DEFAULT `"$vmsSub`"",
        "TYPE [-]hello.txt"
    ) 1 "OPENIN|FNF"
    Assert-Procedure "vms-decnet-to-unc-parse" @(
        "WRITE SYS`$OUTPUT F`$PARSE(`"SRV::SHARE:[DIR.SUB]FILE.TXT`", `"DEVICE`")"
    ) 0 "\\\\SRV\\SHARE"
    Assert-Procedure "vms-to-unix-parse" @(
        "WRITE SYS`$OUTPUT F`$PARSE(`"SRV::SHARE:[DIR.SUB]FILE.TXT`", `"UNIX`")"
    ) 0 "//SRV/SHARE/DIR/SUB/FILE\.TXT"
    Assert-Procedure "win-to-wsl-parse" @(
        "WRITE SYS`$OUTPUT F`$PARSE(`"C:\Projects\app.c`", `"WSL`")"
    ) 0 "/mnt/c/Projects/app\.c"
    Assert-Procedure "unquoted-unix-path-arg" @(
        "ECHO /tmp/foo.txt"
    ) 0 "/tmp/foo\.txt"

    # WSL integration (command, SHOW WSL, bidirectional path translation, wsl://)
    Assert-Procedure "wsl-list-dryrun" @("WSL LIST /DRYRUN") 0 "--list --verbose"
    Assert-Procedure "wsl-run-dryrun" @("WSL RUN `"uname -a`" /DISTRO=Ubuntu /USER=dev /DRYRUN") 0 "-d Ubuntu -u dev -- sh -c `"uname -a`""
    Assert-Procedure "wsl-shutdown-dryrun" @("WSL SHUTDOWN /DRYRUN") 0 "--shutdown"
    Assert-Procedure "wsl-to-win-parse" @(
        "WRITE SYS`$OUTPUT F`$PARSE(`"/mnt/c/Projects/app.c`", `"WINDOWS`")"
    ) 0 "C:\\Projects\\app\.c"
    Assert-Procedure "wsl-uri-to-unc-parse" @(
        "WRITE SYS`$OUTPUT F`$PARSE(`"wsl://Ubuntu/home/dev/app.c`", `"DEVICE`")"
    ) 0 "\\\\wsl\.localhost\\Ubuntu"

    # Native Win32 TRACE & WATCHFILE built-ins
    Assert-Procedure "trace-debug-native" @(
        "TRACE /DEBUG `"cmd.exe /c exit 0`""
    ) 0 "CREATE_PROCESS[\s\S]*LOAD_DLL[\s\S]*EXIT_PROCESS"
    Assert-Procedure "trace-process-delta" @(
        "TRACE $PID /INTERVAL=100 /COUNT=1"
    ) 0 "RdOps"
    Assert-Procedure "watchfile-duration" @(
        "WATCHFILE `"$fixtureRoot`" /DURATION=1"
    ) 0 "WATCH-I-DONE"

    # Native .WCL script extension (direct execution without @, and with @)
    $wclScript = Join-Path $fixtureRoot "sample.wcl"
    [System.IO.File]::WriteAllLines($wclScript, @(
        '$! sample .wcl script',
        '$ WRITE SYS$OUTPUT "WCL_EXT_OK:" + P1'
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "wcl-ext-direct" @("`"$wclScript`" HELLO") 0 "WCL_EXT_OK:HELLO"
    Assert-Procedure "wcl-ext-at" @("@`"$wclScript`" WORLD") 0 "WCL_EXT_OK:WORLD"

    # WHICH aliases (WHERE / WHENCE) and FILEINFO (stat-style built-in)
    Assert-Procedure "where-alias-builtin" @("WHERE DIRECTORY") 0 "DIRECTORY.*built-in"
    Assert-Procedure "whence-alias-builtin" @("WHENCE FILEINFO") 0 "FILEINFO.*built-in"
    Assert-Procedure "fileinfo-file" @("FILEINFO `"$wclScript`"") 0 "Type:\s+file[\s\S]*Size:\s+\d+ bytes[\s\S]*KB \| .* MB \| .* GB[\s\S]*Attributes:[\s\S]*File ID:[\s\S]*Modified:"
    Assert-Procedure "fileinfo-json" @("FILEINFO `"$wclScript`" /JSON") 0 '"type":"file"[\s\S]*"size":\d+,"size_kb":[\d.]+,"size_mb":[\d.]+,"size_gb":[\d.]+[\s\S]*"file_id":"0x'
    Assert-Procedure "fileinfo-dir" @("FILEINFO `"$fixtureRoot`"") 0 "Type:\s+directory"
    Assert-Procedure "fileinfo-missing" @("FILEINFO `"$fixtureRoot\does_not_exist.bin`"") 1 "NOTFOUND"

    # SHOW LOCATION and PWD alias
    Assert-Procedure "show-location" @(
        "SET DEFAULT `"$fixtureRoot`"",
        "SHOW LOCATION"
    ) 0 ([regex]::Escape($fixtureRoot))
    Assert-Procedure "pwd-alias" @(
        "SET DEFAULT `"$fixtureRoot`"",
        "PWD"
    ) 0 ([regex]::Escape($fixtureRoot))
    Assert-Procedure "set-location-alias" @(
        "SET LOCATION `"$fixtureRoot`"",
        "SHOW LOCATION"
    ) 0 ([regex]::Escape($fixtureRoot))
    Assert-Procedure "cd-alias" @(
        "CD `"$fixtureRoot`"",
        "CD"
    ) 0 ([regex]::Escape($fixtureRoot))

    # Unquoted schemeless URLs for CURL / WGET (slashes in host/path must not be parsed as qualifiers)
    Assert-Procedure "curl-unquoted-url-dryrun" @(
        "CURL ascii.live/earth /DRYRUN"
    ) 0 "ascii\.live/earth"
    Assert-Procedure "curl-unquoted-url-with-qual-dryrun" @(
        "CURL ascii.live/earth /SILENT /FOLLOW /DRYRUN"
    ) 0 "-sS.*-L.*ascii\.live/earth|-L.*-sS.*ascii\.live/earth"
    Assert-Procedure "wget-unquoted-url-dryrun" @(
        "WGET example.com/files/test.zip /DRYRUN"
    ) 0 "example\.com/files/test\.zip"

    # Deep TREE regression test (used to stack-overflow at depth ~14)
    $deepDir = Join-Path $fixtureRoot "deeptree"
    for ($d = 1; $d -le 20; $d++) { $deepDir = Join-Path $deepDir "d$d" }
    New-Item -ItemType Directory -Path $deepDir -Force | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $deepDir "leaf.txt"), "ok", [System.Text.Encoding]::ASCII)
    Assert-Procedure "tree-deep-no-stack-overflow" @(
        "TREE `"$(Join-Path $fixtureRoot 'deeptree')`""
    ) 0 "leaf\.txt"

    # Piping fixes: adjacent built-ins (no deadlock) and .bat stage resolution
    $batPipe = Join-Path $fixtureRoot "pipe_upper.bat"
    [System.IO.File]::WriteAllLines($batPipe, @(
        '@echo off',
        'findstr /i "ALPHA"'
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "pipe-adjacent-builtins" @(
        "PIPE ECHO ALPHA BETA | WC"
    ) 0 "\s+1\s+2\s+"
    Assert-Procedure "pipe-bat-stage" @(
        "PIPE ECHO ALPHA_BAT_OK | `"$batPipe`""
    ) 0 "ALPHA_BAT_OK"

    # Structured WHILE / ENDWHILE loops
    Assert-Procedure "proc-while-endwhile" @(
        '$ I = 0',
        '$ SUM = 0',
        '$ WHILE I .LT. 5',
        '$   SUM = &SUM + &I',
        '$   I = &I + 1',
        '$ ENDWHILE',
        '$ WRITE SYS$OUTPUT "SUM=" + F$STRING(SUM)'
    ) 0 "SUM=10"
    Assert-Procedure "proc-while-false-skip" @(
        '$ I = 10',
        '$ WHILE I .LT. 5',
        '$   WRITE SYS$OUTPUT "SHOULD_NOT_RUN"',
        '$ ENDWHILE',
        '$ WRITE SYS$OUTPUT "SKIPPED_OK"'
    ) 0 "SKIPPED_OK" "SHOULD_NOT_RUN"
    Assert-Procedure "proc-while-nested" @(
        '$ A = 0',
        '$ TOTAL = 0',
        '$ WHILE A .LT. 3',
        '$   B = 0',
        '$   WHILE B .LT. 2',
        '$     TOTAL = &TOTAL + 1',
        '$     B = &B + 1',
        '$   ENDWHILE',
        '$   A = &A + 1',
        '$ ENDWHILE',
        '$ WRITE SYS$OUTPUT "TOTAL=" + F$STRING(TOTAL)'
    ) 0 "TOTAL=6"
    Assert-Procedure "proc-while-unterminated" @(
        '$ I = 0',
        '$ WHILE I .LT. 1',
        '$   I = I + 1'
    ) 1 "PROCSYNTAX"

    # BREAK inside WHILE and FOREACH / ENDFOREACH
    Assert-Procedure "proc-while-break" @(
        '$ I = 0',
        '$ WHILE I .LT. 10',
        '$   IF I .EQ. 3 THEN',
        '$     BREAK',
        '$   ENDIF',
        '$   I = &I + 1',
        '$ ENDWHILE',
        '$ WRITE SYS$OUTPUT "BROKE_AT=" + F$STRING(I)'
    ) 0 "BROKE_AT=3"
    Assert-Procedure "proc-foreach-endforeach" @(
        '$ OUT = ""',
        '$ FOREACH ITEM IN alpha beta gamma',
        '$   OUT = "&OUT&ITEM,"',
        '$ ENDFOREACH',
        '$ WRITE SYS$OUTPUT OUT'
    ) 0 "alpha,beta,gamma,"
    Assert-Procedure "pipe-18-stages" @(
        "PIPE ECHO STAGE18_OK" + (" | findstr STAGE18" * 17)
    ) 0 "STAGE18_OK"

    # .bat/.cmd fixes: dotted directory PATHEXT lookup and SOURCE stderr visibility on failure
    $dotDir = Join-Path $fixtureRoot "v1.2"
    New-Item -ItemType Directory -Path $dotDir -Force | Out-Null
    [System.IO.File]::WriteAllLines((Join-Path $dotDir "dotrun.cmd"), @(
        '@echo off',
        'echo DOT_PATHEXT_OK'
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "bat-dotted-dir-pathext" @(
        "SET DEFAULT `"$fixtureRoot`"",
        "v1.2\dotrun"
    ) 0 "DOT_PATHEXT_OK"

    $failBat = Join-Path $fixtureRoot "fail_source.bat"
    [System.IO.File]::WriteAllLines($failBat, @(
        '@echo off',
        'echo SOURCE_ERR_DETAIL 1>&2',
        'exit /b 7'
    ), [System.Text.Encoding]::ASCII)
    Assert-Procedure "source-stderr-on-fail" @(
        "SOURCE `"$failBat`""
    ) 7 "SOURCE_ERR_DETAIL"

    Write-Host ""
    Write-Host "Regression results: $script:passed passed; $script:failed failed."
    if ($script:failed) {
        Write-Host "Failures:"
        foreach ($failure in $script:failures) { Write-Host "  $failure" }
        exit 1
    }
} finally {
    if (Test-Path -LiteralPath $tempRoot) {
        Remove-Item -LiteralPath $tempRoot -Recurse -Force
    }
}
