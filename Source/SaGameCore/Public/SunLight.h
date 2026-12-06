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

// How the sun's shadows are drawn (docs/notes/ray-tracing.ru.md stage 1, ADR 0180). Ray-traced
// shadows need the deferred renderer on D3D12 with a DXR card (Unreal's ray tracing mode is not
// "disabled" in the run); without it the option falls back to the cascades and says so.
enum class Shadows : std::uint8_t {
    Cascades,   // cascaded shadow maps (ADR 0155)
    RayTraced,  // hardware ray-traced occlusion of the same light, no shadow maps
};

struct ShadowRequest {
    bool rayTraced{};            // -SaSunRayTraced (the "Sun RT" value of the "light" option)
    bool rayTracingAvailable{};  // the run can trace rays (host: GetRayTracingMode() != Disabled)
    float cascadeDistanceMetres{kDefaultCascadeDistance};
    std::int32_t cascades{kDefaultCascades};
    float rayTracedDistanceMetres{kDefaultRayTracedDistance};

    static constexpr float kDefaultCascadeDistance = 120.0f;
    // Unreal fades a directional light's shadow out at its shadow distance, ray-traced or not, and
    // culls ray tracing instances beyond r.RayTracing.Culling.Radius (300 m, Config/DefaultEngine.ini):
    // casters farther away are not in the scene, so the shadow ends there.
    static constexpr float kDefaultRayTracedDistance = 300.0f;
    static constexpr std::int32_t kDefaultCascades = 3;
};

struct ShadowSetup {
    Shadows method{Shadows::Cascades};
    float distanceMetres{};  // the light's shadow distance (its fade-out)
    std::int32_t cascades{}; // 0 with ray-traced shadows: no shadow map depth pass
    bool fellBack{};         // ray-traced shadows were asked for and are not available
};

SA_CORE_API ShadowSetup ChooseShadows(const ShadowRequest& request);

// Whether a world model takes the sun (its lit material copies, so its shading and the sun's
// shadow on it), bug 350. The executable projects no shadow onto an entity whose model has IDE
// flag 0x80: SetBaseModelInfoFlags (0x5B3AD0) sets
// MI_DONT_CAST_SHADOWS, CFileLoader::LoadObjectInstance (0x538090) copies it to
// CEntity::bDontCastShadowsOn, and CShadows::CastShadowSectorList (0x70A470) and
// CastRealTimeShadowSectorList (0x70A7E0) skip such entities. The sun's shadows stand in for those
// shadows (and for the stencil ones), so such a model keeps its unlit material: it draws the
// executable's colour C in sun and shade alike and still casts. Every street tree and palm has the
// flag (veg_tree3, veg_palm04...). The executable's own vegetation types stay unlit too: IDE
// flags 0x2000 and 0x4000, which SetAtomicModelInfoFlags (0x5B3B20) turns into the atomic model's
// tree and palm type (CAtomicModelInfo::GetIsAnyTree 0x4212C0; CEntity::ModifyMatrixForTreeInWind
// 0x534E90 sways them). 35 trees and 5 palms carry the type without 0x80, among them the Flint
// County pines and redwoods (sm_fir_tallgroup, sm_redwood_, tree_hipoly04). `shadowsOnAll` (-SaSunShadowsOnAll) gives every model the sun,
// the look before bug 350.
SA_CORE_API bool ModelTakesSun(std::uint32_t ideFlags, bool shadowsOnAll);

}  // namespace sa::sunlight
