# A whole VR session of the tray app's own (VrSession.cs) with the stand-in headset, no host in it:
#   session-trial.ps1 -Name <run> [-Game 418650] [-Seconds 30] [-Fps 0] [-HeadsetAfter 0]
# Ask the PC's owner first: SteamVR and the game open on the screen, and other headset drivers are
# off meanwhile. -Fps 120 has the headset show something else than it said, so SteamVR starts twice.
# The headset leaves a few seconds before the session ends, to see that noticed.
# -HeadsetAfter has the headset listen that many seconds later than SteamVR starts.
# Keep this file ASCII-only (Windows PowerShell 5.1 without BOM).
param([Parameter(Mandatory)][string]$Name, [int]$Game = 418650, [int]$Seconds = 30, [int]$Fps = 0, [int]$HeadsetAfter = 0,
    [string]$Kit = 'D:\Pythia-VR-open\kit', [string]$Tray = '')
$ErrorActionPreference = 'Stop'
$root = 'D:\Pythia-VR-open'
if (-not $Tray) { $Tray = Join-Path $PSScriptRoot '..\..\..\tray\ApolloTray\bin\Debug\net10.0-windows10.0.19041.0\PythiaHostTray.exe' }
$out = Join-Path $root "loop\run\out\$Name"
if (Get-Process vrserver, vrmonitor -ErrorAction SilentlyContinue) { throw 'SteamVR is open' }
$paths = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
$config = ([IO.File]::ReadAllText($paths) | ConvertFrom-Json).config[0]
$files = $paths, (Join-Path $config 'steamvr.vrsettings'), (Join-Path $config 'chaperone_info.vrchap')
$before = $files | ForEach-Object { (Get-FileHash $_).Hash }
Remove-Item "$out.txt", "$out.txt.error.txt", "$out.json", "$out.bin" -ErrorAction SilentlyContinue
$env:PYTHIA_HEADSET_DIR = Join-Path $root 'loop\run\headset'
$env:PYTHIA_HEADSET_WAIT = '100'
$env:PYTHIA_HEADSET_TURN = '1'
$session = Start-Process $Tray -PassThru -ArgumentList '--vr-try', "$out.txt", '--kit', $Kit, '--game', $Game, '--headset', '127.0.0.1', '--seconds', $Seconds, '--fps', $Fps
[void]$session.Handle
if ($HeadsetAfter) { Start-Sleep -Seconds $HeadsetAfter }
$headset = Start-Process (Join-Path $root 'loop\target\release\headset.exe') -PassThru -WindowStyle Hidden -ArgumentList $Seconds, $out -RedirectStandardOutput "$out-headset.log" -RedirectStandardError "$out-headset.err"
if (-not $session.WaitForExit(($Seconds + 150) * 1000)) { Write-Host 'the session did not end; its own copy of the files is in the tray''s vr-before folder' }
if (-not $headset.WaitForExit(5000)) { Stop-Process -Id $headset.Id }
Get-Content "$out.txt" -ErrorAction SilentlyContinue
Get-Content "$out.txt.error.txt" -ErrorAction SilentlyContinue
$after = $files | ForEach-Object { (Get-FileHash $_).Hash }
if (Compare-Object $before $after) { Write-Host 'SteamVR FILES DIFFER'; exit 1 }
Write-Host 'SteamVR''s three files are as they were, byte for byte'
Write-Host ('SteamVR programs left: ' + @(Get-Process vrserver, vrmonitor, vrcompositor -ErrorAction SilentlyContinue).Count)
