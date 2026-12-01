# Runs the same input at several step rates off screen (Normal priority, no window) and compares the
# results (docs/notes/sim-rate.ru.md):
#   trace - a step trace of the original replayed by game time (-SaTraceInput -SaTraceResample):
#           CJ walking, running, turning the camera; the port's traces are compared by time_ms
#           with tools/sim_rate_compare.py;
#   route - the Greenwood driven along tools/routes/grove-b.route (-SaVehicleLog): the car's path
#           against route time, compared with tools/compare_vehicle_route.py;
#   world - a minute of the world with population and traffic (no scripts): the "Sim rate:" lines
#           (clock, step cost, cars and peds every 10 s of game time).
#
#   tools\run_sim_rate_check.ps1 [-Rates 30,60,120] [-Kinds trace,route,world] [-Trace <file>]
#       [-From 0] [-To -1] [-Seconds 70] [-Extra "-SaSimRateExe" -Tag exe]
#
# -Game picks the executable: by default build\package-check\Windows\SaUnreal.exe of this
# checkout (tools\build-game.ps1, then tools\link-package.ps1), else the main checkout's package.
param(
    [int[]]$Rates = @(30, 60, 120),
    [string[]]$Kinds = @('trace', 'route', 'world'),
    [string]$Trace = (Join-Path (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT) 'build\traces\SaTrace-20261115-223146.txt'),
    [int]$From = 0,
    [int]$To = -1,
    [int]$Seconds = 70,
    [string]$Extra = '',
    [string]$Tag = '',
    [string]$Game = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
if (-not $Game) {
    $local = Join-Path $root 'build\package-check\Windows\SaUnreal.exe'
    $Game = if (Test-Path $local) { $local } else { (Join-Path (& "$PSScriptRoot\sa_path.ps1" SA_MAIN_CHECKOUT) 'build\package-play\Windows\SaUnreal.exe') }
}
if (-not (Test-Path $Game)) { Write-Output "no game at $Game"; exit 2 }
$out = Join-Path $root 'build\sim-rate'
New-Item -ItemType Directory -Force $out | Out-Null
$common = "/Game/Maps/WorldStream -d3d11 -SaClock=12:00 -SaWeather=0 -RenderOffscreen -windowed -ResX=1280 -ResY=720 " +
    "-nosound -unattended `"-SaContentRoot=$Content`" " +
    "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`""

function Run([string]$Name, [string]$Arguments, [int]$Limit) {
    $log = Join-Path $out "$Name.log"
    Remove-Item $log -Force -ErrorAction SilentlyContinue
    . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
    $process = Start-Process -FilePath $Game -ArgumentList "$common $Arguments $Extra `"-abslog=$log`"" -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    if (-not $process.WaitForExit($Limit * 1000)) { Stop-Process -Id $process.Id -Force -Confirm:$false }
    Write-Host "$Name exit $($process.ExitCode)"
    return $log
}

foreach ($kind in $Kinds) {
    $files = @()
    foreach ($hz in $Rates) {
        $name = "$kind-$hz$Tag"
        switch ($kind) {
            'trace' {
                $file = Join-Path $out "$name.txt"
                Remove-Item $file -Force -ErrorAction SilentlyContinue
                $range = "-SaTraceFrom=$From" + $(if ($To -ge 0) { " -SaTraceTo=$To" } else { '' })
                Run $name ("-SaSimHz=$hz -SaNoScripts -SaNoPopulation -SaPed `"-SaTraceInput=$Trace`" -SaTraceResample " +
                    "`"-SaTrace=$file`" $range -SaTraceStart=300 -SaBootstrapSmokeSeconds=3600") 3600 | Out-Null
                $files += $file
            }
            'route' {
                $file = Join-Path $out "$name.csv"
                Remove-Item $file -Force -ErrorAction SilentlyContinue
                $route = Join-Path $root 'tools\routes\grove-b.route'
                Run $name ("-SaSimHz=$hz -SaNoScripts -SaNoPopulation -SaPed -SaVehicle=greenwoo -SaVehicleAt=2475,-1658.75,90,13.1 " +
                    "`"-SaVehicleRoute=$route`" `"-SaVehicleLog=$file`"") 600 | Out-Null
                $files += $file
            }
            'world' {
                $log = @(Run $name "-SaSimHz=$hz -SaNoScripts -SaPed -SaBootstrapSmokeSeconds=$Seconds" ($Seconds + 600))[-1]
                Select-String -Path $log -Pattern 'Sim rate:|Fixed step:' | ForEach-Object { $_.Line -replace '^.*LogSaBootstrap: (Display: )?', '' }
            }
        }
    }
    if ($kind -eq 'trace' -and $files.Count -gt 1) {
        python (Join-Path $PSScriptRoot 'sim_rate_compare.py') @files
    }
    if ($kind -eq 'route' -and $files.Count -gt 1) {
        for ($i = 1; $i -lt $files.Count; ++$i) {
            Write-Output "route: $($files[$i]) against $($files[0])"
            python (Join-Path $PSScriptRoot 'compare_vehicle_route.py') $files[0] $files[$i] --by time
        }
    }
}
