#include "Curves.h"
#include "EntryExits.h"

#include <bit>
#include <cstdio>
#include <fstream>
#include <vector>

using Event = std::vector<std::uint32_t>;

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    auto readFloat = [&]() {
        std::uint32_t value{};
        input >> value;
        return std::bit_cast<float>(value);
    };
    auto vectorBits = [](const sa::Vector3& vector) {
        return std::array<std::uint32_t, 3>{std::bit_cast<std::uint32_t>(vector.x),
            std::bit_cast<std::uint32_t>(vector.y), std::bit_cast<std::uint32_t>(vector.z)};
    };
    auto readPed = [&](sa::EntryExitGangPed& ped) {
        ped.position = {readFloat(), readFloat(), readFloat()};
        ped.rotation = readFloat();
        ped.targetRotation = readFloat();
        ped.heading = readFloat();
        unsigned area{};
        input >> area >> ped.entryExitHandle;
        if (area > 255) return false;
        ped.area = static_cast<std::uint8_t>(area);
        return static_cast<bool>(input);
    };
    int player, active, leader;
    unsigned cases = 0;
    while (input >> player >> active >> leader) {
        if (player < 0 || player >= 8) return 2;
        std::array<std::int32_t, 7> members{};
        for (auto& member : members) {
            input >> member;
            if (member < -1 || member >= 8) return 2;
        }
        std::array<sa::EntryExitGangOffset, 8> offsets{};
        for (auto& offset : offsets) offset = {readFloat(), readFloat()};
        std::array<unsigned, 8> answers{};
        for (auto& answer : answers) {
            input >> answer;
            if (answer > 1) return 2;
        }
        std::array<sa::EntryExitGangPed, 8> peds{};
        for (auto& ped : peds) {
            unsigned matrix{};
            input >> matrix; // Host storage is resolved into the same portable position/heading.
            if (matrix > 1 || !readPed(ped)) return 2;
        }
        unsigned eventCount{};
        input >> eventCount;
        if (!input || eventCount > 32) return 2;
        std::vector<Event> expectedTrace, actualTrace;
        for (unsigned index = 0; index < eventCount; ++index) {
            std::uint32_t kind{};
            input >> kind;
            if (kind > 2) return 2;
            Event event(kind == 0 ? 7 : kind == 1 ? 6 : 3);
            event[0] = kind;
            for (std::size_t field = 1; field < event.size(); ++field) input >> event[field];
            expectedTrace.push_back(std::move(event));
        }
        std::array<sa::EntryExitGangPed, 8> expected{};
        for (auto& ped : expected) if (!readPed(ped)) return 2;
        unsigned checks = 0;
        sa::Curves::TestCurves();
        sa::WarpGangWithPlayer(player, peds, members, offsets, active != 0, leader != 0,
            [&](const sa::Vector3& start, const sa::Vector3& end) {
                const auto from = vectorBits(start), to = vectorBits(end);
                actualTrace.push_back({0, from[0], from[1], from[2], to[0], to[1], to[2]});
                return checks < answers.size() && answers[checks++] != 0;
            },
            [&](std::int32_t handle, const sa::Vector3& position, bool reset) {
                const auto point = vectorBits(position);
                actualTrace.push_back({1, static_cast<std::uint32_t>(handle), point[0], point[1], point[2],
                                       static_cast<std::uint32_t>(reset)});
            },
            [&](std::int32_t handle, std::int32_t flag) {
                actualTrace.push_back({2, static_cast<std::uint32_t>(handle), static_cast<std::uint32_t>(flag)});
            });
        if (actualTrace != expectedTrace) {
            std::printf("gang trace mismatch in case %u: got %zu events, expected %zu\n",
                cases, actualTrace.size(), expectedTrace.size());
            return 1;
        }
        for (std::size_t index = 0; index < peds.size(); ++index) {
            const auto& actual = peds[index];
            const auto& reference = expected[index];
            const std::array<float, 6> got{actual.position.x, actual.position.y, actual.position.z,
                                          actual.rotation, actual.targetRotation, actual.heading};
            const std::array<float, 6> wanted{reference.position.x, reference.position.y, reference.position.z,
                                             reference.rotation, reference.targetRotation, reference.heading};
            for (std::size_t field = 0; field < got.size(); ++field) {
                const auto a = std::bit_cast<std::uint32_t>(got[field]);
                const auto b = std::bit_cast<std::uint32_t>(wanted[field]);
                if (a != b) {
                    std::printf("gang field mismatch case %u ped %zu field %zu: %08x != %08x\n",
                        cases, index, field, a, b);
                    return 1;
                }
            }
            if (actual.area != reference.area || actual.entryExitHandle != reference.entryExitHandle) return 1;
        }
        ++cases;
    }
    if (!input.eof() || cases != 512) return 2;
    std::printf("gang warp and empty curve hook: %u states compared\n", cases);
    return 0;
}
