param(
    [Parameter(Mandatory = $true)]
    [string]$ContentRoot,
    [string]$Package = 'build\package-world',
    [int]$Seconds = 240,
    [string]$Name = 'world-flight',
    [string]$Extra = ''
)

# Roadmap P7 measurement: the packaged WorldStream level flies -SaFlyRoute across the map,
# offscreen and without sound, below normal priority (the user's PC stays usable). The
# frame recorder writes frame-time percentiles and memory under the package's Saved folder.
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $projectRoot "$Package\Windows\SaUnreal.exe"
if (!(Test-Path -LiteralPath $exe)) {
    throw "No packaged game at $exe; run tools/package-windows.ps1 -Map /Game/Maps/WorldStream -Archive $Package."
}
# Start-Process joins the arguments with spaces, so paths that contain spaces are quoted.
$arguments = @('/Game/Maps/WorldStream', "`"-SaContentRoot=$ContentRoot`"", '-RenderOffscreen', '-nosound',
    '-ResX=1280', '-ResY=720', '-windowed', "-SaFlythrough=$Seconds", "-SaPerf=$Name", '-SaPerfWarmup=10',
    '-SaClock=12:00', '-unattended', '-log', "`"-abslog=$projectRoot\Saved\Logs\$Name.log`"")
if ($Extra) {
    $arguments += $Extra.Split(' ')
}
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
$process = Start-Process -FilePath $exe -ArgumentList $arguments -PassThru -NoNewWindow
$process.PriorityClass = 'Normal'
$process.WaitForExit()
Select-String -LiteralPath "$projectRoot\Saved\Logs\$Name.log" -Pattern 'World:|LoadScene|Streaming:|Population|Perf |Bootstrap smoke' |
    ForEach-Object { $_.Line }
