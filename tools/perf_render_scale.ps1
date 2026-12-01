# Frame and GPU times of the render scale and upscaler options (docs/adr/0153-render-scale.ru.md):
# tools\perf_routes.ps1 once per configuration of the F10 options, then tools\perf_routes_report.py
# over all of them (the first configuration is the reference of "mean vs first"). Off screen,
# 2560x1440, D3D12, the GPU lock (perf_routes.ps1).
#
#   tools\perf_render_scale.ps1 -Game build\package-branch6\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe
#   tools\perf_render_scale.ps1 -Game <exe> -Routes bench -Configs 100msaa,67tsr
#
# Output: build\perf-routes\scale-<config>\ and build\perf-routes\scale-report.md.
param(
    [Parameter(Mandatory)][string]$Game,
    [string[]]$Routes = @('lscentre', 'fastdrive'),
    [string[]]$Configs = @('100msaa', '100tsr', '67spatial', '67tsr', '50spatial', '50tsr'),
    [string]$Prefix = 'scale'
)
$ErrorActionPreference = 'Stop'
# -SaGfx per configuration: the scale in per cent, then "msaa" (the default: no -SaGfx),
# "spatial" (the anti-aliasing option kept, upscaled after it) or "tsr".
$known = [ordered]@{
    '100msaa'   = ''
    '100tsr'    = '-SaGfx=upscaler:tsr'
    '77spatial' = '-SaGfx=scale:77,upscaler:spatial'
    '77tsr'     = '-SaGfx=scale:77,upscaler:tsr'
    '67spatial' = '-SaGfx=scale:67,upscaler:spatial'
    '67tsr'     = '-SaGfx=scale:67,upscaler:tsr'
    '50spatial' = '-SaGfx=scale:50,upscaler:spatial'
    '50tsr'     = '-SaGfx=scale:50,upscaler:tsr'
    'auto60'    = '-SaGfx=scale:auto60fps'
}
$Configs = @($Configs | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
foreach ($c in $Configs) { if (-not $known.Contains($c)) { throw "unknown configuration $c (known: $($known.Keys -join ', '))" } }
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
$folders = @()
foreach ($c in $Configs) {
    & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $Game -Label "$Prefix-$c" -Routes $Routes -Extra $known[$c]
    $folders += Join-Path $main "build\perf-routes\$Prefix-$c"
}
python (Join-Path $PSScriptRoot 'perf_routes_report.py') @folders --markdown (Join-Path $main "build\perf-routes\$Prefix-report.md")
