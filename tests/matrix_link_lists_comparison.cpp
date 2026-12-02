#include "MatrixLinkLists.h"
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
    void Check(std::int64_t value) {
        const auto expected = Read();
        if (value != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(value));
    }
};
std::vector<std::int64_t> Snapshot(const sa::MatrixLinkLists& state,
    const std::vector<sa::MatrixListLinks>& nodes) {
    std::vector<std::int64_t> result{state.storage.resource.has_value()};
    for (const auto& links : state.sentinels) result.insert(result.end(), {links.previous, links.next});
    for (const auto& links : nodes) result.insert(result.end(), {links.previous, links.next});
    return result;
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t histories = 0, operations = 0, step = 0;
    std::array<unsigned, 10> coverage{};
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto capacity = static_cast<std::int32_t>(row.Read());
            if (capacity < 0 || capacity > 32) return 2;
            const bool nullAllocation = row.Read() != 0;
            sa::MatrixLinkLists state;
            std::vector<sa::MatrixListLinks> nodes(static_cast<std::size_t>(capacity));
            const auto readLinks = [&](sa::MatrixListLinks& links) {
                links.previous = static_cast<std::int32_t>(row.Read());
                links.next = static_cast<std::int32_t>(row.Read());
            };
            for (auto& links : state.sentinels) readLinks(links);
            for (auto& links : nodes) readLinks(links);
            std::vector<std::int64_t> events;
            const auto event = [&](std::int64_t kind, std::int64_t argument) {
                events.insert(events.end(), {kind, argument});
                const auto snapshot = Snapshot(state, nodes);
                events.insert(events.end(), snapshot.begin(), snapshot.end());
            };
            sa::MatrixListServices services;
            services.allocate = [&](std::int32_t count) {
                event(0, count);
                return sa::MatrixListStorage{nullAllocation ? std::nullopt : std::optional<std::uint32_t>(1), nodes};
            };
            services.construct = [&](std::int32_t element) { event(1, element); };
            services.destroy = [&](std::int32_t element) { event(2, element); };
            services.release = [&](std::uint32_t resource) { event(3, resource); };
            const auto steps = static_cast<std::size_t>(row.Read());
            for (step = 0; step < steps; ++step) {
                const auto operation = static_cast<std::size_t>(row.Read());
                const auto argument = static_cast<std::int32_t>(row.Read());
                ++coverage.at(operation);
                std::int32_t result = -1;
                events.clear();
                switch (operation) {
                case 0: sa::InitializeMatrixLists(state, capacity, services); break;
                case 1: result = sa::AddMatrixToList1(state).value_or(-1); break;
                case 2: result = sa::AddMatrixToList2(state).value_or(-1); break;
                case 3: sa::MoveMatrixToList1(state, argument); break;
                case 4: sa::MoveMatrixToList2(state, argument); break;
                case 5: sa::MoveMatrixToFreeList(state, argument); break;
                case 6: result = sa::CountMatrixList(state, 2); break;
                case 7: result = sa::CountMatrixList(state, 0); break;
                case 8: result = sa::CountMatrixList(state, 1); break;
                case 9: sa::ShutdownMatrixLists(state, services); break;
                default: return 2;
                }
                row.Check(result);
                for (std::int32_t list = 0; list < 3; ++list)
                    row.Check(operation == 9 ? -1 : sa::CountMatrixList(state, list));
                for (auto value : Snapshot(state, nodes)) row.Check(value);
                row.Check(static_cast<std::int64_t>(events.size()));
                for (auto value : events) row.Check(value);
                ++operations;
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++histories;
        }
    } catch (const std::exception& error) {
        std::cerr << "matrix link lists mismatch history " << histories << ", step " << step
                  << ": " << error.what() << '\n';
        return 1;
    }
    if (histories != 128 || operations != 19278) return 2;
    for (auto count : coverage) if (!count) return 2;
    std::cout << "matrix link lists comparison: 10 functions, 128 histories, 19278 operations, 0 mismatches\n";
}
