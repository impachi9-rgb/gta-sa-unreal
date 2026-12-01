using System.IO;
using UnrealBuildTool;

public class SaUnrealTarget : TargetRules
{
    public SaUnrealTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.Add("SaUnreal");

        // The exe's icon resource (also the window's and the taskbar's): a user's own icon at
        // Build/Windows/Application.local.ico (git-ignored, never committed: it may hold the
        // original game's artwork), else the tracked Build/Windows/Application.ico (bug 234).
        if (Target.ProjectFile != null)
        {
            string LocalIcon = Path.Combine(Target.ProjectFile.Directory.FullName, "Build", "Windows", "Application.local.ico");
            if (File.Exists(LocalIcon))
            {
                WindowsPlatform.ApplicationIcon = LocalIcon;
            }
        }
    }
}

