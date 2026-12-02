# The game arguments of a renderer profile (docs/adr/0156-deferred-package.ru.md): the keys of
# Config/Custom/<Renderer>/DefaultEngine.ini as -ini:Engine:[Section]:Key=Value arguments. A cooked
# Development game never reads Config/Custom (CustomConfig would have to be compiled into the target,
# which the installed engine's shared build environment refuses), so a package cooked with that
# profile must be started with them; otherwise it starts the forward renderer against deferred shaders.
#
#   tools\renderer_args.ps1 -Renderer Deferred          prints the arguments
#   (a caller puts them after the map: the engine reads the map from the first token, a "-" there
#   opens GameDefaultMap)
#   tools\renderer_args.ps1 -Game <exe>                 the arguments a package's game needs: those of
#                                                       its renderer.txt for the inner game
#                                                       (Windows\SaUnreal\Binaries\Win64\SaUnreal.exe);
#                                                       nothing for the launcher Windows\SaUnreal.exe,
#                                                       which carries them (-Patch), or for a forward package
#   tools\renderer_args.ps1 -Renderer Deferred -Patch <package>\Windows\SaUnreal.exe
#                                                       appends /Game/Maps/WorldStream and them to the
#                                                       arguments the launcher passes to the inner
#                                                       game (its RCDATA resource 202,
#                                                       written by UnrealAutomationTool's staging,
#                                                       Win/WinPlatform.Automation.cs); idempotent
#   tools\renderer_args.ps1 -Read <package>\Windows\SaUnreal.exe
#                                                       prints the launcher's resource 202
# Used by tools\package.ps1 -Renderer, tools\perf_routes.ps1, tools\capture_view.ps1 and
# tools\record_pso.ps1. Shipping ignores -ini: (ALLOW_INI_OVERRIDE_FROM_COMMANDLINE): no deferred
# Shipping package.
param(
    [ValidateSet('', 'Forward', 'Deferred')][string]$Renderer = '',
    [string]$Game = '',
    [string]$Patch = '',
    [string]$Read = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

function Get-RendererArgs([string]$name) {
    if (-not $name -or $name -eq 'Forward') { return '' }
    $ini = Join-Path $root "Config\Custom\$name\DefaultEngine.ini"
    if (-not (Test-Path $ini)) { throw "no renderer profile $ini" }
    $section = ''
    $out = @("-SaRenderer=$name")
    foreach ($raw in Get-Content $ini) {
        $line = $raw.Trim()
        if (-not $line -or $line.StartsWith(';')) { continue }
        if ($line -match '^\[(.+)\]$') { $section = $Matches[1]; continue }
        if ($line.StartsWith('!')) { continue }   # ClearArray: cooker only
        if ($line -notmatch '^([+-]?[A-Za-z0-9_.]+)=(\S+)$') { throw "${ini}: unsupported line '$line' (Key=Value without spaces or commas)" }
        if ($Matches[2].Contains(',')) { throw "${ini}: a comma in '$line' would split the -ini: argument" }
        if (-not $section) { throw "${ini}: '$line' outside a section" }
        $out += "-ini:Engine:[$section]:$($Matches[1])=$($Matches[2])"
    }
    return ($out -join ' ')
}

# The launcher's resources (BootstrapPackagedGame): 201 the inner exe's path, 202 its arguments,
# UTF-16 with a terminating zero, RT_RCDATA, language 1033 (Win/WinResources.cs).
$native = @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class SaLauncherResource {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string name, IntPtr file, uint flags);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool FreeLibrary(IntPtr module);
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr FindResourceEx(IntPtr module, IntPtr type, IntPtr name, ushort language);
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr LoadResource(IntPtr module, IntPtr info);
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr LockResource(IntPtr data);
    [DllImport("kernel32.dll", SetLastError = true)] static extern uint SizeofResource(IntPtr module, IntPtr info);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr BeginUpdateResource(string file, bool deleteExisting);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool UpdateResource(IntPtr update, IntPtr type, IntPtr name, ushort language, byte[] data, uint size);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool EndUpdateResource(IntPtr update, bool discard);
    const uint LOAD_LIBRARY_AS_DATAFILE = 0x2, LOAD_LIBRARY_AS_IMAGE_RESOURCE = 0x20;
    const int RT_RCDATA = 10;
    const ushort English = 1033;
    public static string Read(string file, int id) {
        IntPtr module = LoadLibraryEx(file, IntPtr.Zero, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (module == IntPtr.Zero) throw new Exception("LoadLibraryEx failed: " + Marshal.GetLastWin32Error());
        try {
            IntPtr info = FindResourceEx(module, new IntPtr(RT_RCDATA), new IntPtr(id), English);
            if (info == IntPtr.Zero) return null;
            uint size = SizeofResource(module, info);
            IntPtr data = LockResource(LoadResource(module, info));
            byte[] bytes = new byte[size];
            Marshal.Copy(data, bytes, 0, (int)size);
            return Encoding.Unicode.GetString(bytes).TrimEnd('\0');
        } finally { FreeLibrary(module); }
    }
    public static void Write(string file, int id, string text) {
        byte[] bytes = Encoding.Unicode.GetBytes(text + "\0");
        IntPtr update = BeginUpdateResource(file, false);
        if (update == IntPtr.Zero) throw new Exception("BeginUpdateResource failed: " + Marshal.GetLastWin32Error());
        if (!UpdateResource(update, new IntPtr(RT_RCDATA), new IntPtr(id), English, bytes, (uint)bytes.Length)) {
            int error = Marshal.GetLastWin32Error();
            EndUpdateResource(update, true);
            throw new Exception("UpdateResource failed: " + error);
        }
        if (!EndUpdateResource(update, false)) throw new Exception("EndUpdateResource failed: " + Marshal.GetLastWin32Error());
    }
}
'@

if ($Read -or $Patch) {
    if (-not ('SaLauncherResource' -as [type])) { Add-Type -TypeDefinition $native }
}
if ($Read) {
    $file = (Resolve-Path $Read).Path
    "201: $([SaLauncherResource]::Read($file, 201))"
    "202: $([SaLauncherResource]::Read($file, 202))"
    exit 0
}
if ($Patch) {
    if (-not $Renderer) { throw '-Patch needs -Renderer' }
    $file = (Resolve-Path $Patch).Path
    $current = [SaLauncherResource]::Read($file, 202)
    if ($null -eq $current) { throw "$file has no launcher arguments (resource 202): not a staged Windows\<Project>.exe" }
    $extra = Get-RendererArgs $Renderer
    # The engine takes the map from the first command-line token after the project name and falls
    # back to GameDefaultMap when it starts with "-" (UnrealEngine.cpp, the default map from the
    # command line), and the launcher puts these arguments before the caller's: so the map goes
    # first here. Every run script opens /Game/Maps/WorldStream; a caller's own map token later on
    # the line is ignored (another map: the inner game with tools\renderer_args.ps1 -Game).
    # Idempotent: the arguments of an earlier patch are replaced, not repeated.
    $base = ($current -replace '\s+(/Game/Maps/WorldStream\s+)?-SaRenderer=.*$', '').Trim()
    $wanted = if ($extra) { "$base /Game/Maps/WorldStream $extra" } else { $base }
    if ($wanted -ne $current) { [SaLauncherResource]::Write($file, 202, $wanted) }
    $check = [SaLauncherResource]::Read($file, 202)
    if ($check -ne $wanted) { throw "the launcher's arguments read back differ: '$check'" }
    Write-Output "launcher arguments: $check"
    exit 0
}
if ($Game) {
    $full = [IO.Path]::GetFullPath($Game)
    $dir = Split-Path $full
    # Only the inner game needs them; the launcher passes its own (-Patch).
    if ((Split-Path -Leaf $dir) -ne 'Win64') { return '' }
    # <package>\Windows\SaUnreal\Binaries\Win64
    $package = Split-Path (Split-Path (Split-Path (Split-Path $dir)))
    $marker = Join-Path $package 'renderer.txt'
    if (-not (Test-Path $marker)) { return '' }
    return (Get-RendererArgs ((Get-Content $marker -Raw).Trim()))
}
Get-RendererArgs $Renderer
