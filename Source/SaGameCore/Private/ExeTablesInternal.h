// The loaders ExeTables.cpp runs, one per system, each beside the code that reads its tables.
// A loader reads into a local copy and publishes it only when the whole read succeeded.
#pragma once

#include "ExeImage.h"

namespace sa::exe_tables {

bool LoadAudioAttenuation(ExeReader& reader);  // AudioSoundManager.cpp
bool LoadAudioCollision(ExeReader& reader);    // AudioCollision.cpp
bool LoadAudioCutscene(ExeReader& reader);     // AudioCutscene.cpp
bool LoadAudioRadio(ExeReader& reader);        // AudioRadio.cpp
bool LoadAudioSpeech(ExeReader& reader);       // AudioSpeech.cpp
bool LoadAudioVehicle(ExeReader& reader);      // AudioVehicle.cpp
bool LoadAudioScript(ExeReader& reader);       // AudioScript.cpp
bool LoadAnimManager(ExeReader& reader);       // AnimManagerTables.cpp
bool LoadFrontendScreens(ExeReader& reader);   // FrontendScreens.cpp
bool LoadCoronaFlares(ExeReader& reader);      // Coronas.cpp
bool LoadIkBones(ExeReader& reader);           // IkChain.cpp
bool LoadScriptCommandDefaults(ExeReader& reader); // ScriptVm.cpp
bool LoadCheatKeys(ExeReader& reader);         // Cheat.cpp
bool LoadCloudTables(ExeReader& reader);       // Sky.cpp
bool LoadPopulationTranslation(ExeReader& reader); // PopulationGroups.cpp
bool LoadStatPages(ExeReader& reader);         // StatsDisplay.cpp

}
