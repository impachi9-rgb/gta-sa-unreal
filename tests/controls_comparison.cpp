#include "ControllerConfig.h"
#include "PlayerControl.h"

#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// The player's controls against gta_sa.exe 1.0 US: with a fixture from
// tools/prepare_controls_oracle.py every line is replayed and compared exactly. Without one only
// the checks below run (the default layout as docs/notes/controls.ru.md lists it).
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (++failures <= 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
    }
}

using Table = std::vector<std::int32_t>;

Table TableOf(const sa::ControllerConfig& config) {
    Table out;
    for (const auto& action : config.actions) {
        for (const auto& key : action) {
            out.push_back(key.keyCode);
            out.push_back(key.order);
        }
    }
    return out;
}

void SetTable(sa::ControllerConfig& config, const Table& values) {
    std::size_t at = 0;
    for (auto& action : config.actions) {
        for (auto& key : action) {
            key.keyCode = values[at++];
            key.order = values[at++];
        }
    }
}

Table ReadInts(std::istringstream& in, std::size_t count) {
    Table out(count);
    for (auto& value : out) {
        in >> value;
    }
    return out;
}

sa::ControllerState StateOf(const Table& v) {
    const auto at = [&](std::size_t i) { return static_cast<std::int16_t>(v[i]); };
    sa::ControllerState s;
    s.leftStickX = at(0); s.leftStickY = at(1); s.rightStickX = at(2); s.rightStickY = at(3);
    s.leftShoulder1 = at(4); s.leftShoulder2 = at(5); s.rightShoulder1 = at(6); s.rightShoulder2 = at(7);
    s.dPadUp = at(8); s.dPadDown = at(9); s.dPadLeft = at(10); s.dPadRight = at(11);
    s.start = at(12); s.select = at(13);
    s.buttonSquare = at(14); s.buttonTriangle = at(15); s.buttonCross = at(16); s.buttonCircle = at(17);
    s.shockButtonL = at(18); s.shockButtonR = at(19);
    s.chatIndicated = at(20); s.pedWalk = at(21); s.vehicleMouseLook = at(22); s.radioTrackSkip = at(23);
    return s;
}

Table IntsOf(const sa::ControllerState& s) {
    return {s.leftStickX, s.leftStickY, s.rightStickX, s.rightStickY, s.leftShoulder1, s.leftShoulder2,
            s.rightShoulder1, s.rightShoulder2, s.dPadUp, s.dPadDown, s.dPadLeft, s.dPadRight, s.start, s.select,
            s.buttonSquare, s.buttonTriangle, s.buttonCross, s.buttonCircle, s.shockButtonL, s.shockButtonR,
            s.chatIndicated, s.pedWalk, s.vehicleMouseLook, s.radioTrackSkip};
}

sa::ControllerPadContext ReadContext(std::istringstream& in) {
    const Table v = ReadInts(in, 6);
    sa::ControllerPadContext context;
    context.padNumber = v[0] != 0;
    context.menuActive = v[1] != 0;
    context.playerDriving = v[2] != 0;
    context.disablePlayerControls = static_cast<std::int16_t>(v[3]);
    context.cameraMode = static_cast<std::int16_t>(v[4]);
    context.controlMethod = static_cast<std::uint8_t>(v[5]);
    return context;
}

// The bindings of the keyboard / mouse lines: three key codes per action.
void ReadBindings(std::istringstream& in, sa::ControllerConfig& config) {
    for (auto& action : config.actions) {
        for (std::size_t type = 0; type < 3; ++type) {
            in >> action[type].keyCode;
        }
    }
}

void ReadCheckers(std::istringstream& in, sa::ControllerConfig& config) {
    const Table v = ReadInts(in, 16);
    for (std::size_t i = 0; i < 4; ++i) {
        config.stickLeftXBothDown[i] = v[i] != 0;
        config.stickLeftYBothDown[i] = v[4 + i] != 0;
        config.stickRightXBothDown[i] = v[8 + i] != 0;
        config.stickRightYBothDown[i] = v[12 + i] != 0;
    }
}

Table CheckersOf(const sa::ControllerConfig& config) {
    Table out;
    for (const auto* flags : {&config.stickLeftXBothDown, &config.stickLeftYBothDown, &config.stickRightXBothDown,
                              &config.stickRightYBothDown}) {
        for (const bool flag : *flags) {
            out.push_back(flag ? 1 : 0);
        }
    }
    return out;
}

