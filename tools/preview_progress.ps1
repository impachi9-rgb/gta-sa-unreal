# Previews the progress site locally. Publishing needs no one: on every push to main CI recounts the
# progress, deploys the site and posts what grew to Discord (.github/workflows/pages.yml, ADR 0160).
# This script shows what that run would publish, and writes nothing into the repository.
#
#   tools\preview_progress.ps1        count as CI does (data/exe-functions.txt and the gta-reversed
#                                     checkout SA_GTA_REVERSED), continuing the history of the
#                                     progress.json the site serves now, into build\progress-preview
#   -Ghidra       count with the Ghidra analysis in SA_TOOLS_DIR instead (the two must agree; if not,
#                 data/exe-functions.txt is stale: tools/export_exe_functions.py --check)
#   -Build <dir>  build folder with headless\ and scenarios\ (default: the main checkout's build)
#
# It ends with the Discord embed CI would post (a dry run; nothing is posted).
param([switch]$Ghidra, [string]$Build)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $PSScriptRoot
$common = (git -C $here rev-parse --path-format=absolute --git-common-dir).Trim()
if (-not $Build) { $Build = Join-Path (Split-Path -Parent $common) 'build' }
$out = Join-Path $here 'build\progress-preview'

Push-Location $here
try {
    New-Item -ItemType Directory -Force $out | Out-Null
    $previous = Join-Path $out 'previous.json'
    try {
        Invoke-WebRequest -UseBasicParsing -OutFile $previous `
            "https://sonochiwa.github.io/gta-sa-unreal/progress.json?preview=$PID"
    } catch {
        Write-Host "the site serves no progress.json ($($_.Exception.Message)); starting from the committed one"
        Copy-Item site\progress.json $previous
    }
    $count = @('tools/progress_report.py', '--site', '--site-dir', $out, '--build', $Build, '--ref', 'HEAD',
               '--previous', $previous)
    if (-not $Ghidra) {
        $names = (python tools/sa_paths.py | Select-String '^SA_GTA_REVERSED=').Line -replace '^SA_GTA_REVERSED=', ''
        if (-not $names) { throw "SA_GTA_REVERSED is not set (python tools/sa_paths.py)" }
        $count += @('--exe-functions', 'data/exe-functions.txt', '--gta-reversed', $names)
    }
    python @count
    if ($LASTEXITCODE) { throw "progress_report.py failed" }
    python tools/discord/progress_post.py --new (Join-Path $out 'progress.json') --old $previous --dry-run
    if ($LASTEXITCODE) { throw "progress_post.py failed" }
    Write-Host "open $out\index.html to see the page"
}
finally {
    Pop-Location
}
