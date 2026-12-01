#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSaExeTables, Log, All);

// The tables of gta_sa.exe the core reads at start (ExeTables.h, docs/adr/0134-exe-tables-at-runtime.ru.md),
// from the player's installation: <-SaGameDir=>/gta_sa.exe, by default the folder that holds
// -SaContentRoot=. Read once per process when the module starts; nothing of them is in the package.
// False, with the reason logged once, when there is no installation or it is not 1.0 US: the
// sounds, stock animation groups and menu screens that come from these tables are then missing.
bool SaLoadExeTables(const TCHAR* CommandLine);
