# Runs one off-screen session of a packaged game with the common scenario arguments of
# tools/scenarios.json plus the given ones, at Normal priority and without a window, and
# waits for it. For checks on a copy of the package with a feature branch's executable.
#
#   tools\run_one_offscreen.ps1 -Package build\package-mine -Log build\repro\x.log -Seconds 40 -Args "-SaPed ..."
param(
    [string]$Package = 'build\package-play',
    [Parameter(Mandatory)][string]$Log,
    [int]$Seconds = 40,
    [string]$Args = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
$game = Join-Path (Join-Path $root $Package) 'Windows\SaUnreal.exe'
if (-not (Test-Path $game)) { Write-Output "no package at $game"; exit 2 }
$config = Get-Content (Join-Path $PSScriptRoot 'scenarios.json') -Raw | ConvertFrom-Json
$logPath = Join-Path $root $Log
New-Item -ItemType Directory -Force (Split-Path -Parent $logPath) | Out-Null
Remove-Item $logPath -Force -ErrorAction SilentlyContinue
$scenarioArgs = $Args.Replace('{root}', $root.Replace('\', '/'))
$arguments = "$($config.common) $scenarioArgs `"-SaContentRoot=$Content`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaBootstrapSmokeSeconds=$Seconds `"-abslog=$logPath`""
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
$finished = $process.WaitForExit(($Seconds + 240) * 1000)
if (-not $finished) { Stop-Process -Id $process.Id -Force -Confirm:$false }
Write-Output "exit $(if ($finished) { $process.ExitCode } else { 'timeout' }); log $logPath"
