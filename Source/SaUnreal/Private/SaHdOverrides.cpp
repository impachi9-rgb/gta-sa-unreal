#include "SaHdOverrides.h"
#include "SaScenarioSequence.h"

#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY(LogSaHd);

namespace SaHdOverrides
{

const FString& Root()
{
    // per-process: -SaHdRoot= and -SaNoHd are process options of a scenario sequence.
    static const FString Folder = [] {
        FString Path;
        if (FParse::Param(SaCommandLine(), TEXT("SaNoHd")))
        {
            UE_LOG(LogSaHd, Display, TEXT("HD overrides: off (-SaNoHd)."));
            return FString();
        }
        if (!FParse::Value(SaCommandLine(), TEXT("SaHdRoot="), Path) || Path.IsEmpty())
        {
            UE_LOG(LogSaHd, Display, TEXT("HD overrides: none (no -SaHdRoot=)."));
            return FString();
        }
        FPaths::NormalizeDirectoryName(Path);
        if (!IFileManager::Get().DirectoryExists(*Path))
        {
            UE_LOG(LogSaHd, Warning, TEXT("HD overrides: %s does not exist (run tools/hd_overrides.py); using the content alone."), *Path);
            return FString();
        }
        UE_LOG(LogSaHd, Display, TEXT("HD overrides: %s."), *Path);
        return Path;
    }();
    return Folder;
}

FString File(const FString& Relative)
{
    if (Root().IsEmpty())
    {
        return FString();
    }
    const FString Path = FPaths::Combine(Root(), Relative);
    return IFileManager::Get().FileExists(*Path) ? Path : FString();
}

FString FindPng(const FString& Folder, const FString& Suffix)
{
    if (Root().IsEmpty())
    {
        return FString();
    }
    const FString Directory = FPaths::Combine(Root(), Folder);
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(Directory, TEXT("*.png")), true, false);
    for (const FString& Name : Files)
    {
        if (FPaths::GetBaseFilename(Name).EndsWith(Suffix, ESearchCase::IgnoreCase))
        {
            return FPaths::Combine(Directory, Name);
        }
    }
    return FString();
}

sa::ui::RoundHud RoundHud()
{
    static TSaPerRunOnce<sa::ui::RoundHud> RoundOnce;
    const sa::ui::RoundHud Round = RoundOnce.Get([] {
        sa::ui::RoundHud Value;
        const bool bOval = FParse::Param(SaCommandLine(), TEXT("SaOvalHud"));
        Value.radar = Value.blips = Value.crosshair = Value.scope = !bOval;
        UE_LOG(LogSaHd, Display, TEXT("HUD: %s radar, crosshair and scope%s."), bOval ? TEXT("oval (executable)") : TEXT("round"),
            bOval ? TEXT("") : TEXT(" (sa-aspect-ratio-fixes; -SaOvalHud for the executable's)"));
        return Value;
    });
    return Round;
}

}
