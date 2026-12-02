#include "Train.h"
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
void CheckState(Row& row, const sa::TrainNode& node) {
    row.Check(node.x);
    row.Check(node.y);
    row.Check(node.z);
    row.Check(node.distance);
    row.Check(node.lighting);
    row.Check(node.lightingFound);
}
void CheckGetters(Row& row, const sa::TrainNode& node) {
    row.Check(std::bit_cast<std::uint32_t>(sa::GetTrainNodeX(node)));
    row.Check(std::bit_cast<std::uint32_t>(sa::GetTrainNodeY(node)));
    row.Check(std::bit_cast<std::uint32_t>(sa::GetTrainNodeZ(node)));
    row.Check(std::bit_cast<std::uint32_t>(sa::GetTrainNodeDistance(node)));
    const auto position = sa::GetTrainNodePosition(node);
    row.Check(std::bit_cast<std::uint32_t>(position.x));
    row.Check(std::bit_cast<std::uint32_t>(position.y));
    row.Check(std::bit_cast<std::uint32_t>(position.z));
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::string line;
    std::size_t cases = 0;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto mode = row.Read();
            if (mode != (cases < 65536 ? 0 : 1)) return 2;
            sa::TrainNode node;
            node.x = static_cast<std::int16_t>(row.Read());
            node.y = static_cast<std::int16_t>(row.Read());
            node.z = static_cast<std::int16_t>(row.Read());
            node.distance = static_cast<std::uint16_t>(row.Read());
            node.lighting = static_cast<std::uint8_t>(row.Read());
            node.lightingFound = row.Read() != 0;
            float values[4]{};
            if (mode == 1) {
                for (auto& value : values)
                    value = std::bit_cast<float>(static_cast<std::uint32_t>(row.Read()));
            }
            sa::InitializeTrainNode(node);
            CheckState(row, node);
            CheckGetters(row, node);
            if (mode == 1) {
                sa::SetTrainNodeX(node, values[0]);
                CheckState(row, node);
                sa::SetTrainNodeY(node, values[1]);
                CheckState(row, node);
                sa::SetTrainNodeZ(node, values[2]);
                CheckState(row, node);
                sa::SetTrainNodeDistance(node, values[3]);
                CheckState(row, node);
                CheckGetters(row, node);
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "train node mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 69632) return 2;
    std::cout << "train node comparison: 65536 packed states, 4096 setter scenarios, 0 mismatches\n";
}
