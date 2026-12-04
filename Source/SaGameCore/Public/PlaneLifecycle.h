#pragma once
#include "CarDamage.h"
#include <span>

namespace sa::plane {
using Handle = std::uint32_t;
struct State {
    float yaw{}, pitch{}, roll{}, throttle{}, scriptThrottle{};
    float engineSpeed{}, propellerAngle{}, gearAngle{};
    float takeoffDirection{}, flightDirection{}, avoidingTerrain{};
    float lowestHeight{}, desiredHeight{}, minTerrainHeight{}, oldTilt{}, previousRoll{};
    std::uint32_t stallCounter{}, onGroundTimer{}, damageWaveCounter{}, firePressedTime{};
    Handle lastMissileTarget{}, gunFlashArray{}, fire{};
    std::array<Handle,4> nozzles{};
    std::uint8_t firingRate{}, sizeFlags{}, removalFlags{};
    bool fxActive{};
    std::uint32_t physicalFlags{}, subType{};
    std::uint16_t extendedRemovalRange{}, miscComponentAngle{};
    std::array<float,4> wheelHeights{};
    CarDoor door;
    std::uint8_t doorStatus{};
    CarBouncingPanel panel;
};
class SA_CORE_API Services {
public:
    virtual ~Services() = default;
    virtual void HideFirstObject(std::int32_t modelNode) = 0;
    virtual float WheelPositionZ(std::int32_t wheel, bool alternate) = 0;
    virtual void KillEffect(Handle effect) = 0;
    virtual void DestroyEffect(Handle effect) = 0;
    virtual void FreeGunFlashArray(Handle array) = 0;
    virtual void TerminateAudio() = 0;
};
// Only CPlane's own initialization, after the base automobile is constructed.
SA_CORE_API void Initialise(State& state, std::int32_t modelId, std::uint16_t hydraNozzleLimit, Services& services);
// flashes contains exactly the model's GetPlaneNumGuns() entries; base destruction follows externally.
SA_CORE_API void ReleaseResources(State& state, std::span<const Handle> flashes, Services& services);
SA_CORE_API void IsAlreadyFlying(State& state, std::uint32_t timeInMs);
SA_CORE_API bool SetUpWheelColModel();
SA_CORE_API bool BurstTyre();
SA_CORE_API std::uint8_t SetupDamageAfterLoad(std::uint8_t flags);
}
