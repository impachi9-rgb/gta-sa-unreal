# Keeps the clean original (SA_ORIGINAL_DIR, tools/sa_path.ps1) away from the user's own game (bug 276).
# Dot-sourced by every script that starts the original:
#
#   . (Join-Path $PSScriptRoot 'original_userfiles.ps1')
#   $guard = Start-OriginalGuard -Game $Game     # before the game starts
#   ...
#   Stop-OriginalGame -Game $Game                # stops only the gta_sa.exe of $Game
#   Complete-OriginalGuard $guard                # after it exited
#
# 1. FrameCapture.asi (tools/frame-capture) redirects the original's user files (settings, saves,
#    gallery) to <game>\userfiles; Start-OriginalGuard installs the current build of it, so the
#    redirection is in place whichever plugin the script itself needs. The first time it seeds
#    <game>\userfiles with copies of the user's saves and gta_sa.set (read, never changed).
# 2. A second guard: the user's Documents\GTA San Andreas User Files\gta_sa.set is copied before
#    the start and, if its hash changed by the end while no other gta_sa.exe runs, copied back
#    and checked again. If a gta_sa.exe from another folder (the user's game) runs at the end, a
#    change is the user's own and is left alone, with a warning.

$script:SaUserFilesDir = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'GTA San Andreas User Files'

# The scripts write into the original's folder (scripts\, userfiles\, frame_capture.txt): it must
# be a copy of its own, never the installation step 0 reads (SA_GAME_DIR), and it needs an ASI
# loader, whose plugins live in scripts\ (docs/visual-checks.md, "Frames of the original").
function Assert-OriginalCopy([string]$Game) {
    if (-not $Game -or -not (Test-Path (Join-Path $Game 'gta_sa.exe'))) {
        throw "No gta_sa.exe in '$Game': set SA_ORIGINAL_DIR to your separate copy of the original (docs/visual-checks.md)."
    }
    $gameDir = & (Join-Path $PSScriptRoot 'sa_path.ps1') SA_GAME_DIR -Optional
    if ($gameDir -and (Test-Path $gameDir) -and
            (Resolve-Path $Game).Path.TrimEnd('\') -eq (Resolve-Path $gameDir).Path.TrimEnd('\')) {
        throw "'$Game' is SA_GAME_DIR, the read-only installation step 0 reads. Frames of the original need a separate copy that may be modified (docs/visual-checks.md)."
    }
    if (-not (Test-Path (Join-Path $Game 'scripts'))) {
        throw "No scripts folder in '$Game': install an ASI loader there first (docs/visual-checks.md, 'Frames of the original')."
    }
}

function Get-OriginalProcess([string]$Game) {
    $prefix = (Resolve-Path $Game).Path.TrimEnd('\') + '\'
    @(Get-Process gta_sa -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase) })
}

function Get-ForeignGameProcess([string]$Game) {
    $own = @(Get-OriginalProcess $Game | ForEach-Object Id)
    @(Get-Process gta_sa -ErrorAction SilentlyContinue | Where-Object { $own -notcontains $_.Id })
}

function Stop-OriginalGame([string]$Game) {
    $own = Get-OriginalProcess $Game
    if ($own.Count -gt 0) {
        $own | Stop-Process -Force -Confirm:$false -ErrorAction SilentlyContinue
        $own | Wait-Process -Timeout 30 -ErrorAction SilentlyContinue
    }
}

function Start-OriginalGuard([string]$Game) {
    Assert-OriginalCopy $Game
    $root = Split-Path -Parent $PSScriptRoot
    $asi = Join-Path $root 'build\frame-capture\FrameCapture.asi'
    if (-not (Test-Path $asi)) { & (Join-Path $PSScriptRoot 'frame-capture\build.ps1') | Out-Null }
    $installed = Join-Path $Game 'scripts\FrameCapture.asi'
    if (-not (Test-Path $installed) -or (Get-FileHash $asi).Hash -ne (Get-FileHash $installed).Hash) {
        if ((Get-OriginalProcess $Game).Count -gt 0) {
            Write-Warning "FrameCapture.asi in $Game is stale and the game runs: it keeps the old plugin until it restarts."
        } else {
            Copy-Item $asi $installed -Force
        }
    }

    $userFiles = Join-Path $Game 'userfiles'
    if (-not (Test-Path $userFiles)) {
        New-Item -ItemType Directory -Force $userFiles | Out-Null
        foreach ($file in Get-ChildItem $script:SaUserFilesDir -File -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -like 'GTASAsf*.b' -or $_.Name -eq 'gta_sa.set' }) {
            Copy-Item $file.FullName (Join-Path $userFiles $file.Name)
        }
        Write-Host "seeded $userFiles from $script:SaUserFilesDir (copies)"
    }

    $set = Join-Path $script:SaUserFilesDir 'gta_sa.set'
    $guard = [pscustomobject]@{ Game = $Game; SetPath = $set; Backup = $null; Hash = $null }
    if (Test-Path $set) {
        $backupDir = Join-Path $root 'build\userfiles-guard'
        New-Item -ItemType Directory -Force $backupDir | Out-Null
        $guard.Backup = Join-Path $backupDir "gta_sa.set.$PID.bak"
        Copy-Item $set $guard.Backup -Force
        $guard.Hash = (Get-FileHash $set).Hash
        if ((Get-FileHash $guard.Backup).Hash -ne $guard.Hash) { throw "The backup of $set does not match it." }
    }
    $guard
}

function Complete-OriginalGuard($guard) {
    if ($null -eq $guard) { return }
    # Exactly the object Start-OriginalGuard returns: any pipeline output mixed into it would turn
    # $guard into an array, whose .SetPath and .Backup would not be paths.
    if ($guard -isnot [pscustomobject] -or $guard.PSObject.Properties.Name -notcontains 'SetPath') {
        throw "Complete-OriginalGuard: not a guard object ($($guard.GetType().FullName))."
    }
    if (-not $guard.Backup) { return }
    $now = if (Test-Path $guard.SetPath) { (Get-FileHash $guard.SetPath).Hash } else { '' }
    if ($now -eq $guard.Hash) {
        Write-Host "user gta_sa.set unchanged ($($guard.Hash.Substring(0, 12)))"
    } elseif ((Get-ForeignGameProcess $guard.Game).Count -gt 0) {
        Write-Warning "user gta_sa.set changed while a gta_sa.exe from another folder runs: left as it is; backup $($guard.Backup)"
        return
    } else {
        Copy-Item $guard.Backup $guard.SetPath -Force
        if ((Get-FileHash $guard.SetPath).Hash -ne $guard.Hash) { throw "Restoring $($guard.SetPath) failed; backup $($guard.Backup)" }
        Write-Warning "user gta_sa.set had changed: restored from the backup ($($guard.Hash.Substring(0, 12)))"
    }
    Remove-Item $guard.Backup -Force -ErrorAction SilentlyContinue
}
