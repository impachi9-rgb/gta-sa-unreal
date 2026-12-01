# Prints one machine-specific path for the tools (the PowerShell twin of tools/sa_paths.py):
# the environment variable of that name, else the same key in ~/.sa-unreal/paths.json, else a
# default derived from another name. Used in parameter defaults:
#   [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT)
# Names and their meaning: tools/sa_paths.py and docs/bootstrap.md ("Local paths").
param(
    [Parameter(Mandatory = $true)][string]$Name,
    # Return $null instead of stopping when the name is not configured (optional inputs).
    [switch]$Optional
)

$derived = @{
    'SA_CONTENT_ROOT'      = @('SA_GAME_DIR', 'content')
    'SA_EXE'               = @('SA_GAME_DIR', 'gta_sa.exe')
    'SA_CONVERTER'         = @('SA_GAME_DIR', 'ResourceConverter.exe')
    'SA_GTA_REVERSED'      = @('SA_REFS_DIR', 'gta-reversed')
    'SA_GTA_REVERSED_ROOT' = @('SA_REFS_DIR', 'gta-reversed-pinned')
}
$configPath = Join-Path $HOME '.sa-unreal\paths.json'
$config = $null
if (Test-Path -LiteralPath $configPath) { $config = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json }

function Resolve-SaName([string]$n) {
    $value = [Environment]::GetEnvironmentVariable($n)
    if ($value) { return $value }
    if ($config -and $config.PSObject.Properties[$n] -and $config.$n) { return [string]$config.$n }
    if ($derived.ContainsKey($n)) {
        $root = Resolve-SaName $derived[$n][0]
        if ($root) { return (Join-Path $root $derived[$n][1]) }
        return $null
    }
    if ($n -eq 'SA_MAIN_CHECKOUT') {
        $common = git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir 2>$null
        if ($LASTEXITCODE -eq 0 -and $common) { return (Split-Path -Parent ($common -replace '/', '\')) }
    }
    return $null
}

$result = Resolve-SaName $Name
if (-not $result -and -not $Optional) {
    throw "$Name is not set: set the environment variable or add it to $configPath (tools/sa_paths.example.json, docs/bootstrap.md)"
}
# The scripts have always passed the content root with forward slashes (game command lines) and
# every other path with backslashes; keep that whatever the configuration uses.
if ($result) {
    if ($Name -eq 'SA_CONTENT_ROOT') { $result = $result.Replace('\', '/') } else { $result = $result.Replace('/', '\') }
}
$result
