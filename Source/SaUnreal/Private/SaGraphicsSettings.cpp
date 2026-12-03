#include "SaGraphicsSettings.h"
#include "SaScenarioSequence.h"
#include "SaUserFiles.h"

#include "CoreGlobals.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaGraphicsSettings, Log, All);

namespace
{
// per-process: the registry is the same for every run, but for the defaults the host sets once
// it knows the machine (SetModernDefault).
sa::gfx::Registry& BuiltRegistry()
{
    static sa::gfx::Registry Registry = []
    {
        sa::gfx::Registry Built;
        sa::gfx::AddBuiltinSettings(Built);
        return Built;
    }();
    return Registry;
}

// The current run's profile (reloaded when a scenario of a sequence starts: a fresh process
// would read the file again).
struct FRunState
{
    uint32 Generation = 0;
    bool bLoaded = false;
    bool bLoading = false;
    bool bSaving = true;
    FString Path;
    FString Switches;
    TOptional<sa::gfx::Profile> Profile;
    TOptional<sa::gfx::Profile> Running;
};

FRunState& Run()
{
    static FRunState State; // per-process, but reset per run by its Generation below
    return State;
}

void Load(const TCHAR* BaseLine)
{
    FRunState& S = Run();
    S.bLoading = true;
    S.Generation = SaRunGeneration();
    S.Profile.Emplace(BuiltRegistry());
    S.Path = FPaths::Combine(SaUserFiles::Directory(), TEXT("SaUnrealGraphics.ini"));
    FParse::Value(BaseLine, TEXT("SaGfxSettings="), S.Path);
    FString Text;
    if (FFileHelper::LoadFileToString(Text, *S.Path))
    {
        for (const std::string& Warning : S.Profile->Read(TCHAR_TO_UTF8(*Text)))
        {
            UE_LOG(LogSaGraphicsSettings, Warning, TEXT("Graphics settings: %s: %s"), *S.Path, UTF8_TO_TCHAR(Warning.c_str()));
        }
    }
    // -SaGfx=<id>:<value>,...: this run only; the file is not written.
    FString List;
    S.bSaving = true;
    if (FParse::Value(BaseLine, TEXT("SaGfx="), List, false))
    {
        for (const std::string& Item : S.Profile->ApplyOverrides(TCHAR_TO_UTF8(*List)))
        {
            UE_LOG(LogSaGraphicsSettings, Warning, TEXT("Graphics settings: -SaGfx item %s is not an option and value."), UTF8_TO_TCHAR(Item.c_str()));
        }
        S.bSaving = false;
    }
    S.Running.Emplace(*S.Profile);
    S.Switches = UTF8_TO_TCHAR(S.Running->Switches().c_str());
    S.bLoaded = true;
    S.bLoading = false;
    UE_LOG(LogSaGraphicsSettings, Display, TEXT("Graphics settings: %s (%s)%s%s."), *SaGraphicsSettings::Describe(*S.Profile), *S.Path,
        S.Switches.IsEmpty() ? TEXT("") : TEXT("; switches "), *S.Switches);
}

FRunState& Loaded()
{
    FRunState& S = Run();
    if (!S.bLoaded || S.Generation != SaRunGeneration())
    {
        // SaCommandLine() loads it (with the run's own command line); a commandlet has none.
        SaCommandLine();
        if (!S.bLoaded || S.Generation != SaRunGeneration())
        {
            Load(SaCommandLine());
        }
    }
    return S;
}
}

namespace SaGraphicsSettings
{
const sa::gfx::Registry& Registry()
{
    return BuiltRegistry();
}

bool SetModernDefault(const TCHAR* Id, int32 Value)
{
    const bool bSet = BuiltRegistry().SetModernDefault(TCHAR_TO_UTF8(Id), Value);
    if (!bSet)
    {
        UE_LOG(LogSaGraphicsSettings, Warning, TEXT("Graphics settings: %s cannot default to value %d."), Id, Value);
    }
    return bSet;
}

sa::gfx::Profile& Profile()
{
    return *Loaded().Profile;
}

const sa::gfx::Profile& RunningProfile()
{
    return *Loaded().Running;
}

void SetSaving(bool bSaving)
{
    Loaded().bSaving = bSaving;
}

void Save()
{
    FRunState& S = Loaded();
    if (!S.bSaving)
    {
        return;
    }
    const FString Text = UTF8_TO_TCHAR(S.Profile->Write().c_str());
    if (!SaUserFiles::MayWrite(S.Path, TEXT("graphics settings")) || !FFileHelper::SaveStringToFile(Text, *S.Path))
    {
        UE_LOG(LogSaGraphicsSettings, Warning, TEXT("Graphics settings: could not write %s."), *S.Path);
        return;
    }
    UE_LOG(LogSaGraphicsSettings, Display, TEXT("Graphics settings: saved, %s."), *Describe(*S.Profile));
}

const FString& RunSwitches(const TCHAR* BaseLine)
{
    FRunState& S = Run();
    static const FString None;
    if (S.bLoading || IsRunningCommandlet())
    {
        return None; // the load itself reads the command line; the editor's scripts have no player
    }
    if (!S.bLoaded || S.Generation != SaRunGeneration())
    {
        Load(BaseLine);
    }
    return S.Switches;
}

FString Describe(const sa::gfx::Profile& Profile)
{
    const bool bOriginal = Profile.GetMode() == sa::gfx::Mode::Original;
    return FString::Printf(TEXT("mode %s, modern preset %s%s"), bOriginal ? TEXT("original") : TEXT("modern"),
        UTF8_TO_TCHAR(sa::gfx::PresetName(Profile.CurrentPreset())), Profile.HasOverrides() ? TEXT(", -SaGfx overrides") : TEXT(""));
}
}
