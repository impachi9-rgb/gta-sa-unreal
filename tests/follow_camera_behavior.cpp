#include "CameraTransition.h"
#include "FollowCamera.h"
#include "WeaponFire.h"
#include "WeaponInfo.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of CCam::Process (0x526FC0),
// CCam::Process_FollowPed_SA (0x522D40) and CCamera::CameraColDetAndReact (0x520190). With a
// fixture from tools/prepare_follow_camera_oracle.py the test also replays the executable's
// frames bit for bit.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance; }

float Length(const sa::Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// World double: a fixed answer, and the arguments of the last call.
class FakeWorld final : public sa::CameraCollisionWorld {
public:
    bool hit{};
    float distance{1.f};
    bool called{};
    sa::ColSphere lookAt{}, camera{};
    float minDistance{};

    bool CameraConeCastVsWorldCollision(const sa::ColSphere& a, const sa::ColSphere& b, float& d, float m) override {
        called = true;
        lookAt = a;
        camera = b;
        minDistance = m;
        if (hit) {
            d = distance;
        }
        return hit;
    }
};

// Task double: offsets the climb target, adds to the stick values and records the angles.
class FakeHooks final : public sa::FollowCameraTaskHooks {
public:
    sa::Vector3 climbOffset{};
    float addLr{}, addUd{};
    bool called{};
    float alpha{}, beta{}, distance{};

    void ClimbCameraTargetPos(sa::Vector3& target) override {
        target = {target.x + climbOffset.x, target.y + climbOffset.y, target.z + climbOffset.z};
    }
    void ClimbCameraStickModifier(float& a, float& b, float& stickAlpha, float& stickBeta) override {
        Record(a, b, 0.f, stickAlpha, stickBeta);
    }
    void EnterCarAsDriverCameraStickModifier(float d, float& a, float& b, float& stickAlpha, float& stickBeta) override {
        Record(a, b, d, stickAlpha, stickBeta);
    }

private:
    void Record(float a, float b, float d, float& stickAlpha, float& stickBeta) {
        called = true;
        alpha = a;
        beta = b;
        distance = d;
        stickAlpha = stickAlpha + addUd;
        stickBeta = stickBeta + addLr;
    }
};

sa::FollowCameraPed StandingPed(float heading) {
    sa::FollowCameraPed ped;
    ped.position = {2488.f, -1666.f, 13.3f};
    ped.forward = {-std::sin(heading), std::cos(heading), 0.f};
    ped.currentRotation = heading;
    return ped;
}

void HelperChecks() {
    Check(sa::RoundCameraCoordinate(1.23456789f, 4) == 1.2346f, "round half up to 4 decimals");
    Check(sa::RoundCameraCoordinate(-1.23456789f, 4) == -1.2346f, "negative values round away from zero");
    Check(sa::RoundCameraCoordinate(2.00004f, 4) == 2.f, "below the half stays");
    sa::Vector3 front{0.f, 0.f, -1.f}, up{};
    sa::GetVectorsReadyForRW(front, up);
    Check(front.x != 0.f && front.y != 0.f, "a vertical front is nudged off the axis");
    front = {3.f, 4.f, 0.f};
    sa::GetVectorsReadyForRW(front, up);
    Check(Near(Length(front), 1.f) && Near(up.z, 1.f) && Near(up.x, 0.f), "front normalised, up rebuilt");

    sa::FollowCamera camera;
    for (int i = 0; i < 40; ++i) {
        camera.UpdatePedZoom(0, 1.f);
    }
    Check(camera.State().pedZoomSmoothed == 1.5f, "zoom 2 settles on ground two (1.5)");
    camera.UpdatePedZoom(+1, 1.f);
    Check(camera.State().pedZoom == 3 && camera.State().pedZoomBase == 3.6f, "down button raises the zoom");
    camera.UpdatePedZoom(+1, 1.f);
    Check(camera.State().pedZoom == 1, "zoom wraps from 3 to 1");
    camera.UpdatePedZoom(-1, 1.f);
    Check(camera.State().pedZoom == 3, "up button wraps from 1 to 3");
}

void FollowChecks() {
    const float heading = 0.7f;
    sa::FollowCamera camera;
    sa::PadInput pad;
    sa::FollowCameraInputs in;
    sa::FollowCameraPed ped = StandingPed(heading);
    FakeWorld world;
    auto out = camera.ProcessFrame(pad, ped, in, &world);
    const auto& s = camera.State();
    Check(!s.resetStatics, "first frame clears the reset");
    Check(Near(s.beta, heading - std::numbers::pi_v<float> / 2.f), "reset turns the camera behind the ped");
    Check(Near(out.orientation, std::atan2(out.front.x, out.front.y)), "orientation from the front");
    Check(Near(out.orientation, -heading, 1e-4f), "the camera looks where the ped faces");
    Check(s.fov == 70.f && out.fov == 70.f, "field of view 70");
    Check(world.called && out.collisionTested && out.improveNearClip, "collision runs when looking forward");
    Check(Near(world.lookAt.centre.z, ped.position.z + 0.6f, 1e-4f), "look-at sphere 0.6 above the ped");
    Check(world.lookAt.radius == world.camera.radius && world.lookAt.surface.brightness == 0xFF,
          "spheres share the radius and CColSphere lighting 0xFF");
    const sa::Vector3 offset{out.source.x - ped.position.x, out.source.y - ped.position.y,
                             out.source.z - ped.position.z - 0.6f};
    Check(Near(Length(offset), 2.f, 2e-3f), "distance is m_fPedZoomSmoothed (0) + 2");
    Check(out.source.z > ped.position.z + 0.6f, "pitched down at the ped");
    Check(out.idleCamProcess, "a still standing player outdoors lets the idle camera run");

    // Mouse X turns the yaw directly.
    const float betaBefore = s.beta;
    in.mouseX = 10.f;
    out = camera.ProcessFrame(pad, ped, in, &world);
    const float expected = 10.f * -2.5f * (70.f * 0.0125f) * 0.0025f;
    Check(Near(s.beta - betaBefore, expected, 1e-4f), "mouse X turns beta by X * -2.5 * fov / 80 * accel");
    Check(s.betaSpeed == 0.f, "mouse look clears the yaw speed");

    // Mouse Y pitch is clamped to the settings' maximum.
    in.mouseX = 0.f;
    in.mouseY = 5000.f;
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(s.alpha == std::bit_cast<float>(0x3F490FDBu), "pitch stops at 45 degrees (alphaMax)");
    in.mouseY = -5000.f;
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(s.alpha == -std::bit_cast<float>(0x3FBDE44Fu), "pitch stops at -85 degrees (alphaMin)");

    // A collision at half the way pulls the camera in at once and recovers by 0.05 a step.
    in.mouseY = 0.f;
    world.hit = true;
    world.distance = 0.5f;
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(s.curDistForCam == 0.5f, "a hit closer than the current fraction applies at once");
    world.distance = 1.f;
    ped.position.x += 0.5f; // the source must move for the fraction to recover
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(Near(s.curDistForCam, 0.55f), "recovery is limited to 0.05 per step");

    // Looking behind: the follow camera skips its collision, CCam::LookBehind (0x520690) moves
    // the camera in front of the ped looking back at it and tests its own.
    world.called = false;
    const sa::Vector3 frontBefore = s.front;
    pad.newState.shockButtonR = 255;
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(out.lookBehind && !world.called, "look behind: the follow camera skips its collision");
    camera.ApplyLookBehindPed(ped, in.timeStep, &world, out);
    Check(out.lookBehind && world.called && s.cameraDirection == 0 && s.lookingBehind,
          "look behind: LookBehind runs with its own collision");
    Check(out.front.x * frontBefore.x + out.front.y * frontBefore.y < 0.f, "look behind faces the other way");
    pad.newState.shockButtonR = 0;
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(!out.lookBehind && s.curDistForCam == 1.f, "looking forward again resets gCurDistForCam");

    // A moving ped is not left to the idle camera; an interior never is.
    ped.moveSpeed = {0.05f, 0.f, 0.f};
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(!out.idleCamProcess, "moving player: idle camera timer resets");
    ped.moveSpeed = {};
    in.interior = true;
    out = camera.ProcessFrame(pad, ped, in, &world);
    Check(!out.idleCamProcess, "interior: idle camera timer resets");
}

// followRateFix (a deviation, docs/notes/frame-camera.ru.md): 0x52381D divides the turn behind
// a moving ped by max(1, step); the option divides by the step itself. Above a step of 1 both
// agree; below it they differ. With mouse look the turn is not used at all.
void FollowRateFixChecks() {
    const auto run = [](float step, bool fix, bool mouse) {
        sa::FollowCamera camera;
        sa::PadInput pad;
        sa::FollowCameraInputs in;
        in.useMouse3rdPerson = mouse;
        sa::FollowCameraPed ped = StandingPed(0.f);
        FakeWorld world;
        camera.ProcessFrame(pad, ped, in, &world);
        // The ped turns away by 1 rad and runs.
        ped = StandingPed(1.f);
        ped.moveSpeed = {-0.08f * std::sin(1.f), 0.08f * std::cos(1.f), 0.f};
        in.timeStep = step;
        in.followRateFix = fix;
        for (int i = 0; i < 3; ++i) {
            ped.position = {ped.position.x + ped.moveSpeed.x * step, ped.position.y + ped.moveSpeed.y * step, ped.position.z};
            camera.ProcessFrame(pad, ped, in, &world);
        }
        return camera.State().beta;
    };
    Check(run(2.f, false, false) == run(2.f, true, false), "followRateFix: a step above 1 is unchanged");
    Check(run(0.25f, false, false) != run(0.25f, true, false), "followRateFix: a step below 1 divides by the step");
    Check(run(0.25f, false, true) == run(0.25f, true, true), "followRateFix: no effect with mouse look");
}

void PadSmoothingChecks() {
    // Without mouse look the target lags the player horizontally (0.6^step), not vertically.
    sa::FollowCamera camera;
    sa::PadInput pad;
    sa::FollowCameraInputs in;
    in.useMouse3rdPerson = false;
    sa::FollowCameraPed ped = StandingPed(0.f);
    camera.ProcessFrame(pad, ped, in, nullptr);
    const sa::Vector3 start = camera.State().previousTarget;
    ped.position.x += 1.f;
    ped.position.z += 1.f;
    camera.ProcessFrame(pad, ped, in, nullptr);
    const auto& s = camera.State();
    Check(Near(s.previousTarget.x - start.x, 0.4f, 1e-4f), "pad: 40% of the horizontal move in one step");
    Check(s.previousTarget.z == ped.position.z, "pad: height follows at once");
    Check(s.previousTargetSpeed.z == 0.f, "pad: no vertical target speed");
}

// targetFilterAnyRate (a deviation, -SaSmoothAimStrafe): 0x5274B3 smooths the target without
// the mouse camera, but 0x5273EB skips it below a step of 0.2 and the speed is divided by
// max(1, step). A ped walking at a constant speed under frame steps that alternate across 0.2
// (a drawn frame that runs a 30 Hz step lasts longer) then sees the target jump between lagging
// and on the ped. The option keeps the lag steady; at a step of 1 or more nothing changes.
void TargetFilterAnyRateChecks() {
    const auto run = [](bool fix, float a, float b, float& spread) {
        sa::FollowCamera camera;
        sa::PadInput pad;
        sa::FollowCameraInputs in;
        in.useMouse3rdPerson = false;
        in.targetFilterAnyRate = fix;
        sa::FollowCameraPed ped = StandingPed(0.f);
        camera.ProcessFrame(pad, ped, in, nullptr);
        float low = 1e9f, high = -1e9f;
        for (int i = 0; i < 400; ++i) {
            in.timeStep = i % 2 ? a : b;
            ped.moveSpeed = {0.054f, 0.f, 0.f}; // 2.7 m/s: the pro Desert Eagle's strafe
            ped.position.x += ped.moveSpeed.x * in.timeStep;
            camera.ProcessFrame(pad, ped, in, nullptr);
            if (i >= 300) {
                const float lag = ped.position.x - camera.State().previousTarget.x;
                low = std::min(low, lag);
                high = std::max(high, lag);
            }
        }
        spread = high - low;
        return camera.State().previousTarget;
    };
    float stock = 0.f, fixed = 0.f, s1 = 0.f, s2 = 0.f;
    run(false, 0.1f, 0.3f, stock);
    run(true, 0.1f, 0.3f, fixed);
    Check(stock > 0.004f, "targetFilterAnyRate: the executable's target jumps by millimetres");
    Check(fixed < stock * 0.2f, "targetFilterAnyRate: the option keeps the lag steady");
    const sa::Vector3 x = run(false, 5.f / 3.f, 5.f / 3.f, s1), y = run(true, 5.f / 3.f, 5.f / 3.f, s2);
    Check(x.x == y.x && x.y == y.y && x.z == y.z, "targetFilterAnyRate: 30 FPS is the executable's bit for bit");
    std::printf("target filter lag spread at steps 0.1/0.3: executable %.5f, option %.5f\n", stock, fixed);
}

// --- fixture replay ---------------------------------------------------------------------
class Reader {
public:
    explicit Reader(std::istringstream& stream) : stream_(stream) {}
    float F() { std::string t; stream_ >> t; return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(t, nullptr, 16))); }
    std::int64_t I() { std::int64_t v{}; stream_ >> v; return v; }
    bool B() { return I() != 0; }
    sa::Vector3 V() { const float x = F(), y = F(), z = F(); return {x, y, z}; }
    void Expect(const char* token) {
        std::string t;
        stream_ >> t;
        if (t != token) throw std::runtime_error(std::string("expected ") + token + ", got " + t);
    }
    bool Ok() const { return !stream_.fail(); }

