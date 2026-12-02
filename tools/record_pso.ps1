# Records the PSOs the packaged game binds on D3D12 and turns them into the bundled PSO cache
# (bug 168, docs/notes/frame-hitches.ru.md). D3D11, the default RHI, has no PSO cache: this only
# helps -d3d12 (Play-D3D12.cmd).
#
#   tools\record_pso.ps1                   the fly and play paths, then the expand into the cache
#   tools\record_pso.ps1 -Paths fly -Seconds 400
#   tools\record_pso.ps1 -ExpandOnly       only the expand, from the recordings already collected
#   tools\record_pso.ps1 -Clean            forget earlier recordings first (after material changes)
#
# Order of the whole loop (the coordinator's):
#   1. tools\package.ps1 -Full -CleanCook
#                                  a cook with NeedsShaderStableKeys (Config/DefaultEngine.ini) writes
#                                  Saved\Cooked\Windows\SaUnreal\Metadata\PipelineCaches\
#                                  ShaderStableInfo-SaUnreal-PCD3D_SM5.shk (the materials' keys) beside
#                                  the -Global- one. -CleanCook once: a material writes its keys only
#                                  when its package is cooked, -iterate skips unchanged ones; later
#                                  -iterate cooks carry the keys over from Saved\Shaders\PCD3D_SM5.
#   2. tools\record_pso.ps1        runs the package off screen with -d3d12 -logPSO along the paths
#                                  (SaShaderWarmup.cpp saves Saved\CollectedPSOs\*.rec.upipelinecache
#                                  at the end of each run), keeps the recordings in build\pso\recordings
#                                  and expands them with the stable keys into
#                                  Build\Windows\PipelineCaches\PSO_SaUnreal_PCD3D_SM5.spc
#                                  (derived from the user's content: ignored by Git)
#   3. tools\package.ps1 -Full     the cook finds the .spc and writes
#                                  Content\PipelineCaches\Windows\SaUnreal_PCD3D_SM5.stable.upipelinecache
#                                  into the pak; the game logs "Shaders: ... N PSOs to precompile".
# Recordings add up across runs (more paths, other graphics settings); -Clean starts over.
# Runs off screen at Normal priority, one game at a time (tools\gpu_lock.ps1).
#
# -Renderer Deferred: the same loop for the deferred package (tools\package.ps1 -Renderer Deferred,
# docs/adr/0156-deferred-package.ru.md): build\package-deferred, the keys of its cook
# (build\cook-deferred), recordings in build\pso\recordings-deferred and the cache
# Build\Windows\PipelineCaches\Deferred\PSO_SaUnreal_PCD3D_SM6.spc. D3D12 runs that package at SM6;
# the forward cook targets no SM6 format, so it never picks this file up, and the deferred cook finds
# it by its *SaUnreal_PCD3D_SM6.spc name in the same tree (ShaderLibraryCooking.cpp searches
# Build\Windows\PipelineCaches recursively). The forward file is matched by the deferred cook's SM5
# format too and expanded against deferred keys: only the PSOs whose shaders both cooks share (global
# and post-process ones) survive, which D3D11 ignores and D3D12 at SM5 can use.
param(
    [ValidateSet('fly', 'play')][string[]]$Paths = @('fly', 'play'),
    [int]$Seconds = 240,
    [string]$Game = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [switch]$ExpandOnly,
    [switch]$Clean,
    [ValidateSet('Forward', 'Deferred')][string]$Renderer = 'Forward'
)
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
# The cook and the package live in the main checkout (a worktree has no Content/).
$main = (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT)
$deferred = $Renderer -eq 'Deferred'
if (-not $Game) { $Game = Join-Path $main $(if ($deferred) { 'build\package-deferred\Windows\SaUnreal.exe' } else { 'build\package-play\Windows\SaUnreal.exe' }) }
$keys = Join-Path $main $(if ($deferred) { 'build\cook-deferred\Windows\SaUnreal\Metadata\PipelineCaches' } else { 'Saved\Cooked\Windows\SaUnreal\Metadata\PipelineCaches' })
$recordings = Join-Path $main $(if ($deferred) { 'build\pso\recordings-deferred' } else { 'build\pso\recordings' })
$outDir = Join-Path $main $(if ($deferred) { 'Build\Windows\PipelineCaches\Deferred' } else { 'Build\Windows\PipelineCaches' })
$out = Join-Path $outDir $(if ($deferred) { 'PSO_SaUnreal_PCD3D_SM6.spc' } else { 'PSO_SaUnreal_PCD3D_SM5.spc' })
$editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'

$shk = @(Get-ChildItem $keys -Filter '*.shk' -Recurse -ErrorAction SilentlyContinue)
# The global shaders' keys alone expand only the few global PSOs ("No shaders found with hash"
# for every material shader): the project library's keys must be there.
if (-not ($shk | Where-Object { $_.Name -like 'ShaderStableInfo-SaUnreal-*.shk' })) {
    Write-Output ("No material shader keys (ShaderStableInfo-SaUnreal-*.shk) under $($keys) (found: {0}): " -f
        $(if ($shk.Count) { ($shk.Name -join ', ') } else { 'none' }))
    Write-Output "package with tools\package.ps1 -Full -CleanCook first (NeedsShaderStableKeys=true; -iterate skips unchanged materials)."
    exit 2
}
if ($Clean) { Remove-Item (Join-Path $recordings '*') -Force -ErrorAction SilentlyContinue }
New-Item -ItemType Directory -Force $recordings, $outDir | Out-Null

