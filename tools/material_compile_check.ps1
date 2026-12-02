# Compiles the project's materials as the cook does, with ray tracing on, and fails on any material
# that ends up without a shader map (bug 338, ADR 0180).
#
#   tools\material_compile_check.ps1                 Content\SaMaterials, r.RayTracing forced on
#   tools\material_compile_check.ps1 -AsConfigured   r.RayTracing as Config\DefaultEngine.ini says
#   tools\material_compile_check.ps1 -Dir SaMaterials,World\Hlod
#
# A material whose shaders fail to compile is cooked without a shader map: the cook only warns
# ("Cooking a material resource ... that doesn't have a valid ShaderMap!") and the game draws the
# default material in its place. The first cook with r.RayTracing=True lost every world, ped and
# car material that way: their custom HLSL did not compile in the ray tracing hit shaders.
#
# The check cooks only the given folders of Content\ (read, never changed) in a throwaway project,
# build\material-check\project: a copy of those folders, the renderer and Windows target settings
# of Config\DefaultEngine.ini, and no game code. So it shares nothing with the main checkout's cook
# (Saved\Cooked, Saved\Shaders, the shader stable keys) and may run while the editor or a cook
# runs; by default it waits for a running cook anyway, for the CPU. Shader maps come from the local
# derived data cache, so a second run takes a few minutes; the first one compiles the global
# ray tracing shaders as well.
#
# Prints, and writes to build\material-check\summary.txt, each material without a shader map, the
# materials that failed to compile, and each distinct shader compile error with its source line.
# Exit code 0 when every material has a shader map, 1 otherwise, 2 when the cook did not run.
# tools\run_content_scripts.ps1 runs it after scripts that changed a material of Content\SaMaterials.
[CmdletBinding(PositionalBinding = $false)]
param(
    [string]$Content = '',
    [string[]]$Dir = @('SaMaterials'),
    [switch]$AsConfigured,
    [switch]$NoWait
)
$ErrorActionPreference = 'Stop'
(Get-Process -Id $PID).PriorityClass = 'Normal'
$root = Split-Path -Parent $PSScriptRoot
$editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$out = Join-Path $root 'build\material-check'
$project = Join-Path $out 'project'
$name = 'SaMaterialCheck'

if (-not $Content) {
    # A worktree has no Content\: read the main checkout's (the first entry of git worktree list).
    $Content = Join-Path $root 'Content'
    if (-not (Test-Path -LiteralPath (Join-Path $Content $Dir[0]))) {
        $main = (git -C $root worktree list --porcelain | Select-Object -First 1) -replace '^worktree ', ''
        $Content = Join-Path $main 'Content'
    }
}
foreach ($d in $Dir) {
    if (-not (Test-Path -LiteralPath (Join-Path $Content $d))) { Write-Output "No $(Join-Path $Content $d)"; exit 2 }
}

# The project: the folders, the renderer settings, nothing else (engine plugins off by default:
# the materials need none, and their content would only lengthen the cook).
New-Item -ItemType Directory -Force (Join-Path $project 'Config'), (Join-Path $project 'Content') | Out-Null
Set-Content -LiteralPath (Join-Path $project "$name.uproject") -Encoding UTF8 -Value (@{
        FileVersion = 3; EngineAssociation = '5.8'; DisableEnginePluginsByDefault = $true; Plugins = @() } | ConvertTo-Json)
$sections = @('[/Script/WindowsTargetPlatform.WindowsTargetSettings]', '[/Script/Engine.RendererSettings]')
$config = New-Object System.Collections.Generic.List[string]
$keep = $false
$rayTracing = $null
foreach ($line in [IO.File]::ReadAllLines((Join-Path $root 'Config\DefaultEngine.ini'))) {
    if ($line -match '^\[') { $keep = $sections -contains $line.Trim() }
    if (-not $keep) { continue }
    if ($line -match '^r\.RayTracing=(.*)$') {
        $rayTracing = $Matches[1].Trim()
        if (-not $AsConfigured) { $line = 'r.RayTracing=True' }
    }
    $config.Add($line)
}
if (-not $AsConfigured -and $null -eq $rayTracing) {
    $at = $config.IndexOf('[/Script/Engine.RendererSettings]')
    if ($at -lt 0) { $config.Add('[/Script/Engine.RendererSettings]'); $at = $config.Count - 1 }
    $config.Insert($at + 1, 'r.RayTracing=True')
}
[IO.File]::WriteAllLines((Join-Path $project 'Config\DefaultEngine.ini'), [string[]]$config)
$mode = if ($AsConfigured) { "r.RayTracing=$rayTracing as configured" } else { "r.RayTracing=True (configured: $rayTracing)" }

