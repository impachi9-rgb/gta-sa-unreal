# Development vs Shipping vs Shipping+LTO vs Shipping+LTO+PGO on the same routes
# (docs/notes/shipping.ru.md): tools\perf_routes.ps1 for every binary, the binaries alternating
# (A B C D, then D C B A) so that none always runs first, then tools\perf_routes_report.py.
# A Shipping binary is copied over build\package-ship's game binary before its runs (one folder,
# one pak); a Development one runs from its own package folder.
#
#   tools\ship_compare.ps1 -Variants dev=build\package-branch4\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe,ship=build\ship-exes\ship\SaUnreal-Win64-Shipping.exe,lto=build\ship-exes\lto\SaUnreal-Win64-Shipping.exe,pgo=build\ship-exes\pgo\SaUnreal-Win64-Shipping.exe -Runs 2
#   -Routes fly,park   fewer routes; -Tag x   another set of report folders (build\perf-routes\<tag>-<label>)
# Relative paths are under the main checkout. A Shipping binary is recognised by its name.
param(
    [Parameter(Mandatory)][string[]]$Variants,
    [string[]]$Routes = @('fly', 'park', 'drive', 'gunfight', 'crowd', 'cutscene'),
    [int]$Runs = 2,
    [string]$Tag = 'cmp'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
$shipExe = Join-Path $main 'build\package-ship\Windows\SaUnreal\Binaries\Win64\SaUnreal-Win64-Shipping.exe'
$pairs = foreach ($v in ($Variants | ForEach-Object { $_ -split ',' } | Where-Object { $_ })) {
    $label, $path = $v -split '=', 2
    if (-not [IO.Path]::IsPathRooted($path)) { $path = Join-Path $main $path }
    if (-not (Test-Path $path)) { throw "no binary $path for $label" }
    [pscustomobject]@{ Label = $label; Path = $path; Shipping = ((Split-Path -Leaf $path) -like '*-Shipping.exe') }
}
# One run each per round; the report pools the rounds (each label's folder keeps <label>-<route>-<n>).
$keep = @{}
for ($i = 1; $i -le $Runs; $i++) {
    $order = @($pairs)
    if ($i % 2 -eq 0) { [array]::Reverse($order) }
    foreach ($p in $order) {
        $game = $p.Path
        if ($p.Shipping) {
            for ($try = 0; ; $try++) {
                try { Copy-Item $p.Path $shipExe -Force -ErrorAction Stop; break }
                catch { if ($try -gt 60) { throw }; Start-Sleep -Seconds 5 }
            }
            if ((Get-FileHash $shipExe).Hash -ne (Get-FileHash $p.Path).Hash) { throw "$shipExe is not $($p.Path)" }
            $game = $shipExe
        }
        $label = "$Tag-$($p.Label)"
        $folder = Join-Path $main "build\perf-routes\$label"
        # perf_routes.ps1 numbers its reports from 1: earlier rounds are moved aside and back.
        & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $game -Label $label -Routes $Routes -Runs 1
        foreach ($route in $Routes) {
            foreach ($ext in 'json', 'csv') {
                $from = Join-Path $folder "$label-$route-1.$ext"
                if (Test-Path $from) { Move-Item $from (Join-Path $folder "$label-$route-r$i.$ext") -Force }
            }
        }
        $keep[$label] = $folder
    }
}
# Rename the rounds to the report's <label>-<route>-<n> names.
foreach ($folder in $keep.Values) {
    Get-ChildItem $folder -File | Where-Object { $_.Name -match '-r(\d+)\.(json|csv)$' } |
        Rename-Item -NewName { $_.Name -replace '-r(\d+)\.(json|csv)$', '-$1.$2' } -Force
}
$folders = @($pairs | ForEach-Object { $keep["$Tag-$($_.Label)"] })
python (Join-Path $PSScriptRoot 'perf_routes_report.py') @folders --markdown (Join-Path $main "build\perf-routes\$Tag-report.md")
