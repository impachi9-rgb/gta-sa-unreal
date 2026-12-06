# Step 0 for a developer: from your own copy of GTA San Andreas 1.0 US to a cooked, runnable
# package (docs/bootstrap.md, "Step 0"). The game folder is only read.
#
#   tools\setup_content.ps1 -Game "<GTA San Andreas 1.0 US folder>"
#   tools\setup_content.ps1 -Game <folder> -Out <folder> [-UnrealRoot <UE 5.8>] [-Profile core|game|full]
#                           [-SkipBuild] [-SkipConvert] [-SkipImport] [-SkipPackage] [-Force] [-DryRun]
#                           [-ImportWorkers <n>] [-SeparateEditors]
#
# Profiles (the field Profiles of $ImportSteps; docs/bootstrap.md, "Step 0"):
#   core   the exe check only: enough for the headless core, its tests and the oracles (they read
#          gta_sa.exe, not converted content). No conversion, import or package.
#   game   everything the game needs to start and play as the executable does: conversion, every
#          import step except the Unreal LODs and the HLOD proxies (deviations for the raised draw
#          distance, bug 188; without them the streamer draws SA's own LOD models, as the
#          executable does, and the raised HD reach costs more triangles), and the package.
#   full   everything (the default; the Content/ the project is developed and checked with).
# A later run with a larger profile continues the import with the steps it lacks.
#
# Steps, each skipped by its switch and skipped by itself when its output is up to date:
#   1. check     gta_sa.exe is 1.0 US (SHA-256), the folder has data\gta.dat and models\gta3.img
#   2. build     the converter from converter\ (Resource System v0.10.2; MSBuild, Release|Win32)
#   3. convert   ResourceConverter convert + convert-data into <Out>\content (outside the repo;
#                default: sa-content next to the repository)
#   4. import    the editor scripts tools\ue_*.py into Content\ (the list $ImportSteps below), in
#                the order docs/bootstrap.md gives, through tools\run_content_scripts.ps1: consecutive
#                editor scripts in one editor process (-OneEditor; -SeparateEditors: one process per
#                script as before), the world import in parallel workers (-ImportWorkers; 0 chooses
#                by the free memory). The editor modules build (tools\build-editor.ps1) while the
#                converter builds and converts. ADR 0148.
#   5. package   tools\package.ps1 -Full (cook, pak and stage into build\package-play)
#
# "Up to date" is decided by stamps: <Out>\setup-content.json records the converter commit and
# the exe hash a conversion was made with; build\setup-content\import.json and package.json
# record which conversion (and which repository commit) the import and the package were made
# from. -Force ignores the stamps. -DryRun prints every command without running anything.
#
# The import and the package change Content\ and build\ of the checkout the script is in, so they
# are run in the main checkout, never in a worktree (a worktree has no Content\).
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Game,
    [string]$Out,
    # The engine import-full-world.ps1 uses; tools\run_content_scripts.ps1 and tools\package.ps1
    # use their own engine path (UE 5.8 under Program Files).
    [string]$UnrealRoot = 'C:\Program Files\Epic Games\UE_5.8',
    [ValidateSet('core', 'game', 'full')][string]$Profile = 'full',
    # Editor processes of the world import at once (tools\import-full-world.ps1 -Workers): 0
    # chooses by the free commit charge, 1 is the sequential import.
    [int]$ImportWorkers = 0,
    # One editor process per editor script instead of one per run of consecutive scripts.
    [switch]$SeparateEditors,
    # Import SA's LOD models too (tools\sa_lod_models.py). By default they are skipped: the LOD
    # chain draws the distance in their place (docs/notes/world-slod.ru.md); -SaOriginalLods needs them.
    [switch]$KeepSaLods,
    [switch]$SkipBuild,
    [switch]$SkipConvert,
    [switch]$SkipImport,
    [switch]$SkipPackage,
    [switch]$Force,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
(Get-Process -Id $PID).PriorityClass = 'Normal'
$root = Split-Path -Parent $PSScriptRoot
$converterSource = Join-Path $root 'converter'
$converterProject = Join-Path $converterSource 'src\converter\ResourceConverter.vcxproj'
$converterExe = Join-Path $converterSource 'build\ResourceConverter.exe'
$stampDir = Join-Path $root 'build\setup-content'
if (-not $Out) { $Out = Join-Path (Split-Path -Parent $root) 'sa-content' }
$Out = [IO.Path]::GetFullPath($Out)
$contentDir = Join-Path $Out 'content'

