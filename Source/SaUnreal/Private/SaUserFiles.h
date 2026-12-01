#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSaUserFiles, Log, All);

// The port's user files (docs/notes/user-files.ru.md). CFileMgr::SetDirMyDocuments (0x538860)
// keeps gta_sa.set and GTASAsf1..8.b in "Documents\GTA San Andreas User Files". Deviation: the
// port keeps its own files in "Documents\SA-Unreal User Files", and its settings under their own
// name, sa_unreal.set (gta_sa.set's format), so that nothing the port writes can be mistaken for,
// or be put in the place of, the original game's files. The original's files are only read, once,
// to seed the port's folder.
namespace SaUserFiles
{
    // The port's folder, created on first use. When it is created, the original's GTASAsf1..8.b are
    // copied into it; when it has no sa_unreal.set, the port's own older gta_sa.set is renamed to it,
    // or else the original's gta_sa.set is copied. The original's folder is never written.
    // -SaUserFiles=<directory> names another folder for the run (separate test instances).
    FString Directory();
    // Directory()/sa_unreal.set.
    FString SettingsFile();
    // "Documents\GTA San Andreas User Files", read only.
    FString OriginalDirectory();
    // False, with a warning naming what, when Path lies in the original's user files or in a
    // directory that holds a gta_sa.exe (an original installation): every file the port writes or
    // deletes, including those named on the command line, is checked here first.
    bool MayWrite(const FString& Path, const TCHAR* What);
}
