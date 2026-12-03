# Off-screen A/B frames of the port: each shot twice, as is and with an extra switch (for example
# -SaNoStencilShadows), from a fixed camera (-SaCaptureEye/-SaCaptureLookAt, which win over the
# follow camera), saved as <Out>\<name>-on.png and <name>-off.png.
#
#   tools\port_ab_frames.ps1 -Package build\package-x -Out build\frames\port -Off '-SaNoStencilShadows' `
#       -Shots 'car-12|12:00|2500,-1676,17|2508,-1666,13','car-23|23:00|2500,-1676,17|2508,-1666,13'
#
# A shot: name|clock|eye|look (GTA metres). -Extra is added to every run (the player, a car...).
# -Spectator moves the free spectator there instead (-SaCamera/-SaLookAt: the world streams around
# that place, as for a walk-in shot of a place with no player near it) and keeps the single capture.
# -Burst N (N >= 3) takes a burst of N frames per side instead of one, copies them to
# <Out>\<name>-on\ and <name>-off\ and measures their flicker with tools/frame_flicker.py
# (-Region x0,y0,x1,y1 for the region line): the A/B check of a flicker fix (bug 312).
# -Res WxH sets the window size (default 1280x720); -ForceRes keeps it when the engine finds it
# bigger than the desktop (UGameEngine::DetermineGameWindowResolution would pick a smaller one).
# -On adds a switch to the "on" runs only (the A/B of an option that is off by default, such as
# -SaGlobalIllumination). -Rhi d3d12 runs on Direct3D 12 instead of 11 (ray tracing needs it).
# Runs at Normal priority with -RenderOffscreen, never a visible window.
# The game gets a user-files folder of its own (<Out>\userfiles, -SaUserFiles): the player's
# SaUnrealGraphics.ini and settings would otherwise switch on whatever they chose in the menu (ADR 0198).
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$Out,
    [Parameter(Mandatory)][string[]]$Shots,
    [string]$Off = '',
    [string]$On = '',
    [ValidateSet('d3d11', 'd3d12')][string]$Rhi = 'd3d11',
    [string]$Extra = '-SaNoScripts -SaNoPopulation',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional),
    [int]$Seconds = 20,
    [int]$Burst = 1,
    [string]$Region = '',
    [string]$Res = '1280x720',
    [switch]$Spectator
)
$resX, $resY = $Res -split 'x'
# The gta_sa.exe whose tables the port reads (sounds, animation groups, menus): the converted
# content need not sit inside the game folder (docs/visual-checks.md).
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$root = Split-Path -Parent $PSScriptRoot
$packageRoot = if ([System.IO.Path]::IsPathRooted($Package)) { $Package } else { Join-Path $root $Package }
$game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
$shotsDir = Join-Path $packageRoot 'Windows\SaUnreal\Saved\Screenshots'
$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$userFiles = Join-Path $outDir 'userfiles'
New-Item -ItemType Directory -Force $userFiles | Out-Null
foreach ($shot in $Shots) {
    $name, $clock, $eye, $look = $shot -split '\|'
    foreach ($mode in @('on', 'off')) {
        $capture = "ab-$name-$mode"
        $switch = if ($mode -eq 'off') { $Off } else { $On }
        $log = Join-Path $outDir "$name-$mode.log"
        $arguments = "/Game/Maps/WorldStream -$Rhi -SaClock=$clock -SaWeather=0 -RenderOffscreen -windowed -ResX=$resX -ResY=$resY -ForceRes " +
            "-nosound -unattended `"-SaUserFiles=$userFiles`" $Extra $(if ($Spectator) { "-SaCamera=$eye -SaLookAt=$look" } else { "-SaCaptureEye=$eye -SaCaptureLookAt=$look -SaCaptureBurst=$Burst" }) -SaBootstrapCapture " +
            "-SaCaptureName=$capture $switch `"-SaContentRoot=$Content`" $gameDirArg " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "-SaBootstrapSmokeSeconds=$Seconds `"-abslog=$log`""
        if (Test-Path $shotsDir) { Get-ChildItem $shotsDir -Filter "${capture}_burst_*.png" | Remove-Item -Force -Confirm:$false }
        . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
        $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if (-not $process.WaitForExit(($Seconds + 240) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
        if ($Burst -ge 3 -and -not $Spectator) {
            $series = Join-Path $outDir "$name-$mode"
            if (Test-Path $series) { Remove-Item -Recurse -Force -Confirm:$false $series }
            New-Item -ItemType Directory -Force $series | Out-Null
            Get-ChildItem $shotsDir -Filter "${capture}_burst_*.png" | Copy-Item -Destination $series
            $flickerArgs = @((Join-Path $PSScriptRoot 'frame_flicker.py'), $series, $capture)
            if ($Region) { $flickerArgs += @('--region', $Region) }
            Write-Output "$name-$mode $mode-switch '$switch':"
            & python @flickerArgs
            continue
        }
        $png = Join-Path $shotsDir $(if ($Spectator) { "$capture.png" } else { "${capture}_burst_00.png" })
        if (Test-Path $png) {
            Copy-Item $png (Join-Path $outDir "$name-$mode.png") -Force
            Write-Output "frame $(Join-Path $outDir "$name-$mode.png")"
        } else {
            Write-Output "missing $name-$mode (log $log)"
        }
    }
}
