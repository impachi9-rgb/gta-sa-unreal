using System.IO;
using UnrealBuildTool;

public class SaUnreal : ModuleRules
{
    public SaUnreal(ReadOnlyTargetRules Target) : base(Target)
    {
        // Shared engine PCH: without it every file parses the engine headers again (40-60 s each).
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "Json", "RenderCore", "RHI", "SaGameCore", "ProceduralMeshComponent", "ImageWrapper", "AudioMixer" });
        // The screen passes of the heat haze (ScreenPass.h, FScreenPassVS, post process inputs).
        PrivateDependencyModuleNames.Add("Renderer");
        // FViewInfo::ViewRect, the view's rectangle at the render scale (SaBootstrapStencilShadows.cpp,
        // bug 337): FSceneView carries only the output's UnscaledViewRect. Only the class layout is
        // read, nothing of the renderer is linked.
        PrivateIncludePaths.AddRange(new[] {
            Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Private"),
            Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Internal") });
        // UGameMapsSettings: the map of a Shipping build's command line (SaUnrealModule.cpp).
        PrivateDependencyModuleNames.Add("EngineSettings");
        // Slate: the game window's settings (UGameUserSettings) for the game menu's display mode.
        PrivateDependencyModuleNames.AddRange(new[] { "Slate", "SlateCore" });
        // IPlatformInputDeviceMapper and FNullPlatformApplicationMisc (SaInputLatency.cpp, ADR 0171):
        // the monolithic game links them anyway, the editor's DLL needs the module named.
        PrivateDependencyModuleNames.Add("ApplicationCore");
        // The editor loads Engine as a DLL, which does not export FSimpleElementPS: its passes draw
        // with SaEditorShaders' copy (SaElementPixelShader.h, ADR 0146).
        if (Target.Type == TargetType.Editor)
        {
            PrivateDependencyModuleNames.Add("SaEditorShaders");
            PrivateDefinitions.Add("SA_EDITOR_SHADERS=1");
        }
        // SaUnreal.Target.cs takes the local icon when it exists: tracking it makes UnrealBuildTool
        // drop its cached makefile when the icon is replaced or deleted (bug 234). Its first
        // appearance is not seen: touch SaUnreal.Target.cs then (docs/bootstrap.md, Game icon).
        if (Target.ProjectFile != null)
        {
            string LocalIcon = Path.Combine(Target.ProjectFile.Directory.FullName, "Build", "Windows", "Application.local.ico");
            if (File.Exists(LocalIcon))
            {
                ExternalDependencies.Add(LocalIcon);
            }
        }
    }
}

