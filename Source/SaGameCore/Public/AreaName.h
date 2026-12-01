#pragma once

#include "Font.h"
#include "GxtText.h"
#include "SaCoreExport.h"
#include "TheZones.h"
#include "UiDraw.h"

#include <cstdint>

// The area name in the bottom right corner (docs/notes/area-name.ru.md): CPlaceName::Process
// (0x571F20, from CUserDisplay::Process in CGame::Process) finds the player's smallest zone and
// hands its name to CHud::SetZoneName (0x588BB0); CHud::DrawAreaName (0x58AA50, from
// CHud::DrawAfterFade) fades a new name in, shows it for three seconds and fades it out.
namespace sa::ui {

// CHud's zone name fields. Names are compared by pointer, as the executable does: the host's
// text table hands out one stable pointer per key.
struct AreaNameHud {
    enum State : std::int32_t { DontShow = 0, Show = 1, FadeIn = 2, FadeOut = 3, Switch = 4 };
    const GxtChar* zoneName{};     // m_pZoneName (0xBAB1D8)
    const GxtChar* lastZoneName{}; // m_pLastZoneName (0xBAB1D4)
    const GxtChar* zoneToPrint{};  // m_ZoneToPrint (0xBAB1D0)
    std::int32_t state{};          // m_ZoneState (0xBAA930)
    std::int32_t fadeTimer{};      // m_ZoneFadeTimer (0xBAA934), milliseconds
    std::uint32_t nameTimer{};     // m_ZoneNameTimer (0xBAA938), milliseconds
};

// CHud::SetZoneName (0x588BB0): the name is taken when forced, or outdoors (CGame::currArea 0)
// while no name is on screen.
SA_CORE_API void SetZoneName(AreaNameHud& hud, const GxtChar* name, bool displayImmediately,
                             std::int32_t currArea);

struct AreaNameInputs {
    float timeStep{1.f};            // CTimer::ms_fTimeStep
    bool fading{};                  // TheCamera.GetFading()
    float fadeAlpha{};              // TheCamera.m_fFadeAlpha (GetScreenFadeStatus: 0, 255 or between)
    bool playerIsOffTheMap{};       // CTheScripts::bPlayerIsOffTheMap (0xA444A4)
    bool displayHud{true};          // CTheScripts::bDisplayHud (0xA444A0)
    std::int32_t exitEnterState{};  // CEntryExitManager::ms_exitEnterState (0x96A7CC)
    bool hudMessage{};              // CHud::m_Message[0] != 0 (0xBAB040): a subtitle is shown
    float bigMessageInUse1{};       // BigMessageInUse[1] (0xBAA3E0): the mission title
    float bigMessageInUse2{};       // BigMessageInUse[2] (0xBAA3E4): busted / wasted
    // CGangWars::bGangWarsActive with CPopCycle::m_pCurrZoneInfo's colour (all three non-zero)
    // draws the name in the zone's gang colour instead of HUD_COLOUR_LIGHT_BLUE.
    bool gangWarColour{};
    Rgba zoneColour{};
};

// What DrawAreaName did, for the host's logs and checks.
struct AreaNameDrawn {
    bool printed{};
    std::uint8_t alpha{};
};

// CHud::DrawAreaName (0x58AA50). The caller applies DrawAfterFade's conditions (not in a plane
// or helicopter, no cutscene, menu or widescreen, CHud::bScriptDontDisplayAreaName clear).
SA_CORE_API AreaNameDrawn DrawAreaName(DrawList& list, Font& font, const Screen& screen, AreaNameHud& hud,
                                       const AreaNameInputs& in);

// CPlaceName (0xB6F014 in TheCamera's neighbourhood; m_pZone, m_nAdditionalTimer).
struct PlaceName {
    const Zone* zone{};              // m_pZone
    std::uint16_t additionalTimer{}; // m_nAdditionalTimer
};

// CPlaceName::Process (0x571F20) without its last step: the zone whose name CPlaceName::Display
// (0x571E60) hands to CHud::SetZoneName(name, false); null for none. `smallest` is
// CTheZones::FindSmallestZoneForPosition(position, false) at CPlaceName::CalcPosition (the
// player's vehicle, or the ped relative to the outside world).
SA_CORE_API const Zone* ProcessPlaceName(PlaceName& place, const Zone* smallest, std::int32_t currArea);

} // namespace sa::ui
