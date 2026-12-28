# Runs inside the lab VM, elevated, in the signed-in user's session (see New-LabVM.ps1).
# The update case: a PC that already has an earlier Pythia Host, in use, with a paired device.
# Installs the earlier one, pairs a stand-in device, changes a setting, installs the new one over
# it with everything running, and checks that the programs are the new ones and that the PC's
# identity, its device and its settings are as they were.
# Everything it sees goes to C:\Lab\out\report-update.json.
# Keep this file ASCII-only (Windows PowerShell 5.1 without BOM).
param(
    [Parameter(Mandatory = $true)][string]$Old,
    [Parameter(Mandatory = $true)][string]$Setup,
    [string]$Out = 'C:\Lab\out',
    [string]$In = 'C:\Lab\in',
    [string]$InstallDir = 'C:\Program Files\Pythia Host'
)
$ErrorActionPreference = 'Continue'

Add-Type @"
using System.Net; using System.Security.Cryptography.X509Certificates;
public class LabUpdateTrustLoopback : ICertificatePolicy {
    public bool CheckValidationResult(ServicePoint sp, X509Certificate cert, WebRequest req, int problem) { return req.RequestUri.IsLoopback; }
}
"@
[Net.ServicePointManager]::CertificatePolicy = New-Object LabUpdateTrustLoopback
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$r = [ordered]@{}
$progress = Join-Path $Out 'progress.txt'
function Note([string]$m) { Add-Content -Path $progress -Value ("[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $m) }
function Invoke-Bounded([string]$label, [string]$file, [int]$seconds) {
    # Waited for with a limit, and only for the installer itself: see guest-test.ps1.
    Note "$label starting"
    $from = Get-Date
    $p = Start-Process $file -ArgumentList '/S' -PassThru
    $null = $p.Handle
    if ($p.WaitForExit($seconds * 1000)) { Note ("$label finished with exit code {0} after {1} s" -f $p.ExitCode, [int]((Get-Date) - $from).TotalSeconds); return $p.ExitCode }
    Note "$label did not finish within $seconds s"
    return 'timed out'
}
# The host's local interface. The token is used here and written nowhere.
function Api([string]$method, [string]$path, $body) {
    try {
        $token = (Get-Content (Join-Path $env:ProgramData 'Pythia Host\api.token') -Raw).Trim()
        $req = [Net.WebRequest]::Create("https://localhost:47990/$path")
        $req.Method = $method; $req.Timeout = 8000
        $req.Headers.Add('X-Pythia-Token', $token)
        if ($null -ne $body) {
            $bytes = [Text.Encoding]::UTF8.GetBytes(($body | ConvertTo-Json -Compress))
            $req.ContentType = 'application/json'; $req.ContentLength = $bytes.Length
            $s = $req.GetRequestStream(); $s.Write($bytes, 0, $bytes.Length); $s.Close()
        }
        $resp = $req.GetResponse()
        $text = (New-Object IO.StreamReader($resp.GetResponseStream())).ReadToEnd(); $resp.Close()
        return $text | ConvertFrom-Json
    } catch { return $null }
}
function Wait-Host([int]$seconds) {
    foreach ($try in 1..$seconds) { if (Api 'GET' 'api/host' $null) { return $true }; Start-Sleep -Seconds 1 }
    return $false
}
function Wait-Tray([int]$seconds) {
    foreach ($try in 1..$seconds) { if (Get-Process PythiaHostTray -ErrorAction SilentlyContinue) { return $true }; Start-Sleep -Seconds 1 }
    return $false
}
function Get-Short([string]$path) { if (Test-Path $path) { (Get-FileHash $path -Algorithm SHA256).Hash.Substring(0, 16) } else { 'absent' } }
function Get-State {
    $statePath = Join-Path $InstallDir 'config\pythia-host-state.json'
    $devices = @()
    try { $devices = @(([IO.File]::ReadAllText($statePath) | ConvertFrom-Json).root.named_devices | ForEach-Object { [string]$_.name }) } catch { $devices = @("unreadable: $_") }
    $hostExe = Get-Item (Join-Path $InstallDir 'PythiaHost.exe') -ErrorAction SilentlyContinue
    $tray = @(Get-Process PythiaHostTray -ErrorAction SilentlyContinue)
    $conf = Join-Path $InstallDir 'config\pythia-host.conf'
    $service = Get-Service PythiaHostService -ErrorAction SilentlyContinue
    return [ordered]@{
        hostVersion = if ($hostExe) { $hostExe.VersionInfo.ProductVersion } else { 'absent' }
        service     = if ($service) { "$($service.Status), $($service.StartType)" } else { 'absent' }
        trays       = $tray.Count
        trayVersion = if ($tray.Count) { $tray[0].MainModule.FileVersionInfo.ProductVersion } else { 'not running' }
        serverCert  = Get-Short (Join-Path $InstallDir 'config\credentials\cacert.pem')
        serverKey   = Get-Short (Join-Path $InstallDir 'config\credentials\cakey.pem')
        apps        = Get-Short (Join-Path $InstallDir 'config\apps.json')
        devices     = $devices
        marker      = [bool]((Test-Path $conf) -and ([IO.File]::ReadAllText($conf) -match 'Lab Marker'))
        entries     = @(Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*' -ErrorAction SilentlyContinue | Where-Object { $_.DisplayName -like 'Pythia Host*' } | ForEach-Object { "$($_.DisplayName) $($_.DisplayVersion)" })
    }
}

# --- the earlier version, in use
$r.oldInstallExitCode = Invoke-Bounded 'earlier version' $Old 240
$r.oldHostUp = Wait-Host 60
$r.oldTrayUp = Wait-Tray 60
$deviceLog = Join-Path $Out 'device.log'
$device = Start-Process powershell -WindowStyle Hidden -PassThru -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $In 'pair-client.ps1'), '-Pin', '4712', '-Name', '"Lab Headset"', '-Log', "`"$deviceLog`"")
foreach ($try in 1..80) { $h = Api 'GET' 'api/host' $null; if ($h -and $h.pairing -and $h.pairing.waiting -gt 0) { break }; Start-Sleep -Milliseconds 500 }
$given = Api 'POST' 'api/pin' @{ pin = '4712'; name = 'Lab Headset'; rights = 'play' }
$r.pinGiven = if ($given) { $given.status } else { 'no answer' }
[void]$device.WaitForExit(60000)
$r.deviceResult = "$(Get-Content $deviceLog -ErrorAction SilentlyContinue | Where-Object { $_ -match 'RESULT:' } | Select-Object -Last 1)" -replace '^.*RESULT:\s*', ''
[IO.File]::AppendAllText((Join-Path $InstallDir 'config\pythia-host.conf'), "`nsunshine_name = Lab Marker`n")
$r.before = Get-State
Note 'the earlier version is in use, with a paired device'

# --- the new one over it, with the service and the tray running
$r.newInstallExitCode = Invoke-Bounded 'new version' $Setup 240
$r.newHostUp = Wait-Host 60
$r.newTrayUp = Wait-Tray 60
Start-Sleep -Seconds 8
$r.after = Get-State
$r.hostSaysDevices = (Api 'GET' 'api/host' $null).devices
$pending = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager' -ErrorAction SilentlyContinue).PendingFileRenameOperations
$r.waitingForRestart = @($pending | Where-Object { $_ -match 'Pythia' })
$r.kept = [ordered]@{
    serverCert = ($r.before.serverCert -eq $r.after.serverCert -and $r.after.serverCert -ne 'absent')
    serverKey  = ($r.before.serverKey -eq $r.after.serverKey -and $r.after.serverKey -ne 'absent')
    device     = (($r.before.devices -join ',') -eq ($r.after.devices -join ',') -and ($r.after.devices -contains 'Lab Headset'))
    settings   = ($r.before.marker -and $r.after.marker)
}
foreach ($log in (Join-Path $InstallDir 'config\pythia-host.log'), (Join-Path $env:LOCALAPPDATA 'Pythia Host\pythia-host-tray.log')) { if (Test-Path $log) { Copy-Item $log $Out -Force } }
Note 'writing the report'
[IO.File]::WriteAllText((Join-Path $Out 'report-update.json'), ($r | ConvertTo-Json -Depth 5), (New-Object Text.UTF8Encoding $false))
