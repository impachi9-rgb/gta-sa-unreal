// The camera view cycling of CCamera::CamControl (CameraZoom.h): built-in checks of the cycle
// order and the zoom tables, then, with a fixture from tools/prepare_camera_zoom_oracle.py, a
// bit-for-bit comparison with the executable's code run in Unicorn.
#include "CameraZoom.h"
#include "FollowCamera.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;
int compared = 0;

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
    }
}

float F(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }
std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }

sa::PadInput Pad(int mode, int newSelect, int oldSelect, int newUp, int oldUp, int newDown, int oldDown) {
    sa::PadInput pad;
    pad.mode = static_cast<std::int16_t>(mode);
    pad.newState.select = static_cast<std::int16_t>(newSelect);
    pad.oldState.select = static_cast<std::int16_t>(oldSelect);
    pad.newState.dPadUp = static_cast<std::int16_t>(newUp);
    pad.oldState.dPadUp = static_cast<std::int16_t>(oldUp);
    pad.newState.dPadDown = static_cast<std::int16_t>(newDown);
    pad.oldState.dPadDown = static_cast<std::int16_t>(oldDown);
    return pad;
}

sa::PadInput ReadPad(std::istringstream& in) {
    int v[7];
    for (int& x : v) {
        in >> x;
    }
    return Pad(v[0], v[1], v[2], v[3], v[4], v[5], v[6]);
}

sa::CameraZoomConditions ReadConditions(std::istringstream& in) {
    int replay, wide, failed, first, looking, who, coop, disable;
    in >> replay >> wide >> failed >> first >> looking >> who >> coop >> disable;
    sa::CameraZoomConditions c;
    c.replayPlayback = replay != 0;
    c.wideScreenOn = wide != 0;
    c.failedCullZoneTest = failed != 0;
    c.firstPersonBeingUsed = first != 0;
    c.lookingAtPlayer = looking != 0;
    c.whoIsInControlOfTheCamera = who;
    c.coopGame = coop != 0;
    c.disableFirstPersonInCar = disable != 0;
    return c;
}

void BuiltIn() {
    const sa::PadInput v = Pad(0, 255, 0, 0, 0, 0, 0);
    Check(v.CycleCameraModeUpJustDown() && !v.CycleCameraModeDownJustDown(), "V (select) is the up button in layout 0");
    sa::CameraZoomConditions c;
    // The PC cycle from the start zoom 2: on foot 2, 1, 3, 2; in a car 2, 1, 0, 5, 3, 2.
    std::uint32_t ped = 2;
    const std::uint32_t pedOrder[] = {1, 3, 2};
    for (std::uint32_t expected : pedOrder) {
        ped = sa::CyclePedZoom(v, ped, c);
        Check(ped == expected, "ped zoom order " + std::to_string(expected));
    }
    std::int32_t car = 2;
    const std::int32_t carOrder[] = {1, 0, 5, 3, 2};
    for (std::int32_t expected : carOrder) {
        car = sa::CycleCarZoom(v, car, c);
        Check(car == expected, "car zoom order " + std::to_string(expected));
    }
    c.disableFirstPersonInCar = true;
    Check(sa::CycleCarZoom(v, 1, c) == 5, "without the first-person view zoom 1 goes on to 5");
    c = {};
    c.wideScreenOn = true;
    Check(sa::CycleCarZoom(v, 2, c) == 2 && sa::CyclePedZoom(v, 2, c) == 2, "widescreen borders keep the zoom");
    c = {};
    c.firstPersonBeingUsed = true;
    Check(sa::CyclePedZoom(v, 2, c) == 2 && sa::CycleCarZoom(v, 2, c) == 1, "first person keeps only the ped zoom");
    Check(sa::CyclePedZoom(Pad(0, 255, 255, 0, 0, 0, 0), 2, {}) == 2, "a held button does not cycle again");

    // The zoom distances of a car: -1, 1, 6; zoom 0 is the first-person view.
    Check(sa::CarZoomDistance(1, 0) == -1.f && sa::CarZoomDistance(2, 0) == 1.f && sa::CarZoomDistance(3, 0) == 6.f,
          "automobile zoom distances");
    sa::FollowCamera camera;
    camera.State().carZoom = 0;
    Check(camera.UpdateCarZoom(0, false, false, 1.f) && camera.State().carZoomBase == 0.f, "car zoom 0 is first person");
    Check(!camera.UpdateCarZoom(0, true, false, 1.f), "not in a garage");
}

