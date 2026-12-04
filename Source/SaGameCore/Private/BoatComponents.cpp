#include "BoatComponents.h"
#include "PedPhysicsInternal.h"

namespace sa::boat {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Vehicles/boat.cpp (GPL-3.0). External presentation services are explicit.
Handle GetAtomicObject(Handle object, std::uint8_t flags, Handle& result) { // 0x6F00D0
    if (flags & 4) { result = object; }
    return object;
}
void ReleaseResources(Components& boat, Services& services) { // 0x6F00F0, before CVehicle::~CVehicle
    if (boat.engineFire) { services.KillEffect(boat.engineFire); boat.engineFire = 0; }
    for (auto& effect : boat.propellerEffects) {
        if (effect) { services.KillEffect(effect); effect = 0; }
    }
    services.TerminateAudio();
}
void ProcessOpenDoor() {} // 0x6F0190
void SetupModelNodes(Components& boat, Services& services) { // 0x6F01A0
    boat.nodes.fill(0);
    services.FillFrameArray(boat.clump, boat.nodes);
}
Position ComponentWorldPosition(const Components& boat, std::int32_t component, Services& services) { // 0x6F01D0
    return services.FrameWorldPosition(boat.nodes[static_cast<std::size_t>(component)]);
}
bool IsComponentPresent(std::int32_t) { return true; } // 0x6F0200
void DebugCode(Components& boat, const DebugInput& input, Services& services) { // 0x6F0D00
    if (input.isPlayerVehicle && input.selectedPadStart == 0 && input.padZeroLeft != 0 && input.padZeroOldLeft == 0) {
        boat.handlingId = input.modelHandlingId;
        SetupModelNodes(boat, services);
    }
}
void DisplayHandlingData(const Handling& handling, Services& services) { // 0x6F0D90
    services.FormatHandling(true, pedphys::Round24(static_cast<double>(handling.acceleration) * handling.mass));
    services.FormatHandling(false, handling.steeringLock);
}
void ModifyHandlingValue(const Components& boat, Handling& handling, bool plus) { // 0x6F0DE0
    if (boat.currentField == 4) { handling.steeringLock += plus ? 1.0f : -1.0f; }
}
}
