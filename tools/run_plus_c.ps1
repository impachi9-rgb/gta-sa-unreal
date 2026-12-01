# Runs the packaged game off screen (Normal priority, no window) with the Desert Eagle aimed and a
# scripted sequence of real key presses (fire and crouch), and prints the shot times from the
# log: the "+C" check of docs/notes/duck.ru.md through the host's keyboard path.
#
#   tools\run_plus_c.ps1 -Name base -Keys "3:LMB:60,3.9:LMB:60"
#   tools\run_plus_c.ps1 -Name plusc -Keys "..." -Extra "-SaStat=71:999"
param(
    [Parameter(Mandatory)][string]$Name,
    [string]$Keys = '',
    [string]$Extra = '',
    [int]$Seconds = 14,
    [string]$Game = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$Out = ''
)
$root = Split-Path -Parent $PSScriptRoot
if (-not $Game) { $Game = Join-Path $root 'build\package-play\Windows\SaUnreal.exe' }
if (-not $Out) { $Out = Join-Path $root 'build\plus-c' }
New-Item -ItemType Directory -Force $Out | Out-Null
$log = Join-Path $Out "$Name.log"
Remove-Item $log -Force -ErrorAction SilentlyContinue
$keyArg = if ($Keys) { "-SaKeyPress=$Keys" } else { '' }
$arguments = "/Game/Maps/WorldStream -d3d11 -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ResX=640 -ResY=360 " +
    "-nosound -unattended -SaNoScripts -SaNoPopulation -SaControlsDefault -SaPed -SaPedAt=2488,-1666,0 " +
    "-SaWeapons=24:999 -SaWeaponSlot=2 -SaPedAim $keyArg $Extra `"-SaContentRoot=$Content`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaBootstrapSmokeSeconds=$Seconds `"-abslog=$log`""
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
if (-not $process.WaitForExit(($Seconds + 240) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
Get-Content $log | Select-String -Pattern 'Weapons: shot time|Duck: (C|start|task ends|isDucking)|Controls: scripted' |
    ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
