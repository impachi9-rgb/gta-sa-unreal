# Registers (or with -Remove deletes) the Windows scheduled task "SA-Unreal nightly scenarios": the
# main checkout's tools\nightly_regression.ps1 every day at 04:00, as the current user and only
# while they are logged on (the games need their desktop session for the GPU), at Normal priority,
# with no visible window (conhost --headless hosts the PowerShell console). A run missed while the
# computer was off starts when it is next on; the GPU lock then waits for the user's own game.
#
#   tools\register_nightly.ps1            register or update
#   tools\register_nightly.ps1 -Remove    delete the task
#   Get-ScheduledTaskInfo 'SA-Unreal nightly scenarios'   last and next run
param([switch]$Remove, [string]$At = '04:00')
$name = 'SA-Unreal nightly scenarios'
if ($Remove) {
    if (Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue) {
        Unregister-ScheduledTask -TaskName $name -Confirm:$false
        Write-Output "removed the task '$name'"
    } else { Write-Output "no task '$name'" }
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
# Priority 4 is Normal (the default 7 is BelowNormal). Three hours cover the serial run twice.
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -Priority 4 -MultipleInstances IgnoreNew `
    -ExecutionTimeLimit (New-TimeSpan -Hours 3) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
Register-ScheduledTask -TaskName $name -Action $action -Trigger $trigger -Principal $principal -Settings $settings `
    -Description 'tools\nightly_regression.ps1: every scenario of tools/scenarios.json on build\package-play; result in build\scenarios\nightly-<date>.txt' `
    -Force | Out-Null
$info = Get-ScheduledTaskInfo -TaskName $name
Write-Output "registered '$name': $script daily at $At as $user; next run $($info.NextRunTime)"
