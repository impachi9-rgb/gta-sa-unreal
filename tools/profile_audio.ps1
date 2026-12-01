# The game thread cost of the audio (bug 275, docs/notes/audio.ru.md) in busy places: one
# off-screen run per case with sound on (no -nosound: the mix is pulled by the audio render thread
# as in play) and -SaProfileSystems' game thread scopes, then the "Systems ..." lines of each log.
#
#   tools\profile_audio.ps1 -Package build\package-branch1
#   tools\profile_audio.ps1 -Package build\package-play -Only traffic -Seconds 90
#
# Cases: traffic (downtown, on foot, full population), gunfight (the same place, an M4 fired at the
# passers-by) and gangwar (Grove Street attacked by a gang). Normal priority, -RenderOffscreen.
param(
    [string]$Package = 'build\package-play',
    [string]$Out = 'build\profile-audio',
    [string]$Only = '',
    [double]$Seconds = 60,
    [string]$Extra = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
)
$root = Split-Path -Parent $PSScriptRoot
$outDir = if ([IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$packageRoot = if ([IO.Path]::IsPathRooted($Package)) { $Package } else { Join-Path $root $Package }
$game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
$playerSettings = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'SA-Unreal User Files\sa_unreal.set'
$cases = [ordered]@{
    traffic  = '-SaPed -SaPedAt=1480,-1700,0'
    gunfight = '-SaPed -SaPedAt=1480,-1700,0 -SaWeapons=31:5000 -SaWeaponSlot=5 -SaPedAim -SaPedAimAtPed -SaPedFire'
    gangwar  = '-SaPed -SaPedAt=2495,-1665,0 -SaGangWarsActive "-SaGangWarsZone=IWD1:0:30;IWD4:1:30" -SaGangWarsAttackAt=8000'
}
. (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
foreach ($name in $cases.Keys) {
    if ($Only -and $name -notmatch $Only) { continue }
    $log = Join-Path $outDir "$name.log"
    $user = Join-Path $outDir "$name-user"
    Remove-Item $user -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force $user | Out-Null
    if (Test-Path $playerSettings) { Copy-Item $playerSettings $user }
    $arguments = "/Game/Maps/WorldStream -d3d11 -RenderOffscreen -windowed -ResX=1280 -ResY=720 -unattended " +
        "-SaClock=12:00 -SaWeather=0 -SaNoScripts $($cases[$name]) -SaProfileSystems -SaProfileSystemsNoToggle " +
        "-SaProfileSystemsWarmup=12 -SaPerf=audio-$name -SaPerfWarmup=12 -SaBootstrapSmokeSeconds=$Seconds $Extra " +
        "`"-SaContentRoot=$Content`" `"-SaUserFiles=$user`" " +
        "`"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" `"-abslog=$log`""
    $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    if (-not $process.WaitForExit([int](($Seconds + 180) * 1000))) {
        Stop-Process -Id $process.Id -Force -Confirm:$false
        Write-Output "$name timed out (log $log)"
    }
    Write-Output "== $name"
    Select-String -Path $log -Pattern 'Systems [a-z]+: game thread|frames=[0-9]+ p50|Sim rate: ' |
        ForEach-Object { $_.Line -replace '^.*?(Systems|Sim rate|[A-Za-z]+ frames=)', '$1' }
}
Exit-SaGpuLock
