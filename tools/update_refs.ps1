# Fast-forwards the reference checkouts and rebuilds the address -> name index of the executable.
# Run daily by the scheduled task "SA-Unreal update references" (see docs/references.ru.md):
#   conhost.exe --headless powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\update_refs.ps1
# Only clean checkouts are touched and only by fast-forward; a checkout with local changes or a
# diverged branch is reported and left alone.
param(
    [string]$Refs = (& "$PSScriptRoot\sa_path.ps1" SA_REFS_DIR),
    [string[]]$Names = @('gta-reversed', 'plugin-sdk')
)
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
$log = Join-Path $root 'build\update-refs.log'
New-Item -ItemType Directory -Force (Split-Path -Parent $log) | Out-Null
function Say($text) { "{0}  {1}" -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $text | Add-Content -Path $log -Encoding utf8 }

foreach ($name in $Names) {
    $path = Join-Path $Refs $name
    if (-not (Test-Path (Join-Path $path '.git'))) { Say "${name}: not a git checkout, skipped"; continue }
    if (git -C $path status --porcelain) { Say "${name}: local changes, skipped"; continue }
    $before = git -C $path rev-parse --short HEAD
    $output = git -C $path pull --ff-only --quiet 2>&1
    if ($LASTEXITCODE -ne 0) { Say "${name}: pull failed: $output"; continue }
    $after = git -C $path rev-parse --short HEAD
    Say ("{0}: {1}" -f $name, $(if ($before -eq $after) { "up to date at $after" } else { "$before -> $after" }))
}

$index = python (Join-Path $PSScriptRoot 'exe_names.py') (Join-Path $Refs 'gta-reversed') 2>&1
Say "names: $index"
