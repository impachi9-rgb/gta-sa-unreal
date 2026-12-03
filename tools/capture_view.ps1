# One off-screen frame of the streamed world from a fixed place, for before/after comparisons
# of drawing (draw distance, LODs): WorldStream at 12:00, clear weather, no scripts, 1920x1080,
# a 25 s smoke run, then the capture (Saved\Screenshots\<Name>.png inside the package) and the
# smoke line with the renderer's drawn / LOD counts. The default place is a hill over Los Santos
# looking south-west over Market and Verona (the bug 151 frames, docs/notes/streaming.ru.md).
#
#   tools\capture_view.ps1 -Package <folder with Windows\> -Name <capture name>
#       [-Camera 'x,y,z'] [-LookAt 'x,y,z'] [-Clock 'hh:mm'] [-Weather 16] [-Extra '-SaHdDistance=300 ...']
#       -Weather: the weather type of -SaWeather (0 clear by default; 16 rain in Los Santos)
#       [-Rhi d3d12]   the RHI (d3d11 by default; -d3d11 and -d3d12 in -Extra together stop the game)
#       [-ResX 2560 -ResY 1440]   the frame size (1920x1080 by default)
param(
    [Parameter(Mandatory)] [string]$Package,
    [Parameter(Mandatory)] [string]$Name,
    [string]$Camera = '1380,-830,120',
    [string]$LookAt = '1000,-1700,20',
    [string]$Clock = '12:00',
    [int]$Weather = 0,
    [string]$Extra = '',
    [ValidateSet('d3d11', 'd3d12')][string]$Rhi = 'd3d11',
    [int]$ResX = 1920,
    [int]$ResY = 1080,
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional)
)
# The gta_sa.exe whose tables the port reads (sounds, animation groups, menus): the converted
# content need not sit inside the game folder (docs/visual-checks.md).
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
$log = Join-Path $Package "$Name.log"
$arguments = "/Game/Maps/WorldStream -$Rhi -SaClock=$Clock -SaWeather=$Weather -RenderOffscreen -windowed -ResX=$ResX -ResY=$ResY -ForceRes " +
    "-nosound -unattended `"-SaContentRoot=$Content`" $gameDirArg " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaBootstrapSmokeSeconds=25 -SaBootstrapCapture -SaCaptureName=$Name `"-SaCamera=$Camera`" `"-SaLookAt=$LookAt`" " +
    "-SaNoScripts `"-abslog=$log`" $Extra"
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
if (-not $process.WaitForExit(240000)) { Stop-Process -Id $process.Id -Force -Confirm:$false; Write-Output 'stopped after 240 s' }
Select-String -Path $log -Pattern 'drawn=\d+ lods=\d+' | ForEach-Object { "$Name`: $($_.Matches[0].Value)" }
Write-Output (Join-Path $Package "Windows\SaUnreal\Saved\Screenshots\$Name.png")