void Replay(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open " << path << '\n';
        ++failures;
        return;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream in(line);
        std::string kind, eq;
        in >> kind;
        ++compared;
        if (kind == "P") {
            const sa::PadInput pad = ReadPad(in);
            int up, down;
            in >> eq >> up >> down;
            Check(pad.CycleCameraModeUpJustDown() == (up != 0) && pad.CycleCameraModeDownJustDown() == (down != 0),
                  "pad queries: " + line);
        } else if (kind == "C" || kind == "D") {
            const sa::PadInput pad = ReadPad(in);
            const sa::CameraZoomConditions c = ReadConditions(in);
            long long zoom, expected;
            in >> zoom >> eq >> expected;
            const long long got = kind == "C"
                ? sa::CycleCarZoom(pad, static_cast<std::int32_t>(zoom), c)
                : static_cast<std::int32_t>(sa::CyclePedZoom(pad, static_cast<std::uint32_t>(zoom), c));
            Check(got == expected, "cycle: " + line + " got " + std::to_string(got));
        } else if (kind == "Z") {
            int zoom, arrPos, garage, failed, first;
            std::string base, total, smoothed, step, b, t, s;
            in >> zoom >> arrPos >> garage >> failed >> base >> total >> smoothed >> step >> eq >> first >> b >> t >> s;
            sa::FollowCamera camera;
            auto& st = camera.State();
            st.carZoom = zoom;
            st.carZoomBase = F(base);
            st.carZoomTotal = F(total);
            st.carZoomSmoothed = F(smoothed);
            const bool gotFirst = camera.UpdateCarZoom(arrPos, garage != 0, failed != 0, F(step));
            Check(gotFirst == (first != 0) && B(st.carZoomBase) == B(F(b)) && B(st.carZoomTotal) == B(F(t))
                      && B(st.carZoomSmoothed) == B(F(s)),
                  "car zoom: " + line);
        } else if (kind == "Q") {
            int zoom, failed;
            std::string smoothed, step, b, s;
            in >> zoom >> failed >> smoothed >> step >> eq >> b >> s;
            sa::FollowCamera camera;
            auto& st = camera.State();
            st.pedZoom = static_cast<std::uint32_t>(zoom);
            st.pedZoomSmoothed = F(smoothed);
            camera.UpdatePedZoom(0, F(step), failed != 0);
            Check(B(st.pedZoomBase) == B(F(b)) && B(st.pedZoomSmoothed) == B(F(s)), "ped zoom: " + line);
        } else if (kind == "K") {
            std::uint32_t frames, at, newAt;
            int failed, closeIn, on, newFailed;
            in >> frames >> at >> failed >> closeIn >> eq >> newAt >> on >> newFailed;
            sa::CameraCullZoneCheck check;
            check.checkCullZoneThisNumFrames = frames;
            check.zoneCullFrameNumWereAt = at;
            check.failedCullZoneTestPreviously = failed != 0;
            check.Update(closeIn != 0);
            Check(check.zoneCullFrameNumWereAt == newAt && check.cullZoneChecksOn == (on != 0)
                      && check.failedCullZoneTestPreviously == (newFailed != 0),
                  "cull zone check: " + line);
        } else if (kind == "W") {
            int mode, b[8], disable, fireOff, l1Off, vitalOff, present, useGun, simplest, attached;
            long long weapon;
            int just, vital;
            in >> mode;
            for (int& x : b) {
                in >> x;
            }
            in >> disable >> fireOff >> l1Off >> vitalOff >> present >> useGun >> simplest >> attached >> eq >> weapon
                >> just >> vital;
            sa::PadInput pad;
            pad.mode = static_cast<std::int16_t>(mode);
            pad.newState.buttonCircle = static_cast<std::int16_t>(b[0]);
            pad.oldState.buttonCircle = static_cast<std::int16_t>(b[1]);
            pad.newState.buttonCross = static_cast<std::int16_t>(b[2]);
            pad.oldState.buttonCross = static_cast<std::int16_t>(b[3]);
            pad.newState.leftShoulder1 = static_cast<std::int16_t>(b[4]);
            pad.oldState.leftShoulder1 = static_cast<std::int16_t>(b[5]);
            pad.newState.rightShoulder1 = static_cast<std::int16_t>(b[6]);
            pad.oldState.rightShoulder1 = static_cast<std::int16_t>(b[7]);
            pad.disablePlayerControls = static_cast<std::int16_t>(disable);
            pad.disablePlayerFireWeapon = fireOff != 0;
            pad.disablePlayerFireWeaponWithL1 = l1Off != 0;
            pad.disablePlayerDisplayVitalStats = vitalOff != 0;
            sa::PadInput::WeaponPed ped;
            ped.present = present != 0;
            ped.useGunTask = useGun != 0;
            ped.gangDrivebyTask = simplest == 0x3FE;
            ped.attached = attached != 0;
            const bool pedAiming = ped.present && (ped.useGunTask || ped.gangDrivebyTask);
            Check(pad.GetWeapon(ped) == weapon && pad.WeaponJustDown(ped) == (just != 0)
                      && pad.GetDisplayVitalStats(pedAiming) == (vital != 0),
                  "weapon buttons: " + line);
        } else if (kind == "A") {
            int appearance, start, found, pos;
            in >> appearance >> start >> eq >> found >> pos;
            std::int32_t arrPos = start;
            const bool got = sa::GetArrPosForVehicleType(appearance, arrPos);
            Check(got == (found != 0) && arrPos == pos, "array position: " + line);
        } else {
            --compared;
            Check(false, "unknown fixture line: " + line);
        }
    }
    std::cout << "compared " << compared << " cases with the executable\n";
}

}

