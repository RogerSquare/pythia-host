# SteamVR with ALVR's driver and the stand-in headset, for some seconds, with nothing left behind.
#
#   steamvr-trial.ps1 -Name <run> [-Adapter 0] [-Seconds 20] [-Game <Steam's number for a VR game>]
#
# 1. Copies the three SteamVR files a session changes (the list of drivers, the settings, the room).
# 2. Makes the driver of src\alvr-loop the only extra driver. That copy of ALVR listens on this PC only.
# 3. Starts the stand-in headset and SteamVR. The headset records what it is sent.
#    With -Game, Steam starts that game once the headset is connected; give it -Seconds 60 or so to load.
# 4. Closes the game and SteamVR, and puts the three files back, byte for byte, also when something went wrong.
#
# Refuses while SteamVR is open, while Pythia Host streams or has its own copy of the files out, and
# while a copy of an earlier trial is waiting (-PutBack puts that one back).
# Run loop\test.sh once before, so that ALVR's settings file is there to copy.
# Keep this file ASCII-only (Windows PowerShell 5.1 without BOM).
param(
    [string]$Name = 'steamvr',
    [int]$Adapter = 0,
    [int]$Seconds = 20,
    [int]$WaitSeconds = 60,
    [int]$Game = 0,
    [switch]$PutBack
)
$ErrorActionPreference = 'Stop'
$root = 'D:\Pythia-VR-open'
$keep = Join-Path $root 'steamvr-before'
$driver = Join-Path $root 'src\alvr-loop\build\alvr_streamer_windows'
$out = Join-Path $root "loop\run\out\$Name"
$pathsFile = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
$programs = 'vrserver', 'vrmonitor', 'vrcompositor', 'vrdashboard', 'vrwebhelper', 'vrstartup', 'steamvr_room_setup', 'steamtours'
$utf8 = New-Object Text.UTF8Encoding $false

function Read-Json([string]$file) { return [IO.File]::ReadAllText($file) | ConvertFrom-Json }
function Write-Json([string]$file, $value) { [IO.File]::WriteAllText($file, ($value | ConvertTo-Json -Depth 100), $utf8) }
function Set-Field($object, [string]$field, $value) { $object | Add-Member -NotePropertyName $field -NotePropertyValue $value -Force }
function Get-SteamVr { return @(Get-Process $programs -ErrorAction SilentlyContinue) }
function Get-Game { if ($script:gameFolder) { return @(Get-Process | Where-Object { $_.Path -and $_.Path.StartsWith($script:gameFolder, 'OrdinalIgnoreCase') }) } }
function Get-Hash([string]$file) { if (Test-Path $file) { (Get-FileHash $file).Hash } else { 'absent' } }
function Restore-Files {
    $kept = Read-Json (Join-Path $keep 'kept.json')
    $wrong = @()
    foreach ($k in $kept) {
        if ($k.hash -eq 'absent') { if (Test-Path $k.file) { Remove-Item $k.file } }
        else { Copy-Item (Join-Path $keep $k.name) $k.file -Force }
        if ((Get-Hash $k.file) -ne $k.hash) { $wrong += $k.name }
    }
    if ($wrong.Count) { throw "NOT as before: $($wrong -join ', '). The copy stays in $keep" }
    Remove-Item $keep -Recurse
    Write-Host 'SteamVR''s three files are as they were, byte for byte'
}

if (Get-SteamVr) { throw 'SteamVR is open: close it first' }
if ($PutBack) { Restore-Files; return }
if (Test-Path $keep) { throw "An earlier trial's copy is waiting in ${keep}: run this with -PutBack" }
if (Test-Path (Join-Path $env:LOCALAPPDATA 'Pythia Host\vr-before')) { throw 'Pythia Host has a VR session''s copy out' }
$answer = (Invoke-WebRequest -UseBasicParsing 'http://127.0.0.1:47989/serverinfo' -TimeoutSec 5).Content
if ($answer -is [byte[]]) { $answer = [Text.Encoding]::UTF8.GetString($answer) }
if ($answer -notmatch 'SERVER_FREE') { throw 'Pythia Host is streaming' }
if (-not (Test-Path (Join-Path $driver 'driver.vrdrivermanifest'))) { throw "No driver in $driver" }

$paths = Read-Json $pathsFile
$config = $paths.config[0]; $runtime = $paths.runtime[0]
$settingsFile = Join-Path $config 'steamvr.vrsettings'
$gameFolder = $null
if ($Game) {
    $library = Split-Path (Split-Path $runtime)
    $record = Join-Path $library "appmanifest_$Game.acf"
    if (-not (Test-Path $record)) { throw "Game $Game is not installed beside SteamVR" }
    $gameFolder = (Join-Path $library ('common\' + [regex]::Match([IO.File]::ReadAllText($record), '"installdir"\s+"([^"]+)"').Groups[1].Value)) + '\'
    if (Get-Game) { throw 'The game is already open' }
}
$files = [ordered]@{
    'openvrpaths.vrpath'     = $pathsFile
    'steamvr.vrsettings'     = $settingsFile
    'chaperone_info.vrchap'  = (Join-Path $config 'chaperone_info.vrchap')
}

