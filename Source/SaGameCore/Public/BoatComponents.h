#pragma once
#include "SaCoreExport.h"
#include <array>
#include <cstdint>

namespace sa::boat {
using Handle = std::uint32_t;
struct Position { float x{}, y{}, z{}; };
struct Components {
    std::array<Handle, 12> nodes{};
    Handle clump{};
    Handle engineFire{};
    std::array<Handle, 2> propellerEffects{};
    std::uint8_t handlingId{};
    std::uint8_t currentField{};
};
struct Handling { float mass{}, acceleration{}, steeringLock{}; };
struct DebugInput {
    bool isPlayerVehicle{};
    // Start comes from the boat's selected pad; the left-button edge always comes from pad 0.
    std::uint16_t selectedPadStart{}, padZeroLeft{}, padZeroOldLeft{};
    std::uint8_t modelHandlingId{};
};
class SA_CORE_API Services {
public:
    virtual ~Services() = default;
    virtual void FillFrameArray(Handle clump, std::array<Handle, 12>& nodes) = 0;
    virtual Position FrameWorldPosition(Handle frame) = 0;
    virtual void KillEffect(Handle effect) = 0;
    virtual void TerminateAudio() = 0;
    // The original formats two local strings, with no display call. The backend owns formatting.
    virtual void FormatHandling(bool thrust, double value) = 0;
};
SA_CORE_API Handle GetAtomicObject(Handle object, std::uint8_t flags, Handle& result);
// Boat-specific destructor body. The owner must subsequently destroy its base vehicle.
SA_CORE_API void ReleaseResources(Components& boat, Services& services);
SA_CORE_API void ProcessOpenDoor();
SA_CORE_API void SetupModelNodes(Components& boat, Services& services);
// Requires a valid index in [0, 12) and a frame accepted by the backend, as in the executable.
SA_CORE_API Position ComponentWorldPosition(const Components& boat, std::int32_t component, Services& services);
SA_CORE_API bool IsComponentPresent(std::int32_t component);
SA_CORE_API void DebugCode(Components& boat, const DebugInput& input, Services& services);
SA_CORE_API void DisplayHandlingData(const Handling& handling, Services& services);
SA_CORE_API void ModifyHandlingValue(const Components& boat, Handling& handling, bool plus);
}
