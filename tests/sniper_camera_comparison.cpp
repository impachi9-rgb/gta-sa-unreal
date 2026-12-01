// Compares the port of CCam::Process_M16_1stPerson and CCam::Process_Rocket with the executable
// (tools/prepare_sniper_camera_oracle.py), frame by frame. Without a fixture it runs a short
// behaviour check of the zoom limits.
#include "FirstPersonCamera.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::uint32_t H(const std::string& s) { return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16)); }
float F(const std::string& s) { return std::bit_cast<float>(H(s)); }
std::string X(std::uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}
std::string XF(float v) { return X(std::bit_cast<std::uint32_t>(v)); }

std::vector<std::string> Split(const std::string& line) {
    std::vector<std::string> out;
    std::istringstream in(line);
    std::string item;
    while (in >> item) {
        out.push_back(item);
    }
    return out;
}

class World final : public sa::FirstPersonWorld {
public:
    std::string clear;
    std::vector<std::string> lines;
    bool LineOfSightClear(const sa::Vector3& a, const sa::Vector3& b) override {
        const std::size_t i = lines.size();
        lines.push_back(XF(a.x) + ":" + XF(a.y) + ":" + XF(a.z) + ":" + XF(b.x) + ":" + XF(b.y) + ":" + XF(b.z));
        return i >= clear.size() || clear[i] == '1';
    }
};

int failures = 0;

