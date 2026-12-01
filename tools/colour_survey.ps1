# The colour survey end to end (tools/colour_survey.py, docs/notes/colour-survey.ru.md):
#   -Original : frames of the clean original (tools\capture_original.ps1, a borderless window:
#               only when the user is not playing) with the places' heights resolved over the ground;
#   -Port     : the port's frames of the same cameras in one off-screen run (-SaSurvey);
#   then the comparison sheets and numbers in <Out>\survey-<Label>.html / .csv.
#
#   tools\colour_survey.ps1 -Original -Port -Package build\package-play -Label before
#   tools\colour_survey.ps1 -Port -Package build\package-play -Label after -Only 'grove|sm-'
#   tools\colour_survey.ps1 -Original -Port -Only 'grove-noon|lv-strip-noon' -Suffix -nofilter -Flags nofilter `
#       -Extra -SaNoColourFilter -Label nofilter      (bisection: both without the colour filter)
# Normal priority, -RenderOffscreen, never a visible port window.
param(
    [switch]$Original,
    [switch]$Port,
    [string]$Package = 'build\package-play',
    [string]$Out = 'build\survey',
    [string]$Label = 'before',
    [string]$Only = '',
    [string]$Suffix = '',
    [string]$Flags = '',
    [string]$Extra = '',
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT),
    [string]$GameDir = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR -Optional),
    [double]$Seconds = 8
)
# The gta_sa.exe whose tables the port reads (sounds, animation groups, menus): the converted
# content need not sit inside the game folder (docs/visual-checks.md).
$gameDirArg = if ($GameDir) { "`"-SaGameDir=$GameDir`"" } else { '' }
$root = Split-Path -Parent $PSScriptRoot
$outDir = if ([IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force $outDir | Out-Null
$onlyArgs = @(); if ($Only) { $onlyArgs += @('--only', $Only) }; if ($Suffix) { $onlyArgs += @("--suffix=$Suffix") }
if ($Original) {
    $flagArgs = if ($Flags) { @("--flags=$Flags") } else { @() }
    python (Join-Path $PSScriptRoot 'colour_survey.py') shots --out $outDir @onlyArgs @flagArgs
    & (Join-Path $PSScriptRoot 'capture_original.ps1') -ShotFile (Join-Path $outDir 'original_shots.txt') -Out (Join-Path $outDir 'original') |
        Where-Object { $_ -match '^(missing|  Done)' }
}
if ($Port) {
    python (Join-Path $PSScriptRoot 'colour_survey.py') resolve --out $outDir @onlyArgs
    $packageRoot = if ([IO.Path]::IsPathRooted($Package)) { $Package } else { Join-Path $root $Package }
    $game = Join-Path $packageRoot 'Windows\SaUnreal.exe'
    $shotsDir = Join-Path $packageRoot 'Windows\SaUnreal\Saved\Screenshots'
    $prefix = "survey-$Label-"
    $log = Join-Path $outDir "port-$Label.log"
    $shotFile = (Join-Path $outDir 'port_shots.txt') -replace '\\', '/'
    $count = @(Get-Content $shotFile | Where-Object { $_ }).Count
    $arguments = "/Game/Maps/WorldStream -d3d11 -RenderOffscreen -windowed -ResX=2560 -ResY=1440 -nosound -unattended " +
        "-SaNoScripts -SaNoPopulation `"-SaSurvey=$shotFile`" -SaSurveySeconds=$Seconds -SaSurveyPrefix=$prefix $Extra " +
        "`"-SaContentRoot=$Content`" $gameDirArg `"-ini:Engine:[/Script/Engine.Engine]:LocalPlayerClassName=/Script/SaUnreal.SaLocalPlayer`" " +
        "`"-abslog=$log`""
    . (Join-Path $PSScriptRoot 'gpu_lock.ps1')   # one game on the GPU at a time
    $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try { $process.PriorityClass = 'Normal' } catch {}
    if (-not $process.WaitForExit([int](($count * ($Seconds + 4) + 240) * 1000))) {
        Stop-Process -Id $process.Id -Force -Confirm:$false
        Write-Output "port run timed out (log $log)"
    }
    $portDir = Join-Path $outDir "port-$Label"
    New-Item -ItemType Directory -Force $portDir | Out-Null
    Get-ChildItem $shotsDir -Filter "$prefix*.png" -ErrorAction SilentlyContinue | ForEach-Object {
        Move-Item $_.FullName (Join-Path $portDir ($_.Name.Substring($prefix.Length))) -Force
    }
    python (Join-Path $PSScriptRoot 'colour_survey.py') compare --out $outDir --port $portDir --label $Label @onlyArgs
}
