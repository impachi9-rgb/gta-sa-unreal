#include "VehicleAnimGroupData.h"
#include <array>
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
    float Float() { return std::bit_cast<float>(static_cast<std::uint32_t>(Read())); }
    sa::Vector3 Vector() { return {Float(), Float(), Float()}; }
    void Check(std::int64_t actual) {
        const auto expected = Read();
        if (actual != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
    void CheckVector(sa::Vector3 value) {
        Check(std::bit_cast<std::uint32_t>(value.x));
        Check(std::bit_cast<std::uint32_t>(value.y));
        Check(std::bit_cast<std::uint32_t>(value.z));
    }
};
sa::VehicleAnimationGroup ReadGroup(Row& row) {
    sa::VehicleAnimationGroup group;
    group.firstGroup = static_cast<std::uint8_t>(row.Read());
    group.secondGroup = static_cast<std::uint8_t>(row.Read());
    for (auto& value : group.padding) value = static_cast<std::uint8_t>(row.Read());
    group.animationFlags = static_cast<std::uint32_t>(row.Read());
    group.specialFlags = static_cast<std::uint32_t>(row.Read());
    for (auto& value : group.generalTiming) value = row.Float();
    for (auto& value : group.startTiming) value = row.Float();
    for (auto& value : group.endTiming) value = row.Float();
    for (auto& value : group.doorOffsets) value = row.Vector();
    return group;
}
void CheckGroup(Row& row, const sa::VehicleAnimationGroup& group) {
    row.Check(group.firstGroup);
    row.Check(group.secondGroup);
    for (auto value : group.padding) row.Check(value);
    row.Check(group.animationFlags);
    row.Check(group.specialFlags);
    for (auto value : group.generalTiming) row.Check(std::bit_cast<std::uint32_t>(value));
    for (auto value : group.startTiming) row.Check(std::bit_cast<std::uint32_t>(value));
    for (auto value : group.endTiming) row.Check(std::bit_cast<std::uint32_t>(value));
    for (auto value : group.doorOffsets) row.CheckVector(value);
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t cases = 0;
    std::array<unsigned, 8> coverage{};
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto mode = static_cast<std::size_t>(row.Read());
            const auto index = static_cast<std::int32_t>(row.Read());
            ++coverage.at(mode);
            std::array<sa::VehicleAnimationGroup, 8> groups{};
            auto& group = groups.at(static_cast<std::size_t>(index));
            group = ReadGroup(row);
            std::vector<std::int64_t> events;
            switch (mode) {
            case 0: sa::ConstructVehicleAnimationGroup(group); break;
            case 1: {
                const bool same = row.Read() != 0;
                const auto source = ReadGroup(row);
                sa::CopyVehicleAnimationGroup(group, same ? group : source);
                break;
            }
            case 2: {
                const auto first = static_cast<std::uint32_t>(row.Read());
                const auto second = static_cast<std::uint32_t>(row.Read());
                const auto flags = static_cast<std::uint32_t>(row.Read());
                const auto special = static_cast<std::uint32_t>(row.Read());
                std::array<float, 5> general;
                std::array<float, 4> start, end;
                for (auto& value : general) value = row.Float();
                for (auto& value : start) value = row.Float();
                for (auto& value : end) value = row.Float();
                sa::InitializeVehicleAnimationGroup(group, first, second, flags, special, general, start, end);
                break;
            }
            case 3: {
                const auto anim = static_cast<std::int32_t>(row.Read());
                row.Check(sa::VehicleDataGroupForAnim(groups, index, anim));
                break;
            }
            case 4: row.Check(sa::VehicleDataUsesTruckAnims(groups, index)); break;
            case 5: row.Check(sa::VehicleDataUsesKartAnims(groups, index)); break;
            case 6: {
                const auto timing = static_cast<std::int32_t>(row.Read());
                const auto result = sa::VehicleDataInOutTiming(groups, index, timing);
                row.Check(std::bit_cast<std::uint32_t>(result.start));
                row.Check(std::bit_cast<std::uint32_t>(result.end));
                break;
            }
            case 7: {
                const auto kind = static_cast<std::int32_t>(row.Read());
                const auto frameCount = row.Read();
                const auto stride = row.Read();
                if (stride != 20 && stride != 32) return 2;
                const auto translation = row.Vector();
                const sa::VehicleAnimationTranslation lookup = [&](std::int32_t animationGroup, std::int32_t anim) {
                    events.insert(events.end(), {animationGroup, anim, -2});
                    return frameCount > 0 ? std::optional<sa::Vector3>(translation) : std::nullopt;
                };
                row.CheckVector(sa::VehicleDataDoorOffset(groups, index, kind, lookup));
                row.CheckVector(sa::VehicleDataDoorOffset(groups, index, kind, lookup));
                break;
            }
            default: return 2;
            }
            row.Check(static_cast<std::int64_t>(events.size()));
            for (auto value : events) row.Check(value);
            CheckGroup(row, group);
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "vehicle animation group data mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 6656 || coverage != std::array<unsigned, 8>{512, 512, 512, 1024, 1024, 1024, 1024, 1024}) return 2;
    std::cout << "vehicle animation group data comparison: 8 functions + door-cache helper, 6656 cases, 0 mismatches\n";
}
