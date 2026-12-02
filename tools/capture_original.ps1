# Takes frames of the clean original game (SA_ORIGINAL_DIR, tools/sa_path.ps1) with the
# FrameCapture.asi plugin (tools/frame-capture): installs the plugin, writes the frame list,
# starts the game if it is not running (the plugin loads save slot 0 from the main menu), waits
# for the frames and saves them as PNG (docs/notes/frame-capture.ru.md).
#
#   tools\capture_original.ps1 -Shots "water 310 -1905 5 380 -1990 -1 12 0 0" -Out build\frames
#   tools\capture_original.ps1 -ShotFile my-shots.txt -Out build\frames -Width 1280
#
# A shot line: name x y z lookX lookY lookZ hour minute weather [hud] (GTA metres, the same
# camera as the port's -SaCamera/-SaLookAt). "wait N" sets the frames waited per shot.
# -Resolution: the game's video mode, 'native' (the desktop's, the default) or 'WxH'; the plugin
# selects it when the game starts, whatever the copy's gta_sa.set holds (a running game keeps its
# own). -Width: the width of the PNGs (downscaled; 0 keeps the full size); the BMPs in
# <game>\frame-capture are always the full frame.
# Opens a borderless game window: only when the user is not playing (AGENTS.md).
# CheatMenu.asi overrides the timecycle colours (the clock and weather of a frame would not
# show), so the script starts the game with it renamed to CheatMenu.asi.off; at the end it stops the
# game afterwards and gives the plugin its name back.
# One copy of the original at a time (other sessions use it too): a running gta_sa.exe is waited
# for until it exits, unless -Reuse says it is this script's own game from an earlier call; the
# game is closed at the end unless -KeepRunning.
# The original keeps its settings and saves in <game>\userfiles (FrameCapture.asi), and the
# user's Documents\...\gta_sa.set is backed up and restored around the run (original_userfiles.ps1,
# bug 276); -NoGuard leaves that to a caller that runs the guard around several calls.
# The GPU lock (gpu_lock.ps1) is taken unless -Reuse. -Game must be a copy of its own with an ASI
# loader, never SA_GAME_DIR (Assert-OriginalCopy; docs/visual-checks.md).
param(
    [string[]]$Shots = @(),
    [string]$ShotFile = '',
    [Parameter(Mandatory)][string]$Out,
    [string]$Game = (& "$PSScriptRoot\sa_path.ps1" SA_ORIGINAL_DIR),
    [int]$Width = 1280,
    [string]$Resolution = 'native',
    [int]$TimeoutSeconds = 600,
    [switch]$Restart,
    [switch]$Reuse,
    [switch]$KeepRunning,
    [switch]$NoGuard
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'original_userfiles.ps1')
Assert-OriginalCopy $Game
$asi = Join-Path $root 'build\frame-capture\FrameCapture.asi'
# Rebuilt when missing or older than its source: a stale asi from before 694ea86 read the
# 10-bit back buffer as 8-bit and wrote colour noise.
$asiSource = Join-Path $PSScriptRoot 'frame-capture\FrameCapture.cpp'
if (-not (Test-Path $asi) -or (Get-Item $asi).LastWriteTimeUtc -lt (Get-Item $asiSource).LastWriteTimeUtc) {
    & (Join-Path $PSScriptRoot 'frame-capture\build.ps1')
}
$installed = Join-Path $Game 'scripts\FrameCapture.asi'
$running = Get-Process gta_sa -ErrorAction SilentlyContinue
if ($running -and -not $Reuse) {
    Write-Output "another gta_sa.exe is running: waiting for it to exit"
    $running | Wait-Process
}
# One game on the GPU at a time (an off-screen port run measuring, another session's frames).
# With -Reuse the running game is this script's own from an earlier call, which the lock would
# wait for; the caller took the lock then (capture_bug_frames.ps1 runs every call in one process).
if (-not $Reuse) { . (Join-Path $PSScriptRoot 'gpu_lock.ps1') }
$running = Get-OriginalProcess $Game
if ($running.Count -eq 0) { $running = $null }
$stale = -not (Test-Path $installed) -or ((Get-FileHash $asi).Hash -ne (Get-FileHash $installed).Hash)
if ($running -and ($Restart -or $stale)) {
    Stop-OriginalGame $Game
    $running = $null
}
if ($stale) { Copy-Item $asi $installed -Force }
$guard = if ($NoGuard) { $null } else { Start-OriginalGuard -Game $Game }
$cheatMenu = Join-Path $Game 'scripts\CheatMenu.asi'
if (-not $running -and (Test-Path $cheatMenu)) { Rename-Item $cheatMenu 'CheatMenu.asi.off' }

