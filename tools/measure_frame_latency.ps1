# Input-to-present latency per frame, off screen (-SaInputLatencyLog, Source/SaUnreal/Private/
# SaInputLatency.cpp, docs/adr/0171-input-latency.ru.md). Each case starts the game without a
# window at Normal priority on foot at Grove Street, waits for the scene, and logs the summary
# of the probe: input->present p50/p99, in which frame the game mode read the move, sample->present,
# frame time, the message pump's length and, with -SaRawMouseLoad, the cost of raw mouse moves.
#
#   tools\measure_frame_latency.ps1 [-Cases off,60,144,240] [-Seconds 40] [-Extra "..."]
#   tools\measure_frame_latency.ps1 -Cases off -Extra "-SaInputBeforeController"   the engine's order
#   tools\measure_frame_latency.ps1 -Cases off -Extra "-SaRawMouseLoad=8000"
#   tools\measure_frame_latency.ps1 -Cases 144 -Gfx lowlatency:on                     more graphics options
#
# A case is a frame limit (off, 60, 120, 144, 165, 240: the graphics option framelimit).
# -Game picks the executable; by default the branch package of the current branch
# (tools\branch_package.ps1), else build\package-play of the main checkout.
param(
    [string[]]$Cases = @('off', '60', '144', '240'),
    [int]$Seconds = 40,
    [string]$Extra = '',
    [string]$Gfx = '',
    [string]$Name = 'run',
    [string]$Game = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$Cases = @($Cases | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$root = Split-Path -Parent $PSScriptRoot
$main = & "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT
if (-not $Game) {
    $branch = (git -C $root rev-parse --abbrev-ref HEAD).Trim()
    $pool = 1..8 | ForEach-Object { Join-Path $main "build\package-branch$_" } |
        Where-Object { (Test-Path "$_\branch.txt") -and ((Get-Content "$_\branch.txt" -Raw).Trim() -eq $branch) }
    $Game = if ($pool) { Join-Path @($pool)[0] 'Windows\SaUnreal.exe' } else { Join-Path $main 'build\package-play\Windows\SaUnreal.exe' }
}
if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
$outDir = Join-Path $main "build\frame-latency\$Name"
New-Item -ItemType Directory -Force $outDir | Out-Null
Write-Output "game: $Game"
foreach ($case in $Cases) {
    $log = Join-Path $outDir "latency-$case.log"
    Remove-Item $log -Force -ErrorAction SilentlyContinue
    $limit = if ($case -eq 'off') { 'framelimit:off' } else { "framelimit:$case" }
    if ($Gfx) { $limit += ",$Gfx" }   # one -SaGfx= list: the game reads the first
    $arguments = "/Game/Maps/WorldStream -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ResX=1920 -ResY=1080 " +
        "-nosound -unattended -SaNoScripts -SaNoPopulation -SaPed -SaPedAt=2488,-1666,0 " +
        "-SaGfx=$limit -SaInputLatencyLog -SaInputLatencyEvery=100000 $Extra `"-SaContentRoot=$Content`" " +
        "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
        "-SaBootstrapSmokeSeconds=$Seconds `"-abslog=$log`""
    . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
    $process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    if (-not $process.WaitForExit(($Seconds + 240) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
    Write-Output "== $case $Extra (exit $($process.ExitCode))"
    if (Test-Path $log) {
        Get-Content $log | Select-String 'LogSaInputLatency|low latency \(Reflex\)|Input: the game mode' |
            ForEach-Object { $_.Line -replace '^.*?(LogSaInputLatency|LogSaGraphics|LogSaBootstrap): (Display: )?', '' }
    }
}