// Bug 174: one press of V, held across many 60 Hz steps, cycles the zoom once, at any number of
// camera frames per step, on foot and in a vehicle; two presses cycle twice.
int CountZoomChanges(const std::vector<bool>& heldPerStep, int framesPerStep, int stepsPerFrame, bool car) {
    sa::CameraCycleLatch latch;
    std::int32_t carZoom = 2;
    std::uint32_t pedZoom = 2;
    int changes = 0;
    for (std::size_t step = 0; step < heldPerStep.size(); ++step) {
        sa::ControllerState state;
        state.select = heldPerStep[step] ? 255 : 0;
        latch.Step(state, 0, 0);
        if (step % static_cast<std::size_t>(stepsPerFrame) != 0) {
            continue;
        }
        for (int frame = 0; frame < framesPerStep; ++frame) {
            const sa::PadInput pad = latch.Take();
            if (car) {
                const std::int32_t next = sa::CycleCarZoom(pad, carZoom, {});
                changes += next != carZoom;
                carZoom = next;
            } else {
                const std::uint32_t next = sa::CyclePedZoom(pad, pedZoom, {});
                changes += next != pedZoom;
                pedZoom = next;
            }
        }
    }
    return changes;
}

void PressCountsOnce() {
    std::vector<bool> held(40, false);
    for (int i = 5; i < 17; ++i) {
        held[static_cast<std::size_t>(i)] = true; // 200 ms at 60 Hz
    }
    std::vector<bool> twice = held;
    for (int i = 25; i < 27; ++i) {
        twice[static_cast<std::size_t>(i)] = true;
    }
    for (const bool car : {true, false}) {
        const std::string where = car ? "in a vehicle" : "on foot";
        for (const int frames : {1, 2, 4}) {
            Check(CountZoomChanges(held, frames, 1, car) == 1,
                "one held press cycles once " + where + ", " + std::to_string(frames) + " frame(s) a step");
            Check(CountZoomChanges(twice, frames, 1, car) == 2, "two presses cycle twice " + where);
        }
        Check(CountZoomChanges(held, 1, 2, car) == 1, "one held press cycles once " + where + ", a frame every two steps");
    }
}

int main(int argc, char** argv) {
    BuiltIn();
    PressCountsOnce();
    if (argc > 1) {
        Replay(argv[1]);
    } else {
        std::cout << "no fixture: the executable comparison is skipped\n";
    }
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "camera zoom: all checks passed\n";
    return 0;
}
