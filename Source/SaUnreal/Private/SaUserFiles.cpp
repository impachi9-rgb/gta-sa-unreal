#include "SaUserFiles.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY(LogSaUserFiles);

namespace
{

const TCHAR* const kPortFolder = TEXT("SA-Unreal User Files");
const TCHAR* const kOriginalFolder = TEXT("GTA San Andreas User Files");
const TCHAR* const kSettingsName = TEXT("sa_unreal.set");
const TCHAR* const kOriginalSettingsName = TEXT("gta_sa.set");

FString Normalized(const FString& Path)
{
    FString Full = FPaths::ConvertRelativePathToFull(Path);
    FPaths::NormalizeFilename(Full);
    FPaths::CollapseRelativeDirectories(Full);
    return Full;
}

bool IsInside(const FString& Path, const FString& Directory)
{
    FString Folder = Normalized(Directory);
    if (!Folder.EndsWith(TEXT("/")))
    {
        Folder += TEXT("/");
    }
    return Normalized(Path).StartsWith(Folder, ESearchCase::IgnoreCase);
}

}

FString SaUserFiles::OriginalDirectory()
{
    return FPaths::Combine(FPlatformProcess::UserDir(), kOriginalFolder);
}

FString SaUserFiles::Directory()
{
    static FString Folder; // per-process: the user files' folder, the same for every run
    if (!Folder.IsEmpty())
    {
        return Folder;
    }
    Folder = FPaths::Combine(FPlatformProcess::UserDir(), kPortFolder);
    // -SaUserFiles=<directory>: another folder for this run (tools/run_scenarios.ps1 gives every
    // game it runs at once its own, so that they neither share nor change the player's files).
    FString Override;
    if (FParse::Value(FCommandLine::Get(), TEXT("SaUserFiles="), Override, false) && !Override.IsEmpty())
    {
        Folder = Normalized(Override);
        UE_LOG(LogSaUserFiles, Display, TEXT("User files: %s (-SaUserFiles)."), *Folder);
    }
    IFileManager& Files = IFileManager::Get();
    const FString Original = OriginalDirectory();
    if (!Files.DirectoryExists(*Folder))
    {
        Files.MakeDirectory(*Folder, true);
        int32 Copied = 0;
        for (int32 Slot = 1; Slot <= 8; ++Slot)
        {
            const FString Name = FString::Printf(TEXT("GTASAsf%d.b"), Slot);
            const FString From = FPaths::Combine(Original, Name);
            if (Files.FileExists(*From) && Files.Copy(*FPaths::Combine(Folder, Name), *From) == COPY_OK)
            {
                ++Copied;
            }
        }
        UE_LOG(LogSaUserFiles, Display, TEXT("User files: created %s, %d saved games copied from %s (read only)."), *Folder,
            Copied, *Original);
    }
    const FString Settings = FPaths::Combine(Folder, kSettingsName);
    if (!Files.FileExists(*Settings))
    {
        // Earlier versions of the port kept their settings as gta_sa.set in this folder.
        const FString Older = FPaths::Combine(Folder, kOriginalSettingsName);
        const FString FromOriginal = FPaths::Combine(Original, kOriginalSettingsName);
        if (Files.FileExists(*Older))
        {
            const bool bMoved = Files.Move(*Settings, *Older, false);
            UE_LOG(LogSaUserFiles, Display, TEXT("User files: the port's %s %s %s."), *Older,
                bMoved ? TEXT("renamed to") : TEXT("could not be renamed to"), *Settings);
        }
        else if (Files.FileExists(*FromOriginal))
        {
            const bool bCopied = Files.Copy(*Settings, *FromOriginal) == COPY_OK;
            UE_LOG(LogSaUserFiles, Display, TEXT("User files: %s %s from %s (read only)."), *Settings,
                bCopied ? TEXT("copied") : TEXT("could not be copied"), *FromOriginal);
        }
    }
    return Folder;
}

FString SaUserFiles::SettingsFile()
{
    return FPaths::Combine(Directory(), kSettingsName);
}

bool SaUserFiles::MayWrite(const FString& Path, const TCHAR* What)
{
    const auto Refuse = [&](const FString& Why) {
        UE_LOG(LogSaUserFiles, Warning, TEXT("%s: %s is not written: it lies in %s."), What, *Path, *Why);
        return false;
    };
    if (IsInside(Path, OriginalDirectory()))
    {
        return Refuse(OriginalDirectory());
    }
    // Any directory up from the file that holds the original executable is an installation.
    IFileManager& Files = IFileManager::Get();
    FString Folder = FPaths::GetPath(Normalized(Path));
    while (!Folder.IsEmpty())
    {
        if (Files.FileExists(*FPaths::Combine(Folder, TEXT("gta_sa.exe"))))
        {
            return Refuse(Folder + TEXT(" (an original installation)"));
        }
        const FString Parent = FPaths::GetPath(Folder);
        if (Parent == Folder)
        {
            break;
        }
        Folder = Parent;
    }
    return true;
}