# gta_sa.exe 1.0 US. Every oracle of this project is pinned to this file (the fixtures' headers);
# other builds (1.01, 2.0, Steam, re-releases, cracked 1.0 variants) are refused.
$KnownExe = @{
    '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059' = '1.0 US (14 383 616 bytes)'
}

# The steps that build Content\ from the converted content, from an empty Content\, in order.
# Collected from docs/bootstrap.md and the notes each script cites (the dependency is the
# comment). Kind: python (a generator in tools\), ps1 (a script in tools\), editor (a tools\ue_*.py
# run by tools\run_content_scripts.ps1: no window, Normal priority, waits for other editors and
# cooks). Env: variables set for that step only. Profiles: the profiles that run the step (default:
# game and full). Extra: arguments that are not part of the step's identity in the stamp.
# {content}, {game}, {unreal}, {peds} and {workers} are filled in at run time.
# Left out: reports (ue_material_report, ue_world_texture_report), the grove probe and the dev
# region (world_manifest, ue_world_scene, ue_world_lod_bounds, region_manifest), migrations the
# world importer now does itself (ue_world_texture_filter, ue_world_texture_mips,
# ue_world_disable_nanite, ue_texture_colour) and ue_world_blend_modes.py, whose rules the importer
# applies to every model it imports (the script is the migration of a Content\ imported earlier).
$ImportSteps = @(
    # Every world model of the IDE files, prepared GLBs in references\full-world-sources
    # (docs/notes/streaming.ru.md, "Импорт всей карты").
    @{ Kind = 'python'; Run = 'world_full_manifest.py'; Args = @('--content', '{content}', $(if ($KeepSaLods) { '--keep-sa-lods' })) }
    # /Game/WorldProbe, MPC_GtaWorld and the M_GtaWorld* parents; the importer also sets blend
    # modes, generated mips, colour textures and Nanite off. Several editor passes.
    @{ Kind = 'ps1'; Run = 'import-full-world.ps1'; Args = @('-UnrealRoot', '{unreal}'); Extra = @('-Workers', '{workers}') }
    # Content/World/WorldRegistry.txt, TxdRegistry.txt from the import result; the IMG files give
    # the original sizes.
    @{ Kind = 'python'; Run = 'world_registry.py'; Args = @('--img', '{game}\models\gta3.img', '--img', '{game}\models\gta_int.img') }
    # Day colours before the FX copies are made from the world materials (world-colour-175).
    @{ Kind = 'editor'; Run = 'ue_world_day_colours.py' }
    # Needs WorldRegistry.txt.
    @{ Kind = 'editor'; Run = 'ue_world_unlit.py'; Env = @{ SA_CONTENT_ROOT = '{content}' } }
    # Needs the registry; reparents to Alpha/AlphaTest, so before coverage mips, LODs and HLOD.
    @{ Kind = 'editor'; Run = 'ue_world_vertex_alpha.py'; Env = @{ SA_CONTENT_ROOT = '{content}' } }
    # After generated mips and blend modes (bug 310, ADR 0036).
    @{ Kind = 'editor'; Run = 'ue_world_alpha_coverage_mips.py'; Args = @('-SaAlphaCoverageMips=on') }
    # /Game/Maps/WorldStream, M_GtaSky, M_GtaColourFilter; needs MPC_GtaWorld.
    @{ Kind = 'editor'; Run = 'ue_world_stream_scene.py' }
    # FX copies of M_GtaWorld_Alpha/_Additive; water and coronas are made from them.
    @{ Kind = 'editor'; Run = 'ue_fx_materials.py' }
    @{ Kind = 'editor'; Run = 'ue_water_materials.py' }
    @{ Kind = 'editor'; Run = 'ue_corona_materials.py' }
    # Every ped model of the content into /Game/Peds/<model>, M_GtaPed, M_GtaPed_Alpha.
    @{ Kind = 'editor'; Run = 'ue_ped_import.py'; Env = @{ SA_CONTENT_ROOT = '{content}'; SA_PED_MODELS = '{peds}' } }
    @{ Kind = 'editor'; Run = 'ue_ped_vertex_material.py' }
    @{ Kind = 'editor'; Run = 'ue_car_vertex_material.py' }
    @{ Kind = 'editor'; Run = 'ue_ped_shadow_materials.py' }
    @{ Kind = 'editor'; Run = 'ue_stencil_shadow_materials.py' }
    @{ Kind = 'editor'; Run = 'ue_speedfx_material.py' }
    @{ Kind = 'editor'; Run = 'ue_weather_materials.py' }
    # Patch M_GtaSky and the colour filter of ue_world_stream_scene.py.
    @{ Kind = 'editor'; Run = 'ue_sky_smooth.py' }
    @{ Kind = 'editor'; Run = 'ue_sky_dither.py' }
    # After every material generator; creates M_GtaDisplayDecode.
    @{ Kind = 'editor'; Run = 'ue_display_space.py' }
    # Prelight 0 for geometry without prelit colours (bug 323, ADR 0177); after the FX copies (which
    # need no parameter), before the lit copies (which take it from the parents).
    @{ Kind = 'editor'; Run = 'ue_world_no_prelight.py'; Env = @{ SA_CONTENT_ROOT = '{content}' } }
    # The alpha-tested parents dither the LOD fade in their clip (ADR 0162); before the lit copies.
    @{ Kind = 'editor'; Run = 'ue_world_alphatest_dither.py' }
    @{ Kind = 'editor'; Run = 'ue_world_interior_alpha.py' }
    # SaNormals for world geometry without normals (bug 349): the parameter in the world parents
    # before the lit copies are made from them (the copies face such geometry up for the sun).
    @{ Kind = 'editor'; Run = 'ue_world_no_normals.py'; Env = @{ SA_CONTENT_ROOT = '{content}' } }
    # Lit copies of the final world, ped and car parents and MPC_GtaSun for the Modern sun
    # (ADR 0155); adds assets only, the unlit parents stay.
    @{ Kind = 'editor'; Run = 'ue_lit_materials.py' }
    # Every material compiles in every permutation the cook needs, ray tracing included, and has a
    # shader map (bug 338, ADR 0180); a few minutes from the derived data cache.
    @{ Kind = 'ps1'; Run = 'material_compile_check.ps1' }
    # Unreal LODs of the large props (about 8 min); after the final material parents.
    @{ Kind = 'editor'; Run = 'ue_world_lods.py'; Env = @{ SA_CONTENT_ROOT = '{content}' }; Profiles = @('full') }
    # HLOD proxies of the whole map (about 8 min; NEEDS_RENDERER: a GPU, no window).
    @{ Kind = 'editor'; Run = 'ue_world_hlod.py'; Profiles = @('full') }
    # /Game/Maps/ResourceProbe, still GameDefaultMap and EditorStartupMap in DefaultEngine.ini.
    @{ Kind = 'python'; Run = 'probe_manifest.py'; Args = @('--content', '{content}', '--asset', 'objects/dynamic2/CJ_FIREBIN_(L0).glb', '--output', 'references/probe-assets.json') }
    @{ Kind = 'editor'; Run = 'ue_import_probe.py' }
    @{ Kind = 'editor'; Run = 'ue_probe_scene.py' }
)

