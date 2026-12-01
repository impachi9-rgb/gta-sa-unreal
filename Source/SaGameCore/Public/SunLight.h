#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <cstdint>

// The sun of the "Modern" graphics (docs/notes/sun-light.ru.md, ADR 0155): one directional light
// with cascaded shadow maps, drawn on lit copies of the world, ped and car materials. Nothing of
// it is in the executable, which has no sun light on PC (its directional light is zero and
// points down at any hour, TimeCycle::DirnLightToSun) and draws its shadows itself (stencil
// volumes, ped blobs and real-time ped shadows). This is a deliberate deviation behind an option,
// off by default.
//
// The light takes only the timecycle's own values, no new colour formulas:
//   * direction: the light direction of the executable's stencil shadows (CGame::Process passes
//     (2 * m_fShadowFrontX, 2 * m_fShadowFrontY, -1.5) to CStencilShadows, sa::stencil::
//     LightDirection), so the new shadows fall where the executable's did. Its elevation stays
//     between 37 and 56 degrees, and at night it follows the sun under the horizon as the
//     executable's night shadows do. Direction::Sky uses the visible sun (m_VectorToSun) while it
//     is above the horizon instead (long shadows at dawn and dusk; a comparison mode);
//   * shadow strength: m_nShadowStrength of the current colours, the value the executable's own
//     shadows take (0..255 -> 0..1);
//   * colour: white. timecyc.dat's "Dir" column is read and dropped by CTimeCycle::Initialise
//     (it is 255 255 255 in every line), and the sun core and corona colours are the sun
//     sprite's (yellow at noon with no blue): as a light they would tint every lit surface.
//
// The materials split the executable's colour C: Emissive = C * (1 - share), BaseColor =
// C * share. `intensity` scales the light so that a level surface in full light gets exactly
// C * share back (1 / cos of the light's angle from the vertical): in full light the frame is
// the executable's, in shadow it is darker by share * shadowAmount.
namespace sa::sunlight {

enum class Direction : std::uint8_t {
    StencilShadows,  // the executable's shadow direction (default)
    Sky,             // the visible sun above the horizon, else the shadow direction
};

struct Inputs {
    Vector3 vectorToSun{};            // TimeCycle::VectorToSun() (the current stored value)
    PedShadowValues pedShadow{};      // TimeCycle::PedShadow()
    std::int16_t shadowStrength{};    // TimeCycle::Current().shadowStrength
    float share{kDefaultShare};       // the lit share of the executable's colour
    Direction direction{Direction::StencilShadows};

    static constexpr float kDefaultShare = 0.4f;
};

struct Light {
    Vector3 travel{};        // unit, GTA space: the way the light goes (z < 0)
    float intensity{};       // 1 / cos(angle from the vertical); the host multiplies by pi
    float shadowAmount{};    // 0..1
    float share{};           // the clamped share the materials get
    bool fromSky{};          // Direction::Sky and the sun was high enough
};

// The visible sun counts as up from this height of its unit vector (about 10 degrees); lower
// down a light at a grazing angle stretches the shadows past the cascades.
constexpr float kSkyMinimumZ = 0.17f;
// The lowest cos of the light's angle the intensity is normalised by (Direction::Sky only; the
// stencil direction keeps it above 0.6).
constexpr float kMinimumCosine = 0.17f;

SA_CORE_API Light Compute(const Inputs& in);

}  // namespace sa::sunlight
