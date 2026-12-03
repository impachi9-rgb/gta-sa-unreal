# Off-screen frames of a wire-heavy place under each anti-aliasing method, and their wire
# continuity (ADR 0203, docs/notes/wire-aa.ru.md). One tools\capture_view.ps1 run per method at
# 2560x1440 on Direct3D 12, the frames moved to -Out as <Place>-<Tag>-<method>.png, then
# tools\wire_continuity.py over -Roi (sky behind the wires) of all of them.
#
#   tools\wire_aa_frames.ps1 -Package build\package-branch1 -Tag on
#   tools\wire_aa_frames.ps1 -Package build\package-branch1 -Tag exe -Extra '-SaWireAAExe'
#   tools\wire_aa_frames.ps1 -Package build\package-play -Tag off     (content before the script)
#
# The default place is the Market crossing by the Watts Towers (CJ 2306, -1370, 24, heading 181),
# looking up at the traffic-light wires; the default region holds a far wire in clear sky.
param(
    [Parameter(Mandatory)] [string]$Package,
    [Parameter(Mandatory)] [string]$Tag,
    [string[]]$Methods = @('taa', 'tsr', 'smaa'),
    [string]$Place = 'market',
    [string]$Camera = '2306,-1370,25.6',
    [string]$LookAt = '2308,-1470,38',
    [string]$Roi = '628,695,730,760',
    [int]$Long = 50,
    [string]$Extra = '',
    [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$common = (git -C $root rev-parse --path-format=absolute --git-common-dir).Trim()
$main = Split-Path -Parent $common
if (-not $Out) { $Out = Join-Path $main 'build\original-frames\wire-aa' }
New-Item -ItemType Directory -Force $Out | Out-Null
# The player's own graphics file would switch on whatever they chose in the menu.
$userFiles = Join-Path $Out 'userfiles'
New-Item -ItemType Directory -Force $userFiles | Out-Null
$shots = Join-Path $Package 'Windows\SaUnreal\Saved\Screenshots'
$frames = @()
foreach ($method in $Methods) {
    $name = "wireaa-$Tag-$method"
    & (Join-Path $PSScriptRoot 'capture_view.ps1') -Package $Package -Name $name -Camera $Camera -LookAt $LookAt `
        -Rhi d3d12 -ResX 2560 -ResY 1440 -Extra "-SaFreezeClock -SaGfx=aa:$method `"-SaUserFiles=$userFiles`" $Extra" |
        Select-Object -First 1
    $target = Join-Path $Out "$Place-$Tag-$method.png"
    Move-Item -Force (Join-Path $shots "$name.png") $target
    Remove-Item -Force (Join-Path $Package "$name.log") -ErrorAction SilentlyContinue
    $frames += $target
}
python (Join-Path $PSScriptRoot 'wire_continuity.py') --roi $Roi --long $Long --json (Join-Path $Out "$Place-$Tag.json") @frames
