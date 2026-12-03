# Frames of the car glass's ray-traced reflection and their measurement (ADR 0198, ADR 0200):
# for each shot six off-screen runs of a package through tools/port_ab_frames.ps1, saved as
# <Out>\<name>-<variant>.png, then tools/glass_reflection.py over them.
#
#   linear   the default glass (composed in linear light, ADR 0200)
#   display  -SaReflectionsGlassDisplay (glass's Fresnel in display values, ADR 0198)
#   exe      -SaReflectionsGlassExe (the executable's env map strength, ADR 0197)
#   zero     the front-layer reflection off (r.Lumen.TranslucencyReflections.FrontLayer.Enable 0):
#            the glass without its reflection, the zero of the contributions
#   mask-on, mask-off  the same pair with r.Lumen.Reflections.SpecularScale 100: the front-layer
#            reflection saturates every pane that has one, so the pixels that differ between
#            the two are the glass (opaque reflections are scaled alike on both sides)
#
#   tools\glass_reflection.ps1 -Package build\package-branch-x -Out <main>\build\original-frames\rt-glass-linear
#
# The default shots are ADR 0198's (Infernus in Grove Street; -Shots as in port_ab_frames.ps1) and
# headon-12, the camera on the windscreen's normal (the glass leans about 30 degrees from the
# horizontal: eye 4 m along (-0.43, 0.25, 0.87) from its centre).
# -Measure skips the runs and measures the frames already in -Out.
param(
    [string]$Package = '',
    [Parameter(Mandatory)][string]$Out,
    [string[]]$Shots = @(
        'glancing-12|12:00|2485.5,-1664,14.6|2493,-1668,14.4',
        'windscreen-12|12:00|2487.8,-1665,15.6|2493,-1668,14.4',
        'windscreen-19|19:30|2487.8,-1665,15.6|2493,-1668,14.4',
        'headon-12|12:00|2491.0,-1666.85,18.3|2492.7,-1667.85,14.8'),
    [string]$Extra = '-SaNoScripts -SaNoPopulation -SaGfx=light:sun -SaReflections -SaVehicle=infernus -SaVehicleAt=2493,-1668,60,13.9',
    [string]$Res = '2560x1440',
    [int]$Seconds = 20,
    [switch]$Measure
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$zero = 'r.Lumen.TranslucencyReflections.FrontLayer.Enable 0'
$scale = 'r.Lumen.Reflections.SpecularScale 100'
# (subfolder, the "on" variant and its switch, the "off" variant and its switch)
$pairs = @(
    @('a', 'linear', '', 'zero', "-ExecCmds=`"$zero`""),
    @('b', 'display', '-SaReflectionsGlassDisplay', 'exe', '-SaReflectionsGlassExe'),
    @('c', 'mask-on', "-ExecCmds=`"$scale`"", 'mask-off', "-ExecCmds=`"$scale,$zero`""))
if (-not $Measure) {
    if (-not $Package) { throw '-Package is needed unless -Measure' }
    foreach ($pair in $pairs) {
        $sub, $onName, $onSwitch, $offName, $offSwitch = $pair
        $pairDir = Join-Path $outDir "runs-$sub"
        & (Join-Path $PSScriptRoot 'port_ab_frames.ps1') -Package $Package -Out $pairDir -Shots $Shots `
            -On $onSwitch -Off $offSwitch -Rhi d3d12 -Extra $Extra -Res $Res -Seconds $Seconds -Spectator
        foreach ($shot in $Shots) {
            $name = ($shot -split '\|')[0]
            foreach ($side in @(@('on', $onName), @('off', $offName))) {
                foreach ($ext in @('png', 'log')) {
                    $from = Join-Path $pairDir "$name-$($side[0]).$ext"
                    if (Test-Path $from) { Move-Item $from (Join-Path $outDir "$name-$($side[1]).$ext") -Force }
                }
            }
        }
        $userFiles = Join-Path $pairDir 'userfiles'
        if (Test-Path $userFiles) { Remove-Item -Recurse -Force -Confirm:$false $userFiles }
        if (-not (Get-ChildItem $pairDir -ErrorAction SilentlyContinue)) { Remove-Item -Force -Confirm:$false $pairDir }
    }
}
$names = @($Shots | ForEach-Object { ($_ -split '\|')[0] })
& python (Join-Path $PSScriptRoot 'glass_reflection.py') $outDir @names
