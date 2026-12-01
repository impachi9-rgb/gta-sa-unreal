# Starts the packaged game off screen for a short scenario-like run and lists the network
# endpoints its processes listen on (TCP in the Listen state and every bound UDP endpoint), the
# thing that makes Windows Firewall ask "allow network access" for a new SaUnreal.exe path.
# Exits 0 when the game listens on nothing, 1 when it listens, 2 when it could not run.
#
#   tools\check_listen.ps1                         build\package-play, 40 s, D3D11 off screen
#   tools\check_listen.ps1 -Package build\package-x -Seconds 20 -NullRhi
param(
    [string]$Package = 'build\package-play',
    [int]$Seconds = 40,
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [switch]$NullRhi
)
$root = Split-Path -Parent $PSScriptRoot
$common = (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common
$packageRoot = if ([System.IO.Path]::IsPathRooted($Package)) { $Package }
    elseif (Test-Path (Join-Path $repo $Package)) { Join-Path $repo $Package }
    else { Join-Path $repo "build\$Package" }
$game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
if (-not (Test-Path $game)) { Write-Output "no package at $game"; exit 2 }

if ($NullRhi) { $SaGpuLockMode = 'Shared' }
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time

$own = Join-Path ([IO.Path]::GetTempPath()) "sa-check-listen-$PID"
New-Item -ItemType Directory -Force $own | Out-Null
$log = Join-Path $own 'game.log'
$rhi = if ($NullRhi) { '-nullrhi' } else { '-d3d11' }
$arguments = "/Game/Maps/WorldStream $rhi -RenderOffscreen -windowed -ResX=1280 -ResY=720 -nosound -unattended " +
    "-SaNoScripts `"-SaContentRoot=$Content`" `"-SaUserFiles=$own`" -SaBootstrapSmokeSeconds=$Seconds `"-abslog=$log`""
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
$null = $process.Handle
try { $process.PriorityClass = 'Normal' } catch {}

function Get-Tree([int]$id) {
    $id
    foreach ($child in @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$id" -ErrorAction SilentlyContinue)) {
        Get-Tree $child.ProcessId
    }
}

# Sample while the game runs: some listeners open late (after the map loads).
$seen = @{}
$deadline = (Get-Date).AddSeconds($Seconds + 240)
while (-not $process.HasExited -and (Get-Date) -lt $deadline) {
    $ids = @(Get-Tree $process.Id)
    foreach ($e in @(Get-NetTCPConnection -State Listen -ErrorAction SilentlyContinue | Where-Object { $ids -contains $_.OwningProcess })) {
        $seen["TCP $($e.LocalAddress):$($e.LocalPort) pid $($e.OwningProcess)"] = $true
    }
    foreach ($e in @(Get-NetUDPEndpoint -ErrorAction SilentlyContinue | Where-Object { $ids -contains $_.OwningProcess })) {
        $seen["UDP $($e.LocalAddress):$($e.LocalPort) pid $($e.OwningProcess)"] = $true
    }
    Start-Sleep -Milliseconds 500
}
if (-not $process.HasExited) {
    foreach ($id in @(Get-Tree $process.Id) | Sort-Object -Descending) { Stop-Process -Id $id -Force -Confirm:$false -ErrorAction SilentlyContinue }
    Write-Output 'the game did not exit in time'
}
$ran = (Test-Path $log) -and (Select-String -Path $log -Pattern 'Bootstrap smoke completed' -Quiet)
if ($seen.Count) {
    Write-Output "listening endpoints of the game:"
    $seen.Keys | Sort-Object | ForEach-Object { "  $_" }
} else {
    Write-Output 'the game listened on nothing'
}
Write-Output "log: $log$(if (-not $ran) { ' (the run did not complete its smoke time)' })"
if (-not $ran) { exit 2 }
if ($seen.Count) { exit 1 }
exit 0
