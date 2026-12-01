# Stages build\package-play of this checkout (a feature worktree, which cannot package) from the
# main checkout's package: every file is a hard link to the main package's (no copy of the paks),
# except the game binary, which is this checkout's Binaries\Win64\SaUnreal.exe (tools\build-game.ps1).
# tools\run_scenarios.ps1 of this checkout then runs that binary off screen with the main
# package's cooked content. The main package is only read: the binary's link is removed before
# the copy, so the main package's file is never written through it; Saved folders are not linked.
#
#   tools\stage_worktree_package.ps1 [-Main <main checkout>]
param(
    [string]$Main = (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT)
)
$root = Split-Path -Parent $PSScriptRoot
$source = Join-Path $Main 'build\package-play'
$target = Join-Path $root 'build\package-play'
$built = Join-Path $root 'Binaries\Win64\SaUnreal.exe'
if ((Resolve-Path $root).Path -eq (Resolve-Path $Main).Path) { Write-Output 'this is the main checkout'; exit 2 }
if (-not (Test-Path (Join-Path $source 'Windows\SaUnreal.exe'))) { Write-Output "no package at $source"; exit 2 }
if (-not (Test-Path $built)) { Write-Output "no $built (tools\build-game.ps1)"; exit 2 }
if (Test-Path $target) { Remove-Item -Recurse -Force $target }
$count = 0
foreach ($file in Get-ChildItem -LiteralPath $source -Recurse -File) {
    $relative = $file.FullName.Substring($source.Length).TrimStart('\')
    # The game writes its Saved folders (configs, logs, saves): a link there would write the
    # main package's file. They start empty here.
    if ($relative -match '\\Saved\\') { continue }
    $link = Join-Path $target $relative
    New-Item -ItemType Directory -Force (Split-Path $link) | Out-Null
    New-Item -ItemType HardLink -Path $link -Target $file.FullName | Out-Null
    $count++
}
$binary = Join-Path $target 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
foreach ($pair in @(@($built, $binary), @([IO.Path]::ChangeExtension($built, '.pdb'), [IO.Path]::ChangeExtension($binary, '.pdb')))) {
    if (Test-Path $pair[1]) { Remove-Item -Force $pair[1] }
    if (Test-Path $pair[0]) { Copy-Item $pair[0] $pair[1] }
}
Write-Output "$count files linked from $source; game binary from $built"