if (-not $ExpandOnly) {
    if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
    $gameDir = Split-Path $Game
    $saved = if ((Split-Path -Leaf $gameDir) -eq 'Win64') { Join-Path (Split-Path (Split-Path $gameDir)) 'Saved' } else { Join-Path $gameDir 'SaUnreal\Saved' }
    $collected = Join-Path $saved 'CollectedPSOs'
    . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
    # The inner game of a deferred package needs its profile (the launcher carries it already).
    $rendererArgs = & (Join-Path $PSScriptRoot 'renderer_args.ps1') -Game $Game
    foreach ($path in $Paths) {
        $log = Join-Path $recordings "$path.log"
        $common = "/Game/Maps/WorldStream $rendererArgs -d3d12 -logPSO -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ResX=2560 -ResY=1440 " +
            "-nosound -unattended `"-SaContentRoot=$Content`" " +
            "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" `"-abslog=$log`""
        switch ($path) {
            # The flythrough streams the most of the map: world, far proxies, traffic and peds.
            'fly' { $pathArgs = "-SaFlythrough=$Seconds"; $limit = $Seconds + 300 }
            # Play.cmd's start: the intro, CJ on foot, a car, the HUD and the loading screens.
            'play' { $pathArgs = "-SaMouseUniform -SaPed -SaVehicle=greenwoo -SaBootstrapSmokeSeconds=$Seconds"; $limit = $Seconds + 300 }
        }
        $started = Get-Date
        Write-Output "recording $path ($Seconds s) with $Game"
        Wait-SaUserGame
        $process = Start-Process -FilePath $Game -ArgumentList "$common $pathArgs" -WindowStyle Hidden -PassThru
        try { $process.PriorityClass = 'Normal' } catch {}
        if (-not $process.WaitForExit($limit * 1000)) {
            Stop-Process -Id $process.Id -Force -Confirm:$false
            Write-Output "the game did not exit within $limit s; stopped (its recording is lost)"
        }
        if (Test-Path $log) { Get-Content $log | Select-String 'Shaders: ' | ForEach-Object { $_.Line } }
        $new = @(Get-ChildItem $collected -Filter '*.rec.upipelinecache' -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started })
        if ($new.Count -eq 0) { Write-Output "no recording written under $collected (is the game on D3D12? see $log)" }
        foreach ($file in $new) { Move-Item $file.FullName (Join-Path $recordings $file.Name) -Force }
        Write-Output ("{0}: {1} recording(s), {2:N0} KB" -f $path, $new.Count, (($new | Measure-Object Length -Sum).Sum / 1KB))
    }
}

$rec = @(Get-ChildItem $recordings -Filter '*.rec.upipelinecache' -ErrorAction SilentlyContinue)
if ($rec.Count -eq 0) { Write-Output "no recordings in $recordings"; exit 1 }
# ShaderPipelineCacheTools expand: recordings + stable keys -> the stable PSO cache (.spc), which
# the next cook turns into the bundled .stable.upipelinecache of the shader library SaUnreal.
$expandArgs = @("$main\SaUnreal.uproject", '-run=ShaderPipelineCacheTools', 'expand') +
    @($rec | ForEach-Object { $_.FullName }) + @($shk | ForEach-Object { $_.FullName }) + @($out, '-unattended', '-nopause', '-nosplash')
$expandLog = Join-Path $recordings 'expand.log'
$proc = Start-Process -FilePath $editor -ArgumentList ($expandArgs | ForEach-Object { "`"$_`"" }) -WindowStyle Hidden -PassThru `
    -RedirectStandardOutput $expandLog
# Without an open handle taken while the process runs, ExitCode of a Start-Process -PassThru
# object stays empty after the exit ("expand FAILED (exit )").
$null = $proc.Handle
try { $proc.PriorityClass = 'Normal' } catch {}
$proc.WaitForExit()
$exitCode = $proc.ExitCode
$missing = @(Select-String -Path $expandLog -Pattern 'No shaders found with hash').Count
Get-Content $expandLog | Select-String 'LogShaderPipelineCacheTools|Error' | Where-Object { $_.Line -notmatch 'No shaders found with hash' } |
    Select-Object -Last 15 | ForEach-Object { $_.Line }
if ($missing) { Write-Output "$missing PSO(s) reference shaders absent from the stable keys (recorded with another cook?)" }
if ($null -eq $exitCode -or $exitCode -ne 0 -or -not (Test-Path $out)) {
    Write-Output "expand FAILED (exit $(if ($null -eq $exitCode) { 'unknown' } else { $exitCode })); log $expandLog"; exit 1
}
Write-Output ("{0} recording(s) + {1} key file(s) -> {2} ({3:N0} KB). Package with tools\package.ps1 -Full to bundle it." -f
    $rec.Count, $shk.Count, $out, ((Get-Item $out).Length / 1KB))
exit 0
