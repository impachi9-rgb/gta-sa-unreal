// Adapted from Almamu/gtasa-pc-matching, src/Game/Vehicles/Bmx.h and Bmx.cpp,
// b9840f3f9d4783aeb12f178732f70dabe4159495 (GPL-3.0).
// Also consulted gta-reversed, source/game_sa/Entity/Vehicle/Bmx.cpp,
// 7beed6d04dc4a113dcce06e096c1d432882896de.
#include "BmxLifecycle.h"

namespace sa {

// CBmx::SetUpWheelColModel, 0x6BF9B0: no wheel collision model, no side effects.
bool SetUpBmxWheelColModel() {
    return false;
}

// CBmx::BurstTyre, 0x6BF9C0: BMX tyres cannot be burst by this virtual call.
bool BurstBmxTyre(std::uint8_t, bool) {
    return false;
}

// CBmx::BlowUpCar, 0x6C0560: deliberately empty, unlike CBike::BlowUpCar.
void BlowUpBmx(std::int32_t, bool) {
}

// CBmx::~CBmx, 0x6BF9D0: Terminate (0x4FB8C0), then CBike::~CBike (0x6B57A0).
void DestroyBmx(const BmxDestructionServices& services) {
    services.terminateVehicleAudio();
    services.destroyBike();
}

}
