# Runs editor Python scripts (tools/ue_*.py) on the main checkout's Content/, one after another,
# without a window, at Normal priority, waiting while a cook or another editor runs.
# Content/ is shared by every session: only the coordinator runs this.
#
#   tools\run_content_scripts.ps1 ue_car_vertex_material.py "ue_world_texture_mips.py -SaWorldMips=generate"
#   tools\run_content_scripts.ps1 -OneEditor ue_fx_materials.py ue_water_materials.py ue_world_hlod.py
#
# Each argument is a script file name in tools/ with optional script arguments. Logs go to
# build\content-scripts\<script>.log; the summary lists each script's LogPython lines and errors.
# A script with a line "NEEDS_RENDERER = True" (ue_world_hlod.py: a merge under the null RHI loses
# its materials, bug 219) runs with -AllowCommandletRendering instead of -nullrhi (no window) and
# holds the GPU lock (tools/gpu_lock.ps1) while it runs.
#
# -OneEditor runs consecutive scripts of the same kind (null RHI or renderer) in one editor process
# (tools/ue_run_scripts.py), which pays the editor's start (50-100 s, mostly the asset registry
# scan of Content/) once instead of per script. The editor log is cut into the same per-script
# logs (build\content-scripts\<script>.log) at the runner's BEGIN/END lines; the first failing
# script stops the run, and build\content-scripts\run-status.json says which scripts ran.
# A script with a line "PARALLEL_SHARDS = <n>" (ue_world_lods.py) runs alone, in up to n editors at
# once (as many as the free physical memory holds), each with -SaShard=<i>/<n>, after one editor
# with -SaShard=prepare (what the shards share); its log is the
# shards' slices one after another. ADR 0148.
# A script with a line "OWN_EDITOR = True" (ue_probe_scene.py) runs in an editor of its own, as
# when every script had one: its saved result depends on it.
# -StepEnv @{ '<entry>' = @{ NAME = 'value' } } sets environment variables for one entry only.
# When the scripts saved a material under Content\SaMaterials, the run ends with
# tools\material_compile_check.ps1 (every material compiles with ray tracing on and has a shader
# map, bug 338); its failure fails the run. -NoMaterialCheck skips it.
[CmdletBinding(PositionalBinding = $false)]
param(
    [switch]$OneEditor,
    [hashtable]$StepEnv = @{},
    # Memory one PARALLEL_SHARDS editor is given (ue_world_lods.py, which unloads what it saved).
    [double]$GBPerShard = 8,
    [switch]$NoMaterialCheck,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Scripts
)
(Get-Process -Id $PID).PriorityClass = 'Normal'
$root = Split-Path -Parent $PSScriptRoot
$editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$out = Join-Path $root 'build\content-scripts'
New-Item -ItemType Directory -Force $out | Out-Null
$failed = 0
$SaGpuLockDefer = $true
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')

$runStart = Get-Date

function Invoke-MaterialCheck {
    # 1 when a material the scripts saved does not compile (tools/material_compile_check.ps1).
    if ($NoMaterialCheck) { return 0 }
    $materials = Join-Path $root 'Content\SaMaterials'
    $changed = @(Get-ChildItem -LiteralPath $materials -Recurse -Filter *.uasset -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -gt $runStart })
    if ($changed.Count -eq 0) { return 0 }
    Write-Host "$($changed.Count) material asset(s) changed: tools\material_compile_check.ps1"
    & (Join-Path $PSScriptRoot 'material_compile_check.ps1') -NoWait | ForEach-Object { Write-Host "    $_" }
    return $(if ($LASTEXITCODE -eq 0) { 0 } else { 1 })
}

function Wait-OtherEditors {
    while (@(Get-Process UnrealEditor-Cmd -ErrorAction SilentlyContinue).Count -gt 0 -or
        @(Get-CimInstance Win32_Process -Filter "Name='dotnet.exe'" | Where-Object { $_.CommandLine -like '*AutomationTool*' }).Count -gt 0) {
        Start-Sleep -Seconds 15
    }
}

