#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// The base of the ScriptWorld interfaces (ScriptWorld.h): coordinates, the reporting of
// defaults that a command reaches, and the CMissionCleanup entry the VM hands to the game.
namespace sa::scm {

struct Vec3 {
    float x{};
    float y{};
    float z{};
};

// A CMissionCleanup entry (8 bytes, 75 of them in CTheScripts::MissionCleanUp at 0xA90850).
// Types as the executable's command cases pass them: 1 vehicle, 2 ped, 3 object, 4 effect
// system, 7 and 8 task sequences, 9 decision maker.
struct MissionCleanupEntry {
    std::uint8_t type{};
    std::int32_t handle{};
};

class SA_CORE_API ScriptWorldBase {
public:
    virtual ~ScriptWorldBase() = default;
    // Called by the defaults with the area and method name; reports each one once to sink.
    virtual void Unimplemented(std::string_view area, std::string_view what);
    std::function<void(std::string_view)> sink;

private:
    std::vector<std::string> reported_;
};

}