# ALVR's settings: the ones the test without SteamVR ran with, on the asked graphics card.
# A settings file of ours that is already there stays, with what ALVR has learned about itself since.
$mine = Join-Path $driver 'session.json'
# For another card it starts again from the first ones, or ALVR would ask for a restart on the way back.
if (-not (Test-Path $mine) -or [IO.File]::ReadAllText($mine) -notmatch ('"adapter_index":\s*' + $Adapter + '\b')) { Copy-Item (Join-Path $root 'loop\run\pc-hevc-gaze\session.json') $mine }
$text = [IO.File]::ReadAllText($mine)
if ($text -notmatch '"adapter_index":\s*\d+') { throw 'no adapter_index in the settings file' }
[IO.File]::WriteAllText($mine, ($text -replace '"adapter_index":\s*\d+', "`"adapter_index`": $Adapter"), $utf8)

$copy = "$keep.new"
if (Test-Path $copy) { Remove-Item $copy -Recurse }
New-Item -ItemType Directory $copy | Out-Null
$kept = foreach ($n in $files.Keys) {
    if (Test-Path $files[$n]) { Copy-Item $files[$n] (Join-Path $copy $n) }
    [pscustomobject]@{ name = $n; file = $files[$n]; hash = Get-Hash $files[$n] }
}
Write-Json (Join-Path $copy 'kept.json') @($kept)
Rename-Item $copy $keep   # only a complete copy has the name

$headset = $null
try {
    $paths.external_drivers = @($driver)
    Write-Json $pathsFile $paths
    $settings = Read-Json $settingsFile
    if (-not $settings.steamvr) { Set-Field $settings 'steamvr' ([pscustomobject]@{}) }
    Set-Field $settings.steamvr 'enableHomeApp' $false      # no Home: it is loud and slow to load
    Set-Field $settings.steamvr 'showMirrorView' $false
    Write-Json $settingsFile $settings

    foreach ($f in "$out.bin", "$out.json") { if (Test-Path $f) { Remove-Item $f } }
    $env:PYTHIA_HEADSET_DIR = Join-Path $root 'loop\run\headset'
    $env:PYTHIA_HEADSET_WAIT = $WaitSeconds
    $env:PYTHIA_HEADSET_TURN = '1'
    $headset = Start-Process (Join-Path $root 'loop\target\release\headset.exe') -ArgumentList $Seconds, "`"$out`"" -WindowStyle Hidden -PassThru -RedirectStandardOutput "$out-headset.log" -RedirectStandardError "$out-headset.err"
    $null = $headset.Handle
    $from = Get-Date
    Start-Process (Join-Path $runtime 'bin\win64\vrstartup.exe') | Out-Null
    if ($Game) {
        while (-not $headset.HasExited -and -not (Select-String -Path "$out-headset.log" -Pattern '^streaming' -Quiet)) { Start-Sleep -Milliseconds 300 }
        if (-not $headset.HasExited) {
            $connected = Get-Date
            Start-Process "steam://launch/$Game/VR"
            while (-not $headset.HasExited -and -not (Get-Game)) { Start-Sleep -Milliseconds 300 }
            Write-Host ('game started {0:0} s after the headset connected: {1}' -f ((Get-Date) - $connected).TotalSeconds, ((Get-Game | ForEach-Object ProcessName) -join ', '))
        }
    }
    if (-not $headset.WaitForExit(($WaitSeconds + $Seconds + 15) * 1000)) { Write-Host 'the stand-in headset did not finish' }
    Write-Host ('headset done after {0:0} s, code {1}' -f ((Get-Date) - $from).TotalSeconds, $headset.ExitCode)
    Write-Host ('SteamVR programs open: ' + ((Get-SteamVr | ForEach-Object ProcessName) -join ', '))
} finally {
    if ($headset -and -not $headset.HasExited) { $headset.Kill() }
    if (Get-Game) {
        Write-Host ('game open at the end: ' + ((Get-Game | ForEach-Object ProcessName) -join ', '))
        foreach ($p in Get-Game) { [void]$p.CloseMainWindow() }
        $until = (Get-Date).AddSeconds(6)
        while ((Get-Game) -and (Get-Date) -lt $until) { Start-Sleep -Milliseconds 300 }
        if (Get-Game) { Write-Host 'the game had to be ended'; Get-Game | Stop-Process -Force }
    }
    # vrmonitor is the one with a window: closing it closes the rest in order.
    foreach ($p in Get-Process vrmonitor -ErrorAction SilentlyContinue) { [void]$p.CloseMainWindow() }
    $until = (Get-Date).AddSeconds(15)
    while ((Get-SteamVr) -and (Get-Date) -lt $until) { Start-Sleep -Milliseconds 300 }
    $left = Get-SteamVr
    if ($left) { Write-Host ('had to be ended: ' + (($left | ForEach-Object ProcessName) -join ', ')); $left | Stop-Process -Force; Start-Sleep -Seconds 2 }
    Start-Sleep -Milliseconds 700
    Restore-Files
}
Get-Content "$out-headset.log", "$out-headset.err"
