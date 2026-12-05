# Runs the Nanite probe levels (tools/ue_nanite_probe.py) off screen and measures them
# (docs/notes/world-slod.ru.md, step 2): each level in the editor's -game session of a build slot
# with Nanite enabled for the run only (-ini override of r.Nanite.ProjectEnabled; the project keeps
# it off, ADR 0085), D3D12, 1920x1080. tools/nanite_probe_run.py steps through the level's
# SaProbeView_<name> cameras and records each with the CSV profiler; tools/nanite_probe_report.py
# prints frame, game, render and GPU time, draw calls and primitives per level and view.
#
#   tools\nanite_probe.ps1 -Project <build slot with the editor and a Content junction> -Out <folder>
#       [-Warmup 240] [-Frames 300]
#
# Runs at Normal priority with -RenderOffscreen under the GPU lock, never a visible window.
param(
    [Parameter(Mandatory)][string]$Project,
    [Parameter(Mandatory)][string]$Out,
    [int]$Warmup = 240,
    [int]$Frames = 300,
    [string]$Res = '1920x1080'
)
$resX, $resY = $Res -split 'x'
$root = Split-Path -Parent $PSScriptRoot
$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$csvDir = Join-Path $Project 'Saved\Profiling\CSV'
# -ExecCmds splits 'py <file>' at spaces: the runner runs from a copy in a folder without them.
$runnerDir = Join-Path ([System.IO.Path]::GetTempPath()) 'sa-nanite-probe'
New-Item -ItemType Directory -Force $runnerDir | Out-Null
Copy-Item (Join-Path $PSScriptRoot 'nanite_probe_run.py') $runnerDir -Force
$runner = (Join-Path $runnerDir 'nanite_probe_run.py') -replace '\', '/'
if ($runner -match ' ') { Write-Output "the temporary folder $runnerDir has a space; set TEMP to one without"; exit 2 }
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
foreach ($level in @('Off', 'On')) {
    Wait-SaUserGame
    $label = "nanite-$($level.ToLower())"
    $log = Join-Path $outDir "$label.log"
    $arguments = "`"$(Join-Path $Project 'SaUnreal.uproject')`" /Game/Maps/NaniteProbe_$level -game -d3d12 -RenderOffscreen -windowed " +
        "-ResX=$resX -ResY=$resY -ForceRes -nosound -unattended -csvGpuStats " +
        "`"-ini:Engine:[/Script/Engine.RendererSettings]:r.Nanite.ProjectEnabled=True`" " +
        "-SaProbeWarmup=$Warmup -SaProbeFrames=$Frames -SaProbeLabel=$label `"-ExecCmds=py $runner`" `"-abslog=$log`""
    $before = @(if (Test-Path $csvDir) { Get-ChildItem $csvDir -Filter *.csv | ForEach-Object FullName })
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    if (-not $process.WaitForExit(3600 * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false; Write-Output "$label stopped after an hour" }
    # The runner logs "recorded <view>" after each stop; the CSV files come in the same order.
    $views = @(Select-String -Path $log -Pattern "Nanite probe run \($label\): recorded (\S+)\." | ForEach-Object { $_.Matches[0].Groups[1].Value })
    $csvs = @(Get-ChildItem $csvDir -Filter *.csv -ErrorAction SilentlyContinue | Where-Object { $before -notcontains $_.FullName } | Sort-Object LastWriteTime)
    if ($views.Count -ne $csvs.Count) { Write-Output "$label`: $($views.Count) views recorded, $($csvs.Count) CSV files" }
    for ($i = 0; $i -lt [Math]::Min($views.Count, $csvs.Count); $i++) {
        Copy-Item $csvs[$i].FullName (Join-Path $outDir "$label-$($views[$i]).csv") -Force
    }
}
Remove-Item $runnerDir -Recurse -Force -Confirm:$false
& python (Join-Path $PSScriptRoot 'nanite_probe_report.py') $outDir | Tee-Object (Join-Path $outDir 'report.txt')
