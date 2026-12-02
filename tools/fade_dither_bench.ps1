# The measurement of ADR 0162 (which supersedes ADR 0152's forward + MSAA one): the LOD fade drawn
# alpha-blended (the exe's way, -SaFadeAlpha) against the default dither under TSR (the fading model
# keeps its own opaque material, whose mask noise follows the temporal jitter), on one game binary
# of the deferred renderer, off screen, under the GPU lock (every step's script dot-sources
# tools\gpu_lock.ps1). Each run's log says which fade it drew ("World fade: blended (-SaFadeAlpha"
# / "World fade: dithered (temporal anti-aliasing"). Four steps, ~38 runs, ~90 min:
#
#   1. CPU-bound: tools\perf_routes.ps1, routes fastdrive and flight (the most LOD switching per
#      second) at render scale 100 %, -Runs 3 per mode: mean, p50/p95/p99, render thread, GPU p50.
#      Report: python tools\perf_routes_report.py build\perf-routes\fade-alpha build\perf-routes\fade-dither
#   2. GPU-bound, standing for a weak GPU: the same routes at render scale 200 % (r.ScreenPercentage
#      from [ConsoleVariables], which wins over the graphics options; the 2560x1440 output renders
#      5120x2880 internally). Labels fade-alpha-gpu, fade-dither-gpu. Check in the report that GPU
#      p50 rose to where it bounds the frame; if not, raise -GpuScale.
#   3. tools\run_frame_profile.ps1 with -csvGpuStats on the flight route, 2 runs per mode and scale:
#      the GPU passes (GPU/BasePass, GPU/Prepass, GPU/Translucency, GPU/ShadowDepths, GPU/Lumen*) and
#      the instance moves between sets (SaUnreal/ columns, FadeSetMoves). Report: frame_profile_columns.py.
#   4. tools\capture_series.ps1, the camera flying from Grove Street to downtown at ~10 m/s, a frame
#      every 0.5 s, noon: one series per mode (fade-alpha, fade-dither under TSR) and one of the
#      dither forced under SMAA (fade-dither-smaa: the fixed pattern of bug 39 that the rule avoids).
#      Pairs of the same moment with buildings mid-fade, for the owner to judge.
#
#   tools\fade_dither_bench.ps1                               build\package-play, every step
#   tools\fade_dither_bench.ps1 -Package build\package-branch1 -Steps 1,2
# Ask the coordinator before running it: the owner may be playing.
param(
    [string]$Package = 'build\package-play',
    [int[]]$Steps = @(1, 2, 3, 4),
    [int]$Runs = 3,
    [int]$GpuScale = 200
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
if (-not [IO.Path]::IsPathRooted($Package)) { $Package = Join-Path $main $Package }
$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
if (-not (Test-Path $game)) { throw "no game at $game" }
$Steps = @($Steps | ForEach-Object { "$_" -split ',' } | Where-Object { $_ } | ForEach-Object { [int]$_ })

# The two modes: the executable's blending, and the default (dither under the default TSR).
$modes = @(@{ Name = 'alpha'; Extra = '-SaFadeAlpha' }, @{ Name = 'dither'; Extra = '' })
$gpuBound = "-ini:Engine:[ConsoleVariables]:r.ScreenPercentage=$GpuScale"
$perf = Join-Path $main 'build\perf-routes'

if ($Steps -contains 1) {
    foreach ($mode in $modes) {
        & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label "fade-$($mode.Name)" -Routes fastdrive, flight -Runs $Runs -Extra $mode.Extra
    }
    python (Join-Path $PSScriptRoot 'perf_routes_report.py') (Join-Path $perf 'fade-alpha') (Join-Path $perf 'fade-dither')
}
if ($Steps -contains 2) {
    foreach ($mode in $modes) {
        & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label "fade-$($mode.Name)-gpu" -Routes fastdrive, flight -Runs $Runs -Extra "$gpuBound $($mode.Extra)"
    }
    python (Join-Path $PSScriptRoot 'perf_routes_report.py') (Join-Path $perf 'fade-alpha-gpu') (Join-Path $perf 'fade-dither-gpu')
}
if ($Steps -contains 3) {
    # perf_routes' flight route (-SaFlythrough over the same points), with the CSV profiler.
    $route = '-SaNoScripts -SaPreload "-SaFlyRoute=1900,-2400,250;-1400,-200,250;-1500,1000,250;400,2300,250;1500,1700,250;2300,800,250;2450,-1650,250"'
    foreach ($scale in @(@{ Name = ''; Extra = '' }, @{ Name = '-gpu'; Extra = " $gpuBound" })) {
        $captures = @()
        foreach ($i in 1, 2) {
            foreach ($mode in $modes) {
                $name = "fadeprof-$($mode.Name)$($scale.Name)-$i"
                & (Join-Path $PSScriptRoot 'run_frame_profile.ps1') -Name $name -Path fly -Seconds 120 -Rhi d3d12 -Game $game `
                    -Extra "$route$($scale.Extra) $($mode.Extra)" | Select-String 'exit code|Frame time|no CSV' | ForEach-Object { $_.Line }
                $captures += Join-Path $root "build\frame-profile\$name\profile.csv"
            }
        }
        python (Join-Path $PSScriptRoot 'frame_profile_columns.py') @captures --warmup 10 --match GPU/ --match FadeSetMoves --match SaUnreal/ --min 0.01
    }
}
if ($Steps -contains 4) {
    $flyRoute = '2250,-1620,45;1900,-1500,45'
    $series = @(
        @{ Name = 'fade-alpha'; Extra = '-SaFadeAlpha' },
        @{ Name = 'fade-dither'; Extra = '' },
        @{ Name = 'fade-dither-smaa'; Extra = '-SaFadeDither -SaGfx=aa:SMAA' })
    foreach ($entry in $series) {
        & (Join-Path $PSScriptRoot 'capture_series.ps1') -Package $Package -Name $entry.Name -Route $flyRoute -Fly 30 -Seconds 50 -Every 0.5 -Clock '12:00' -Extra "-SaFreezeClock -SaPreload $($entry.Extra)"
    }
    Write-Output "frames: $Package\Windows\SaUnreal\Saved\Screenshots\fade-alpha_t*.png, fade-dither_t*.png and fade-dither-smaa_t*.png (same times: compare pairs)"
}
