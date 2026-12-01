# Profile-guided optimisation of the Shipping game binary with MSVC's PGO, through
# UnrealBuildTool's -PGOProfile / -PGOOptimize (docs/notes/shipping.ru.md):
#
#   1. tools\package.ps1 -Shipping -PGOProfile: an instrumented binary (/GL, /GENPROFILE; it brings
#      pgort140.dll and pgosweep.exe) staged into build\package-ship over the pak already there;
#   2. tools\perf_routes.ps1 -Pgo over the training routes (fly, park, drive, gunfight, crowd,
#      cutscene): each run writes SaUnreal-Win64-Shipping!N.pgc beside the exe when it exits
#      (FWindowsPlatformMisc::RequestExitWithStatus -> PGO_WriteFile -> pgosweep);
#   3. the .pgd of step 1 and the .pgc files go to the main checkout's Build\Windows\PGO (kept,
#      ignored by Git: they are derived from the user's content) and are copied to
#      Platforms\Windows\Build\PGO of the checkout that builds, where UnrealBuildTool reads them;
#   4. tools\package.ps1 -Shipping -PGOOptimize: the optimised binary (/USEPROFILE) staged into
#      build\package-ship.
#
#   tools\pgo.ps1                       the whole loop
#   tools\pgo.ps1 -Step optimize        only step 3-4 with the profiles already kept
#   -Routes fly,park -Runs 2            other training routes or more runs
# The profile fits only the code it was made from: after code changes run the whole loop again
# (UnrealBuildTool warns and builds without PGO when the link arguments changed; MSVC drops the
# profile of functions whose code changed). Needs a Shipping package first (tools\package.ps1 -Shipping).
param(
    [ValidateSet('all', 'optimize')][string]$Step = 'all',
    [string[]]$Routes = @('fly', 'park', 'drive', 'gunfight', 'crowd', 'cutscene'),
    [int]$Runs = 1
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
$package = Join-Path $main 'build\package-ship'
$bin = Join-Path $package 'Windows\SaUnreal\Binaries\Win64'
$exe = Join-Path $bin 'SaUnreal-Win64-Shipping.exe'
$store = Join-Path $main 'Build\Windows\PGO'
$ubtDir = Join-Path $root 'Platforms\Windows\Build\PGO'
$prefix = 'SaUnreal-Win64-Shipping'
if (-not (Test-Path (Join-Path $package 'Windows\SaUnreal\Content\Paks\SaUnreal-Windows.utoc'))) {
    throw "no Shipping package in ${package}: run tools\package.ps1 -Shipping first"
}
$times = [ordered]@{}
if ($Step -eq 'all') {
    $t = Get-Date
    & (Join-Path $PSScriptRoot 'package.ps1') -Shipping -PGOProfile -SkipPak
    if ($LASTEXITCODE -ne 0) { throw 'the instrumented build failed' }
    $times['instrumented build'] = (Get-Date) - $t
    if (-not (Test-Path (Join-Path $bin 'pgort140.dll'))) { throw "no pgort140.dll beside ${exe}: not an instrumented package" }
    Remove-Item (Join-Path $bin '*.pgc') -Force -ErrorAction SilentlyContinue
    $t = Get-Date
    & (Join-Path $PSScriptRoot 'perf_routes.ps1') -Game $exe -Label pgo-train -Routes $Routes -Runs $Runs -Pgo
    $times['training runs'] = (Get-Date) - $t
    $pgc = @(Get-ChildItem $bin -Filter '*.pgc')
    if (-not $pgc) { throw "no .pgc beside ${exe}: the runs did not exit through RequestExit" }
    $pgd = Join-Path $root "Binaries\Win64\$prefix.pgd"
    if (-not (Test-Path $pgd)) { throw "no $pgd from the instrumented link" }
    if (Test-Path $store) { Remove-Item -Recurse -Force $store }
    New-Item -ItemType Directory -Force $store | Out-Null
    Copy-Item $pgd $store
    $pgc | Move-Item -Destination $store
    Write-Output ("profiles: {0} .pgc, {1:N0} MB in {2}" -f $pgc.Count,
        ((Get-ChildItem $store | Measure-Object Length -Sum).Sum / 1MB), $store)
}
if (-not (Test-Path (Join-Path $store "$prefix.pgd"))) { throw "no kept profile in $store" }
if (Test-Path $ubtDir) { Remove-Item -Recurse -Force $ubtDir }
New-Item -ItemType Directory -Force $ubtDir | Out-Null
Copy-Item (Join-Path $store '*') $ubtDir
$t = Get-Date
& (Join-Path $PSScriptRoot 'package.ps1') -Shipping -PGOOptimize -SkipPak
if ($LASTEXITCODE -ne 0) { throw 'the optimised build failed' }
$times['optimised build'] = (Get-Date) - $t
Remove-Item (Join-Path $bin 'pgort140.dll'), (Join-Path $bin 'pgosweep.exe') -Force -ErrorAction SilentlyContinue
foreach ($k in $times.Keys) { Write-Output ("{0}: {1:N1} min" -f $k, $times[$k].TotalMinutes) }
