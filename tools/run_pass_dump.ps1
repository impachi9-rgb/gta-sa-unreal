# Dumps every render pass of one off-screen frame with Unreal's r.DumpGPU, for measuring which
# pass quantises a gradient (bug 156, tools/pass_banding.py, docs/notes/sky-dither.ru.md).
#
# The game starts at the given place and clock, waits -Delay seconds for streaming, dumps one
# frame (every RDG pass with its textures, in their own pixel formats) into
# <Out>\<Name>\<dump folder>, takes the usual screenshot and quits. A dump of a 1280x720 frame
# takes about 1-3 GB; delete it after measuring. Development builds only (WITH_DUMPGPU).
#
#   tools\run_pass_dump.ps1 -Name sunset -Camera '2300,-1352,26' -LookAt '2276,-1290,40' -Clock 21:00
#       [-Package build\package-play] [-Extra '-SaNoColourFilter'] [-PassRoot '*']
param(
    [Parameter(Mandatory)] [string]$Name,
    [Parameter(Mandatory)] [string]$Camera,
    [Parameter(Mandatory)] [string]$LookAt,
    [string]$Clock = '21:00',
    [int]$Weather = 0,
    [string]$Package = 'build\package-play',
    [string]$Out = 'build\pass-dump',
    [int]$Delay = 20,
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [string]$PassRoot = '*',
    [string]$Extra = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($Package)) {
    # A worktree has no package: fall back to the main checkout's.
    $candidate = Join-Path $root $Package
    if (-not (Test-Path $candidate)) {
        $common = (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
        $candidate = Join-Path (Split-Path -Parent $common) $Package
    }
    $Package = $candidate
}
$game = Join-Path $Package 'Windows\SaUnreal.exe'
if (-not (Test-Path $game)) { Write-Output "no package at $game"; exit 2 }
if (-not [IO.Path]::IsPathRooted($Out)) { $Out = Join-Path $root $Out }
$dumpDir = Join-Path $Out $Name
Remove-Item -Recurse -Force $dumpDir -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $dumpDir | Out-Null
$log = Join-Path $dumpDir 'game.log'
$dumpPath = $dumpDir.Replace('\', '/')
# No explorer window, no upload, no buffers (only textures matter here).
# A bare * reaches the game as the current folder, so the default root (*) is not passed.
$rootFilter = if ($PassRoot -ne '*') { "r.DumpGPU.Root $PassRoot, " } else { '' }
$exec = "r.DumpGPU.Explore 0, r.DumpGPU.Upload 0, r.DumpGPU.Buffer 0, r.DumpGPU.PassParameters 0, " +
    "$rootFilter" + "r.DumpGPU.Directory $dumpPath, r.DumpGPU.Delay $Delay, DumpGPU"
$seconds = $Delay + 25
$arguments = "/Game/Maps/WorldStream -d3d11 -SaClock=$Clock -SaWeather=$Weather -RenderOffscreen -windowed " +
    "-ResX=$ResX -ResY=$ResY -nosound -unattended `"-SaContentRoot=$Content`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
    "-SaNoScripts -SaNoPopulation -SaFreezeClock `"-SaCamera=$Camera`" `"-SaLookAt=$LookAt`" " +
    "-SaBootstrapSmokeSeconds=$seconds -SaBootstrapCapture -SaCaptureName=dump-$Name " +
    "`"-ExecCmds=$exec`" `"-abslog=$log`" $Extra"
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
try { $process.PriorityClass = 'Normal' } catch {}
if (-not $process.WaitForExit(($seconds + 300) * 1000)) {
    Stop-Process -Id $process.Id -Force -Confirm:$false; Write-Output 'stopped: timeout'
}
$shot = Join-Path $Package "Windows\SaUnreal\Saved\Screenshots\dump-$Name.png"
if (Test-Path $shot) { Copy-Item $shot (Join-Path $dumpDir 'frame.png') -Force }
Select-String -Path $log -Pattern 'DumpGPU|LogDumpGPU' | Select-Object -Last 3 | ForEach-Object { $_.Line }
Get-ChildItem $dumpDir -Directory | ForEach-Object { Write-Output "dump: $($_.FullName)" }