sa::MouseButtons MouseOf(const Table& v) {
    // CMouseControllerState's field order.
    return {v[0] != 0, v[1] != 0, v[2] != 0, v[3] != 0, v[4] != 0, v[5] != 0, v[6] != 0};
}

void BuiltIn() {
    using namespace sa::controller_action;
    sa::ControllerConfig config;
    config.InitDefaultControlConfiguration(0);
    config.InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
    Check(config.actions[PedCycleWeaponLeft][0].keyCode == 'Q' && config.actions[PedCycleWeaponRight][0].keyCode == 'E',
          "Q and E cycle the weapon");
    Check(config.actions[VehicleEnterExit][1].keyCode == 'F' && config.actions[VehicleEnterExit][0].keyCode == sa::rs_key::Enter,
          "F and Enter enter a vehicle");
    sa::KeyboardKeys keys;
    keys.Set('Q', true);
    keys.Set('F', true);
    sa::ControllerState onFoot, driving;
    sa::ControllerPadContext context;
    config.AffectPadFromKeyBoard(keys, context, onFoot);
    Check(onFoot.leftShoulder2 == 255 && onFoot.buttonTriangle == 255, "on foot: Q is L2, F is triangle");
    context.playerDriving = true;
    config.AffectPadFromKeyBoard(keys, context, driving);
    Check(driving.leftShoulder2 == 255 && driving.buttonTriangle == 255 && driving.rightShoulder2 == 0,
          "driving: Q looks left, F is triangle");
}

// The wheel's notches through the action table, CPad::Update and
// CycleWeaponLeft/RightJustDown, one call per step (bugs 227, 252). Returns the left and right edges.
struct WheelEdges {
    int left{}, right{};
};

WheelEdges RunWheel(const std::vector<std::int32_t>& notchesPerStep, bool port, int extraSteps = 16) {
    sa::ControllerConfig config;
    config.InitDefaultControlConfiguration(0);
    config.InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
    sa::ControllerPadContext context;
    sa::PadInput pad;
    sa::MouseWheelNotches wheel;
    WheelEdges edges;
    const std::size_t steps = notchesPerStep.size() + static_cast<std::size_t>(extraSteps);
    for (std::size_t i = 0; i < steps; ++i) {
        const std::int32_t notches = i < notchesPerStep.size() ? notchesPerStep[i] : 0;
        sa::MouseButtons mouse;
        wheel.AddNotches(notches);
        const std::int32_t stepNotches = wheel.Step(mouse);
        sa::ControllerState state;
        config.AffectPadFromMouse(mouse, context, state);
        pad.Update(sa::PadStateFromDevices({}, {}, state));
        const bool left = pad.CycleWeaponLeftJustDown(), right = pad.CycleWeaponRightJustDown();
        edges.left += left ? 1 : 0;
        edges.right += right ? 1 : 0;
        if (port) {
            // The host's PedWeaponSwitch: the rest of the step's notches (up cycles left).
            const std::int32_t count = stepNotches < 0 ? -stepNotches : stepNotches;
            if (stepNotches > 0) { edges.left += sa::WheelExtraCycles(count, left); }
            if (stepNotches < 0) { edges.right += sa::WheelExtraCycles(count, right); }
        }
    }
    return edges;
}

void WheelSwitches() {
    // The exe's own rule at the step's rate: a notch in each of two consecutive frames is one held
    // button, one edge; several notches in a frame are one too.
    Check(RunWheel({1, 1, 1, 1}, false).left == 1, "exe: notches in consecutive steps are one edge");
    Check(RunWheel({1, 0, 1, 0, 1}, false).left == 3, "exe: notches a step apart are an edge each");
    Check(RunWheel({3}, false).left == 1, "exe: three notches in one step are one edge");
    {
        sa::MouseButtons mouse;
        sa::MouseWheelNotches wheel;
        wheel.AddNotches(2);
        wheel.AddNotches(-3);
        Check(wheel.Step(mouse) == -1 && mouse.wheelDown && !mouse.wheelUp, "the sign of lZ picks the button");
        Check(wheel.Step(mouse) == 0 && !mouse.wheelDown && !mouse.wheelUp, "a step without notches: no button");
    }
    // The port (bug 252): every notch is a switch in the step it came in, as the uncapped exe.
    Check(RunWheel({1, 1, 1, 1}, true, 0).left == 4, "a notch in each of four steps: four switches");
    Check(RunWheel({3}, true, 0).left == 3, "three notches in one step: three switches at once");
    Check(RunWheel({-2, 0, -1}, true, 0).right == 3 && RunWheel({-2, 0, -1}, true, 0).left == 0, "down cycles right");
    Check(RunWheel({1, 0, 1, 0, 1}, true).left == 3, "spaced notches stay one each");
    Check(RunWheel({40}, true, 0).left == 40, "a fast spin is not capped or queued");
    Check(RunWheel({40}, true, 200).left == 40, "nothing switches after the wheel stops");
    {
        const WheelEdges edges = RunWheel({5, -1}, true, 0);
        Check(edges.left == 5 && edges.right == 1, "reversing: each notch its own way");
    }
    sa::MouseWheelNotches wheel;
    wheel.AddNotches(2);
    wheel.Clear();
    sa::MouseButtons mouse;
    Check(wheel.Step(mouse) == 0 && !mouse.wheelUp && !mouse.wheelDown, "clear drops the notches");
}

