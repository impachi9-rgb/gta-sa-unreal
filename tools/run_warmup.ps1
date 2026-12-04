# The first minutes of play after the loading screen (docs/notes/loading-warmup.ru.md): one
# off-screen run of a package with Play.cmd's options that loads a saved game from the main menu
# (-SaFrontend=load:<slot>, as a player who picks it at once) and logs a line a second for
# -Seconds from the game's first frame (-SaWarmupLog: frame, game, render, RHI and GPU times, the
# preload, async loading, PSO compiles, the host's streaming). tools/warmup_report.py turns the
# log into minute windows. Normal priority, no window, no sound; waits for the GPU lock.
#
#   tools\run_warmup.ps1 -Package build\package-branch1 -Name after
#   tools\run_warmup.ps1 -Package build\package-branch1 -Name before -Extra -SaNoLoadingWarmup
#
# The saved game is copied from the player's user files into a folder of the run (the player's
# folder is never written); -Save names another file.
param(
    [string]$Package = 'build\package-play',
    [string]$Name = 'warmup',
    [int]$Seconds = 330,
    [int]$Slot = 1,
    [string]$Save = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'SA-Unreal User Files\GTASAsf1.b'),
    [int]$ResX = 2560,
    [int]$ResY = 1440,
    [string]$Extra = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
$main = & "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT
$packageDir = if ([IO.Path]::IsPathRooted($Package)) { $Package } elseif (Test-Path (Join-Path $root $Package)) { Join-Path $root $Package } else { Join-Path $main $Package }
$game = Join-Path $packageDir 'Windows\SaUnreal.exe'
if (-not (Test-Path $game)) { Write-Output "no package at $game"; exit 2 }
if (-not (Test-Path $Save)) { Write-Output "no saved game $Save"; exit 2 }
$out = Join-Path $root "build\warmup\$Name"
$saves = Join-Path $out 'saves'
New-Item -ItemType Directory -Force $saves | Out-Null
Remove-Item (Join-Path $out '*.log') -Force -ErrorAction SilentlyContinue
Copy-Item $Save (Join-Path $saves "GTASAsf$Slot.b") -Force
$log = Join-Path $out 'game.log'
$hd = Join-Path $main 'build\hd-overrides'
# Play.cmd's options (D3D12, 60 Hz steps, the FPS counter, CJ, the HD overrides), off screen.
$arguments = "/Game/Maps/WorldStream -d3d12 -SaSimHz=60 -SaFps -SaMouseUniform -SaSmoothAimStrafe -SaClock=12:00 -SaWeather=0 -SaPed " +
    "`"-SaContentRoot=$Content`" `"-SaHdRoot=$hd`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-RenderOffscreen -windowed -ForceRes -ResX=$ResX -ResY=$ResY -nosound -unattended " +
    "-SaFrontend=load:$Slot `"-SaSaveDir=$saves`" -SaWarmupLog=$Seconds -SaBootstrapSmokeSeconds=$($Seconds + 200) " +
    "`"-abslog=$log`" $Extra"
Write-Output "game: $game"
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$started = Get-Date
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
$limit = $Seconds + 600
if (-not $process.WaitForExit($limit * 1000)) {
    Stop-Process -Id $process.Id -Force -Confirm:$false
    Write-Output "the game did not exit within $limit s; stopped"
}
Write-Output "exit code $($process.ExitCode) after $([int]((Get-Date) - $started).TotalSeconds) s; log $log"
python "$PSScriptRoot\warmup_report.py" $log | Tee-Object (Join-Path $out 'report.txt')
