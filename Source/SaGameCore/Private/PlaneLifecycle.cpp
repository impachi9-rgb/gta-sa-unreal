#include "PlaneLifecycle.h"
#include <bit>

namespace sa::plane {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Vehicles/Planes.cpp (GPL-3.0). Base automobile lifetime is owned by the caller.
void Initialise(State& s, std::int32_t model, std::uint16_t nozzleLimit, Services& services) { // 0x6C8E20 after 0x6C8E52
    s.subType = 4;
    s.yaw = s.pitch = s.roll = s.throttle = 0; s.scriptThrottle = 1;
    s.engineSpeed = s.propellerAngle = s.gearAngle = 0;
    s.stallCounter = s.onGroundTimer = 0;
    s.takeoffDirection = s.flightDirection = s.avoidingTerrain = 0;
    s.lowestHeight = 15; s.desiredHeight = 25; s.minTerrainHeight = 20;
    s.oldTilt = s.previousRoll = 0;
    if (model != 539) { s.physicalFlags |= 0x1000000u; }
    s.extendedRemovalRange = 255; s.sizeFlags |= 4; s.removalFlags |= 0x40;
    if (model == 520 || model == 476 || model == 512 || model == 513 || model == 519 || model == 553) {
        s.doorStatus = 0;
        s.door.openAngle = std::bit_cast<float>(model == 519 ? 0xC016CBE4u : model == 553 ? 0xBFA0D97Cu : 0x3FF1463Bu);
        s.door.closedAngle = 0; s.door.axis = model == 553 ? 2 : 1;
        s.door.dirn = model == 519 ? 0x12 : model == 553 ? 0x14 : 0x13;
        if (model == 519) { services.HideFirstObject(5); }
        if (model == 513) { services.HideFirstObject(7); services.HideFirstObject(4); }
    } else if (model == 539 && s.panel.frameId == -1) {
        s.panel.frameId = 21; s.panel.axis = 1; s.panel.angleLimit = -0.25f;
        s.panel.rotation = {}; s.panel.position = {};
    }
    for (std::int32_t i = 0; i < 4; ++i) {
        const float first = services.WheelPositionZ(i, false);
        const float second = services.WheelPositionZ(i, true);
        s.wheelHeights[static_cast<std::size_t>(i)] = s.wheelHeights[static_cast<std::size_t>(i)] - first + second;
    }
    s.damageWaveCounter = 0; s.gunFlashArray = 0; s.firingRate = 16;
    s.firePressedTime = 0; s.lastMissileTarget = 0;
    s.nozzles.fill(0); s.fire = 0;
    if (model == 520) { s.miscComponentAngle = nozzleLimit; }
    s.fxActive = false;
}
void ReleaseResources(State& s, std::span<const Handle> flashes, Services& services) { // 0x6C9160 before base destructor
    if (s.gunFlashArray) {
        for (auto effect : flashes) { if (effect) { services.KillEffect(effect); services.DestroyEffect(effect); } }
        services.FreeGunFlashArray(s.gunFlashArray); s.gunFlashArray = 0;
    }
    for (auto& effect : s.nozzles) { if (effect) { services.KillEffect(effect); effect = 0; } }
    if (s.fire) { services.KillEffect(s.fire); s.fire = 0; }
    services.TerminateAudio();
}
void IsAlreadyFlying(State& s, std::uint32_t time) { s.onGroundTimer = time - 20000u; } // 0x6CAB90
bool SetUpWheelColModel() { return false; } // 0x6C9140
bool BurstTyre() { return false; } // 0x6C9150
std::uint8_t SetupDamageAfterLoad(std::uint8_t flags) { return static_cast<std::uint8_t>(flags & 0xFEu); } // 0x6CAC10
}
