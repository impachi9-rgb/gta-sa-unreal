#include "HeliPresentation.h"

namespace sa::heli {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Vehicles/Heli.cpp (GPL-3.0). Presentation and resource services are explicit.
bool SetUpWheelColModel() { return false; } // 0x6C4320
bool BurstTyre() { return false; } // 0x6C4330
void ReleaseResources(Handle& array, std::span<const Handle> flashes, Services& services) { // 0x6C4340
    if (array) {
        for (const auto effect : flashes) {
            if (effect) { services.KillEffect(effect); services.DestroyEffect(effect); }
        }
        services.FreeGunFlashArray(array);
        array = 0;
    }
    services.TerminateAudio();
}
void Render(RenderState& state, std::uint32_t timeInMs, Services& services) { // 0x6C4400
    state.removalDeadline = timeInMs + 3000u;
    services.SetVehicleColours(state.colours);
    for (std::size_t i = 0; i < state.rotorFrames.size(); ++i) {
        if (state.rotorFrames[i]) {
            const auto atomic = services.CurrentAtomic(state.rotorFrames[i]);
            if (atomic) { services.SetAtomicAlpha(atomic, i < 2 ? 255 : 0); }
        }
    }
    services.RenderEntity();
}
std::uint8_t SetupDamageAfterLoad(std::uint8_t damageFlags) { // 0x6C4550
    return static_cast<std::uint8_t>(damageFlags & 0xFEu);
}
void InitHelis(Registry& registry) { // 0x6C4560
    registry.helicopters.fill(0);
    for (auto& light : registry.lights) {
        light.source = {}; light.target = {}; light.radius = 0; light.brightness = 0;
    }
    registry.count = 0;
    registry.policeHelisAllowed = true;
}
void AddSearchLight(Registry& registry, const SearchLight& light) { // 0x6C45B0
    registry.lights[registry.count] = light;
    ++registry.count;
}
void PreRenderAlways() {} // 0x6C4640 (unnamed empty PC stub)
}
