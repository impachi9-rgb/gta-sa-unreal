#include "StuckCarCheck.h"
#include "PedPhysicsInternal.h"
#include <cmath>

namespace sa {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Control/script.cpp (GPL-3.0); checked against the 1.0 US instructions.
void StuckCarCheck::Init() { // 0x4639E0 (inlines ResetArrayElement, 0x463970)
    for (auto& entry : entries_) { entry = Entry{}; }
}
void StuckCarCheck::RemoveCarFromCheck(std::int32_t handle) { // 0x463B80
    for (auto& entry : entries_) {
        if (entry.handle == handle) { entry = Entry{}; }
    }
}
bool StuckCarCheck::HasCarBeenStuckForAWhile(std::int32_t handle) const { // 0x463C00
    for (const auto& entry : entries_) {
        if (entry.handle == handle) { return entry.stuck; } // first match, even if not stuck
    }
    return false;
}
void StuckCarCheck::ClearStuckFlagForCar(std::int32_t handle) { // 0x463C40
    for (auto& entry : entries_) {
        if (entry.handle == handle) { entry.stuck = false; }
    }
}
bool StuckCarCheck::IsCarInStuckCarArray(std::int32_t handle) const { // 0x463C70
    for (const auto& entry : entries_) {
        if (entry.handle == handle) { return true; }
    }
    return false;
}
void StuckCarCheck::AddCarToCheck(std::int32_t handle, float radius, std::uint32_t checkTime,
    bool warp, bool stuck, bool upsideDown, bool inWater, std::int8_t nodes,
    std::uint32_t now, StuckCarServices& services) { // 0x465970
    const auto* vehicle = services.ResolveVehicle(handle);
    if (!vehicle) { return; }
    for (auto& entry : entries_) {
        if (entry.handle < 0) {
            entry = {handle, vehicle->position, now, radius, checkTime,
                false, warp, stuck, upsideDown, inWater, nodes};
            return;
        }
    }
}
bool StuckCarCheck::AttemptToWarpVehicle(StuckCarVehicle& vehicle, const Vector3& position,
    float heading, StuckCarServices& services) { // 0x463A60
    if (services.IsSphereVisible(position, 4.f, false)) { return false; }
    if (services.MirrorActive() && services.IsSphereVisible(position, 4.f, true)) { return false; }
    const Vector3 minimum{position.x - 4.f, position.y - 4.f, position.z - 4.f};
    const Vector3 maximum{position.x + 4.f, position.y + 4.f, position.z + 4.f};
    if (services.MissionEntitiesInCube(minimum, maximum) != 0) { return false; }
    services.SetCoordinates(vehicle, position);
    services.SetHeading(vehicle, heading * 0.01745329238474369f); // 0x8595EC
    return true;
}
void StuckCarCheck::Process(std::uint32_t now, StuckCarServices& services) { // 0x465680
    using pedphys::Round24;
    for (auto& entry : entries_) {
        if (entry.handle < 0) { continue; }
        auto* vehicle = services.ResolveVehicle(entry.handle);
        if (!vehicle) { entry = Entry{}; continue; }
        if (!vehicle->hasDriver) {
            entry.lastPosition = vehicle->position;
            entry.lastChecked = now;
            continue; // the existing stuck flag is retained
        }
        if (now > entry.lastChecked + entry.checkTime) {
            const auto dx = Round24(static_cast<double>(vehicle->position.x) - entry.lastPosition.x);
            const auto dy = Round24(static_cast<double>(vehicle->position.y) - entry.lastPosition.y);
            const auto dz = Round24(static_cast<double>(vehicle->position.z) - entry.lastPosition.z);
            const auto magnitude = Round24(std::sqrt(Round24(Round24(Round24(dz * dz) + Round24(dy * dy)) +
                Round24(dx * dx))));
            entry.stuck = magnitude < entry.radius;
            entry.lastPosition = vehicle->position;
            entry.lastChecked = now;
        }
        if (!entry.warp) { continue; }
        bool shouldWarp = entry.warpIfStuck && entry.stuck;
        // Do not short-circuit the upside-down service when another condition is already true.
        if (entry.warpIfUpsideDown && services.IsUpsideDown(*vehicle)) { shouldWarp = true; }
        if (entry.warpIfInWater && vehicle->inWater) { shouldWarp = true; }
        if (!shouldWarp || services.IsVehicleVisible(*vehicle)) { continue; }
        if (entry.nodesToCheck < 0) {
            const auto candidate = services.BetweenNodes(vehicle->oldNode, vehicle->newNode);
            if (candidate.found) {
                AttemptToWarpVehicle(*vehicle, candidate.position, candidate.heading, services);
            }
        } else {
            for (std::uint8_t index = 0; index < entry.nodesToCheck; ++index) {
                const auto node = services.NthClosestNode(vehicle->position, index);
                const auto candidate = services.NodeCoordinates(node);
                if (candidate.found) {
                    const float heading = services.NodeHeading(node);
                    if (AttemptToWarpVehicle(*vehicle, candidate.position, heading, services)) { break; }
                }
            }
        }
    }
}
}
