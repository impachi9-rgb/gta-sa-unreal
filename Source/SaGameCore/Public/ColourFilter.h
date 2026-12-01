#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <string_view>

// The colour filter's inputs as CPostEffects::Render (0x7046E0) of gta_sa.exe 1.0 US makes them
// (0x704825..0x704D0B), after the timecycle's PostFx colours and before CPostEffects::ColourFilter
// (0x703650): the player's lighting from the collision under it, smoothed, strengthens both
// passes up to twice in dark places (docs/notes/colour-survey.ru.md).
namespace sa {

// The three tunables CStreaming::ReadIniFile (0x5BCCD0) reads from stream.ini; the image's values
// are the defaults. The stock stream.ini sets 0.0005, 0.35 and 0.5.
struct ColourFilterTuning {
    float changeRate{0.0005f}; // pe_lightchangerate  (0x8D5168)
    float baseCap{0.35f};      // pe_lightingbasecap  (0x8D516C)
    float baseMult{1.0f};      // pe_lightingbasemult (0x8D5170)
};

// stream.ini as ReadIniFile reads it: CFileLoader::LoadLine, the key and value as the first two
// blank-separated words, keys compared without case, values through atof. Other keys are left to
// their readers; unknown ones are ignored.
SA_CORE_API ColourFilterTuning ReadStreamIni(std::string_view text, ColourFilterTuning tuning = {});

// CPostEffects' smoothed player lighting (the float at 0xC4032C); the first Render sets it to
// pe_lightingbasecap (guarded by the bit at 0xC40330).
struct ColourFilterLight {
    float smoothed{0.35f};
};

struct ColourFilterInputs {
    Rgba8 pass1{};          // TimeCycle::PostFx1 (with gfLaRiotsLightMult already applied)
    Rgba8 pass2{};          // TimeCycle::PostFx2
    bool hasPlayer{};       // CWorld::FindPlayerPed(-1) != nullptr
    float playerLighting{}; // CPhysical::GetLightingFromCol(player, false)
    float timeStep{1.f};    // CTimer::ms_fTimeStep (0xB7CB5C)
};

struct ColourFilterPasses {
    Rgba8 pass1{};
    Rgba8 pass2{};
    float factor{1.f}; // the multiplier of both passes' colours
};

// With a player: the smoothed lighting moves towards GetLightingFromCol by at most
// changeRate * timeStep a frame, is capped at baseCap, and both passes' red, green and blue are
// multiplied by 1 + (1 - lighting / baseCap) * baseMult (0x8D5160 = 0x8D5164 = 1), clamped to
// 0..255 and truncated. Without a player the executable multiplies by a stack slot
// it never wrote for this path; the port then leaves the colours as they are (factor 1).
SA_CORE_API ColourFilterPasses ApplyPlayerLightToColourFilter(ColourFilterLight& state,
    const ColourFilterInputs& inputs, const ColourFilterTuning& tuning = {});

}
