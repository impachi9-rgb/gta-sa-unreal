#include "Scripted2dEffects.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Row {
    std::istringstream input;
    explicit Row(const std::string& line) : input(line) {}
    std::int64_t Read() {
        std::int64_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    void Check(std::int64_t actual) {
        const auto expected = Read();
        if (expected != actual) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
};
sa::Scripted2dEffectSlot ReadSlot(Row& row) {
    sa::Scripted2dEffectSlot slot;
    slot.active = static_cast<std::uint8_t>(row.Read());
    slot.scriptReference = static_cast<std::uint16_t>(row.Read());
    slot.sequenceTask = static_cast<std::int32_t>(row.Read());
    for (auto& value : slot.userTypes) value = static_cast<std::int32_t>(row.Read());
    for (auto& value : slot.userPedTypes) value = static_cast<std::int32_t>(row.Read());
    slot.useList = static_cast<std::uint8_t>(row.Read());
    slot.effectPairs.count = static_cast<std::int32_t>(row.Read());
    for (auto& pair : slot.effectPairs.pairs) {
        for (auto& endpoint : pair.endpoints) {
            endpoint.effect = static_cast<std::int32_t>(row.Read());
            endpoint.waitingTask = static_cast<std::int32_t>(row.Read());
            endpoint.partnerTask = static_cast<std::int32_t>(row.Read());
            endpoint.partnerUseMode = static_cast<std::int32_t>(row.Read());
        }
        pair.usePartnerImmediately = static_cast<std::uint8_t>(row.Read());
    }
    slot.useAgain = static_cast<std::uint8_t>(row.Read());
    slot.radius = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
    return slot;
}
std::vector<std::int64_t> Values(const sa::Scripted2dEffectSlot& slot) {
    std::vector<std::int64_t> values{slot.active, slot.scriptReference, slot.sequenceTask};
    for (auto value : slot.userTypes) values.push_back(value);
    for (auto value : slot.userPedTypes) values.push_back(value);
    values.push_back(slot.useList);
    values.push_back(slot.effectPairs.count);
    for (const auto& pair : slot.effectPairs.pairs) {
        for (const auto& endpoint : pair.endpoints)
            for (auto value : {endpoint.effect, endpoint.waitingTask, endpoint.partnerTask, endpoint.partnerUseMode})
                values.push_back(value);
        values.push_back(pair.usePartnerImmediately);
    }
    values.push_back(slot.useAgain);
    values.push_back(std::bit_cast<std::uint32_t>(slot.radius));
    return values;
}
void Compare(const sa::Scripted2dEffectsState& actual, const sa::Scripted2dEffectsState& expected) {
    for (std::size_t i = 0; i < actual.slots.size(); ++i)
        if (Values(actual.slots[i]) != Values(expected.slots[i]))
            throw std::runtime_error("slot mismatch " + std::to_string(i));
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t cases = 0;
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            sa::Scripted2dEffectsState state;
            for (auto& slot : state.slots) slot = ReadSlot(row);
            const auto allocate = [&] {
                const auto radius = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
                const auto expectedIndex = row.Read();
                auto expected = state;
                if (expectedIndex >= 0) expected.slots.at(static_cast<std::size_t>(expectedIndex)) = ReadSlot(row);
                if (sa::AddScripted2dEffect(state, radius) != expectedIndex)
                    throw std::runtime_error("allocation index mismatch");
                Compare(state, expected);
            };
            const auto release = [&] {
                const auto index = static_cast<std::uint16_t>(row.Read());
                auto expected = state;
                expected.slots.at(index) = ReadSlot(row);
                std::vector<std::int64_t> events;
                sa::ScriptedEffectReleaseServices services;
                services.getManager = [&] {
                    events.insert(events.end(), {1, state.slots[index].active});
                    return 0x12345678u;
                };
                services.removeEffect = [&](std::uint32_t manager, std::uint16_t handle) {
                    events.insert(events.end(), {2, handle, manager, state.slots[index].active});
                };
                sa::ReturnScripted2dEffect(state, index, services);
                if (events.size() != 6) throw std::runtime_error("release event count mismatch");
                for (auto event : events) row.Check(event);
                Compare(state, expected);
            };
            allocate();
            for (int query = 0; query < 69; ++query) {
                const auto resolved = row.Read();
                const auto handle = resolved < 0 ? std::nullopt
                    : std::optional<std::uint16_t>(static_cast<std::uint16_t>(resolved));
                row.Check(sa::FindScripted2dEffectIndex(handle));
                row.Check(sa::GetScriptedEffectPairIndex(handle));
            }
            release();
            allocate();
            allocate();
            release();
            sa::Scripted2dEffectsState initialized;
            for (auto& slot : initialized.slots) slot = ReadSlot(row);
            sa::InitializeScripted2dEffects(state);
            Compare(state, initialized);
            allocate();
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "scripted effects mismatch scenario " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 128) return 2;
    std::cout << "scripted effects comparison: 128 scenarios, 512 allocations, 256 releases, 17664 lookups, 0 mismatches\n";
}
