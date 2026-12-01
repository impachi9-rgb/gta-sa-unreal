# Proves the reset between the scenarios of a sequence (docs/notes/scenario-sequence.ru.md): runs
# scenarios of tools/scenarios.json one after another in one launch, each of them twice by default
# (a scenario that changes state followed by itself, which must not see that state: a lamp post
# it broke, a wanted level, money, an interior), and checks every run's part of the log against
# the scenario's expect and forbid patterns. With -Alone it also runs each scenario alone and
# compares the two: the same checks must pass, and the lines matching -Compare must appear the
# same number of times.
#
#   tools\prove_scenario_sequence.ps1                                  the default leak set, twice each
#   tools\prove_scenario_sequence.ps1 -Names gun-fire,drive -Times 1 -Alone
#
# Logs go to build\scenarios\prove\. Exit code: the number of failed checks.
param(
    [string[]]$Names = @('lamp-post-break', 'cheat-wanted', 'cheat-hesoyam-money'),
    [int]$Times = 2,
    [switch]$Alone,
    [string]$Compare = 'SaScenario: never',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$Package = 'build\package-play'
)
$root = Split-Path -Parent $PSScriptRoot
$packageRoot = if ([System.IO.Path]::IsPathRooted($Package)) { $Package }
    elseif (Test-Path (Join-Path $root $Package)) { Join-Path $root $Package }
    else { Join-Path $root "build\$Package" }
$game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
if (-not (Test-Path $game)) { Write-Output "no package at $game"; exit 2 }
$out = Join-Path $root 'build\scenarios\prove'
New-Item -ItemType Directory -Force $out | Out-Null
$config = Get-Content (Join-Path $PSScriptRoot 'scenarios.json') -Raw | ConvertFrom-Json
. (Join-Path $PSScriptRoot 'scenario_sequence.ps1')

# The runs: each scenario $Times times, its repeats named <name>~2, <name>~3.
$runs = @()
foreach ($name in $Names) {
    $scenario = $config.scenarios | Where-Object { $_.name -eq $name }
    if (-not $scenario) { Write-Output "no scenario $name"; exit 2 }
    for ($i = 1; $i -le $Times; $i++) {
        $copy = $scenario | Select-Object *
        if ($i -gt 1) { $copy.name = "$name~$i" }
        $runs += $copy
    }
}

function Test-Log([string]$log, $scenario) {
    $text = if (Test-Path $log) { @(Get-Content $log) } else { @() }
    $reasons = @()
    if (-not $text) { $reasons += 'no log' }
    $fatal = @($text | Select-String -Pattern 'Fatal error|Unhandled Exception|EXCEPTION_ACCESS_VIOLATION|Ensure condition failed|Assertion failed')
    if ($fatal) { $reasons += "fatal: $($fatal[0].Line.Trim())" }
    foreach ($pattern in @($scenario.expect)) { if ($pattern -and -not ($text | Select-String -Pattern $pattern -Quiet)) { $reasons += "missing /$pattern/" } }
    foreach ($pattern in @($scenario.forbid)) { if ($pattern -and ($text | Select-String -Pattern $pattern -Quiet)) { $reasons += "found /$pattern/" } }
    @{ Reasons = $reasons; Compared = @($text | Select-String -Pattern $Compare).Count }
}

$failed = 0
$results = Invoke-ScenarioSequences $config $runs $game $root $out $Content '' 0 $runs.Count
foreach ($run in $runs) {
    $result = $results[$run.name]
    $check = Test-Log (Join-Path $out "$($run.name).log") $run
    $reasons = @($check.Reasons)
    if (-not $result) { $reasons += 'not run in the sequence' }
    elseif ($result.Reasons) { $reasons += $result.Reasons }
    if ($result -and $result.ExitCode -ne 0) { $reasons += "exit code $($result.ExitCode)" }
    $state = if ($reasons) { $failed++; 'FAILED' } else { 'passed' }
    Write-Output ("{0,-7} sequence {1,-26} compared {2,4}  {3}" -f $state, $run.name, $check.Compared, ($reasons -join '; '))
    $run | Add-Member -NotePropertyName Compared -NotePropertyValue $check.Compared -Force
}
if ($Alone) {
    foreach ($name in $Names) {
        $scenario = $config.scenarios | Where-Object { $_.name -eq $name }
        $log = Join-Path $out "$name.alone.log"
        Remove-Item $log -Force -ErrorAction SilentlyContinue
        $arguments = "$(Get-ScenarioLine $config $scenario $root '' $Content) -SaBootstrapSmokeSeconds=$($scenario.seconds) `"-abslog=$log`""
        . (Join-Path $PSScriptRoot 'gpu_lock.ps1')
        $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if (-not $process.WaitForExit(([int]$scenario.seconds + 240) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
        $check = Test-Log $log $scenario
        $reasons = @($check.Reasons)
        $inSequence = $runs | Where-Object { $_.name -eq $name }
        if ($check.Compared -ne $inSequence.Compared) { $reasons += "compared lines: $($check.Compared) alone, $($inSequence.Compared) in the sequence" }
        $state = if ($reasons) { $failed++; 'FAILED' } else { 'passed' }
        Write-Output ("{0,-7} alone    {1,-26} compared {2,4}  {3}" -f $state, $name, $check.Compared, ($reasons -join '; '))
    }
}
exit $failed
