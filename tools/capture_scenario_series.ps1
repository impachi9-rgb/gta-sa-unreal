# A series of off-screen frames of one scenario of tools/scenarios.json (its args) on a package:
# WorldStream, clear weather, 1280x720, a frame every -Every seconds of the run
# (-SaCaptureEvery, <package>\Windows\SaUnreal\Saved\Screenshots\<Name>_t<ms>.png) until
# -Seconds, the game log next to the package (<Name>.log). For moments of a few hundred
# milliseconds (getting into a car, bug 271): run once with a log option to find the moment,
# then again with -Every 0.02 and -Seconds just past it.
#
#   tools\capture_scenario_series.ps1 -Package build\package-branch1 -Scenario car-enter-seat
#       [-Name x] [-Seconds 12] [-Every 0.5] [-Extra '-SaEnterCarLog']
param(
    [Parameter(Mandatory)] [string]$Package,
    [Parameter(Mandatory)] [string]$Scenario,
    [string]$Name = '',
    [double]$Seconds = 12,
    [double]$Every = 0.5,
    [string]$Clock = '12:00',
    [string]$Extra = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional)
)
# The gta_sa.exe whose tables the port reads (sounds, animation groups, menus): the converted
# content need not sit inside the game folder (docs/visual-checks.md).
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$ErrorActionPreference = 'Stop'
if (-not $Name) { $Name = $Scenario }
$entry = (Get-Content (Join-Path $PSScriptRoot 'scenarios.json') -Raw | ConvertFrom-Json)
$list = if ($entry.scenarios) { $entry.scenarios } else { $entry }
$found = @($list | Where-Object { $_.name -eq $Scenario })
if (-not $found) { throw "no scenario $Scenario" }
$Package = (Resolve-Path $Package).Path
# {root} in a scenario's arguments is the repository (forward slashes), as in run_scenarios.ps1.
$scenarioArgs = $found[0].args.Replace('{root}', (Split-Path -Parent $PSScriptRoot).Replace('\', '/'))
$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
$log = Join-Path $Package "$Name.log"
$shots = Join-Path $Package 'Windows\SaUnreal\Saved\Screenshots'
Get-ChildItem $shots -Filter "$($Name)_t*.png" -ErrorAction SilentlyContinue | Remove-Item -Force -Confirm:$false
$every = [string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0}', $Every)
# A deferred package's game needs its renderer profile (tools\package.ps1 -Renderer, ADR 0156).
$rendererArgs = & (Join-Path $PSScriptRoot 'renderer_args.ps1') -Game $game
$arguments = "/Game/Maps/WorldStream $rendererArgs -d3d11 -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ResX=1280 -ResY=720 " +
    "-nosound -unattended `"-SaContentRoot=$Content`" $gameDirArg " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaBootstrapSmokeSeconds=$Seconds -SaBootstrapCapture -SaCaptureName=$Name -SaCaptureEvery=$every " +
    "`"-abslog=$log`" $scenarioArgs $Extra"
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
if (-not $process.WaitForExit(300000)) { Stop-Process -Id $process.Id -Force -Confirm:$false; Write-Output 'stopped after 300 s' }
Write-Output "$((Get-ChildItem $shots -Filter "$($Name)_t*.png").Count) frames in $shots; log $log"
