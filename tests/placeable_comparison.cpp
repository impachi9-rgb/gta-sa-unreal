#include "Placeable.h"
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
        if (actual != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
};
std::optional<std::int32_t> Optional(std::int64_t value) {
    return value < 0 ? std::nullopt : std::optional<std::int32_t>(static_cast<std::int32_t>(value));
}
float Float(Row& row) { return std::bit_cast<float>(static_cast<std::uint32_t>(row.Read())); }
std::vector<std::int64_t> Payload(const sa::PlaceableMatrix& matrix) {
    std::vector<std::int64_t> result;
    std::size_t index = 0;
    for (const auto* vector : {&matrix.value.right, &matrix.value.forward, &matrix.value.up, &matrix.value.position}) {
        result.insert(result.end(), {std::bit_cast<std::uint32_t>(vector->x),
            std::bit_cast<std::uint32_t>(vector->y), std::bit_cast<std::uint32_t>(vector->z), matrix.metadata[index++]});
    }
    return result;
}
void ReadPayload(Row& row, sa::PlaceableMatrix& matrix) {
    std::size_t index = 0;
    for (auto* vector : {&matrix.value.right, &matrix.value.forward, &matrix.value.up, &matrix.value.position}) {
        vector->x = Float(row);
        vector->y = Float(row);
        vector->z = Float(row);
        matrix.metadata[index++] = static_cast<std::uint32_t>(row.Read());
    }
}
void ReadState(Row& row, sa::PlaceableContext& context, std::vector<sa::MatrixListLinks>& links,
    std::vector<sa::PlaceableMatrix>& resources) {
    if (row.Read()) context.lists.storage = {1, links};
    for (auto& sentinel : context.lists.sentinels) {
        sentinel.previous = static_cast<std::int32_t>(row.Read());
        sentinel.next = static_cast<std::int32_t>(row.Read());
    }
    for (auto& state : context.placeables) {
        state.position = {Float(row), Float(row), Float(row)};
        state.heading = Float(row);
        state.matrix = Optional(row.Read());
    }
    for (std::size_t index = 0; index < context.matrices.size(); ++index) {
        auto& matrix = context.matrices[index];
        ReadPayload(row, matrix);
        const auto resource = static_cast<std::uint32_t>(row.Read());
        matrix.attachment = resource ? std::optional<std::uint32_t>(resource) : std::nullopt;
        matrix.attachmentOwner = static_cast<std::uint32_t>(row.Read());
        matrix.placeable = Optional(row.Read());
        links[index].previous = static_cast<std::int32_t>(row.Read());
        links[index].next = static_cast<std::int32_t>(row.Read());
        ReadPayload(row, resources[index]);
    }
}
void CheckState(Row& row, const sa::PlaceableContext& context, const std::vector<sa::MatrixListLinks>& links,
    const std::vector<sa::PlaceableMatrix>& resources) {
    row.Check(context.lists.storage.resource.has_value());
    for (const auto& sentinel : context.lists.sentinels) {
        row.Check(sentinel.previous);
        row.Check(sentinel.next);
    }
    for (const auto& state : context.placeables) {
        row.Check(std::bit_cast<std::uint32_t>(state.position.x));
        row.Check(std::bit_cast<std::uint32_t>(state.position.y));
        row.Check(std::bit_cast<std::uint32_t>(state.position.z));
        row.Check(std::bit_cast<std::uint32_t>(state.heading));
        row.Check(state.matrix.value_or(-1));
    }
    for (std::size_t index = 0; index < context.matrices.size(); ++index) {
        const auto& matrix = context.matrices[index];
        for (const auto value : Payload(matrix)) row.Check(value);
        row.Check(matrix.attachment.value_or(0));
        row.Check(matrix.attachmentOwner);
        row.Check(matrix.placeable.value_or(-1));
        row.Check(links[index].previous);
        row.Check(links[index].next);
        for (const auto value : Payload(resources[index])) row.Check(value);
    }
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t histories = 0, calls = 0, step = 0;
    std::uint32_t operation = 0;
    std::array<unsigned, 13> coverage{};
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto capacity = static_cast<std::size_t>(row.Read());
            if (capacity < 1 || capacity > 900) return 2;
            sa::MatrixLinkLists lists;
            std::vector<sa::MatrixListLinks> links(capacity);
            std::vector<sa::PlaceableMatrix> matrices(capacity), resources(capacity);
            std::array<sa::PlaceableState, 8> states;
            sa::PlaceableContext context{lists, matrices, states};
            ReadState(row, context, links, resources);
            std::vector<std::int64_t> events;
            sa::MatrixListServices services;
            services.allocate = [&](std::int32_t count) {
                if (count != static_cast<std::int32_t>(capacity)) throw std::runtime_error("allocation count mismatch");
                events.insert(events.end(), {0, count});
                return sa::MatrixListStorage{1, links};
            };
            services.construct = [&](std::int32_t handle) {
                events.insert(events.end(), {1, handle});
                auto& matrix = matrices.at(static_cast<std::size_t>(handle - 6));
                matrix.attachment.reset();
                matrix.attachmentOwner = 0;
            };
            services.destroy = [&](std::int32_t handle) {
                events.insert(events.end(), {2, handle});
                const auto& matrix = matrices.at(static_cast<std::size_t>(handle - 6));
                if (matrix.attachment && matrix.attachmentOwner) events.insert(events.end(), {5, *matrix.attachment});
            };
            services.release = [&](std::uint32_t resource) { events.insert(events.end(), {3, resource}); };
            const auto update = [&](std::uint32_t resource, const sa::Matrix& value,
                                     const std::array<std::uint32_t, 4>& metadata) {
                sa::PlaceableMatrix copied;
                copied.value = value;
                copied.metadata = metadata;
                events.insert(events.end(), {4, resource});
                const auto payload = Payload(copied);
                events.insert(events.end(), payload.begin(), payload.end());
                auto& destination = resources.at(resource - 1);
                destination.value = value;
                destination.metadata[0] &= 0xfffdfffcu;
            };
            const auto steps = static_cast<std::size_t>(row.Read());
            for (step = 0; step < steps; ++step) {
                operation = static_cast<std::uint32_t>(row.Read());
                const auto who = static_cast<std::int32_t>(row.Read());
                const auto alias = static_cast<std::int32_t>(row.Read());
                std::array<float, 6> parameters;
                for (auto& parameter : parameters) parameter = Float(row);
                sa::PlaceableMatrix source;
                ReadPayload(row, source);
                events.clear();
                std::int64_t result = 0;
                ++coverage.at(operation);
                switch (operation) {
                case 0: sa::InitPlaceableMatrixArray(context, services); break;
                case 1: sa::ShutdownPlaceableMatrixArray(context, services); break;
                case 2: sa::FreeStaticPlaceableMatrix(context, who); break;
                case 3: sa::RemovePlaceableMatrix(context, who); break;
                case 4: sa::AllocateStaticPlaceableMatrix(context, who); break;
                case 5: sa::AllocatePlaceableMatrix(context, who); break;
                case 6: {
                    auto& matrix = sa::GetPlaceableMatrix(context, who);
                    result = states.at(who).matrix.value();
                    if (&matrix != &matrices.at(static_cast<std::size_t>(result - 6)).value)
                        throw std::runtime_error("GetMatrix returned a different matrix");
                    break;
                }
                case 7: result = std::bit_cast<std::uint32_t>(sa::PlaceableRoll(context, who)); break;
                case 8: sa::SetPlaceablePosition(context, who, parameters[0], parameters[1], parameters[2]); break;
                case 9:
                    if (alias == -2) sa::SetPlaceablePosition(context, who, sa::PlaceablePosition(context, who));
                    else sa::SetPlaceablePosition(context, who, sa::Vector3{parameters[0], parameters[1], parameters[2]});
                    break;
                case 10: result = sa::PlaceableWithinArea(context, who,
                    parameters[0], parameters[1], parameters[2], parameters[3]); break;
                case 11: result = sa::PlaceableWithinArea(context, who,
                    parameters[0], parameters[1], parameters[2], parameters[3], parameters[4], parameters[5]); break;
                case 12: sa::SetPlaceableMatrix(context, who,
                    alias < 0 ? source : matrices.at(static_cast<std::size_t>(alias - 6)), update); break;
                default: return 2;
                }
                row.Check(result);
                CheckState(row, context, links, resources);
                row.Check(static_cast<std::int64_t>(events.size()));
                for (const auto event : events) row.Check(event);
                ++calls;
            }
            std::string extra;
            if (row.input >> extra) throw std::runtime_error("trailing fixture data");
            ++histories;
        }
        if (histories != 49 || calls != 6260) throw std::runtime_error("incomplete fixture");
        for (const auto count : coverage) if (!count) throw std::runtime_error("missing function coverage");
    } catch (const std::exception& error) {
        std::cerr << "history " << histories << ", step " << step << ", operation " << operation << ": " << error.what() << '\n';
        return 1;
    }
    std::cout << "placeable: 13 functions, " << histories << " histories, " << calls << " operations, 0 mismatches\n";
}
