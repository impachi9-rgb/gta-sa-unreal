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
# The capture camera (-SaCaptureEye/-SaCaptureLookAt, which win over CJ's follow camera) looks at
# the car from -CameraOffset (metres from the car, GTA axes). The lamp's
# position, range and height come from a -SaLocalShadowsLog line ("point at x y z, range r"); the
# default is the Grove Street lamp of ADR 0197's street-23 shot. -RtSwitch adds switches to the
# "rt" run (for example -SaLocalShadowsIntensity=1 to measure the unscaled light).
#
# -Headlight: the light is a car's headlights instead (white, range 20 m, CVehicle::DoVehicleLights):
# the car (-Vehicle, lights on) stands at -Lamp's x, y facing -Toward, and CJ stands d metres in
# front of it facing the car; the camera looks at CJ from -CameraOffset. The Unreal light of a
# headlight sits -SaLocalShadowsHeadlightOffset (3 m) ahead of the car's centre, the executable's
# at the centre: the table's falloff columns take both places (--unreal-offset).
# Runs at Normal priority with -RenderOffscreen and the GPU lock, never a visible window.
# The game gets a user-files folder of its own (<Out>\userfiles, -SaUserFiles): the player's
# SaUnrealGraphics.ini and settings would otherwise switch on whatever they chose in the menu (ADR 0198).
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
    [switch]$Headlight,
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
$userFiles = Join-Path $outDir 'userfiles'
New-Item -ItemType Directory -Force $userFiles | Out-Null
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$modes = [ordered]@{ exe = ''; none = '-SaNoPointLights'; rt = "-SaLocalShadows -SaLocalShadowsLog -SaNoPointLights $RtSwitch" }
foreach ($d in $Distances) {
    $name = "d$(& $f $d)"
    if ($Headlight) {
        # The car at the lamp's place facing Toward (forward is (-sin h, cos h)); CJ in front, facing it.
        $carHeading = ([math]::Atan2(-$Toward[0], $Toward[1]) * 180 / [math]::PI + 360) % 360
        $pedX = $Lamp[0] + $Toward[0] * $d
        $pedY = $Lamp[1] + $Toward[1] * $d
        $eye = "$(& $f ($pedX + $CameraOffset[0])),$(& $f ($pedY + $CameraOffset[1])),$(& $f ($GroundZ + $CameraOffset[2]))"
        $look = "$(& $f $pedX),$(& $f $pedY),$(& $f ($GroundZ + 1.0))"
        $car = "-SaVehicle=$Vehicle -SaVehicleAt=$(& $f $Lamp[0]),$(& $f $Lamp[1]),$(& $f $carHeading),$(& $f ($GroundZ + 0.5)) " +
            "-SaVehicleLightsOn -SaPed -SaPedAt=$(& $f $pedX),$(& $f $pedY),$(& $f (($carHeading + 180) % 360))"
    } else {
        $carX = $Lamp[0] + $Toward[0] * $d
        $carY = $Lamp[1] + $Toward[1] * $d
        $eye = "$(& $f ($carX + $CameraOffset[0])),$(& $f ($carY + $CameraOffset[1])),$(& $f ($GroundZ + $CameraOffset[2]))"
        $look = "$(& $f $carX),$(& $f $carY),$(& $f ($GroundZ + 0.5))"
        $car = "-SaVehicle=$Vehicle -SaVehicleAt=$(& $f $carX),$(& $f $carY),$(& $f $Heading),$(& $f ($GroundZ + 0.5))"
    }
    foreach ($mode in $modes.Keys) {
        $capture = "llc-$name-$mode"
        $log = Join-Path $outDir "$name-$mode.log"
        $arguments = "/Game/Maps/WorldStream -$Rhi -SaClock=$Clock -SaWeather=0 -RenderOffscreen -windowed -ResX=$resX -ResY=$resY -ForceRes " +
            "-nosound -unattended `"-SaUserFiles=$userFiles`" $Extra $car -SaCaptureEye=$eye -SaCaptureLookAt=$look -SaCaptureBurst=1 -SaBootstrapCapture -SaCaptureName=$capture " +
            "$($modes[$mode]) `"-SaContentRoot=$Content`" $gameDirArg " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "-SaBootstrapSmokeSeconds=$Seconds `"-abslog=$log`""
        if (Test-Path $shotsDir) { Get-ChildItem $shotsDir -Filter "${capture}_burst_*.png" | Remove-Item -Force -Confirm:$false }
        Wait-SaUserGame
        $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if (-not $process.WaitForExit(($Seconds + 240) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
        $png = Join-Path $shotsDir "${capture}_burst_00.png"
        if (Test-Path $png) {
            Copy-Item $png (Join-Path $outDir "$name-$mode.png") -Force
            Write-Output "frame $name-$mode"
        } else {
            Write-Output "missing $name-$mode (log $log)"
        }
    }
}
$height = if ($Headlight) { 0 } else { $Lamp[2] - ($GroundZ + 1.4) }   # the lamp above an ordinary car's roof
$offset = if ($Headlight) { 3 } else { 0 }
& python (Join-Path $PSScriptRoot 'local_light_calibration.py') $outDir --range $Range --height (& $f $height) `
    --unreal-offset $offset --json (Join-Path $outDir 'calibration.json')
