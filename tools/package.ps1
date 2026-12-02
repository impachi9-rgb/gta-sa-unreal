# Builds the playable package in build\package-play.
#
#   tools\package.ps1            code only: compile SaUnreal.exe and stage it beside the existing
#                                cooked content (-skipcook -skippak); about 1-2 minutes
#   tools\package.ps1 -Full      compile, cook, pak and stage; about 7-10 minutes. Needed after
#                                any change in Content/, Config/ or the .uproject's plugins, and
#                                for the first package
#   tools\package.ps1 -Region Grove [-Full]
#                                a development package of one area in build\package-grove
#                                (docs/notes/dev-region.ru.md): cooks only the world models of
#                                Config/Custom/Grove/DefaultGame.ini (tools/region_manifest.py
#                                --region grove writes it and Content/World/Regions/grove.txt),
#                                with its own cook, staging and archive folders, so the whole-map
#                                package is untouched; its Play.cmd adds -SaWorldRegion=grove.
#                                Without -Full it cooks only the first time.
#
#   tools\package.ps1 -Full -As lods
#                                the whole-map package in build\package-lods instead of
#                                build\package-play (same cook in Saved\Cooked): a package to
#                                measure a Content change without replacing the user's game
#
#   tools\package.ps1 -Shipping   the Shipping configuration (docs/notes/shipping.ru.md) in
#                                build\package-ship of the main checkout: compile, then stage the
#                                main checkout's existing cook into a pak (-skipcook; the cook is
#                                the same for every configuration), staged straight into
#                                build\package-ship (no archive copy). From a worktree (no cook of
#                                its own) it builds the worktree's code against the main checkout's
#                                cook. Its Play.cmd passes -SaLocalPlayer instead of -ini: (Shipping
#                                ignores -ini: overrides). Shipping has no logs: scenarios stay on
#                                Development. The cook must be current: package -Full first after
#                                Content/ or Config/ changes.
#                                Linked with link-time code generation (UnrealBuildTool -LTCG: /GL
#                                and /LTCG over the game's own modules; the installed engine's
#                                libraries have no /GL). On UnrealBuildTool's command line, not in
#                                SaUnreal.Target.cs: there it would change UE_FORCEINLINE_HINT
#                                against the UnrealGame target the build environment is shared with,
#                                which UnrealBuildTool refuses. -NoLTO links without it.
#   -PGOProfile / -PGOOptimize     with -Shipping: UnrealBuildTool's PGO switches (tools\pgo.ps1
#                                runs the whole loop); -As ship-x stages into build\package-ship-x
#   -SkipPak                       with -Shipping: keep the pak already staged in the folder
#
#   tools\package.ps1 -Renderer Deferred [-Full]
#                                the deferred renderer (docs/adr/0156-deferred-package.ru.md,
#                                docs/notes/deferred-vs-forward.ru.md) in build\package-deferred: the
#                                cooker reads Config/Custom/Deferred/DefaultEngine.ini over the project
#                                config (-CustomConfig=Deferred) and keeps its Saved in Saved_Deferred
#                                (-saveddirsuffix: the shader stable keys of Saved\Shaders\<format>
#                                stay the forward cook's), with its own cook (build\cook-deferred) and
#                                staging (build\stage-deferred). The launcher Windows\SaUnreal.exe gets
#                                the profile as -ini: arguments (tools\renderer_args.ps1 -Patch), so
#                                Play.cmd, run_scenarios and perf_routes start it as deferred;
#                                renderer.txt marks the folder. The default package is untouched.
#                                Development only (Shipping ignores -ini:). Without -Full it cooks
#                                only the first time.
#
# Waits while another Unreal build, cook or package runs (UnrealBuildTool allows one instance) and
#   tools\package.ps1 -Full -CleanCook   cook every asset again instead of only the changed ones
#   -Priority BelowNormal|AboveNormal|High   another priority (default Normal)
#
# retries on ConflictingInstance. Runs at Normal priority without a window. Copies
# tools\Play.cmd into the package afterwards.
param([switch]$Full, [string]$Region = '', [string]$As = '', [switch]$CleanCook, [ValidateSet('BelowNormal', 'Normal', 'AboveNormal', 'High')][string]$Priority = 'Normal',
    [switch]$Shipping, [switch]$PGOProfile, [switch]$PGOOptimize, [switch]$SkipPak, [switch]$NoLTO,
    [ValidateSet('Forward', 'Deferred')][string]$Renderer = 'Forward')
