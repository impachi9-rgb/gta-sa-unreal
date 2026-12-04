# Frame times of one game binary along fixed gameplay routes, in any build configuration
# (Development, Shipping, Shipping with LTO or PGO): the game's own recorder (-SaPerf, -SaPerfFrames,
# FSaFrameRecorder) writes Saved/Perf/<name>.json and .csv, which needs neither logs nor stat
# commands, so it works in Shipping. Off screen (-RenderOffscreen), D3D12, 2560x1440, no sound,
# Normal priority, one game at a time (tools\gpu_lock.ps1). docs/notes/shipping.ru.md.
#
#   tools\perf_routes.ps1 -Game build\package-ship\Windows\SaUnreal\Binaries\Win64\SaUnreal-Win64-Shipping.exe -Label ship
#   tools\perf_routes.ps1 -Game <exe> -Label dev -Routes fly,park -Runs 2
#   -Pgo   a PGO-instrumented binary (tools\pgo.ps1): no measurement, the runs only train it; its
#          .pgc files are written beside the exe when each run exits.
#   -Insights  also records an Unreal Insights trace of each run (cpu, gpu, frame, rhicommands; stat
#          scopes as named events) and ranks the game, render, RHI and GPU threads' timers after the
#          warm-up (tools/insights_report.py, <name>-insights\insights.txt). Named events cost time:
#          compare -Insights runs only with each other.
# Then: python tools\perf_routes_report.py build\perf-routes\dev build\perf-routes\ship ...
#
# Routes (the same start every run):
#   fly       -SaFlythrough=150: the spectator flies the default route over the whole map
#   park      Glen Park at noon, CJ standing among traffic and peds (60 s)
#   grass     the same with the camera turning all the time (-SaPedCameraSpin=3): the grass on every
#             side, and the view test of the plants while the camera turns (bug 195)
#   drive     CJ drives a Greenwood north-west from Glen Park with W held (65 s)
#   gunfight  a gang war in Idlewood: Ballas attack, the Grove fights back (60 s)
#   crowd     24 test peds round CJ in Grove Street (60 s)
#   cutscene  Play.cmd's start with scripts: the intro cutscene, then Grove Street (120 s)
# The benchmark set of bug 280 (docs/notes/frame-benchmarks.ru.md; -Routes bench runs all six). With
# -SaPreload: the whole world loaded before the first frame, as the game does behind its main menu:
#   interior  CJ's house (area 3), CJ standing (45 s)
#   lscentre  downtown Los Santos, Pershing Square at noon, CJ standing among traffic and peds (60 s)
#   fastdrive the camera at a car's height and speed (60 m/s, -SaFlyAsCar) along the roads from
#             Grove Street to Doherty, San Fierro (6.8 km, 115 s; tools/road_route.py)
#   sfdrive   CJ drives a Premier at 20 m/s (-SaDriveRoute) through San Fierro: Doherty north to
#             Calton Heights, then east and south through downtown, among the ambient peds and
#             traffic that stream in there (1.9 km, 150 s; bug 335; tools/road_route.py)
#   sfdrivecold the same without -SaPreload: the world streams in while the peds do, as in play
#   whetstone CJ drives a Premier at 30 m/s from Flint County west over the hills to Whetstone, the
#             road of bug 345 (2.5 km, 110 s, no -SaPreload; tools/road_route.py)
#   flight    a fast flight 250 m up: LS airport, San Fierro, the desert, Las Venturas, back (120 s)
#   teleport  CJ warped Grove Street -> Doherty -> the Strip -> Grove Street every 20 s (85 s)
#   turn      a 360-degree camera turn every 3 s at Grove Street (60 s)
# Night routes (the last -SaClock= of the command line wins over the common 12:00): the street lamps
# and headlights of CPointLights, for the cost of the "localshadows" option (ADR 0199):
#   nightgrove Grove Street at 23:00, CJ standing among traffic and peds (60 s)
#   nightstrip the Las Venturas Strip at 23:00, CJ standing among traffic and peds (60 s)
param(
    [Parameter(Mandatory)][string]$Game,
    [Parameter(Mandatory)][string]$Label,
    [string[]]$Routes = @('fly', 'park', 'drive', 'gunfight', 'crowd', 'cutscene'),
    [int]$Runs = 1,
    [string]$Extra = '',
    [switch]$Pgo,
    [switch]$Insights,
    [string]$UnrealInsights = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealInsights.exe',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
if (-not [IO.Path]::IsPathRooted($Game)) { $Game = Join-Path $main $Game }
if (-not (Test-Path $Game)) { throw "no game at $Game" }
$Routes = @($Routes | ForEach-Object { $_ -split ',' } | Where-Object { $_ } |
    ForEach-Object { if ($_ -eq 'bench') { 'interior', 'lscentre', 'fastdrive', 'flight', 'teleport', 'turn' } else { $_ } })
$out = Join-Path $main "build\perf-routes\$Label"
New-Item -ItemType Directory -Force $out | Out-Null

$table = @{
    fly      = @{ Seconds = 150; Warmup = 15; Args = '-SaFlythrough=150' }
    park     = @{ Seconds = 60; Warmup = 25; Args = '-SaNoScripts -SaPed -SaPedAt=1960,-1190,0' }
    grass    = @{ Seconds = 60; Warmup = 25; Args = '-SaNoScripts -SaPed -SaPedAt=1960,-1190,0 -SaPedCameraSpin=3' }
    drive    = @{ Seconds = 65; Warmup = 10; Args = '-SaNoScripts -SaPed -SaPedAt=1960,-1190,0 -SaVehicle=greenwoo -SaDrive -SaVehicleAt=1962,-1190,307 -SaKeyPress=8:W:55000' }
    gunfight = @{ Seconds = 60; Warmup = 10; Args = '-SaNoScripts -SaPed -SaPedAt=2495,-1665,0 -SaGangWarsActive "-SaGangWarsZone=IWD1:0:30;IWD4:1:30" -SaGangWarsAttackAt=8000' }
    crowd    = @{ Seconds = 60; Warmup = 10; Args = '-SaNoScripts -SaPed -SaPedAt=2488,-1666,0 -SaTestCrowd=2488,-1656,24' }
    cutscene = @{ Seconds = 120; Warmup = 20; Args = '-SaMouseUniform -SaPed -SaVehicle=greenwoo' }
    interior = @{ Seconds = 45; Warmup = 10; Args = '-SaNoScripts -SaPreload -SaPed -SaArea=3 -SaPedWarpAt=2,2496.0,-1708.0,1013.2,180' }
    lscentre = @{ Seconds = 60; Warmup = 15; Args = '-SaNoScripts -SaPreload -SaPed -SaPedAt=1480,-1730,0' }
    fastdrive = @{ Seconds = 115; Warmup = 5; Args = '-SaNoScripts -SaPreload -SaFlythrough=115 -SaFlyAsCar -SaFlyAboveGround=2 "-SaFlyRoute=2407.5,-1659.0,15.4;2257.2,-1658.9,17.2;2110.0,-1613.9,15.4;1986.1,-1515.2,5.2;1828.9,-1460.9,15.2;1657.8,-1440.8,15.4;1504.6,-1440.8,15.4;1357.5,-1394.9,15.2;1201.0,-1395.1,15.2;1030.0,-1395.2,15.1;859.6,-1395.4,15.1;699.5,-1395.1,15.4;544.0,-1406.8,17.6;392.0,-1410.6,36.0;256.5,-1483.4,28.4;109.8,-1534.0,8.8;-46.0,-1514.6,3.8;-149.8,-1403.1,4.6;-140.4,-1249.0,4.6;-86.2,-1105.6,4.5;-149.0,-965.2,30.0;-286.6,-878.4,48.0;-362.9,-736.8,28.5;-420.4,-596.5,12.4;-429.0,-442.5,19.1;-582.9,-391.0,24.1;-735.1,-433.2,17.9;-900.4,-457.9,27.4;-1054.5,-458.6,37.1;-1150.9,-581.5,34.6;-1195.5,-725.0,59.2;-1346.2,-814.9,79.0;-1513.2,-818.9,61.0;-1665.1,-772.0,44.5;-1760.2,-639.6,20.2;-1825.1,-496.4,16.9;-1803.8,-346.6,23.2;-1799.1,-190.8,15.6;-1910.2,-83.1,26.5;-2006.5,58.2,31.9;-2006.5,158.1,29.5"' }
    flight   = @{ Seconds = 120; Warmup = 5; Args = '-SaNoScripts -SaPreload -SaFlythrough=120 "-SaFlyRoute=1900,-2400,250;-1400,-200,250;-1500,1000,250;400,2300,250;1500,1700,250;2300,800,250;2450,-1650,250"' }
    sfdrive  = @{ Seconds = 150; Warmup = 10; Args = '-SaNoScripts -SaPreload -SaPed -SaVehicle=premier -SaVehicleAt=-2006.5,158.1,0 -SaPedAt=-2006.5,158.1,0 -SaDrive -SaDriveSpeed=20 "-SaDriveRoute=-2006.5,158.1,28.5;-2006.4,198.2,28.5;-2006.5,238.2,29.8;-2004.0,278.2,34.2;-2003.6,320.2,36.0;-2003.6,363.6,36.0;-2003.6,418.4,36.0;-2003.6,458.4,36.0;-2003.8,504.0,35.8;-2003.1,551.8,36.0;-2003.2,592.8,36.0;-1947.1,605.8,36.0;-1899.1,605.9,36.0;-1899.1,655.8,39.2;-1899.1,695.8,46.2;-1899.1,758.4,46.2;-1899.1,815.4,36.2;-1899.1,873.2,36.0;-1899.1,924.8,36.0;-1892.4,985.9,36.0;-1884.1,1039.4,46.0;-1884.0,1089.5,46.2;-1884.0,1143.2,46.2;-1857.6,1177.6,43.2;-1811.5,1186.2,27.0;-1761.6,1186.6,25.9;-1714.1,1186.6,25.9;-1668.6,1186.6,14.8;-1625.2,1187.0,8.1;-1603.9,1134.4,8.0;-1603.8,1074.5,8.0;-1603.6,1034.2,8.0;-1581.4,981.2,8.0;-1559.9,936.2,8.0;-1558.9,886.9,8.0;-1529.2,854.2,8.0;-1534.5,799.9,8.0;-1538.6,755.5,8.0"' }
    sfdrivecold = @{ Seconds = 150; Warmup = 10; Args = '-SaNoScripts -SaPed -SaVehicle=premier -SaVehicleAt=-2006.5,158.1,0 -SaPedAt=-2006.5,158.1,0 -SaDrive -SaDriveSpeed=20 "-SaDriveRoute=-2006.5,158.1,28.5;-2006.4,198.2,28.5;-2006.5,238.2,29.8;-2004.0,278.2,34.2;-2003.6,320.2,36.0;-2003.6,363.6,36.0;-2003.6,418.4,36.0;-2003.6,458.4,36.0;-2003.8,504.0,35.8;-2003.1,551.8,36.0;-2003.2,592.8,36.0;-1947.1,605.8,36.0;-1899.1,605.9,36.0;-1899.1,655.8,39.2;-1899.1,695.8,46.2;-1899.1,758.4,46.2;-1899.1,815.4,36.2;-1899.1,873.2,36.0;-1899.1,924.8,36.0;-1892.4,985.9,36.0;-1884.1,1039.4,46.0;-1884.0,1089.5,46.2;-1884.0,1143.2,46.2;-1857.6,1177.6,43.2;-1811.5,1186.2,27.0;-1761.6,1186.6,25.9;-1714.1,1186.6,25.9;-1668.6,1186.6,14.8;-1625.2,1187.0,8.1;-1603.9,1134.4,8.0;-1603.8,1074.5,8.0;-1603.6,1034.2,8.0;-1581.4,981.2,8.0;-1559.9,936.2,8.0;-1558.9,886.9,8.0;-1529.2,854.2,8.0;-1534.5,799.9,8.0;-1538.6,755.5,8.0"' }
    whetstone = @{ Seconds = 110; Warmup = 10; Args = '-SaNoScripts -SaPed -SaVehicle=premier -SaVehicleAt=-567.8,-1458.9,0 -SaPedAt=-567.8,-1458.9,0 -SaDrive -SaDriveSpeed=30 "-SaDriveRoute=-567.8,-1458.9,8.2;-614.4,-1484.2,14.2;-656.4,-1492.0,19.6;-658.6,-1541.2,21.1;-661.5,-1582.9,22.8;-666.9,-1631.0,25.6;-674.9,-1671.5,29.4;-699.8,-1716.4,39.8;-719.1,-1673.5,49.5;-719.8,-1627.1,52.1;-718.6,-1570.8,54.4;-716.8,-1508.8,56.4;-715.1,-1445.8,58.2;-714.9,-1386.1,60.0;-717.0,-1334.4,61.8;-726.9,-1281.6,64.6;-761.5,-1311.0,74.2;-764.2,-1357.5,79.0;-763.4,-1415.6,83.9;-759.8,-1514.9,90.5;-758.1,-1582.9,93.8;-761.2,-1676.8,96.1;-769.5,-1727.5,95.2;-795.8,-1775.2,91.2;-826.4,-1806.9,90.9;-846.9,-1846.6,89.9;-870.1,-1880.0,86.4;-906.6,-1897.4,83.0;-971.8,-1905.0,79.8;-1039.4,-1906.4,76.8;-1080.8,-1904.5,75.6;-1128.1,-1901.2,74.6;-1166.4,-1886.2,76.9;-1188.9,-1851.9,66.9;-1200.6,-1807.0,52.2;-1228.0,-1763.9,45.8;-1261.0,-1732.4,45.0;-1295.2,-1704.9,44.8;-1330.4,-1681.1,44.5;-1365.8,-1661.0,44.2;-1417.6,-1637.1,43.9;-1463.2,-1621.8,42.8;-1505.8,-1611.2,38.5;-1546.1,-1605.5,36.6;-1549.0,-1545.1,36.6;-1586.4,-1512.6,36.6;-1628.4,-1506.6,36.1;-1690.1,-1494.6,33.8"' }
    teleport = @{ Seconds = 85; Warmup = 10; Args = '-SaNoScripts -SaPreload -SaPed -SaPedAt=2488,-1659,0 "-SaPedWarpAt=20,-2006.5,158.1,31.0,0;40,2048.6,1013.6,11.1,0;60,2488.5,-1658.6,13.7,90"' }
    nightgrove = @{ Seconds = 60; Warmup = 15; Args = '-SaNoScripts -SaPreload -SaPed -SaPedAt=2488,-1666,0 -SaClock=23:00' }
    nightstrip = @{ Seconds = 60; Warmup = 15; Args = '-SaNoScripts -SaPreload -SaPed -SaPedAt=2048.6,1013.6,0 -SaClock=23:00' }
    turn     = @{ Seconds = 60; Warmup = 5; Args = '-SaNoScripts -SaPreload -SaFlythrough=60 "-SaFlyRoute=2495,-1680,16;2495.5,-1680,16" -SaFlySpin=120' }
}
foreach ($r in $Routes) { if (-not $table.ContainsKey($r)) { throw "unknown route $r (known: $($table.Keys -join ', '))" } }

# Saved: beside the package's Content for Development, %LOCALAPPDATA%\SaUnreal\Saved for Shipping
# (an "installed" build saves to the user's folder, FPaths::ShouldSaveToUserDir).
$gameDir = Split-Path $Game
$packageSaved = if ((Split-Path -Leaf $gameDir) -eq 'Win64') { Join-Path (Split-Path (Split-Path $gameDir)) 'Saved' } else { Join-Path $gameDir 'SaUnreal\Saved' }
$userSaved = Join-Path $env:LOCALAPPDATA 'SaUnreal\Saved'
$userFiles = Join-Path $out 'userfiles'
New-Item -ItemType Directory -Force $userFiles | Out-Null
$settings = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'SA-Unreal User Files\sa_unreal.set'
if ((Test-Path $settings) -and -not (Test-Path (Join-Path $userFiles 'sa_unreal.set'))) { Copy-Item $settings $userFiles }

. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
# Other work on the machine during a run (another session's compile, a cook) starves the engine's
# worker threads and shows as render-thread waits (bug 335): each run reports the CPU time other
# processes used during it, in cores, and the three largest users. The total comes from the
# machine's busy time (GetSystemTimes) less the game's own CPU time: a sum over Get-Process
# snapshots misses processes that start and end within the run, such as each cl.exe of a compile
# (bug 345: a run with MSVC at 7-11 cores reported 1.3).
Add-Type -Namespace SaPerf -Name SystemTimes -MemberDefinition '[DllImport("kernel32.dll")] public static extern bool GetSystemTimes(out long idle, out long kernel, out long user);'
function Get-SaCpuTimes {
    $times = @{}
    $idle = 0; $kernel = 0; $user = 0
    if ([SaPerf.SystemTimes]::GetSystemTimes([ref]$idle, [ref]$kernel, [ref]$user)) { $times['busy'] = ($kernel + $user - $idle) / 1e7 }
    foreach ($p in Get-Process -ErrorAction SilentlyContinue) {
        try { $times[$p.Id] = @($p.ProcessName, $p.TotalProcessorTime.TotalSeconds) } catch {}
    }
    $times
}
function Format-SaOtherLoad($Before, $After, [double]$Seconds, [int[]]$Exclude, [double]$GameCpu) {
    $use = @{}
    foreach ($id in $After.Keys) {
        if ($id -is [string]) { continue }
        if ($Exclude -contains $id -or $id -eq $PID -or $id -eq 0) { continue }
        $name = $After[$id][0]
        if ($name -eq 'Idle' -or $name -like 'SaUnreal*') { continue }
        $start = if ($Before.ContainsKey($id) -and $Before[$id][0] -eq $name) { $Before[$id][1] } else { 0 }
        $use[$name] = [double]$use[$name] + ($After[$id][1] - $start)
    }
    $total = ($use.Values | Measure-Object -Sum).Sum
    if ($Before.ContainsKey('busy') -and $After.ContainsKey('busy')) { $total = [Math]::Max(0, $After['busy'] - $Before['busy'] - $GameCpu) }
    $top = ($use.GetEnumerator() | Sort-Object Value -Descending | Select-Object -First 3 |
        ForEach-Object { '{0} {1:N1}' -f $_.Key, ($_.Value / $Seconds) }) -join ', '
    'other processes {0:N1} cores ({1})' -f ($total / $Seconds), $top
}
$common = "/Game/Maps/WorldStream -d3d12 -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ForceRes -ResX=2560 -ResY=1440 " +
    "-nosound -unattended `"-SaContentRoot=$Content`" `"-SaUserFiles=$userFiles`" -SaLocalPlayer " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`""
for ($i = 1; $i -le $Runs; $i++) {
    foreach ($route in $Routes) {
        $r = $table[$route]
        $name = "$Label-$route-$i"
        $perf = if ($Pgo) { '' } else { "-SaPerf=$name -SaPerfWarmup=$($r.Warmup) -SaPerfFrames" }
        $smoke = if ($r.Args -match '-SaFlythrough=') { '' } else { "-SaBootstrapSmokeSeconds=$($r.Seconds)" }
        $arguments = "$common $($r.Args) $perf $smoke $Extra"
        $utrace = Join-Path $out "$name.utrace"
        if ($Insights) {
            Remove-Item $utrace -Force -ErrorAction SilentlyContinue
            $arguments += " -trace=cpu,gpu,frame,rhicommands -statnamedevents `"-tracefile=$utrace`""
        }
        foreach ($dir in @($packageSaved, $userSaved)) { Remove-Item (Join-Path $dir "Perf\$name.*"), (Join-Path $dir "Perf\$name-*") -Force -ErrorAction SilentlyContinue }
        Wait-SaUserGame
        $started = Get-Date
        $cpuBefore = Get-SaCpuTimes
        $process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        $limit = ($r.Seconds + 240) * $(if ($Pgo) { 3 } else { 1 })   # an instrumented binary is slower
        if (-not $process.WaitForExit($limit * 1000)) {
            Stop-Process -Id $process.Id -Force -Confirm:$false
            Write-Output "$name - did not exit within $limit s; stopped"
            continue
        }
        $took = ((Get-Date) - $started).TotalSeconds
        $gameCpu = try { $process.TotalProcessorTime.TotalSeconds } catch { 0 }
        $otherLoad = Format-SaOtherLoad $cpuBefore (Get-SaCpuTimes) $took @($process.Id) $gameCpu
        # The run's game log beside its report (the evidence logs -Extra asks for: -SaPlantsPopLog, -SaHitchLog).
        $log = @($packageSaved, $userSaved) | ForEach-Object { Join-Path $_ 'Logs\SaUnreal.log' } | Where-Object { Test-Path $_ } |
            Sort-Object { (Get-Item $_).LastWriteTime } | Select-Object -Last 1
        if ($log -and (Get-Item $log).LastWriteTime -ge $started) { Copy-Item $log (Join-Path $out "$name.log") -Force }
        if ($Pgo) { Write-Output ("{0} - exit code {1}, {2:N0} s" -f $name, $process.ExitCode, $took); continue }
        $json = @($packageSaved, $userSaved) | ForEach-Object { Join-Path $_ "Perf\$name.json" } | Where-Object { Test-Path $_ } | Select-Object -First 1
        if (-not $json) { Write-Output ("{0} - exit code {1}, {2:N0} s, no report" -f $name, $process.ExitCode, $took); continue }
        Move-Item $json (Join-Path $out "$name.json") -Force
        Move-Item ([IO.Path]::ChangeExtension($json, '.csv')) (Join-Path $out "$name.csv") -Force -ErrorAction SilentlyContinue
        foreach ($suffix in @('-present.csv', '-hitches.csv', '-hitchstacks.json')) {
            $side = Join-Path (Split-Path $json) "$name$suffix"
            if (Test-Path $side) { Move-Item $side (Join-Path $out "$name$suffix") -Force }
        }
        if ($Insights -and (Test-Path $utrace)) {
            & "$PSScriptRoot\insights_export.ps1" -Trace $utrace -Out (Join-Path $out "$name-insights") -From ($r.Warmup + 5) -UnrealInsights $UnrealInsights | Out-Null
        }
        $w = (Get-Content (Join-Path $out "$name.json") -Raw | ConvertFrom-Json).warm
        Write-Output ("{0} - {1:N0} s; warm frames {2}, p50 {3:N2} p99 {4:N2} p99.9 {5:N2} max {6:N1} ms, >8 ms {7}; {8}" -f $name, $took, $w.frames,
            $w.frame_ms.p50, $w.frame_ms.p99, $w.frame_ms.p999, $w.frame_ms.max, $w.frames_over_8ms, $otherLoad)
    }
}
Write-Output "reports in $out"
