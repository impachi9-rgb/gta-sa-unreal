#include "BuildingLifecycle.h"
#include <cstdio>
#include <fstream>
#include <utility>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    unsigned render{}, clear{};
    unsigned cases = 0;
    while (input >> render >> clear) {
        std::uint32_t flags{};
        unsigned model{}, afterDelete{}, refs{}, capacity{}, nullPointer{};
        std::int32_t replacement{}, slot{};
        input >> flags >> model >> afterDelete >> refs >> replacement >> capacity >> slot >> nullPointer;
        if (!input || capacity > 16 || model > 65535 || afterDelete > 65535 || refs > 65535) return 2;
        std::vector<std::uint8_t> slots(capacity);
        for (auto& flag : slots) {
            unsigned value{};
            if (!(input >> value) || value > 255) return 2;
            flag = static_cast<std::uint8_t>(value);
        }
        bool expectedValid{};
        std::uint32_t expectedFlags{};
        unsigned expectedModel{}, expectedRender{}, count{};
        input >> expectedValid >> expectedFlags >> expectedModel >> expectedRender >> count;
        if (!input || count > 5) return 2;
        std::vector<std::pair<int, std::int32_t>> expected(count), events;
        for (auto& event : expected) input >> event.first >> event.second;
        if (!input) return 2;
        sa::BuildingState state{render != 0, flags, static_cast<std::uint16_t>(model)};
        const auto candidate = nullPointer ? std::optional<std::int32_t>{} : std::optional<std::int32_t>{slot};
        const bool valid = sa::IsBuildingSlotValid(candidate, slots);
        sa::ProcessBuildingControl(state);
        sa::PreRenderBuilding(state, [&](sa::BuildingRenderStep step) {
            const int kind = static_cast<int>(step) + 1;
            events.emplace_back(kind, state.modelIndex);
            if (kind == 1 && clear) state.hasRenderObject = false;
        });
        bool correctLookup = true;
        sa::ReplaceBuildingModel(state, replacement, [&]() {
            events.emplace_back(4, state.modelIndex);
            state.hasRenderObject = false;
            state.modelIndex = static_cast<std::uint16_t>(afterDelete);
        }, [&](std::int32_t index) {
            correctLookup = index == static_cast<std::int32_t>(afterDelete);
            return static_cast<std::uint16_t>(refs);
        }, [&](std::int32_t index) {
            events.emplace_back(5, index);
        });
        sa::ProcessBuildingCollision(state);
        if (!correctLookup || valid != expectedValid || state.flags != expectedFlags ||
            state.modelIndex != expectedModel || state.hasRenderObject != (expectedRender != 0) || events != expected) {
            std::printf("building mismatch case %u\n", cases);
            return 1;
        }
        ++cases;
    }
    if (!input.eof() || cases != 1024) return 2;
    std::printf("Buildings: %u states compared across five functions\n", cases);
}
