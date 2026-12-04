#pragma once
#include "Collision.h"
#include "SaCoreExport.h"
#include <array>
#include <cstdint>
#include <span>

namespace sa::heli {
using Handle = std::uint32_t;
struct SearchLight {
    Vector3 source{}, target{};
    float radius{}, brightness{};
    std::uint32_t uniqueId{};
    std::uint8_t clipIfColliding{}, renderGroundLight{};
};
struct Registry {
    std::array<Handle, 2> helicopters{};
    std::array<SearchLight, 2> lights{};
    std::uint32_t count{};
    bool policeHelisAllowed{};
};
struct RenderState {
    std::uint32_t removalDeadline{};
    std::array<std::uint8_t, 4> colours{};
    // Static main, static tail, moving main, moving tail.
    std::array<Handle, 4> rotorFrames{};
};
class SA_CORE_API Services {
public:
    virtual ~Services() = default;
    virtual void SetVehicleColours(const std::array<std::uint8_t, 4>& colours) = 0;
    virtual Handle CurrentAtomic(Handle frame) = 0;
    virtual void SetAtomicAlpha(Handle atomic, std::uint8_t alpha) = 0;
    virtual void RenderEntity() = 0;
    virtual void KillEffect(Handle effect) = 0;
    virtual void DestroyEffect(Handle effect) = 0;
    virtual void FreeGunFlashArray(Handle array) = 0;
    virtual void TerminateAudio() = 0;
};
SA_CORE_API bool SetUpWheelColModel();
SA_CORE_API bool BurstTyre();
// Base automobile ownership stays external. This is the heli-specific destructor prefix only.
// flashes contains exactly GetPlaneNumGuns() entries when array is nonzero.
SA_CORE_API void ReleaseResources(Handle& array, std::span<const Handle> flashes, Services& services);
SA_CORE_API void Render(RenderState& state, std::uint32_t timeInMs, Services& services);
SA_CORE_API std::uint8_t SetupDamageAfterLoad(std::uint8_t damageFlags);
SA_CORE_API void InitHelis(Registry& registry);
// Requires registry.count < registry.lights.size(), as the original unchecked append does.
SA_CORE_API void AddSearchLight(Registry& registry, const SearchLight& light);
SA_CORE_API void PreRenderAlways();
}
