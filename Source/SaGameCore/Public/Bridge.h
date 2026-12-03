#pragma once

#include "SaCoreExport.h"
#include <cstdint>

// The PC executable's bridge functions really are no-ops/false, not missing implementations.
namespace sa::bridge {
SA_CORE_API void Init(); // 0x41BC70
SA_CORE_API void Update(); // 0x41BC80
SA_CORE_API bool ShouldLightsBeFlashing(); // 0x41BC90
SA_CORE_API void FindBridgeEntities(); // 0x41BCA0
SA_CORE_API bool ThisIsABridgeObjectMovingUp(std::uint32_t model); // 0x41BCB0
}