private:
    std::istringstream& stream_;
};

void ReadState(Reader& r, sa::FollowCameraState& s) {
    s.resetStatics = r.B();
    s.rotating = r.B();
    s.collisionChecksOn = r.B();
    s.doCollisionChecksOnFrameNum = static_cast<std::uint32_t>(r.I());
    s.doCollisionCheckEveryNumOfFrames = static_cast<std::uint32_t>(r.I());
    s.frameNumWereAt = static_cast<std::uint32_t>(r.I());
    s.directionWasLooking = static_cast<std::int32_t>(r.I());
    s.alpha = r.F();
    s.alphaSpeed = r.F();
    s.fov = r.F();
    s.beta = r.F();
    s.betaSpeed = r.F();
    s.distance = r.F();
    s.targetCoorsForFudgeInter = r.V();
    s.front = r.V();
    s.source = r.V();
    s.up = r.V();
    s.targetHistory[0] = r.V();
    s.targetHistory[1] = r.V();
    s.targetHistoryTime0 = static_cast<std::uint32_t>(r.I());
    s.historyPoints = static_cast<std::uint32_t>(r.I());
    s.pedZoom = static_cast<std::uint32_t>(r.I());
    s.pedZoomBase = r.F();
    s.pedZoomTotal = r.F();
    s.pedZoomSmoothed = r.F();
    s.camDirectlyBehind = r.B();
    s.camDirectlyInFront = r.B();
    s.duckCamMotionFactor = r.F();
    s.duckAimCamMotionFactor = r.F();
    s.lastDistance = r.F();
    s.forceBehind = r.B();
    s.lastAlpha = r.F();
    s.lastBeta = r.F();
    s.previousTarget = r.V();
    s.previousTargetSpeed = r.V();
    s.cameraDirection = static_cast<std::int32_t>(r.I());
    s.colVarsIndex = static_cast<std::uint8_t>(r.I());
    s.curDistForCam = r.F();
    s.colLastSourceSet = r.B();
    s.colLastSource = r.V();
    s.lastCollisionRadius = r.F();
}