void Replay(const std::string& path) {
    std::ifstream file(path);
    Check(file.good(), "fixture opens: " + path);
    std::string line;
    std::size_t number = 0, compared = 0;
    while (std::getline(file, line)) {
        ++number;
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        const std::string where = "line " + std::to_string(number) + " (" + kind + ")";
        if (kind == "keys") {
            std::set<std::int32_t> valid;
            for (std::int32_t code; in >> code;) {
                valid.insert(code);
            }
            for (std::int32_t code = -4; code < 2100; ++code) {
                sa::KeyboardKeys keys;
                const bool known = keys.Set(code, true);
                Check(known == (valid.count(code) != 0), where + ": key " + std::to_string(code));
                for (std::int32_t other = -4; known && other < 1100; ++other) {
                    if (sa::GetIsKeyboardKeyDown(keys, other) != (other == code)) {
                        Check(false, where + ": key " + std::to_string(code) + " reads " + std::to_string(other));
                    }
                }
            }
        } else if (kind == "mouse") {
            for (std::int32_t button, field, up; in >> button >> field >> up;) {
                for (std::int32_t set = 0; set < 7; ++set) {
                    Table buttons(7, 0);
                    buttons[static_cast<std::size_t>(set)] = 1;
                    const sa::MouseButtons mouse = MouseOf(buttons);
                    Check(sa::GetIsMouseButtonDown(mouse, button) == (set == field), where + ": button down");
                    Check(sa::GetIsMouseButtonUp(mouse, button) == (up != 0 && set != field), where + ": button up");
                }
            }
        } else if (kind == "defaults") {
            std::int32_t language{}, mask{}, found{};
            in >> language >> mask >> found;
            sa::ControllerConfig config;
            config.InitDefaultControlConfiguration(static_cast<std::uint8_t>(language));
            config.InitDefaultControlConfigMouse({(mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0, (mask & 8) != 0,
                                                  (mask & 16) != 0, false, false});
            Check(TableOf(config) == ReadInts(in, 59 * 8), where + ": table");
            Check(config.mouseFoundInitSet == (found != 0), where + ": mouse found");
        } else if (kind == "edit") {
            std::int32_t defaults{}, count{};
            in >> defaults >> count;
            sa::ControllerConfig config;
            if (defaults) {
                config.InitDefaultControlConfiguration(0);
            }
            for (std::int32_t i = 0; i < count; ++i) {
                const Table op = ReadInts(in, 4);
                if (op[0] == 0) {
                    config.SetControllerKeyAssociatedWithAction(op[1], op[2], op[3]);
                } else if (op[0] == 1) {
                    config.SetMouseButtonAssociatedWithAction(op[1], op[2]);
                } else {
                    config.ClearSettingsAssociatedWithAction(op[1], op[3]);
                }
            }
            Check(TableOf(config) == ReadInts(in, 59 * 8), where + ": table");
        } else if (kind == "load") {
            std::int32_t result{};
            std::size_t size{};
            std::string hex;
            in >> result >> size >> hex;
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i + 1 < hex.size() && hex != "-"; i += 2) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
            }
            sa::ControllerConfig config;
            SetTable(config, ReadInts(in, 59 * 8));
            Check(config.LoadSettings(bytes) == (result != 0), where + ": result");
            const Table expected = ReadInts(in, 59 * 8);
            Check(TableOf(config) == expected, where + ": table");
            // SaveSettings writes the table LoadSettings reads back.
            std::vector<std::uint8_t> saved{6, 0, 0, 0};
            config.SaveSettings(saved);
            sa::ControllerConfig again;
            Check(again.LoadSettings(saved) && TableOf(again) == expected, where + ": saved table");
        } else if (kind == "keyboard" || kind == "mousepad") {
            const sa::ControllerPadContext context = ReadContext(in);
            sa::ControllerConfig config;
            ReadBindings(in, config);
            ReadCheckers(in, config);
            sa::ControllerState state = StateOf(ReadInts(in, 24));
            if (kind == "keyboard") {
                std::size_t count{};
                in >> count;
                sa::KeyboardKeys keys;
                for (const std::int32_t code : ReadInts(in, count)) {
                    keys.Set(code, true);
                }
                config.AffectPadFromKeyBoard(keys, context, state);
            } else {
                config.AffectPadFromMouse(MouseOf(ReadInts(in, 7)), context, state);
            }
            Check(IntsOf(state) == ReadInts(in, 24), where + ": state");
            Check(CheckersOf(config) == ReadInts(in, 16), where + ": both-down flags");
        } else if (kind == "evaluate") {
            Table v = ReadInts(in, 10);
            const auto f = [&](std::size_t i) { return std::bit_cast<float>(static_cast<std::uint32_t>(v[i])); };
            float best = f(7);
            const bool chosen = sa::EvaluateCarPosition(f(0), f(1), f(2), f(3), f(4), f(5), f(6), best);
            Check(std::bit_cast<std::uint32_t>(best) == static_cast<std::uint32_t>(v[8]) && chosen == (v[9] != 0),
                  where + ": score");
        } else if (kind == "update") {
            const sa::ControllerState keyboard = StateOf(ReadInts(in, 24)), joystick = StateOf(ReadInts(in, 24)),
                mouse = StateOf(ReadInts(in, 24));
            Check(IntsOf(sa::PadStateFromDevices(keyboard, joystick, mouse)) == ReadInts(in, 24), where + ": NewState");
        } else if (kind == "pad") {
            sa::PadInput pad;
            pad.newState = StateOf(ReadInts(in, 24));
            pad.oldState = StateOf(ReadInts(in, 24));
            const Table v = ReadInts(in, 7);
            pad.mode = static_cast<std::int16_t>(v[0]);
            pad.disablePlayerControls = static_cast<std::int16_t>(v[1]);
            pad.disablePlayerExitCar = v[2] != 0;
            pad.disablePlayerFireWeaponWithL1 = v[3] != 0;
            pad.disablePlayerCycleWeapon = v[4] != 0;
            pad.disablePlayerDisplayVitalStats = v[5] != 0;
            const bool flag = v[6] != 0;
            const Table got{pad.CycleWeaponLeftJustDown(), pad.CycleWeaponRightJustDown(), pad.GetExitVehicle(),
                pad.GetMeleeAttack(flag), pad.MeleeAttackJustDown(flag), pad.GetEnterTargeting(),
                pad.ShiftTargetLeftJustDown(), pad.ShiftTargetRightJustDown(), pad.GetDisplayVitalStats(false),
                pad.SniperZoomIn(), pad.SniperZoomOut(), pad.GetGroupControlForward(), pad.GetGroupControlBack(),
                pad.ConversationYesJustDown(), pad.ConversationNoJustDown(), pad.GroupControlForwardJustDown(),
                pad.GroupControlBackJustDown(), pad.CycleCameraModeJustDown(), pad.HornJustDown(),
                pad.GetHydraulicJump(), pad.GetCarGunUpDown(), pad.GetCarGunLeftRight(), pad.GetCarGunFired(),
                pad.CarGunJustDown()};
            const Table expected = ReadInts(in, got.size());
            for (std::size_t i = 0; i < got.size(); ++i) {
                Check(got[i] == expected[i], where + ": query " + std::to_string(i) + " is " + std::to_string(got[i]) +
                      ", the executable gives " + std::to_string(expected[i]));
            }
        } else {
            Check(false, where + ": unknown line");
        }
        Check(kind == "keys" || kind == "mouse" || !in.fail(), where + ": the line is complete");
        ++compared;
    }
    std::cout << compared << " fixture lines compared\n";
}

}

int main(int argc, char** argv) {
    BuiltIn();
    WheelSwitches();
    if (argc > 1) {
        Replay(argv[1]);
    } else {
        std::cout << "no fixture: the executable comparison is skipped\n";
    }
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "controls: all checks passed\n";
    return 0;
}
