using UnrealBuildTool;

// Global shaders that the editor needs and Engine does not export (ADR 0146). Shader types must
// be registered before the global shader map is built, so the module loads at PostConfigInit
// (SaUnreal.uproject). It is UncookedOnly: the monolithic game uses the engine's own types.
public class SaEditorShaders : ModuleRules
{
    public SaEditorShaders(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "RenderCore", "RHI" });
        PrivateDependencyModuleNames.Add("Engine");
    }
}