std::string Hex(float v) {
    std::ostringstream o;
    o << std::hex << std::bit_cast<std::uint32_t>(v);
    return o.str();
}

struct Comparer {
    int line{};
    int mismatches{};
    void F(const char* name, float got, float want) {
        if (std::bit_cast<std::uint32_t>(got) != std::bit_cast<std::uint32_t>(want)) Report(name, Hex(got), Hex(want));
    }
    void I(const char* name, std::int64_t got, std::int64_t want) {
        if (got != want) Report(name, std::to_string(got), std::to_string(want));
    }
    void V(const char* name, const sa::Vector3& got, const sa::Vector3& want) {
        F(name, got.x, want.x);
        F(name, got.y, want.y);
        F(name, got.z, want.z);
    }
    void Report(const char* name, const std::string& got, const std::string& want) {
        if (++mismatches <= 40) {
            std::cerr << "line " << line << ": " << name << " got " << got << " want " << want << '\n';
        }
    }
};

void CompareState(Comparer& c, const sa::FollowCameraState& g, const sa::FollowCameraState& w) {
    c.I("resetStatics", g.resetStatics, w.resetStatics);
    c.I("rotating", g.rotating, w.rotating);
    c.I("collisionChecksOn", g.collisionChecksOn, w.collisionChecksOn);
    c.I("frameNumWereAt", g.frameNumWereAt, w.frameNumWereAt);
    c.I("directionWasLooking", g.directionWasLooking, w.directionWasLooking);
    c.F("alpha", g.alpha, w.alpha);
    c.F("alphaSpeed", g.alphaSpeed, w.alphaSpeed);
    c.F("fov", g.fov, w.fov);
    c.F("beta", g.beta, w.beta);
    c.F("betaSpeed", g.betaSpeed, w.betaSpeed);
    c.F("distance", g.distance, w.distance);
    c.V("fudgeTarget", g.targetCoorsForFudgeInter, w.targetCoorsForFudgeInter);
    c.V("front", g.front, w.front);
    c.V("source", g.source, w.source);
    c.V("up", g.up, w.up);
    c.V("history0", g.targetHistory[0], w.targetHistory[0]);
    c.V("history1", g.targetHistory[1], w.targetHistory[1]);
    c.I("historyTime0", g.targetHistoryTime0, w.targetHistoryTime0);
    c.I("historyPoints", g.historyPoints, w.historyPoints);
    c.I("pedZoom", g.pedZoom, w.pedZoom);
    c.F("pedZoomBase", g.pedZoomBase, w.pedZoomBase);
    c.F("pedZoomTotal", g.pedZoomTotal, w.pedZoomTotal);
    c.F("pedZoomSmoothed", g.pedZoomSmoothed, w.pedZoomSmoothed);
    c.I("camDirectlyBehind", g.camDirectlyBehind, w.camDirectlyBehind);
    c.I("camDirectlyInFront", g.camDirectlyInFront, w.camDirectlyInFront);
    c.F("duckFactor", g.duckCamMotionFactor, w.duckCamMotionFactor);
    c.F("duckAimFactor", g.duckAimCamMotionFactor, w.duckAimCamMotionFactor);
    c.F("lastDistance", g.lastDistance, w.lastDistance);
    c.I("forceBehind", g.forceBehind, w.forceBehind);
    c.F("lastAlpha", g.lastAlpha, w.lastAlpha);
    c.F("lastBeta", g.lastBeta, w.lastBeta);
    c.V("previousTarget", g.previousTarget, w.previousTarget);
    c.V("previousTargetSpeed", g.previousTargetSpeed, w.previousTargetSpeed);
    c.I("cameraDirection", g.cameraDirection, w.cameraDirection);
    c.I("colVarsIndex", g.colVarsIndex, w.colVarsIndex);
    c.F("curDistForCam", g.curDistForCam, w.curDistForCam);
    c.I("colLastSourceSet", g.colLastSourceSet, w.colLastSourceSet);
    c.V("colLastSource", g.colLastSource, w.colLastSource);
    c.F("lastCollisionRadius", g.lastCollisionRadius, w.lastCollisionRadius);
}

