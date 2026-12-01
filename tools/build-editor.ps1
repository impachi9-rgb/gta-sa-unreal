param(
    [Parameter(Mandatory = $true)]
    [string]$UnrealRoot
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$engineRoot = (Resolve-Path -LiteralPath $UnrealRoot).Path
$buildScript = Join-Path $engineRoot 'Engine\Build\BatchFiles\Build.bat'
$versionFile = Join-Path $engineRoot 'Engine\Build\Build.version'
if (!(Test-Path -LiteralPath $buildScript) -or !(Test-Path -LiteralPath $versionFile)) {
    throw 'UnrealRoot must contain Engine\Build\BatchFiles\Build.bat and Engine\Build\Build.version.'
}
$engineVersion = Get-Content -LiteralPath $versionFile -Raw | ConvertFrom-Json
if ($engineVersion.MajorVersion -ne 5 -or $engineVersion.MinorVersion -ne 8) {
    throw 'This bootstrap targets Unreal Engine 5.8; review the target rules before changing engine versions.'
}
& $buildScript SaUnrealEditor Win64 Development "-Project=$projectRoot\SaUnreal.uproject" -WaitMutex -NoHotReloadFromIDE
if ($LASTEXITCODE -ne 0) {
    throw "Unreal editor build failed with exit code $LASTEXITCODE."
}
$evidenceRoot = Join-Path $projectRoot 'references'
New-Item -ItemType Directory -Path $evidenceRoot -Force | Out-Null
Copy-Item -LiteralPath $versionFile -Destination (Join-Path $evidenceRoot 'verified-engine-build.json')

