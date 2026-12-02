#include "FurnitureSubgroups.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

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
        if (actual != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
};
sa::FurnitureRecord ReadRecord(Row& row) {
    sa::FurnitureRecord record;
    record.model = static_cast<std::uint16_t>(row.Read());
    record.id = static_cast<std::int16_t>(row.Read());
    record.width = static_cast<std::uint8_t>(row.Read());
    record.depth = static_cast<std::uint8_t>(row.Read());
    record.minimumLevel = static_cast<std::uint8_t>(row.Read());
    record.maximumLevel = static_cast<std::uint8_t>(row.Read());
    for (auto& attribute : record.attributes) attribute = static_cast<std::uint8_t>(row.Read());
    record.flags = static_cast<std::uint8_t>(row.Read());
    return record;
}
void CheckRecord(Row& row, const sa::FurnitureRecord& record) {
    row.Check(record.model);
    row.Check(record.id);
    row.Check(record.width);
    row.Check(record.depth);
    row.Check(record.minimumLevel);
    row.Check(record.maximumLevel);
    for (auto attribute : record.attributes) row.Check(attribute);
    row.Check(record.flags);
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
            sa::FurniturePoolState pool;
            pool.used = static_cast<std::uint16_t>(row.Read());
            sa::FurnitureSubgroupState group;
            for (auto& attribute : group.attributes) attribute = static_cast<std::uint8_t>(row.Read());
            sa::FurnitureBounds bounds;
            bounds.minimumX = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
            bounds.minimumY = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
            bounds.maximumX = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
            bounds.maximumY = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
            const auto model = static_cast<std::uint16_t>(row.Read());
            const auto id = static_cast<std::int16_t>(row.Read());
            const auto minimum = static_cast<std::uint8_t>(row.Read());
            const auto maximum = static_cast<std::uint8_t>(row.Read());
            const auto flags = static_cast<std::uint8_t>(row.Read());
            const auto count = row.Read();
            if (count < 0 || count > 8) return 2;
            for (std::uint16_t i = 0; i < count; ++i) {
                pool.records[i] = ReadRecord(row);
                group.furniture.insert(group.furniture.begin(), i);
            }
            row.Check(sa::AddSubgroupFurniture(pool, group, model, id, minimum, maximum, flags, bounds));
            row.Check(pool.used);
            row.Check(group.furniture.size());
            row.Check(group.furniture.empty() ? -1 : group.furniture.front());
            row.Check(group.furniture.empty() ? -1 : group.furniture.back());
            for (auto handle : group.furniture) CheckRecord(row, pool.records[handle]);
            // The core's explicit ordering corresponds to the original doubly-linked list.
            for (std::size_t i = 0; i < group.furniture.size(); ++i) {
                row.Check(i == 0 ? -1 : group.furniture[i - 1]);
                row.Check(i + 1 == group.furniture.size() ? -1 : group.furniture[i + 1]);
            }
            for (int query = 0; query < 24; ++query) {
                const auto identifier = static_cast<std::int16_t>(row.Read());
                const auto level = static_cast<std::uint8_t>(row.Read());
                const auto sample = static_cast<std::uint32_t>(row.Read());
                int calls = 0;
                const auto random = [&] { ++calls; return sample; };
                const auto chosen = sa::GetSubgroupFurniture(pool, group, identifier, level, random);
                row.Check(chosen ? *chosen : -1);
                row.Check(calls);
                calls = 0;
                row.Check(sa::GetRandomSubgroupFurnitureId(pool, group, level, random));
                row.Check(calls);
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "furniture mismatch scenario " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 768) return 2;
    std::cout << "furniture subgroups comparison: 768 scenarios, 36864 selection calls, 0 mismatches\n";
}