$ErrorActionPreference = 'Continue'
(Get-Process -Id $PID).PriorityClass = $Priority
$root = Split-Path -Parent $PSScriptRoot
$uat = 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat'
$name = $Region.ToLowerInvariant()
$deferred = $Renderer -eq 'Deferred'
$out = Join-Path $root $(if ($name) { "build\package-$name" } elseif ($As) { "build\package-$($As.ToLowerInvariant())" } elseif ($deferred) { 'build\package-deferred' } else { 'build\package-play' })
$paks = Join-Path $out 'Windows\SaUnreal\Content\Paks'
$regionArgs = @()
$config = 'Development'
if (($PGOProfile -or $PGOOptimize -or $SkipPak) -and -not $Shipping) { Write-Output '-PGOProfile, -PGOOptimize and -SkipPak go with -Shipping.'; exit 2 }
if ($deferred -and ($Shipping -or $name)) { Write-Output '-Renderer Deferred is a Development package of the whole map: no -Shipping or -Region.'; exit 2 }
if ($deferred) {
    # The cooker alone reads the profile; a cook, staging and Saved of its own keep the forward
    # package's Saved\Cooked, Saved\StagedBuilds and Saved\Shaders\<format> stable keys intact.
    $regionArgs = @("-CookOutputDir=$root\build\cook-deferred\Windows", "-stagingdirectory=$root\build\stage-deferred",
        '-AdditionalCookerOptions=-CustomConfig=Deferred -saveddirsuffix=Deferred')
}
if ($Shipping) {
    if ($Full -or $name) { Write-Output '-Shipping stages an existing cook: no -Full or -Region (package -Full first).'; exit 2 }
    $config = 'Shipping'
    # The main checkout holds the cook and the package folders; a worktree has neither.
    $main = Split-Path -Parent (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
    $cook = Join-Path $root 'Saved\Cooked\Windows'
    if (-not (Test-Path (Join-Path $cook 'SaUnreal\AssetRegistry.bin'))) { $cook = Join-Path $main 'Saved\Cooked\Windows' }
    if (-not (Test-Path (Join-Path $cook 'SaUnreal\AssetRegistry.bin'))) { Write-Output "No cook in $cook - run tools\package.ps1 -Full in the main checkout first."; exit 1 }
    # The plain files of Content/World (WorldRegistry.txt, TxdRegistry.txt, Hlod/*.txt) are staged
    # from the project's own Content (DirectoriesToAlwaysStageAsUFS), not from the cook: a worktree
    # has no Content/, and without them the streamer loads no world. Copied from the main checkout
    # (Content/ is ignored by Git).
    if ([IO.Path]::GetFullPath($root).TrimEnd('\') -ne [IO.Path]::GetFullPath($main).TrimEnd('\')) {
        $world = Join-Path $main 'Content\World'
        Get-ChildItem $world -Recurse -File | Where-Object { $_.Extension -notin '.uasset', '.umap', '.uexp', '.ubulk' } | ForEach-Object {
            $target = Join-Path $root ('Content\World' + $_.FullName.Substring($world.Length))
            New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
            Copy-Item $_.FullName $target -Force
        }
    }
    $out = Join-Path $main $(if ($As) { "build\package-$($As.ToLowerInvariant())" } else { 'build\package-ship' })
    $paks = Join-Path $out 'Windows\SaUnreal\Content\Paks'
    $ubt = @($(if (-not $NoLTO) { '-LTCG' }), $(if ($PGOProfile) { '-PGOProfile' }), $(if ($PGOOptimize) { '-PGOOptimize' })) | Where-Object { $_ }
    # Staged straight into the package folder: -archive would copy the 2-3 GB pak once more.
    $regionArgs = @("-CookOutputDir=$cook", "-stagingdirectory=$out") + $(if ($ubt) { @("-ubtargs=$($ubt -join ' ')") } else { @() })
}
if ($name) {
    $profile = Join-Path $root ("Config\Custom\{0}\DefaultGame.ini" -f (Get-Culture).TextInfo.ToTitleCase($name))
    $list = Join-Path $root "Content\World\Regions\$name.txt"
    if (-not (Test-Path $profile) -or -not (Test-Path $list)) {
        Write-Output "No region profile: run python tools\region_manifest.py --region $name first ($profile, $list)."
        exit 1
    }
    # The cooker reads Config/Custom/<Region> through -CustomConfig; the packaged game does not
    # need it (only packaging settings differ). Cook and staging folders of its own keep the
    # whole-map Saved\Cooked and Saved\StagedBuilds intact.
    $regionArgs = @("-CookOutputDir=$root\build\cook-$name\Windows", "-stagingdirectory=$root\build\stage-$name",
        "-AdditionalCookerOptions=-CustomConfig=$((Get-Culture).TextInfo.ToTitleCase($name))")
}
if (-not $Shipping -and -not $Full -and -not (Test-Path (Join-Path $paks 'SaUnreal-Windows.utoc'))) {
    Write-Output 'No cooked package yet: running a full package.'
    $Full = $true
}
$common = @('BuildCookRun', "-project=$root\SaUnreal.uproject", '-targetplatform=Win64',
    "-clientconfig=$config", '-build', '-stage') + $(if ($Shipping) { @() } else { @('-archive', "-archivedirectory=$out") }) +
    @('-nop4', '-unattended', '-utf8output', '-nocompileeditor') + $regionArgs
# -iterate recooks only the assets that changed since the last cook; -CleanCook cooks everything.
$mode = if ($Full) { @('-cook', '-map=/Game/Maps/WorldStream', '-pak') + $(if ($CleanCook) { @() } else { @('-iterate') }) } else { @('-skipcook', '-skippak', '-pak') }
if ($Shipping) {
    # A new pak from the cook, unless -SkipPak keeps the one already staged in the folder.
    $mode = if ($SkipPak -and (Test-Path (Join-Path $paks 'SaUnreal-Windows.utoc'))) { @('-skipcook', '-skippak', '-pak') } else { @('-skipcook', '-pak') }
}

function Busy {
    # A Shipping package stages into a folder of its own: only games running from that folder are
    # in its way, not the ones from build\package-play.
    $games = @(Get-Process SaUnreal* -ErrorAction SilentlyContinue | Where-Object { -not $Shipping -or ($_.Path -and $_.Path.StartsWith($out, [StringComparison]::OrdinalIgnoreCase)) })
    $games.Count -gt 0 -or
    @(Get-Process UnrealEditor-Cmd, AutomationTool -ErrorAction SilentlyContinue).Count -gt 0 -or
    # UnrealBuildTool and AutomationTool both run as dotnet; a cook of another package from this
    # checkout fails ours.
    @(Get-CimInstance Win32_Process -Filter "Name='dotnet.exe'" |
        Where-Object { $_.CommandLine -like '*UnrealBuildTool*' -or $_.CommandLine -like '*AutomationTool*' }).Count -gt 0
}

$start = Get-Date
# The queue of tools\build_branch.ps1 (one UnrealBuildTool on the machine): without it a package
# waits for a gap between other sessions' back-to-back branch builds that may never come.
$buildLock = Join-Path (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim() 'sa-build-branch.lock'
$lockHandle = $null
for ($attempt = 1; $attempt -le 20; $attempt++) {
    while (-not $lockHandle) {
        try { $lockHandle = [IO.File]::Open($buildLock, 'OpenOrCreate', 'ReadWrite', 'None') } catch { Start-Sleep -Seconds 2 }
    }
    while (Busy) { Start-Sleep -Seconds 15 }
    $log = & $uat @common @mode 2>&1
    $text = $log -join "`n"
    New-Item -ItemType Directory -Force (Join-Path $root 'build') | Out-Null
    $text | Set-Content (Join-Path $root $(if ($Shipping) { 'build\package-ship.log' } elseif ($deferred) { 'build\package-deferred.log' } else { 'build\package.log' })) -Encoding utf8
    if ($text -match 'ConflictingInstance|conflicting instance') { Start-Sleep -Seconds 30; continue }
    break
}
if ($lockHandle) { $lockHandle.Close() }
$ok = $text -match 'BUILD SUCCESSFUL'
$log | Select-String -Pattern 'error C|error LNK|Error:|BUILD SUCCESSFUL|BUILD FAILED' | Select-Object -Last 12 | ForEach-Object { $_.Line }
Write-Output $(if ($Shipping) { "Full log: $root\build\package-ship.log" } elseif ($deferred) { 'Full log: build\package-deferred.log' } else { 'Full log: build\package.log' })
# UnrealBuildTool's own time: the compile and link of the game target.
$log | Select-String -Pattern 'Total execution time|Total time in Unreal Build Tool' | Select-Object -Last 2 | ForEach-Object { "UBT: $($_.Line.Trim())" }
if ($ok) {
    $play = Get-Content -Raw (Join-Path $PSScriptRoot 'Play.cmd')
    if ($Shipping) {
        # Shipping ignores -ini: overrides; -SaLocalPlayer sets the same class (SaUnrealModule.cpp).
        $play = $play.Replace('"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer"', '-SaLocalPlayer')
        $play = $play -replace '(?m)^(rem Usage:)', "rem Shipping package (tools\package.ps1 -Shipping): no logs; Saved under %LOCALAPPDATA%\SaUnreal.`r`n`$1"
        if ($play -notmatch '-SaLocalPlayer') { Write-Output 'Play.cmd: the -ini: option to replace was not found.'; $ok = $false }
    }
    if ($name) {
        # The region's Play.cmd: the same start (main.scm places CJ in Grove Street) with the
        # streamer limited to the region's models.
        $play = $play -replace '(?m)^(rem Usage:)', "rem Region package: -SaWorldRegion=$name requests only the models of Content/World/Regions/$name.txt.`r`n`$1"
        $play = $play -replace '-SaPed ', "-SaPed -SaWorldRegion=$name "
    }
    $marker = Join-Path $out 'renderer.txt'
    if ($deferred) {
        # The launcher passes the deferred profile to the game on every start (Play.cmd, the run
        # scripts); the inner game started directly needs tools\renderer_args.ps1 -Game.
        $play = $play -replace '(?m)^(rem Usage:)', "rem Deferred renderer package (tools\package.ps1 -Renderer Deferred): Windows\SaUnreal.exe passes Config/Custom/Deferred as -ini: arguments.`r`n`$1"
        & (Join-Path $PSScriptRoot 'renderer_args.ps1') -Renderer Deferred -Patch (Join-Path $out 'Windows\SaUnreal.exe')
        if (-not $?) { $ok = $false }
        Set-Content -NoNewline -Encoding ascii -Path $marker -Value 'Deferred'
    } else {
        Remove-Item $marker -ErrorAction SilentlyContinue
    }
    Set-Content -NoNewline -Encoding ascii -Path (Join-Path $out 'Play.cmd') -Value $play
    # Bug 254: Play.cmd runs on D3D12 (the bundled PSO cache, tools\record_pso.ps1); the same start
    # on D3D11, the former default, for comparisons (docs/notes/frame-budget.ru.md).
    Remove-Item (Join-Path $out 'Play-D3D12.cmd') -ErrorAction SilentlyContinue
    Set-Content -Encoding ascii -Path (Join-Path $out 'Play-D3D11.cmd') -Value @('@echo off',
        'rem Play.cmd on D3D11, the former default (docs/notes/frame-budget.ru.md).',
        'set SA_RHI=d3d11', 'call "%~dp0Play.cmd" %*')
    # Whether the cook bundled a PSO cache (tools\record_pso.ps1 writes its source, Build\Windows\PipelineCaches).
    $psoCook = if ($Shipping) { $cook } elseif ($deferred) { Join-Path $root 'build\cook-deferred\Windows' } else { Join-Path $root 'Saved\Cooked\Windows' }
    $pso = @(Get-ChildItem (Join-Path $psoCook 'SaUnreal\Content\PipelineCaches') -Filter '*.stable.upipelinecache' -Recurse -ErrorAction SilentlyContinue)
    Write-Output $(if ($pso.Count -gt 0) { "PSO cache bundled: $($pso.Name -join ', ') (D3D12 only)" } else { 'No PSO cache bundled (tools\record_pso.ps1, then -Full).' })
}
Write-Output ("{0} package{1} {2} in {3:N1} min" -f ($(if ($Shipping) { 'Shipping' + $(if ($PGOProfile) { ' PGO-instrumented' } elseif ($PGOOptimize) { ' PGO-optimized' } else { '' }) } elseif ($Full) { 'Full' } else { 'Code-only' })),
    ($(if ($name) { " ($name)" } elseif ($deferred) { ' (deferred)' } else { '' })), ($(if ($ok) { 'built' } else { 'FAILED' })), ((Get-Date) - $start).TotalMinutes)
# The cook's own share of the time (docs/notes/deferred-vs-forward.ru.md, the cost of two renderers).
$log | Select-String -Pattern 'Cook by the book total time|Took [0-9.,]+s to run UnrealEditor-Cmd|Took [0-9.,]+s to run UnrealPak' | ForEach-Object { "Cook: $($_.Line.Trim())" }
if ($ok) {
    $pak = Get-ChildItem $paks -File -ErrorAction SilentlyContinue | Measure-Object -Property Length -Sum
    Write-Output ("Paks: {0:N2} GB in {1}" -f ($pak.Sum / 1GB), $paks)
}
exit $(if ($ok) { 0 } else { 1 })
