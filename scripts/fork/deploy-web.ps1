# Copy a build's web console (assets\web) into the installed Pythia Host. Only the web pages:
# the service is not stopped (it reads them from disk at each request), and the program,
# config\ and everything else are left alone.
# - Self-elevates (UAC prompt), unless -NoElevate (for a stand-in folder the user may write to).
# - Keeps the installed web folder first, in -UndoDir, and refuses if that folder is there already.
# - Files of the installed console that the build no longer has are left where they are
#   (old pages name old script files; a page loaded a moment ago still finds its own).
# To go back: copy -UndoDir over <InstallDir>\assets\web (as administrator).
# Keep this file ASCII-only (Windows PowerShell 5.1 without BOM).
param(
    [string]$InstallDir = 'C:\Program Files\Pythia Host',
    [string]$WebDir = (Join-Path $PSScriptRoot '..\..\build\assets\web'),
    [Parameter(Mandatory = $true)][string]$UndoDir,
    [switch]$NoElevate
)
$ErrorActionPreference = 'Stop'

$principal = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $NoElevate -and -not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"",
        '-InstallDir', "`"$InstallDir`"", '-WebDir', "`"$((Resolve-Path $WebDir).Path)`"", '-UndoDir', "`"$UndoDir`"")
    try {
        $p = Start-Process powershell.exe -Verb RunAs -ArgumentList $argList -Wait -PassThru -WindowStyle Hidden
    } catch {
        # The prompt was answered No, or closed: that is a decision, not a fault.
        Write-Host "Not done: the administrator prompt was declined."
        exit 2
    }
    exit $p.ExitCode
}

$from = (Resolve-Path $WebDir).Path
$into = Join-Path $InstallDir 'assets\web'
if (-not (Test-Path (Join-Path $from 'index.html'))) { throw "No web console at $from" }
if (-not (Test-Path (Join-Path $into 'index.html'))) { throw "No installed web console at $into" }
if (Test-Path $UndoDir) { throw "The undo folder $UndoDir is there already: name another" }

$logFile = Join-Path (Join-Path $env:ProgramData 'Pythia Host') 'deploy.log'
function Log($m) {
    $line = "[{0}] {1}" -f (Get-Date -Format s), $m
    Write-Host $line
    try { Add-Content $logFile $line -ErrorAction Stop } catch { }
}

Log "Web console: keeping the installed one in $UndoDir"
robocopy $into $UndoDir /E /NFL /NDL /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { throw "Keeping the installed web console failed (robocopy $LASTEXITCODE)" }
$kept = (Get-ChildItem $UndoDir -Recurse -File | Measure-Object).Count
$had = (Get-ChildItem $into -Recurse -File | Measure-Object).Count
if ($kept -ne $had) { throw "The undo copy holds $kept files, the installed console ${had}; nothing was changed" }

Log "Web console: copying $from into $into"
robocopy $from $into /E /NFL /NDL /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { throw "Copying the web console failed (robocopy $LASTEXITCODE)" }
$now = (Get-ChildItem $into -Recurse -File | Measure-Object).Count
Log "Web console: done. $now files there now ($had before); the service was not restarted"
exit 0
