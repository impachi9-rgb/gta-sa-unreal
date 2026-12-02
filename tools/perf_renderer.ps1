# Forward + MSAA against deferred + TAA/TSR/SMAA on the same routes (docs/notes/deferred-vs-forward.ru.md,
# docs/adr/0156-deferred-package.ru.md): tools\perf_routes.ps1 once per configuration, each on the
# package it needs, then tools\perf_renderer_report.py over all of them. Off screen
# (-RenderOffscreen), D3D12, 2560x1440, Normal priority, one game at a time (the GPU lock of
# perf_routes.ps1), the user's sa_unreal.set (draw distance) for every configuration alike.
#
#   tools\package.ps1 -Full                       the forward package (build\package-play)
#   tools\package.ps1 -Renderer Deferred -Full    the deferred package (build\package-deferred)
#   tools\perf_renderer.ps1                       the default set below: 15 configurations x 5 routes,
#                                                 ~12 min per configuration, ~3 h
#   tools\perf_renderer.ps1 -Configs fwd-msaa4,def-taa,def-tsr -Runs 3              the key three again
#   tools\perf_renderer.ps1 -Configs fwd-msaa4,def-taa -Routes lscentre -Runs 1     a quick check
#   tools\perf_renderer.ps1 -Scales 85,77,67,58,50                                   every scale of ADR 0153
#   tools\perf_renderer.ps1 -ReportOnly           the report again from the runs already there
#
# Configurations (fwd-* run build\package-play, def-* build\package-deferred):
#   fwd-msaa4    the default: forward, MSAA 4x (forced: r.MSAACount=4 from [ConsoleVariables], above the
#                menu's level, so the player's antialiasing setting does not change the number)
#   fwd-taa      forward, TAA (F10 aa:taa): the renderer's cost without MSAA's
#   fwd-tsr      forward, TSR at 100 % (F10 upscaler:tsr)
#   def-taa      deferred, TAA (the deferred profile's default)
#   def-tsr      deferred, TSR at 100 %
#   def-smaa     deferred, SMAA (r.AntiAliasingMethod=5; not in F10 yet): no history, no ghosting
#   def-noaa     deferred without anti-aliasing: the floor of the deferred frame
#   def-sm5-taa  deferred, TAA, D3D12 held at SM5 (D3DRHIPreference): SM6 against SM5 on the same cook
#   fwd-<s>spatial / fwd-<s>tsr / def-<s>taa / def-<s>tsr   render scale <s> % (ADR 0153): MSAA then a
#                spatial upscale, TSR; in deferred "spatial" keeps TAA, which then upscales temporally (TAAU)
# Each run's JSON says what it actually rendered with ("rendering": renderer, feature level, AA method,
# screen percentage); the report flags a run whose renderer or method is not the configuration's.
#
# Output: build\perf-routes\<Prefix>-<config>\ and build\perf-routes\<Prefix>-report.md (frame mean and
# p99, GPU p50/p99, render thread p50/p99, draw calls, primitives, peak video memory, per route, mean of
# the runs), plus the packages' sizes (paks, shader archives, PSO caches) for the cost of two renderers.
param(
    [string]$Forward = 'build\package-play',
    [string]$Deferred = 'build\package-deferred',
    # Streaming routes and scenes of the bench set, plus crowd: 24 peds whose shadows are scene captures
    # (SaBootstrapPedShadows.cpp), each a whole render of the scene in the renderer under test.
    [string[]]$Routes = @('lscentre', 'fastdrive', 'flight', 'turn', 'crowd'),
    [string[]]$Configs = @('fwd-msaa4', 'fwd-taa', 'fwd-tsr', 'def-taa', 'def-tsr', 'def-smaa', 'def-sm5-taa'),
    [int[]]$Scales = @(67, 50),
    [int]$Runs = 1,
    [string]$Prefix = 'renderer',
    [switch]$ReportOnly
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
function Resolve-Package([string]$path) { if ([IO.Path]::IsPathRooted($path)) { $path } else { Join-Path $main $path } }
$packages = @{ fwd = (Resolve-Package $Forward); def = (Resolve-Package $Deferred) }

$known = [ordered]@{
    'fwd-msaa4'   = '-ini:Engine:[ConsoleVariables]:r.MSAACount=4'
    'fwd-taa'     = '-SaGfx=aa:taa'
    'fwd-tsr'     = '-SaGfx=upscaler:tsr'
    'def-taa'     = ''
    'def-tsr'     = '-SaGfx=upscaler:tsr'
    'def-smaa'    = '-ini:Engine:[ConsoleVariables]:r.AntiAliasingMethod=5'
    'def-noaa'    = '-ini:Engine:[ConsoleVariables]:r.AntiAliasingMethod=0'
    'def-sm5-taa' = '-ini:GameUserSettings:[D3DRHIPreference]:PreferredFeatureLevel=sm5'
}
foreach ($s in $Scales) {
    if ($s -notin 85, 77, 67, 58, 50) { throw "scale $s is not one of ADR 0153's (85, 77, 67, 58, 50)" }
    $known["fwd-${s}spatial"] = "-SaGfx=scale:$s,upscaler:spatial -ini:Engine:[ConsoleVariables]:r.MSAACount=4"
    $known["fwd-${s}tsr"] = "-SaGfx=scale:$s,upscaler:tsr"
    $known["def-${s}taa"] = "-SaGfx=scale:$s,upscaler:spatial"
    $known["def-${s}tsr"] = "-SaGfx=scale:$s,upscaler:tsr"
}
$Configs = @($Configs | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
# The scaled configurations join the set unless the caller named configurations of their own.
if (-not $PSBoundParameters.ContainsKey('Configs')) {
    $Configs += @($Scales | ForEach-Object { "fwd-${_}spatial", "fwd-${_}tsr", "def-${_}taa", "def-${_}tsr" })
}
foreach ($c in $Configs) { if (-not $known.Contains($c)) { throw "unknown configuration $c (known: $($known.Keys -join ', '))" } }
$Routes = @($Routes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

# The inner game (the launcher's own arguments do not reach it): tools\perf_routes.ps1 adds the
# deferred profile from the package's renderer.txt (tools\renderer_args.ps1 -Game).
function Get-Game([string]$kind) {
    $package = $packages[$kind]
    $game = Join-Path $package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
    if (-not (Test-Path $game)) { throw "no game at $game (tools\package.ps1$(if ($kind -eq 'def') { ' -Renderer Deferred' }) -Full)" }
    $marker = Join-Path $package 'renderer.txt'
    $isDeferred = (Test-Path $marker) -and ((Get-Content $marker -Raw).Trim() -eq 'Deferred')
    if ($isDeferred -ne ($kind -eq 'def')) { throw "$package is not a $(if ($kind -eq 'def') { 'deferred' } else { 'forward' }) package (renderer.txt)" }
    return $game
}

$folders = @()
foreach ($c in $Configs) {
    $folder = Join-Path $main "build\perf-routes\$Prefix-$c"
    $folders += $folder
    if ($ReportOnly) { continue }
    $game = Get-Game ($c.Substring(0, 3))
    Write-Output "== $c ($game) $($known[$c])"
    & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label "$Prefix-$c" -Routes $Routes -Runs $Runs -Extra $known[$c]
}

# What the second renderer costs on disk: paks, shader archives per format, bundled PSO caches.
function Get-Sizes([string]$kind, [string]$cook) {
    $package = $packages[$kind]
    $paks = Join-Path $package 'Windows\SaUnreal\Content\Paks'
    $sum = { param($items) [math]::Round((($items | Measure-Object Length -Sum).Sum) / 1MB, 1) }
    $shaders = @(Get-ChildItem $cook -Recurse -Filter 'ShaderArchive-*.ushaderbytecode' -ErrorAction SilentlyContinue)
    $pso = @(Get-ChildItem $cook -Recurse -Filter '*.stable.upipelinecache' -ErrorAction SilentlyContinue)
    [ordered]@{
        package      = $package
        paks_mb      = & $sum @(Get-ChildItem $paks -File -ErrorAction SilentlyContinue)
        package_mb   = & $sum @(Get-ChildItem $package -Recurse -File -ErrorAction SilentlyContinue)
        # The cook keeps each archive twice (Content and Metadata): one entry per name.
        shaders      = @($shaders | Group-Object Name | ForEach-Object { [ordered]@{ name = $_.Name; mb = [math]::Round($_.Group[0].Length / 1MB, 1) } })
        pso_caches   = @($pso | Group-Object Name | ForEach-Object { [ordered]@{ name = $_.Name; kb = [math]::Round($_.Group[0].Length / 1KB, 0) } })
    }
}
$sizes = [ordered]@{
    forward  = Get-Sizes 'fwd' (Join-Path $main 'Saved\Cooked\Windows')
    deferred = Get-Sizes 'def' (Join-Path $main 'build\cook-deferred\Windows')
}
# The cook times the last packages logged (tools\package.ps1: build\package.log, build\package-deferred.log).
foreach ($k in 'forward', 'deferred') {
    $log = Join-Path $main $(if ($k -eq 'forward') { 'build\package.log' } else { 'build\package-deferred.log' })
    $sizes[$k]['cook_log'] = @(if (Test-Path $log) { Select-String -Path $log -Pattern 'Cook by the book total time|Took [0-9.,]+s to run UnrealEditor-Cmd' | ForEach-Object { $_.Line.Trim() } })
}
$sizesFile = Join-Path $main "build\perf-routes\$Prefix-sizes.json"
New-Item -ItemType Directory -Force (Split-Path $sizesFile) | Out-Null
$sizes | ConvertTo-Json -Depth 5 | Set-Content $sizesFile -Encoding utf8

python (Join-Path $PSScriptRoot 'perf_renderer_report.py') @folders --prefix $Prefix --sizes $sizesFile --markdown (Join-Path $main "build\perf-routes\$Prefix-report.md")