void ReadAimState(Reader& r, sa::FollowCameraState& s) {
    ReadState(r, s);
    s.aimGuard = static_cast<std::uint32_t>(r.I());
    s.aimLockOnPoint = r.V();
    s.meleeAimPitch = r.F();
    s.meleeAimYaw = r.F();
    s.meleeLockOnSide = r.F();
    s.lockOnBlend = r.F();
    s.aimTurnDone = r.B();
    s.aimTurnTime = static_cast<std::int32_t>(r.I());
    s.aimHeading = r.F();
    s.aimEnterTime = static_cast<std::uint32_t>(r.I());
}

void CompareAimState(Comparer& c, const sa::FollowCameraState& g, const sa::FollowCameraState& w) {
    CompareState(c, g, w);
    c.I("aimGuard", g.aimGuard, w.aimGuard);
    c.V("aimLockOnPoint", g.aimLockOnPoint, w.aimLockOnPoint);
    c.F("meleeAimPitch", g.meleeAimPitch, w.meleeAimPitch);
    c.F("meleeAimYaw", g.meleeAimYaw, w.meleeAimYaw);
    c.F("meleeLockOnSide", g.meleeLockOnSide, w.meleeLockOnSide);
    c.F("lockOnBlend", g.lockOnBlend, w.lockOnBlend);
    c.I("aimTurnDone", g.aimTurnDone, w.aimTurnDone);
    c.I("aimTurnTime", g.aimTurnTime, w.aimTurnTime);
    c.F("aimHeading", g.aimHeading, w.aimHeading);
    c.I("aimEnterTime", g.aimEnterTime, w.aimEnterTime);
}

int CompareFixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open fixture " << path << '\n';
        return 1;
    }
    Comparer c;
    std::string text;
    int frames{};
    while (std::getline(file, text)) {
        ++c.line;
        if (text.empty() || text[0] == '#') continue;
        std::istringstream stream(text);
        Reader r(stream);
        if (text.rfind("zoom ", 0) == 0) {
            // CCamera::CamControl ped zoom: cycle, step, zoom, smoothed = zoom, base, smoothed.
            r.Expect("zoom");
            const int cycle = static_cast<int>(r.I());
            const float step = r.F();
            sa::FollowCamera camera;
            camera.State().pedZoom = static_cast<std::uint32_t>(r.I());
            camera.State().pedZoomSmoothed = r.F();
            r.Expect("=");
            const auto zoom = r.I();
            const float base = r.F(), smoothed = r.F();
            camera.UpdatePedZoom(cycle, step);
            c.I("zoom", camera.State().pedZoom, zoom);
            c.F("zoomBase", camera.State().pedZoomBase, base);
            c.F("zoomSmoothed", camera.State().pedZoomSmoothed, smoothed);
            ++frames;
            continue;
        }
        const bool aimFrame = text.rfind("aim ", 0) == 0;
        if (text.rfind("radius ", 0) == 0) {
            // CPlayerPed::GetWeaponRadiusOnScreen: type, fire, range, accuracy, recoil, ducking, result.
            r.Expect("radius");
            const auto type = static_cast<std::int32_t>(r.I());
            sa::WeaponInfo info;
            info.fire = static_cast<sa::WeaponFire>(r.I());
            info.weaponRange = r.F();
            info.accuracy = r.F();
            const float recoil = r.F();
            const bool ducking = r.B();
            const float want = r.F();
            c.F("weaponRadius", sa::WeaponRadiusOnScreen(info, type, recoil, ducking), want);
            ++frames;
            continue;
        }
        r.Expect(aimFrame ? "aim" : "frame");
        sa::FollowCameraInputs in;
        in.timeStep = r.F();
        in.timeInMilliseconds = static_cast<std::uint32_t>(r.I());
        in.useMouse3rdPerson = r.B();
        in.mouseX = r.F();
        in.mouseY = r.F();
        in.mouseAccelHorizontal = r.F();
        in.interior = r.B();
        in.justCameOutOfGarage = r.B();
        in.transitionState = r.B();
        in.justSwitched = r.B();
        in.fading = r.B();
        in.fadeOut = r.B();
        in.fadeValue = static_cast<std::uint8_t>(r.I());
        in.cameraForward = r.V();
        in.scriptControlsCamera = r.B();
        in.coopGame = r.B();
        in.scriptOverride = r.B();
        if (aimFrame) {
            in.crossHairMultX = r.F();
            in.crossHairMultY = r.F();
            in.aspectRatio = r.F();
            in.mouseAccelVertical = r.F();
        }
        sa::FollowCameraPed ped;
        ped.position = r.V();
        ped.forward = r.V();
        ped.moveSpeed = r.V();
        ped.groundNormal = r.V();
        ped.currentRotation = r.F();
        ped.isStanding = r.B();
        ped.duckLowersCamera = r.B();
        ped.swimming = r.B();
        ped.swimState = static_cast<std::int16_t>(r.I());
        ped.jetPack = r.B();
        ped.usingParachute = r.B();
        ped.useGunTurnsWithWalkStick = r.B();
        ped.climbing = r.B();
        ped.enterCarAsDriver = r.B();
        ped.hasStandingOnEntity = r.B();
        ped.standingOnMoveSpeed = r.V();
        ped.standingOnTrain = r.B();
        ped.aimWithEitherStick = r.B();
        sa::AimWeaponPed aim;
        // The synthetic ped's matrix right is (forward.y, -forward.x, 0).
        aim.right = {ped.forward.y, -ped.forward.x, 0.f};
        if (aimFrame) {
            aim.weaponType = static_cast<std::int32_t>(r.I());
            aim.meleeFire = r.B();
            aim.aimWithArm = r.B();
            aim.meleeWeapon = r.B();
            aim.newHairCut = r.B();
            aim.fighting = r.B();
            aim.isDucking = r.B();
        }
        sa::PadInput pad;
        pad.mode = static_cast<std::int16_t>(r.I());
        pad.disablePlayerControls = static_cast<std::int16_t>(r.I());
        std::int16_t values[24];
        for (auto& v : values) v = static_cast<std::int16_t>(r.I());
        static_assert(sizeof(sa::ControllerState) == sizeof(values));
        pad.newState = std::bit_cast<sa::ControllerState>(values);
        FakeWorld world;
        world.hit = r.B();
        world.distance = r.F();
        FakeHooks hooks;
        if (!aimFrame) {
            hooks.climbOffset = r.V();
            hooks.addLr = r.F();
            hooks.addUd = r.F();
        }
        sa::FollowCamera camera;
        sa::FollowCameraState want;
        if (aimFrame) {
            ReadAimState(r, camera.State());
            r.Expect("=");
            ReadAimState(r, want);
        } else {
            ReadState(r, camera.State());
            r.Expect("=");
            ReadState(r, want);
        }
        const bool wantNearClipSet = r.B();
        const float wantNearClip = r.F();
        const bool wantImprove = r.B();
        const bool wantAimSet = r.B();
        const float wantAim = r.F();
        const bool wantLookAt = r.B();
        const sa::Vector3 wantLookAtPoint = r.V();
        const bool wantLookBehind = r.B();
        const bool wantIdle = r.B();
        const bool wantJustSwitched = r.B();
        const float wantOrientation = r.F();
        const bool wantCone = r.B();
        const sa::Vector3 wantConeLookAt = r.V();
        const sa::Vector3 wantConeCamera = r.V();
        const float wantConeRadius = r.F();
        const float wantConeMin = r.F();
        const bool wantHook = r.B();
        const float wantHookAlpha = r.F();
        const float wantHookBeta = r.F();
        const float wantHookDistance = r.F();
        bool wantRotationSet{}, wantHeadingSet{}, wantPitchSet{};
        float wantRotation{}, wantHeading{}, wantPitch{};
        if (aimFrame) {
            wantRotationSet = r.B();
            wantRotation = r.F();
            wantHeadingSet = r.B();
            wantHeading = r.F();
            wantPitchSet = r.B();
            wantPitch = r.F();
        }
        if (!r.Ok()) {
            std::cerr << "line " << c.line << ": malformed\n";
            return 1;
        }
        const auto out = aimFrame ? camera.ProcessAimFrame(pad, ped, aim, in, &world)
                                  : camera.ProcessFrame(pad, ped, in, &world, &hooks);
        if (aimFrame) {
            CompareAimState(c, camera.State(), want);
            c.I("currentRotationSet", out.currentRotationSet, wantRotationSet);
            if (wantRotationSet) c.F("currentRotation", out.currentRotation, wantRotation);
            c.I("headingSet", out.headingSet, wantHeadingSet);
            if (wantHeadingSet) c.F("heading", out.heading, wantHeading);
            c.I("lookPitchSet", out.lookPitchSet, wantPitchSet);
            if (wantPitchSet) c.F("lookPitch", out.lookPitch, wantPitch);
        } else {
            CompareState(c, camera.State(), want);
        }
        c.I("nearClipSet", out.nearClipSet, wantNearClipSet);
        if (wantNearClipSet) c.F("nearClip", out.nearClip, wantNearClip);
        c.I("improveNearClip", out.improveNearClip, wantImprove);
        c.I("aimingRotationSet", out.aimingRotationSet, wantAimSet);
        if (wantAimSet) c.F("aimingRotation", out.aimingRotation, wantAim);
        c.I("lookAt", out.lookAtRequested, wantLookAt);
        if (wantLookAt) c.V("lookAtPoint", out.lookAtPoint, wantLookAtPoint);
        c.I("lookBehind", out.lookBehind, wantLookBehind);
        c.I("idleCam", out.idleCamProcess, wantIdle);
        c.I("justSwitched", out.justSwitched, wantJustSwitched);
        c.F("orientation", out.orientation, wantOrientation);
        c.I("coneCalled", world.called, wantCone);
        if (wantCone) {
            c.V("coneLookAt", world.lookAt.centre, wantConeLookAt);
            c.V("coneCamera", world.camera.centre, wantConeCamera);
            c.F("coneRadius", world.lookAt.radius, wantConeRadius);
            c.F("coneMinDistance", world.minDistance, wantConeMin);
        }
        c.I("hookCalled", hooks.called, wantHook);
        if (wantHook) {
            c.F("hookAlpha", hooks.alpha, wantHookAlpha);
            c.F("hookBeta", hooks.beta, wantHookBeta);
            c.F("hookDistance", hooks.distance, wantHookDistance);
        }
        ++frames;
    }
    if (c.mismatches) {
        std::cerr << c.mismatches << " mismatches in " << frames << " frames\n";
        return 1;
    }
    std::cout << "The cameras match the executable on " << frames << " frames.\n";
    return frames > 0 ? 0 : 1;
}

}

