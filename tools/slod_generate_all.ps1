# Generates the LOD chain's SLOD cells for the whole map (tools/ue_world_slod.py, docs/notes/world-slod.ru.md)
# in a loop of editor runs, resumable: each run builds at most -CellsPerRun cells
# (-SaSlodMaxCells; the editor's memory grows with every model loaded) and skips the cells already
# built (-SaSlodResume=1), so a crash, a reboot or a stop loses at most the cell being built.
# Run it again to continue. It stops when the log says "World SLOD: all cells done", when the
# content's drive has less than -MinFreeGB free, or after -MaxFailures runs in a row without a new cell.
#
#   tools\slod_generate_all.ps1 [-Region map] [-Project <folder with SaUnreal.uproject and Content\>] [-Extra <options>]
#
# -Extra passes options to the script, e.g. '-SaSlodRebuildLandmarks=1' builds again the cells built
# before the landmark meshes that hold a landmark (a rebuilt cell counts as progress).
#
# Content/ is shared by every session: only the coordinator (or a session it asked) runs this.
# Logs: <Project>\build\slod-generate\run-<n>.log; build\slod-generate\progress.txt has one line per run.
# No window, Normal priority, no renderer (the bake runs on the CPU).
param(
    [string]$Region = 'map',
    [string]$Levels = '1,2',
    [string]$Project = '',
    [int]$CellsPerRun = 12,
    [double]$MinFreeGB = 5,
    [int]$MaxFailures = 3,
    [string]$Extra = '',
    # Log prefix, for several runs at once on disjoint regions (-Region with edges on 1000 m lines,
    # e.g. -1000,-2999,999,2999: the cell lists are shared under a lock, tools/ue_world_slod.py).
    [string]$Tag = 'run'
)
(Get-Process -Id $PID).PriorityClass = 'Normal'
$editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
if (-not $Project) {
    # The main checkout: the parent of the common git directory (a worktree has no Content\).
    $common = (& git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
    $Project = Split-Path -Parent $common
}
if (-not (Test-Path (Join-Path $Project 'Content'))) { Write-Output "no Content\ in $Project"; exit 2 }
$uproject = Join-Path $Project 'SaUnreal.uproject'
$script = (Join-Path $PSScriptRoot 'ue_world_slod.py') -replace '\\', '/'
$logs = Join-Path $Project 'build\slod-generate'
New-Item -ItemType Directory -Force $logs | Out-Null
$registry = Join-Path $Project 'Content\World\Slod\SlodRegistry.txt'
$empty = Join-Path $Project 'Content\World\Slod\SlodEmpty.txt'
$failed = Join-Path $Project 'Content\World\Slod\SlodFailed.txt'
function Get-SlodCellCount {
    # Cells done: built, empty, or failed (listed with the error; -SaSlodRetryFailed=1 retries them).
    $count = 0
    foreach ($file in $registry, $empty, $failed) {
        if (Test-Path $file) { $count += @(Get-Content $file | Where-Object { $_ -and -not $_.StartsWith('#') }).Count }
    }
    $count
}
$started = Get-Date
$failures = 0
$run = 0
while ($true) {
    $free = (Get-PSDrive ((Resolve-Path $Project).Drive.Name)).Free / 1GB
    if ($free -lt $MinFreeGB) { Write-Output ("stopped: {0:N1} GB free" -f $free); break }
    $run++
    $before = Get-SlodCellCount
    $log = Join-Path $logs "$Tag-$run.log"
    $arguments = "`"$uproject`" -run=pythonscript `"-script=$script -SaSlodRegion=$Region -SaSlodLevels=$Levels " +
        "-SaSlodResume=1 -SaSlodMaxCells=$CellsPerRun -SaSlodMinFreeGB=$MinFreeGB $Extra`" -unattended -nosplash -nullrhi `"-abslog=$log`""
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    $process.WaitForExit()
    $after = Get-SlodCellCount
    $text = if (Test-Path $log) { Get-Content -Raw $log } else { '' }
    $line = "{0:u} run {1}: exit {2}, cells {3} -> {4}, {5:N0} min so far" -f (Get-Date), $run, $process.ExitCode, $before, $after, ((Get-Date) - $started).TotalMinutes
    Add-Content (Join-Path $logs "progress-$Tag.txt") $line
    Write-Output $line
    if ($text -match 'World SLOD: all cells done') { Write-Output 'all cells done'; break }
    if ($text -match 'World SLOD: stopped \(less than') { Write-Output 'stopped: disk'; break }
    $rebuilt = ([regex]::Matches($text, 'World SLOD: level \d+ cell -?\d+,-?\d+: \{')).Count
    if ($after -gt $before -or $rebuilt -gt 0) { $failures = 0 } else {
        $failures++
        if ($failures -ge $MaxFailures) { Write-Output "stopped: $failures runs without a new cell (see $log)"; break }
    }
}
