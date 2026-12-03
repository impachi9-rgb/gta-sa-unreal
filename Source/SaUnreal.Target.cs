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
        SaVendorPlugins.Enable(this, Target);
    }
}

// Vendor upscaler and frame generation plugins (DLSS, FSR, XeSS) a developer installs locally
// under Plugins/Vendor (git-ignored): their licences are not GPL-compatible, so none is in the
// repository, and a package built with one must not be published (docs/notes/upscalers.ru.md,
// docs/adr/0153-render-scale.ru.md). Each plugin found there is enabled; without any, the build
// is the same as before. The game only sets their console variables (SaGraphicsOptions.cpp).
public static class SaVendorPlugins
{
    public static void Enable(TargetRules Rules, TargetInfo Target)
    {
        if (Target.ProjectFile == null)
        {
            return;
        }
        string Folder = Path.Combine(Target.ProjectFile.Directory.FullName, "Plugins", "Vendor");
        if (!Directory.Exists(Folder))
        {
            return;
        }
        foreach (string Descriptor in Directory.GetFiles(Folder, "*.uplugin", SearchOption.AllDirectories))
        {
            // A plugin in the project's Plugins folder without "EnabledByDefault": false is enabled
            // by the engine already. EnablePlugins is refused for a target on the installed
            // engine's shared build environment ("Explicitly enabling and disabling plugins for a
            // target is only supported when using a unique build environment"), so only those that
            // opt out are added, and only where the environment allows it.
            string Name = Path.GetFileNameWithoutExtension(Descriptor);
            bool OptsOut = File.ReadAllText(Descriptor).Replace(" ", "").Contains("\"EnabledByDefault\":false");
            if (OptsOut && Rules.BuildEnvironment == TargetBuildEnvironment.Unique)
            {
                Rules.EnablePlugins.Add(Name);
            }
            System.Console.WriteLine("SaUnreal: vendor plugin " + Name + (OptsOut && Rules.BuildEnvironment != TargetBuildEnvironment.Unique
                ? " found but disabled by its descriptor (shared build environment)" : " enabled")
                + " (" + Descriptor + "); do not publish this build.");
        }
    }
}