// FollowCamera::RestoreFollowPed: a camera restored from what a version 2 trace records
// continues exactly as the camera it was taken from; from a version 1 record (source, front
// and FOV only) a camera that rested continues as it would.
void RestoreChecks() {
    const float heading = -2.2f;
    sa::FollowCameraPed ped = StandingPed(heading);
    sa::PadInput pad;
    sa::FollowCameraInputs in;
    in.timeStep = 0.2f;
    sa::FollowCamera original;
    FakeWorld world;
    // Without the mouse: the history steers the pitch and the turn, and the stick leaves the
    // yaw and pitch speeds running when the record is taken.
    sa::FollowCameraInputs padIn = in;
    padIn.useMouse3rdPerson = false;
    for (int frame = 0; frame < 90; ++frame) {
        padIn.timeInMilliseconds = 1000u + 4u * static_cast<std::uint32_t>(frame);
        pad.newState.rightStickX = static_cast<std::int16_t>(frame >= 60 ? 100 : 0);
        pad.newState.rightStickY = static_cast<std::int16_t>(frame >= 70 ? -80 : 0);
        original.UpdatePedZoom(0, padIn.timeStep);
        original.ProcessFrame(pad, ped, padIn, &world);
    }
    const sa::FollowCameraState& s = original.State();
    Check(s.alphaSpeed != 0.f && s.betaSpeed != 0.f, "the record is taken while the camera turns");
    sa::FollowPedSnapshot full;
    full.source = s.source;
    full.front = s.front;
    full.fov = s.fov;
    full.hasAngles = true;
    full.alpha = s.alpha;
    full.alphaSpeed = s.alphaSpeed;
    full.beta = s.beta;
    full.betaSpeed = s.betaSpeed;
    full.pedZoom = s.pedZoom;
    full.pedZoomSmoothed = s.pedZoomSmoothed;
    full.curDistForCam = s.curDistForCam;
    full.hasHistory = true;
    full.history0 = s.targetHistory[0];
    full.history1 = s.targetHistory[1];
    full.lastDistance = s.lastDistance;
    full.duckCamMotionFactor = s.duckCamMotionFactor;
    sa::FollowCamera restored;
    restored.RestoreFollowPed(full, ped.position, false);
    FakeWorld restoredWorld;
    // The stick is let go (the speeds decay), then the mouse turns the camera while the ped
    // walks at it (the distance lags behind the history).
    sa::FollowCameraPed walker = ped;
    walker.moveSpeed = {0.4f * std::sin(heading), -0.4f * std::cos(heading), 0.f};
    const auto same = [](const sa::FollowCameraState& a, const sa::FollowCameraState& b) {
        const auto eq = [](float x, float y) { return std::bit_cast<std::uint32_t>(x) == std::bit_cast<std::uint32_t>(y); };
        const auto eqv = [&](const sa::Vector3& x, const sa::Vector3& y) { return eq(x.x, y.x) && eq(x.y, y.y) && eq(x.z, y.z); };
        return eq(a.alpha, b.alpha) && eq(a.beta, b.beta) && eq(a.alphaSpeed, b.alphaSpeed) && eq(a.betaSpeed, b.betaSpeed) &&
            eq(a.fov, b.fov) && eqv(a.source, b.source) && eqv(a.front, b.front) && eqv(a.targetHistory[0], b.targetHistory[0]) &&
            eqv(a.targetHistory[1], b.targetHistory[1]) && eq(a.lastDistance, b.lastDistance) &&
            eq(a.curDistForCam, b.curDistForCam) && eq(a.pedZoomSmoothed, b.pedZoomSmoothed);
    };
    for (int frame = 0; frame < 60; ++frame) {
        const bool mouse = frame >= 25;
        sa::FollowCameraInputs& use = mouse ? in : padIn;
        use.timeInMilliseconds = 2000u + 4u * static_cast<std::uint32_t>(frame);
        use.mouseX = mouse && frame % 4 == 0 ? -5.f : 0.f;
        use.mouseY = mouse && frame % 5 == 0 ? 2.f : 0.f;
        pad.newState.rightStickX = 0;
        pad.newState.rightStickY = 0;
        if (mouse) {
            walker.position = {walker.position.x + walker.moveSpeed.x * use.timeStep,
                               walker.position.y + walker.moveSpeed.y * use.timeStep, walker.position.z};
        }
        original.UpdatePedZoom(0, use.timeStep);
        restored.UpdatePedZoom(0, use.timeStep);
        original.ProcessFrame(pad, mouse ? walker : ped, use, &world);
        restored.ProcessFrame(pad, mouse ? walker : ped, use, &restoredWorld);
        if (!same(original.State(), restored.State())) {
            Check(false, "a camera restored from a full record continues bit for bit (frame " + std::to_string(frame) + ")");
            break;
        }
    }
    Check(!restored.State().resetStatics, "a restored camera is not reset");
    ped = walker;
    ped.moveSpeed = {};

    // Version 1: after a long rest without input (pad control, so that the history settles) the history lies along alpha + the height
    // offset, so the front alone restores it; the next frames agree to float noise.
    for (int frame = 0; frame < 400; ++frame) {
        padIn.timeInMilliseconds = 3000u + 4u * static_cast<std::uint32_t>(frame);
        original.UpdatePedZoom(0, padIn.timeStep);
        original.ProcessFrame(pad, ped, padIn, &world);
    }
    sa::FollowPedSnapshot partial;
    partial.source = original.State().source;
    partial.front = original.State().front;
    partial.fov = original.State().fov;
    sa::FollowCamera fromFront;
    fromFront.RestoreFollowPed(partial, ped.position, false);
    FakeWorld fromFrontWorld;
    float worst = 0.f;
    for (int frame = 0; frame < 30; ++frame) {
        padIn.timeInMilliseconds = 5000u + 4u * static_cast<std::uint32_t>(frame);
        original.UpdatePedZoom(0, padIn.timeStep);
        fromFront.UpdatePedZoom(0, padIn.timeStep);
        const auto a = original.ProcessFrame(pad, ped, padIn, &world);
        const auto b = fromFront.ProcessFrame(pad, ped, padIn, &fromFrontWorld);
        worst = std::fmax(worst, std::fabs(a.source.z - b.source.z) + std::fabs(a.front.z - b.front.z));
    }
    Check(worst < 1e-3f, "a rested camera restored from its front continues (difference " + std::to_string(worst) + ")");
}

