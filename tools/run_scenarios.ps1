# Runs the packaged game through the scenarios of tools/scenarios.json, off screen and at
# Normal priority, and reports each as passed or failed.
# A scenario fails when the game exits with an error, stops before its time, writes a fatal
# error, a crash or an ensure to its log, misses an 'expect' pattern or matches a 'forbid' one.
# Logs and a summary go to build\scenarios\; the previous run's summary is kept beside the new
# one so that a change in the number of errors or warnings is visible. Every game gets its own
# user files and save folder under build\scenarios\run\<name>\ (-SaUserFiles=), seeded with the
# player's sa_unreal.set, so that runs neither collide nor change the player's files.
#
#   tools\run_scenarios.ps1                 every scenario, one at a time (the full, serial run)
#   tools\run_scenarios.ps1 -Parallel 8     several at once: 'perf' scenarios alone first, then
#                                           up to -Gpu (4) games that need the GPU ('visual', and
#                                           'logic' without 'nogpu') beside up to 8 'nogpu' ones
#                                           started with -nullrhi
#   tools\run_scenarios.ps1 -Smoke          the smoke set ("smoke": true), in parallel
#   tools\run_scenarios.ps1 -Changed        the smoke set and what covers the files changed since
#                                           -Base (main) (tools/select_scenarios.py), in parallel
#   tools\run_scenarios.ps1 -Sequence       compatible scenarios share one launch of the game
#                                           (-SaScenarioSequence=, tools\scenario_sequence.ps1):
#                                           each game of a parallel run, or each launch of a serial
#                                           one, runs a sequence of up to -SequenceSize (12) of the
#                                           same kind, nogpu flag, engine options and content
#                                           roots; 'perf', 'sequence: false', 'after' and refused
#                                           ones run alone, the rest of a crashed sequence runs
#                                           again. -NoSequence: every scenario alone.
#   tools\run_scenarios.ps1 -Only fight     the scenarios whose name matches the regex (a plain
#                                           name matches as a substring; 'a|b' or a,b picks both)
#   tools\run_scenarios.ps1 -Kind visual    only that kind (perf, visual, logic)
#   tools\run_scenarios.ps1 -Seconds 20     a shorter time for every scenario
#   tools\run_scenarios.ps1 -Package build\package-test   another package, such as a branch's
#                                           exe beside hard links to the main package's files
#                                           (a bare name means build\<name>, tools\link-package.ps1)
#   tools\run_scenarios.ps1 -Extra "-SaSimHz=30"   extra arguments after each scenario's own
#                                           (comparing a scenario at another step rate)
#   tools\run_scenarios.ps1 -NullRhi        every selected logic scenario with -nullrhi, whatever
#                                           its 'nogpu' says (to find which pass without the GPU)
#   tools\run_scenarios.ps1 -Summary <file> the summary there instead of <logs>\summary.txt
#   tools\run_scenarios.ps1 -Logs build\scenarios\nightly   logs and run folders there
#   tools\run_scenarios.ps1 -Deadline 10:30 no game starts after that time (nor does a wait for the
#                                           GPU lock or the user's game go past it): the summary
#                                           lists what ran and names the scenarios left out
#   tools\run_scenarios.ps1 -DryRun         selects and plans, prints the launches and their
#                                           nominal minutes and the state of the GPU lock, and
#                                           starts no game (no lock is taken, no file written)
#
# The summary is rewritten after every scenario with an "in progress" header, so a run that is
# killed (a scheduled task's time limit, a reboot) still leaves what it finished.
#
# GPU lock (tools\gpu_lock.ps1): a serial run and the perf phase hold it exclusively; the parallel
# phase holds it shared, so another parallel run may overlap it but measurements and serial runs
# wait. Both wait for a game the user started, and the parallel phase pauses its starts while one
# runs. The full run is slow; docs/notes/testing-flow.ru.md says which run is for what.
param(
    [string]$Only = '',
    [string]$Kind = '',
    [int]$Seconds = 0,
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional),
    [string]$Package = 'build\package-play',
    [string]$Extra = '',
    [int]$Parallel = -1,
    [int]$Gpu = 4,
    [switch]$Smoke,
    [switch]$Changed,
    [string]$Base = 'main',
    [switch]$NullRhi,
    [string]$Summary = '',
    [string]$Logs = 'build\scenarios',
    [switch]$Sequence,
    [switch]$NoSequence,
    [int]$SequenceSize = 12,
    [Nullable[datetime]]$Deadline = $null,
    [switch]$DryRun
)
# The gta_sa.exe whose tables the port reads (sounds, animation groups, menus): the converted
# content need not sit inside the game folder (docs/visual-checks.md).
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
# Whether scenarios share launches without -Sequence or -NoSequence (measured:
# docs/notes/testing-flow.ru.md).
$sequenceDefault = $false
$root = Split-Path -Parent $PSScriptRoot
$packageRoot = if ([System.IO.Path]::IsPathRooted($Package)) { $Package }
    elseif (Test-Path (Join-Path $root $Package)) { Join-Path $root $Package }
    else { Join-Path $root "build\$Package" }
