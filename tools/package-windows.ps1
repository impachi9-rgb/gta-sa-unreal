param(
    [Parameter(Mandatory = $true)]
    [string]$UnrealRoot,
    [string]$Map = '/Game/Maps/GroveProbe',
    [string]$Archive = 'build\package-grove'
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$engineRoot = (Resolve-Path -LiteralPath $UnrealRoot).Path
$automation = Join-Path $engineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
$archiveRoot = Join-Path $projectRoot $Archive
& $automation BuildCookRun "-project=$projectRoot\SaUnreal.uproject" -targetplatform=Win64 `
    -clientconfig=Development -build -cook "-map=$Map" `
    -stage -pak -archive "-archivedirectory=$archiveRoot" -nop4 -unattended -utf8output -nocompileeditor
if ($LASTEXITCODE -ne 0) {
    throw "Windows prototype packaging failed with exit code $LASTEXITCODE."
}

