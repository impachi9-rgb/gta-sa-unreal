# One game run on the GPU at a time. Dot-source this before a script starts the game (the port off
# screen, or the original for frames):
#
#     . (Join-Path $PSScriptRoot 'gpu_lock.ps1')
#
# It waits until no other script holds the lock and no game runs outside it (the user playing
# SaUnreal.exe or gta_sa.exe), then holds the lock until the calling PowerShell process exits, so
# a whole series of runs (all scenarios, a set of measurement routes) is never measured on a GPU
# shared with another session's run. Dot-sourcing it again in the same process does nothing.
# Sessions in other worktrees share the lock: it lives in the repository's common git directory.
#
# Shared mode, for runs that start several games at once and accept a busy GPU (run_scenarios.ps1
# -Parallel): set $SaGpuLockMode = 'Shared' before dot-sourcing, or call Enter-SaGpuLock Shared.
# Shared holders run together; an exclusive holder (every other script: measurements, frames, a
# serial scenario run) waits for all of them and they wait for it. A game the user started (a
# SaUnreal without -RenderOffscreen, or gta_sa.exe) is waited for in both modes. Enter-SaGpuLock
# with the other mode releases the lock and takes it again in that mode. A script that starts
# games over a long time calls Wait-SaUserGame before each start, so that it pauses while the
# user plays.
# A deadline for the waits: $global:SaGpuLockDeadline = <[datetime]> makes Wait-SaUserGame and
# Enter-SaGpuLock give up once it passes and set $global:SaGpuLockTimedOut (Enter-SaGpuLock then
# holds no lock). Unset, they wait as long as it takes. The nightly run sets it so that a game
# the user plays all morning cannot keep it from writing its summary.
function Test-SaGpuLockDeadline {
    if ($global:SaGpuLockDeadline -and (Get-Date) -gt $global:SaGpuLockDeadline) {
        $global:SaGpuLockTimedOut = $true
        return $true
    }
    return $false
}

function Get-SaUserGames {
    # The original, or the port without -RenderOffscreen. The packaged SaUnreal.exe is a launcher
    # of an inner SaUnreal.exe with the same command line. A process that is exiting has no
    # command line any more: it is not counted (an off-screen game ending would look like one).
    $games = @(Get-CimInstance Win32_Process -Filter "Name='gta_sa.exe' or Name like 'SaUnreal%'" -ErrorAction SilentlyContinue)
    @($games | Where-Object { $_.Name -eq 'gta_sa.exe' -or ($_.CommandLine -and $_.CommandLine -notmatch '-RenderOffscreen') })
}

function Get-SaFreeMemoryGB {
    $os = Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue
    if (-not $os) { return [double]::MaxValue }
    return $os.FreePhysicalMemory / 1MB
}

# An off-screen game takes 1-2.5 GB. Shared holders from several sessions overlap, so before each
# start the free RAM is checked machine-wide: below this many GB the start waits, which keeps the
# desktop responsive. SA_MIN_FREE_RAM_GB overrides it.
$global:SaMinFreeRamGB = if ($env:SA_MIN_FREE_RAM_GB) { [double]$env:SA_MIN_FREE_RAM_GB } else { 6 }

function Wait-SaUserGame {
    $said = $false
    while (@(Get-SaUserGames).Count -gt 0) {
        if (Test-SaGpuLockDeadline) { Write-Host 'gpu_lock: the deadline passed while waiting for the user''s game'; return }
        if (-not $said) { Write-Host 'gpu_lock: a game the user started is running; waiting'; $said = $true }
        Start-Sleep -Seconds 10
        $global:SaGpuLockWaited += 10   # seconds spent waiting, for the caller's timing
    }
    $said = $false
    while ((Get-SaFreeMemoryGB) -lt $global:SaMinFreeRamGB) {
        if (Test-SaGpuLockDeadline) { Write-Host 'gpu_lock: the deadline passed while waiting for free RAM'; return }
        if (-not $said) { Write-Host ("gpu_lock: less than {0} GB of RAM free; waiting" -f $global:SaMinFreeRamGB); $said = $true }
        Start-Sleep -Seconds 10
        $global:SaGpuLockWaited += 10
    }
}

function Exit-SaGpuLock {
    if ($global:SaGpuLockHandle) { $global:SaGpuLockHandle.Close() }
    $global:SaGpuLockHandle = $null
    $global:SaGpuLockModeHeld = $null
}

function Enter-SaGpuLock([ValidateSet('Exclusive', 'Shared')][string]$Mode = 'Exclusive') {
    if ($global:SaGpuLockHandle -and $global:SaGpuLockModeHeld -eq $Mode) { return }
    Exit-SaGpuLock
    $shared = ($Mode -eq 'Shared')
    $common = (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
    $path = Join-Path $common 'sa-gpu-run.lock'
    if ($env:SA_GPU_LOCK_FILE) { $path = $env:SA_GPU_LOCK_FILE }   # another lock, to test a runner
    $said = $false
    while ($true) {
        # Shared holders open the file for reading and let others read: they admit each other and
        # keep out an exclusive holder, which opens it for writing and lets no one in.
        try {
            $global:SaGpuLockHandle = if ($shared) { [IO.File]::Open($path, 'OpenOrCreate', 'Read', 'Read') }
                else { [IO.File]::Open($path, 'OpenOrCreate', 'ReadWrite', 'None') }
        }
        catch { $global:SaGpuLockHandle = $null }
        if ($global:SaGpuLockHandle) {
            # A game started by hand holds no lock: wait for it too. An exclusive holder also waits
            # for off-screen games still running (another holder's last ones, or strays).
            $others = if ($shared) { @(Get-SaUserGames) } else { @(Get-Process SaUnreal, gta_sa -ErrorAction SilentlyContinue) }
            if ($others.Count -eq 0) { break }
            $global:SaGpuLockHandle.Close(); $global:SaGpuLockHandle = $null
        }
        if (Test-SaGpuLockDeadline) { Write-Host "gpu_lock: the deadline passed while waiting for the lock ($Mode)"; return }
        if (-not $said) { Write-Host "gpu_lock: waiting for another game run to finish ($Mode)"; $said = $true }
        Start-Sleep -Seconds 10
        $global:SaGpuLockWaited += 10
    }
    $global:SaGpuLockModeHeld = $Mode
}

# $SaGpuLockDefer = $true before dot-sourcing defines the functions without taking the lock.
if (-not $global:SaGpuLockHandle -and -not $SaGpuLockDefer) {
    Enter-SaGpuLock $(if ($SaGpuLockMode -eq 'Shared') { 'Shared' } else { 'Exclusive' })
}
