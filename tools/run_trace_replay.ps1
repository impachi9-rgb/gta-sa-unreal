# Replays a step trace of the original in the game off screen, at Normal priority and
# without a window, and writes the port's trace of the same steps beside it
# (docs/notes/trace-recorder.ru.md). The ped starts from the trace's row -From, the rows after
# it up to -To drive the steps; compare with tools/trace_compare.py --steps From..To.
#
#   tools\run_trace_replay.ps1 -Trace build\traces\SaTrace-....txt -From 4700 -To 6690 [-Extra "-SaWeapons=24:100"]
#
# -Game picks the executable: by default build\package-trace\Windows\SaUnreal.exe of this
# checkout (a game binary built here with the package's cooked content linked in, see the
# note), else build\package-play\Windows\SaUnreal.exe of the main checkout.
param(
    [Parameter(Mandatory = $true)][string]$Trace,
    [int]$From = 0,
    [int]$To = -1,
    [string]$Out = '',
    [string]$Extra = '',
    [int]$Settle = 300,
    [string]$Game = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
if (-not $Game) {
    $local = Join-Path $root 'build\package-trace\Windows\SaUnreal.exe'
    $Game = if (Test-Path $local) { $local } else { (Join-Path (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT) 'build\package-play\Windows\SaUnreal.exe') }
}
if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
$Trace = (Resolve-Path $Trace).Path
if (-not $Out) { $Out = [IO.Path]::ChangeExtension($Trace, $null).TrimEnd('.') + "-port-$From.txt" }
$log = [IO.Path]::ChangeExtension($Out, '.log')
Remove-Item $Out, $log -Force -ErrorAction SilentlyContinue
$range = "-SaTraceFrom=$From" + $(if ($To -ge 0) { " -SaTraceTo=$To" } else { '' })
$arguments = "/Game/Maps/WorldStream -d3d11 -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ResX=1280 -ResY=720 " +
    "-nosound -unattended -SaNoScripts -SaNoPopulation -SaPed `"-SaTraceInput=$Trace`" `"-SaTrace=$Out`" $range " +
    "-SaTraceStart=$Settle $Extra `"-SaContentRoot=$Content`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaBootstrapSmokeSeconds=3600 `"-abslog=$log`""
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
# The replay ends the game when its rows run out; an hour is the limit.
if (-not $process.WaitForExit(3600 * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
Write-Output "exit code $($process.ExitCode); trace $Out; log $log"
if (Test-Path $log) { Get-Content $log | Select-String 'LogSaTrace' | Select-Object -First 20 | ForEach-Object { $_.Line } }
