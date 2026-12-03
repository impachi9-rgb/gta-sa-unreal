#include "ShelterAttractor.h"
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
    void CheckFloat(float value) { Check(std::bit_cast<std::uint32_t>(value)); }
    void CheckVector(sa::Vector3 value) { CheckFloat(value.x); CheckFloat(value.y); CheckFloat(value.z); }
};
std::vector<std::uint32_t> ReadPeds(Row& row) {
    std::vector<std::uint32_t> result(static_cast<std::size_t>(row.Read()));
    for (auto& ped : result) ped = static_cast<std::uint32_t>(row.Read());
    return result;
}
std::int64_t Bits(float value) { return std::bit_cast<std::uint32_t>(value); }
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::string line;
    std::size_t cases = 0;
    std::array<unsigned, 4> coverage{};
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto mode = static_cast<std::size_t>(row.Read());
            ++coverage.at(mode);
            const auto seed = static_cast<std::uint32_t>(row.Read());
            sa::CrtRandom random(seed);
            sa::ShelterDisplacements pool;
            const auto count = row.Read();
            for (std::int64_t index = 0; index < count; ++index) pool.points.push_back(row.Vector());
            if (mode == 0) row.CheckFloat(sa::ShelterAttractHeading(random));
            else if (mode == 1) {
                const auto slot = static_cast<std::int32_t>(row.Read());
                row.CheckVector(sa::ShelterDisplacement(pool, slot, random));
                const auto state = random.State();
                sa::ShelterDisplacement(pool, slot, random);
                if (state != random.State()) throw std::runtime_error("cached displacement consumed RNG");
            } else if (mode == 2) {
                sa::ShelterAttractor shelter;
                shelter.hasEffect = row.Read() != 0;
                shelter.position = row.Vector();
                auto output = row.Vector();
                const auto slot = static_cast<std::int32_t>(row.Read());
                sa::ShelterAttractPosition(shelter, pool, slot, output, random);
                row.CheckVector(output);
            } else if (mode == 3) {
                sa::ShelterAttractor shelter;
                shelter.position = row.Vector();
                shelter.achieveQueueTime = row.Float();
                const auto leaving = static_cast<std::uint32_t>(row.Read());
                shelter.attracted = ReadPeds(row);
                shelter.arrived = ReadPeds(row);
                const auto originalAttracted = shelter.attracted;
                const auto pairs = row.Read();
                for (std::int64_t index = 0; index < pairs; ++index) {
                    sa::ShelterTaskPair pair;
                    pair.ped = static_cast<std::uint32_t>(row.Read());
                    pair.task = static_cast<std::uint32_t>(row.Read());
                    pair.slot = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(row.Read()));
                    pair.matchId = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(row.Read()));
                    pair.status = static_cast<std::uint32_t>(row.Read());
                    shelter.pairs.push_back(pair);
                }
                std::vector<std::int64_t> events;
                std::uint32_t allocation = 0;
                const auto caseId = cases - 33792;
                sa::ShelterDepartureServices services;
                services.allocateTask = [&]() -> std::optional<std::uint32_t> {
                    ++allocation;
                    const auto id = (caseId + allocation) % 4 == 0 ? 0u : allocation;
                    events.insert(events.end(), {0, id, random.State()});
                    return id ? std::optional<std::uint32_t>(id) : std::nullopt;
                };
                services.initializeTask = [&](std::uint32_t id, const sa::ShelterTaskRequest& request) {
                    events.insert(events.end(), {1, id, Bits(request.position.x), Bits(request.position.y),
                        Bits(request.position.z), Bits(request.heading), Bits(request.time), request.slot,
                        request.moveState, random.State()});
                };
                services.assignTask = [&](std::uint32_t ped, std::optional<std::uint32_t> task) {
                    events.insert(events.end(), {2, ped, task.value_or(0), random.State()});
                };
                row.Check(sa::ShelterBroadcastDeparture(shelter, pool, leaving, random, services));
                row.Check(static_cast<std::int64_t>(shelter.arrived.size()));
                for (auto ped : shelter.arrived) row.Check(ped);
                row.Check(static_cast<std::int64_t>(shelter.pairs.size()));
                for (const auto& pair : shelter.pairs) {
                    row.Check(pair.ped); row.Check(pair.task); row.Check(static_cast<std::uint32_t>(pair.slot));
                    row.Check(static_cast<std::uint32_t>(pair.matchId)); row.Check(pair.status);
                }
                row.Check(static_cast<std::int64_t>(events.size()));
                for (auto value : events) row.Check(value);
                if (shelter.attracted != originalAttracted) throw std::runtime_error("attracted list changed");
            } else return 2;
            row.Check(random.State());
            const auto draws = row.Read();
            sa::CrtRandom replay(seed);
            for (std::int64_t draw = 0; draw < draws; ++draw) replay.Next();
            if (replay.State() != random.State()) throw std::runtime_error("RNG draw count differs");
            row.Check(static_cast<std::int64_t>(pool.points.size()));
            for (auto point : pool.points) row.CheckVector(point);
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "shelter attractor mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 34304 || coverage != std::array<unsigned, 4>{32768, 512, 512, 512}) return 2;
    std::cout << "shelter attractor comparison: 4 functions, 34304 cases, 0 mismatches\n";
}
