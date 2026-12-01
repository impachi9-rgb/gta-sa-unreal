param(
    [Parameter(Mandatory = $true)]
    [string]$UnrealRoot,
    [int]$ModelsPerPass = 2500,
    # Editor processes importing at once. 0 chooses from the free physical memory (about
    # $GBPerWorker each, 2 GB kept free, at most 4); 1 is the sequential import of before.
    [int]$Workers = 0,
    # New models per pass of one worker. A pass's memory grows with its models (an editor keeps
    # every imported asset until it exits): 2 500 models peaked at 9 GB private per process, so
    # the workers take smaller passes than the sequential import.
    [int]$WorkerModelsPerPass = 1200,
    [double]$GBPerWorker = 6
)

# Imports every model of references/full-world.json (tools/world_full_manifest.py) with
# tools/ue_world_import.py.
#
# -Workers 1: several editor processes in turn, $ModelsPerPass new models each; each reuses the
# checkpoints of the previous ones.
#
# -Workers n > 1 (ADR 0148): every model imports into a folder of its own and its checkpoint key
# does not depend on the manifest, so disjoint sets of models can import at once.
#   1. tools/world_import_parts.py split: a pre-pass manifest without models and n part manifests;
#   2. one pre-pass process creates what the models share (MPC_GtaWorld, the M_GtaWorld* parents,
#      the coordinate fixture), so the workers only read it;
#   3. n workers (tools/ue_world_import_worker.py), each in passes of $WorkerModelsPerPass over its
#      part;
#   4. tools/world_import_parts.py merge writes references/full-world-import-result.json in
#      manifest order, as the last sequential pass would, and verifies every checkpoint's files.
# The peak working set of every process and of all of them together is logged.
$ErrorActionPreference = 'Stop'
(Get-Process -Id $PID).PriorityClass = 'Normal'
$projectRoot = Split-Path -Parent $PSScriptRoot
$editor = Join-Path (Resolve-Path -LiteralPath $UnrealRoot).Path 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$manifest = Join-Path $projectRoot 'references\full-world.json'
$importer = (Join-Path $PSScriptRoot 'ue_world_import.py').Replace('\', '/')
$worker = (Join-Path $PSScriptRoot 'ue_world_import_worker.py').Replace('\', '/')
$started = Get-Date

function Test-Log([string]$log, [string]$pattern) {
    return (Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -Pattern $pattern -Quiet)
}

if ($Workers -le 0) {
    # Physical memory, not the commit limit: three workers sized by the commit limit (which grows
    # with the page file) left 0.3 GB of RAM free and paged.
    $freeGB = (Get-CimInstance Win32_PerfFormattedData_PerfOS_Memory).AvailableMBytes / 1024
    $Workers = [Math]::Max(1, [Math]::Min(4, [int][Math]::Floor(($freeGB - 2) / $GBPerWorker)))
    Write-Output ("World import: {0:N1} GB of RAM free, {1} workers" -f $freeGB, $Workers)
}

if ($Workers -eq 1) {
    $env:SA_WORLD_MANIFEST = $manifest
    $env:SA_WORLD_IMPORT_LIMIT = "$ModelsPerPass"
    $env:SA_WORLD_IMPORT_RESULT = 'full-world-import-result.json'
    for ($pass = 1; $pass -le 50; $pass++) {
        $log = Join-Path $projectRoot "Saved\Logs\FullImport-$pass.log"
        & $editor "$projectRoot\SaUnreal.uproject" -run=pythonscript "-script=$importer" -unattended -nop4 -nosplash -NullRHI "-abslog=$log" | Out-Null
        # The commandlet exits with 1 whenever Interchange logs an error, including the
        # non-finite vertex data it zeroes in some models; the script's own markers decide.
        if (Test-Log $log 'World import complete') {
            Write-Output ("World import complete after {0} passes, {1:N1} min." -f $pass, ((Get-Date) - $started).TotalMinutes)
            return
        }
        if (-not (Test-Log $log 'World import paused')) {
            throw "World import pass $pass stopped without completing; see $log."
        }
    }
    throw 'World import did not complete in 50 passes.'
}

# Parallel import ---------------------------------------------------------------------------------
& python (Join-Path $PSScriptRoot 'world_import_parts.py') split --manifest $manifest --parts $Workers
if ($LASTEXITCODE -ne 0) { throw 'world_import_parts.py split failed.' }

function Start-Pass([string]$script, [string]$partManifest, [string]$result, [string]$log) {
    $env:SA_WORLD_MANIFEST = $partManifest
    $env:SA_WORLD_IMPORT_LIMIT = "$WorkerModelsPerPass"
    $env:SA_WORLD_IMPORT_RESULT = $result
    $process = Start-Process -FilePath $editor -PassThru -NoNewWindow -RedirectStandardOutput "$log.stdout.txt" -ArgumentList @(
        "`"$projectRoot\SaUnreal.uproject`"", '-run=pythonscript', "`"-script=$script`"", '-unattended', '-nop4',
        '-nosplash', '-NullRHI', "`"-abslog=$log`"")
    $null = $process.Handle
    return $process
}

function Get-WorkingSet([System.Diagnostics.Process]$process) {
    try { $process.Refresh(); return @($process.WorkingSet64, $process.PeakWorkingSet64) } catch { return @(0, 0) }
}

# 1. The pre-pass: shared parents and the coordinate fixture, no models.
$prepassLog = Join-Path $projectRoot 'Saved\Logs\FullImport-prepass.log'
$prepassManifest = $manifest -replace '\.json$', '.prepass.json'
$process = Start-Pass $importer $prepassManifest 'full-world-import-result.prepass.json' $prepassLog
$process.WaitForExit()
if (-not (Test-Log $prepassLog 'World import complete')) { throw "World import pre-pass failed; see $prepassLog." }
Write-Output ("World import pre-pass: {0:N1} min." -f ((Get-Date) - $started).TotalMinutes)

# 2. The workers, each in passes over its own part.
$state = @(for ($i = 0; $i -lt $Workers; $i++) {
    [pscustomobject]@{ Part = $i; Pass = 0; Process = $null; Log = ''; Done = $false; Peak = [long]0 }
})
function Start-NextPass($item) {
    $item.Pass++
    if ($item.Pass -gt 50) { throw "World import part $($item.Part) did not complete in 50 passes." }
    $item.Log = Join-Path $projectRoot "Saved\Logs\FullImport-w$($item.Part)-$($item.Pass).log"
    $partManifest = $manifest -replace '\.json$', ".part$($item.Part).json"
    $item.Process = Start-Pass $worker $partManifest "full-world-import-result.part$($item.Part).json" $item.Log
}
foreach ($item in $state) { Start-NextPass $item }
$totalPeak = [long]0
while (@($state | Where-Object { -not $_.Done }).Count -gt 0) {
    Start-Sleep -Seconds 5
    $total = [long]0
    foreach ($item in $state | Where-Object { -not $_.Done }) {
        $ws, $peak = Get-WorkingSet $item.Process
        $total += $ws
        $item.Peak = [Math]::Max($item.Peak, $peak)
        if (-not $item.Process.HasExited) { continue }
        $item.Process.WaitForExit()
        if (Test-Log $item.Log 'World import complete') {
            $item.Done = $true
            Write-Output ("World import part {0}: complete after {1} passes, {2:N1} min, peak working set {3:N1} GB." -f
                $item.Part, $item.Pass, ((Get-Date) - $started).TotalMinutes, ($item.Peak / 1GB))
        } elseif (Test-Log $item.Log 'World import paused') {
            Start-NextPass $item
        } else {
            foreach ($other in $state) { if ($other.Process -and -not $other.Process.HasExited) { $other.Process.Kill() } }
            throw "World import part $($item.Part) pass $($item.Pass) stopped without completing; see $($item.Log)."
        }
    }
    $totalPeak = [Math]::Max($totalPeak, $total)
}
Write-Output ("World import workers: {0:N1} min, peak working set of all workers together {1:N1} GB." -f
    ((Get-Date) - $started).TotalMinutes, ($totalPeak / 1GB))

# 3. One result in manifest order, every checkpoint verified.
Push-Location $projectRoot
try {
    & python (Join-Path $PSScriptRoot 'world_import_parts.py') merge --manifest $manifest --parts $Workers --project $projectRoot
    if ($LASTEXITCODE -ne 0) { throw 'world_import_parts.py merge failed.' }
} finally { Pop-Location }
Write-Output ("World import complete with {0} workers, {1:N1} min." -f $Workers, ((Get-Date) - $started).TotalMinutes)
