# Builds FrameCapture.asi (tools/frame-capture/FrameCapture.cpp) (Win32, static CRT) into build\frame-capture with the MSVC x86
# tools of the newest Visual Studio. Nothing is copied into a game folder.
$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$source = Join-Path $PSScriptRoot 'FrameCapture.cpp'
$out = Join-Path $root 'build\frame-capture'
New-Item -ItemType Directory -Force $out | Out-Null

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found: Visual Studio is not installed.' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'No Visual Studio with the MSVC x86 tools.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'

$asi = Join-Path $out 'FrameCapture.asi'
$cl = 'cl /nologo /std:c++17 /O2 /W4 /WX /MT /GS- /D_CRT_SECURE_NO_WARNINGS /LD ' +
    "`"$source`" /Fo`"$out\\`" /Fe`"$asi`" /link /NOLOGO /INCREMENTAL:NO /NOIMPLIB /NOEXP user32.lib"
cmd /c "`"$vcvars`" x86 >nul && $cl"
if ($LASTEXITCODE -ne 0) { throw "cl failed with exit code $LASTEXITCODE." }
Write-Host "Built $asi"
