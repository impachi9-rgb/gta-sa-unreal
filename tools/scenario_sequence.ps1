# Scenario sequences (docs/notes/scenario-sequence.ru.md): several scenarios in one launch of the
# game (-SaScenarioSequence=), the launch's log split at its "SaScenario: begin/end <name>" lines
# into build\scenarios\<name>.log, so that each scenario is checked as if it had run alone.
#
# Dot-sourced by run_scenarios.ps1 (Split-SequenceLog, Get-ScenarioProcessKey,
# New-ScenarioSequences: its workers start sequences) and by prove_scenario_sequence.ps1
# (Invoke-ScenarioSequences: one sequence after another). Invoke-ScenarioSequences returns a
# hashtable: scenario name -> @{ Finished; ExitCode; Reasons; Batch }; a scenario missing from it
# (refused by the game, or not reached because the process stopped earlier) is the caller's to
# run alone.

# The arguments a single launch of a scenario has, without -SaBootstrapSmokeSeconds= and -abslog=
# (run_scenarios.ps1 builds the same line).
function Get-ScenarioLine($config, $scenario, [string]$root, [string]$extra, [string]$content) {
    $scenarioArgs = $scenario.args.Replace('{root}', $root.Replace('\', '/'))
    "$($config.common) $scenarioArgs $extra `"-SaContentRoot=$content`" " +
        "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`""
}

# Splits a sequence's log: the lines before the first scenario (engine start) head every part; the
# lines after a scenario's end (the level reopening, or the engine's exit after the last one) belong
# to that scenario, so that a crash between two scenarios fails the one that ran before it.
# Returns the names begun, the ones ended, the refused ones, the last one that ended (it owns the
# exit) and each scenario's wall time from its end marker.
function Split-SequenceLog([string]$log, [string[]]$names, [string]$out) {
    $text = if (Test-Path $log) { @(Get-Content $log) } else { @() }
    $parts = [ordered]@{}
    $ended = @{}
    $refused = @{}
    $wall = @{}
    $current = $null
    $head = New-Object System.Collections.Generic.List[string]
    $last = $null
    foreach ($line in $text) {
        if ($line -match 'SaScenario: begin (\S+)') {
            $current = $Matches[1]
            $parts[$current] = New-Object System.Collections.Generic.List[string]
        }
        if ($current) { $parts[$current].Add($line) } else { $head.Add($line) }
        if ($line -match 'SaScenario: end (\S+) \((.*)\)') {
            $ended[$Matches[1]] = $true
            if ($Matches[2] -eq 'refused') { $refused[$Matches[1]] = $true; $current = $last }
            else {
                $last = $Matches[1]
                if ($Matches[2] -match '([\d.]+) s of wall time') { $wall[$last] = [double]$Matches[1] }
            }
        }
    }
    foreach ($name in $parts.Keys) {
        if ($refused[$name]) { continue }
        @($head) + @($parts[$name]) | Set-Content (Join-Path $out "$name.log") -Encoding utf8
    }
    @{ Begun = @($parts.Keys); Ended = $ended; Refused = $refused; Last = $last; Wall = $wall }
}

# What a scenario's process must share with the others of its sequence: the engine's options (every
# argument that is not -Sa...) and the roots the process caches content from. The game refuses a
# scenario whose line differs from the process's in these (SaScenarioSequence.cpp).
function Get-ScenarioProcessKey([string]$arguments) {
    $tokens = foreach ($match in [regex]::Matches($arguments, '"[^"]*"|\S+')) { $match.Value.Replace('"', '') }
    $key = @($tokens | Where-Object { $_ -notmatch '^-Sa' -or $_ -match '^-Sa(ContentRoot|GameDir|HdRoot)=|^-SaNoHd$' })
    ($key | Sort-Object) -join ' '
}

# Packs scenarios into about $pieces sequences: the scenarios of one group (the same process key)
# go into as many sequences as the group's share of the pool's time asks for, and at least as many
# as $size scenarios a sequence allow; longest first into the shortest sequence, so that the
# sequences of a group take about the same time. Outputs one @{ Items } per sequence.
function New-ScenarioSequences($scenarios, [int]$pieces, [int]$size, [scriptblock]$groupOf) {
    $groups = [ordered]@{}
    foreach ($scenario in $scenarios) {
        $key = & $groupOf $scenario
        if (-not $groups.Contains($key)) { $groups[$key] = New-Object System.Collections.Generic.List[object] }
        $groups[$key].Add($scenario)
    }
    $pool = ($scenarios | Measure-Object -Property runSeconds -Sum).Sum
    foreach ($key in $groups.Keys) {
        $group = $groups[$key]
        $time = ($group | Measure-Object -Property runSeconds -Sum).Sum
        $count = [Math]::Max([Math]::Ceiling($pieces * $time / [Math]::Max($pool, 1)), [Math]::Ceiling($group.Count / $size))
        $count = [Math]::Min([Math]::Max($count, 1), $group.Count)
        $bins = @(for ($i = 0; $i -lt $count; $i++) { [pscustomobject]@{ Time = 0; Items = New-Object System.Collections.Generic.List[object] } })
        foreach ($scenario in ($group | Sort-Object { -$_.runSeconds })) {
            $bin = $bins | Where-Object { $_.Items.Count -lt $size } | Sort-Object Time | Select-Object -First 1
            $bin.Items.Add($scenario)
            $bin.Time += $scenario.runSeconds
        }
        foreach ($bin in $bins) { if ($bin.Items.Count) { [pscustomobject]@{ Items = $bin.Items.ToArray() } } }
    }
}

function Invoke-ScenarioSequences($config, $scenarios, [string]$game, [string]$root, [string]$out,
        [string]$content, [string]$extra, [int]$seconds, [int]$size) {
    $results = @{}
    $alone = @($scenarios | Where-Object { $_.sequence -eq $false })
    foreach ($scenario in $alone) { Write-Host "alone   $($scenario.name): $($scenario.sequenceWhy)" }
    $shared = @($scenarios | Where-Object { $_.sequence -ne $false })
    $batch = 0
    for ($first = 0; $first -lt $shared.Count; $first += $size) {
        $group = @($shared[$first..([Math]::Min($first + $size, $shared.Count) - 1)])
        $batch++
        $file = Join-Path $out "sequence-$batch.txt"
        $log = Join-Path $out "sequence-$batch.log"
        $total = 0
        $lines = @('# name<TAB>seconds<TAB>arguments, written by tools/run_scenarios.ps1 -Sequence')
        foreach ($scenario in $group) {
            $time = if ($seconds -gt 0) { $seconds } else { [int]$scenario.seconds }
            $total += $time + 60   # each scenario's own time and the reopening of the level
            $lines += "$($scenario.name)`t$time`t$(Get-ScenarioLine $config $scenario $root $extra $content)"
        }
        $lines | Set-Content $file -Encoding utf8
        Remove-Item $log -Force -ErrorAction SilentlyContinue
        # The process's own line: the engine's options (the same for every scenario, from 'common'),
        # the content, the sequence and the log.
        $arguments = "$($config.common) $extra `"-SaContentRoot=$content`" " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "`"-SaScenarioSequence=$file`" `"-abslog=$log`""
        . (Join-Path $PSScriptRoot 'gpu_lock.ps1') | Out-Host   # one game on the GPU at a time
        $started = Get-Date
        $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        $finished = $process.WaitForExit(($total + 240) * 1000)
        if (-not $finished) { Stop-Process -Id $process.Id -Force -Confirm:$false; Get-Process SaUnreal* -ErrorAction SilentlyContinue | Stop-Process -Force -Confirm:$false }
        $split = Split-SequenceLog $log @($group | ForEach-Object { $_.name }) $out
        $wall = [int]((Get-Date) - $started).TotalSeconds
        Write-Host ("sequence {0}: {1} scenarios, {2} run, {3} refused, {4} s" -f $batch, $group.Count,
            @($split.Begun | Where-Object { -not $split.Refused[$_] }).Count, $split.Refused.Count, $wall)
        foreach ($name in $split.Begun) {
            if ($split.Refused[$name]) { continue }   # run alone by the caller
            $reasons = @()
            $done = $split.Ended[$name]
            if (-not $done) { $reasons += 'the sequence stopped in it' }
            # The exit code and the exit itself belong to the scenario that ran last.
            $exitCode = if ($name -eq $split.Last -or -not $done) { if ($finished) { $process.ExitCode } else { 0 } } else { 0 }
            $results[$name] = @{ Finished = ($finished -or $done); ExitCode = $exitCode; Reasons = $reasons; Batch = $batch }
        }
    }
    $results
}
