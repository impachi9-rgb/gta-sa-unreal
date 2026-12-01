# Builds the game target (SaUnreal Win64 Development) of the checkout this script is in, at
# Normal priority and without a window; the output goes to build\ue-build.log.
# UnrealBuildTool allows one instance per machine: -WaitMutex waits for another build.
#
#   tools\build-game.ps1 [-UnrealRoot "<UE installation>"] [-Parallel 3]
param(
    [string]$UnrealRoot = 'C:\Program Files\Epic Games\UE_5.8',
    [int]$Parallel = 3
)
$root = Split-Path -Parent $PSScriptRoot
$log = Join-Path $root 'build\ue-build.log'
New-Item -ItemType Directory -Force (Join-Path $root 'build') | Out-Null
$build = Join-Path $UnrealRoot 'Engine\Build\BatchFiles\Build.bat'
if (-not (Test-Path -LiteralPath $build)) { Write-Output "no $build"; exit 2 }
$info = New-Object System.Diagnostics.ProcessStartInfo
$info.FileName = $env:ComSpec
$info.Arguments = "/s /c `"`"$build`" SaUnreal Win64 Development `"-Project=$root\SaUnreal.uproject`" -WaitMutex -MaxParallelActions=$Parallel > `"$log`" 2>&1`""
$info.UseShellExecute = $false
$info.CreateNoWindow = $true
$process = [System.Diagnostics.Process]::Start($info)
try { $process.PriorityClass = 'Normal' } catch {}
$process.WaitForExit()
Get-Content -LiteralPath $log -Tail 12
Write-Output "exit code $($process.ExitCode); log: $log"
exit $process.ExitCode
