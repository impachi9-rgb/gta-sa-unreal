# Points a CMake build directory at the local gta_sa.exe and the converted content, so that every
# executable comparison runs instead of being skipped.
#
#   tools\configure_oracles.ps1                       build\headless, the default installation
#   tools\configure_oracles.ps1 -Build build\x -Game "D:\...\gta sa glb"
#   tools\configure_oracles.ps1 -Game <game> -Content <step 0 Out>\content
#                                                     an unconverted game and the output of step 0
#   tools\configure_oracles.ps1 -WhatIf               only list what would be set
#
# Only gta_sa.exe is required (the quick path of ONBOARDING.md). Without converted content (no
# -Content and no content folder in the game folder) the content and data options stay empty and
# their comparisons are skipped; the comparisons that read only the executable run. Without the
# pinned gta-reversed checkout (SA_GTA_REVERSED_ROOT) the upstream differential test is skipped.
#
# Each SA_<FEATURE>_EXE that is empty in the cache gets the executable; empty content and data
# options get the matching folder. Values already set are kept. Options that need files made by
# hand (frame logs of the original, a save, settings files) stay empty and are listed. Then the
# script reconfigures; `cmake --build <dir> --target oracle_fixtures` produces the fixtures (a
# build step, long the first time) and ctest runs the comparisons.
param(
    [string]$Build = 'build\headless',
    [string]$Game = (& "$PSScriptRoot\sa_path.ps1" SA_GAME_DIR),
    # Converted content (step 0's <Out>\content); default SA_CONTENT_ROOT, else <Game>\content.
    [string]$Content = (& "$PSScriptRoot\sa_path.ps1" SA_CONTENT_ROOT -Optional),
    [string]$Pinned = (& "$PSScriptRoot\sa_path.ps1" SA_GTA_REVERSED_ROOT -Optional),
    [switch]$WhatIf
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$buildDir = if ([IO.Path]::IsPathRooted($Build)) { $Build } else { Join-Path $repo $Build }
$cache = Join-Path $buildDir 'CMakeCache.txt'
if (-not (Test-Path -LiteralPath $cache)) { throw "no CMakeCache.txt in $buildDir" }

function Slash([string]$p) { $p -replace '\\', '/' }
$exe = Slash (Join-Path $Game 'gta_sa.exe')
if (-not $Content) { $Content = Join-Path $Game 'content' }
$hasContent = Test-Path -LiteralPath (Join-Path $Content 'data')
$content = Slash $Content
$data = "$content/data"
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "no executable $exe" }
$expectedHash = '237DCD1B36CB3B552F8B9968FD3E6478C6B6F724A71BD4F70DF409ED2EF0E059'
$actualHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
if ($actualHash -ne $expectedHash) {
    throw ("Unsupported executable at {0}. Expected GTA San Andreas 1.0 US (SHA-256 {1}), found {2}. " +
        'Point -Game at the folder containing the supported gta_sa.exe.') -f $exe, $expectedHash, $actualHash
}
if (-not $hasContent) { Write-Host "no converted content at $content`: content and data options stay empty" }
if (-not $Pinned) { Write-Host 'no pinned gta-reversed (SA_GTA_REVERSED_ROOT): the upstream differential test stays off' }

# Options whose folder is not the content root.
$special = @{
    'SA_COLLISION_DIR' = "$content/collision"
    'SA_PATHFIND_DATA' = "$content/paths"
    'SA_WATER_DATA' = $data
    'SA_GANG_WARS_DATA' = $data
    'SA_TIMECYCLE_DAT' = "$data/timecyc.dat"
    'SA_SHOPS_DATA' = "$data/shopping.dat"
}
if ($Pinned) { $special['SA_GTA_REVERSED_ROOT'] = Slash $Pinned }
# The audio data checks read the game's own audio\ folder; with gta_sa.exe alone they stay off.
$hasAudio = Test-Path -LiteralPath (Join-Path $Game 'audio')
if ($hasAudio) { $special['SA_AUDIO_GAME_DIR'] = Slash $Game }
# Options that read the converted content rather than the executable.
$contentOnly = @('SA_COLLISION_DIR', 'SA_PATHFIND_DATA', 'SA_WATER_DATA', 'SA_GANG_WARS_DATA',
    'SA_TIMECYCLE_DAT', 'SA_SHOPS_DATA')
# Data-file folders: content/data rather than the content root.
$dataDirs = 'SA_HANDLING_DATA', 'SA_PEDSTATS_DATA', 'SA_POPCYCLE_DATA', 'SA_POPULATION_DATA',
    'SA_SURFACES_DATA', 'SA_WEAPON_DATA', 'SA_ZONES_DATA'

