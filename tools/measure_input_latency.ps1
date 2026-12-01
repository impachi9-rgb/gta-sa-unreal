# Measures the input latency of the drawn picture off screen (-SaLatencyProbe, see
# Source/SaUnreal/Private/SaBootstrapLatencyProbe.cpp and docs/notes/frame-camera.ru.md): for
# each kind the game starts without a window at Normal priority, the probe gives the key or
# the mouse move at known times and logs when the drawn ped and camera first change.
#
#   tools\measure_input_latency.ps1 [-Kinds walk,run,sprint,mouse,aim] [-Count 8] [-Extra "-SaSimHz=30"]
#
# -Game picks the executable: by default build\package-trace\Windows\SaUnreal.exe of this
# checkout (this checkout's game binary with a package's cooked content, see
# docs/notes/trace-parity.ru.md), else build\package-play\Windows\SaUnreal.exe of the main checkout.
# -MaxFps caps the frame rate (t.MaxFPS); 0 leaves it uncapped.
param(
    [string[]]$Kinds = @('walk', 'run', 'sprint', 'mouse', 'aim'),
    [int]$Count = 8,
    [int]$MaxFps = 0,
    [string]$Extra = '',
    [string]$Game = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
if (-not $Game) {
    $local = Join-Path $root 'build\package-trace\Windows\SaUnreal.exe'
    $Game = if (Test-Path $local) { $local } else { (Join-Path (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT) 'build\package-play\Windows\SaUnreal.exe') }
}
if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
$outDir = Join-Path $root 'build\latency'
New-Item -ItemType Directory -Force $outDir | Out-Null
foreach ($kind in $Kinds) {
    $log = Join-Path $outDir "latency-$kind.log"
    Remove-Item $log -Force -ErrorAction SilentlyContinue
    $weapon = if ($kind -eq 'aim') { '-SaWeapons=24:100 -SaWeaponSlot=2' } else { '' }
    $fps = if ($MaxFps -gt 0) { "-ExecCmds=`"t.MaxFPS $MaxFps`"" } else { '' }
    $arguments = "/Game/Maps/WorldStream -d3d11 -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ResX=1280 -ResY=720 " +
        "-nosound -unattended -SaNoScripts -SaNoPopulation -SaPed -SaPedAt=2488,-1666,0 $weapon " +
        "-SaLatencyProbe=$kind -SaLatencyProbeCount=$Count -SaLatencyProbeExit $fps $Extra `"-SaContentRoot=$Content`" " +
        "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
        "-SaBootstrapSmokeSeconds=600 `"-abslog=$log`""
    . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
    $process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    if (-not $process.WaitForExit(600 * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
    Write-Output "== $kind (exit $($process.ExitCode), log $log)"
    if (Test-Path $log) {
        Get-Content $log | Select-String 'LogSaLatency' | ForEach-Object { $_.Line -replace '^.*LogSaLatency: (Display: |Warning: |Error: )?', '' }
    }
}
