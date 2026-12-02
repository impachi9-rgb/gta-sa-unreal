# Why the long frames of a perf route are long (docs/notes/hitch-detector.ru.md): runs one route of
# tools\perf_routes.ps1 off screen with -SaHitchLog and its stack sampler, then ranks the causes with
# tools\hitch_report.py (thread, category such as PSO compile / GC / async loading / the port's code,
# the function and the port function it came from; hitches, total and worst ms).
#
#   tools\hitch_route.ps1 -Game build\package-play\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe -Route flight
#   tools\hitch_route.ps1 -Game <exe> -Route flight,fastdrive -Ms 12 -Stacks 3 -Runs 2
#   -Ms      the hitch threshold (12 ms); sampling starts at half of it (-SaHitchStacksFrom)
#   -Warmup  seconds of the route not logged (5)
#   -Stacks  print the N most sampled stacks of each top cause (2)
#   -Extra   more game options, as perf_routes.ps1 -Extra
# The function names come from the .pdb beside the executable (a Development package has it); the
# report says when most frames have none. One game at a time (gpu_lock.ps1, via perf_routes.ps1).
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string[]]$Route,
    [double]$Ms = 12,
    [double]$Warmup = 5,
    [int]$Runs = 1,
    [int]$Stacks = 2,
    [string]$Label = 'hitch',
    [string]$Extra = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
$routes = @($Route | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$culture = [Globalization.CultureInfo]::InvariantCulture
$hitch = "-SaHitchLog=$($Ms.ToString($culture)) -SaHitchLogWarmup=$($Warmup.ToString($culture)) $Extra".Trim()
& (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $Game -Label $Label -Routes $routes -Runs $Runs -Extra $hitch
$out = Join-Path $main "build\perf-routes\$Label"
$files = foreach ($r in $routes) { for ($i = 1; $i -le $Runs; $i++) { Join-Path $out "$Label-$r-$i-hitchstacks.json" } }
$found = @($files | Where-Object { Test-Path $_ })
if (-not $found) { throw "no -hitchstacks.json in $out (did the run end? see $Label-<route>-<n>.log there)" }
$report = Join-Path $out "$Label-$($routes -join '+')-report.md"
python (Join-Path $PSScriptRoot 'hitch_report.py') @found --stacks $Stacks --markdown $report
Write-Output "report: $report"
