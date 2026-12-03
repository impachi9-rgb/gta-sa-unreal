#include "MatrixPrimitives.h"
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
    std::uint32_t Read() {
        std::uint32_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    void Check(std::uint32_t value) {
        const auto expected = Read();
        if (value != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(value));
    }
};
// Explicit serialization keeps executable offsets out of the portable state.
sa::MatrixPayload ReadPayload(Row& row) {
    sa::MatrixPayload payload;
    std::size_t index = 0;
    for (auto* vector : {&payload.value.right, &payload.value.forward,
                        &payload.value.up, &payload.value.position}) {
        vector->x = std::bit_cast<float>(row.Read());
        vector->y = std::bit_cast<float>(row.Read());
        vector->z = std::bit_cast<float>(row.Read());
        payload.metadata[index++] = row.Read();
    }
    return payload;
}
void CheckPayload(Row& row, const sa::MatrixPayload& payload) {
    std::size_t index = 0;
    for (const auto* vector : {&payload.value.right, &payload.value.forward,
                              &payload.value.up, &payload.value.position}) {
        row.Check(std::bit_cast<std::uint32_t>(vector->x));
        row.Check(std::bit_cast<std::uint32_t>(vector->y));
        row.Check(std::bit_cast<std::uint32_t>(vector->z));
        row.Check(payload.metadata[index++]);
    }
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::array<unsigned, 10> coverage{};
    std::size_t cases = 0;
    std::uint32_t operation = 0;
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            operation = row.Read();
            const bool alias = row.Read() != 0;
            const bool present = row.Read() != 0;
            const auto owner = row.Read();
            const float x = std::bit_cast<float>(row.Read());
            const float y = std::bit_cast<float>(row.Read());
            const float z = std::bit_cast<float>(row.Read());
            sa::AttachedMatrix matrix{ReadPayload(row), present ? std::optional<std::uint32_t>(17) : std::nullopt, owner};
            auto source = ReadPayload(row);
            auto& other = alias ? matrix.payload : source;
            std::vector<std::uint32_t> events;
            ++coverage.at(operation);
            switch (operation) {
            case 0: sa::DetachMatrix(matrix, [&](std::uint32_t handle) {
                events.insert(events.end(), {handle, matrix.attachment.has_value(), matrix.owner});
            }); break;
            case 1: sa::UpdateMatrix(matrix.payload, other); break;
            case 2: sa::UpdateRwMatrix(matrix.payload, other); break;
            case 3: sa::CopyOnlyMatrix(matrix.payload, other); break;
            case 4: sa::SetMatrixUnity(matrix.payload); break;
            case 5: sa::ResetMatrixOrientation(matrix.payload); break;
            case 6: sa::SetMatrixScale(matrix.payload, x); break;
            case 7: sa::SetMatrixScale(matrix.payload, x, y, z); break;
            case 8: sa::SetMatrixTranslateOnly(matrix.payload, x, y, z); break;
            case 9: sa::SetMatrixRotateYOnly(matrix.payload, x); break;
            default: return 2;
            }
            CheckPayload(row, matrix.payload);
            CheckPayload(row, source);
            row.Check(matrix.attachment.has_value());
            row.Check(matrix.owner);
            row.Check(static_cast<std::uint32_t>(events.size()));
            for (const auto event : events) row.Check(event);
            std::string extra;
            if (row.input >> extra) throw std::runtime_error("trailing fixture data");
            ++cases;
        }
        for (const auto count : coverage) if (count != 512) throw std::runtime_error("incomplete coverage");
    } catch (const std::exception& error) {
        std::cerr << "case " << cases << ", operation " << operation << ": " << error.what() << '\n';
        return 1;
    }
    std::cout << "matrix primitives: " << cases << " cases, 10 functions, 0 mismatches\n";
}
