#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>

// CPointLights of gta_sa.exe 1.0 US (docs/notes/point-lights.ru.md): the frame's list of point
// lights (street lamps, headlights, brake lights, fires, explosions, muzzle flashes) and what a
// drawn ped, vehicle or object makes of them: extra directional RenderWare lights
// (Light::AddAnExtraDirectionalLight) and a darkening multiplier (anti-lights).
namespace sa::pointlights {

// ePointLightType.
enum PointLightType : std::uint8_t {
    kPointLight = 0,
    kDirectional = 1,       // lights only what is in front of it (headlights, brake lights)
    kAntiLight = 2,         // darkens what is near (a 2dfx light with a black colour)
    kOnlyFogEffectAlways = 3,
    kOnlyFogEffect = 4,
};

// One entry of CPointLights::aLights (0xC3F0E0, 0x30 bytes each).
struct PointLight {
    Vector3 position{};            // +0x00
    Vector3 direction{};           // +0x0C
    float range{};                 // +0x18
    float red{}, green{}, blue{};  // +0x1C, faded by the distance to the camera
    std::int32_t affected{-1};     // +0x28 the entity the light belongs to (-1: none)
    std::uint8_t type{};           // +0x2C
    std::uint8_t fogType{};        // +0x2D
    bool generateExtraShadows{};   // +0x2E
};

constexpr std::int32_t kMaxPointLights = 32;

// CPointLights::NumLights (0xC3F0D0) and aLights. Game::Idle (0x53E977) empties the list once a
// frame, before the frame's processing adds to it.
struct PointLights {
    std::array<PointLight, kMaxPointLights> lights{};
    std::int32_t count{};
};

// CPointLights::AddLight (0x7000E0): kept when it is within range + 15 m of the camera (the
// placement position of TheCamera) on x, then y, then in 3D, while the list has room; beyond
// three quarters of that distance its colour fades out linearly.
SA_CORE_API void AddLight(PointLights& list, std::uint8_t type, const Vector3& position, const Vector3& direction,
    float range, float red, float green, float blue, std::uint8_t fogType, bool generateExtraShadows,
    std::int32_t affected, const Vector3& cameraPosition);

// One of Light's six extra directional lights (pExtraDirectionals, 0xC886F0): its colour and the
// at vector of its frame, which points from the light to the lit object. on is the light's
// rpLIGHTLIGHTATOMICS flag (+2).
struct ExtraDirectionalLight {
    Vector3 at{};
    float red{}, green{}, blue{};
    bool on{};
};

constexpr std::int32_t kMaxExtraDirectionals = 6;

// The extra directional lights and their bookkeeping: NumExtraDirLightsInWorld (0xC88708) and
// the brightest channel of each slot (0xC8867C), which decides what a new light replaces.
struct ExtraDirectionalLights {
    std::array<ExtraDirectionalLight, kMaxExtraDirectionals> lights{};
    std::array<float, kMaxExtraDirectionals> intensity{};
    std::int32_t count{};
};

// The number of extra directional light slots: the executable (0x73586B) has four outdoors and six
// in an interior (CGame::currArea != 0); SilentPatch's GetMaxExtraDirectionals (patched in at
// 0x735881) gives six also outdoors with the visual effects quality (Fx_c::GetFxQuality) at
// medium or above.
SA_CORE_API std::int32_t ExtraDirectionalSlots(bool interior, bool silentPatch = false, std::int32_t fxQuality = 0);

// Light::AddAnExtraDirectionalLight (0x735840) with `slots` slots (ExtraDirectionalSlots). A full set gives the slot of the dimmest light (its brightest channel)
// to a brighter new light and drops a light no brighter than all of them. towardsLight is the
// unit vector from the object to the light; the frame's at becomes its negation.
SA_CORE_API void AddAnExtraDirectionalLight(ExtraDirectionalLights& extra, std::int32_t slots, const Vector3& towardsLight,
    float red, float green, float blue);

// Light::RemoveExtraDirectionalLights (0x7359E0): every slot off, the count 0 (the intensities
// stay).
SA_CORE_API void RemoveExtraDirectionalLights(ExtraDirectionalLights& extra);

// CPointLights::GenerateLightsAffectingObject (0x6FFBB0) for an object at position: every light
// but the fog-only ones, within its range on each axis and in 3D, either multiplies the result
// by distance / range (an anti-light) or adds (1 - distance / range) * colour / 3 to
// dynamicLighting (when given: CPhysical::m_fDynamicLighting, which CRenderer::SetupLightingForEntity
// zeroes first) and an extra directional light of full colour within half its range and fading to
// zero at its edge; a directional light that does not belong to the object also turns away from
// what is behind it (max(2 * (-towards . direction - 0.5), 0)). Returns the anti-light multiplier.
SA_CORE_API float GenerateLightsAffectingObject(const PointLights& list, const Vector3& position,
    float* dynamicLighting, std::int32_t entity, ExtraDirectionalLights& extra, std::int32_t slots);

// The Direct3D 9 light index RenderWare gives each RpLight (the light plugin at 0xC926B0, -1
// until first used). The global-lights pass of the D3D9 lighting callback (0x756070) walks the
// world's directional lights in list order, gives an index to each lit one that has none
// (the next of a counter, 0xC926C0; freed indices only come from destroyed lights) and keeps it
// for good. Light::LightsCreate (0x5BA520) adds pDirect first and the six extra lights after it;
// RpWorldAddLight puts each at the head of the list, so the walk meets extra light 5 first and
// pDirect last. pDirect is lit from its creation and gets index 0 the first time an entity is
// lit; an extra light gets the next index the first time it is on in such a walk.
struct D3dLightIndices {
    std::int32_t direct{-1};
    std::array<std::int32_t, kMaxExtraDirectionals> extra{-1, -1, -1, -1, -1, -1};
    std::int32_t next{};
};

// The index assignment of one global-lights pass (0x7560A8..0x75610F) with these lights on.
SA_CORE_API void AssignD3dLightIndices(D3dLightIndices& indices, const ExtraDirectionalLights& extra,
    bool directionalOn = true);

// CCustomCarEnvMapPipeline::CustomPipeRenderCB (0x5D9A89, 0x5D9A92, 0x5D9F20) takes Direct3D light
// 1 for g_GameLight on a mesh with a highlight and switches it off after the mesh: the extra light
// RenderWare gave index 1 is replaced on that mesh and missing on the atomic's later meshes.
// SilentPatch ("all lights get cast at vehicles") moves g_GameLight to index 8, which no light of
// the game reaches: no extra light is lost then (the caller passes -1). The
// slot of that light, or -1 when no extra light holds index 1.
SA_CORE_API std::int32_t ExtraLightAtD3dIndex1(const D3dLightIndices& indices);

}
