# A series of off-screen frames while the camera flies a route into a place and stays there, for
# transitions that last seconds (LOD -> HD near the player, bug 255): WorldStream, clear weather,
# no scripts, 1920x1080, a frame every -Every seconds (-SaCaptureEvery, Saved\Screenshots\
# <Name>_t<ms>.png inside the package) and the game log next to the package (<Name>.log).
#
#   tools\capture_series.ps1 -Package <folder with Windows\> -Name <name> -Route 'x,y,z;x,y,z'
#       [-Fly 20] [-Seconds 35] [-Every 1] [-Clock 'hh:mm'] [-Extra '-SaEntityLog=medhos ...']
param(
    [Parameter(Mandatory)] [string]$Package,
    [Parameter(Mandatory)] [string]$Name,
    [Parameter(Mandatory)] [string]$Route,
    [double]$Fly = 20,
    [int]$Seconds = 35,
    [double]$Every = 1,
    [string]$Clock = '09:47',
    [string]$Extra = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional)
)
# The gta_sa.exe whose tables the port reads (sounds, animation groups, menus): the converted
# content need not sit inside the game folder (docs/visual-checks.md).
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
$log = Join-Path $Package "$Name.log"
$shots = Join-Path $Package 'Windows\SaUnreal\Saved\Screenshots'
Get-ChildItem $shots -Filter "$($Name)_t*.png" -ErrorAction SilentlyContinue | Remove-Item -Force -Confirm:$false
# A deferred package's game needs its renderer profile (tools\package.ps1 -Renderer, ADR 0156).
$rendererArgs = & (Join-Path $PSScriptRoot 'renderer_args.ps1') -Game $game
$arguments = "/Game/Maps/WorldStream $rendererArgs -d3d11 -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ResX=1920 -ResY=1080 " +
    "-nosound -unattended `"-SaContentRoot=$Content`" $gameDirArg " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaBootstrapSmokeSeconds=$Seconds -SaBootstrapCapture -SaCaptureName=$Name -SaCaptureEvery=$Every " +
    "-SaFlythrough=$Fly `"-SaFlyRoute=$Route`" -SaNoScripts `"-abslog=$log`" $Extra"
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
if (-not $process.WaitForExit(300000)) { Stop-Process -Id $process.Id -Force -Confirm:$false; Write-Output 'stopped after 300 s' }
Write-Output "$((Get-ChildItem $shots -Filter "$($Name)_t*.png").Count) frames in $shots; log $log"
