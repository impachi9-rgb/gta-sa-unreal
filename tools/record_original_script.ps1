# Records a trace of the clean original game (SA_ORIGINAL_DIR, tools/sa_path.ps1) under scripted input:
# TraceRecorder.asi (tools/trace-recorder) in script mode loads a save slot from the main menu,
# places and arms the player, holds the script's pad buttons and mouse by game time and writes
# the trace (docs/notes/trace-recorder.ru.md, "Запись по сценарию"). The trace is moved to -Out.
#
#   tools\record_original_script.ps1 -Script tools\trace-scripts\sawnoff-aim-release.txt -Out build\original-frames\253
#
# Opens a borderless game window: only when the user is not playing (AGENTS.md). One copy of the
# original at a time: a running gta_sa.exe is waited for. CheatMenu.asi is renamed to .off while
# the game runs; the plugin, its .ini and .log leave the game folder at the end.
# The original keeps its settings and saves in <game>\userfiles (FrameCapture.asi, installed for
# that), and the user's Documents\...\gta_sa.set is backed up and restored around the run
# (original_userfiles.ps1, bug 276).
param(
    [Parameter(Mandatory)][string]$Script,
    [Parameter(Mandatory)][string]$Out,
    [string]$Game = (& "$PSScriptRoot\sa_path.ps1" SA_ORIGINAL_DIR),
    [int]$TimeoutSeconds = 300
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'original_userfiles.ps1')
$asi = Join-Path $root 'build\trace-recorder\TraceRecorder.asi'
if (-not (Test-Path $asi)) { & (Join-Path $PSScriptRoot 'trace-recorder\build.ps1') }
$scriptPath = (Resolve-Path $Script).Path
$running = Get-Process gta_sa -ErrorAction SilentlyContinue
if ($running) {
    Write-Output "another gta_sa.exe is running: waiting for it to exit"
    $running | Wait-Process
}
$guard = Start-OriginalGuard -Game $Game
$scripts = Join-Path $Game 'scripts'
$installed = Join-Path $scripts 'TraceRecorder.asi'
$ini = Join-Path $scripts 'TraceRecorder.ini'
$log = Join-Path $scripts 'TraceRecorder.log'
Copy-Item $asi $installed -Force
Set-Content -Encoding ascii $ini "[TraceRecorder]`r`nScriptFile=$scriptPath`r`n"
Remove-Item $log -Force -ErrorAction SilentlyContinue
$before = @(Get-ChildItem $Game -Filter 'SaTrace-*.txt' | ForEach-Object Name)
$cheatMenu = Join-Path $scripts 'CheatMenu.asi'
if (Test-Path $cheatMenu) { Rename-Item $cheatMenu 'CheatMenu.asi.off' }
try {
    Start-Process -FilePath (Join-Path $Game 'gta_sa.exe') -WorkingDirectory $Game | Out-Null
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    do {
        Start-Sleep -Seconds 2
        $done = (Test-Path $log) -and (Select-String -Path $log -Pattern 'Script done\.' -Quiet)
    } until ($done -or (Get-Date) -gt $deadline -or (Get-OriginalProcess $Game).Count -eq 0)
} finally {
    Stop-OriginalGame $Game
    if (Test-Path "$cheatMenu.off") { Rename-Item "$cheatMenu.off" 'CheatMenu.asi' }
    Complete-OriginalGuard $guard
}
$outDir = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$name = [System.IO.Path]::GetFileNameWithoutExtension($scriptPath)
if (Test-Path $log) {
    Get-Content $log | Where-Object { $_ -notmatch '^watch ' } | ForEach-Object { Write-Output "  $_" }
    Copy-Item $log (Join-Path $outDir "$name-$(Get-Date -Format yyyyMMdd-HHmmss).log") -Force
}
foreach ($trace in Get-ChildItem $Game -Filter 'SaTrace-*.txt' | Where-Object { $before -notcontains $_.Name }) {
    $target = Join-Path $outDir "$name-$($trace.Name)"
    Move-Item $trace.FullName $target -Force
    Write-Output "trace $target"
}
Remove-Item $installed, $ini, $log -Force -ErrorAction SilentlyContinue
