# The light a CPointLights lamp adds to a car, as the executable's per-vertex lighting and as the
# ray-traced Unreal light of the "localshadows" option (ADR 0198), at several distances from the
# lamp: three off-screen frames per distance, then tools/local_light_calibration.py compares them.
#
#   tools\local_light_calibration.ps1 -Package build\package-branch3 -Out build\original-frames\rt-night\calibration
#
# Per distance d (metres along the ground from the lamp's foot, the car moved along -Toward):
#   <Out>\d<d>-exe.png   the executable's per-vertex point lighting, no Unreal light
#   <Out>\d<d>-none.png  -SaNoPointLights: no point light at all
#   <Out>\d<d>-rt.png    -SaLocalShadows -SaNoPointLights: the Unreal light only
# The camera looks at the car from -CameraOffset (metres from the car, GTA axes). The lamp's
# position, range and height come from a -SaLocalShadowsLog line ("point at x y z, range r"); the
# default is the Grove Street lamp of ADR 0197's street-23 shot. -RtSwitch adds switches to the
# "rt" run (for example -SaLocalShadowsIntensity=1 to measure the unscaled light).
# Runs at Normal priority with -RenderOffscreen and the GPU lock, never a visible window.
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$Out,
    [double[]]$Lamp = @(2489.9, -1656.1, 19.8),
    [double]$Range = 12.0,
    [double[]]$Distances = @(3, 5, 7, 9),
    [double[]]$Toward = @(0, -1),
    [double[]]$CameraOffset = @(-5, -6, 4),
    [double]$GroundZ = 13.5,
    [string]$Clock = '23:00',
    [string]$Vehicle = 'admiral',
    [double]$Heading = 90,
    [string]$Extra = '-SaNoScripts -SaNoPopulation -SaGfx=light:sun',
    [string]$RtSwitch = '',
    [ValidateSet('d3d12')][string]$Rhi = 'd3d12',
    [string]$Res = '1920x1080',
    [int]$Seconds = 14,
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional)
)
$inv = [System.Globalization.CultureInfo]::InvariantCulture
$f = { param($v) ([double]$v).ToString('0.###', $inv) }
$resX, $resY = $Res -split 'x'
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$root = Split-Path -Parent $PSScriptRoot
$packageRoot = if ([System.IO.Path]::IsPathRooted($Package)) { $Package } else { Join-Path $root $Package }
$game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
$shotsDir = Join-Path $packageRoot 'Windows\SaUnreal\Saved\Screenshots'
$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$modes = [ordered]@{ exe = ''; none = '-SaNoPointLights'; rt = "-SaLocalShadows -SaLocalShadowsLog -SaNoPointLights $RtSwitch" }
foreach ($d in $Distances) {
    $name = "d$(& $f $d)"
    $carX = $Lamp[0] + $Toward[0] * $d
    $carY = $Lamp[1] + $Toward[1] * $d
    $eye = "$(& $f ($carX + $CameraOffset[0])),$(& $f ($carY + $CameraOffset[1])),$(& $f ($GroundZ + $CameraOffset[2]))"
    $look = "$(& $f $carX),$(& $f $carY),$(& $f ($GroundZ + 0.5))"
    $car = "-SaVehicle=$Vehicle -SaVehicleAt=$(& $f $carX),$(& $f $carY),$(& $f $Heading),$(& $f ($GroundZ + 0.5))"
    foreach ($mode in $modes.Keys) {
        $capture = "llc-$name-$mode"
        $log = Join-Path $outDir "$name-$mode.log"
        $arguments = "/Game/Maps/WorldStream -$Rhi -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ResX=$resX -ResY=$resY -ForceRes " +
            "-nosound -unattended $Extra $car -SaCamera=$eye -SaLookAt=$look -SaBootstrapCapture -SaCaptureName=$capture " +
            "$($modes[$mode]) `"-SaContentRoot=$Content`" $gameDirArg " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "-SaBootstrapSmokeSeconds=$Seconds `"-abslog=$log`""
        Wait-SaUserGame
        $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if (-not $process.WaitForExit(($Seconds + 240) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
        $png = Join-Path $shotsDir "$capture.png"
        if (Test-Path $png) {
            Copy-Item $png (Join-Path $outDir "$name-$mode.png") -Force
            Write-Output "frame $name-$mode"
        } else {
            Write-Output "missing $name-$mode (log $log)"
        }
    }
}
$height = $Lamp[2] - ($GroundZ + 1.4)   # the lamp above an ordinary car's roof
& python (Join-Path $PSScriptRoot 'local_light_calibration.py') $outDir --range $Range --height (& $f $height) `
    --json (Join-Path $outDir 'calibration.json')
