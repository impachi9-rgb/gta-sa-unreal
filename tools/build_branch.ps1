# Compiles the Unreal target of a branch incrementally in a persistent build checkout of its own.
#
# A session's own worktree has no build output, so its first Unreal build compiles every file
# (5-10 minutes), and UnrealBuildTool runs one build at a time on the machine. One checkout shared
# by all branches is not enough either: consecutive builds of different branches recompile the
# union of what both changed. So every branch gets its own build checkout (a slot) in
# `..\sa-unreal-builds\<branch>`, seeded once from the slot `_seed` (sources with their timestamps,
# Intermediate/ and Binaries/). A branch then compiles only what it differs from the seed in, and
# its later builds only what it changed since its last build.
#
# UnrealBuildTool records absolute paths in its makefiles and dependency files, so every slot is
# built through the same path: the junction `..\sa-unreal-build` is pointed at the slot being built.
#
#   tools\build_branch.ps1                    the current branch of the checkout you run it from
#   tools\build_branch.ps1 claude/my-branch   a branch or commit
#   tools\build_branch.ps1 -Target SaUnrealEditor
#   tools\build_branch.ps1 main -Target SaUnreal,SaUnrealEditor   both, one after the other
#   tools\build_branch.ps1 -Remove claude/my  delete that branch's slot (after its merge)
#
# A slot gets a junction to the main checkout's local Plugins/Vendor (tools\vendor_plugins_link.ps1),
# removed before the slot is deleted. Commit before running it: the build sees committed files only. One build at a time: a lock file
# makes a second caller wait. Output: the UnrealBuildTool errors and the result, the full log in
# <slot>\build\build_branch.log; the exe is in <slot>\Binaries\Win64 (copy it before the next
# build of another branch if you run it through the junction). Exit code 0 when the build
# succeeded. Building main refreshes the seed.
#
# The editor target builds SaGameCore as a DLL (SA_CORE_API = dllexport), the game target links it
# statically: export errors in the core's headers show only in the editor. The headless build
# catches most of them (cmake/CoreDllInterface.cmake); the batch verification builds both targets.
param([string]$Ref = '', [string[]]$Target = @('SaUnreal'), [string]$Remove = '')
# -Target A,B from cmd (powershell -File) arrives as one string.
$Target = @($Target | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$ErrorActionPreference = 'Continue'
(Get-Process -Id $PID).PriorityClass = 'Normal'
$here = Split-Path -Parent $PSScriptRoot
$common = (git -C $here rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common                         # the main checkout
$parent = Split-Path -Parent $repo
$link = Join-Path $parent 'sa-unreal-build'                # the junction every build goes through
$root = Join-Path $parent 'sa-unreal-builds'
$seed = Join-Path $root '_seed'

function SlotOf([string]$name) {
    if ($name -eq 'main') { return $seed }
    Join-Path $root (($name -replace '^refs/heads/', '') -replace '[\\/:*?"<>|]', '-')
}
function IsJunction([string]$path) {
    (Test-Path $path) -and (((Get-Item $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0)
}

$lock = Join-Path $repo '.git\sa-build-branch.lock'
function TakeLock {
    while ($true) {
        try { return [IO.File]::Open($lock, 'OpenOrCreate', 'ReadWrite', 'None') }
        catch { Start-Sleep -Seconds 10 }
    }
}

if ($Remove) {
    $slot = SlotOf $Remove
    if ($slot -eq $seed) { Write-Output 'the seed is not removed'; exit 2 }
    $handle = TakeLock
    try {
        # The vendor junction goes first: a recursive delete would follow it into main's plugins.
        & "$PSScriptRoot\vendor_plugins_link.ps1" -Unlink $slot
        if (Test-Path $slot) { git -C $repo worktree remove --force $slot 2>&1 | Out-Null; Remove-Item $slot -Recurse -Force -ErrorAction SilentlyContinue }
        git -C $repo worktree prune
        Write-Output "removed $slot"
    }
    finally { $handle.Close() }
    exit 0
}

if (-not $Ref) {
    $Ref = (git -C $here rev-parse --abbrev-ref HEAD).Trim()
    if ($Ref -eq 'HEAD') { $Ref = (git -C $here rev-parse HEAD).Trim() }
}
$commit = (git -C $here rev-parse --verify "$Ref^{commit}" 2>$null)
if (-not $commit) { Write-Output "unknown ref $Ref"; exit 2 }
$commit = $commit.Trim()
$behind = [int](git -C $here rev-list --count "$commit..main" 2>$null)
if ($behind -gt 0) { Write-Output "note: $Ref is $behind commits behind main; merging main keeps the build small" }
$slot = SlotOf $Ref

$handle = TakeLock
try {
    New-Item -ItemType Directory -Force $root | Out-Null
    # The former single shared checkout lived at $link itself; it becomes the seed.
    if ((Test-Path $link) -and -not (IsJunction $link)) {
        Write-Output "moving the old shared build checkout $link to $seed"
        git -C $repo worktree move $link $seed
        if ($LASTEXITCODE -ne 0) { Write-Output 'could not move it'; exit 2 }
    }
    if (-not (Test-Path (Join-Path $seed '.git'))) {
        git -C $repo worktree add --detach $seed main 2>&1 | Out-Null
        Write-Output "created the seed $seed (its first build compiles everything once)"
    }
    if (-not (Test-Path (Join-Path $slot '.git'))) {
        # Copy the seed with its timestamps, then register the copy as a worktree at the seed's
        # commit without touching files: only the files the branch changes get new timestamps.
        $seedCommit = (git -C $seed rev-parse HEAD).Trim()
        git -C $repo worktree add --no-checkout --detach $slot $seedCommit 2>&1 | Out-Null
        robocopy $seed $slot /E /COPY:DAT /DCOPY:T /XD .git build Saved /XF .git /NFL /NDL /NJH /NJS /NP | Out-Null
        git -C $slot reset -q --mixed $seedCommit
        Write-Output "created the slot $slot from the seed at $($seedCommit.Substring(0, 9))"
    }
    git -C $slot checkout -q --detach $commit 2>&1 | Out-Null
    git -C $slot reset -q --hard $commit
    # The vendor upscaler plugins are not in Git (Plugins/Vendor, docs/notes/upscalers.ru.md): a
    # slot without them builds an exe that the main checkout's cooked content cannot start.
    & "$PSScriptRoot\vendor_plugins_link.ps1" -Link $slot -From $repo

    if (IsJunction $link) { (Get-Item $link -Force).Delete() }
    New-Item -ItemType Junction -Path $link -Target $slot | Out-Null

    $failed = 0
    foreach ($name in $Target) {
        # Game targets keep their generated headers under UnrealGame, editor targets under UnrealEditor.
        $kind = if ($name -like '*Editor') { 'UnrealEditor' } else { 'UnrealGame' }
        $uht = Join-Path $link "Intermediate\Build\Win64\$kind\Inc\SaUnreal\UHT"
        $log = Join-Path $slot "build\build_branch$(if ($name -ne 'SaUnreal') { '-' + $name }).log"
        New-Item -ItemType Directory -Force (Split-Path -Parent $log) | Out-Null
        $start = Get-Date
        $build = { & 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat' $name Win64 Development "-project=$link\SaUnreal.uproject" -waitmutex 2>&1 }
        # The UHT output is kept: regenerating it touches every generated header and recompiles
        # nearly everything. Only when a build fails (stale output after header changes, AGENTS.md)
        # is it removed and the build run once more.
        $out = & $build
        if (-not (($out -join "`n") -match 'Result: Succeeded') -and (Test-Path $uht)) {
            Write-Output "$name build failed; removing the UHT output and building once more"
            Remove-Item $uht -Recurse -Force -Confirm:$false
            $out = & $build
        }
        $out | Set-Content $log -Encoding utf8
        $out | Select-String -Pattern 'error C|error LNK|fatal error|Result:' | Select-Object -Last 15 | ForEach-Object { $_.Line }
        $ok = ($out -join "`n") -match 'Result: Succeeded'
        if (-not $ok) { $failed++ }
        $actions = ($out | Select-String -Pattern '^\[\d+/\d+\]').Count
        Write-Output ("{0} {1} at {2} in {3:N1} min ({4} actions); binaries in {5}\Binaries\Win64; log {6}" -f $name,
            $(if ($ok) { 'built' } else { 'FAILED' }), $commit.Substring(0, 9), ((Get-Date) - $start).TotalMinutes,
            $actions, $slot, $log)
    }
    exit $(if ($failed -eq 0) { 0 } else { 1 })
}
finally {
    $handle.Close()
}
