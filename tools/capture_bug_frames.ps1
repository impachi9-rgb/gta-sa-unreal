# Takes the original's frames of tools/original_frames_shots.txt (or -ShotFile) with
# tools\capture_original.ps1, one game start for all groups, and writes group "bug N" to
# <main checkout>\build\original-frames\N\ (frames of the original are kept in the main checkout,
# AGENTS.md). Pairs with the port: tools\frame_pairs.py. The user's gta_sa.set is backed up and
# restored around all the groups (original_userfiles.ps1, bug 276).
#
#   tools\capture_bug_frames.ps1                 # every group
#   tools\capture_bug_frames.ps1 -Bugs 175,176   # some groups
param(
    [string]$ShotFile = (Join-Path $PSScriptRoot 'original_frames_shots.txt'),
    [string[]]$Bugs = @(),
    [string]$Out = '',
    [string]$Game = (& "$PSScriptRoot\sa_path.ps1" SA_ORIGINAL_DIR)
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'original_userfiles.ps1')
if (-not $Out) {
    # The main checkout is the first entry of "git worktree list".
    $main = ((git -C $PSScriptRoot worktree list --porcelain) | Select-Object -First 1) -replace '^worktree ', ''
    $Out = Join-Path $main 'build\original-frames'
}
$common = @()
$groups = [ordered]@{}
$current = $null
foreach ($line in Get-Content $ShotFile) {
    if (-not $line -or $line.StartsWith('#')) { continue }
    if ($line -match '^bug\s+(\S+)') { $current = $Matches[1]; $groups[$current] = @(); continue }
    if ($null -eq $current) { $common += $line } else { $groups[$current] += $line }
}
$selected = @($groups.Keys | Where-Object { $Bugs.Count -eq 0 -or $Bugs -contains $_ })
$running = Get-Process gta_sa -ErrorAction SilentlyContinue
if ($running) {
    Write-Output "another gta_sa.exe is running: waiting for it to exit"
    $running | Wait-Process
}
$guard = Start-OriginalGuard -Game $Game
try {
    for ($i = 0; $i -lt $selected.Count; $i++) {
        $bug = $selected[$i]
        $call = @{ Shots = @($common + $groups[$bug]); Out = (Join-Path $Out $bug); Game = $Game; NoGuard = $true }
        if ($i -gt 0) { $call.Reuse = $true }
        if ($i -lt $selected.Count - 1) { $call.KeepRunning = $true }
        Write-Output "bug $bug -> $($call.Out)"
        & (Join-Path $PSScriptRoot 'capture_original.ps1') @call
    }
} finally {
    Stop-OriginalGame $Game
    Complete-OriginalGuard $guard
}