function Write-Step([string]$text) { Write-Host "== $text" -ForegroundColor Cyan }

function Read-Stamp([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $null }
    try { return Get-Content -LiteralPath $path -Raw | ConvertFrom-Json } catch { return $null }
}

function Write-Stamp([string]$path, [hashtable]$value) {
    if ($DryRun) { return }
    New-Item -ItemType Directory -Force (Split-Path -Parent $path) | Out-Null
    $value['written'] = (Get-Date).ToString('s')
    $value | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $path -Encoding UTF8
}

function Invoke-Logged([string]$what, [scriptblock]$action, [string]$shown) {
    Write-Host "   $shown"
    if ($DryRun) { return }
    & $action
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit $LASTEXITCODE)." }
}

function Test-Inside([string]$path, [string]$folder) {
    $p = [IO.Path]::GetFullPath($path).TrimEnd('\') + '\'
    $f = [IO.Path]::GetFullPath($folder).TrimEnd('\') + '\'
    return $p.StartsWith($f, [StringComparison]::OrdinalIgnoreCase)
}

# 1. Check the game ------------------------------------------------------------------------------
Write-Step 'Check the game'
$Game = (Resolve-Path -LiteralPath $Game).Path
$exe = Join-Path $Game 'gta_sa.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "No gta_sa.exe in $Game. -Game is the GTA San Andreas folder." }
$exeHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant()
if (-not $KnownExe.ContainsKey($exeHash)) {
    throw ("gta_sa.exe in $Game is not GTA San Andreas 1.0 US (SHA-256 $exeHash). This project " +
        'reads the 1.0 US executable only (the oracles and the converter are checked against it). ' +
        'Install the game from your own disc or downgrade a digital copy to 1.0 US, then run again.')
}
foreach ($need in 'data\gta.dat', 'data\default.dat', 'models\gta3.img', 'anim\ped.ifp', 'text\american.gxt') {
    if (-not (Test-Path -LiteralPath (Join-Path $Game $need))) {
        throw "$Game has no $need. The converter needs the game's original files (an unconverted install)."
    }
}
if (Test-Inside $Out $Game) { throw "-Out ($Out) is inside the game folder; the game folder is only read." }
if (Test-Inside $Out $root) { throw "-Out ($Out) is inside the repository; converted content must stay out of Git." }
Write-Host "   $exe : $($KnownExe[$exeHash])"

# The machine: what Unreal Engine 5.8's build of the editor needs beyond Visual Studio. Checked
# here so that a fresh machine fails in seconds instead of at the first editor build.
if (-not $SkipImport -and -not $DryRun) {
    $netfx = Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Microsoft SDKs\NETFXSDK\*' -ErrorAction SilentlyContinue |
        Where-Object { $_.KitsInstallationFolder -and (Test-Path -LiteralPath $_.KitsInstallationFolder) }
    if (-not $netfx) {
        throw ('The .NET Framework 4.8 Developer Pack (NETFXSDK) is not installed; Unreal Engine 5.8 needs it to build ' +
            'the editor. Install it (winget install Microsoft.DotNet.Framework.DeveloperPack_4) and run again.')
    }
}

if ($Profile -eq 'core') {
    Write-Step 'Done (profile core: no conversion, import or package)'
    Write-Host '   The headless core, its tests and the oracles (docs/bootstrap.md, "Headless core"):'
    Write-Host "   cmake -S . -B build/headless -A x64 ""-DSA_GAME_EXE=$exe""; cmake --build build/headless --config Release"
    return
}
$steps = @($ImportSteps | Where-Object { -not $_.Profiles -or $_.Profiles -contains $Profile })
$timings = [ordered]@{}
$runStarted = Get-Date

# The editor modules (SaGameCore, SaUnreal) that the editor scripts need: built by
# tools\build-editor.ps1 in a background job while the converter builds and converts (the two
# builds share nothing; UnrealBuildTool and MSBuild run side by side). Incremental: seconds when
# they are up to date. Waited for before the import.
$editorBuild = $null
$buildEditor = Join-Path $PSScriptRoot 'build-editor.ps1'
if (-not $SkipImport) {
    Write-Step 'Build the editor modules (in the background)'
    Write-Host "   tools\build-editor.ps1 -UnrealRoot `"$UnrealRoot`""
    if (-not $DryRun) {
        $editorBuild = Start-Job -ScriptBlock {
            param($script, $unreal)
            (Get-Process -Id $PID).PriorityClass = 'Normal'
            $start = Get-Date
            & $script -UnrealRoot $unreal
            "editor build: {0:N1} min" -f ((Get-Date) - $start).TotalMinutes
        } -ArgumentList $buildEditor, $UnrealRoot
    }
}

# 2. Build the converter -------------------------------------------------------------------------
# The converter's identity is the git tree of converter\ in the checked-out commit; local changes
# to it are built and used, but the stamps then never call the result up to date.
if (-not (Test-Path -LiteralPath $converterProject)) { throw "No converter source at $converterSource." }
$converterCommit = (& git -C $root rev-parse HEAD:converter)
if (-not $converterCommit) { throw 'git could not name the converter tree (HEAD:converter).' }
$converterDirty = (& git -C $root status --porcelain --untracked-files=no -- converter)
$buildStamp = Join-Path $stampDir 'converter.json'
if ($SkipBuild) {
    Write-Step 'Build the converter: skipped (-SkipBuild)'
} else {
    $stamp = Read-Stamp $buildStamp
    if (-not $Force -and -not $converterDirty -and $stamp -and $stamp.commit -eq $converterCommit -and
        (Test-Path -LiteralPath $converterExe)) {
        Write-Step "Build the converter: up to date ($($converterCommit.Substring(0, 10)))"
    } else {
        Write-Step "Build the converter ($($converterCommit.Substring(0, 10)))"
        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        $msbuild = if (Test-Path -LiteralPath $vswhere) {
            & $vswhere -latest -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
        }
        if (-not $msbuild) { throw 'MSBuild with the C++ x86/x64 tools (v143) was not found; install Visual Studio 2022 or its Build Tools with "Desktop development with C++".' }
        $solutionDir = $converterSource.TrimEnd('\') + '\'
        Invoke-Logged 'Building the converter' {
            & $msbuild $converterProject /p:Configuration=Release /p:Platform=Win32 "/p:SolutionDir=$solutionDir" /m /nologo /v:minimal
        } "`"$msbuild`" `"$converterProject`" /p:Configuration=Release /p:Platform=Win32 `"/p:SolutionDir=$solutionDir`" /m"
        if (-not $converterDirty) { Write-Stamp $buildStamp @{ commit = $converterCommit } }
        $timings['converter build'] = [Math]::Round(((Get-Date) - $runStarted).TotalMinutes, 1)
    }
}
if (-not $DryRun -and -not (Test-Path -LiteralPath $converterExe) -and -not $SkipConvert) {
    throw "No converter at $converterExe; run without -SkipBuild."
}

# 3. Convert -------------------------------------------------------------------------------------
$convertStampPath = Join-Path $Out 'setup-content.json'
$convertStamp = Read-Stamp $convertStampPath
$conversionId = $null
if ($SkipConvert) {
    Write-Step 'Convert: skipped (-SkipConvert)'
    if ($convertStamp) { $conversionId = $convertStamp.id }
} elseif (-not $Force -and $convertStamp -and $convertStamp.complete -and -not $convertStamp.dirty -and
    -not $converterDirty -and $convertStamp.converter -eq $converterCommit -and $convertStamp.exe -eq $exeHash -and
    (Test-Path -LiteralPath $contentDir)) {
    Write-Step "Convert: up to date ($contentDir)"
    $conversionId = $convertStamp.id
} else {
    Write-Step "Convert into $contentDir"
    if ($converterDirty) { Write-Warning 'converter\ has local changes; the stamp will not mark this conversion as reproducible.' }
    if ((Test-Path -LiteralPath $contentDir) -and -not $DryRun) {
        # The converter writes into an existing folder file by file; a stale folder would keep
        # files a newer converter no longer writes. Start clean instead.
        Write-Host "   removing the previous conversion $contentDir"
        Remove-Item -LiteralPath $contentDir -Recurse -Force
    }
    if (-not $DryRun) { New-Item -ItemType Directory -Force $Out | Out-Null }
    Write-Stamp $convertStampPath @{ complete = $false; converter = $converterCommit; exe = $exeHash; game = $Game }
    $start = Get-Date
    # convert <gameDir> <outDir> writes <outDir>\content; convert-data <gameDir> <contentDir>
    # adds the native data, the level files, FX and the GXT languages (the converter's README).
    Invoke-Logged 'ResourceConverter convert' { & $converterExe convert $Game $Out } "`"$converterExe`" convert `"$Game`" `"$Out`""
    Invoke-Logged 'ResourceConverter convert-data' { & $converterExe convert-data $Game $contentDir } "`"$converterExe`" convert-data `"$Game`" `"$contentDir`""
    Invoke-Logged 'ResourceConverter validate' { & $converterExe validate $contentDir } "`"$converterExe`" validate `"$contentDir`""
    $conversionId = "$converterCommit/$exeHash/$((Get-Date).ToString('s'))"
    $timings['conversion'] = [Math]::Round(((Get-Date) - $start).TotalMinutes, 1)
    Write-Stamp $convertStampPath @{ complete = $true; id = $conversionId; converter = $converterCommit
        dirty = [bool]$converterDirty; exe = $exeHash; game = $Game
        minutes = [Math]::Round(((Get-Date) - $start).TotalMinutes, 1) }
}
$env:SA_CONTENT_ROOT = $contentDir

# 4. Import into Content\ ------------------------------------------------------------------------
$importStampPath = Join-Path $stampDir 'import.json'
$importStamp = Read-Stamp $importStampPath
$repoCommit = (& git -C $root rev-parse HEAD)
$stepKey = { param($step) (@($step.Run) + @($step.Args | Where-Object { $_ })) -join ' ' }
$wanted = @($steps | ForEach-Object { & $stepKey $_ })
$stampDone = if ($importStamp -and $importStamp.done) { @($importStamp.done) } else { @() }
if ($editorBuild) {
    # Waited for here, also when the import is up to date: the package step compiles the game.
    $buildStart = Get-Date
    Receive-Job -Job $editorBuild -Wait -AutoRemoveJob | ForEach-Object { Write-Host "   $_" }
    if ($editorBuild.State -eq 'Failed') { throw 'tools\build-editor.ps1 failed (output above).' }
    $timings['editor build (waited after the conversion)'] = [Math]::Round(((Get-Date) - $buildStart).TotalMinutes, 1)
}
if ($SkipImport) {
    Write-Step 'Import: skipped (-SkipImport)'
} elseif (-not $Force -and $importStamp -and $conversionId -and $importStamp.conversion -eq $conversionId -and
    @($wanted | Where-Object { $stampDone -notcontains $_ }).Count -eq 0 -and
    (Test-Path -LiteralPath (Join-Path $root 'Content'))) {
    Write-Step "Import: up to date (profile $Profile)"
} else {
    Write-Step "Import into $(Join-Path $root 'Content') (profile $Profile, $($steps.Count) steps)"
    if ((& git -C $root rev-parse --git-dir) -ne (& git -C $root rev-parse --git-common-dir) -and -not $DryRun) {
        throw 'This checkout is a git worktree; the import changes Content\ of the main checkout only. Run it there (or use -DryRun).'
    }
    if (-not $conversionId -and -not $DryRun) { throw "No complete conversion in $Out; run without -SkipConvert." }
    $done = @()
    if (-not $Force -and $importStamp -and $importStamp.conversion -eq $conversionId) { $done = $stampDone }
    if ($done.Count -eq 0) {
        # A fresh import: the world importer's checkpoints and manifests of an earlier import name
        # assets that are not there any more and make it stop (tools/ue_world_import.py).
        if ((Test-Path -LiteralPath (Join-Path $root 'Content\WorldProbe')) -and -not $DryRun) {
            throw ('Content\WorldProbe already exists. The import builds Content\ from empty; move the ' +
                'old Content\ away first, or skip this step with -SkipImport.')
        }
        foreach ($stale in 'references\world-import-cache', 'references\full-world-sources',
            'references\full-world.json', 'references\full-world-import-result.json') {
            $path = Join-Path $root $stale
            if (Test-Path -LiteralPath $path) {
                Write-Host "   removing the earlier import's $stale"
                if (-not $DryRun) { Remove-Item -LiteralPath $path -Recurse -Force }
            }
        }
        # The parallel import's part manifests and results (tools/world_import_parts.py).
        Get-ChildItem -LiteralPath (Join-Path $root 'references') -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -like 'coordinate-check-*.json' -or $_.Name -like 'full-world.p*.json' -or
                $_.Name -like 'full-world-import-result.p*.json' } |
            ForEach-Object { Write-Host "   removing $($_.Name)"; if (-not $DryRun) { Remove-Item -LiteralPath $_.FullName } }
    }
    $peds = if (Test-Path -LiteralPath (Join-Path $contentDir 'peds')) {
        (Get-ChildItem -LiteralPath (Join-Path $contentDir 'peds') -Filter '*.glb' | ForEach-Object BaseName | Sort-Object) -join ','
    } else { '<every content\peds\*.glb>' }
    $fill = { param([string]$text) $text.Replace('{content}', $contentDir).Replace('{game}', $Game).Replace('{unreal}', $UnrealRoot).Replace('{peds}', $peds).Replace('{workers}', "$ImportWorkers") }
    $saveStamp = { param([bool]$complete)
        Write-Stamp $importStampPath @{ complete = $complete; conversion = $conversionId; repo = $repoCommit; done = $done
            profile = $Profile; minutes = $timings } }
    Push-Location $root
    try {
    for ($s = 0; $s -lt $steps.Count; $s++) {
        $step = $steps[$s]
        $key = & $stepKey $step
        if ($done -contains $key) { Write-Host "   done: $key"; continue }
        $stepArgs = @(foreach ($a in @($step.Args) + @($step.Extra)) { if ($null -ne $a) { & $fill $a } })
        $stepEnv = [ordered]@{}
        if ($step.Env) { foreach ($e in $step.Env.GetEnumerator()) { $stepEnv[$e.Key] = & $fill $e.Value } }
        if ($step.Kind -eq 'editor' -and -not $SeparateEditors) {
            # This and the following editor steps not done yet: one call, one editor process per
            # run of scripts of the same kind (tools\run_content_scripts.ps1 -OneEditor).
            $batch = @()
            for ($t = $s; $t -lt $steps.Count -and $steps[$t].Kind -eq 'editor'; $t++) {
                $k = & $stepKey $steps[$t]
                if ($done -notcontains $k) { $batch += $steps[$t] }
            }
            $entries = @()
            $envs = @{}
            foreach ($b in $batch) {
                $entry = (@($b.Run) + @(foreach ($a in @($b.Args)) { if ($null -ne $a) { & $fill $a } })) -join ' '
                $entries += $entry
                if ($b.Env) { $envs[$entry] = @{}; foreach ($e in $b.Env.GetEnumerator()) { $envs[$entry][$e.Key] = & $fill $e.Value } }
            }
            $shownEntries = ($entries | ForEach-Object { '"' + $_ + '"' }) -join ' '
            Write-Host "   tools\run_content_scripts.ps1 -OneEditor $shownEntries"
            if (-not $DryRun) {
                $batchStart = Get-Date
                & (Join-Path $PSScriptRoot 'run_content_scripts.ps1') -OneEditor -NoMaterialCheck -StepEnv $envs @entries
                $code = $LASTEXITCODE
                $status = @(Get-Content -LiteralPath (Join-Path $root 'build\content-scripts\run-status.json') -Raw | ConvertFrom-Json)
                foreach ($b in $batch) {
                    $entry = $entries[[array]::IndexOf($batch, $b)]
                    $result = $status | Where-Object { $_.entry -eq $entry } | Select-Object -First 1
                    if ($result -and $result.result -eq 'ok') {
                        $done += (& $stepKey $b)
                        $timings[$entry] = [Math]::Round([double]$result.seconds / 60, 1)
                    }
                }
                $timings["editor scripts $($batch[0].Run) .. $($batch[-1].Run) (wall)"] = [Math]::Round(((Get-Date) - $batchStart).TotalMinutes, 1)
                & $saveStamp $false
                $missing = @($batch | Where-Object { $done -notcontains (& $stepKey $_) })
                if ($code -ne 0 -or $missing.Count -gt 0) {
                    throw ("tools\run_content_scripts.ps1 -OneEditor failed (exit $code; not done: " +
                        (($missing | ForEach-Object { $_.Run }) -join ', ') + '); build\content-scripts\run-status.json.')
                }
            }
            $s += $t - $s - 1
            continue
        }
        $envText = ($stepEnv.GetEnumerator() | ForEach-Object {
            $v = if ($_.Value.Length -gt 80) { $_.Value.Substring(0, 77) + '...' } else { $_.Value }
            "`$env:$($_.Key)='$v'; " }) -join ''
        $quoted = ($stepArgs | ForEach-Object { if ($_ -match '[\s()]') { "`"$_`"" } else { $_ } }) -join ' '
        $script = Join-Path $PSScriptRoot $step.Run
        switch ($step.Kind) {
            'python' { $shown = "${envText}python tools\$($step.Run) $quoted"; $action = { python $script @stepArgs } }
            'ps1' {
                $shown = "${envText}tools\$($step.Run) $quoted"
                # Splatting an array passes '-Name' as a plain string; named parameters need a
                # hashtable ('-UnrealRoot', '<path>' -> @{ UnrealRoot = '<path>' }).
                $named = @{}
                for ($i = 0; $i -lt $stepArgs.Count; $i++) {
                    if ($stepArgs[$i] -like '-*' -and $i + 1 -lt $stepArgs.Count -and $stepArgs[$i + 1] -notlike '-*') {
                        $named[$stepArgs[$i].Substring(1)] = $stepArgs[$i + 1]; $i++
                    } elseif ($stepArgs[$i] -like '-*') { $named[$stepArgs[$i].Substring(1)] = $true }
                    else { throw "setup_content: positional argument '$($stepArgs[$i])' for $($step.Run)" }
                }
                $action = { & $script @named }
            }
            'editor' {
                $entry = (@($step.Run) + $stepArgs) -join ' '
                $shown = "${envText}tools\run_content_scripts.ps1 `"$entry`""
                $action = { & (Join-Path $PSScriptRoot 'run_content_scripts.ps1') -NoMaterialCheck $entry }
            }
        }
        $saved = @{}
        foreach ($e in $stepEnv.GetEnumerator()) { $saved[$e.Key] = [Environment]::GetEnvironmentVariable($e.Key); [Environment]::SetEnvironmentVariable($e.Key, $e.Value) }
        $stepStart = Get-Date
        try { Invoke-Logged $key $action $shown }
        finally { foreach ($e in $saved.GetEnumerator()) { [Environment]::SetEnvironmentVariable($e.Key, $e.Value) } }
        $timings[$key] = [Math]::Round(((Get-Date) - $stepStart).TotalMinutes, 1)
        $done += $key
        & $saveStamp $false
    }
    } finally { Pop-Location }
    & $saveStamp $true
    $importStamp = Read-Stamp $importStampPath
}

# 5. Package -------------------------------------------------------------------------------------
$packageStampPath = Join-Path $stampDir 'package.json'
$packageStamp = Read-Stamp $packageStampPath
$importId = if ($importStamp) { "$($importStamp.conversion)@$($importStamp.written)" } else { '' }
if ($SkipPackage) {
    Write-Step 'Package: skipped (-SkipPackage)'
} elseif (-not $Force -and $packageStamp -and $packageStamp.import -eq $importId -and $packageStamp.profile -eq $Profile -and
    $packageStamp.repo -eq $repoCommit -and -not (& git -C $root status --porcelain -- Source Config SaUnreal.uproject) -and
    (Test-Path -LiteralPath (Join-Path $root 'build\package-play\Play.cmd'))) {
    Write-Step 'Package: up to date (build\package-play)'
} else {
    Write-Step 'Package (tools\package.ps1 -Full)'
    if ((& git -C $root rev-parse --git-dir) -ne (& git -C $root rev-parse --git-common-dir) -and -not $DryRun) {
        throw 'This checkout is a git worktree; it has no Content\ to cook. Package in the main checkout (or use -DryRun).'
    }
    $packageStart = Get-Date
    Invoke-Logged 'tools\package.ps1 -Full' { & (Join-Path $PSScriptRoot 'package.ps1') -Full } 'tools\package.ps1 -Full'
    $timings['package -Full'] = [Math]::Round(((Get-Date) - $packageStart).TotalMinutes, 1)
    Write-Stamp $packageStampPath @{ import = $importId; repo = $repoCommit; profile = $Profile }
}

Write-Step ("Done (profile {0}, {1:N1} min)" -f $Profile, ((Get-Date) - $runStarted).TotalMinutes)
if (-not $DryRun) { foreach ($t in $timings.GetEnumerator()) { Write-Host ("   {0,6:N1} min  {1}" -f $t.Value, $t.Key) } }
Write-Host "   Converted content: $contentDir"
# <Out> is not the game folder, so the game is told where gta_sa.exe is (its tables, the audio
# banks): -SaGameDir= (SaExeTables.cpp); without it the sounds, stock animation groups and menu
# screens are missing.
Write-Host "   Play: build\package-play\Play.cmd `"$contentDir`" `"-SaGameDir=$Game`""
Write-Host "   For the tools, set SA_CONTENT_ROOT=$contentDir (or ~/.sa-unreal/paths.json, docs/bootstrap.md)."
