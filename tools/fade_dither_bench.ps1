# The measurement of ADR 0152: the LOD fade drawn alpha-blended (the exe's way, the default) against
# -SaFadeDither (the model's own material dithers the fade), on one game binary, off screen, under
# the GPU lock (every step's script dot-sources tools\gpu_lock.ps1). Three steps, ~18 runs, ~60 min:
#
#   1. tools\perf_routes.ps1, routes fastdrive and flight (the most LOD switching per second),
#      -Runs 3 per mode: mean, p50/p95/p99, render thread, GPU p50 (FSaFrameRecorder).
#      Report: python tools\perf_routes_report.py build\perf-routes\fade-alpha build\perf-routes\fade-dither
#   2. tools\run_frame_profile.ps1 with -csvGpuStats on the flight route, 2 runs per mode: the cost
#      of the GPU passes (GPU/Translucency, GPU/BasePass, GPU/Prepass) and of the instance moves
#      between sets (SaUnreal/ columns, FadeSetMoves). Report: frame_profile_columns.py.
#   3. tools\capture_series.ps1, the camera flying from Grove Street to downtown at ~10 m/s, a frame
#      every 0.5 s, one series per mode: frames of buildings mid-fade, to judge the dither pattern.
#
#   tools\fade_dither_bench.ps1                               build\package-play, every step
#   tools\fade_dither_bench.ps1 -Package build\package-branch1 -Steps 1,3
# Ask the coordinator before running it: the owner may be playing.
param(
    [string]$Package = 'build\package-play',
    [int[]]$Steps = @(1, 2, 3),
    [int]$Runs = 3
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
if (-not [IO.Path]::IsPathRooted($Package)) { $Package = Join-Path $main $Package }
$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
if (-not (Test-Path $game)) { throw "no game at $game" }
$Steps = @($Steps | ForEach-Object { "$_" -split ',' } | Where-Object { $_ } | ForEach-Object { [int]$_ })

if ($Steps -contains 1) {
    & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label fade-alpha -Routes fastdrive, flight -Runs $Runs
    & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label fade-dither -Routes fastdrive, flight -Runs $Runs -Extra '-SaFadeDither'
    python (Join-Path $PSScriptRoot 'perf_routes_report.py') (Join-Path $main 'build\perf-routes\fade-alpha') (Join-Path $main 'build\perf-routes\fade-dither')
}
if ($Steps -contains 2) {
    # perf_routes' flight route (-SaFlythrough over the same points), with the CSV profiler.
    $route = '-SaNoScripts -SaPreload "-SaFlyRoute=1900,-2400,250;-1400,-200,250;-1500,1000,250;400,2300,250;1500,1700,250;2300,800,250;2450,-1650,250"'
    $captures = @()
    foreach ($i in 1, 2) {
        foreach ($mode in @(@{ Name = 'alpha'; Extra = '' }, @{ Name = 'dither'; Extra = ' -SaFadeDither' })) {
            $name = "fadeprof-$($mode.Name)-$i"
            & (Join-Path $PSScriptRoot 'run_frame_profile.ps1') -Name $name -Path fly -Seconds 120 -Rhi d3d12 -Game $game `
                -Extra "$route$($mode.Extra)" | Select-String 'exit code|Frame time|no CSV' | ForEach-Object { $_.Line }
            $captures += Join-Path $root "build\frame-profile\$name\profile.csv"
        }
    }
    python (Join-Path $PSScriptRoot 'frame_profile_columns.py') @captures --warmup 10 --match GPU/ --match FadeSetMoves --match SaUnreal/ --min 0.01
}
if ($Steps -contains 3) {
    $flyRoute = '2250,-1620,45;1900,-1500,45'
    & (Join-Path $PSScriptRoot 'capture_series.ps1') -Package $Package -Name fade-alpha -Route $flyRoute -Fly 30 -Seconds 50 -Every 0.5 -Clock '12:00' -Extra '-SaFreezeClock -SaPreload'
    & (Join-Path $PSScriptRoot 'capture_series.ps1') -Package $Package -Name fade-dither -Route $flyRoute -Fly 30 -Seconds 50 -Every 0.5 -Clock '12:00' -Extra '-SaFreezeClock -SaPreload -SaFadeDither'
    Write-Output "frames: $Package\Windows\SaUnreal\Saved\Screenshots\fade-alpha_t*.png and fade-dither_t*.png (same times: compare pairs)"
}
