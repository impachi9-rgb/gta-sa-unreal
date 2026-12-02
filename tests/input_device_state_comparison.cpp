#include "InputDeviceState.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
constexpr std::int16_t sa::ControllerState::* controllerFields[] = {
    &sa::ControllerState::leftStickX, &sa::ControllerState::leftStickY,
    &sa::ControllerState::rightStickX, &sa::ControllerState::rightStickY,
    &sa::ControllerState::leftShoulder1, &sa::ControllerState::leftShoulder2,
    &sa::ControllerState::rightShoulder1, &sa::ControllerState::rightShoulder2,
    &sa::ControllerState::dPadUp, &sa::ControllerState::dPadDown,
    &sa::ControllerState::dPadLeft, &sa::ControllerState::dPadRight,
    &sa::ControllerState::start, &sa::ControllerState::select,
    &sa::ControllerState::buttonSquare, &sa::ControllerState::buttonTriangle,
    &sa::ControllerState::buttonCross, &sa::ControllerState::buttonCircle,
    &sa::ControllerState::shockButtonL, &sa::ControllerState::shockButtonR,
    &sa::ControllerState::chatIndicated, &sa::ControllerState::pedWalk,
    &sa::ControllerState::vehicleMouseLook, &sa::ControllerState::radioTrackSkip
};
void AppendMouse(std::vector<std::int64_t>& output, const sa::MouseDeviceState& state) {
    for (auto button : state.buttons) output.push_back(button);
    for (float axis : {state.wheel, state.x, state.y})
        output.push_back(std::bit_cast<std::uint32_t>(axis));
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::string line;
    std::size_t cases = 0;
    while (std::getline(fixture, line)) {
        std::istringstream row(line);
        int kind;
        if (!(row >> kind) || kind < 0 || kind > 2) return 2;
        std::vector<std::int64_t> actual;
        std::int64_t value;
        auto read = [&]() { row >> value; return value; };
        if (kind == 0) {
            sa::ControllerState state;
            for (auto member : controllerFields) state.*member = static_cast<std::int16_t>(read());
            actual.push_back(sa::ControllerHasInput(state));
            sa::ClearControllerState(state);
            for (auto member : controllerFields) actual.push_back(state.*member);
        } else if (kind == 1) {
            sa::KeyboardDeviceState state;
            for (auto& key : state.functionKeys) key = static_cast<std::uint16_t>(read());
            for (auto& key : state.standardKeys) key = static_cast<std::uint16_t>(read());
            for (std::size_t i = 0; i < state.specialKeys.size(); ++i) {
                if (i == 18) state.reservedWord = static_cast<std::uint16_t>(read());
                state.specialKeys[i] = static_cast<std::uint16_t>(read());
            }
            actual.push_back(0);
            sa::ClearKeyboardState(state);
            for (auto key : state.functionKeys) actual.push_back(key);
            for (auto key : state.standardKeys) actual.push_back(key);
            for (std::size_t i = 0; i < state.specialKeys.size(); ++i) {
                if (i == 18) actual.push_back(state.reservedWord);
                actual.push_back(state.specialKeys[i]);
            }
        } else {
            sa::MouseDeviceState state;
            for (auto& button : state.buttons) button = static_cast<std::uint8_t>(read());
            state.wheel = std::bit_cast<float>(static_cast<std::uint32_t>(read()));
            state.x = std::bit_cast<float>(static_cast<std::uint32_t>(read()));
            state.y = std::bit_cast<float>(static_cast<std::uint32_t>(read()));
            actual.push_back(sa::MouseHasInput(state));
            sa::ClearMouseButtons(state);
            AppendMouse(actual, state);
            actual.push_back(sa::MouseHasInput(state));
            sa::InitializeMouseState(state);
            AppendMouse(actual, state);
        }
        for (auto result : actual) {
            std::int64_t expected;
            if (!(row >> expected) || expected != result) {
                std::cerr << "input device mismatch case " << cases << " kind " << kind
                          << " expected " << expected << " got " << result << '\n';
                return 1;
            }
        }
        if (row >> value) return 2;
        ++cases;
    }
    if (cases != 1719) return 2;
    std::cout << "input device comparison: " << cases << " cases, 0 mismatches\n";
}
