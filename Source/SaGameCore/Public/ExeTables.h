// The data tables the core reads from the player's gta_sa.exe 1.0 US when the game starts
// (docs/adr/0134-exe-tables-at-runtime.ru.md). The repository and the packaged game hold none of
// them: the audio tables (sound distance attenuation, collision sounds, cutscene tracks, radio
// tracks, ped speech, vehicle sounds, horn patterns, script banks), CAnimManager's stock group
// definitions, the front end's menu screens and stats pages, the cheat keys, the cloud tables
// and the ped group translation.
//
// Load them once per process before any game system is created. Until they are loaded the
// systems see empty tables (zeros, no names): no sound ids, no stock animation groups, no menu.
#pragma once

#include "ExeImage.h"
#include "SaCoreExport.h"

#include <string>

namespace sa {

// Reads every table. False with the table and the reason; the tables then stay as they were.
SA_CORE_API bool LoadExeTables(const ExeImage& image, std::string& error);
// ExeImage::Open, then LoadExeTables.
SA_CORE_API bool LoadExeTables(const std::string& exePath, std::string& error);
SA_CORE_API bool ExeTablesLoaded();

}
