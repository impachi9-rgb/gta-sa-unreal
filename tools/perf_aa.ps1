# The anti-aliasing methods and render scales of the graphics settings against each other on the same
# routes (docs/adr/0159-deferred-only.ru.md, docs/notes/upscalers.ru.md): tools\perf_routes.ps1 once
# per configuration on the one package, then tools\perf_aa_report.py over all of them. Off screen
# (-RenderOffscreen), D3D12, 2560x1440, Normal priority, one game at a time (the GPU lock of
# perf_routes.ps1), the user's sa_unreal.set (draw distance) for every configuration alike.
#
#   tools\perf_aa.ps1                                the default set below: 9 configurations x 5 routes,
#                                                    ~12 min per configuration, ~2 h
#   tools\perf_aa.ps1 -Configs tsr,taa,smaa -Runs 3  the default against its alternatives again
#   tools\perf_aa.ps1 -Configs tsr,taa -Routes lscentre
#   tools\perf_aa.ps1 -Scales 85,77,67,58,50         every scale of ADR 0153
#   tools\perf_aa.ps1 -ReportOnly                    the report again from the runs already there
#
# Configurations (F10's values through -SaGfx, GraphicsSettingsCatalog.cpp):
#   tsr      TSR at 100 %, the modern default (the reference of the report)
#   taa      TAA
#   smaa     SMAA: no history, no ghosting
#   fxaa     FXAA
#   noaa     no anti-aliasing (F10 "Game menu" with the menu's level off): the floor of the frame
#   dlaa     DLAA (NVIDIA's plugin, docs/notes/upscalers.ru.md; skipped by the game without it)
#   <s>tsr / <s>taa / <s>spatial   render scale <s> % (ADR 0153): TSR, TAA's own upscale (TAAU), and
#            a spatial upscale after TAA (r.TemporalAA.Upsampling 0)
# Each run's JSON says what it actually rendered with ("rendering": RHI, feature level, AA method,
# screen percentage); the report flags a run whose method or scale is not the configuration's.
#
# Output: build\perf-routes\<Prefix>-<config>\ and build\perf-routes\<Prefix>-report.md (frame mean and
# p99, GPU p50/p99, render thread p50/p99, draw calls, primitives, peak video memory, per route, mean of
# the runs).
param(
    [string]$Package = 'build\package-play',
    # Streaming routes and scenes of the bench set, plus crowd: 24 peds whose shadows are scene captures
    # (SaBootstrapPedShadows.cpp), each a whole render of the scene.
    [string[]]$Routes = @('lscentre', 'fastdrive', 'flight', 'turn', 'crowd'),
    [string[]]$Configs = @('tsr', 'taa', 'smaa', 'fxaa', 'noaa'),
    [int[]]$Scales = @(67, 50),
    [int]$Runs = 1,
    [string]$Prefix = 'aa',
    [switch]$ReportOnly
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
if (-not [IO.Path]::IsPathRooted($Package)) { $Package = Join-Path $main $Package }

$known = [ordered]@{
    'tsr'  = '-SaGfx=aa:tsr'
    'taa'  = '-SaGfx=aa:taa'
    'smaa' = '-SaGfx=aa:smaa'
    'fxaa' = '-SaGfx=aa:fxaa'
    # F10's "Game menu" would follow the menu level of the user's sa_unreal.set; the -ini: console
    # variable outranks the graphics settings' game override and pins the method to none.
    'noaa'= '-ini:Engine:[ConsoleVariables]:r.AntiAliasingMethod=0'
    'dlaa' = '-SaGfx=aa:dlaa'
}
foreach ($s in $Scales) {
    if ($s -notin 85, 77, 67, 58, 50) { throw "scale $s is not one of ADR 0153's (85, 77, 67, 58, 50)" }
    $known["${s}tsr"] = "-SaGfx=scale:$s,aa:tsr,upscaler:auto"
    $known["${s}taa"] = "-SaGfx=scale:$s,aa:taa,upscaler:auto"
    $known["${s}spatial"] = "-SaGfx=scale:$s,aa:taa,upscaler:spatial"
}
$Configs = @($Configs | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
# The scaled configurations join the set unless the caller named configurations of their own.
if (-not $PSBoundParameters.ContainsKey('Configs')) {
    $Configs += @($Scales | ForEach-Object { "${_}tsr", "${_}taa" })
}
foreach ($c in $Configs) { if (-not $known.Contains($c)) { throw "unknown configuration $c (known: $($known.Keys -join ', '))" } }
$Routes = @($Routes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
if (-not $ReportOnly -and -not (Test-Path $game)) { throw "no game at $game (tools\package.ps1 -Full)" }
$folders = @()
foreach ($c in $Configs) {
    $folder = Join-Path $main "build\perf-routes\$Prefix-$c"
    $folders += $folder
    if ($ReportOnly) { continue }
    Write-Output "== $c $($known[$c])"
    & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label "$Prefix-$c" -Routes $Routes -Runs $Runs -Extra $known[$c]
}

python (Join-Path $PSScriptRoot 'perf_aa_report.py') @folders --prefix $Prefix --markdown (Join-Path $main "build\perf-routes\$Prefix-report.md")
