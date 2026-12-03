#include "Bridge.h"

// gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Control/bridge.cpp; confirmed in the original 1.0 US instructions.
namespace sa::bridge {
void Init() {} // 0x41BC70
void Update() {} // 0x41BC80
bool ShouldLightsBeFlashing() { return false; } // 0x41BC90
void FindBridgeEntities() {} // 0x41BCA0
bool ThisIsABridgeObjectMovingUp(std::uint32_t) { return false; } // 0x41BCB0
}
