# A/B frame time of several game binaries on the same scene, alternating (A B A B ...), in one
# package folder (a pool folder of tools\branch_package.ps1, so the firewall knows the path): each
# binary is copied over the folder's game binary before its run. Then
# tools\frame_profile_columns.py on all runs (bug 254: "measure before and after on the same route,
# repeat").
#
#   tools\perf_ab.ps1 -Package build\package-branch4 -Exes base=C:\x\base.exe,new=C:\x\new.exe -Runs 2
#   -Scene park (default: Glen Park at noon, CJ standing, traffic and peds, 60 s, 25 s warm-up)
#   -Scene fly  (the default flythrough, 150 s, 15 s warm-up)
#   -Scene lscentre (downtown Los Santos, Pershing Square at noon, the world preloaded, CJ standing
#               among traffic and peds, 60 s, 15 s warm-up: perf_routes.ps1's lscentre)
#   -Settings default runs with the graphics menu's defaults (an empty settings file) instead of the
#               user's SaUnrealGraphics.ini; -Settings <file> with that file.
#   -Extra adds game options to every run (e.g. -SaStencilShadowsSerial for an in-binary A/B).
# Runs go to build\frame-profile\ab-<scene>-<label>-<n> of this checkout. D3D12, 2560x1440, off screen.
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string[]]$Exes,
    [int]$Runs = 2,
    [ValidateSet('park', 'fly', 'lscentre')][string]$Scene = 'park',
    [string]$Settings = '',
    [string]$Extra = '',
    [string]$Match = 'SaUnreal/',
    [double]$Min = 0.03
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($Package)) {
    $common = (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
    $Package = Join-Path (Split-Path -Parent $common) $Package
}
$game = Join-Path $Package 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
if (-not (Test-Path $game)) { throw "no $game" }
$pairs = foreach ($e in $Exes) { $k, $v = $e -split '=', 2; [pscustomobject]@{ Label = $k; Path = $v } }
if ($Settings -eq 'default') {
    # A settings file that does not exist: every option at its default (SaGraphicsSettings.cpp).
    $Extra = "-SaGfxSettings=$env:TEMP\sa-perf-ab-default-settings.ini $Extra"
    Remove-Item "$env:TEMP\sa-perf-ab-default-settings.ini" -Force -ErrorAction SilentlyContinue
} elseif ($Settings) {
    $Extra = "`"-SaGfxSettings=$((Resolve-Path $Settings).Path)`" $Extra"
}
$tag = if ($Settings -eq 'default') { '-def' } elseif ($Settings) { '-set' } else { '' }
$captures = @()
for ($i = 1; $i -le $Runs; $i++) {
    # Alternate the order between rounds, so neither binary always runs first.
    $order = @($pairs)
    if ($i % 2 -eq 0) { [array]::Reverse($order) }
    foreach ($p in $order) {
        # The launcher returns before the game binary is closed: wait until it can be replaced.
        for ($try = 0; ; $try++) {
            try { Copy-Item $p.Path $game -Force -ErrorAction Stop; break }
            catch { if ($try -gt 60) { throw }; Start-Sleep -Seconds 5 }
        }
        if ((Get-FileHash $game).Hash -ne (Get-FileHash $p.Path).Hash) { throw "$game is not $($p.Path)" }
        $name = "ab-$Scene$tag-$($p.Label)-$i"
        if ($Scene -eq 'park') {
            & (Join-Path $PSScriptRoot 'run_frame_profile.ps1') -Name $name -Path play -Seconds 60 -Warmup 25 -Rhi d3d12 -Game $game `
                -Extra "-SaNoScripts -SaPedAt=1960,-1190,0 $Extra" | Select-String 'exit code|Frame time' | ForEach-Object { $_.Line }
        } elseif ($Scene -eq 'lscentre') {
            & (Join-Path $PSScriptRoot 'run_frame_profile.ps1') -Name $name -Path play -Seconds 60 -Warmup 15 -Rhi d3d12 -Game $game `
                -Extra "-SaNoScripts -SaPreload -SaPedAt=1480,-1730,0 $Extra" | Select-String 'exit code|Frame time' | ForEach-Object { $_.Line }
        } else {
            & (Join-Path $PSScriptRoot 'run_frame_profile.ps1') -Name $name -Path fly -Seconds 150 -Warmup 15 -Rhi d3d12 -Game $game `
                -Extra $Extra | Select-String 'exit code|Frame time' | ForEach-Object { $_.Line }
        }
        $captures += Join-Path $root "build\frame-profile\$name\profile.csv"
    }
}
$warmup = if ($Scene -eq 'park') { 25 } else { 15 }
python (Join-Path $PSScriptRoot 'frame_profile_columns.py') @captures --warmup $warmup --match $Match --min $Min
