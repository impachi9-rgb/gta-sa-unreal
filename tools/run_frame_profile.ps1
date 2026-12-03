# Frame time profile of the packaged game (docs/notes/frame-time.ru.md): one run off screen
# (-RenderOffscreen, no window, Normal priority, no sound) along a fixed path with
# Unreal's CSV profiler on from the first frame, then tools/frame_profile_report.py on the
# capture: frame time percentiles and, for every slow frame, the thread that bound it and the
# stat columns (engine and the SaUnreal category) that took the time.
#
#   tools\run_frame_profile.ps1 -Name before                 the default path (fly), 2560x1440
#   tools\run_frame_profile.ps1 -Name after -Compare before  the same, with a before/after table
#   tools\run_frame_profile.ps1 -Path trace -Trace build\traces\SaTrace-....txt -From 4700 -To 9000
#   tools\run_frame_profile.ps1 -Path play -Seconds 120      Play.cmd's start (scripts, intro)
#   -Clock 13:22 sets the game clock (default 12:00); -Extra adds game options.
#   -Rhi d3d12 runs on D3D12 (PSO cache and precaching, docs/notes/frame-hitches.ru.md); default d3d11.
#   -Insights also records an Unreal Insights trace (cpu, gpu, frame; stat scopes as named events)
#          and exports per-thread timer statistics (game, render, RHI, GPU) from -InsightsFrom s
#          of the trace with UnrealInsights.exe -NoUI; tools/insights_report.py ranks them by
#          exclusive time. Named events add overhead: compare -Insights runs only to each other.
#
# Paths:
#   fly    -SaFlythrough: the spectator flies the default -SaFlyRoute (Grove Street, Los Santos,
#          Flint County, San Fierro, Bone County, Las Venturas) in -Seconds, with population and
#          traffic; the same every run, the most streaming per second.
#   trace  -SaTraceInput: CJ walks or drives a recorded step trace (rows -From..-To), with
#          population and traffic and without scripts; ends when the rows run out.
#   play   Play.cmd's options (scripts, the intro, CJ and a Greenwood) for -Seconds; nobody
#          touches the controls.
#
# -Game picks the executable: by default build\package-trace\Windows\SaUnreal.exe of this
# checkout, a folder that links the main checkout's build\package-play Engine and Content and
# holds a game binary of its own; -UseBuild first copies this checkout's Binaries\Win64
# SaUnreal.exe (tools\build-game.ps1) there. Without that folder the main package is run.
# Off-screen frame times differ from a fullscreen window: compare runs of this tool only.
# -ForceRes: without it the engine shrinks a window larger than the desktop's work area (2560x1440
# on a 2560x1440 desktop with a taskbar came out far smaller), and the GPU side is not the user's.
param(
    [string]$Name = 'profile',
    [ValidateSet('fly', 'trace', 'play')][string]$Path = 'fly',
    [int]$Seconds = 240,
    [string]$Trace = '',
    [int]$From = 0,
    [int]$To = -1,
    [int]$ResX = 2560,
    [int]$ResY = 1440,
    [double]$Warmup = 20,
    [double]$Threshold = 0,
    [string]$Compare = '',
    [string]$Extra = '',
    [string]$Clock = '12:00',
    [ValidateSet('d3d11', 'd3d12')][string]$Rhi = 'd3d11',
    [string]$Game = '',
    [switch]$UseBuild,
    [switch]$Insights,
    [double]$InsightsFrom = 45,
    [string]$UnrealInsights = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealInsights.exe',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
$local = Join-Path $root 'build\package-trace\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
if ($UseBuild) {
    $built = Join-Path $root 'Binaries\Win64\SaUnreal.exe'
    if (-not (Test-Path $built) -or -not (Test-Path (Split-Path $local))) { Write-Output "no $built or no $(Split-Path $local)"; exit 2 }
    Copy-Item $built $local -Force
    Copy-Item ([IO.Path]::ChangeExtension($built, '.pdb')) ([IO.Path]::ChangeExtension($local, '.pdb')) -Force -ErrorAction SilentlyContinue
}
if (-not $Game) {
    $Game = if (Test-Path $local) { $local } else { (Join-Path (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT) 'build\package-play\Windows\SaUnreal.exe') }
}
if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
$out = Join-Path $root "build\frame-profile\$Name"
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path $out 'game.log'
Remove-Item (Join-Path $out '*') -Force -ErrorAction SilentlyContinue

# The packaged project's Saved folder: beside Content for the inner executable, under
# SaUnreal\ for the outer launcher.
$gameDir = Split-Path $Game
$saved = if ((Split-Path -Leaf $gameDir) -eq 'Win64') { Join-Path (Split-Path (Split-Path $gameDir)) 'Saved' } else { Join-Path $gameDir 'SaUnreal\Saved' }
$csvDir = Join-Path $saved 'Profiling\CSV'
$started = Get-Date

$common = "/Game/Maps/WorldStream -$Rhi -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ResX=$ResX -ResY=$ResY -ForceRes " +
    "-nosound -unattended `"-SaContentRoot=$Content`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-csvCaptureFrames=10000000 -csvGpuStats `"-abslog=$log`""
switch ($Path) {
    'fly' { $pathArgs = "-SaFlythrough=$Seconds -SaPerf=$Name -SaPerfWarmup=$Warmup"; $limit = $Seconds + 300 }
    'trace' {
        if (-not $Trace) { Write-Output '-Path trace needs -Trace <file>'; exit 2 }
        $Trace = (Resolve-Path $Trace).Path
        $range = "-SaTraceFrom=$From" + $(if ($To -ge 0) { " -SaTraceTo=$To" } else { '' })
        $pathArgs = "-SaNoScripts -SaPed `"-SaTraceInput=$Trace`" `"-SaTrace=$out\port-trace.txt`" $range -SaTraceStart=300 " +
            "-SaPerf=$Name -SaPerfWarmup=$Warmup -SaBootstrapSmokeSeconds=7200"
        $limit = 7200
    }
    'play' { $pathArgs = "-SaMouseUniform -SaPed -SaVehicle=greenwoo -SaPerf=$Name -SaPerfWarmup=$Warmup -SaBootstrapSmokeSeconds=$Seconds"; $limit = $Seconds + 300 }
}
$utrace = Join-Path $out 'trace.utrace'
if ($Insights) { $pathArgs += " -trace=cpu,gpu,frame,bookmark -statnamedevents `"-tracefile=$utrace`"" }
$arguments = "$common $pathArgs $Extra"
Write-Output "game: $Game"
Write-Output "path: $Path, ${ResX}x$ResY off screen"
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
if (-not $process.WaitForExit($limit * 1000)) {
    Stop-Process -Id $process.Id -Force -Confirm:$false
    Write-Output "the game did not exit within $limit s; stopped"
}
Write-Output "exit code $($process.ExitCode); log $log"
$csv = Get-ChildItem $csvDir -Filter '*.csv' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started } |
    Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $csv) { Write-Output "no CSV profile written under $csvDir"; exit 1 }
$capture = Join-Path $out 'profile.csv'
Move-Item $csv.FullName $capture -Force
if (Test-Path $log) { Get-Content $log | Select-String 'Perf |Streaming: memory|Costs per drawn' | ForEach-Object { $_.Line } }
$report = @("$PSScriptRoot\frame_profile_report.py", $capture, '--warmup', $Warmup, '--threshold', $Threshold, '--json', (Join-Path $out 'report.json'))
if ($Compare) {
    # The run before is re-read with this run's threshold, so the slow-frame counts compare.
    $before = if (Test-Path $Compare) { $Compare } else { Join-Path $root "build\frame-profile\$Compare\profile.csv" }
    $report += @('--compare', $before)
}
python @report | Tee-Object (Join-Path $out 'report.txt')
if ($Insights -and (Test-Path $utrace)) {
    # UnrealInsights 5.8 runs export commands without UI only from a response file (-ExecOnAnalysisCompleteCmd="@=<file>")
    # and only with output paths without spaces: the exports go to a folder under TEMP, then here. ExportTimerStatistics
    # sums over the threads it is given; its thread filter still lets some timers of other threads through.
    $stage = Join-Path ([IO.Path]::GetTempPath()) "sa-insights-$Name"
    New-Item -ItemType Directory -Force $stage | Out-Null
    $groups = [ordered]@{ game = 'GameThread'; render = 'RenderThread*'; rhi = 'RHIThread'; gpu = 'GPU*' }
    $commands = foreach ($group in $groups.Keys) {
        "TimingInsights.ExportTimerStatistics $stage\timers-$group.csv -threads=$($groups[$group]) -startTime=$InsightsFrom"
    }
    Set-Content -Encoding ascii (Join-Path $stage 'commands.txt') $commands
    $insightsArgs = "-OpenTraceFile=`"$utrace`" -ABSLOG=`"$out\insights.log`" -AutoQuit -NoUI -nullrhi -unattended " +
        "-ExecOnAnalysisCompleteCmd=`"@=$stage\commands.txt`" -log"
    Start-Process -FilePath $UnrealInsights -ArgumentList $insightsArgs -WindowStyle Hidden -Wait
    Get-ChildItem $stage -Filter 'timers-*.csv' | Move-Item -Destination $out -Force
    Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue
    python "$PSScriptRoot\insights_report.py" $out | Tee-Object (Join-Path $out 'insights.txt')
}
