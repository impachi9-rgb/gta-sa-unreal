#include "SaExeTables.h"

#include "ExeTables.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY(LogSaExeTables);

bool SaLoadExeTables(const TCHAR* CommandLine)
{
    if (sa::ExeTablesLoaded())
    {
        return true;
    }
    FString GameDir, ContentRoot;
    if (!FParse::Value(CommandLine, TEXT("SaGameDir="), GameDir))
    {
        if (!FParse::Value(CommandLine, TEXT("SaContentRoot="), ContentRoot))
        {
            UE_LOG(LogSaExeTables, Warning, TEXT("Exe tables: no -SaGameDir= or -SaContentRoot=; the tables of gta_sa.exe "
                "(sounds, stock animation groups, menu screens) are not loaded."));
            return false;
        }
        GameDir = FPaths::GetPath(ContentRoot);
    }
    const FString Exe = FPaths::Combine(GameDir, TEXT("gta_sa.exe"));
    std::string Error;
    if (!sa::LoadExeTables(std::string(TCHAR_TO_UTF8(*Exe)), Error))
    {
        UE_LOG(LogSaExeTables, Error, TEXT("Exe tables: %s. The sounds, stock animation groups and menu screens that "
            "come from gta_sa.exe 1.0 US are missing."), UTF8_TO_TCHAR(Error.c_str()));
        return false;
    }
    UE_LOG(LogSaExeTables, Display, TEXT("Exe tables: read from %s."), *Exe);
    return true;
}
