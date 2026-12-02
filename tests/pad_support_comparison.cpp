#include "PadSupport.h"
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
    float Float() { return std::bit_cast<float>(static_cast<std::uint32_t>(Read())); }
};
void ReadKeyboard(Row& row, sa::KeyboardDeviceState& state) {
    for (auto& key : state.functionKeys) key = static_cast<std::uint16_t>(row.Read());
    for (auto& key : state.standardKeys) key = static_cast<std::uint16_t>(row.Read());
    for (std::size_t i = 0; i < state.specialKeys.size(); ++i) {
        if (i == 18) state.reservedWord = static_cast<std::uint16_t>(row.Read());
        state.specialKeys[i] = static_cast<std::uint16_t>(row.Read());
    }
}
void CheckKeyboard(Row& row, const sa::KeyboardDeviceState& state) {
    for (auto key : state.functionKeys) row.Check(key);
    for (auto key : state.standardKeys) row.Check(key);
    for (std::size_t i = 0; i < state.specialKeys.size(); ++i) {
        if (i == 18) row.Check(state.reservedWord);
        row.Check(state.specialKeys[i]);
    }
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
            const auto kind = row.Read();
            if (kind != (cases < 32 ? 0 : 1)) return 2;
            if (kind == 0) {
                std::array<sa::KeyboardDeviceState, 3> history;
                for (auto& state : history) ReadKeyboard(row, state);
                sa::ClearPadKeyboardHistory(history);
                for (const auto& state : history) CheckKeyboard(row, state);
            } else {
                sa::PadFeedbackState state;
                state.lastTouched = static_cast<std::uint32_t>(row.Read());
                state.shakeDuration = static_cast<std::int16_t>(row.Read());
                state.shakeFrequency = static_cast<std::uint8_t>(row.Read());
                auto negative = static_cast<std::int16_t>(row.Read());
                auto positive = static_cast<std::int16_t>(row.Read());
                sa::TrainPadShakeInputs inputs;
                inputs.rumbleEnabled = row.Read() != 0;
                inputs.cutsceneRunning = row.Read() != 0;
                inputs.cameraX = row.Float();
                inputs.cameraY = row.Float();
                const float x = row.Float(), y = row.Float();
                const auto firstType = static_cast<std::int32_t>(row.Read());
                const auto secondType = static_cast<std::int32_t>(row.Read());
                const bool mutate = row.Read() != 0;
                const float changedX = row.Float(), changedY = row.Float();
                const auto changedDuration = static_cast<std::int16_t>(row.Read());
                const auto now1 = static_cast<std::uint32_t>(row.Read());
                const auto now2 = static_cast<std::uint32_t>(row.Read());
                const auto current = static_cast<std::int16_t>(row.Read());
                const auto next = static_cast<std::int16_t>(row.Read());
                row.Read(); // StopShaking's original argument is not read.
                unsigned query = 0;
                std::vector<std::int64_t> events;
                const auto values = [&] {
                    return std::vector<std::int64_t>{state.lastTouched, state.shakeDuration,
                        state.shakeFrequency, negative, positive,
                        std::bit_cast<std::uint32_t>(inputs.cameraX), std::bit_cast<std::uint32_t>(inputs.cameraY)};
                };
                const auto check = [&] { for (auto value : values()) row.Check(value); };
                inputs.playerVehicleType = [&](std::int32_t player, bool remote) -> std::optional<std::int32_t> {
                    ++query;
                    events.insert(events.end(), {query, player, remote});
                    const auto fields = values();
                    events.insert(events.end(), fields.begin(), fields.end());
                    const auto type = query == 1 ? firstType : secondType;
                    if (mutate) {
                        inputs.cameraX = changedX;
                        inputs.cameraY = changedY;
                        state.shakeDuration = changedDuration;
                    }
                    return type == -1 ? std::nullopt : std::optional<std::int32_t>(type);
                };
                const auto shake = [&] {
                    query = 0;
                    sa::StartTrainPadShake(state, x, y, inputs);
                    check();
                };
                shake();
                sa::ProcessPadPCSpecificStuff(state);
                check();
                sa::StopPadShaking(state);
                check();
                for (auto axis : {current, next}) {
                    row.Check(sa::PadNegativeAxisReleased(axis, negative));
                    check();
                    row.Check(sa::PadPositiveAxisReleased(axis, positive));
                    check();
                }
                row.Check(sa::GetPadTouchedTimeDelta(state, now1));
                check();
                sa::SetPadTouched(state, now1);
                check();
                row.Check(sa::GetPadTouchedTimeDelta(state, now2));
                check();
                shake();
                row.Check(static_cast<std::int64_t>(events.size()));
                for (auto value : events) row.Check(value);
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "pad support mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 2080) return 2;
    std::cout << "pad support comparison: 32 keyboard histories, 2048 pad scenarios, 0 mismatches\n";
}
