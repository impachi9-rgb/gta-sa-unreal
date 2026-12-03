# Streaming measurement in the game, off screen (bug 151; docs/plan-streaming.ru.md stage 0;
# docs/notes/streaming.ru.md). Routes:
#   grove-santa-maria, freeway   the camera "drives" a road route of tools/road_route.py with
#                                -SaFlythrough at road height + 3 m (-SaFlyAsCar hands
#                                CStreaming::Update its speed as the player's car's)
#   spin                         standing at Grove Street, the camera turning 360 degrees a second
#   look                         bug 293: at 2110,-1753 looking east, every 3 s a look 90 degrees to
#                                the right for 0.3 s and back (-SaFlyLook)
#   hill                         160 m over the Vinewood hills, turning 45 degrees a second (far view)
#   drive-<route>                the player's car (-Car) driven along that route by the analogue
#                                pad (-SaDriveRoute=, FSaRouteDriver) with the game's follow
#                                camera: the car's speed and the camera's FOV and distance as in play
# each once with the generous streaming (the default) and once with the executable's
# (-SaStreamExe -SaStreamExeOrder); the mode fadeexe is the generous streaming with the
# executable's fade per model (-SaLodFadeExe, docs/plan-streaming.ru.md stage 1).
# -Speed sets the speed of the flights and drives in m/s (25, the freeway 45 / 40). Every run writes, in build\streaming-routes\<name>.*:
#   .log          the game log: "Pop-in:" (HD appearing where the camera already looked),
#                 "LOD swaps:" (sa::LodSwapMeter: LOD <-> HD swaps without a transition, by
#                 distance, and repeats within 1 s), "Perf" (-SaPerf), the streaming totals and,
#                 for drive routes, "Drive route" (time, speed, resets)
#   .others.txt   other game processes that ran beside it (the user's game, other sessions' runs):
#                 the run first waits up to -WaitQuiet seconds (1200) for them to end, and with
#                 -Retry N it is repeated up to N times while another game ran beside it
#   .csv          Unreal's CSV profile of the whole run (-csvCaptureFrames, -csvGpuStats)
#   .report.txt   tools/streaming_route_report.py on it: frame time percentiles, frames over
#   .report.json  16.7 / 33.3 ms, hitches (> 2 x median) by cause, draw calls per pass
# and summary.txt / summary.json collect them.
#
#   tools\run_streaming_routes.ps1 [-Game <SaUnreal.exe>] [-Routes grove-santa-maria,freeway,spin,drive-grove-santa-maria]
#       [-Modes generous,exe] [-ResX 1920 -ResY 1080] [-Car sultan] [-WeakPc] [-Extra '...']
#
# -WeakPc approximates the project's weak PC (Ryzen 3 1200: 4 cores, 4 threads): the process may
# run on 4 physical cores only (affinity; one logical processor of each SMT pair), Unreal sizes
# its thread pools for 4 cores (-corelimit=4), and the engine scalability is 0 (low) at 1920x1080.
# It does NOT emulate the GTX 1050's GPU (the GPU here is several times faster), the 1200's
# per-core speed and cache, nor its RAM/VRAM size or disk: CPU-bound thread contention is the
# only part it shows. The run names get the suffix -weak.
#
# -Game defaults to build\package-check\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe of this
# checkout (tools\link-package.ps1), else the main package. Off screen, no sound, Normal priority.
param(
    [string]$Game = '',
    [string]$Routes = 'grove-santa-maria,freeway,spin,drive-grove-santa-maria',
    [string]$Modes = 'generous,exe',
    [int]$ResX = 1920,
    [int]$ResY = 1080,
    [string]$Clock = '12:00',
    [string]$Car = 'sultan',
    [double]$Speed = 0,
    [switch]$WeakPc,
    [double]$Warmup = 5,
    [string]$Extra = '',
    [int]$WaitQuiet = 1200,
    [int]$Retry = 0,
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
if (-not $Game) {
    $local = Join-Path $root 'build\package-check\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
    $Game = if (Test-Path $local) { $local } else { (Join-Path (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT) 'build\package-play\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe') }
}
if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
# The packaged project's Saved folder (CSV profiles): beside Content for the inner executable.
$gameDir = Split-Path $Game
$saved = if ((Split-Path -Leaf $gameDir) -eq 'Win64') { Join-Path (Split-Path (Split-Path $gameDir)) 'Saved' } else { Join-Path $gameDir 'SaUnreal\Saved' }
$csvDir = Join-Path $saved 'Profiling\CSV'
$out = Join-Path $root 'build\streaming-routes'
New-Item -ItemType Directory -Force $out | Out-Null

$affinity = $null
$weakArgs = ''
$suffix = ''
if ($WeakPc) {
    $cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
    # Windows numbers the two logical processors of an SMT core next to each other.
    $step = if ($cpu.NumberOfLogicalProcessors -ge 2 * $cpu.NumberOfCores) { 2 } else { 1 }
    $mask = 0
    for ($i = 0; $i -lt 4; $i++) { $mask = $mask -bor (1 -shl ($i * $step)) }
    $affinity = [IntPtr]$mask
    $weakArgs = '-corelimit=4 "-ExecCmds=scalability 0"'
    $suffix = '-weak'
    # Unreal saves "scalability 0" into the package's GameUserSettings.ini on exit, and every later
    # run of that package (the user's game included) would start at Low: keep the file as it was.
    $userSettings = Join-Path $saved 'Config\Windows\GameUserSettings.ini'
    $userSettingsText = if (Test-Path $userSettings) { [IO.File]::ReadAllText($userSettings) } else { $null }
    Write-Output ("weak PC: affinity 0x{0:X} on {1} ({2} cores, {3} threads), -corelimit=4, scalability 0, {4}x{5}" -f $mask, $cpu.Name.Trim(), $cpu.NumberOfCores, $cpu.NumberOfLogicalProcessors, $ResX, $ResY)
}

function RestoreUserSettings {
    if (-not $WeakPc) { return }
    if ($null -ne $userSettingsText) { [IO.File]::WriteAllText($userSettings, $userSettingsText) }
    elseif (Test-Path $userSettings) { Remove-Item -LiteralPath $userSettings }
}
trap { RestoreUserSettings; break }

function OtherGames {
    @(Get-CimInstance Win32_Process -Filter "Name='SaUnreal.exe' OR Name='SaUnreal-Win64-Shipping.exe' OR Name='gta_sa.exe'" -ErrorAction SilentlyContinue)
}

function RoutePoints([string]$name, [double]$lift) {
    $text = (& python (Join-Path $PSScriptRoot 'road_route.py') --named $name --lift $lift 2>$null)
    $xyz = $text.Split(';') | ForEach-Object { , ($_.Split(',') | ForEach-Object { [double]$_ }) }
    $metres = 0.0
    for ($i = 1; $i -lt $xyz.Count; $i++) {
        $metres += [Math]::Sqrt([Math]::Pow($xyz[$i][0] - $xyz[$i - 1][0], 2) + [Math]::Pow($xyz[$i][1] - $xyz[$i - 1][1], 2))
    }
    return @{ Text = $text; Points = $xyz; Metres = $metres }
}

$summary = @()
$table = @()
foreach ($route in $Routes.Split([char[]]', ', [StringSplitOptions]::RemoveEmptyEntries)) {
    if ($route -eq 'spin') {
        # Grove Street, standing (two points 1 m apart), 40 s of turning.
        $seconds = 40
        $limit = $seconds
        $routeArgs = "-SaFlythrough=$seconds `"-SaFlyRoute=2495,-1660,16.5;2495,-1659,16.5`" -SaFlySpin=360"
    } elseif ($route -eq 'look') {
        # Bug 293: standing at the bug's place (CJ 2118.2,-1753.3, the camera 8 m behind looking
        # east), from 10 s on every 3 s a look 90 degrees to the right for 0.3 s and back, 40 s.
        $seconds = 40
        $limit = $seconds
        $routeArgs = "-SaFlythrough=$seconds `"-SaFlyRoute=2110.1,-1753.3,14.4;2111.1,-1753.3,14.4`" -SaFlyLook=90,0.3,3,10 -SaNoScripts"
    } elseif ($route -eq 'hill') {
        # A far view (bug 188 stage B, the far proxies): 160 m up over the Vinewood hills, turning
        # slowly (45 degrees a second) over Los Santos and the hills behind, 40 s.
        $seconds = 40
        $limit = $seconds
        $routeArgs = "-SaFlythrough=$seconds `"-SaFlyRoute=1300,-760,160;1300,-759,160`" -SaFlySpin=45"
    } elseif ($route -like 'drive-*') {
        $road = $route.Substring(6)
        $r = RoutePoints $road 0
        $speed = if ($Speed -gt 0) { $Speed } elseif ($road -eq 'freeway') { 40.0 } else { 25.0 }
        $a = $r.Points[0]; $b = $r.Points[1]
        $heading = [Math]::Atan2(-($b[0] - $a[0]), $b[1] - $a[1]) * 180.0 / [Math]::PI
        # The driver slows for bends and may be reset; the run ends 2 s after the route does, or
        # at this limit (loading included).
        $seconds = [int][Math]::Ceiling($r.Metres / ($speed * 0.6)) + 60
        $limit = $seconds
        $at = [string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0:F1},{1:F1},{2:F1}', $a[0], $a[1], $heading)
        $routeArgs = "-SaNoScripts -SaPed -SaVehicle=$Car -SaVehicleAt=$at -SaPedAt=$at -SaDrive " +
            "`"-SaDriveRoute=$($r.Text)`" -SaDriveSpeed=$speed -SaBootstrapSmokeSeconds=$seconds"
    } else {
        $r = RoutePoints $route 3
        $speed = if ($Speed -gt 0) { $Speed } elseif ($route -eq 'freeway') { 45.0 } else { 25.0 }
        $seconds = [int][Math]::Ceiling($r.Metres / $speed)
        $limit = $seconds
        $routeArgs = "-SaFlythrough=$seconds `"-SaFlyRoute=$($r.Text)`" -SaFlyAsCar"
    }
    foreach ($mode in $Modes.Split([char[]]', ', [StringSplitOptions]::RemoveEmptyEntries)) {
        $name = "route-$route-$mode$suffix"
        $log = Join-Path $out "$name.log"
        Remove-Item "$out\$name.*" -Force -ErrorAction SilentlyContinue
        $modeArgs = if ($mode -eq 'exe') { '-SaStreamExe -SaStreamExeOrder' } elseif ($mode -eq 'fadeexe') { '-SaLodFadeExe' } else { '' }
        $arguments = "/Game/Maps/WorldStream -d3d11 -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ForceRes -ResX=$ResX -ResY=$ResY " +
            "-nosound -unattended `"-SaContentRoot=$Content`" " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "$routeArgs -SaPerf=$name -SaPerfWarmup=$Warmup -SaLodSwapMeter $modeArgs -csvCaptureFrames=10000000 -csvGpuStats $weakArgs " +
            "`"-abslog=$log`" $Extra"
        Write-Output "$name ($seconds s)"
        . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
        # -Retry N: a run beside which another game ran is repeated up to N times.
        for ($attempt = 0; ; $attempt++) {
        # Other game processes (the user playing, other sessions' runs) share the CPU and GPU: the
        # run waits up to -WaitQuiet seconds for them to end, and records any that ran beside it in
        # <name>.others.txt (the table marks such runs; their frame times are not comparable).
        $waited = 0
        while ((OtherGames).Count -gt 0 -and $waited -lt $WaitQuiet) { Start-Sleep 10; $waited += 10 }
        $others = @{}
        foreach ($p in OtherGames) { $others[$p.ProcessId] = $p }
        $started = Get-Date
        $process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if ($affinity) { try { $process.ProcessorAffinity = $affinity } catch { Write-Output "  could not set the affinity: $_" } }
        $deadline = (Get-Date).AddSeconds($limit + 300)
        while (-not $process.WaitForExit(5000) -and (Get-Date) -lt $deadline) {
            foreach ($p in OtherGames) { if ($p.ProcessId -ne $process.Id) { $others[$p.ProcessId] = $p } }
        }
        if (-not $process.HasExited) {
            Stop-Process -Id $process.Id -Force -Confirm:$false
            Write-Output "  did not exit within $($limit + 300) s; stopped"
        }
        $others.Remove($process.Id)
        $otherText = @($others.Values | ForEach-Object {
            $kind = if ($_.CommandLine -match 'RenderOffscreen') { 'off screen' } else { 'ON SCREEN (the user playing?)' }
            "$($_.ProcessId) $kind $($_.ExecutablePath)" })
        $otherText | Set-Content (Join-Path $out "$name.others.txt")
        if ($otherText.Count -gt 0) { Write-Output "  other game processes during the run: $($otherText -join '; ')" }
        if ($otherText.Count -eq 0 -or $attempt -ge $Retry) { break }
        Write-Output "  retry $($attempt + 1) of $Retry"
        Get-ChildItem $csvDir -Filter '*.csv' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started } |
            Remove-Item -Force -ErrorAction SilentlyContinue
        }
        $lines = if (Test-Path $log) {
            Get-Content $log | Select-String 'Pop-in:|LOD swaps:|World pops:|Perf |Streaming: memory|LogSaStreaming: Display: Streaming:|Drive route' |
                ForEach-Object { $_.Line }
        } else { @("no log $log") }
        $lines | ForEach-Object { Write-Output "  $_" }
        $summary += "[$name]"
        $summary += $lines
        $csv = Get-ChildItem $csvDir -Filter '*.csv' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started } |
            Sort-Object LastWriteTime | Select-Object -Last 1
        if ($csv) {
            $capture = Join-Path $out "$name.csv"
            Move-Item $csv.FullName $capture -Force
            $report = python (Join-Path $PSScriptRoot 'streaming_route_report.py') $capture --warmup $Warmup --json (Join-Path $out "$name.report.json")
            $report | Set-Content (Join-Path $out "$name.report.txt")
            $report | ForEach-Object { Write-Output "  $_" }
            $summary += $report
            $table += $name
        } else {
            Write-Output "  no CSV profile written under $csvDir"
            $summary += 'no CSV profile'
        }
    }
}
RestoreUserSettings
$summary | Set-Content (Join-Path $out "summary$suffix.txt")
# One table of the reports (tools/streaming_route_table.py).
[Console]::OutputEncoding = [Text.Encoding]::UTF8
python (Join-Path $PSScriptRoot 'streaming_route_table.py') $out @table | Tee-Object (Join-Path $out "table$suffix.md")
Write-Output "summary: $(Join-Path $out "summary$suffix.txt")"
