# Grain of the ray-traced ambient occlusion (ADR 0196, ADR 0198) for several settings of one shot:
# each variant is a run of the game with its own switches, a burst of frames from a still camera;
# the first variant is the run without AO the others are compared with (tools/ao_grain.py: the
# frames' fine detail beyond the AO-off run's, the grain).
#
#   tools\ao_grain.ps1 -Package build\package-play -Out build\original-frames\rt-night\ao `
#       -Variants 'off|-SaGfx=light:sun','rtao|-SaGfx=light:sun,ao:rt','spp4|-SaGfx=light:sun,ao:rt -ExecCmds="r.RayTracing.AmbientOcclusion.SamplesPerPixel 4"'
#
# A variant is name|switches. The shot is -Eye/-Look (GTA metres) at -Clock; frames go to
# <Out>\<name>\ (the burst) and <Out>\<name>.png (its first frame). D3D12 (ray tracing needs it),
# -RenderOffscreen at Normal priority under the GPU lock, never a visible window.
# The game gets a user-files folder of its own (<Out>\userfiles, -SaUserFiles): the player's
# SaUnrealGraphics.ini and settings would otherwise switch on whatever they chose in the menu (ADR 0198).
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$Out,
    [Parameter(Mandatory)][string[]]$Variants,
    [string]$Eye = '2440,-1645,22',
    [string]$Look = '2495,-1685,13',
    [string]$Clock = '12:00',
    [string]$Extra = '-SaNoScripts -SaNoPopulation',
    [string]$Res = '2560x1440',
    [int]$Burst = 5,
    [int]$Seconds = 25,
    [string]$Region = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional)
)
$resX, $resY = $Res -split 'x'
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$root = Split-Path -Parent $PSScriptRoot
$packageRoot = if ([System.IO.Path]::IsPathRooted($Package)) { $Package } else { Join-Path $root $Package }
$game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
$shotsDir = Join-Path $packageRoot 'Windows\SaUnreal\Saved\Screenshots'
$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$userFiles = Join-Path $outDir 'userfiles'
New-Item -ItemType Directory -Force $userFiles | Out-Null
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$names = @()
foreach ($variant in $Variants) {
    $name, $switches = $variant -split '\|', 2
    $names += $name
    $capture = "aograin-$name"
    $log = Join-Path $outDir "$name.log"
    $arguments = "/Game/Maps/WorldStream -d3d12 -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ResX=$resX -ResY=$resY -ForceRes " +
        "-nosound -unattended `"-SaUserFiles=$userFiles`" $Extra -SaCaptureEye=$Eye -SaCaptureLookAt=$Look -SaCaptureBurst=$Burst -SaBootstrapCapture " +
        "-SaCaptureName=$capture $switches `"-SaContentRoot=$Content`" $gameDirArg " +
        "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
        "-SaBootstrapSmokeSeconds=$Seconds `"-abslog=$log`""
    if (Test-Path $shotsDir) { Get-ChildItem $shotsDir -Filter "${capture}_burst_*.png" | Remove-Item -Force -Confirm:$false }
    Wait-SaUserGame
    $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    if (-not $process.WaitForExit(($Seconds + 240) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
    $series = Join-Path $outDir $name
    if (Test-Path $series) { Remove-Item -Recurse -Force -Confirm:$false $series }
    New-Item -ItemType Directory -Force $series | Out-Null
    $frames = @(Get-ChildItem $shotsDir -Filter "${capture}_burst_*.png" -ErrorAction SilentlyContinue | Sort-Object Name)
    if ($frames.Count -eq 0) { Write-Output "missing $name (log $log)"; continue }
    $frames | Copy-Item -Destination $series
    Copy-Item $frames[0].FullName (Join-Path $outDir "$name.png") -Force
    Write-Output "frames $name ($($frames.Count))"
}
$grainArgs = @((Join-Path $PSScriptRoot 'ao_grain.py'), (Join-Path $outDir $names[0]))
$grainArgs += @($names | Select-Object -Skip 1 | ForEach-Object { Join-Path $outDir $_ })
if ($Region) { $grainArgs += @('--region', $Region) }
& python @grainArgs