$lines = @()
if ($ShotFile) { $lines += Get-Content $ShotFile }
$lines += $Shots
# FrameCapture.asi waits 150 game frames per shot unless told otherwise; with the frame limiter
# off the original runs hundreds of frames a second, and 150 frames end while the screen is still
# black after the load (2026-12-02: five black frames). Without a "wait" line, wait 6000.
if (-not ($lines | Where-Object { $_ -match '^\s*wait\s+\d+' })) {
    Write-Output "no 'wait' line: adding 'wait 6000' (docs/notes/frame-capture.ru.md)"
    $lines = @('wait 6000') + $lines
}
# The video mode, read by FrameCapture.asi when the game starts (not by a running game).
if ($Resolution -notmatch '^(native|\d+x\d+)$') { throw "-Resolution is 'native' or WxH, not '$Resolution'." }
$lines = @($lines | Where-Object { $_ -notmatch '^\s*resolution\s' })
$lines = @("resolution $($Resolution -replace 'x', ' ')") + $lines
$names = @($lines | Where-Object { $_ -and -not $_.StartsWith('#') -and -not $_.StartsWith('wait') -and -not $_.StartsWith('slot') -and -not $_.StartsWith('resolution') } |
    ForEach-Object { ($_ -split '\s+')[0] })
$log = Join-Path $Game 'FrameCapture.log'
$before = if (Test-Path $log) { (Get-Content $log).Count } else { 0 }
$frames = Join-Path $Game 'frame-capture'
foreach ($n in $names) { Remove-Item (Join-Path $frames "$n.bmp") -Force -ErrorAction SilentlyContinue }
$lines | Set-Content -Encoding ascii (Join-Path $Game 'frame_capture.txt')
if ($running) { Write-Output "the game is already running: it keeps its video mode (-Resolution applies at its start)" }
if (-not $running) { Start-Process -FilePath (Join-Path $Game 'gta_sa.exe') -WorkingDirectory $Game | Out-Null }

$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
do {
    Start-Sleep -Seconds 3
    $new = if (Test-Path $log) { @(Get-Content $log | Select-Object -Skip $before) } else { @() }
} until (($new | Select-String -Pattern '^Done:' -Quiet) -or (Get-Date) -gt $deadline)
$new | ForEach-Object { Write-Output "  $_" }

$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$py = @"
import sys
from PIL import Image
src, dst, width = sys.argv[1], sys.argv[2], int(sys.argv[3])
im = Image.open(src)
if width <= 0 or width >= im.width:
    im.save(dst)
else:
    im.resize((width, round(im.height * width / im.width)), Image.LANCZOS).save(dst)
"@
foreach ($n in $names) {
    $bmp = Join-Path $frames "$n.bmp"
    if (Test-Path $bmp) {
        python -c $py $bmp (Join-Path $outDir "$n.png") $Width
        Write-Output "frame $(Join-Path $outDir "$n.png")"
    } else {
        Write-Output "missing $n"
    }
}

if (-not $KeepRunning) {
    Stop-OriginalGame $Game
    if (Test-Path "$cheatMenu.off") { Rename-Item "$cheatMenu.off" 'CheatMenu.asi' }
    Complete-OriginalGuard $guard
} elseif ($guard) {
    Write-Warning "-KeepRunning: the user's gta_sa.set is not checked; its backup stays in $($guard.Backup)."
}
