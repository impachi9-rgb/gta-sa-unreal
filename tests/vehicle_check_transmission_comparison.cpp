#include "VehicleCheckTransmission.h"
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
    void Check(std::int64_t actual) {
        const auto expected = Read();
        if (actual != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
    void CheckFloat(float value) { Check(std::bit_cast<std::uint32_t>(value)); }
};
sa::Transmission ReadTransmission(Row& row) {
    sa::Transmission t;
    for (auto& gear : t.gears) gear = {row.Float(), row.Float(), row.Float()};
    t.driveType = static_cast<char>(row.Read());
    t.engineType = static_cast<char>(row.Read());
    t.numberOfGears = static_cast<std::uint8_t>(row.Read());
    t.padding = static_cast<std::uint8_t>(row.Read());
    t.handlingFlags = static_cast<std::uint32_t>(row.Read());
    t.engineAcceleration = row.Float(); t.engineInertia = row.Float(); t.maxVelocity = row.Float();
    t.maxFlatVelocity = row.Float(); t.maxReverseVelocity = row.Float(); t.velocity = row.Float();
    return t;
}
void CheckTransmission(Row& row, const sa::Transmission& t) {
    for (const auto& gear : t.gears) {
        row.CheckFloat(gear.maxVelocity); row.CheckFloat(gear.changeUpVelocity); row.CheckFloat(gear.changeDownVelocity);
    }
    row.Check(static_cast<std::uint8_t>(t.driveType)); row.Check(static_cast<std::uint8_t>(t.engineType));
    row.Check(t.numberOfGears); row.Check(t.padding); row.Check(t.handlingFlags);
    row.CheckFloat(t.engineAcceleration); row.CheckFloat(t.engineInertia); row.CheckFloat(t.maxVelocity);
    row.CheckFloat(t.maxFlatVelocity); row.CheckFloat(t.maxReverseVelocity); row.CheckFloat(t.velocity);
}
void CheckTimers(Row& row, const sa::UpsideDownCarTimers& timers) {
    for (const auto& car : timers) { row.Check(car.handle); row.Check(car.elapsed); }
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t cases = 0;
    std::array<unsigned, 7> coverage{};
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto mode = static_cast<std::size_t>(row.Read());
            ++coverage.at(mode);
            if (mode < 4) {
                sa::UpsideDownCarTimers timers;
                for (auto& car : timers) {
                    car.handle = static_cast<std::int32_t>(row.Read()); car.elapsed = static_cast<std::uint32_t>(row.Read());
                }
                if (mode < 3) {
                    const auto handle = static_cast<std::int32_t>(row.Read());
                    if (mode == 0) sa::AddUpsideDownCar(timers, handle);
                    else if (mode == 1) sa::RemoveUpsideDownCar(timers, handle);
                    else row.Check(sa::HasCarBeenUpsideDown(timers, handle));
                    CheckTimers(row, timers);
                } else {
                    const auto step = row.Float();
                    std::array<std::uint8_t, 32> flags;
                    std::array<bool, 32> upside;
                    for (auto& value : flags) value = static_cast<std::uint8_t>(row.Read());
                    for (auto& value : upside) value = row.Read() != 0;
                    std::vector<std::int64_t> events;
                    const sa::ResolveUpsideDownCar resolve = [&](std::int32_t handle) -> std::optional<bool> {
                        events.insert(events.end(), {0, handle});
                        if (handle < 0) return std::nullopt;
                        const auto index = static_cast<std::uint32_t>(handle) >> 8;
                        if (index >= flags.size() || flags[index] != static_cast<std::uint8_t>(handle)) return std::nullopt;
                        events.insert(events.end(), {1, index});
                        return upside[index];
                    };
                    for (int update = 0; update < 3; ++update) {
                        events.clear();
                        sa::UpdateUpsideDownCarTimers(timers, step, resolve);
                        CheckTimers(row, timers);
                        row.Check(static_cast<std::int64_t>(events.size()));
                        for (auto value : events) row.Check(value);
                    }
                }
            } else {
                auto transmission = ReadTransmission(row);
                if (mode == 4) {
                    if (!transmission.InitGearRatios()) throw std::runtime_error("valid gear count rejected");
                } else if (mode == 5) {
                    const auto speed = row.Float();
                    auto gear = static_cast<std::uint8_t>(row.Read());
                    sa::CalculateSimpleCarGear(transmission, speed, gear);
                    row.Check(gear);
                } else if (mode == 6) {
                    const auto conversion = row.Float();
                    std::vector<std::int64_t> events;
                    sa::DisplayTransmissionGearRatios(transmission, conversion,
                        [&](std::int32_t index, float max, float up, float down) {
                            events.push_back(index);
                            for (auto value : {max, up, down}) {
                                const auto bits = std::bit_cast<std::uint64_t>(static_cast<double>(value));
                                events.push_back(static_cast<std::uint32_t>(bits));
                                events.push_back(static_cast<std::uint32_t>(bits >> 32));
                            }
                        });
                    row.Check(static_cast<std::int64_t>(events.size()));
                    for (auto value : events) row.Check(value);
                } else return 2;
                CheckTransmission(row, transmission);
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "vehicle check/transmission mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 5632 || coverage != std::array<unsigned, 7>{512, 512, 512, 512, 1024, 2048, 512}) return 2;
    std::cout << "vehicle check/transmission comparison: 7 functions, 5632 cases, 1536 timer updates, 0 mismatches\n";
}
