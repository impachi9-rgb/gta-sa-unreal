#pragma once

#include "SaCoreExport.h"
#include <cstdint>
#include <functional>

namespace sa {

// The BMX overrides do not inspect the vehicle or the supplied collision model.
SA_CORE_API bool SetUpBmxWheelColModel();
SA_CORE_API bool BurstBmxTyre(std::uint8_t piece, bool physicalEffect);
SA_CORE_API void BlowUpBmx(std::int32_t culprit, bool inCutscene);

struct BmxDestructionServices {
    std::function<void()> terminateVehicleAudio;
    std::function<void()> destroyBike;
};
// Required services refer to the same vehicle and do not throw. Base-bike destruction
// is a host boundary: the core preserves the derived destructor's call order.
SA_CORE_API void DestroyBmx(const BmxDestructionServices& services);

}
