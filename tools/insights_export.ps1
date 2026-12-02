# Per-thread timer statistics of an Unreal Insights trace, without the UI: exports the game, render,
# RHI and GPU threads' timers from -From seconds on (UnrealInsights.exe, TimingInsights.ExportTimerStatistics)
# and ranks them by exclusive time per frame (tools/insights_report.py -> <Out>\insights.txt).
#
#   tools\insights_export.ps1 -Trace build\perf-routes\x\x-lscentre-1.utrace -Out build\perf-routes\x\ins -From 20
#
# UnrealInsights 5.8 without UI runs the export only with -nullrhi (without it the process closes its
# hidden window and quits before the analysis-complete commands run, and nothing is written), and the
# command file (-ExecOnAnalysisCompleteCmd="@=<file>") and the outputs must be on paths without spaces,
# so the exports go to a folder under TEMP first.
param(
    [Parameter(Mandatory)][string]$Trace,
    [Parameter(Mandatory)][string]$Out,
    [double]$From = 0,
    [string]$UnrealInsights = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealInsights.exe'
)
$ErrorActionPreference = 'Stop'
$Trace = (Resolve-Path $Trace).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$stage = Join-Path ([IO.Path]::GetTempPath()) ("sa-insights-" + [IO.Path]::GetFileNameWithoutExtension($Trace))
New-Item -ItemType Directory -Force $stage | Out-Null
$groups = [ordered]@{ game = 'GameThread'; render = 'RenderThread*'; rhi = 'RHIThread'; gpu = 'GPU*' }
$commands = foreach ($group in $groups.Keys) {
    "TimingInsights.ExportTimerStatistics $stage\timers-$group.csv -threads=$($groups[$group]) -startTime=$From"
}
Set-Content -Encoding ascii (Join-Path $stage 'commands.txt') $commands
$insightsArgs = "-OpenTraceFile=`"$Trace`" -ABSLOG=`"$Out\insights.log`" -AutoQuit -NoUI -nullrhi -unattended " +
    "-ExecOnAnalysisCompleteCmd=`"@=$stage\commands.txt`" -log"
Start-Process -FilePath $UnrealInsights -ArgumentList $insightsArgs -WindowStyle Hidden -Wait
Get-ChildItem $stage -Filter 'timers-*.csv' | Move-Item -Destination $Out -Force
Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue
if (-not (Test-Path (Join-Path $Out 'timers-render.csv'))) { Write-Output "no export; see $Out\insights.log"; exit 1 }
python "$PSScriptRoot\insights_report.py" $Out | Tee-Object (Join-Path $Out 'insights.txt')
