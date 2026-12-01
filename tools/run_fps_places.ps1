# Frame times at the user's places (docs/notes/frame-time.ru.md, "FPS по местам"): for each place
# one tools\run_frame_profile.ps1 run off screen at 2560x1440 (CSV profiler with GPU stats), the
# camera "driving" a road route at road height (-SaFlyAsCar, tools\road_route.py) with population
# and traffic, without scripts. Then one table of all places: frame, threads and GPU percentiles
# and the GPU passes that cost the most (tools\frame_profile_places.py).
#
#   tools\run_fps_places.ps1 -Name before [-Game <SaUnreal.exe>] [-Places town,richman,country]
#   tools\run_fps_places.ps1 -Name haze-old -Extra '-SaHeatHazeInMaterial'
#   tools\run_fps_places.ps1 -Name after -Compare before
#
# Places (start and end on the roads; tools\tree_density.py counts the trees near them):
#   town      Grove Street -> Santa Maria Beach (the user's drive), 25 m/s
#   richman   Richman -> Mulholland (palms, hill trees: ~430 trees within 400 m), 20 m/s
#   country   Palomino Creek -> Blueberry through Fern Ridge and Hilltop Farm (redwoods, firs), 30 m/s
#   haze      the Las Venturas Strip south to north in weather 11 (extra sunny Vegas: the heat haze
#             of a hot day is on, the scenario weather-heat-haze), 20 m/s
# -Scripts runs main.scm as Play.cmd does (the intro, the scripts' population); without it the
# runs are -SaNoScripts.
# -Clock (default 12:00) and -Weather (default 0, extra sunny LA; a place may set its own).
# Off-screen numbers differ from the user's fullscreen ones: compare runs of this tool only, in
# one session, and alternate before/after when the machine is loaded.
param(
    [Parameter(Mandatory = $true)][string]$Name,
    [string[]]$Places = @('town', 'richman', 'country'),
    [string]$Game = '',
    [string]$Extra = '',
    [string]$Clock = '12:00',
    [int]$Weather = 0,
    [int]$ResX = 2560,
    [int]$ResY = 1440,
    [string]$Compare = '',
    [switch]$Scripts
)
$ErrorActionPreference = 'Continue'
(Get-Process -Id $PID).PriorityClass = 'Normal'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time, for the whole series
$routes = @{
    'town'    = @{ From = '2495,-1665'; To = '370,-1880'; Speed = 25.0 }
    'richman' = @{ From = '250,-1250'; To = '1300,-900'; Speed = 20.0 }
    'country' = @{ From = '2300,50'; To = '200,0'; Speed = 30.0 }
    'haze'    = @{ From = '2040,1000'; To = '2040,2200'; Speed = 20.0; Weather = 11 }
}
$names = @()
foreach ($place in ($Places -join ',').Split([char[]]', ', [StringSplitOptions]::RemoveEmptyEntries)) {
    $route = $routes[$place]
    if (-not $route) { Write-Output "unknown place $place"; exit 2 }
    $points = (& python (Join-Path $PSScriptRoot 'road_route.py') --from $route.From --to $route.To --lift 3 2>$null)
    $xyz = $points.Split(';') | ForEach-Object { , ($_.Split(',') | ForEach-Object { [double]$_ }) }
    $metres = 0.0
    for ($i = 1; $i -lt $xyz.Count; $i++) {
        $metres += [Math]::Sqrt([Math]::Pow($xyz[$i][0] - $xyz[$i - 1][0], 2) + [Math]::Pow($xyz[$i][1] - $xyz[$i - 1][1], 2))
    }
    $seconds = [int][Math]::Ceiling($metres / $route.Speed)
    $run = "$Name-$place"
    $names += $run
    Write-Output "== $run ($seconds s, $([int]$metres) m)"
    $profileArgs = @{
        Name = $run; Path = 'fly'; Seconds = $seconds; Warmup = 8; ResX = $ResX; ResY = $ResY; Clock = $Clock
        Extra = "$(if ($Scripts) { '' } else { '-SaNoScripts' }) `"-SaFlyRoute=$points`" -SaFlyAsCar -SaWeather=$(if ($route.Weather) { $route.Weather } else { $Weather }) -SaWeatherFxLog $Extra"
    }
    if ($Game) { $profileArgs.Game = $Game }
    & (Join-Path $PSScriptRoot 'run_frame_profile.ps1') @profileArgs | Select-String 'exit code|Perf |no CSV|did not exit' | ForEach-Object { $_.Line }
}
$table = @((Join-Path $PSScriptRoot 'frame_profile_places.py'), '--root', (Join-Path $root 'build\frame-profile')) + $names
if ($Compare) { $table += @('--compare', $Compare, '--name', $Name) }
python @table | Tee-Object (Join-Path $root "build\frame-profile\$Name-places.txt")
