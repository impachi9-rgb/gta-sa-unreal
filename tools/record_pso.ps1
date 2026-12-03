# Records the PSOs the packaged game binds on D3D12 and turns them into the bundled PSO cache
# (bug 168, docs/notes/frame-hitches.ru.md). D3D12 is the default RHI (Play.cmd); D3D11 has no PSO
# cache.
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
#                                  ShaderStableInfo-SaUnreal-PCD3D_SM6.shk (the materials' keys) beside
#                                  the -Global- one. -CleanCook once: a material writes its keys only
#                                  when its package is cooked, -iterate skips unchanged ones; later
#                                  -iterate cooks carry the keys over from Saved\Shaders\PCD3D_SM6.
#   2. tools\record_pso.ps1        runs the package off screen with -d3d12 -logPSO along the paths
#                                  (SaShaderWarmup.cpp saves Saved\CollectedPSOs\*.rec.upipelinecache
#                                  at the end of each run), keeps the recordings in build\pso\recordings
#                                  and expands them with the stable keys into
#                                  Build\Windows\PipelineCaches\PSO_SaUnreal_PCD3D_SM6.spc
#                                  (derived from the user's content: ignored by Git)
#   3. tools\package.ps1 -Full     the cook finds the .spc and writes
#                                  Content\PipelineCaches\Windows\SaUnreal_PCD3D_SM6.stable.upipelinecache
#                                  into the pak; the game logs "Shaders: ... N PSOs to precompile".
# Recordings add up across runs (more paths, other graphics settings); -Clean starts over (and
# must, once, after the forward era: its SM5 recordings match no SM6 key).
# Runs off screen at Normal priority, one game at a time (tools\gpu_lock.ps1).
#
# SM6 only (ADR 0159): D3D12 runs the deferred renderer at SM6, the only format with a PSO cache;
# D3D11 (SM5) has no PSOs. The cook finds the cache by its *SaUnreal_PCD3D_SM6.spc name
# (ShaderLibraryCooking.cpp searches Build\Windows\PipelineCaches recursively). The forward era's
# PSO_SaUnreal_PCD3D_SM5.spc and the ADR 0156 Deferred\ subfolder are deleted before the expand: an
# SM5 file would be matched by the D3D11 format and expanded against keys it no longer has.
param(
    [ValidateSet('fly', 'play')][string[]]$Paths = @('fly', 'play'),
    [int]$Seconds = 240,
    [string]$Game = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [switch]$ExpandOnly,
    [switch]$Clean
)
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
# The cook and the package live in the main checkout (a worktree has no Content/).
$main = (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT)
if (-not $Game) { $Game = Join-Path $main 'build\package-play\Windows\SaUnreal.exe' }
$keys = Join-Path $main 'Saved\Cooked\Windows\SaUnreal\Metadata\PipelineCaches'
$recordings = Join-Path $main 'build\pso\recordings'
$outDir = Join-Path $main 'Build\Windows\PipelineCaches'
$out = Join-Path $outDir 'PSO_SaUnreal_PCD3D_SM6.spc'
# The forward era's SM5 cache and the second renderer's subfolder (ADR 0156) are stale.
Remove-Item (Join-Path $outDir 'PSO_SaUnreal_PCD3D_SM5.spc'), (Join-Path $outDir 'Deferred') -Recurse -Force -ErrorAction SilentlyContinue
$editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'

# SM6 keys only: the cook also writes PCD3D_SM5 keys (D3D11), and an .spc expanded from both formats
# stops the next cook (PipelineCacheUtilities.cpp, "OutTargetPlatform == ShaderKey->TargetPlatform").
$shk = @(Get-ChildItem $keys -Filter '*-PCD3D_SM6.shk' -Recurse -ErrorAction SilentlyContinue)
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
    foreach ($path in $Paths) {
        $log = Join-Path $recordings "$path.log"
        $common = "/Game/Maps/WorldStream -d3d12 -logPSO -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ForceRes -ResX=2560 -ResY=1440 " +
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