$game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
if (-not (Test-Path $game)) { Write-Output "no package at $game"; exit 2 }
# -Smoke and -Changed are the quick checks: in parallel unless -Parallel says otherwise.
if ($Parallel -lt 0) { $Parallel = if ($Smoke -or $Changed) { 8 } else { 0 } }
$out = if ([System.IO.Path]::IsPathRooted($Logs)) { $Logs } else { Join-Path $root $Logs }
$runDir = Join-Path $out 'run'
New-Item -ItemType Directory -Force $out, $runDir | Out-Null
$config = Get-Content (Join-Path $PSScriptRoot 'scenarios.json') -Raw | ConvertFrom-Json
if (-not $Summary) { $Summary = Join-Path $out 'summary.txt' }
if (-not $DryRun -and (Test-Path $Summary)) { Copy-Item $Summary ([IO.Path]::ChangeExtension($Summary, $null).TrimEnd('.') + '-previous.txt') -Force }
$playerSettings = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'SA-Unreal User Files\sa_unreal.set'

# Which scenarios.
# A comma list (-Only a,b, as other scripts take) means either name: a regex has no use for commas here.
if ($Only) { $Only = (@($Only -split ',') | ForEach-Object { $_.Trim() } | Where-Object { $_ }) -join '|' }
$picked = $null
if ($Changed) {
    $picked = @(python (Join-Path $PSScriptRoot 'select_scenarios.py') --base $Base)
    if ($LASTEXITCODE -ne 0) { Write-Output 'select_scenarios.py failed'; exit 2 }
}
$scenarios = @(foreach ($scenario in $config.scenarios) {
    if ($Only -and $scenario.name -notmatch $Only) { continue }
    if ($Smoke -and -not $scenario.smoke) { continue }
    if ($null -ne $picked -and $picked -notcontains $scenario.name) { continue }
    $kindOf = if ($scenario.kind) { $scenario.kind } else { 'logic' }
    if ($Kind -and $kindOf -ne $Kind) { continue }
    $scenario | Add-Member -NotePropertyName runKind -NotePropertyValue $kindOf -Force
    $time = if ($Seconds -gt 0) { $Seconds } else { [int]$scenario.seconds }
    $scenario | Add-Member -NotePropertyName runSeconds -NotePropertyValue $time -Force
    $noGpu = ($Parallel -gt 0 -or $NullRhi) -and $kindOf -eq 'logic' -and ($NullRhi -or $scenario.nogpu)
    $scenario | Add-Member -NotePropertyName runNoGpu -NotePropertyValue ([bool]$noGpu) -Force
    $scenario
})
if (-not $scenarios) { Write-Output 'no scenario selected'; exit 0 }

$SaGpuLockDefer = $true
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')
. (Join-Path $PSScriptRoot 'scenario_sequence.ps1')

