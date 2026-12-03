# Frame evenness along play-like routes (bug 280, docs/notes/frame-evenness.ru.md): each route is
# one off-screen run of the packaged game (-RenderOffscreen, no window, Normal priority, no sound)
# on D3D12 (the default the user plays with) at 2560x1440, with Unreal's CSV profiler from the
# first frame and the port's hitch log (-SaHitchLog), then tools/frame_evenness.py on the capture:
# p50/p95/p99/max, frames over -Limit ms, frame-to-frame change, and each long frame's cause.
#
#   tools\run_play_routes.ps1 -Name before                    every route, results in build\play-routes\before
#   tools\run_play_routes.ps1 -Name after -Routes drive,spin  some routes
#   tools\run_play_routes.ps1 -Name ab -Extra "-dpcvars=gc.IncrementalGCTimePerFrame=0.002"
#   tools\run_play_routes.ps1 -Name tr -Routes drive -Insights   also an Unreal Insights trace
#                                                               (cpu,gpu,frame,loadtime,task)
#   tools\run_play_routes.ps1 -Table before,after             one table of earlier runs
#
# Routes (population, traffic and the 60 Hz simulation on, as in play):
#   walk      CJ walks forward from Grove Street (-SaPedAutoWalk), no scripts, 75 s
#   drive     CJ drives a Sultan from Grove Street through Ganton and Idlewood to downtown
#             (tools/road_route.py grove-downtown, -SaDriveRoute) with the follow camera
#   spin      the camera turns 360 degrees a second at Grove Street (-SaFlySpin), 40 s
#   cutscene  Play.cmd's start with scripts: main.scm's intro cutscene, 100 s
#   gunfight  CJ shoots passers-by in Pershing Square with a pistol (-SaPedAimAtPed), 60 s
#
# -Game defaults to this branch's pool package (tools\branch_package.ps1), else the main package.
# Off-screen frame times differ from a fullscreen window: compare runs of this tool only, made
# one after another on the same machine (-Repeat runs each route that many times; the report
# takes each run separately).
param(
    [string]$Name = 'run',
    [string]$Routes = 'walk,drive,spin,cutscene,gunfight',
    [string]$Game = '',
    [ValidateSet('d3d11', 'd3d12')][string]$Rhi = 'd3d12',
    [int]$ResX = 2560,
    [int]$ResY = 1440,
    [double]$Warmup = 15,
    [double]$Limit = 8,
    [int]$Repeat = 1,
    [string]$Extra = '',
    [switch]$Insights,
    [string]$Table = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
$common = (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common
$outRoot = Join-Path $repo 'build\play-routes'
if ($Table) {
    $files = foreach ($run in $Table.Split(',')) { Get-ChildItem (Join-Path $outRoot $run) -Filter '*.json' | ForEach-Object FullName }
    python (Join-Path $PSScriptRoot 'frame_evenness.py') --table @files
    exit 0
}
if (-not $Game) {
    $branch = (git -C $root rev-parse --abbrev-ref HEAD).Trim()
    $pool = 1..8 | ForEach-Object { Join-Path $repo "build\package-branch$_" } |
        Where-Object { (Test-Path "$_\branch.txt") -and ((Get-Content "$_\branch.txt" -Raw).Trim() -eq $branch) } | Select-Object -First 1
    $Game = if ($pool) { Join-Path $pool 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe' } else { Join-Path $repo 'build\package-play\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe' }
}
if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
if ($Game -like '*\package-play\*') { Write-Output "note: running the main package's exe ($Game)" }
$gameDir = Split-Path $Game
$saved = if ((Split-Path -Leaf $gameDir) -eq 'Win64') { Join-Path (Split-Path (Split-Path $gameDir)) 'Saved' } else { Join-Path $gameDir 'SaUnreal\Saved' }
$csvDir = Join-Path $saved 'Profiling\CSV'
$out = Join-Path $outRoot $Name
New-Item -ItemType Directory -Force $out | Out-Null
Write-Output "game: $Game"

function RoutePoints([string]$route) {
    (& python (Join-Path $PSScriptRoot 'road_route.py') --named $route --lift 0 2>$null)
}

$jsons = @()
foreach ($route in $Routes.Split([char[]]', ', [StringSplitOptions]::RemoveEmptyEntries)) {
    switch ($route) {
        'walk' { $seconds = 75; $routeArgs = "-SaNoScripts -SaPed -SaPedAt=2488,-1666,0 -SaPedAutoWalk -SaBootstrapSmokeSeconds=$seconds" }
        'drive' {
            $text = RoutePoints 'grove-downtown'
            $p = $text.Split(';') | Select-Object -First 2 | ForEach-Object { , ($_.Split(',') | ForEach-Object { [double]$_ }) }
            $heading = [Math]::Atan2(-($p[1][0] - $p[0][0]), $p[1][1] - $p[0][1]) * 180.0 / [Math]::PI
            $at = [string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0:F1},{1:F1},{2:F1}', $p[0][0], $p[0][1], $heading)
            $seconds = 150
            $routeArgs = "-SaNoScripts -SaPed -SaVehicle=sultan -SaVehicleAt=$at -SaPedAt=$at -SaDrive `"-SaDriveRoute=$text`" " +
                "-SaDriveSpeed=22 -SaBootstrapSmokeSeconds=$seconds"
        }
        'spin' { $seconds = 40; $routeArgs = "-SaFlythrough=$seconds `"-SaFlyRoute=2495,-1660,16.5;2495,-1659,16.5`" -SaFlySpin=360" }
        'cutscene' { $seconds = 100; $routeArgs = "-SaPed -SaMouseUniform -SaVehicle=greenwoo -SaBootstrapSmokeSeconds=$seconds" }
        'gunfight' {
            $seconds = 60
            $routeArgs = "-SaNoScripts -SaPed -SaPedAt=1480,-1700,0 -SaWeapons=22:2000 -SaWeaponSlot=2 -SaPedAim -SaPedAimAtPed -SaPedFire " +
                "-SaBootstrapSmokeSeconds=$seconds"
        }
        default { Write-Output "unknown route $route"; continue }
    }
    for ($run = 1; $run -le $Repeat; $run++) {
        $tag = if ($Repeat -gt 1) { "$route-$run" } else { $route }
        $log = Join-Path $out "$tag.log"
        Remove-Item "$out\$tag.*" -Force -ErrorAction SilentlyContinue
        $traceArgs = if ($Insights) { "-trace=cpu,gpu,frame,loadtime,task,bookmark -statnamedevents `"-tracefile=$out\$tag.utrace`"" } else { '' }
        $arguments = "/Game/Maps/WorldStream -$Rhi -SaSimHz=60 -SaSmoothAimStrafe -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed " +
            "-ForceRes -ResX=$ResX -ResY=$ResY -nosound -unattended `"-SaContentRoot=$Content`" " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "$routeArgs -SaPerf=$tag -SaPerfWarmup=$Warmup -SaHitchLog=$Limit -SaHitchLogWarmup=$Warmup " +
            "-csvCaptureFrames=10000000 -csvGpuStats $traceArgs `"-abslog=$log`" $Extra"
        Write-Output "$tag ($seconds s)"
        . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
        $started = Get-Date
        $process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if (-not $process.WaitForExit(($seconds + 300) * 1000)) {
            Stop-Process -Id $process.Id -Force -Confirm:$false
            Write-Output "  did not exit within $($seconds + 300) s; stopped"
        }
        $hitches = Join-Path $saved "Perf\$tag-hitches.csv"
        if (Test-Path $hitches) { Move-Item $hitches (Join-Path $out "$tag.hitches.csv") -Force }
        if (Test-Path $log) { Get-Content $log | Select-String 'Hitches:|Component budget:|Shaders: RHI|PSO|Drive route' | ForEach-Object { "  $($_.Line)" } | Select-Object -First 8 }
        $csv = Get-ChildItem $csvDir -Filter '*.csv' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started } |
            Sort-Object LastWriteTime | Select-Object -Last 1
        if (-not $csv) { Write-Output "  no CSV profile under $csvDir"; continue }
        $capture = Join-Path $out "$tag.csv"
        Move-Item $csv.FullName $capture -Force
        python (Join-Path $PSScriptRoot 'frame_evenness.py') $capture --warmup $Warmup --limit $Limit --json (Join-Path $out "$tag.json") |
            Tee-Object (Join-Path $out "$tag.txt")
        $jsons += Join-Path $out "$tag.json"
    }
}
if ($jsons) { python (Join-Path $PSScriptRoot 'frame_evenness.py') --table @jsons | Tee-Object (Join-Path $out 'table.txt') }
