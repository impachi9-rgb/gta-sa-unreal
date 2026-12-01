#pragma once

#include "PointLights.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>

namespace sa {

// The RenderWare lights a ped, vehicle or object is drawn with, read from the
// executable 1.0 US: colours as RwRGBAReal (1 = byte 255), the direction the
// directional light points along (its frame's at vector, -CTimeCycle::m_vecDirnLightToSun).
struct EntityLights {
    float ambientRed{}, ambientGreen{}, ambientBlue{};
    float directionalRed{}, directionalGreen{}, directionalBlue{};
    Vector3 directionalAt{};
    // gSpecIntensity (0x8D12D0): CRenderer::SetupLightingForEntity passes the multiplier to
    // CCarFXRenderer::SetFxEnvMapLightMult (0x553EEB) right before the colours (0x553EF1);
    // the vehicle reflections and highlight scale with it (CarEnvMap.h).
    float fxEnvMapLightMult{1.0f};
    // The extra directional lights CPointLights::GenerateLightsAffectingObject turned on for this
    // entity (Light::AddAnExtraDirectionalLight, docs/notes/point-lights.ru.md): RenderWare lights
    // the vertex with them as with the directional light, unscaled by the entity multiplier.
    // extraAtD3dIndex1 is the slot of the one RenderWare gave Direct3D light 1 (-1: none), which
    // the vehicle pipeline replaces on meshes with a highlight (ExtraLightAtD3dIndex1).
    pointlights::ExtraDirectionalLights extra{};
    std::int32_t extraAtD3dIndex1{-1};
};

// What the entity lighting reads of CTimeCycle, as plain values: CTimeCycle::m_CurrentColours
// (0xB7C4A0) fields, gfLaRiotsLightMult (0x8CD060), m_vecDirnLightToSun (0xB7CB14) and
// m_BrightnessAddedToAmbientRed/Green/Blue (0xB79E38/34/30). EntityLightingInputs fills it
// from a TimeCycle; the oracle sets it directly.
struct EntityLightingTimeCycle {
    float riotsLightMult{1.0f};
    float ambientRedObj{}, ambientGreenObj{}, ambientBlueObj{};                                       // +0x0C
    float ambientBeforeBrightnessRed{}, ambientBeforeBrightnessGreen{}, ambientBeforeBrightnessBlue{}; // +0x18
    float postFx1Red{}, postFx1Green{}, postFx1Blue{};                                                // +0x78
    float postFx2Red{}, postFx2Green{}, postFx2Blue{};                                                // +0x88
    float illumination{};                                                                             // +0xA4
    Vector3 dirnLightToSun{TimeCycle::kDirnLightToSun}; // m_vecDirnLightToSun
    Vector3 brightnessAddedToAmbient{}; // red, green, blue
};
SA_CORE_API EntityLightingTimeCycle EntityLightingInputs(const TimeCycle& cycle);

// The frame colours SetLightsWithTimeOfDayColour (0x7354E0) stores once per frame.
struct FrameLights {
    float ambientObjRed{}, ambientObjGreen{}, ambientObjBlue{};
    float directional{};
    Vector3 directionalAt{};
};

// SetLightsWithTimeOfDayColour (0x7354E0): ambient for peds, cars and objects from the
// timecycle's object ambient times CCoronas::LightsMult (white during a lightning flash),
// directional grey from the illumination * 0.99609375 * LightsMult, pointing away from the sun.
// The object ambient getters (0x560360..0x560380) do not apply the riots light multiplier.
SA_CORE_API FrameLights SetLightsWithTimeOfDayColour(const EntityLightingTimeCycle& cycle, float coronasLightsMult,
    bool lightningFlash);
SA_CORE_API FrameLights SetLightsWithTimeOfDayColour(const TimeCycle& cycle, float coronasLightsMult,
    bool lightningFlash);

// CPhysical::GetLightingFromCol (0x5447B0): the ambient before brightness, averaged
// (blue + red + green, times 0.333333f) plus the contact surface brightness; outdoors it is
// also scaled and offset by the post effect colour sums.
SA_CORE_API float GetLightingFromCol(const EntityLightingTimeCycle& cycle, float contactSurfaceBrightness,
    bool interiorLighting);
SA_CORE_API float GetLightingFromCol(const TimeCycle& cycle, float contactSurfaceBrightness, bool interiorLighting);

// CRenderer::SetupLightingForEntity (0x553E40) without scorched entities: the multiplier
// (GetLightingFromCol(true) * 0.95 + 0.05) * point lights, with pointLights the value
// CPointLights::GenerateLightsAffectingObject returns (1 without anti-lights).
SA_CORE_API float EntityLightingMultiplier(const EntityLightingTimeCycle& cycle, float contactSurfaceBrightness,
    float pointLights);
SA_CORE_API float EntityLightingMultiplier(const TimeCycle& cycle, float contactSurfaceBrightness, float pointLights);

// SetLightColoursForPedsCarsAndObjects (0x735D90): frame colours times the multiplier,
// plus the brightness the timecycle added to the ambient, channel by channel.
SA_CORE_API EntityLights SetLightColoursForPedsCarsAndObjects(const EntityLightingTimeCycle& cycle,
    const FrameLights& frame, float multiplier);
SA_CORE_API EntityLights SetLightColoursForPedsCarsAndObjects(const TimeCycle& cycle, const FrameLights& frame,
    float multiplier);

// CRenderer::SetupLightingForEntity (0x553E40) as a whole: the call CPed::SetupLighting,
// CVehicle::SetupLighting (0x553F20, after ActivateDirectional) and the others make for each
// entity they draw. pointLights is what CPointLights::GenerateLightsAffectingObject returns (1
// without point lights; not ported). A scorched entity (CPhysical::bRenderScorched, flags
// +0x40 & 0x20000000) keeps gSpecIntensity at 1 and gets WorldReplaceNormalLightsWithScorched
// (0x7357E0) with 0.18: a grey ambient light and the directional light switched off, which
// the result gives as directional colour 0.
SA_CORE_API EntityLights SetupLightingForEntity(const EntityLightingTimeCycle& cycle, const FrameLights& frame,
    float contactSurfaceBrightness, float pointLights, bool renderScorched);

// The colour RenderWare's D3D9 skin pipeline lights a ped vertex with (the vertex shader's
// output COLOR0, which the rasteriser clamps to [0, 1] and interpolates across the triangle):
// the material colour times (ambient + directional * max(N . -at, 0) + the same for each extra
// directional light that is on) with surface ambient and diffuse 1. normal is the skinned vertex normal in world axes (normalised here); material is
// the RpMaterial colour as RwRGBAReal. The texture is multiplied in per pixel.
struct VertexColour {
    float red{}, green{}, blue{};
};
SA_CORE_API VertexColour LightPedVertex(const EntityLights& lights, const Vector3& normal,
    const VertexColour& material = {1.0f, 1.0f, 1.0f});

// --- The contact surface brightness (CPhysical::m_fContactSurfaceBrightness, +0x12C) ---
// The brightness GetLightingFromCol adds to the ambient comes from the collision lighting byte
// of the surface under the entity (CColPoint::m_nLightingB: day in the low nibble, night in
// the high one, 0..15 each), blended by CCustomBuildingDNPipeline::m_fDNBalanceParam
// (0x8D12C0, DayNightBalance in TimeCycle.h; 1 is night). CPhysical starts it at 1.

// tColLighting::GetCurrentLighting (0x59F0C0): day * scale / 15 * (1 - balance)
// + night * scale / 15 * balance; callers pass the default scale 0.5.
SA_CORE_API float ColLightingCurrent(std::uint8_t lighting, float dnBalance, float scale = 0.5f);

// The ped's update in CPed::ProcessEntityCollision (0x5E299A..0x5E2A5B) when its ground line
// lands on a surface: the lighting (inlined with 1/30) of the ground line's CColPoint; a player
// (ped type 0 or 1) moves towards it by time step * 0.1 of the way each collision check, other
// peds take it at once.
SA_CORE_API float PedContactSurfaceBrightness(float previous, std::uint8_t groundLighting, float dnBalance,
    float timeStep, bool player);

// CVehicle::CalculateLightingFromCollision (0x6D0CF0), called by CVehicle::PreRender (0x6D6480)
// for every vehicle but trains: the mean of the lighting of the four wheels' last contacts
// (m_anCollisionLighting, +0x574), which the CVehicle constructor sets to 0x48 (0x6D624B).
SA_CORE_API float VehicleContactSurfaceBrightness(const std::array<std::uint8_t, 4>& wheelLighting, float dnBalance);

}