// Releasing the aim (MODE_AIMWEAPON -> MODE_FOLLOWPED, bug 46, docs/notes/camera-transition.ru.md):
// CCamera::StartTransition restarts Cams[0] (CCam::Init, horizontal angle kept) and sets no
// transition beta; the first Process_FollowPed_SA frame then resets beta to behind the ped's
// matrix (0x5231B5..0x5231CA), whatever the aim camera looked at. m_bUseTransitionBeta is read
// only by RotCamIfInFrontCar and the dead Process_FollowPedWithMouse.
void AimReleaseChecks() {
    sa::CameraTransition transition;
    sa::CameraTransitionStart start;
    start.oldMode = sa::cam_mode::AimWeapon;
    start.newMode = sa::cam_mode::FollowPed;
    start.cam.front = {0.6f, -0.8f, 0.f};
    start.horizontalAngle = 2.4f;
    const sa::CameraTransitionStartResult result = transition.StartTransition(start);
    Check(result.camInit && !result.transitionBetaSet && !transition.State().useTransitionBeta,
          "aim release: the camera restarts, no transition beta");
    for (const float heading : {0.7f, 2.5f}) {
        sa::FollowCamera camera;
        camera.State().beta = 2.4f;
        camera.State().resetStatics = false;
        sa::InitFollowCameraCam(camera.State());
        camera.State().beta = result.horizontalAngle;
        sa::PadInput pad;
        sa::FollowCameraInputs in;
        in.transitionState = true;
        FakeWorld world;
        camera.ProcessFrame(pad, StandingPed(heading), in, &world);
        Check(Near(camera.State().beta, heading - std::numbers::pi_v<float> / 2.f),
              "aim release: the follow camera starts behind the ped, not at the aim camera's beta");
    }
}

