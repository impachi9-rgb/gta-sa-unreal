#pragma once

#include "SaCoreExport.h"
#include "ScriptWorldEntities.h"
#include "ScriptWorldGame.h"
#include "ScriptWorldPresentation.h"
#include "ScriptWorldShopScripts.h"

#include "ScriptWorldMission.h"
#include "ScriptWorldShops.h"

#include "ScriptWorldOddJobs.h"
#include "ScriptWorldAirborne.h"

#include "ScriptWorldStory.h"
#include "ScriptWorldVehicleMods.h"

// What mission script commands ask of the game world. The VM reads each command's
// parameters as gta_sa.exe 1.0 US does and calls one of these interfaces; the systems that
// own peds, vehicles, objects, the camera, text, cutscenes and audio implement them.
//
// Every method has a neutral default (nothing happens, queries answer "no" or zero), so the
// VM runs headless and a system plugs in when it is ported. A default that a command reaches
// is reported once through `sink`, so the host log shows what is still missing. The comments
// name the executable function each command calls.
namespace sa::scm {

// The set a ScriptVm uses. Unset members fall back to the neutral defaults.
struct ScriptWorld {
    ScriptGame* game{};
    ScriptPlayers* players{};
    ScriptPeds* peds{};
    ScriptObjects* objects{};
    ScriptVehicles* vehicles{};
    ScriptTasks* tasks{};
    ScriptCamera* camera{};
    ScriptText* text{};
    ScriptCutscenes* cutscenes{};
    ScriptAudio* audio{};
    ScriptEffects* effects{};
    ScriptShops* shops{};
    ScriptBrainEntities* brains{};      // ScriptBrains.h
    ScriptShopScripts* shopScripts{};   // ScriptWorldShopScripts.h

    ScriptMissionSystems* missions{};

    ScriptOddJobs* oddJobs{};           // ScriptWorldOddJobs.h
    ScriptAirborne* airborne{};         // ScriptWorldAirborne.h (the parachute scripts)

    ScriptStory* story{};               // ScriptWorldStory.h
    ScriptVehicleMods* vehicleMods{};   // ScriptWorldVehicleMods.h (the mod garages)
};

}
