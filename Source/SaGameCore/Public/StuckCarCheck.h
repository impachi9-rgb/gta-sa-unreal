#pragma once
#include "SaCoreExport.h"
#include "TimeCycle.h"
#include <array>
#include <cstdint>

namespace sa {
struct StuckCarVehicle {
    Vector3 position{};
    bool hasDriver{}, inWater{};
    std::uint32_t oldNode{}, newNode{};
};
struct StuckCarPlacement {
    Vector3 position{};
    float heading{}; // degrees
    bool found{};
};

// Explicit world boundaries: the core never assumes a missing service succeeded.
struct SA_CORE_API StuckCarServices {
    virtual ~StuckCarServices() = default;
    virtual StuckCarVehicle* ResolveVehicle(std::int32_t handle) = 0;
    virtual bool IsUpsideDown(StuckCarVehicle& vehicle) = 0;
    virtual bool IsVehicleVisible(StuckCarVehicle& vehicle) = 0;
    virtual bool MirrorActive() const = 0;
    virtual bool IsSphereVisible(const Vector3& position, float radius, bool mirror) = 0;
    // Count at most two mission entities; vehicles, peds and objects, no output array.
    virtual std::int16_t MissionEntitiesInCube(const Vector3& minimum, const Vector3& maximum) = 0;
    virtual StuckCarPlacement BetweenNodes(std::uint32_t oldNode, std::uint32_t newNode) = 0;
    // Vehicle nodes, max distance bits 0x497423FE; native filters false/true/false/false.
    virtual std::uint32_t NthClosestNode(const Vector3& position, std::uint8_t index) = 0;
    virtual StuckCarPlacement NodeCoordinates(std::uint32_t node) = 0;
    virtual float NodeHeading(std::uint32_t node) = 0;
    // Move the host vehicle and update its exposed position before returning.
    virtual void SetCoordinates(StuckCarVehicle& vehicle, const Vector3& position) = 0;
    virtual void SetHeading(StuckCarVehicle& vehicle, float radians) = 0;
};

class SA_CORE_API StuckCarCheck {
public:
    static constexpr std::int32_t kCapacity = 16;
    struct Entry {
        std::int32_t handle{-1};
        Vector3 lastPosition{-5000.f, -5000.f, -5000.f};
        std::uint32_t lastChecked{0xFFFFFFFFu};
        float radius{};
        std::uint32_t checkTime{};
        bool stuck{}, warp{}, warpIfStuck{}, warpIfUpsideDown{}, warpIfInWater{};
        std::int8_t nodesToCheck{};
    };
    void Init();
    void AddCarToCheck(std::int32_t handle, float radius, std::uint32_t checkTime,
        bool warp, bool stuck, bool upsideDown, bool inWater, std::int8_t nodes,
        std::uint32_t now, StuckCarServices& services);
    void RemoveCarFromCheck(std::int32_t handle);
    bool HasCarBeenStuckForAWhile(std::int32_t handle) const;
    void ClearStuckFlagForCar(std::int32_t handle);
    bool IsCarInStuckCarArray(std::int32_t handle) const;
    void Process(std::uint32_t now, StuckCarServices& services);
    static bool AttemptToWarpVehicle(StuckCarVehicle& vehicle, const Vector3& position,
        float heading, StuckCarServices& services);
    const Entry& At(std::int32_t index) const { return entries_[index]; }
private:
    std::array<Entry, kCapacity> entries_{};
};
}