$set = [ordered]@{}
$left = @()
$noContent = @()
foreach ($line in Get-Content -LiteralPath $cache) {
    if ($line -notmatch '^(SA_\w+):(FILEPATH|PATH|STRING)=(.*)$') { continue }
    $name, $type, $value = $Matches[1], $Matches[2], $Matches[3]
    if ($value) { continue }
    $new = if (-not $hasContent -and $contentOnly -contains $name) { $null }
        elseif ($special.ContainsKey($name)) { $special[$name] }
        elseif ($name -match '_EXE$') { $exe }
        elseif ($type -ne 'PATH') { $null }   # a file: only the special ones are known
        elseif (-not $hasContent) { $null }
        elseif ($dataDirs -contains $name) { $data }
        elseif ($name -match '_(CONTENT|DATA)$') { $content }
        else { $null }
    if ($new) { $set[$name] = $new }
    elseif (-not $hasContent -and $name -match '_(CONTENT|DATA|DIR|DAT)$') { $noContent += $name }
    else { $left += $name }
}

# Some oracles read the content next to the executable (<exe folder>\content, the layout of a
# converted installation) instead of a content option: their CMake block takes the directory of
# SA_<X>_EXE and names a content/ path under it without an EXISTS guard. Without that folder their
# fixture script fails at build time, so leave those executable options empty.
$hasExeContent = Test-Path -LiteralPath (Join-Path $Game 'content\data')
if (-not $hasExeContent) {
    $cmakeAll = @(Join-Path $repo 'CMakeLists.txt') + @(Get-ChildItem (Join-Path $repo 'cmake') -Filter *.cmake | ForEach-Object FullName)
    foreach ($f in $cmakeAll) {
        $text = Get-Content -LiteralPath $f -Raw
        foreach ($m in [regex]::Matches($text, 'get_filename_component\((\w+) "\$\{(SA_\w+_EXE)\}" DIRECTORY\)')) {
            $var, $opt = $m.Groups[1].Value, $m.Groups[2].Value
            $uses = $text.Contains('${' + $var + '}/content')
            $guarded = $text.Contains('EXISTS "${' + $var + '}/')
            if ($uses -and -not $guarded -and $set.Contains($opt)) { $set.Remove($opt); $noContent += $opt }
        }
    }
}
if (-not $hasAudio) { Write-Host "no audio folder in $Game`: SA_AUDIO_GAME_DIR stays empty" }

# Without content, an executable option whose comparison also needs a content option would stop
# the configure ("... require both ..."): leave it empty too. Pairs: the same prefix
# (SA_WATER_EXE / SA_WATER_DATA) and every `if(SA_<A>_EXE AND SA_<B>)` in the CMake files.
if ($noContent.Count) {
    $pairs = @{}
    $cmakeFiles = @(Join-Path $repo 'CMakeLists.txt') + @(Get-ChildItem (Join-Path $repo 'cmake') -Filter *.cmake | ForEach-Object FullName)
    foreach ($f in $cmakeFiles) {
        foreach ($m in [regex]::Matches((Get-Content -LiteralPath $f -Raw), 'if\((SA_\w+_EXE) AND (SA_\w+)\)')) {
            $pairs[$m.Groups[1].Value] = @($pairs[$m.Groups[1].Value]) + $m.Groups[2].Value
        }
    }
    foreach ($k in @($set.Keys)) {
        if ($k -notmatch '^(SA_\w+)_EXE$') { continue }
        $prefix = $Matches[1]
        $needs = @($noContent | Where-Object { $_ -like "${prefix}_*" }) + @($pairs[$k] | Where-Object { $noContent -contains $_ })
        if ($needs.Count) { $set.Remove($k); $noContent += $k }
    }
}

foreach ($k in $set.Keys) { Write-Host ("set   {0} = {1}" -f $k, $set[$k]) }
foreach ($k in $left) { Write-Host "empty $k (needs files made by hand)" }
if ($noContent.Count) { Write-Host ("empty {0} content and data options (no converted content): {1}" -f $noContent.Count, ($noContent -join ' ')) }
if ($WhatIf -or -not $set.Count) { return }

$defines = @($set.Keys | ForEach-Object { "-D$_=$($set[$_])" })
& cmake -S $repo -B $buildDir @defines | Select-Object -Last 3
if ($LASTEXITCODE) { throw "cmake configure failed" }
