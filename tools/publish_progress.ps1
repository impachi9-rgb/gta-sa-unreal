# Publishes the port's progress after a batch of merges: recounts it into site/progress.json
# (tools/progress_report.py --site: coverage needs the local Ghidra analysis of the exe, which CI
# does not have), commits the file if anything but the time stamp changed, and posts what grew since
# the last published progress.json to Discord #announcements (tools/discord/progress_post.py).
# Pushing main then deploys the site (.github/workflows/pages.yml).
#
#   tools\publish_progress.ps1              recount, commit, post
#   tools\publish_progress.ps1 -DryRun      recount into a temporary folder and print the embed;
#                                           nothing is written to the repository or posted
#                                           (--dry-run works too)
#   -Build <dir>   build folder with headless\ and scenarios\ (default: the main checkout's build)
#   -Guild <id>    when the bot is on several Discord servers
#
# The bot token: DISCORD_BOT_TOKEN or ~/.sa-unreal/discord-token.txt, as tools/discord/setup.py.
param([switch]$DryRun, [string]$Build, [string]$Guild)
if ($args -contains '--dry-run') { $DryRun = $true }
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $PSScriptRoot
$common = (git -C $here rev-parse --path-format=absolute --git-common-dir).Trim()
if (-not $Build) { $Build = Join-Path (Split-Path -Parent $common) 'build' }

Push-Location $here
try {
    $siteDir = Join-Path $here 'site'
    if ($DryRun) {
        # A copy of the published file keeps the history going without touching site/.
        $siteDir = Join-Path ([IO.Path]::GetTempPath()) "sa-progress-dry-$PID"
        New-Item -ItemType Directory -Force $siteDir | Out-Null
        if (Test-Path site\progress.json) { Copy-Item site\progress.json $siteDir }
    }
    python tools/progress_report.py --site --site-dir $siteDir --build $Build
    if ($LASTEXITCODE) { throw "progress_report.py failed" }
    $new = Join-Path $siteDir 'progress.json'

    python tools/discord/progress_post.py --new $new --check | Out-Null
    $changed = $LASTEXITCODE -eq 0
    if (-not $changed) {
        Write-Host "progress unchanged since the last publication (only the time stamp differs)"
        if ($DryRun) { return }
        git checkout -- site/progress.json
    }
    if (-not $DryRun) {
        # site/index.html changes only with the template (tools/progress/page.html).
        if (-not (git status --porcelain -- site)) { return }
        git add -- site
        git commit -m "progress: publish site/progress.json" -- site
        if ($LASTEXITCODE) { throw "git commit failed" }
        if (-not $changed) { return }
    }

    $post = @('tools/discord/progress_post.py', '--new', $new)
    # After the commit HEAD holds the new file; compare with the publication before it.
    if (-not $DryRun) { $post += @('--old-ref', 'HEAD~1') }
    if ($DryRun) { $post += '--dry-run' }
    if ($Guild) { $post += @('--guild', $Guild) }
    python @post
    if ($LASTEXITCODE) { throw "progress_post.py failed" }
}
finally {
    if ($DryRun -and $siteDir -and (Test-Path $siteDir)) { Remove-Item -Recurse -Force $siteDir }
    Pop-Location
}
