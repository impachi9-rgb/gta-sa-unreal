# Frees the disk after merges: removes the build slots (..\sa-unreal-builds\<branch>, see
# tools\build_branch.ps1) and the session worktrees (.claude\worktrees\*) whose branch is merged
# into main. A worktree with uncommitted changes (other than build output) is kept, and so is one
# a running session still holds open (git reports "Permission denied"). The seed slot stays.
#
#   tools\cleanup_merged.ps1           remove and report
#   tools\cleanup_merged.ps1 -WhatIf   only report
#
# Each slot or worktree is 2-5 GB; the coordinator runs this after every batch of merges.
#   tools\cleanup_merged.ps1 -Keep a,b keep these branches (a session still working on a merged branch)
#
# A merged branch is not proof that its session is done: the coordinator merges intermediate
# reports. A worktree whose git index or HEAD changed in the last -ActiveHours hours is kept.
param([switch]$WhatIf, [string[]]$Keep = @(), [double]$ActiveHours = 6)
$ErrorActionPreference = 'Continue'
$here = Split-Path -Parent $PSScriptRoot
$common = (git -C $here rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common
$builds = Join-Path (Split-Path -Parent $repo) 'sa-unreal-builds'
$drive = (Get-Item -LiteralPath $repo).PSDrive
$before = $drive.Free

function IsMerged([string]$ref) {
    if (-not $ref) { return $false }
    git -C $repo merge-base --is-ancestor $ref main 2>$null
    return $LASTEXITCODE -eq 0
}

# Session worktrees. A branch whose worktree is kept keeps its build slot too (its session may
# still be building).
$keptRefs = @{}
$trees = Join-Path $repo '.claude\worktrees'
if (Test-Path -LiteralPath $trees) {
    foreach ($tree in Get-ChildItem -LiteralPath $trees -Directory) {
        # A folder without its own .git is what a removed worktree leaves behind (git would answer
        # for the main checkout around it). Empty or small ones go; a big one is only reported.
        if (-not (Test-Path -LiteralPath (Join-Path $tree.FullName '.git'))) {
            $bytes = (Get-ChildItem -LiteralPath $tree.FullName -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum
            if ($bytes -gt 50MB) { Write-Output ("kept folder {0} (not a worktree, {1:N1} GB: look at it)" -f $tree.Name, ($bytes / 1GB)); continue }
            if ($WhatIf) { Write-Output "would remove leftover folder $($tree.Name)"; continue }
            Remove-Item -LiteralPath $tree.FullName -Recurse -Force -ErrorAction SilentlyContinue
            Write-Output "removed leftover folder $($tree.Name) (not a worktree)"
            continue
        }
        $ref =(git -C $tree.FullName symbolic-ref -q --short HEAD 2>$null)
        if (-not $ref) { $ref = (git -C $tree.FullName rev-parse HEAD 2>$null) }
        $dirty = @(git -C $tree.FullName status --porcelain 2>$null |
            Where-Object { $_ -notmatch '^\?\? (build|Binaries|Intermediate|Saved|DerivedDataCache)/' })
        # A session that has just started sits at main with no commits of its own: keep it.
        if ((git -C $tree.FullName rev-parse HEAD 2>$null) -eq (git -C $repo rev-parse main)) { $keptRefs[$ref] = $true; Write-Output "kept worktree $($tree.Name) (at main, a new session)"; continue }
        if (-not (IsMerged $ref)) { $keptRefs[$ref] = $true; Write-Output "kept worktree $($tree.Name) ($ref not merged)"; continue }
        if ($Keep -contains $ref) { $keptRefs[$ref] = $true; Write-Output "kept worktree $($tree.Name) (-Keep)"; continue }
        # The worktree's own git dir: its index and HEAD log change with every commit, merge or add.
        $gitDir = (git -C $tree.FullName rev-parse --absolute-git-dir 2>$null)
        $touched = @('index', 'logs\HEAD') | ForEach-Object { Join-Path "$gitDir" $_ } |
            Where-Object { Test-Path -LiteralPath $_ } | ForEach-Object { (Get-Item -LiteralPath $_).LastWriteTime } |
            Sort-Object -Descending | Select-Object -First 1
        if ($touched -and ((Get-Date) - $touched).TotalHours -lt $ActiveHours) {
            $keptRefs[$ref] = $true
            Write-Output ("kept worktree {0} (active {1:N1} h ago; -ActiveHours)" -f $tree.Name, ((Get-Date) - $touched).TotalHours)
            continue
        }
        if ($dirty.Count -gt 0) { $keptRefs[$ref] = $true; Write-Output "kept worktree $($tree.Name) ($($dirty.Count) uncommitted changes)"; continue }
        if ($WhatIf) { Write-Output "would remove worktree $($tree.Name) ($ref)"; continue }
        & "$PSScriptRoot\vendor_plugins_link.ps1" -Unlink $tree.FullName   # never delete through it
        $out = git -C $repo worktree remove --force $tree.FullName 2>&1
        if ($out -match 'Permission denied') { $keptRefs[$ref] = $true; Write-Output "kept worktree $($tree.Name) (in use by a session)" }
        else { Write-Output "removed worktree $($tree.Name) ($ref)" }
    }
}
# Build slots: a detached checkout per branch; the slot name is the branch with / replaced by -.
$branches = @{}
git -C $repo for-each-ref --format='%(refname:short)' refs/heads | ForEach-Object { $branches[($_ -replace '[\\/:*?"<>|]', '-')] = $_ }
if (Test-Path -LiteralPath $builds) {
    foreach ($slot in Get-ChildItem -LiteralPath $builds -Directory) {
        if ($slot.Name -eq '_seed') { continue }
        $branch = $branches[$slot.Name]
        $commit = (git -C $slot.FullName rev-parse HEAD 2>$null)
        if (-not $branch -and -not (IsMerged $commit)) { Write-Output "kept slot $($slot.Name) (no branch, commit not in main)"; continue }
        if ($branch -and $keptRefs[$branch]) { Write-Output "kept slot $($slot.Name) (its worktree is kept)"; continue }
        if ($branch -and -not (IsMerged $branch)) { Write-Output "kept slot $($slot.Name) (not merged)"; continue }
        if ($WhatIf) { Write-Output "would remove slot $($slot.Name)"; continue }
        & "$PSScriptRoot\vendor_plugins_link.ps1" -Unlink $slot.FullName   # never delete through it
        git -C $repo worktree remove --force $slot.FullName 2>&1 | Out-Null
        Write-Output "removed slot $($slot.Name)"
    }
}

git -C $repo worktree prune
$drive = (Get-Item -LiteralPath $repo).PSDrive
Write-Output ("{0}: {1:N1} GB free (was {2:N1} GB)" -f $drive.Name, ($drive.Free / 1GB), ($before / 1GB))
