# Makes a package of a branch's game binary without packaging: one of a few fixed folders
# build\package-branch1..8 in the main checkout, the main package (build\package-play) mirrored by
# hard links (no copy of its 2-3 GB: the same drive) except its Saved folders, and the branch's
# SaUnreal.exe / .pdb from the build slot tools\build_branch.ps1 left
# (..\sa-unreal-builds\<branch>\Binaries\Win64) copied over the game binary. For off-screen
# measurements of a feature branch (colour_survey.ps1 -Package, run_scenarios); the content is
# main's cooked content, so a branch that changes Content/ or Config/ needs a real package instead.
#
# Why fixed folders: the development game listens on TCP 1985 (Unreal Trace's control socket,
# docs/notes/network-listen.ru.md), and Windows Firewall asks the user about every new exe path.
# A pool of eight paths reused by every branch asks at most eight times. A folder belongs to one
# branch at a time (its branch.txt); the branch's next call reuses it, -Remove frees it, and a
# folder whose branch is merged into main is taken over when no folder is free.
#
#   tools\branch_package.ps1                     the current branch, in its pool folder
#   tools\branch_package.ps1 -Branch agent/x
#   tools\branch_package.ps1 -Remove             free the branch's folder (the links only)
#   tools\branch_package.ps1 -Name x             build\package-x instead (a new exe path: the
#                                                firewall asks again)
param([string]$Branch = '', [string]$Name = '', [switch]$Remove)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $PSScriptRoot
$common = (git -C $here rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common
if (-not $Branch) { $Branch = (git -C $here rev-parse --abbrev-ref HEAD).Trim() }
$Branch = $Branch -replace '^refs/heads/', ''
$slotName = $Branch -replace '[\\/:*?"<>|]', '-'
$poolSize = 8
function Get-PoolOwner([string]$folder) {
    $file = Join-Path $folder 'branch.txt'
    if (Test-Path $file) { (Get-Content $file -Raw).Trim() } else { '' }
}
if (-not $Name) {
    $pool = @(1..$poolSize | ForEach-Object { Join-Path $repo "build\package-branch$_" })
    $own = @($pool | Where-Object { (Get-PoolOwner $_) -eq $Branch })
    if ($own) { $Name = Split-Path -Leaf $own[0] }
    elseif ($Remove) { Write-Output "no pool folder holds $Branch"; exit 0 }
    else {
        $free = @($pool | Where-Object { -not (Test-Path $_) -or -not (Get-PoolOwner $_) })
        if (-not $free) {
            # A folder whose branch is merged into main (or deleted) is free. Branches merged before
            # 2026-12-02 live in the private history (local branch archive-main), not in main's.
            $merged = @(git -C $repo branch --merged main --format '%(refname:short)')
            git -C $repo rev-parse --verify --quiet refs/heads/archive-main | Out-Null
            if ($LASTEXITCODE -eq 0) { $merged += @(git -C $repo branch --merged archive-main --format '%(refname:short)') }
            $free = @($pool | Where-Object {
                $owner = Get-PoolOwner $_
                git -C $repo rev-parse --verify --quiet "refs/heads/$owner" | Out-Null
                ($LASTEXITCODE -ne 0) -or ($merged -contains $owner)
            })
        }
        if (-not $free) {
            $owners = ($pool | ForEach-Object { "$(Split-Path -Leaf $_): $(Get-PoolOwner $_)" }) -join '; '
            throw "every pool folder is taken ($owners); free one with tools\branch_package.ps1 -Branch <branch> -Remove"
        }
        $Name = (Split-Path -Leaf $free[0]) -replace '^package-', ''
    }
    $Name = $Name -replace '^package-', ''
}
$source = Join-Path $repo 'build\package-play'
$target = Join-Path $repo "build\package-$Name"
if ($target -eq $source) { throw 'the target is package-play itself' }
if ($Remove) {
    if (Test-Path $target) { Remove-Item -Recurse -Force -Confirm:$false $target }
    Write-Output "removed $target"
    exit 0
}
$built = Join-Path (Split-Path -Parent $repo) "sa-unreal-builds\$slotName\Binaries\Win64\SaUnreal.exe"
if (-not (Test-Path $built)) { throw "no ${built}: run tools\build_branch.ps1 $Branch first" }
if (Test-Path $target) { Remove-Item -Recurse -Force -Confirm:$false $target }
$files = 0
Get-ChildItem -Path $source -Recurse -File | ForEach-Object {
    $relative = $_.FullName.Substring($source.Length + 1)
    if ($relative -match '(^|\\)Saved(\\|$)') { return }  # logs, screenshots, config the game writes
    $dest = Join-Path $target $relative
    New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
    New-Item -ItemType HardLink -Path $dest -Target $_.FullName | Out-Null
    $files++
}
# The game binary is copied, never written through a link into package-play.
$game = Join-Path $target 'Windows\SaUnreal\Binaries\Win64\SaUnreal.exe'
Remove-Item -Force -Confirm:$false $game
Copy-Item $built $game
$pdb = [IO.Path]::ChangeExtension($built, '.pdb')
$gamePdb = [IO.Path]::ChangeExtension($game, '.pdb')
if (Test-Path $gamePdb) { Remove-Item -Force -Confirm:$false $gamePdb }
if (Test-Path $pdb) { Copy-Item $pdb $gamePdb }
Set-Content -Path (Join-Path $target 'branch.txt') -Value $Branch -Encoding utf8
Write-Output "$target`: $files files linked, game binary from $built (branch $Branch)"
