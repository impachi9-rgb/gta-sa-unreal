# Publishes the main checkout's tree to the public repository (sonochiwa/gta-sa-unreal) as one
# commit: the private history stays private, the author is the owner's GitHub noreply address, and
# tools\public_audit.py must find nothing in the tree first (Maintainer and coordinator only).
#
#   tools\publish_public.ps1                 audit, sync, commit and push
#   tools\publish_public.ps1 -DryRun         show what would change, push nothing
#   tools\publish_public.ps1 -Message "..."  a summary line for the public commit
#
# The public clone lives next to the repository (..\gta-sa-unreal-public). Each public commit
# names the private commit it was made from ("From private main <sha>"), so the next run can list
# what changed since. Pull requests merged on the public repository come back with
# tools\publish_public.ps1 -Pull (not written yet: until then, merge them in the main checkout by
# applying the PR's diff).
param(
    [switch]$DryRun,
    [string]$Message = '',
    [string]$Repo = 'sonochiwa/gta-sa-unreal'
)
$ErrorActionPreference = 'Stop'
(Get-Process -Id $PID).PriorityClass = 'Normal'
$root = Split-Path -Parent $PSScriptRoot
$public = Join-Path (Split-Path -Parent $root) 'gta-sa-unreal-public'

if (& git -C $root status --porcelain) { throw 'The main checkout has uncommitted changes; commit them first.' }
$head = (& git -C $root rev-parse HEAD).Trim()

Write-Host '== Audit the tree'
& python (Join-Path $root 'tools\public_audit.py') --tree
if ($LASTEXITCODE -ne 0) { throw 'tools\public_audit.py found something; fix it before publishing.' }

Write-Host "== Public clone $public"
if (-not (Test-Path -LiteralPath $public)) {
    & gh repo clone $Repo $public -- -q
    if ($LASTEXITCODE -ne 0) { throw "could not clone $Repo" }
} else {
    & git -C $public fetch -q origin
    & git -C $public reset -q --hard origin/main
}
$email = (& gh api user --jq '"\(.id)+\(.login)@users.noreply.github.com"').Trim()
$login = (& gh api user --jq '.login').Trim()
& git -C $public config user.name $login
& git -C $public config user.email $email

# Last private commit published, from the public log.
$found = & git -C $public log -1 --format=%B | Select-String 'From private main ([0-9a-f]{7,40})' | Select-Object -First 1
$last = if ($found) { $found.Matches[0].Groups[1].Value } else { '' }
$since = if ($last) { (& git -C $root log --format='- %s' "$last..$head" --no-merges) -join "`n" } else { '' }

Write-Host '== Replace the tree'
Get-ChildItem -LiteralPath $public -Force | Where-Object { $_.Name -ne '.git' } | Remove-Item -Recurse -Force
& git -C $root archive --format=tar $head | tar -x -C $public
& git -C $public add -A
$changes = & git -C $public status --porcelain
if (-not $changes) { Write-Host '   nothing changed since the last publish'; exit 0 }
Write-Host ("   {0} paths changed" -f @($changes).Count)
& git -C $public diff --cached --stat | Select-Object -Last 1

Push-Location $public
try {
    & python tools\public_audit.py --tree
    if ($LASTEXITCODE -ne 0) { throw 'the audit found something in the public tree' }
} finally { Pop-Location }

$summary = if ($Message) { $Message } else { 'Update from development' }
$body = "$summary`n`nFrom private main $($head.Substring(0, 12))."
if ($since) { $body += "`n`nChanges:`n$since" }
$body += "`n`nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
if ($DryRun) { Write-Host "== Dry run: would commit`n$body"; & git -C $public reset -q --hard origin/main; exit 0 }
$body | & git -C $public commit -q -F -
if ($LASTEXITCODE -ne 0) { throw 'commit failed' }
& git -C $public push -q origin main
if ($LASTEXITCODE -ne 0) { throw 'push failed' }
Write-Host "== Published $($head.Substring(0, 12)) to $Repo"