function Test-Renderer([string]$entry) {
    $file = ($entry -split ' ', 2)[0]
    return [bool](Select-String -Path (Join-Path $PSScriptRoot $file) -Pattern '^NEEDS_RENDERER = True' -Quiet)
}

function Write-Summary([string]$entry, [string]$log, [int]$code, [double]$minutes) {
    $errors = @(Select-String -Path $log -Pattern 'Traceback|Error:|RuntimeError' -ErrorAction SilentlyContinue).Count
    # Host output: the function's own output is its result.
    Write-Host ("{0}: exit {1}, {2} error lines, {3:N1} min" -f $entry, $code, $errors, $minutes)
    Select-String -Path $log -Pattern 'LogPython' -ErrorAction SilentlyContinue | Select-Object -Last 4 |
        ForEach-Object { Write-Host ('    ' + $_.Line.Substring([Math]::Min(30, $_.Line.Length))) }
    return ($code -ne 0 -or $errors -gt 0)
}

function Get-PeakGB([System.Diagnostics.Process]$process) {
    try { $process.Refresh(); return [Math]::Round($process.PeakWorkingSet64 / 1GB, 1) } catch { return 0 }
}

if (-not $OneEditor) {
    foreach ($entry in $Scripts) {
        Wait-OtherEditors
        $file, $rest = $entry -split ' ', 2
        $script = (Join-Path $PSScriptRoot $file).Replace('\', '/')
        $log = Join-Path $out ([IO.Path]::GetFileNameWithoutExtension($file) + '.log')
        $argument = if ($rest) { "-script=$script $rest" } else { "-script=$script" }
        $start = Get-Date
        $renders = Test-Renderer $entry
        $rhi = if ($renders) { '-AllowCommandletRendering' } else { '-nullrhi' }
        if ($renders) { Enter-SaGpuLock Exclusive }
        $saved = @{}
        if ($StepEnv[$entry]) { foreach ($e in $StepEnv[$entry].GetEnumerator()) { $saved[$e.Key] = [Environment]::GetEnvironmentVariable($e.Key); [Environment]::SetEnvironmentVariable($e.Key, [string]$e.Value) } }
        & $editor "$root\SaUnreal.uproject" -run=pythonscript $argument -unattended -nosplash $rhi "-abslog=$log" | Out-Null
        $code = $LASTEXITCODE
        foreach ($e in $saved.GetEnumerator()) { [Environment]::SetEnvironmentVariable($e.Key, $e.Value) }
        if ($renders) { Exit-SaGpuLock }
        if (Write-Summary $entry $log $code ((Get-Date) - $start).TotalMinutes) { $failed++ }
    }
    $failed += Invoke-MaterialCheck
    exit $failed
}

function Get-Shards([string]$entry) {
    $file = ($entry -split ' ', 2)[0]
    $line = Select-String -Path (Join-Path $PSScriptRoot $file) -Pattern '^PARALLEL_SHARDS = (\d+)' | Select-Object -First 1
    if (-not $line) { return 1 }
    return [int]$line.Matches[0].Groups[1].Value
}

function Test-OwnEditor([string]$entry) {
    $file = ($entry -split ' ', 2)[0]
    return [bool](Select-String -Path (Join-Path $PSScriptRoot $file) -Pattern '^OWN_EDITOR = True' -Quiet)
}

function Get-ShardBudget([int]$declared) {
    # Each shard is a whole editor: as many as the free physical memory holds when they start, at
    # about $GBPerShard each, 2 GB kept free.
    $free = (Get-CimInstance Win32_PerfFormattedData_PerfOS_Memory).AvailableMBytes / 1024
    return [Math]::Max(1, [Math]::Min($declared, [int][Math]::Floor(($free - 2) / $GBPerShard)))
}

function Start-Runner([string]$name, [object[]]$items, [bool]$renders) {
    $config = Join-Path $out "$name.json"
    $status = Join-Path $out "$name.status.json"
    $log = Join-Path $out "$name.log"
    @{ scripts = $items; status = $status } | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $config -Encoding UTF8
    Remove-Item -LiteralPath $status -ErrorAction SilentlyContinue
    $runner = (Join-Path $PSScriptRoot 'ue_run_scripts.py').Replace('\', '/')
    $rhi = if ($renders) { '-AllowCommandletRendering' } else { '-nullrhi' }
    $env:SA_RUN_SCRIPTS = $config
    $process = Start-Process -FilePath $editor -PassThru -NoNewWindow -RedirectStandardOutput (Join-Path $out "$name.stdout.txt") -ArgumentList @(
        "`"$root\SaUnreal.uproject`"", '-run=pythonscript', "`"-script=$runner`"", '-unattended', '-nosplash', $rhi, "`"-abslog=$log`"")
    $null = $process.Handle  # keeps the exit code readable after the process ends
    Remove-Item Env:SA_RUN_SCRIPTS
    return [pscustomobject]@{ Process = $process; Status = $status; Log = $log; Peak = 0 }
}

function Split-Log([string]$log) {
    # The lines before the first BEGIN (the editor's start) and one slice per script.
    $lines = if (Test-Path -LiteralPath $log) { [IO.File]::ReadAllLines($log) } else { @() }
    $prologue = New-Object System.Collections.Generic.List[string]
    $slices = @{}
    $current = $null
    foreach ($line in $lines) {
        if ($line -match 'SaRunScripts: BEGIN (.+)$') { $current = $Matches[1].Trim(); $slices[$current] = New-Object System.Collections.Generic.List[string] }
        if ($null -eq $current) { $prologue.Add($line) } else { $slices[$current].Add($line) }
        if ($line -match 'SaRunScripts: END ') { $current = $null }
    }
    return @{ Prologue = @($prologue); Slices = $slices }
}

function Get-EnvItem([string]$entry, [string]$runAs) {
    $envs = @{}
    if ($StepEnv[$entry]) { foreach ($e in $StepEnv[$entry].GetEnumerator()) { $envs[$e.Key] = [string]$e.Value } }
    return @{ entry = $runAs; env = $envs }
}

# Groups: consecutive scripts of the same kind share one editor; a script with PARALLEL_SHARDS
# runs alone, in that many editors at once, each with -SaShard=<i>/<n> (ue_world_lods.py).
$groups = @()
foreach ($entry in $Scripts) {
    $renders = Test-Renderer $entry
    $shards = Get-Shards $entry
    $own = Test-OwnEditor $entry
    if ($shards -eq 1 -and -not $own -and $groups.Count -gt 0 -and $groups[-1].Renders -eq $renders -and
        $groups[-1].Shards -eq 1 -and -not $groups[-1].Own) {
        $groups[-1].Entries += $entry
    } else { $groups += [pscustomobject]@{ Renders = $renders; Shards = $shards; Own = $own; Entries = @($entry) } }
}
$statusAll = @()
$stopped = $false
for ($index = 0; $index -lt $groups.Count; $index++) {
    $group = $groups[$index]
    if ($stopped) {
        foreach ($entry in $group.Entries) { $statusAll += [pscustomobject]@{ entry = $entry; result = 'not run' } }
        continue
    }
    Wait-OtherEditors
    if ($group.Renders) { Enter-SaGpuLock Exclusive }
    $start = Get-Date
    $runs = @()
    if ($group.Shards -gt 1) {
        $group.Shards = Get-ShardBudget $group.Shards
        Write-Host ("{0}: {1} shard(s) for the free memory" -f $group.Entries[0], $group.Shards)
    }
    if ($group.Shards -gt 1) {
        $entry = $group.Entries[0]
        # What the shards share (ue_world_lods.py: the parents' dithered transition) first, alone:
        # a package one shard saves while another has it open cannot be renamed into place.
        $prepare = Start-Runner "run-scripts-$index-prepare" @(Get-EnvItem $entry "$entry -SaShard=prepare") $group.Renders
        $prepare.Process.WaitForExit()
        $prepareStatus = if (Test-Path -LiteralPath $prepare.Status) { @(Get-Content -LiteralPath $prepare.Status -Raw | ConvertFrom-Json) } else { @() }
        if ($prepare.Process.ExitCode -ne 0 -or -not ($prepareStatus | Where-Object { $_.result -eq 'ok' })) {
            Write-Host "${entry} -SaShard=prepare failed (exit $($prepare.Process.ExitCode)); see $($prepare.Log)"
            $failed++; $stopped = $true
            if ($group.Renders) { Exit-SaGpuLock }
            $statusAll += [pscustomobject]@{ entry = $entry; result = 'failed' }
            continue
        }
        for ($i = 0; $i -lt $group.Shards; $i++) {
            $runs += Start-Runner "run-scripts-$index-shard$i" @(Get-EnvItem $entry "$entry -SaShard=$i/$($group.Shards)") $group.Renders
        }
    } else {
        $runs += Start-Runner "run-scripts-$index" @(foreach ($entry in $group.Entries) { Get-EnvItem $entry $entry }) $group.Renders
    }
    while (@($runs | Where-Object { -not $_.Process.HasExited }).Count -gt 0) {
        foreach ($run in $runs) { $run.Peak = [Math]::Max($run.Peak, (Get-PeakGB $run.Process)) }
        Start-Sleep -Seconds 5
    }
    $codes = @(foreach ($run in $runs) { $run.Process.WaitForExit(); $run.Process.ExitCode })
    if ($group.Renders) { Exit-SaGpuLock }
    Write-Output ("{0} editor(s) for {1}: exit {2}, {3:N1} min, peak working set {4} GB ({5})" -f
        $runs.Count, ($group.Entries -join ', '), ($codes -join '/'), ((Get-Date) - $start).TotalMinutes,
        (($runs | ForEach-Object { $_.Peak }) -join ' + '), (($runs | ForEach-Object { $_.Log }) -join ', '))
    foreach ($entry in $group.Entries) {
        $file = ($entry -split ' ', 2)[0]
        $scriptLog = Join-Path $out ([IO.Path]::GetFileNameWithoutExtension($file) + '.log')
        $lines = @()
        $states = @()
        $seconds = 0
        for ($i = 0; $i -lt $runs.Count; $i++) {
            $runAs = if ($group.Shards -gt 1) { "$entry -SaShard=$i/$($group.Shards)" } else { $entry }
            $results = if (Test-Path -LiteralPath $runs[$i].Status) { @(Get-Content -LiteralPath $runs[$i].Status -Raw | ConvertFrom-Json) } else { @() }
            $result = $results | Where-Object { $_.entry -eq $runAs } | Select-Object -First 1
            $states += $(if ($result) { $result.result } else { 'not run' })
            if ($result -and $result.result -ne 'not run') {
                $parts = Split-Log $runs[$i].Log
                if ($i -eq 0) { $lines += $parts.Prologue }
                $lines += @($parts.Slices[$runAs])
                $seconds = [Math]::Max($seconds, [double]$result.seconds)
            }
        }
        if ($states -contains 'not run' -and -not ($states -contains 'failed')) {
            $statusAll += [pscustomobject]@{ entry = $entry; result = 'not run' }
            Write-Output "${entry}: not run"
            # The first entry not run after the others succeeded: its editor died (exit code above).
            if (-not $stopped) { $failed++; $stopped = $true }
            continue
        }
        [IO.File]::WriteAllLines($scriptLog, [string[]]$lines)
        $entryCode = if ($states -contains 'failed') { 1 } else { 0 }
        $bad = Write-Summary $entry $scriptLog $entryCode ($seconds / 60)
        if ($bad) { $failed++; $stopped = $true }
        $statusAll += [pscustomobject]@{ entry = $entry; result = $(if ($bad) { 'failed' } else { 'ok' }); seconds = $seconds }
    }
    if (@($codes | Where-Object { $_ -ne 0 }).Count -gt 0 -and -not $stopped) {
        # An editor failed outside the scripts (start or shutdown): count it, keep the log.
        Write-Output "    an editor exited with $($codes -join '/'); see the logs above"
        $failed++; $stopped = $true
    }
}
$statusAll | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $out 'run-status.json') -Encoding UTF8
if (-not $stopped) { $failed += Invoke-MaterialCheck }
exit $failed