foreach ($d in $Dir) {
    $null = robocopy (Join-Path $Content $d) (Join-Path $project "Content\$d") /MIR /R:1 /W:1 /NJH /NJS /NFL /NDL /NP
    if ($LASTEXITCODE -ge 8) { Write-Output "robocopy of $d failed ($LASTEXITCODE)"; exit 2 }
}
Remove-Item -Recurse -Force -LiteralPath (Join-Path $project 'Saved\Cooked') -ErrorAction SilentlyContinue

if (-not $NoWait) {
    while (@(Get-CimInstance Win32_Process -Filter "Name='UnrealEditor-Cmd.exe'" |
            Where-Object { $_.CommandLine -like '*-run=Cook*' -and $_.CommandLine -notlike "*$name*" }).Count -gt 0) {
        Start-Sleep -Seconds 15
    }
}

$log = Join-Path $out 'cook.log'
$cookDirs = @(foreach ($d in $Dir) { "-CookDir=$(Join-Path $project "Content\$d")" })
$start = Get-Date
& $editor (Join-Path $project "$name.uproject") -run=Cook -TargetPlatform=Windows @cookDirs -unattended -nosplash -NoLogTimes "-abslog=$log" | Out-Null
$code = $LASTEXITCODE
$minutes = ((Get-Date) - $start).TotalMinutes

$lines = if (Test-Path -LiteralPath $log) { [IO.File]::ReadAllLines($log) } else { @() }
$cooked = @($lines | Where-Object { $_ -match '^LogCook: Display: Cooked packages (\d+)' } | Select-Object -Last 1)
$missing = @{}
$failedMaterials = New-Object System.Collections.Generic.SortedSet[string]
$errors = @{}
for ($i = 0; $i -lt $lines.Count; $i++) {
    $line = $lines[$i]
    if ($line -match "Cooking a material resource \(in (.+?) hierarchy\) that doesn't have a valid ShaderMap") {
        $missing[$Matches[1]] = 1 + [int]$missing[$Matches[1]]
    } elseif ($line -match 'Failed to compile Material (\S+) for platform (\S+)') {
        $null = $failedMaterials.Add("$($Matches[1]) ($($Matches[2]))")
    } elseif ($line -match 'Material\.ush:\d+:\d+: (error: .+)$') {
        $source = if ($i + 1 -lt $lines.Count) { $lines[$i + 1].Trim() } else { '' }
        $key = "$($Matches[1])`n        $source"
        $errors[$key] = 1 + [int]$errors[$key]
    }
}

$report = New-Object System.Collections.Generic.List[string]
$report.Add("Material compile check, $mode, $($Dir -join ', ') of $Content")
$report.Add(("cook exit {0}, {1:N1} min, {2}; log {3}" -f $code, $minutes, $(if ($cooked) { $cooked[0].Substring(18) } else { 'no packages cooked' }), $log))
$report.Add("materials without a shader map: $($missing.Count)")
foreach ($entry in ($missing.GetEnumerator() | Sort-Object Name)) { $report.Add("    $($entry.Name): $($entry.Value) resource(s)") }
$report.Add("materials that failed to compile: $($failedMaterials.Count)")
foreach ($entry in $failedMaterials) { $report.Add("    $entry") }
$report.Add("distinct shader compile errors: $($errors.Count)")
foreach ($entry in ($errors.GetEnumerator() | Sort-Object Value -Descending)) { $report.Add("    $($entry.Value) x $($entry.Name)") }
[IO.File]::WriteAllLines((Join-Path $out 'summary.txt'), [string[]]$report)
$report | ForEach-Object { Write-Output $_ }

if ($code -ne 0 -or -not $cooked) { exit 2 }
if ($missing.Count -gt 0 -or $failedMaterials.Count -gt 0 -or $errors.Count -gt 0) { exit 1 }
exit 0
