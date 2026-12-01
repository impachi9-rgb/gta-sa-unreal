#include "ObbeCamera.h"

#include "FollowCameraMath.h"

#include <cmath>

// The vehicle cinematic camera, ported from the gta_sa.exe 1.0 US disassembly. Float operations
// round like x87 at 24-bit precision; fsin/fcos stay double until the next operation.
// docs/notes/obbe-camera.ru.md.
namespace sa {
using follow_camera::Bits;
using follow_camera::Cross;
using follow_camera::Normalise;
using follow_camera::ToFloat;

namespace {

constexpr float kElapsedMax = Bits(0x469C4000);   // 0x8CCDF8, 20000 ms
constexpr float kFixedSceneMax = Bits(0x466A6000); // 0x8CCDF0, 15000 ms
constexpr float kStickCentre = Bits(0x42000000);  // 0x85950C, 32
constexpr float kStickFlick = Bits(0x42C00000);   // 0x863218, 96
constexpr float kNearClip = Bits(0x3E19999A);     // 0.15, pushed as an immediate
constexpr float kRandScale = Bits(0x38000100);    // 0x858C7C, 1/32767
constexpr float kRandScale16 = Bits(0x38000000);  // 0x858B14, 1/32768
constexpr float kOne = Bits(0x3F800000);          // 0x858624
constexpr float kMinusOne = Bits(0xBF800000);     // 0x858C1C
constexpr float kHalf = Bits(0x3F000000);         // 0x858B8C
constexpr float kDeg180 = Bits(0x43340000);       // 0x85A994
constexpr float kDeg270 = Bits(0x43870000);       // 0x859070
constexpr float kDegToRad = Bits(0x3C8EFA35);     // 0x8595EC
constexpr std::int32_t kSkimmer = 460;

constexpr std::uint32_t kHeliSceneMs = 20000;      // 0x8CCBA8
constexpr float kHeliSphereRadius = Bits(0x41700000); // 0x8CCD28, 15
constexpr float kHeliFreezeBlend = Bits(0x3F000000);  // 0x8CCD20, 0.5
// IsTimeToExitThisDWCineyCamMode (0x517400) bands for modes 20..28 (0x8CCBCC, 0x8CCBF0).
constexpr float kExitMin[9] = {3.f, 3.f, 1.f, 3.f, 5.f, 3.f, 3.f, 3.f, 3.f};
constexpr float kExitMax[9] = {185.f, 100.f, 100.f, 100.f, 30.f, 30.f, 100.f, 100.f, 100.f};

// CVector::Magnitude (0x4082C0).
float Magnitude(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// The 0x51D789 elapsed time: fild of the signed time, 2^32 added when negative, fisub.
float Elapsed(std::uint32_t timeMs, std::uint32_t started) {
    double t = static_cast<double>(static_cast<std::int32_t>(timeMs));
    if (static_cast<std::int32_t>(timeMs) < 0) {
        t = static_cast<double>(ToFloat(t + 4294967296.0));
    }
    return ToFloat(t - static_cast<double>(static_cast<std::int32_t>(started)));
}

// fsin((270 - x * 180) * pi/180) + 1, then * 0.5: the ease the DW cameras use.
float Ease(float x) {
    const float angle = (kDeg270 - x * kDeg180) * kDegToRad;
    return ToFloat(std::sin(static_cast<double>(angle)) + static_cast<double>(kOne)) * kHalf;
}

float Clamp01(float x) {
    if (!(x >= 0.f)) {
        return 0.f;
    }
    return x > kOne ? kOne : x;
}

float RandUnit(CrtRandom& random) { return static_cast<float>(random.Next()) * kRandScale; }

// The boat test the fixed modes share: a boat that is not the Skimmer target refuses.
bool BoatRefuses(const ObbeCameraInputs& in) { return in.inVehicle && in.vehicleIsBoat && !in.targetIsSkimmer; }

// CCamera 0x50B830: the active camera's source under water.
bool CameraUnderWater(const ObbeCameraState& s, ObbeCameraWorld& world) {
    const Vector3& source = s.view.source;
    float level = 0.f;
    if (!world.GetWaterLevel(source.x, source.y, source.z, level)) {
        return false;
    }
    return level >= source.z;
}

void SetNearClip(ObbeCameraState& s, float value) {
    s.view.nearClip = value;
    s.view.nearClipSet = true;
}

// CCamera::TakeControl (0x50C7C0) with a jump cut and CAMCONTROL_OBBE: the mode the camera takes.
void TakeControl(ObbeCameraState& s, std::int16_t camMode, std::int32_t target) {
    s.view.camMode = camMode;
    s.view.targetVehicle = target;
}

// CCamera::SetCamPositionForFixedMode (0x50BEC0).
void SetFixed(ObbeCameraState& s, const Vector3& source) {
    s.view.fixedSource = source;
    s.view.fixedUpOffset = {};
}

// The flat difference the fixed modes test.
Vector3 FlatDiff(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, 0.f}; }

// The fixed mode position: P + V * ahead + (side1 * V.y, side2 * V.x, up), x87 order.
Vector3 AheadOfPlayer(const ObbeCameraInputs& in, float ahead, float sideX, float sideY, float up, Vector3& speed) {
    speed = in.playerSpeed;
    speed.z = 0.f;
    Normalise(speed);
    const Vector3& p = in.playerCoors;
    Vector3 c;
    c.x = (speed.x * ahead + p.x) + speed.y * sideX;
    c.y = (speed.y * ahead + p.y) + speed.x * sideY;
    c.z = speed.z * ahead + p.z;
    if (up != 0.f) {
        c.z = c.z + up;
    }
    return c;
}

// The ground, then the roof, five units around c.z, plus height (0x51E77F and the like).
void PlaceOnGround(ObbeCameraWorld& world, Vector3& c, float height) {
    bool found = false;
    const float ground = world.FindGroundZFor3DCoord(c.x, c.y, c.z + Bits(0x40A00000), found);
    if (found) {
        c.z = ground + height;
        return;
    }
    const float roof = world.FindRoofZFor3DCoord(c.x, c.y, c.z - Bits(0x40A00000), found);
    if (found) {
        c.z = roof + height;
    }
}

}

// --- CHandShaker ---

void HandShaker::Reset(CrtRandom& random) {
    // 0x50D860: the three rand() calls fill z, y, x (the CVector arguments are evaluated last first).
    ang = {};
    const float rz = RandUnit(random);
    const float ry = RandUnit(random);
    const float rx = static_cast<float>(random.Next()) * kRandScale * motion.x;
    vel = {rx, ry * motion.y, rz * motion.z};
}

void HandShaker::Process(float degree, float timeStepNonClipped, CrtRandom& random) {
    // 0x50D936: the reaction scale of each axis, slowed while the angle and its velocity agree.
    const float range = scaleReactionMax - scaleReactionMin;
    float scale[3] = {std::fabs(ang.x / lim.x) * range + scaleReactionMin,
                      std::fabs(ang.y / lim.y) * range + scaleReactionMin,
                      std::fabs(ang.z / lim.z) * range + scaleReactionMin};
    const float a[3] = {ang.x, ang.y, ang.z};
    const float v[3] = {vel.x, vel.y, vel.z};
    const float sl[3] = {slow.x, slow.y, slow.z};
    for (int i = 0; i < 3; ++i) {
        if ((a[i] > 0.f && v[i] > 0.f) || (a[i] < 0.f && v[i] < 0.f)) {
            scale[i] = scale[i] * sl[i];
        }
    }
    // 0x50DA5E: three rand() calls for z, y, x.
    const float rz = RandUnit(random);
    const float ry = RandUnit(random);
    const float rx = RandUnit(random);
    float mx = rx * motion.x * scale[0];
    float my = ry * motion.y * scale[1];
    float mz = rz * motion.z * scale[2];
    if (ang.x > 0.f) {
        mx = mx * kMinusOne;
    }
    if (ang.y > 0.f) {
        my = my * kMinusOne;
    }
    if (ang.z > 0.f) {
        mz = mz * kMinusOne;
    }
    vel.x = mx + vel.x;
    vel.y = my + vel.y;
    vel.z = mz + vel.z;
    // 0x50DB32: the twitch, (uint)(time step * 0.02 * 1000) * 0.03.
    const float stepMs = timeStepNonClipped * Bits(0x3CA3D70A) * Bits(0x447A0000);
    const std::int32_t stepInt = static_cast<std::int32_t>(stepMs);
    double stepValue = static_cast<double>(stepInt);
    if (stepInt < 0) {
        stepValue = static_cast<double>(ToFloat(stepValue + 4294967296.0));
    }
    const float t = ToFloat(stepValue * static_cast<double>(Bits(0x3CF5C290)));
    const std::int32_t freq = static_cast<std::int32_t>(static_cast<float>(twitchFreq) * t);
    const float r16 = static_cast<float>(random.Next() & 0xFFFF) * kRandScale16;
    const std::int32_t pick = static_cast<std::int32_t>(ToFloat(static_cast<double>(r16) * (freq - 1))) + 1;
    if (pick == 2) {
        const float low = -twitchVel;
        const float r1 = RandUnit(random);
        const float r2 = RandUnit(random);
        const float r3 = RandUnit(random);
        const float tx = (twitchVel - low) * r3 + low;
        const float ty = (twitchVel - low) * r2 + low;
        const float tz = (twitchVel - low) * r1 + low;
        vel.x = tx + vel.x;
        vel.y = ty + vel.y;
        vel.z = tz + vel.z;
    }
    // 0x50DC74: angle += t * velocity, clamped to the limits.
    const float nx = t * vel.x + ang.x;
    const float ny = t * vel.y + ang.y;
    const float nz = t * vel.z + ang.z;
    ang = {nx, ny, nz};
    if (nx > lim.x) {
        ang.x = lim.x;
    } else if (nx < -lim.x) {
        ang.x = -lim.x;
    }
    if (ny > lim.y) {
        ang.y = lim.y;
    } else if (ny < -lim.y) {
        ang.y = -lim.y;
    }
    if (nz > lim.z) {
        ang.z = lim.z;
    } else if (nz < -lim.z) {
        ang.z = -lim.z;
    }
    // CMatrix::SetRotate(x, y, z) (0x59B120) of ang * degree, fsin/fcos kept double.
    const double x = static_cast<double>(degree * ang.x);
    const double y = static_cast<double>(degree * ang.y);
    const double z = static_cast<double>(degree * ang.z);
    const double cx = std::cos(x), sx = std::sin(x);
    const float cyF = ToFloat(std::cos(y));
    const double sy = std::sin(y);
    const double cz = std::cos(z), sz = std::sin(z);
    const float szF = ToFloat(sz);
    const float szsx = ToFloat(sz * sx);
    const float czsxF = ToFloat(cz * sx);
    resultRight.x = ToFloat(cz * cyF) - ToFloat(static_cast<double>(szsx) * sy);
    resultRight.y = ToFloat(static_cast<double>(czsxF) * sy) + szF * cyF;
    resultRight.z = -ToFloat(sy * cx);
    resultForward.x = -ToFloat(static_cast<double>(szF) * cx);
    resultForward.y = ToFloat(cz * cx);
    resultForward.z = ToFloat(sx);
    resultUp.x = ToFloat(cz * sy) + szsx * cyF;
    resultUp.y = ToFloat(static_cast<double>(szF) * sy) - czsxF * cyF;
    resultUp.z = ToFloat(static_cast<double>(cyF) * cx);
}

namespace {

// The up vector from a roll, as Finalise_DW_CineyCams builds it twice (0x50DDC1, 0x50DF4A).
void UpFromRoll(Vector3& front, Vector3& up, float roll) {
    const Vector3 rollUp{ToFloat(std::sin(static_cast<double>(roll))), 0.f, ToFloat(std::cos(static_cast<double>(roll)))};
    Vector3 right = Cross(front, rollUp);
    Normalise(right);
    up = Cross(right, front);
    if (front.x == 0.f && front.y == 0.f) {
        front.x = Bits(0x38D1B717);
        front.y = Bits(0x38D1B717);
    }
    right = Cross(front, up);
    Normalise(right);
    up = Cross(right, front);
}

// CCam::Finalise_DW_CineyCams (0x50DD70). nearClip is not read (the near clip is 0.4).
void FinaliseDwCineyCams(ObbeCameraState& s, const ObbeCameraInputs& in, const Vector3& src, const Vector3& dest,
                         float roll, float fov, float shakeDegree, CrtRandom& random) {
    ObbeCameraView& view = s.view;
    view.front = {dest.x - src.x, dest.y - src.y, dest.z - src.z};
    Normalise(view.front);
    view.source = src;
    UpFromRoll(view.front, view.up, roll);
    view.fov = fov;
    SetNearClip(s, Bits(0x3ECCCCCD));
    // CacheLastSettingsDWCineyCam (0x50D7A0).
    DwCineyCamState& dw = s.dw;
    dw.lastUp = view.up;
    dw.lastRight = Cross(view.front, view.up);
    dw.lastFwd = view.front;
    dw.lastFov = view.fov;
    dw.lastNearClip = view.nearClip;
    dw.lastPos = view.source;
    dw.lastFrameProcessed = in.frameCounter;
    dw.shaker.Process(shakeDegree, in.timeStepNonClipped, random);
    // 0x50DF0C: the roll becomes the shaker's z angle times the degree.
    const float shakenRoll = dw.shaker.ang.z * shakeDegree;
    // Multiply3x3 (0x59C810): the transposed result matrix times the front.
    const HandShaker& h = dw.shaker;
    const Vector3 f = view.front;
    view.front = {(h.resultRight.y * f.y + h.resultRight.z * f.z) + f.x * h.resultRight.x,
                  (h.resultForward.y * f.y + h.resultForward.x * f.x) + h.resultForward.z * f.z,
                  (h.resultUp.y * f.y + h.resultUp.x * f.x) + h.resultUp.z * f.z};
    Normalise(view.front);
    UpFromRoll(view.front, view.up, shakenRoll);
    view.viewValid = true;
}

// CCam::IsTimeToExitThisDWCineyCamMode (0x517400) without the line of sight (the callers pass false).
bool IsTimeToExitDwCineyCamMode(const DwCineyCamState& dw, std::int32_t camId, const Vector3& src, const Vector3& dst,
                                std::uint32_t timeMs) {
    if (dw.exitCam[camId]) {
        return true;
    }
    if (camId < 20 || camId > 28) {
        return false;
    }
    const float dx = dst.x - src.x, dy = dst.y - src.y, dz = dst.z - src.z;
    const float dist = std::sqrt(dz * dz + dx * dx + dy * dy);
    const bool inBand = !(dist < kExitMin[camId - 20]) && dist <= kExitMax[camId - 20];
    return !inBand || timeMs > dw.sceneEndMs;
}

// The 0x50E150 reset of the heli settings (inlined at 0x51A846 and 0x51AB0F).
void ResetHeliRun(HeliChaseSettings& h) {
    h.fovRange = h.fovWide - h.fovNarrow;
    h.targetFrozen = false;
    h.positionFrozen = false;
    h.blocked = false;
    h.skipZoomIn = false;
    h.clearFrames = h.blockedFrames;
    h.frozenFramesLeft = h.frozenFrames;
    h.zoomingOut = false;
}

// 0x50E180: the heli settings' defaults.
void HeliDefaults(HeliChaseSettings& h) {
    h.aheadDistance = 50.f;
    h.sideDistance = 50.f;
    h.behindDistance = 30.f;
    h.height = 55.f;
    h.zoomInTime = Bits(0x3D4CCCCD);
    h.fovWide = 70.f;
    h.fovNarrow = 22.f;
    h.lookAhead = 1.f;
    h.roll = 0.f;
    h.nearClip = 10.f;
    h.frozenFrames = 30;
    h.attempts = 8;
    h.blockedFrames = 60;
    h.zoomOutStart = 100.f;
    h.zoomOutEnd = 110.f;
    h.zoomOutFov = 10.f;
    h.minHorizontal = 5.f;
    h.sphereRadius = 12.f;
    h.zoomOutAt = 0.75f;
    h.zoomDurationMs = 4000;
    h.targetFrozen = false;
    h.positionFrozen = false;
    h.blocked = false;
    h.skipZoomIn = false;
    h.fovRange = 48.f;
    h.clearFrames = 60;
    h.frozenFramesLeft = 30;
    h.zoomingOut = false;
}

// 0x50E090: five rand() factors on the distances and the zoom-in time.
void HeliRandomise(HeliChaseSettings& h, CrtRandom& random) {
    h.aheadDistance = (RandUnit(random) * Bits(0x3FB33333) + Bits(0x3DCCCCCD)) * h.aheadDistance;
    h.behindDistance = (RandUnit(random) * kHalf + kHalf) * h.behindDistance;
    h.height = (RandUnit(random) * kHalf + kHalf) * h.height;
    h.sideDistance = (RandUnit(random) * kHalf + kHalf) * h.sideDistance;
    h.zoomInTime = (RandUnit(random) * Bits(0x3FC00000) + kHalf) * h.zoomInTime;
}

}

bool ProcessDwHeliChaseCam(ObbeCameraState& s, const ObbeCameraInputs& in, ObbeCameraWorld& world, CrtRandom& random) {
    DwCineyCamState& dw = s.dw;
    HeliChaseSettings& h = dw.heli;
    // 0x51A750: m_bUseNearClipScript (0xB6F059) off; 0x51A757: &settings[(int)(rand() * k * 0)], the first.
    s.view.useNearClipScript = false;
    random.Next();
    if (!in.targetIsVehicle) {
        return false;
    }
    // GetCoreDataForDWCineyCamMode (0x517130).
    const Vector3 targetPos = in.targetPosition;
    const Vector3 fwd = in.targetForward;
    const Vector3 right = in.targetRight;
    const float speed = Magnitude(in.targetMoveSpeed);
    const std::uint32_t now = in.timeMs;
    const bool sameScene = dw.currentMode == 0x38 && !(dw.lastFrameProcessed < in.frameCounter - 1);
    if (!sameScene) {
        // 0x51A81F: a new scene.
        dw.exitCam[20] = false;
        dw.currentMode = 0x38;
        dw.sceneStartMs = now;
        dw.sceneEndMs = kHeliSceneMs + now;
        HeliDefaults(h);
        ResetHeliRun(h);
        HeliRandomise(h, random);
        dw.shaker.Reset(random);
        bool found = false;
        for (std::int32_t attempt = 0; attempt < h.attempts; ++attempt) {
            // 0x51A8A0: behind and ahead of the target, then up.
            const float back = h.behindDistance;
            h.startPos = {targetPos.x - fwd.x * back, targetPos.y - fwd.y * back, targetPos.z - fwd.z * back};
            const float ahead = h.aheadDistance;
            h.endPos = {fwd.x * ahead + targetPos.x, fwd.y * ahead + targetPos.y, fwd.z * ahead + targetPos.z};
            h.startPos.z = h.startPos.z + h.height;
            h.endPos.z = h.height + h.endPos.z;
            // 0x51A978: the sides, each from its own rand() (the first call's side for the start).
            const bool startLeft = random.Next() < 0x3FFF;
            const bool endLeft = random.Next() < 0x3FFF;
            const float startSide = startLeft ? kMinusOne : kOne;
            const float endSide = endLeft ? kMinusOne : kOne;
            const float side = h.sideDistance;
            const float sx = right.x * side, sy = right.y * side, sz = side * 0.f;
            h.startPos.x = sx * startSide + h.startPos.x;
            h.startPos.y = sy * startSide + h.startPos.y;
            h.startPos.z = sz * startSide + h.startPos.z;
            const float ex = right.x * side * endSide, ey = right.y * side * endSide;
            const float ez = endSide * (side * 0.f);
            h.endPos.x = ex + h.endPos.x;
            h.endPos.y = ey + h.endPos.y;
            h.endPos.z = ez + h.endPos.z;
            if (world.SphereTouchesBuildingsOrVehicles(h.startPos, h.sphereRadius)) {
                continue;
            }
            if (!world.LineHitsBuildingsOrVehicles(targetPos, h.startPos)) {
                found = true;
                break;
            }
        }
        if (!found) {
            ResetHeliRun(h);
            dw.exitCam[20] = true;
            return false;
        }
        // 0x51AB57.
        h.skipZoomIn = random.Next() < 0x3FFF;
        h.zoomingOut = random.Next() < 0x3FFF;
    }
    if (dw.exitCam[20]) {
        return false;
    }
    // 0x51AB8E: the scene's progress and the camera between the two points.
    const float t = static_cast<float>(static_cast<std::int32_t>(now - dw.sceneStartMs))
                    / static_cast<float>(static_cast<std::int32_t>(dw.sceneEndMs - dw.sceneStartMs));
    Vector3 cam{(h.endPos.x - h.startPos.x) * t + h.startPos.x, (h.endPos.y - h.startPos.y) * t + h.startPos.y,
                (h.endPos.z - h.startPos.z) * t + h.startPos.z};
    // 0x51ABF8: the target leads by the speed times lookAhead along the forward.
    const float k = h.lookAhead;
    const float lx = fwd.x * speed * k + fwd.x;
    const float ly = fwd.y * speed * k + fwd.y;
    const float lz = fwd.z * speed * k + fwd.z;
    Vector3 target{lx + targetPos.x, ly + targetPos.y, lz + targetPos.z};
    // 0x51AC70: at least minHorizontal away on the ground plane.
    float dx = target.x - cam.x;
    float dy = target.y - cam.y;
    const float flat = std::sqrt(dy * dy + dx * dx);
    const float inv = kOne / flat;
    dx = dx * inv;
    dy = dy * inv;
    if (flat < h.minHorizontal) {
        cam.x = target.x - dx * h.minHorizontal;
        cam.y = target.y - dy * h.minHorizontal;
    }
    // 0x51ACDA: zoom in at the start unless skipped.
    float fov = h.fovNarrow;
    if (t < h.zoomInTime && !h.skipZoomIn) {
        const float ease = Ease(kOne / h.zoomInTime * t);
        fov = (h.fovNarrow - h.fovWide) * ease + h.fovWide;
    }
    // 0x51AD2F: wider when far.
    const float ddx = cam.x - target.x, ddy = cam.y - target.y, ddz = cam.z - target.z;
    const float dist = std::sqrt(ddz * ddz + ddy * ddy + ddx * ddx);
    float extra = 0.f;
    if (dist > h.zoomOutStart) {
        const float u = Clamp01((dist - h.zoomOutStart) / (h.zoomOutEnd - h.zoomOutStart));
        extra = Ease(u) * h.zoomOutFov;
    }
    fov = fov - extra;
    const float roll = t * h.roll;
    // 0x51ADED: the camera sphere against the world freezes the position and blends to it.
    bool blend = h.positionFrozen;
    if (!blend && world.SphereTouchesBuildingsOrVehicles(cam, kHeliSphereRadius)) {
        blend = true;
    }
    if (blend) {
        std::int32_t left;
        if (!h.positionFrozen) {
            dw.heliFrozenPos = cam;
            h.positionFrozen = true;
            left = 100;
        } else {
            left = dw.heliSphereFramesLeft;
        }
        dw.heliSphereFramesLeft = left - 1;
        if (left < 0) {
            dw.exitCam[20] = true;
            return false;
        }
        const Vector3& f = dw.heliFrozenPos;
        const float bx = (cam.x - f.x) * kHeliFreezeBlend;
        const float by = (cam.y - f.y) * kHeliFreezeBlend;
        const float bz = (cam.z - f.z) * kHeliFreezeBlend;
        cam = {bx + f.x, by + f.y, bz + f.z};
    }
    // 0x51AEF7: the target's line to the camera; blocked too long freezes the target.
    if (!h.targetFrozen) {
        const bool clear = !world.LineHitsBuildingsOrVehicles(target, cam);
        if (!clear) {
            h.blocked = true;
            if (!h.zoomingOut && h.clearFrames < h.blockedFrames / 4) {
                h.zoomFromFov = fov;
                h.zoomingOut = true;
                h.zoomStartMs = now;
                h.zoomEndMs = static_cast<std::uint32_t>(h.zoomDurationMs) + now;
            }
            const std::int32_t frames = h.clearFrames;
            h.clearFrames = frames - 1;
            if (frames == 0) {
                h.frozenTarget = target;
                h.targetFrozen = true;
            }
        } else {
            h.clearFrames = h.clearFrames + 1;
            if (h.clearFrames > h.blockedFrames) {
                h.clearFrames = h.blockedFrames;
            }
        }
    } else {
        target = h.frozenTarget;
        const std::int32_t frames = h.frozenFramesLeft;
        h.frozenFramesLeft = frames - 1;
        if (frames == 0) {
            dw.exitCam[20] = true;
            return false;
        }
    }
    // 0x51B004: zoom out from three quarters of the scene.
    if (!h.zoomingOut && !(t < h.zoomOutAt)) {
        h.zoomFromFov = fov;
        h.zoomingOut = true;
        h.zoomStartMs = now;
        h.zoomEndMs = static_cast<std::uint32_t>(h.zoomDurationMs) + now;
    }
    if (h.zoomingOut) {
        const double start = static_cast<double>(static_cast<std::int32_t>(h.zoomStartMs));
        const float elapsed = ToFloat(static_cast<double>(static_cast<std::int32_t>(now)) - start);
        const float length = ToFloat(static_cast<double>(static_cast<std::int32_t>(h.zoomEndMs)) - start);
        const float u = elapsed / length;
        fov = (h.fovWide - h.zoomFromFov) * Ease(Clamp01(u)) + h.zoomFromFov;
    }
    if (IsTimeToExitDwCineyCamMode(dw, 20, cam, target, now)) {
        // 0x51AB41: the scene ends without the settings' reset.
        dw.exitCam[20] = true;
        return false;
    }
    FinaliseDwCineyCams(s, in, cam, target, roll, fov, kOne, random);
    return true;
}

bool ProcessDwLampPostCam(ObbeCameraState& s, std::int32_t obbeMode, const ObbeCameraInputs& in,
                          ObbeCameraWorld& world, CrtRandom& random) {
    DwCineyCamState& dw = s.dw;
    // m_bUseNearClipScript (0xB6F059) off first.
    s.view.useNearClipScript = false;
    if (!in.targetIsVehicle) {
        return false;
    }
    const bool camMan = obbeMode == obbe_mode::CamMan;
    const std::int32_t camMode = camMan ? 0x39 : 0x3A;
    const std::int32_t exitId = camMan ? 21 : 22;
    const bool sameScene = dw.currentMode == camMode && !(dw.lastFrameProcessed < in.frameCounter - 1);
    if (!sameScene) {
        // 0x51B1F2 / 0x51B96E: a new scene (10000 ms, 0x8CCBAC; 5000 ms, 0x8CCBB0).
        dw.currentMode = camMode;
        dw.sceneEndMs = (camMan ? 10000u : 5000u) + in.timeMs;
        dw.exitCam[exitId] = false;
        dw.sceneStartMs = in.timeMs;
        dw.shaker.Reset(random);
        // The search ahead of the target: CamMan within 50 (0x8CCD54) of P + F * 50; Birdy within 50
        // (0x8CCD70) of P + F * 50 * 2 (0x8CCD6C), its second search behind needs a post ahead first.
        const Vector3& p = in.targetPosition;
        const Vector3& f = in.targetForward;
        const float radius = Bits(0x42480000);
        const float ahead = camMan ? radius : radius * Bits(0x40000000);
        const bool found = world.AnyLampPostInRange({f.x * ahead + p.x, f.y * ahead + p.y, f.z * ahead + p.z}, radius);
        if (found) {
            // The cameras between lamp posts are not ported: the scene ends as without a post.
            dw.lampPostPathSkipped = true;
        }
        dw.exitCam[exitId] = true;
        return false;
    }
    // The continuation (no state changes before IsTimeToExitThisDWCineyCamMode): a scene that never
    // started has its exit flag set.
    return false;
}

void ProcessFixedCam(ObbeCameraView& view, const Vector3& target) {
    // CCam::Process_Fixed (0x51D470) without the script cone cast (0xB6EC2C) and the train FOV.
    view.source = view.fixedSource;
    view.front = {target.x - view.source.x, target.y - view.source.y, target.z - view.source.z};
    Normalise(view.front);
    // GetVectorsReadyForRW (0x509CE0).
    Normalise(view.front);
    if (view.front.x == 0.f && view.front.y == 0.f) {
        view.front.x = Bits(0x38D1B717);
        view.front.y = Bits(0x38D1B717);
    }
    Vector3 right = Cross(view.front, {0.f, 0.f, 1.f});
    Normalise(right);
    view.up = Cross(right, view.front);
    // 0x51D507: up from the fixed mode's offset.
    view.up = {0.f + view.fixedUpOffset.x, view.fixedUpOffset.y + 0.f, view.fixedUpOffset.z + 1.f};
    Normalise(view.up);
    right = Cross(view.front, view.up);
    Normalise(right);
    view.up = Cross(right, view.front);
    view.fov = 70.f;
    view.viewValid = true;
}

bool ObbeIsItTimeForNewcam(ObbeCameraState& s, std::int32_t mode, std::uint32_t timeStarted,
                           const ObbeCameraInputs& in, ObbeCameraWorld& world, CrtRandom& random) {
    if (mode < 0) {
        return true;
    }
    const float elapsed = Elapsed(in.timeMs, timeStarted);
    if (elapsed > kElapsedMax) {
        return true;
    }
    // 0x51D7BA: a flick of the right stick past 96 after it was within 32 picks the next camera.
    const float stick = std::fabs(static_cast<float>(in.rightStickX));
    if (!(stick > kStickCentre)) {
        s.stickCentred = true;
    } else if (stick > kStickFlick && s.stickCentred) {
        s.direction = static_cast<float>(in.rightStickX) > 0.f ? 1 : -1;
        s.stickCentred = false;
        return true;
    }
    const Vector3& p = in.playerCoors;
    const Vector3& v = in.playerSpeed;
    const Vector3& fixed = s.view.fixedSource;
    switch (mode) {
    case obbe_mode::Fixed1: {
        if (elapsed > kFixedSceneMax || BoatRefuses(in) || !world.LineOfSightClear(p, fixed)) {
            return true;
        }
        const Vector3 d = FlatDiff(p, fixed);
        if (Magnitude(d) > Bits(0x42200000) && (d.y * v.y + v.z * 0.f) + d.x * v.x > 0.f) {
            return true;
        }
        return Magnitude(d) < Bits(0x40900000);
    }
    case obbe_mode::Fixed2: {
        if (elapsed > kFixedSceneMax || BoatRefuses(in) || !world.LineOfSightClear(p, fixed)) {
            return true;
        }
        const Vector3 d = FlatDiff(p, fixed);
        if (Magnitude(d) < Bits(0x40000000)) {
            float clip = Magnitude(d) * kHalf;
            if (!(clip >= Bits(0x3D4CCCCD))) {
                clip = Bits(0x3D4CCCCD);
            }
            s.view.nearClipScript = clip;
            s.view.useNearClipScript = true;
        }
        if (Magnitude(d) > Bits(0x41E80000) && (d.y * v.y + v.z * 0.f) + d.x * v.x > 0.f) {
            return true;
        }
        if (Magnitude(d) < Bits(0x40000000)) {
            return true;
        }
        SetNearClip(s, kNearClip);
        return false;
    }
    case obbe_mode::Fixed3: {
        if (elapsed > kFixedSceneMax || !world.LineOfSightClear(p, fixed)) {
            return true;
        }
        const Vector3 d = FlatDiff(p, fixed);
        if (Magnitude(d) > Bits(0x42400000) && (d.y * v.y + d.x * v.x) + v.z * 0.f > 0.f) {
            return true;
        }
        SetNearClip(s, kNearClip);
        return false;
    }
    case obbe_mode::Fixed5: {
        if (elapsed > kFixedSceneMax || BoatRefuses(in) || !world.LineOfSightClear(p, fixed)) {
            return true;
        }
        const Vector3 d = FlatDiff(p, fixed);
        if (!(Magnitude(d) > Bits(0x42180000))) {
            return false;
        }
        return (d.y * v.y + v.z * 0.f) + d.x * v.x > 0.f;
    }
    case obbe_mode::FirstPerson:
        return in.timeMs > timeStarted + 3000u;
    case obbe_mode::CopCarString:
        if (!(in.timeMs > timeStarted + 2000u)) {
            return false;
        }
        return !world.PlayerVehicleOnScreen();
    case obbe_mode::CopCarWheel:
        if (elapsed > kFixedSceneMax || BoatRefuses(in) || !world.LineOfSightClear(in.targetPosition, s.view.source)) {
            return true;
        }
        if (in.timeMs > timeStarted + 1000u) {
            return true;
        }
        s.view.nearClipScript = Bits(0x3F19999A);
        s.view.useNearClipScript = true;
        return false;
    case obbe_mode::HeliChase:
        return !ProcessDwHeliChaseCam(s, in, world, random);
    case obbe_mode::CamMan:
    case obbe_mode::Birdy:
        return !ProcessDwLampPostCam(s, mode, in, world, random);
    default:
        return false;
    }
}

bool ObbeTryToStartNewCamMode(ObbeCameraState& s, std::int32_t mode, const ObbeCameraInputs& in,
                              ObbeCameraWorld& world, CrtRandom& random) {
    const Vector3& p = in.playerCoors;
    Vector3 speed;
    switch (mode) {
    case obbe_mode::Fixed1: {
        Vector3 c = AheadOfPlayer(in, Bits(0x41A00000), Bits(0x40400000), Bits(0xC0400000), 0.f, speed);
        if (BoatRefuses(in)) {
            return false;
        }
        PlaceOnGround(world, c, Bits(0x3FC00000));
        if (!world.LineOfSightClear(p, c)) {
            return false;
        }
        const Vector3 d = FlatDiff(p, c);
        const Vector3& v = in.playerSpeed;
        if (Magnitude(d) > Bits(0x42200000) && (d.y * v.y + d.x * v.x) + v.z * 0.f > 0.f) {
            return false;
        }
        if (Magnitude(d) < Bits(0x40900000)) {
            return false;
        }
        SetFixed(s, c);
        TakeControl(s, obbe_cam_mode::Fixed, -1);
        return !CameraUnderWater(s, world);
    }
    case obbe_mode::Fixed2: {
        if (BoatRefuses(in)) {
            return false;
        }
        Vector3 c = AheadOfPlayer(in, Bits(0x41800000), Bits(0x40200000), Bits(0xC0200000), 0.f, speed);
        PlaceOnGround(world, c, kHalf);
        if (!world.LineOfSightClear(p, c)) {
            return false;
        }
        const Vector3 d = FlatDiff(p, c);
        const Vector3& v = in.playerSpeed;
        if (Magnitude(d) > Bits(0x41E80000) && (d.y * v.y + v.z * 0.f) + d.x * v.x > 0.f) {
            return false;
        }
        if (Magnitude(d) < Bits(0x40000000)) {
            return false;
        }
        SetFixed(s, c);
        TakeControl(s, obbe_cam_mode::Fixed, -1);
        SetNearClip(s, kNearClip);
        return !CameraUnderWater(s, world);
    }
    case obbe_mode::Fixed3: {
        const Vector3 c = AheadOfPlayer(in, Bits(0x41F00000), Bits(0x41000000), Bits(0xC1000000), Bits(0x41800000), speed);
        if (!world.LineOfSightClear(p, c)) {
            return false;
        }
        SetFixed(s, c);
        TakeControl(s, obbe_cam_mode::Fixed, -1);
        if (CameraUnderWater(s, world)) {
            return false;
        }
        SetNearClip(s, kNearClip);
        return true;
    }
    case obbe_mode::Fixed5: {
        Vector3 c = AheadOfPlayer(in, Bits(0x41F00000), Bits(0xC0C00000), Bits(0x40C00000), 0.f, speed);
        PlaceOnGround(world, c, Bits(0x40600000));
        if (!world.LineOfSightClear(p, c)) {
            return false;
        }
        SetFixed(s, c);
        TakeControl(s, obbe_cam_mode::Fixed, -1);
        return !CameraUnderWater(s, world);
    }
    case obbe_mode::FirstPerson:
        TakeControl(s, obbe_cam_mode::FirstPerson, -1);
        return true;
    case obbe_mode::CopCarString:
    case obbe_mode::CopCarWheel: {
        if (in.wantedLevel < 1 || !in.inVehicle) {
            return false;
        }
        if (BoatRefuses(in)) {
            return false;
        }
        if (!in.vehicles) {
            return false;
        }
        const std::vector<ObbeVehicle>& pool = *in.vehicles;
        for (std::size_t i = pool.size(); i-- > 0;) {
            const ObbeVehicle& cop = pool[i];
            if (!cop.automobile || cop.playerVehicle || !cop.lawEnforcer) {
                continue;
            }
            if (mode == obbe_mode::CopCarString && !cop.aiDriven) {
                continue;
            }
            const float dx = cop.position.x - p.x;
            const float dy = cop.position.y - p.y;
            const Vector3 d{p.x - cop.position.x, p.y - cop.position.y, p.z - cop.position.z};
            if (!(Magnitude(d) < Bits(0x41F00000))) {
                continue;
            }
            const Vector3& pf = in.vehicleForward;
            if (!(dy * pf.y + dx * pf.x < 0.f)) {
                continue;
            }
            if (!(pf.y * cop.forward.y + pf.x * cop.forward.x > Bits(0x3F4CCCCD))) {
                continue;
            }
            if (mode == obbe_mode::CopCarString) {
                TakeControl(s, obbe_cam_mode::CamOnAString, cop.id);
            } else {
                // 0x51F2C4: the wheel point (-1.4, -2.3, 0.3) through Multiply3x3 (0x59C790), then
                // the position added (0x411A00).
                const Vector3 o{Bits(0xBFB33333), Bits(0xC0133333), Bits(0x3E99999A)};
                Vector3 wheel{(cop.up.x * o.z + cop.forward.x * o.y) + cop.right.x * o.x,
                              (cop.up.y * o.z + cop.right.y * o.x) + cop.forward.y * o.y,
                              (cop.up.z * o.z + cop.right.z * o.x) + cop.forward.z * o.y};
                wheel = {wheel.x + cop.position.x, wheel.y + cop.position.y, wheel.z + cop.position.z};
                if (!world.LineOfSightClear(cop.position, wheel)) {
                    return false;
                }
                TakeControl(s, obbe_cam_mode::WheelCam, cop.id);
            }
            if (!CameraUnderWater(s, world)) {
                return true;
            }
        }
        return false;
    }
    case obbe_mode::HeliChase:
        if (!ProcessDwHeliChaseCam(s, in, world, random)) {
            return false;
        }
        TakeControl(s, obbe_cam_mode::DwHeliChase, -1);
        return !CameraUnderWater(s, world);
    case obbe_mode::CamMan:
    case obbe_mode::Birdy:
        // 0x51FFD7 / 0x51FFFF: the lamp post cameras start only with a post near (not ported beyond).
        if (!ProcessDwLampPostCam(s, mode, in, world, random)) {
            return false;
        }
        TakeControl(s, mode == obbe_mode::CamMan ? obbe_cam_mode::DwCamMan : obbe_cam_mode::DwBirdy, -1);
        return !CameraUnderWater(s, world);
    default:
        return false;
    }
}

void ProcessObbeCinemaCameraCar(ObbeCameraState& s, const ObbeCameraInputs& in, ObbeCameraWorld& world,
                                CrtRandom& random) {
    s.helpMessage = false;
    s.view.nearClipSet = false;
    // The active CCam's m_vecSource before this frame's CamControl.
    s.view.source = in.cameraSource;
    std::int32_t tries = 0;
    bool step = true;
    if (!s.processedAny) {
        // 0x5267D5: a fresh start shows "CINCAM" twice per game.
        s.index = -1;
        if (s.helpMessagesLeft > 0 && !in.cinemaCameraScript) {
            s.helpMessagesLeft = static_cast<std::int8_t>(s.helpMessagesLeft - 1);
            s.helpMessage = true;
        }
    } else if (!ObbeIsItTimeForNewcam(s, kObbeCarModes[s.index], s.timeStarted, in, world, random)) {
        step = false;
    }
    if (step) {
        auto next = [&]() {
            std::int32_t index = (s.direction + s.index) % 11;
            if (index < 0) {
                index = 10;
            } else if (index > 10) {
                index = 0;
            }
            s.index = index;
        };
        next();
        bool started = ObbeTryToStartNewCamMode(s, kObbeCarModes[s.index], in, world, random);
        while (!started && tries <= 11) {
            next();
            ++tries;
            started = ObbeTryToStartNewCamMode(s, kObbeCarModes[s.index], in, world, random);
        }
        s.timeStarted = in.timeMs;
        if (tries >= 11) {
            s.index = 11;
            ObbeTryToStartNewCamMode(s, kObbeCarModes[11], in, world, random);
        }
    }
    s.modeIndexForCar = s.index;
    s.processedAny = true;
}

void DontProcessObbeCinemaCamera(ObbeCameraState& s) {
    s.processedAny = false;
    s.helpMessage = false;
    s.view.nearClipSet = false;
}

void ProcessObbeActiveCam(ObbeCameraState& s, const ObbeCameraInputs& in, ObbeCameraWorld& world, CrtRandom& random) {
    switch (s.view.camMode) {
    case obbe_cam_mode::Fixed:
        ProcessFixedCam(s.view, in.targetPosition);
        break;
    case obbe_cam_mode::DwHeliChase:
        // CCam::Process 0x527BEF: the DW camera runs a second time this frame.
        ProcessDwHeliChaseCam(s, in, world, random);
        break;
    default:
        s.view.viewValid = false;
        break;
    }
}

}
