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
#
#   tools\nightly_regression.ps1                 as the scheduled task runs it
#   tools\nightly_regression.ps1 -Only fight     a trial on part of the set (no benchmarks)
#   tools\nightly_regression.ps1 -NoPerf         scenarios only
param(
    [string]$Package = 'build\package-play',
    [string]$Only = '',
    [switch]$NoPerf
)
(Get-Process -Id $PID).PriorityClass = 'Normal'
# The main checkout (the scheduled task may start this from any worktree's copy).
$common = (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common
$out = Join-Path $repo 'build\scenarios'
New-Item -ItemType Directory -Force $out | Out-Null
$date = Get-Date -Format 'yyyy-MM-dd'
$summary = Join-Path $out "nightly-$date.txt"
$runner = Join-Path $repo 'tools\run_scenarios.ps1'
$commit = (git -C $repo log -1 --format='%h %s').Trim()
$began = Get-Date
$arguments = @{ Package = (Join-Path $repo $Package); Summary = $summary; Logs = (Join-Path $out 'nightly') }
if ($Only) { $arguments.Only = $Only }
& $runner @arguments | Out-Null
$failed = $LASTEXITCODE
$note = @("main checkout at $commit", ("nightly run started {0}, took {1:0} min, exit {2}" -f $began.ToString('HH:mm'),
    ((Get-Date) - $began).TotalMinutes, $failed))
if (Test-Path $summary) { Add-Content $summary $note -Encoding utf8 } else { Set-Content $summary ($note + 'no summary written') -Encoding utf8 }

if (-not $NoPerf -and -not $Only) {
    $perfRoot = Join-Path $repo 'build\perf-routes'
    $label = "nightly-$date"
    $game = Join-Path $repo "$Package\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe"
    $previous = Get-ChildItem $perfRoot -Directory -Filter 'nightly-*' -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -ne $label -and (Get-ChildItem $_.FullName -Filter '*.csv') } | Sort-Object Name | Select-Object -Last 1
    $began = Get-Date
    & (Join-Path $repo 'tools\perf_routes.ps1') -Game $game -Label $label -Routes bench | Out-Null
    $folders = @($previous.FullName, (Join-Path $perfRoot $label)) | Where-Object { $_ }
    $report = & python (Join-Path $repo 'tools\perf_routes_report.py') @folders --regression
    $perfExit = $LASTEXITCODE
    Add-Content $summary (@('', ("frame benchmarks (perf_routes bench, {0:0} min) against {1}:" -f ((Get-Date) - $began).TotalMinutes,
        $(if ($previous) { $previous.Name } else { 'nothing earlier' }))) + $report) -Encoding utf8
    if ($perfExit -eq 2 -and $failed -eq 0) { $failed = 2 }
}
exit $failed
