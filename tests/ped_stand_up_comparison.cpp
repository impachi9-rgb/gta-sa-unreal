// Replay CTaskSimpleStandUp's complete task bodies from the 1.0 US EXE.
// Animation loading/playback and task allocation are explicit service boundaries.
#include "PedStandUp.h"
#include "AnimBlendClump.h"

#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: ped_stand_up_comparison <fixture>\n";
        return 2;
    }
    std::ifstream input(argv[1]);
    std::string line;
    std::size_t cases = 0, failures = 0;
    std::array<std::size_t, 8> covered{};
    while (std::getline(input, line)) {
        std::istringstream words(line);
        std::int32_t op, sit, finished, present, priority;
        std::uint32_t flags, delta;
        std::array<std::uint32_t, 12> expected{};
        if (!(words >> op >> sit >> finished >> present >> flags >> delta >> priority) || op < 0 || op > 7) {
            std::cerr << "invalid input at case " << cases << '\n';
            return 2;
        }
        for (auto& value : expected) {
            if (!(words >> value)) {
                std::cerr << "truncated fixture at case " << cases << '\n';
                return 2;
            }
        }
        std::string extra;
        if (words >> extra) {
            std::cerr << "extra fixture field\n";
            return 2;
        }

        sa::AnimBlendHierarchy hierarchy;
        sa::AnimBlendAssociation association(std::span<const int>{}, hierarchy);
        std::array<std::uint32_t, 4> request{};
        const sa::PedStandUpBlend blend = [&](std::int32_t group, std::int32_t anim, float amount)
            -> sa::AnimBlendAssociation& {
            ++request[0];
            request[1] = static_cast<std::uint32_t>(group);
            request[2] = static_cast<std::uint32_t>(anim);
            request[3] = std::bit_cast<std::uint32_t>(amount);
            return association;
        };
        auto task = std::make_unique<sa::PedStandUpTask>(sit != 0);
        if (finished) {
            task->FinishAnim();
        }
        if (present) {
            task->StartAnim(blend);
        }
        association.flags = static_cast<std::uint16_t>(flags);
        association.blendDelta = std::bit_cast<float>(delta);
        request = {};
        std::uint32_t result = 0;
        std::unique_ptr<sa::PedStandUpTask> clone;
        switch (op) {
        case 0: task = std::make_unique<sa::PedStandUpTask>(sit != 0); break;
        case 1: result = static_cast<std::uint32_t>(task->GetTaskType()); break;
        case 2: clone = task->Clone(); break;
        case 3: task.reset(); break;
        case 4: result = task->MakeAbortable(priority); break;
        case 5:
            if (present) {
                association.callback(association);
            } else {
                task->FinishAnim();
            }
            break;
        case 6: task->StartAnim(blend); break;
        case 7: result = task->ProcessPed(blend); break;
        }
        const sa::PedStandUpTask* out = clone ? clone.get() : task.get();
        const std::array<std::uint32_t, 12> actual{
            result,
            out ? static_cast<std::uint32_t>(out->sitOnStep()) : 0,
            out ? static_cast<std::uint32_t>(out->finished()) : 0,
            out ? static_cast<std::uint32_t>(out->animation() != nullptr) : 0,
            association.flags, std::bit_cast<std::uint32_t>(association.blendDelta),
            static_cast<std::uint32_t>(association.callbackType), static_cast<std::uint32_t>(!!association.callback),
            request[0], request[1], request[2], request[3]};
        ++cases;
        ++covered[static_cast<std::size_t>(op)];
        if (actual != expected) {
            if (++failures <= 10) {
                std::cerr << "case " << cases << " op " << op << ":";
                for (std::size_t i = 0; i < actual.size(); ++i) {
                    if (actual[i] != expected[i]) {
                        std::cerr << " field " << i << " port=" << actual[i] << " exe=" << expected[i];
                    }
                }
                std::cerr << '\n';
            }
        }
    }
    for (const auto count : covered) {
        if (!count) {
            std::cerr << "fixture does not cover all 8 functions\n";
            return 2;
        }
    }
    std::cout << "CTaskSimpleStandUp: " << cases << " cases, " << failures << " mismatches, 8 functions\n";
    return input.eof() && cases > 0 && failures == 0 ? 0 : 1;
}