int Behaviour() {
    // Holding zoom-in for long reaches the 15 degree limit of the sniper and stays there.
    sa::FollowCameraState s;
    sa::FirstPersonState fp;
    sa::FirstPersonPed ped;
    sa::FirstPersonInputs in;
    in.sniperZoomIn = true;
    World world;
    for (int i = 0; i < 400; ++i) {
        sa::ProcessM16FirstPerson(s, fp, ped, in, world);
    }
    if (s.fov != 15.0f || fp.targetFov != 15.0f) {
        std::printf("zoom in limit: fov %g target %g\n", s.fov, fp.targetFov);
        return 1;
    }
    in.sniperZoomIn = false;
    in.mouseWheel = -120.0f; // a notch down (button 5, zoom out): the FOV follows the target
    for (int i = 0; i < 400; ++i) {
        sa::ProcessM16FirstPerson(s, fp, ped, in, world);
    }
    if (!(s.fov > 69.0f && s.fov <= 70.0f)) {
        std::printf("zoom out by wheel: fov %g\n", s.fov);
        return 1;
    }
    std::printf("sniper_camera_comparison: behaviour checks pass\n");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        return Behaviour();
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::printf("cannot open %s\n", argv[1]);
        return 1;
    }
    sa::FollowCameraState s;
    sa::FirstPersonState fp;
    sa::FirstPersonInputs in;
    sa::FirstPersonPed ped;
    std::string line;
    int frames = 0, sequences = 0, lineNo = 0, padCases = 0, bufferCases = 0;
    while (std::getline(file, line)) {
        ++lineNo;
        const auto t = Split(line);
        if (t.empty()) {
            continue;
        }
        std::size_t i = 1;
        auto next = [&]() -> const std::string& { return t.at(i++); };
        if (t[0] == "W") {
            ++bufferCases;
            const float target = F(next());
            float current = F(next());
            float speed = F(next());
            const float maxSpeed = F(next());
            const float acceleration = F(next());
            const float step = F(next());
            const bool angle = next() == "1";
            std::string exe = next();
            exe += " " + next();
            sa::WellBufferMe(target, current, speed, maxSpeed, acceleration, angle, step);
            const std::string port = XF(current) + " " + XF(speed);
            if (exe != port && ++failures <= 20) {
                std::printf("MISMATCH line %d WellBufferMe\n  exe : %s\n  port: %s\n", lineNo, exe.c_str(), port.c_str());
            }
            continue;
        }
        if (t[0] == "K") {
            ++padCases;
            sa::PadInput pad;
            std::int16_t* fields = &pad.newState.leftStickX;
            for (int k = 0; k < 24; ++k) {
                fields[k] = static_cast<std::int16_t>(std::stoi(next()));
            }
            pad.mode = static_cast<std::int16_t>(std::stoi(next()));
            pad.disablePlayerControls = static_cast<std::int16_t>(std::stoi(next()));
            const bool swap = next() == "1", mouse = next() == "1", flag = next() == "1", attached = next() == "1";
            std::string exe;
            for (int k = 0; k < 4; ++k) exe += next() + " ";
            const std::string port = X(sa::SniperZoomIn(pad)) + " " + X(sa::SniperZoomOut(pad)) + " " +
                X(static_cast<std::uint16_t>(sa::LookAroundLeftRight(pad, mouse, swap, flag, attached))) + " " +
                X(static_cast<std::uint16_t>(sa::LookAroundUpDown(pad, mouse, swap, flag, attached))) + " ";
            if (exe != port && ++failures <= 20) {
                std::printf("MISMATCH line %d pad\n  exe : %s\n  port: %s\n", lineNo, exe.c_str(), port.c_str());
            }
            continue;
        }
        if (t[0] == "Q") {
            ++sequences;
            next();
            s = sa::FollowCameraState{};
            fp = sa::FirstPersonState{};
            in = sa::FirstPersonInputs{};
            ped = sa::FirstPersonPed{};
            in.mode = static_cast<std::int16_t>(H(next()));
            in.useMouse3rdPerson = next() == "1";
            ped.hasTargetedObject = next() == "1";
            in.mouseAccelHorizontal = F(next());
            in.mouseAccelVertical = F(next());
            s.resetStatics = true;
            s.collisionChecksOn = next() == "1";
            s.alpha = F(next());
            s.beta = F(next());
            s.fov = F(next());
            fp.fovSpeed = F(next());
            s.alphaSpeed = F(next());
            s.betaSpeed = F(next());
            fp.targetFov = F(next());
            fp.lineBlocked = next() == "1";
            continue;
        }
        ++frames;
        in.timeStep = F(next());
        in.timeInMilliseconds = H(next());
        in.mouseWheel = F(next());
        in.mouseX = F(next());
        in.mouseY = F(next());
        in.sniperZoomIn = next() == "1";
        in.sniperZoomOut = next() == "1";
        in.zoomInMouseButton = std::stoi(next());
        in.zoomOutMouseButton = std::stoi(next());
        in.lookAroundLeftRight = static_cast<std::int16_t>(std::stoi(next()));
        in.lookAroundUpDown = static_cast<std::int16_t>(std::stoi(next()));
        const bool disabled = next() != "0";
        const bool disabled2 = next() != "0";
        in.padDisabled = disabled || disabled2;
        ped.ducking = next() == "1";
        ped.currentRotation = F(next());
        ped.head = {F(t[i]), F(t[i + 1]), F(t[i + 2])};
        i += 3;
        ped.forward = {F(t[i]), F(t[i + 1]), F(t[i + 2])};
        i += 3;
        ped.right = {F(t[i]), F(t[i + 1]), F(t[i + 2])};
        i += 3;
        World world;
        world.clear = next();
        next(); // =
        std::string exe;
        while (t[i] != "L") {
            exe += next() + " ";
        }
        next(); // L
        const int count = std::stoi(next());
        std::string exeLines;
        for (int k = 0; k < count; ++k) {
            exeLines += next() + " ";
        }
        sa::FirstPersonOutputs out;
        if (in.mode == sa::cam_mode::RocketLauncher || in.mode == sa::cam_mode::RocketLauncherHs) {
            out = sa::ProcessRocket(s, fp, ped, in, in.mode == sa::cam_mode::RocketLauncherHs);
        } else {
            out = sa::ProcessM16FirstPerson(s, fp, ped, in, world);
        }
        std::string port = X(s.resetStatics) + " " + X(s.collisionChecksOn) + " " + XF(fp.initialPlayerOrientation) + " " +
                           XF(s.alpha) + " " + XF(s.alphaSpeed) + " " + XF(s.fov) + " " + XF(fp.fovSpeed) + " " +
                           XF(s.beta) + " " + XF(s.betaSpeed) + " " + XF(s.front.x) + " " + XF(s.front.y) + " " +
                           XF(s.front.z) + " " + XF(s.source.x) + " " + XF(s.source.y) + " " + XF(s.source.z) + " " +
                           XF(s.up.x) + " " + XF(s.up.y) + " " + XF(s.up.z) + " " + XF(fp.targetFov) + " " +
                           X(fp.lineBlocked) + " " + XF(out.heading) + " " + XF(out.heading) + " N " +
                           (out.nearClipSet ? XF(out.nearClip) : std::string("-")) + " ";
        std::string portLines;
        for (const auto& l : world.lines) {
            portLines += l + " ";
        }
        if (exe != port || exeLines != portLines) {
            if (++failures <= 20) {
                std::printf("MISMATCH line %d (mode %d)\n  exe : %s| %s\n  port: %s| %s\n", lineNo, in.mode, exe.c_str(),
                            exeLines.c_str(), port.c_str(), portLines.c_str());
            }
        }
    }
    std::printf("sniper_camera_comparison: %d sequences, %d frames, %d pad queries, %d WellBufferMe, %d mismatches\n",
                sequences,
                frames, padCases, bufferCases, failures);
    return failures == 0 ? 0 : 1;
}
