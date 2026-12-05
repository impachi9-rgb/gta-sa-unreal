# Off-screen A/B frames and cost of the LOD chain (docs/notes/world-slod.ru.md): each shot twice,
# with the chain (the default) and with SA's LOD models (-SaOriginalLods), from a fixed spectator
# camera, plus a CSV profile of the same view (frame, game, render thread and GPU time, draw calls,
# primitives) and the RHI's memory dump. Results: <Out>\<shot>-chain.png / -original.png, .log,
# .csv, and <Out>\report.txt (tools/slod_frames_report.py).
#
#   tools\slod_frames.ps1 -Out <folder> [-Shots 'name|hh:mm|eye|look', ...] [-Modes chain,original]
#       [-Editor] [-Project <folder with SaUnreal.uproject>] [-Package <folder with Windows\>]
#
# Without a package the editor of a build slot runs the project uncooked (-game): the chain's
# assets need no cook, so a prototype is measured before any package exists. -Project is that slot
# (tools\build_branch.ps1 -Target SaUnrealEditor); its Content must be the project's content
# (a junction to the main checkout's Content). Editor times are not package times: compare the two
# modes of one run with each other, not with a package. Each run waits -Warm seconds before it
# records (shaders and streaming settle) and records -Record seconds.
# Runs at Normal priority with -RenderOffscreen under the GPU lock, never a visible window.
param(
    [Parameter(Mandatory)][string]$Out,
    [string[]]$Shots = @(
        'street|12:00|2440,-1660,40|2100,-1750,15',
        'mid|12:00|2900,-1050,150|2250,-1650,20',
        'far|12:00|1380,-830,180|2300,-1700,20',
        'air|12:00|3600,-500,500|2250,-1500,0',
        'mid-night|23:00|2900,-1050,150|2250,-1650,20',
        'far-night|23:00|1380,-830,180|2300,-1700,20'),
    [string[]]$Modes = @('chain', 'original'),
    [string]$Project = '',
    [string]$Package = '',
    [string]$Extra = '-SaNoScripts -SaNoPopulation',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional),
    [int]$Warm = 45,
    [int]$Record = 10,
    [string]$Res = '1920x1080'
)
$Modes = @($Modes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$resX, $resY = $Res -split 'x'
$root = Split-Path -Parent $PSScriptRoot
$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$userFiles = Join-Path $outDir 'userfiles'
New-Item -ItemType Directory -Force $userFiles | Out-Null
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
if ($Package) {
    $game = Join-Path $Package 'Windows\SaUnreal.exe'
    $prefix = ''
    $saved = Join-Path $Package 'Windows\SaUnreal\Saved'
} else {
    if (-not $Project) { Write-Output 'give -Project (a build slot with the editor) or -Package'; exit 2 }
    $game = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
    $prefix = "`"$(Join-Path $Project 'SaUnreal.uproject')`" -game"
    $saved = Join-Path $Project 'Saved'
}
$shotsDir = Join-Path $saved 'Screenshots\Windows'
$csvDir = Join-Path $saved 'Profiling\CSV'
$smoke = $Warm + $Record + 5
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
foreach ($shot in $Shots) {
    $name, $clock, $eye, $look = $shot -split '\|'
    foreach ($mode in $Modes) {
        Wait-SaUserGame
        $capture = "slod-$name-$mode"
        $switch = if ($mode -eq 'original') { '-SaOriginalLods' } else { '' }
        $log = Join-Path $outDir "$name-$mode.log"
        $console = "`"-SaConsoleAt=$($Warm):csvprofile start;$($Warm + $Record):csvprofile stop;$($Warm + $Record + 1):rhi.DumpMemory`""
        $arguments = "$prefix /Game/Maps/WorldStream -d3d12 -SaClock=$clock -SaWeather=0 -RenderOffscreen -windowed -ResX=$resX -ResY=$resY -ForceRes " +
            "-nosound -unattended -csvGpuStats `"-SaUserFiles=$userFiles`" $Extra -SaCamera=$eye -SaLookAt=$look -SaBootstrapCapture " +
            "-SaCaptureName=$capture $switch $console `"-SaContentRoot=$Content`" $gameDirArg " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
            "-SaBootstrapSmokeSeconds=$smoke `"-abslog=$log`""
        $before = @(if (Test-Path $csvDir) { Get-ChildItem $csvDir -Filter *.csv | ForEach-Object FullName })
        $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if (-not $process.WaitForExit(($smoke + 600) * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false; Write-Output "$name-$mode stopped" }
        $png = Get-ChildItem -Path $saved -Recurse -Filter "$capture.png" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
        if ($png) { Copy-Item $png.FullName (Join-Path $outDir "$name-$mode.png") -Force } else { Write-Output "$name-$mode`: no frame" }
        $csv = Get-ChildItem $csvDir -Filter *.csv -ErrorAction SilentlyContinue | Where-Object { $before -notcontains $_.FullName } |
            Sort-Object LastWriteTime | Select-Object -Last 1
        if ($csv) { Copy-Item $csv.FullName (Join-Path $outDir "$name-$mode.csv") -Force } else { Write-Output "$name-$mode`: no CSV" }
    }
}
& python (Join-Path $PSScriptRoot 'slod_frames_report.py') $outDir | Tee-Object (Join-Path $outDir 'report.txt')
