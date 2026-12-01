#pragma once

#include "Coronas.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <vector>

// The vehicle lights of gta_sa.exe 1.0 US (docs/notes/lights.ru.md): when a vehicle switches its
// lights on (CVehicle::GetVehicleLightsStatus, 0x6D55C0), the head and tail light coronas
// (CVehicle::DoVehicleLights 0x6E1A60, DoHeadLightEffect 0x6E0A50, DoTailLightEffect 0x6E1780)
// and the headlight beam polygon (CVehicle::DoHeadLightBeam 0x6E0E20).
namespace sa::coronas {

// eVehicleLightsFlags.
enum VehicleLightsFlags : std::uint32_t {
    kVehicleLightsTwin = 1,
    kVehicleLightsIgnoreDamage = 4,
    kVehicleLightsDisableFront = 16,
    kVehicleLightsDisableRear = 32,
};

// m_renderLights (+0x584) bits.
enum RenderLights : std::uint8_t {
    kRenderRightFront = 1,
    kRenderLeftFront = 2,
    kRenderRightRear = 4,
    kRenderLeftRear = 8,
};

// The CVehicle fields the light code reads, and the two it writes (lightsOn, renderLights,
// popUpRotation).
struct VehicleLightsState {
    Matrix matrix{};                 // the matrix PreRender passes (m_matrix)
    std::int32_t modelIndex{};
    std::uint16_t randomSeed{};      // CEntity::m_nRandomSeed
    std::uint8_t status{};           // m_nStatus (+0x36 >> 3): 4 abandoned, 5 wrecked
    bool isTrain{};                  // m_nVehicleSubClass == VEHICLE_TRAIN (6)
    bool isBike{};                   // m_nVehicleSubClass == VEHICLE_BIKE (9)
    bool isAutomobile{};             // m_nVehicleClass == VEHICLE_AUTOMOBILE (0)
    bool engineOn{};                 // vehicleFlags.bEngineOn
    bool lightsOn{};                 // vehicleFlags.bLightsOn, written
    std::uint8_t overrideLights{};   // m_nOverrideLights: 1 off, 2 on
    std::uint16_t alarmState{};      // m_nAlarmState
    bool halogenLights{};            // handling flag 0x400000
    float brakePedal{};              // m_fBreakPedal (+0x4A0)
    bool handbrakeOn{};              // vehicleFlags.bIsHandbrakeOn
    Vector3 moveSpeed{};             // m_vecMoveSpeed (the headlights' point light, 0x6E2753)
    bool hasDriver{};
    std::uint32_t driverPedType{};   // m_pDriver->m_nPedType
    std::uint16_t driverRandomSeed{};
    float contactSurfaceBrightness{}; // +0x12C
    // CDamageManager::GetLightStatus for lights 0..3 (front left, front right, rear right,
    // rear left); 0 = intact.
    std::array<std::uint32_t, 4> lightStatus{};
    bool rearBumperDamaged{};        // GetPanelStatus(REAR_BUMPER) != 0
    // CVehicleModelInfo::m_pVehicleStruct->m_avDummyPos: headlights, taillights,
    // headlights2, taillights2.
    std::array<Vector3, 4> dummies{};
    std::uint8_t renderLights{};     // written
    float popUpRotation{};           // CAutomobile +0x958 (MODEL_ZR350), written
};

struct VehicleLightsInputs {
    std::uint8_t clockHours{}, clockMinutes{};
    float foggyness{};            // CWeather::Foggyness
    float wetRoads{};             // CWeather::WetRoads
    bool camNoRain{};             // CCullZones::CamNoRain
    bool currentZoneIsGangArea{}; // CPopCycle::m_bCurrentZoneIsGangArea (0xC0BC5C)
    Vector3 cameraPosition{};
    float lodDistMultiplier{1.0f}; // TheCamera.m_fLODDistMultiplier (0xB6F118)
    bool firstPersonCamera{};     // the active camera's mode is MODE_1STPERSON (16)
    bool isPlayerVehicle{};       // FindPlayerVehicle() == this
    float timeStep{1.0f};
    std::uint32_t timeInMs{};
    bool forceLightsOff{};        // CVehicle::ms_forceVehicleLightsOff (0xC1CC18)
};

// CVehicle::GetVehicleLightsStatus (0x6D55C0).
SA_CORE_API bool GetVehicleLightsStatus(const VehicleLightsState& vehicle, const VehicleLightsInputs& inputs);

// CVehicle::DoHeadLightEffect (0x6E0A50): the headlight and its line corona. lightId 0 is the
// main pair (dummy 0), 1 the second pair (dummy 2). sizeAngleFirst is the order of the copy
// inlined in DoVehicleLights for the second pair ((1 - d / 150) * angle * 0.4, rather than
// (1 - d / 150) * 0.4 * angle). Returns !disabled, as the executable does.
SA_CORE_API bool DoHeadLightEffect(CoronaSink& coronas, const VehicleLightsState& vehicle,
    const VehicleLightsInputs& inputs, std::int32_t lightId, bool isRight, bool disabled, std::int32_t entity,
    std::uint32_t idBase, bool sizeAngleFirst = false);
// CVehicle::DoTailLightEffect (0x6E1780). Returns whether the light is lit (braking or the
// static emission of switched-on lights).
SA_CORE_API bool DoTailLightEffect(CoronaSink& coronas, const VehicleLightsState& vehicle,
    const VehicleLightsInputs& inputs, std::int32_t lightId, bool isRight, bool disabled, bool staticEmission,
    std::int32_t entity, std::uint32_t idBase);
// CPointLights::AddLight (0x7000E0) as DoVehicleLights calls it: type 1 (directional).
struct VehiclePointLight {
    Vector3 position{}, direction{};
    float radius{}, red{}, green{}, blue{};
    std::uint8_t fogType{};
    bool attached{};      // attachedTo is the vehicle (the brake light)
};

// What DoVehicleLights does after the coronas (0x6E2711..0x6E28EF) when the lights are on: the
// light pool (DoHeadLightReflection with the front lights' "intact" flags, not for trains) and
// the point lights of the headlights and the brakes.
struct VehicleLightsEffects {
    bool reflection{};
    bool reflectionLeft{}, reflectionRight{};
    std::vector<VehiclePointLight> pointLights;
};

// CVehicle::DoVehicleLights (0x6E1A60). effects, when given, receives the light pool request and
// the point lights.
SA_CORE_API void DoVehicleLights(CoronaSink& coronas, VehicleLightsState& vehicle, const VehicleLightsInputs& inputs,
    std::uint32_t flags, std::int32_t entity, std::uint32_t idBase, VehicleLightsEffects* effects = nullptr);

// The shadow CShadows::StoreCarLightShadow (0x70C500) is asked for: a 45, 45, 45 additive quad,
// headlight1 (0xC403FC) for one light, headlight (0xC403F8) for the pair, faded from 7 m
// behind the camera's plane.
struct CarLightShadow {
    bool twin{};
    Vector3 position{};
    float frontX{}, frontY{}, sideX{}, sideY{};
    std::uint8_t red{0x2D}, green{0x2D}, blue{0x2D};
    float behind{7.0f};
};

// CVehicle::DoHeadLightReflection (0x6E1720), DoHeadLightReflectionSingle (0x6E1440) and
// DoHeadLightReflectionTwin (0x6E1600): matrix is the one DoVehicleLights got; left and right
// are the front lights' "intact" flags. False when nothing is stored.
SA_CORE_API bool DoHeadLightReflection(const VehicleLightsState& vehicle, const Matrix& matrix, std::uint32_t flags,
    bool left, bool right, CarLightShadow& out);

// What CShadows::StoreCarLightShadow reads besides the shadow.
struct CarLightShadowInputs {
    Vector3 cameraPosition{};
    float cameraFrontX{}, cameraFrontY{}; // TheCamera +0xDC, +0xE0 (0xB6F104, 0xB6F108)
    bool cameraOverride{};                // the active cam's mode is 1 or 0x25, or 0xB5F851 is set
    Vector3 moveSpeed{};                  // the vehicle's m_vecMoveSpeed
    float timeStep{1.0f};                 // CTimer::ms_fTimeStep
    bool isPlayerVehicle{};
};

enum class CarLightShadowKind : std::uint8_t {
    None,    // too far or behind the camera
    Static,  // CShadows::StoreStaticShadow (id = the vehicle address doubled + 0x16, type 2, intensity 0x80, z distance
             // 6, scale 1, no draw distance, not temporary, up distance 0.4)
    Stored,  // CShadows::StoreShadowToBeRendered (type 2, intensity 0x80, z distance 6, not on water,
             // scale 1, drawOnBuildings for the player's vehicle)
};

// CShadows::StoreCarLightShadow (0x70C500): which store, with the colour faded between 20.25 and
// 27 m (1 - (d - 18) / 9).
SA_CORE_API CarLightShadowKind StoreCarLightShadow(CarLightShadow& shadow, const CarLightShadowInputs& inputs);
// The flags CAutomobile::PreRender passes (0x6ABC9D): 0 for the combine harvester (532) and
// the quad (471), else twin with bit 1; -1 when PreRender does not call DoVehicleLights
// (RC bandit 441, rhino 432, model -2, the +0x42C sign bit, appearance heli).
SA_CORE_API std::uint32_t AutomobileLightsFlags(std::int32_t modelIndex);

// CVehicle::DoHeadLightBeam (0x6E0E20): the five vertices and their alpha (white, source
// alpha over one, no depth write, no culling), indices 0 1 4, 1 3 4, 2 3 4, 0 2 4.
struct HeadLightBeam {
    bool drawn{};
    std::array<Vector3, 5> vertices{};
    std::array<std::uint8_t, 5> alpha{};
};
SA_CORE_API HeadLightBeam DoHeadLightBeam(const VehicleLightsState& vehicle, const Vector3& cameraPosition,
    std::int32_t lightId, bool isRight);

}
