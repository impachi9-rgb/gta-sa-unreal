# Frames of every tab of the game menu (docs/notes/game-menu.ru.md) at one resolution, off screen:
# CJ in the world, the pause menu opened at 6 s, then each tab in turn (-SaMenuKeys= tab:<tab>
# and shot:<tab>), one with the pointer over another tab to show the hover state. The frames land in
# <package>\Windows\SaUnreal\Saved\Screenshots\<Name>_<tab>.png. With -Wav the run also writes the
# mix (-SaAudioWav=) after a burst of 24 menu moves, to listen to (the world's ambience is in it too).
# -ForceRes keeps the size when it is larger than the desktop; without it Windows clamps the
# off-screen window (a 2048x1152 desktop gave 888x500 frames for -ResX=1920 -ResY=1080).
#
#   tools\capture_menu_tabs.ps1 -Package build\package-branch1 -Name menu-1080 -ResX 1920 -ResY 1080
#   tools\capture_menu_tabs.ps1 -Package <...> -Name menu-1440 -ResX 2560 -ResY 1440 -Wav
param(
    [Parameter(Mandatory)] [string]$Package,
    [Parameter(Mandatory)] [string]$Name,
    [int]$ResX = 1920,
    [int]$ResY = 1080,
    [switch]$Wav,
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional)
)
$ErrorActionPreference = 'Stop'
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
$log = Join-Path $Package "$Name.log"
$steps = @()
foreach ($tab in 'game', 'map', 'stats', 'brief', 'controls', 'audio', 'display', 'graphics', 'language') {
    $steps += "tab:$tab", "shot:$tab"
}
# The hover state: the pointer over Audio while Language is the current tab.
$steps += 'hovertab:audio', 'shot:hover'
$sound = ''
if ($Wav) {
    # Fast navigation: a move every other frame down the display list, then back up.
    $steps += 'tab:display'
    $steps += @('down') * 12
    $steps += @('up') * 12
    $wavFile = Join-Path (Resolve-Path $Package) "$Name.wav"
    $sound = "`"-SaAudioWav=$wavFile`""
}
$arguments = "/Game/Maps/WorldStream -d3d11 -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ResX=$ResX -ResY=$ResY -ForceRes " +
    "-unattended `"-SaContentRoot=$Content`" $gameDirArg " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaBootstrapSmokeSeconds=16 -SaBootstrapCapture -SaCaptureName=$Name -SaNoScripts -SaPed -SaMenu=41 -SaMenuAt=6 " +
    "-SaMenuKeys=$($steps -join ',') $sound `"-abslog=$log`""
if (-not $Wav) { $arguments += ' -nosound' }
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
if (-not $process.WaitForExit(240000)) { Stop-Process -Id $process.Id -Force -Confirm:$false; Write-Output 'stopped after 240 s' }
Select-String -Path $log -Pattern 'Menu: frame .* requested|scripted .* not found|Fatal error|Unhandled Exception' |
    ForEach-Object { $_.Line }
Get-ChildItem (Join-Path $Package "Windows\SaUnreal\Saved\Screenshots") -Filter "$Name`_*.png" | ForEach-Object { $_.FullName }
if ($Wav) { Write-Output $wavFile }
