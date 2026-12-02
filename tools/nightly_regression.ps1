# The nightly full scenario run (registered for 04:00 by tools\register_nightly.ps1): every scenario
# of tools/scenarios.json, one at a time (tools\run_scenarios.ps1 without -Parallel, the reference
# run), on the main checkout's build\package-play, at Normal priority and off screen. The GPU lock
# makes it wait for a game the user is playing, before the run and before every scenario.
#
# Result: build\scenarios\nightly-<yyyy-MM-dd>.txt (the summary, plus the main checkout's commit and
# the time it took); the logs go to build\scenarios\nightly\. Nothing is merged, pushed or rebuilt:
# it checks the package as it is.
#
# Then the frame benchmark set (tools\perf_routes.ps1 -Routes bench, ~12 min) on the same package
# into build\perf-routes\nightly-<yyyy-MM-dd>, compared with the latest earlier nightly-* folder by
# tools\perf_routes_report.py --regression: the table and "p99 regressions: ..." (a route's p99 up
# by more than 10 % and 0.25 ms) go to the end of the summary (docs/notes/frame-benchmarks.ru.md).
# Only a nightly that rendered the same way is compared: the "rendering" block of the runs' JSON
# (RHI, feature level, renderer, AA method, screen percentage; FSaFrameRecorder) must match tonight's.
# A change of any of them (the switch to deferred SM6 of ADR 0159, another default anti-aliasing)
# makes that night a new baseline, and the summary says so instead of reporting false regressions.
#
# It always finishes and leaves its summary. The run has a budget (-Hours, 10 by default, counted
# from its start): no scenario starts after the budget less the time kept for the benchmarks, and no
# wait for the GPU lock or the user's game goes past it; the summary then says "STOPPED: ..." and
# names the scenarios not run. The scenario summary is rewritten after every scenario, so even a
# run killed from outside leaves what it finished (its header then still says "IN PROGRESS").
# Each phase is logged with its time to build\scenarios\nightly-<yyyy-MM-dd>.log, with the
# runner's own lines. A second nightly run while one is going exits at once (a lock file in the
# common git directory, sa-nightly.lock) and says so in that log.
#
#   tools\nightly_regression.ps1                 as the scheduled task runs it
#   tools\nightly_regression.ps1 -Only fight     a trial on part of the set (no benchmarks)
#   tools\nightly_regression.ps1 -NoPerf         scenarios only
#   tools\nightly_regression.ps1 -DryRun         every step but the games: paths, package, the plan
#                                                and its nominal time, the locks; writes only
#                                                build\scenarios\nightly-<date>-dryrun.log
param(
    [string]$Package = 'build\package-play',
    [string]$Only = '',
    [switch]$NoPerf,
    [double]$Hours = 10,
    [int]$PerfMinutes = 30,
    [switch]$DryRun
)
(Get-Process -Id $PID).PriorityClass = 'Normal'
# The main checkout (the scheduled task may start this from any worktree's copy).
$common = (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common
$out = Join-Path $repo 'build\scenarios'
New-Item -ItemType Directory -Force $out | Out-Null
$began = Get-Date
$date = $began.ToString('yyyy-MM-dd')
$summary = Join-Path $out "nightly-$date.txt"
$phaseLog = Join-Path $out $(if ($DryRun) { "nightly-$date-dryrun.log" } else { "nightly-$date.log" })
# The tools are this copy's (the task starts the main checkout's); the package and the results are
# the main checkout's.
$runner = Join-Path $PSScriptRoot 'run_scenarios.ps1'
$runPerf = -not $NoPerf -and -not $Only
$deadline = $began.AddHours($Hours)
$scenarioDeadline = if ($runPerf) { $deadline.AddMinutes(-$PerfMinutes) } else { $deadline }

function Write-Phase([string]$text) {
    $line = "{0}  {1}" -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $text
    Add-Content $phaseLog $line -Encoding utf8
    Write-Output $line
}

# Overlapping runs: the task's own policy ignores a second start, but a run started by hand (or a
# task registered twice) is kept out by this lock, held until the process exits.
$lockPath = Join-Path $common 'sa-nightly.lock'
try { $nightlyLock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None') }
catch {
    Write-Phase "another nightly run holds $lockPath; this one exits"
    exit 3
}

$commit = (git -C $repo log -1 --format='%h %s').Trim()
Write-Phase ("nightly run{0} begins: pid $PID, main checkout at $commit; budget $Hours h (scenarios until {1:HH:mm}, everything until {2:HH:mm})" -f
    $(if ($DryRun) { ' (dry run)' } else { '' }), $scenarioDeadline, $deadline)
$game = Join-Path $repo "$Package\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe"
if (Test-Path $game) { Write-Phase ("package {0}, game built {1:yyyy-MM-dd HH:mm}" -f (Join-Path $repo $Package), (Get-Item $game).LastWriteTime) }
else { Write-Phase "no game at $game" }

# Runs a script in this process and copies everything it writes (output and Write-Host) into the
# phase log with the time; returns its exit code.
# What a benchmark folder rendered with: the "rendering" block of its first report, "" for a folder
# from before FSaFrameRecorder wrote one (the forward era).
function Get-RenderingKey([string]$folder) {
    $json = Get-ChildItem $folder -Filter '*.json' -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $json) { return '' }
    $r = (Get-Content $json.FullName -Raw | ConvertFrom-Json).rendering
    if (-not $r) { return '' }
    return '{0} {1} {2} aa {3} at {4} %' -f $r.rhi, $r.feature_level, $r.renderer, $r.anti_aliasing_method, $r.screen_percentage
}

function Invoke-Logged([string]$what, [scriptblock]$body) {
    $global:LASTEXITCODE = 0
    & $body *>&1 | ForEach-Object { Write-Phase "  $what| $_" } | Out-Null
    return $global:LASTEXITCODE
}

# Phase 1: the scenarios.
$arguments = @{ Package = (Join-Path $repo $Package); Summary = $summary; Logs = (Join-Path $out 'nightly')
    Deadline = $scenarioDeadline }
if ($Only) { $arguments.Only = $Only }
if ($DryRun) { $arguments.DryRun = $true }
$phaseBegan = Get-Date
Write-Phase 'scenarios: start (serial, waits for the GPU lock and the user''s game)'
$failed = Invoke-Logged 'scenarios' { & $runner @arguments }
Write-Phase ("scenarios: end, exit {0}, {1:0} min" -f $failed, ((Get-Date) - $phaseBegan).TotalMinutes)
if ($DryRun) {
    if ($runPerf) {
        $perfRoot = Join-Path $repo 'build\perf-routes'
        $previous = Get-ChildItem $perfRoot -Directory -Filter 'nightly-*' -ErrorAction SilentlyContinue |
            Where-Object { Get-ChildItem $_.FullName -Filter '*.csv' } | Sort-Object Name | Select-Object -Last 1
        Write-Phase ("benchmarks: would run tools\perf_routes.ps1 -Routes bench on $game into $perfRoot\nightly-$date, against the latest earlier nightly rendered the same way (the latest of all: {0}, {1})" -f
            $(if ($previous) { $previous.Name; Get-RenderingKey $previous.FullName } else { 'nothing earlier'; '' }))
    }
    Write-Phase 'dry run: end; no game started, no summary written'
    exit 0
}
$note = @("main checkout at $commit", ("nightly run started {0}, took {1:0} min, exit {2}; phases in {3}" -f $began.ToString('HH:mm'),
    ((Get-Date) - $began).TotalMinutes, $failed, (Split-Path -Leaf $phaseLog)))
if (Test-Path $summary) { Add-Content $summary $note -Encoding utf8 }
else { Set-Content $summary ($note + 'no summary written by tools\run_scenarios.ps1: see the phase log') -Encoding utf8 }

# Phase 2: the frame benchmarks, only if the budget still has room for them.
if ($runPerf) {
    $perfRoot = Join-Path $repo 'build\perf-routes'
    $label = "nightly-$date"
    $earlier = @(Get-ChildItem $perfRoot -Directory -Filter 'nightly-*' -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -ne $label -and (Get-ChildItem $_.FullName -Filter '*.csv') } | Sort-Object Name -Descending)
    $left = ($deadline - (Get-Date)).TotalMinutes
    if ($left -lt 15) {
        Write-Phase ("benchmarks: skipped, {0:0} min of the budget left" -f $left)
        Add-Content $summary @('', ("frame benchmarks: not run, {0:0} min of the {1} h budget left" -f $left, $Hours)) -Encoding utf8
    } else {
        # The lock is taken here with the deadline, so that a game the user plays past it skips the
        # benchmarks instead of keeping the run alive; perf_routes.ps1 then finds the lock held.
        $SaGpuLockDefer = $true
        . (Join-Path $PSScriptRoot 'gpu_lock.ps1')
        $global:SaGpuLockTimedOut = $false
        $global:SaGpuLockDeadline = $deadline
        Write-Phase 'benchmarks: waiting for the GPU lock'
        Enter-SaGpuLock Exclusive
        if (-not $global:SaGpuLockTimedOut) { Wait-SaUserGame }
        $global:SaGpuLockDeadline = $null
        if ($global:SaGpuLockTimedOut) {
            Exit-SaGpuLock
            Write-Phase 'benchmarks: skipped, the deadline passed while waiting for the GPU lock or the user''s game'
            Add-Content $summary @('', 'frame benchmarks: not run, the deadline passed while waiting for the GPU or the user''s game') -Encoding utf8
        } else {
            $phaseBegan = Get-Date
            Write-Phase 'benchmarks: start (perf_routes bench)'
            $perfRun = Invoke-Logged 'perf' { & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label $label -Routes bench }
            Exit-SaGpuLock
            Write-Phase ("benchmarks: end, exit {0}, {1:0} min" -f $perfRun, ((Get-Date) - $phaseBegan).TotalMinutes)
            # The latest earlier nightly that rendered as tonight's did; none: tonight is a new baseline.
            $tonight = Get-RenderingKey (Join-Path $perfRoot $label)
            $previous = $earlier | Where-Object { $tonight -and (Get-RenderingKey $_.FullName) -eq $tonight } | Select-Object -First 1
            $against = if ($previous) { $previous.Name } elseif ($earlier.Count) {
                "nothing earlier rendered as tonight ($tonight; the latest, $($earlier[0].Name), rendered $(Get-RenderingKey $earlier[0].FullName)): a new baseline"
            } else { 'nothing earlier' }
            Write-Phase "benchmarks: against $against"
            # @(...) around the pipeline: with no earlier run one folder is left, and a bare string
            # splatted below would pass python its characters one by one.
            $folders = @(@($previous.FullName, (Join-Path $perfRoot $label)) | Where-Object { $_ })
            $report = & python (Join-Path $PSScriptRoot 'perf_routes_report.py') @folders --regression
            $perfExit = $LASTEXITCODE
            Write-Phase "benchmarks: report exit $perfExit"
            Add-Content $summary (@('', ("frame benchmarks (perf_routes bench, {0:0} min) against {1}:" -f ((Get-Date) - $phaseBegan).TotalMinutes,
                $against)) + $report) -Encoding utf8
            if ($perfExit -eq 2 -and $failed -eq 0) { $failed = 2 }
        }
    }
}
Write-Phase ("nightly run ends: exit {0}, {1:0} min" -f $failed, ((Get-Date) - $began).TotalMinutes)
$nightlyLock.Close()
exit $failed
