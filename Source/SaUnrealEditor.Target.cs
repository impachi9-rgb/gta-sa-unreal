using UnrealBuildTool;

public class SaUnrealEditorTarget : TargetRules
{
    public SaUnrealEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.Add("SaUnreal");
        SaVendorPlugins.Enable(this, Target); // SaUnreal.Target.cs
    }
}