# The arguments of a scenario's game without -SaBootstrapSmokeSeconds= and -abslog=: a single
# launch adds them; in a sequence this is the scenario's line of the sequence file, and the game
# adds -SaBootstrapSmokeSeconds= itself.
function Get-RunLine($scenario, [string]$userFiles) {
    # {root} in a scenario's arguments is the repository (forward slashes).
    $scenarioArgs = $scenario.args.Replace('{root}', $root.Replace('\', '/'))
    $rhi = if ($scenario.runNoGpu) { ' -nullrhi' } else { '' }
    "$($config.common)$rhi $scenarioArgs $Extra `"-SaContentRoot=$Content`" $gameDirArg " +
        "`"-SaUserFiles=$userFiles`" " +
        "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`""
}

# A run folder with its own user files and saves, seeded with the player's settings: one per
# single launch, one per sequence (the game reads the folder once per process).
function New-RunFolder([string]$name) {
    $own = Join-Path $runDir $name
    Remove-Item $own -Recurse -Force -ErrorAction SilentlyContinue
    $userFiles = Join-Path $own 'user'
    New-Item -ItemType Directory -Force $userFiles | Out-Null
    if (Test-Path $playerSettings) { Copy-Item $playerSettings $userFiles }
    $userFiles
}

# A job is one launch of the game: one scenario, or a sequence of compatible ones.
$script:sequenceCount = 0
function New-RunJob($items) {
    $items = @($items)
    [pscustomobject]@{ Scenarios = $items; NoGpu = [bool]$items[0].runNoGpu
        Seconds = ($items | Measure-Object -Property runSeconds -Sum).Sum
        Names = @($items | ForEach-Object { $_.name }) }
}

function Start-RunJob($job) {
    if ($job.Scenarios.Count -eq 1) {
        $scenario = $job.Scenarios[0]
        $number = 0
        $log = Join-Path $out "$($scenario.name).log"
        Remove-Item $log -Force -ErrorAction SilentlyContinue
        $userFiles = New-RunFolder $scenario.name
        $arguments = "$(Get-RunLine $scenario $userFiles) -SaBootstrapSmokeSeconds=$($scenario.runSeconds) `"-abslog=$log`""
        # Loading the map takes a while before the scenario's own clock starts.
        $limit = $scenario.runSeconds + 240
    } else {
        $number = ++$script:sequenceCount
        $userFiles = New-RunFolder "sequence-$number"
        $file = Join-Path $runDir "sequence-$number\sequence.txt"
        $log = Join-Path $out "sequence-$number.log"
        Remove-Item $log -Force -ErrorAction SilentlyContinue
        $lines = @('# name<TAB>seconds<TAB>arguments, written by tools/run_scenarios.ps1')
        foreach ($scenario in $job.Scenarios) {
            Remove-Item (Join-Path $out "$($scenario.name).log") -Force -ErrorAction SilentlyContinue
            $lines += "$($scenario.name)`t$($scenario.runSeconds)`t$(Get-RunLine $scenario $userFiles)"
        }
        $lines | Set-Content $file -Encoding utf8
        # The process's own line: the engine's options, the content and the user files (the same
        # for every scenario of the sequence), the sequence and the log.
        $rhi = if ($job.NoGpu) { ' -nullrhi' } else { '' }
        $arguments = "$($config.common)$rhi $Extra `"-SaContentRoot=$Content`" $gameDirArg `"-SaUserFiles=$userFiles`" " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "`"-SaScenarioSequence=$file`" `"-abslog=$log`""
        # Each scenario's own time and the reopening of the level, the engine's start and exit.
        $limit = $job.Seconds + 60 * $job.Scenarios.Count + 240
        Write-Host "sequence ${number}: $($job.Names -join ', ')"
    }
    $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $null = $process.Handle   # keeps the exit code readable after the process ends
    try { $process.PriorityClass = 'Normal' } catch {}
    [pscustomobject]@{ Job = $job; Number = $number; Log = $log; Process = $process
        Started = Get-Date; Deadline = (Get-Date).AddSeconds($limit) }
}

function Stop-GameTree([int]$id) {
    # The packaged SaUnreal.exe starts the inner game; stop both, and nothing else.
    foreach ($child in @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$id" -ErrorAction SilentlyContinue)) {
        Stop-GameTree $child.ProcessId
    }
    Stop-Process -Id $id -Force -Confirm:$false -ErrorAction SilentlyContinue
}

# Checks one scenario's log against the end of its game (in time, exit code), fatal lines and its
# expect and forbid patterns, counts errors and warnings, and adds the summary line.
function Test-ScenarioRun($scenario, [string]$log, [bool]$finished, [int]$exitCode, [string[]]$extraReasons,
        [double]$wall, [string]$tag) {
    $text = if (Test-Path $log) { Get-Content $log } else { @() }
    $reasons = @($extraReasons | Where-Object { $_ })
    if (-not $finished) { $reasons += 'did not exit' }
    elseif ($exitCode -ne 0) { $reasons += "exit code $exitCode" }
    if (-not $text) { $reasons += 'no log' }
    $fatal = @($text | Select-String -Pattern 'Fatal error|Unhandled Exception|EXCEPTION_ACCESS_VIOLATION|Ensure condition failed|Assertion failed')
    if ($fatal) {
        # A crash after the game shut its engine down is still a crash, but its checks ran: say so.
        $atExit = $text | Select-String -Pattern 'LogExit: Game engine shut down' -Quiet
        $reasons += "$(if ($atExit) { 'fatal at exit' } else { 'fatal' }): $($fatal[0].Line.Trim())"
    } elseif ($finished -and $exitCode -ne 0 -and ($text | Select-String -Pattern 'LogExit: Game engine shut down' -Quiet)) {
        $reasons += 'after the engine shut down'
    }
    foreach ($pattern in @($scenario.expect)) { if ($pattern -and -not ($text | Select-String -Pattern $pattern -Quiet)) { $reasons += "missing /$pattern/" } }
    foreach ($pattern in @($scenario.forbid)) { if ($pattern -and ($text | Select-String -Pattern $pattern -Quiet)) { $reasons += "found /$pattern/" } }
    $errors = @($text | Select-String -Pattern ': Error: ').Count
    $warnings = @($text | Select-String -Pattern ': Warning: ').Count
    $state = if ($reasons) { 'FAILED' } else { 'passed' }
    $mode = if ($scenario.runNoGpu) { 'nogpu' } else { $scenario.runKind }
    $line = "{0,-7} {1,-16} {2,4} s  errors {3,3}  warnings {4,4}  {5,-6} {6,4:0} s wall {7,-6}  {8}" -f $state, $scenario.name,
        $scenario.runSeconds, $errors, $warnings, $mode, $wall, $tag, ($reasons -join '; ')
    Write-Host $line
    $results.Add([pscustomobject]@{ Line = $line; Failed = [bool]$reasons; Name = $scenario.name })
    $done[$scenario.name] = $true
}

# Ends a job: checks its scenarios and outputs the jobs still to run: the scenarios a sequence
# refused run alone; the ones it did not reach (the process crashed or hung) run again as a new
# sequence, or alone when the sequence ran none of its scenarios.
function Complete-RunJob($run, [bool]$finished) {
    $job = $run.Job
    if (-not $finished) { Stop-GameTree $run.Process.Id }
    $exitCode = if ($finished) { $run.Process.ExitCode } else { 0 }
    $wall = ((Get-Date) - $run.Started).TotalSeconds
    if ($job.Scenarios.Count -eq 1) {
        Test-ScenarioRun $job.Scenarios[0] $run.Log $finished $exitCode @() $wall ''
        return
    }
    $split = Split-SequenceLog $run.Log $job.Names $out
    $ran = @($split.Begun | Where-Object { -not $split.Refused[$_] })
    $stoppedIn = $ran | Where-Object { -not $split.Ended[$_] } | Select-Object -First 1
    Write-Host ("sequence {0}: {1} scenarios, {2} run, {3} refused, {4:0} s{5}" -f $run.Number, $job.Scenarios.Count,
        $ran.Count, $split.Refused.Count, $wall,
        $(if ($stoppedIn) { ", stopped in $stoppedIn" } elseif (-not $finished) { ', did not exit' } else { '' }))
    # The end of the process (its exit code, a hang) belongs to the scenario it stopped in, or to
    # the last one that ended; the others ended and the next one began.
    $owner = if ($stoppedIn) { $stoppedIn } else { $split.Last }
    $rest = @()
    foreach ($scenario in $job.Scenarios) {
        $name = $scenario.name
        if ($split.Refused[$name]) { Write-Host "alone   ${name}: refused by the sequence"; New-RunJob $scenario; continue }
        if ($ran -notcontains $name) { $rest += $scenario; continue }
        $reasons = if ($name -eq $stoppedIn) { @('the sequence stopped in it') } else { @() }
        $ownsExit = $name -eq $owner
        $time = if ($split.Wall.ContainsKey($name)) { $split.Wall[$name] } else { $wall }
        Test-ScenarioRun $scenario (Join-Path $out "$name.log") ($finished -or -not $ownsExit) `
            $(if ($ownsExit) { $exitCode } else { 0 }) $reasons $time "seq $($run.Number)"
    }
    if ($rest -and $ran.Count -eq 0) {
        Write-Host "sequence $($run.Number) ran none of its scenarios: they run alone"
        foreach ($scenario in $rest) { New-RunJob $scenario }
    } elseif ($rest) {
        Write-Host "sequence $($run.Number): $($rest.Count) scenarios it did not reach run again"
        New-RunJob $rest
    }
}

# The jobs. Perf scenarios measure timing and always run alone. A scenario also runs alone with
# 'sequence: false', with 'after' or when another selected one waits for it (they share a save
# slot and an order), and every scenario does without sequences. The others go into sequences of
# scenarios of the same kind, nogpu flag, engine options and content roots, packed per pool of
# games, about two sequences a game (tools\scenario_sequence.ps1, New-ScenarioSequences).
$useSequences = if ($NoSequence) { $false } elseif ($Sequence) { $true } else { $sequenceDefault }
$waitedFor = @($scenarios | Where-Object { $_.after } | ForEach-Object { $_.after })
$perf = @($scenarios | Where-Object { $_.runKind -eq 'perf' })
$jobs = [Collections.Generic.List[object]]::new()
$shared = @()
foreach ($scenario in @($scenarios | Where-Object { $_.runKind -ne 'perf' })) {
    if ($useSequences -and $scenario.sequence -ne $false -and -not $scenario.after -and $waitedFor -notcontains $scenario.name) {
        $shared += $scenario
    } else { $jobs.Add((New-RunJob $scenario)) }
}
if ($shared) {
    $groupOf = { param($s) "$($s.runKind)|$($s.runNoGpu)|$(Get-ScenarioProcessKey $s.args.Replace('{root}', $root.Replace('\', '/')))" }
    $pools = if ($Parallel -gt 0) { @(@{ NoGpu = $true; Slots = $Parallel }, @{ NoGpu = $false; Slots = $Gpu }) }
        else { @(@{ NoGpu = $false; Slots = 1 }) }
    foreach ($pool in $pools) {
        $members = @($shared | Where-Object { $Parallel -le 0 -or $_.runNoGpu -eq $pool.NoGpu })
        if (-not $members) { continue }
        # Two sequences a game in parallel: the queue then evens out the games' ends (one sequence a
        # game left a fifth one of the four drawing games running alone at the end).
        $pieces = if ($Parallel -gt 0) { 2 * $pool.Slots } else { 1 }
        foreach ($packed in @(New-ScenarioSequences $members $pieces $SequenceSize $groupOf)) {
            $jobs.Add((New-RunJob $packed.Items))
        }
    }
}

$results = [Collections.Generic.List[object]]::new()
$done = @{}
$began = Get-Date
$global:SaGpuLockWaited = 0
$global:SaGpuLockTimedOut = $false
if ($Deadline) { $global:SaGpuLockDeadline = $Deadline }
$script:stopReason = ''

if ($DryRun) {
    # What a run would do, without starting a game or taking the lock.
    $launches = @($perf | ForEach-Object { New-RunJob $_ }) + @($jobs)
    $nominal = ($launches | Measure-Object -Property Seconds -Sum).Sum / 60
    Write-Output ("dry run: {0} scenarios in {1} launches, {2:0} min of scenario time ({3}), package {4} of {5}" -f
        $scenarios.Count, $launches.Count, $nominal, $(if ($Parallel -gt 0) { "parallel $Parallel" } else { 'serial' }),
        $game, (Get-Item $game).LastWriteTime.ToString('yyyy-MM-dd HH:mm'))
    $common = (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
    $lockPath = if ($env:SA_GPU_LOCK_FILE) { $env:SA_GPU_LOCK_FILE } else { Join-Path $common 'sa-gpu-run.lock' }
    $lockFree = try { [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None').Close(); $true } catch { $false }
    Write-Output ("dry run: GPU lock {0}; user games running: {1}; free RAM {2:0.0} GB (needs {3})" -f
        $(if ($lockFree) { 'free' } else { 'held by another run' }), @(Get-SaUserGames).Count, (Get-SaFreeMemoryGB), $global:SaMinFreeRamGB)
    if ($Deadline) { Write-Output "dry run: deadline $($Deadline.ToString('yyyy-MM-dd HH:mm'))" }
    Write-Output "dry run: summary would go to $Summary, logs to $out"
    foreach ($job in $launches) { Write-Output ("  {0,5} s  {1}" -f $job.Seconds, ($job.Names -join ', ')) }
    exit 0
}

# The summary: rewritten after every scenario while the run goes on (its header says so and how
# far it got), so that a run killed from outside leaves what it finished; the last write is the
# final one. A run stopped by -Deadline names the scenarios it did not start.
function Write-ScenarioSummary([bool]$final) {
    $failedSoFar = @($results | Where-Object { $_.Failed }).Count
    $waited = $global:SaGpuLockWaited / 60
    $minutes = ((Get-Date) - $began).TotalMinutes - $waited
    $state = if ($final) { '' } else { ("IN PROGRESS ({0} of {1} done; if this line stays, the run was killed)  " -f $results.Count, $scenarios.Count) }
    $header = "{0}{1}  package {2}  {3} scenarios, {4} failed, {5:0.0} min (+{6:0.0} min waiting), {7}{8}" -f $state,
        (Get-Date -Format 'yyyy-MM-dd HH:mm'), (Get-Item $game).LastWriteTime.ToString('yyyy-MM-dd HH:mm'), $results.Count,
        $failedSoFar, $minutes, $waited,
        $(if ($Parallel -gt 0) { "parallel $Parallel nogpu + $Gpu gpu" } else { 'serial' }),
        $(if ($useSequences) { ", $script:sequenceCount sequences" } else { '' })
    $lines = @($header)
    if ($script:stopReason) {
        $left = @($scenarios | Where-Object { -not $done[$_.name] } | ForEach-Object { $_.name })
        $lines += "STOPPED: $script:stopReason; $($left.Count) scenarios not run: $($left -join ', ')"
    }
    # The summary lists the scenarios in the order of scenarios.json, whatever order they ran in.
    $lines += @($results | Sort-Object { $order[$_.Name] } | ForEach-Object { $_.Line })
    $lines | Set-Content $Summary -Encoding utf8
    return $header
}
$order = @{}; $i = 0; foreach ($scenario in $config.scenarios) { $order[$scenario.name] = $i++ }

# True when no further game may start: the deadline passed (or a wait for the lock or the user's
# game gave up at it). Sets the reason the summary gives.
function Test-RunDeadline {
    if ($script:stopReason) { return $true }
    if ($global:SaGpuLockTimedOut) { $script:stopReason = "the deadline $($Deadline.ToString('HH:mm')) passed while waiting for the GPU lock, the user's game or free RAM"; return $true }
    if ($Deadline -and (Get-Date) -gt $Deadline) { $script:stopReason = "the deadline $($Deadline.ToString('HH:mm')) passed"; return $true }
    return $false
}

if ($Parallel -le 0) {
    # Serial: the reference run, one game at a time on an otherwise idle GPU, perf first.
    Write-ScenarioSummary $false | Out-Null
    Enter-SaGpuLock Exclusive
    $queue = [Collections.Generic.Queue[object]]::new()
    foreach ($scenario in $perf) { $queue.Enqueue((New-RunJob $scenario)) }
    foreach ($job in $jobs) { $queue.Enqueue($job) }
    while ($queue.Count) {
        if (Test-RunDeadline) { break }
        Wait-SaUserGame
        if (Test-RunDeadline) { break }
        $run = Start-RunJob $queue.Dequeue()
        $finished = $run.Process.WaitForExit([int][Math]::Max(0, ($run.Deadline - (Get-Date)).TotalMilliseconds))
        foreach ($again in @(Complete-RunJob $run $finished)) { $queue.Enqueue($again) }
        Write-ScenarioSummary $false | Out-Null
    }
} else {
    # Perf scenarios measure timing: alone, before the rest, with the lock held exclusively.
    if ($perf) {
        Enter-SaGpuLock Exclusive
        foreach ($scenario in $perf) {
            if (Test-RunDeadline) { break }
            $run = Start-RunJob (New-RunJob $scenario)
            $finished = $run.Process.WaitForExit([int][Math]::Max(0, ($run.Deadline - (Get-Date)).TotalMilliseconds))
            Complete-RunJob $run $finished | Out-Null
            Write-ScenarioSummary $false | Out-Null
        }
    }
    # The rest together, longest first so that the short ones fill in at the end. A scenario
    # with 'after' waits for that one (frontend-load reads the slot frontend-newgame saves).
    $queue = [Collections.Generic.List[object]]::new()
    $jobs | Sort-Object { -$_.Seconds } | ForEach-Object { $queue.Add($_) }
    if ($queue.Count) { Enter-SaGpuLock Shared }
    $selected = @($scenarios | ForEach-Object { $_.name })
    $running = [Collections.Generic.List[object]]::new()
    while ($queue.Count -or $running.Count) {
        foreach ($run in @($running)) {
            $exited = $run.Process.HasExited
            if ($exited -or (Get-Date) -gt $run.Deadline) {
                $running.Remove($run) | Out-Null
                # What a sequence left goes first: the run waits for it anyway.
                foreach ($again in @(Complete-RunJob $run $exited)) { $queue.Insert(0, $again) }
                Write-ScenarioSummary $false | Out-Null
            }
        }
        # Past the deadline nothing new starts; the games already running finish.
        if ($queue.Count -and (Test-RunDeadline)) { $queue.Clear() }
        $gpuBusy = @($running | Where-Object { -not $_.Job.NoGpu }).Count
        $cpuBusy = @($running | Where-Object { $_.Job.NoGpu }).Count
        $next = $null
        foreach ($job in $queue) {
            $after = $job.Scenarios[0].after
            if ($after -and $selected -contains $after -and -not $done[$after]) { continue }
            if ($job.NoGpu) { if ($cpuBusy -lt $Parallel) { $next = $job; break } }
            elseif ($gpuBusy -lt $Gpu) { $next = $job; break }
        }
        # Memory: a game takes about 2 GB while loading the world and grows after it; other
        # sessions' runs overlap, so keep $SaMinFreeRamGB (gpu_lock.ps1, 6 GB) free machine-wide.
        if ($next -and (Get-SaFreeMemoryGB) -gt $global:SaMinFreeRamGB) {
            Wait-SaUserGame
            if (Test-RunDeadline) { $queue.Clear(); continue }   # the wait gave up: the user still plays
            $queue.Remove($next) | Out-Null
            $running.Add((Start-RunJob $next))
            Start-Sleep -Seconds 2   # staggered starts: the map loads read the same files
        } else {
            Start-Sleep -Milliseconds 500
        }
    }
}
Exit-SaGpuLock
# The caller may run more scripts in this process (the nightly run): leave it no deadline.
$global:SaGpuLockDeadline = $null

$failed = @($results | Where-Object { $_.Failed }).Count
# The header gives the time the run took without the time it waited for the lock or the user's game.
$header = Write-ScenarioSummary $true
Write-Output $header
if ($script:stopReason) { Write-Output "STOPPED: $script:stopReason" }
Write-Output "summary: $Summary"
# A run cut short by the deadline counts its scenarios not run as failures in the exit code.
if ($script:stopReason) { $failed += @($scenarios | Where-Object { -not $done[$_.name] }).Count }
exit $failed
