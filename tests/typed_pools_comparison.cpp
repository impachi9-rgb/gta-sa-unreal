#include "TypedPools.h"
#include <array>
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
std::vector<std::uint8_t> ReadBytes(Row& row, std::size_t count) {
    std::vector<std::uint8_t> bytes(count);
    for (auto& value : bytes) value = static_cast<std::uint8_t>(row.Read());
    return bytes;
}
std::vector<std::int64_t> Header(const sa::IplPoolState& state) {
    return {state.objectStorage.value_or(0), state.flags.handle.value_or(0),
            state.capacity, state.cursor, state.ownsStorage};
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::string line;
    std::size_t rows = 0, allocations = 0;
    std::array<unsigned, 12> variants{};
    std::array<unsigned, 4> kinds{};
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto kind = row.Read();
            if (kind < 0 || kind > 3) return 2;
            ++kinds[static_cast<std::size_t>(kind)];
            if (kind == 0) {
                const auto variant = static_cast<std::size_t>(row.Read());
                ++variants.at(variant);
                const auto size = static_cast<std::size_t>(row.Read());
                auto cursor = static_cast<std::int32_t>(row.Read());
                auto flags = ReadBytes(row, size);
                const auto steps = row.Read();
                for (std::int64_t step = 0; step < steps; ++step) {
                    const auto release = row.Read();
                    if (release >= 0) flags.at(static_cast<std::size_t>(release)) |= 0x80;
                    const auto result = sa::AllocatePoolSlot(flags, cursor);
                    row.Check(result.value_or(-1));
                    row.Check(cursor);
                    for (auto value : flags) row.Check(value);
                    ++allocations;
                }
            } else if (kind == 1 || kind == 2) {
                const auto size = static_cast<std::size_t>(row.Read());
                const auto argument = static_cast<std::uint32_t>(row.Read());
                const auto flags = ReadBytes(row, size);
                const auto result = kind == 1 ? sa::GetOccupiedPoolSlot(flags, static_cast<std::int32_t>(argument))
                                             : sa::ResolvePedPoolReference(flags, argument);
                row.Check(result.value_or(-1));
            } else {
                const auto capacity = static_cast<std::int32_t>(row.Read());
                const bool objectsNull = row.Read() != 0, flagsNull = row.Read() != 0;
                sa::IplPoolState state;
                state.objectStorage = 11;
                state.flags.handle = 12;
                state.capacity = static_cast<std::int32_t>(row.Read());
                state.cursor = static_cast<std::int32_t>(row.Read());
                state.ownsStorage = row.Read() != 0;
                auto oldBytes = ReadBytes(row, 8);
                const auto originalOld = oldBytes;
                auto newBytes = ReadBytes(row, static_cast<std::size_t>(capacity) + 4);
                state.flags.entries = oldBytes;
                std::vector<std::int64_t> events;
                const auto event = [&](std::int64_t kindId, std::int32_t count) {
                    events.insert(events.end(), {kindId, count});
                    const auto fields = Header(state);
                    events.insert(events.end(), fields.begin(), fields.end());
                };
                sa::IplPoolAllocationServices services;
                services.allocateObjects = [&](std::int32_t count) -> std::optional<std::uint32_t> {
                    event(1, count);
                    return objectsNull ? std::nullopt : std::optional<std::uint32_t>(21);
                };
                services.allocateFlags = [&](std::int32_t count) {
                    event(2, count);
                    return flagsNull ? sa::PoolFlagStorage{}
                        : sa::PoolFlagStorage{22, newBytes};
                };
                sa::InitializeIplPool(state, capacity, services);
                for (auto value : Header(state)) row.Check(value);
                for (auto value : newBytes) row.Check(value);
                if (oldBytes != originalOld || state.flags.entries.size() != static_cast<std::size_t>(capacity))
                    throw std::runtime_error("flag-storage ownership/view mismatch");
                row.Check(static_cast<std::int64_t>(events.size()));
                for (auto value : events) row.Check(value);
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++rows;
        }
    } catch (const std::exception& error) {
        std::cerr << "typed pools mismatch row " << rows << ": " << error.what() << '\n';
        return 1;
    }
    for (auto count : variants) if (count != 256) return 2;
    if (rows != 69760 || allocations != 46848 || kinds != std::array<unsigned, 4>{3072, 1024, 65536, 128}) return 2;
    std::cout << "typed pools comparison: 15 functions, 46848 allocations, 1024 object lookups, "
                 "65536 reference lookups, 128 constructors, 0 mismatches\n";
}