// Bug 21: leaving or entering a car, CCamera::StartTransition (0x515603) changes only m_nMode
// between MODE_CAM_ON_A_STRING and MODE_FOLLOWPED; the next mode continues with the same CCam.
void CarryOverChecks() {
    constexpr float kHalfPi = std::numbers::pi_v<float> / 2.f;
    sa::CameraTransition transition;
    sa::CameraTransitionStart start;
    start.oldMode = sa::cam_mode::CamOnAString;
    start.newMode = sa::cam_mode::FollowPed;
    Check(!transition.StartTransition(start).camInit, "car to ped: no CCam::Init");
    start.oldMode = sa::cam_mode::FollowPed;
    start.newMode = sa::cam_mode::CamOnAString;
    Check(!transition.StartTransition(start).camInit, "ped to car: no CCam::Init");

    const float pedHeading = 0.7f;
    const float carHeading = 2.3f;
    sa::PadInput pad;
    sa::FollowCameraInputs in;
    FakeWorld world;
    // The ped camera from before the car, at zoom 3, and the camera that drew the car.
    sa::FollowCamera ped;
    ped.UpdatePedZoom(1, 1.f);
    ped.ProcessFrame(pad, StandingPed(pedHeading), in, &world);
    const std::uint32_t pedZoom = ped.State().pedZoom;
    const float lastBeta = ped.State().lastBeta;
    const float duck = ped.State().duckCamMotionFactor = 0.25f;
    sa::FollowCamera car;
    car.ProcessFrame(pad, StandingPed(carHeading), in, &world);
    car.State().alpha = -0.2f;
    car.State().betaSpeed = 0.01f;
    car.State().fov = 85.f;
    car.State().carZoom = 4;
    car.State().curDistForCam = 0.6f;
    car.State().cameraDirection = 0;

    sa::CarryOverCam(car.State(), ped.State());
    const sa::FollowCameraState& s = ped.State();
    Check(!s.resetStatics && s.beta == car.State().beta && s.alpha == -0.2f && s.betaSpeed == 0.01f &&
              s.fov == 85.f && s.front.x == car.State().front.x && s.targetHistory[0].x == car.State().targetHistory[0].x &&
              s.targetHistory[1].y == car.State().targetHistory[1].y,
          "carry-over: the CCam fields are the car camera's");
    Check(s.curDistForCam == 0.6f && s.cameraDirection == 0, "carry-over: the shared globals are the car camera's");
    Check(s.pedZoom == pedZoom && s.carZoom != 4 && s.lastBeta == lastBeta && s.duckCamMotionFactor == duck,
          "carry-over: the zooms, Process_FollowPed_SA's statics and the duck factor stay the ped camera's");

    ped.State().cameraDirection = 3;
    const auto out = ped.ProcessFrame(pad, StandingPed(pedHeading), in, &world);
    Check(Near(out.orientation, -(carHeading), 2e-2f), "car to ped: the view looks where the car camera looked");
    Check(Near(ped.State().beta, carHeading - kHalfPi, 2e-3f),
          "car to ped: the ped camera keeps the car camera's yaw, not the ped's back");
    Check(!Near(ped.State().beta, pedHeading - kHalfPi, 0.5f), "car to ped: no turn behind the ped");
    Check(ped.State().fov == 84.f, "car to ped: the FOV returns to 70 by one degree per step");

    // Without the carry-over the stale ped camera kept its own angle (the bug).
    sa::FollowCamera stale;
    stale.ProcessFrame(pad, StandingPed(pedHeading), in, &world);
    stale.ProcessFrame(pad, StandingPed(pedHeading), in, &world);
    Check(Near(stale.State().beta, pedHeading - kHalfPi, 2e-3f), "the stale ped camera looks where it did before the car");
}

// Bug 229: SET_CAMERA_BEHIND_PLAYER (0x50BD40) and RESTORE_CAMERA_JUMPCUT (0x50BAB0 with
// CamControl 0x52A2C7) put a settled camera behind a ped that has turned since.
void BehindPlayerChecks() {
    const float halfPi = std::numbers::pi_v<float> / 2.f;
    for (int variant = 0; variant < 2; ++variant) {
        sa::FollowCamera camera;
        sa::PadInput pad;
        sa::FollowCameraInputs in;
        FakeWorld world;
        sa::FollowCameraPed ped = StandingPed(0.f);
        camera.ProcessFrame(pad, ped, in, &world);
        const float settled = camera.State().beta;
        Check(Near(settled, -halfPi), "start: the camera is behind the ped's first heading");
        // SET_CHAR_HEADING: CJ turns east; the camera stays where it was.
        const float east = -halfPi;
        ped = StandingPed(east);
        camera.ProcessFrame(pad, ped, in, &world);
        Check(Near(camera.State().beta, settled, 1e-3f), "a heading change alone does not move the camera");
        camera.State().pedZoomSmoothed = 0.25f;
        if (variant == 0) {
            sa::SetCameraDirectlyBehind(camera.State());
            Check(camera.State().camDirectlyBehind, "SET_CAMERA_BEHIND_PLAYER sets m_bCamDirectlyBehind");
        } else {
            sa::ApplyRestoreWithJumpCut(camera.State());
            Check(camera.State().resetStatics, "RestoreWithJumpCut resets the camera");
            Check(camera.State().pedZoomSmoothed == camera.State().pedZoomBase, "RestoreWithJumpCut: zoom to its base");
        }
        const auto out = camera.ProcessFrame(pad, ped, in, &world);
        const char* what = variant == 0 ? "SET_CAMERA_BEHIND_PLAYER" : "RESTORE_CAMERA_JUMPCUT";
        Check(Near(camera.State().beta, east - halfPi), std::string(what) + ": the camera turns behind the ped");
        Check(Near(out.orientation, -east, 1e-4f), std::string(what) + ": the camera looks where the ped faces");
        Check(!camera.State().camDirectlyBehind && !camera.State().resetStatics, std::string(what) + ": the request is used up");
    }
}

int main(int argc, char** argv) {
    HelperChecks();
    CarryOverChecks();
    FollowChecks();
    FollowRateFixChecks();
    PadSmoothingChecks();
    TargetFilterAnyRateChecks();
    RestoreChecks();
    AimReleaseChecks();
    BehindPlayerChecks();
    if (failures) {
        return 1;
    }
    std::cout << "Follow camera behaviour checks passed.\n";
    if (argc > 1) {
        try {
            return CompareFixture(argv[1]);
        } catch (const std::exception& e) {
            std::cerr << "fixture: " << e.what() << '\n';
            return 1;
        }
    }
    return 0;
}
