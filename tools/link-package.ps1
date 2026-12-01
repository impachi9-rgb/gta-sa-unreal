# Makes build\<Name>\Windows in this checkout a package of the main checkout's build\package-play
# with this checkout's game binary: every file is a hard link to the main package (same volume,
# no copy), except Windows\SaUnreal\Binaries\Win64\SaUnreal.exe (and .pdb), which are copied from
# this checkout's Binaries\Win64 (tools\build-game.ps1). The folder goes with the worktree; the
# main package is only read. Run the inner executable with -RenderOffscreen.
#
#   tools\link-package.ps1 [-Name package-check] [-Main "<main checkout>\build\package-play"]
param(
    [string]$Name = 'package-check',
    [string]$Main = (Join-Path (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT) 'build\package-play')
)
$root = Split-Path -Parent $PSScriptRoot
$target = Join-Path $root "build\$Name"
$built = Join-Path $root 'Binaries\Win64\SaUnreal.exe'
if (-not (Test-Path -LiteralPath $built)) { Write-Output "no $built (tools\build-game.ps1)"; exit 2 }
if (-not (Test-Path -LiteralPath (Join-Path $Main 'Windows'))) { Write-Output "no package at $Main"; exit 2 }
$source = (Resolve-Path -LiteralPath $Main).Path
$inner = 'Windows\SaUnreal\Binaries\Win64\SaUnreal'
$linked = 0
foreach ($file in Get-ChildItem -LiteralPath $source -Recurse -File) {
    $relative = $file.FullName.Substring($source.Length + 1)
    $destination = Join-Path $target $relative
    if ($relative -like "$inner.exe" -or $relative -like "$inner.pdb") { continue }
    if (Test-Path -LiteralPath $destination) { continue }
    New-Item -ItemType Directory -Force (Split-Path $destination) | Out-Null
    New-Item -ItemType HardLink -Path $destination -Target $file.FullName | Out-Null
    $linked++
}
$exe = Join-Path $target "$inner.exe"
New-Item -ItemType Directory -Force (Split-Path $exe) | Out-Null
Copy-Item -LiteralPath $built $exe -Force
Copy-Item -LiteralPath ([IO.Path]::ChangeExtension($built, '.pdb')) ([IO.Path]::ChangeExtension($exe, '.pdb')) -Force -ErrorAction SilentlyContinue
Write-Output "$linked files linked from $source; game binary $exe ($((Get-Item $built).LastWriteTime))"
