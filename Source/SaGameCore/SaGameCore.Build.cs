using UnrealBuildTool;

public class SaGameCore : ModuleRules
{
    public SaGameCore(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        bUseUnity = false;
        CppStandard = CppStandardVersion.Cpp20;
        // The core reproduces the game's float results; game targets default to /fp:fast,
        // which reassociates them (a clock exactly on a minute stepped the weather list).
        FPSemantics = FPSemanticsMode.Precise;
        if (Target.LinkType != TargetLinkType.Monolithic)
        {
            PublicDefinitions.Add("SA_CORE_SHARED=1");
            PrivateDefinitions.Add("SA_CORE_BUILD=1");
        }
        PrivateDependencyModuleNames.Add("Core");
    }
}

