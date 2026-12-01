# Registers (or with -Remove deletes) the Windows scheduled task "SA-Unreal nightly scenarios": the
# main checkout's tools\nightly_regression.ps1 every day at 04:00, as the current user and only
# while they are logged on (the games need their desktop session for the GPU), at Normal priority,
# with no visible window (conhost --headless hosts the PowerShell console). A run missed while the
# computer was off starts when it is next on; the GPU lock then waits for the user's own game.
#
#   tools\register_nightly.ps1            register or update
#   tools\register_nightly.ps1 -Remove    delete the task
#   tools\register_nightly.ps1 -Export    print the registered definition (XML) and its last result
#   Get-ScheduledTaskInfo 'SA-Unreal nightly scenarios'   last and next run
param([switch]$Remove, [string]$At = '04:00', [int]$LimitHours = 12, [switch]$Export)
$name = 'SA-Unreal nightly scenarios'
if ($Remove) {
    if (Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue) {
        Unregister-ScheduledTask -TaskName $name -Confirm:$false
        Write-Output "removed the task '$name'"
    } else { Write-Output "no task '$name'" }
    exit 0
}
if ($Export) {
    Export-ScheduledTask -TaskName $name
    Get-ScheduledTaskInfo -TaskName $name | Format-List LastRunTime, LastTaskResult, NextRunTime, NumberOfMissedRuns
    exit 0
}
$common = (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path -Parent $common
$script = Join-Path $repo 'tools\nightly_regression.ps1'
$shell = (Get-Command pwsh.exe -ErrorAction SilentlyContinue).Source
if (-not $shell) { $shell = (Get-Command powershell.exe).Source }
$action = New-ScheduledTaskAction -Execute "$env:SystemRoot\System32\conhost.exe" -WorkingDirectory $repo `
    -Argument "--headless `"$shell`" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File `"$script`""
$trigger = New-ScheduledTaskTrigger -Daily -At $At
$user = [Security.Principal.WindowsIdentity]::GetCurrent().Name
$principal = New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive -RunLevel Limited
# Priority 4 is Normal (the default 7 is BelowNormal). The time limit is only a backstop for a hung
# script: the run keeps to its own budget (nightly_regression.ps1 -Hours, 10 h) and writes its
# summary when the budget ends. A limit the run can reach kills it without a summary and leaves its
# game running: three hours did that once the serial run outgrew them (2026-12-01, 206 scenarios).
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -Priority 4 -MultipleInstances IgnoreNew `
    -ExecutionTimeLimit (New-TimeSpan -Hours $LimitHours) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
Register-ScheduledTask -TaskName $name -Action $action -Trigger $trigger -Principal $principal -Settings $settings `
    -Description 'tools\nightly_regression.ps1: every scenario of tools/scenarios.json on build\package-play; result in build\scenarios\nightly-<date>.txt' `
    -Force | Out-Null
$info = Get-ScheduledTaskInfo -TaskName $name
Write-Output "registered '$name': $script daily at $At as $user, time limit $LimitHours h; next run $($info.NextRunTime)"
