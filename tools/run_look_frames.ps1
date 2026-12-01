# Bug 293: a frame sequence of a quick look aside and back, off screen. The camera stands at the
# bug's place (2110.1,-1753.3, looking east, as behind CJ's car at 2118.2,-1753.3) and from
# -LookStart seconds on looks -Degrees to the right for -Away seconds every -Period seconds
# (-SaFlyLook). A frame is saved every -Every seconds (-SaCaptureEvery) into
# build\look-frames\<name>\ of this checkout, together with the game log.
#
#   tools\run_look_frames.ps1 -Game <SaUnreal.exe> [-Name hold5] [-Extra '-SaFadeHold=0']
param(
    [Parameter(Mandatory = $true)][string]$Game,
    [string]$Name = 'look',
    [double]$Seconds = 14,
    [double]$LookStart = 10,
    [double]$Away = 0.3,
    [double]$Period = 3,
    [double]$Degrees = 90,
    [double]$Every = 0.1,
    [string]$Clock = '19:19',
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [string]$Extra = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root "build\look-frames\$Name"
Remove-Item $out -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $out | Out-Null
$gameDir = Split-Path $Game
$saved = if ((Split-Path -Leaf $gameDir) -eq 'Win64') { Join-Path (Split-Path (Split-Path $gameDir)) 'Saved' } else { Join-Path $gameDir 'SaUnreal\Saved' }
$shots = Join-Path $saved 'Screenshots'
$inv = [Globalization.CultureInfo]::InvariantCulture
$look = [string]::Format($inv, '{0},{1},{2},{3}', $Degrees, $Away, $Period, $LookStart)
$log = Join-Path $out 'game.log'
$arguments = "/Game/Maps/WorldStream -d3d11 -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ResX=$ResX -ResY=$ResY " +
    "-nosound -unattended `"-SaContentRoot=$Content`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaNoScripts -SaFlythrough=$Seconds `"-SaFlyRoute=2110.1,-1753.3,14.4;2111.1,-1753.3,14.4`" -SaFlyLook=$look " +
    "-SaBootstrapSmokeSeconds=$([Math]::Ceiling($Seconds)) -SaBootstrapCapture -SaCaptureName=$Name " +
    [string]::Format($inv, '-SaCaptureEvery={0} ', $Every) + "`"-abslog=$log`" $Extra"
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$started = Get-Date
$process = Start-Process -FilePath $Game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
# With -SaNoScripts and -SaBootstrapCapture the smoke run does not always end at its time (not
# investigated), so the game is stopped once a frame past -Seconds has been saved.
$deadline = (Get-Date).AddSeconds($Seconds + 300)
$lastMs = [int]($Seconds * 1000)
while (-not $process.WaitForExit(2000)) {
    $past = Get-ChildItem $shots -Filter "${Name}_t*.png" -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $started -and [int]($_.BaseName -replace '.*_t', '') -gt $lastMs }
    if ($past -or (Get-Date) -gt $deadline) {
        Stop-Process -Id $process.Id -Force -Confirm:$false
        break
    }
}
Get-ChildItem $shots -Filter "${Name}_t*.png" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started } |
    Move-Item -Destination $out -Force
Write-Output "$((Get-ChildItem $out -Filter *.png).Count) frames in $out"
