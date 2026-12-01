#include "FollowCamera.h"

#include "FollowCameraMath.h"

#include <cmath>

// CCam::Process_FollowPed_SA (0x522D40 .. 0x5245A6) from the gta_sa.exe 1.0 US disassembly.
// Comments give the addresses of the blocks; see FollowCameraMath.h for the rounding.
namespace sa {
using namespace follow_camera;

namespace {

// The ped's heading from its matrix: atan2(-forward.x, forward.y) - pi/2.
float HeadingMinusHalfPi(const FollowCameraPed& ped) {
    return ToFloat(Atan2(-ped.forward.x, ped.forward.y) - static_cast<double>(kHalfPi));
}

// -asin(clamp(groundNormal . forward, -1, 1)), the slope pitch of a standing ped (unrounded).
double SlopePitch(const FollowCameraPed& ped) {
    // DotProduct (0x40FDB0): z, then y, then x.
    float dot = ped.groundNormal.z * ped.forward.z + ped.groundNormal.y * ped.forward.y
        + ped.groundNormal.x * ped.forward.x;
    if (-1.f > dot) {
        dot = -1.f;
    } else if (1.f < dot) {
        dot = 1.f;
    }
    return -Asin(dot);
}

// x * x + y * y + z * z in the order of the fld z, y, x sequences.
float SquaredXyz(const Vector3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

// The x87 clamp of value to [-limit, limit]: above first, then below.
float ClampSymmetric(float value, float limit) {
    if (value > limit) {
        return limit;
    }
    if (value < -limit) {
        return -limit;
    }
    return value;
}

// front = (-cos(beta) cos(alpha), -sin(beta) cos(alpha), sin(alpha)) with unrounded cosines.
Vector3 FrontFromAngles(float alpha, float beta) {
    const double cosAlpha = std::cos(static_cast<double>(alpha));
    return {ToFloat(-(std::cos(static_cast<double>(beta)) * cosAlpha)),
            ToFloat(-(std::sin(static_cast<double>(beta)) * cosAlpha)), ToFloat(std::sin(static_cast<double>(alpha)))};
}

}

void FollowCamera::RestoreFollowPed(const FollowPedSnapshot& snapshot, const Vector3& pedPosition, bool interior) {
    auto& s = state_;
    const int area = interior ? 1 : 0;
    const PedCameraSettings& cfg = kPedCameraSettings[area];
    s.resetStatics = false;
    s.directionWasLooking = 3;
    s.cameraDirection = 3;
    s.camDirectlyBehind = false;
    s.camDirectlyInFront = false;
    s.forceBehind = false;
    s.fov = snapshot.fov;
    s.source = snapshot.source;
    s.front = snapshot.front;
    if (snapshot.hasAngles) {
        s.alpha = snapshot.alpha;
        s.alphaSpeed = snapshot.alphaSpeed;
        s.beta = snapshot.beta;
        s.betaSpeed = snapshot.betaSpeed;
    } else {
        // front = (-cos beta cos alpha, -sin beta cos alpha, sin alpha).
        float frontZ = snapshot.front.z;
        frontZ = frontZ > 1.f ? 1.f : frontZ < -1.f ? -1.f : frontZ;
        s.alpha = ToFloat(std::asin(static_cast<double>(frontZ)));
        s.beta = ToFloat(Atan2(-snapshot.front.y, -snapshot.front.x));
        s.alphaSpeed = 0.f;
        s.betaSpeed = 0.f;
    }
    s.lastAlpha = s.alpha;
    s.lastBeta = s.beta;
    // Without a recorded zoom the snapshot's defaults are a camera rested at zoom 2 with
    // nothing in the way.
    s.pedZoom = snapshot.pedZoom;
    s.pedZoomSmoothed = snapshot.pedZoomSmoothed;
    s.curDistForCam = snapshot.curDistForCam;
    UpdatePedZoom(0, 0.f); // the base for the zoom, the smoothed value kept
    s.colVarsIndex = static_cast<std::uint8_t>(s.pedZoom + (area == 0 ? 3u : 6u));
    s.colLastSourceSet = true;
    s.colLastSource = snapshot.source;
    // CCam::Process's smoothed target for pad control (not used with the mouse): where it
    // rests for a ped that stands.
    s.previousTarget = pedPosition;
    s.previousTargetSpeed = {};
    s.duckCamMotionFactor = snapshot.duckCamMotionFactor;
    float heightOffset = cfg.heightOffset;
    if (s.pedZoom == 1) {
        heightOffset = heightOffset + s.zoomOneZExtra;
    } else if (s.pedZoom == 2) {
        heightOffset = heightOffset + (area == 1 ? s.zoomTwoInteriorZExtra : s.zoomTwoZExtra);
    } else if (s.pedZoom == 3) {
        heightOffset = heightOffset + s.zoomThreeZExtra;
    }
    const float distance = s.pedZoomSmoothed + cfg.distanceOffset;
    s.lastDistance = snapshot.hasHistory ? snapshot.lastDistance : distance;
    if (snapshot.hasHistory) {
        s.targetHistory[0] = snapshot.history0;
        s.targetHistory[1] = snapshot.history1;
    } else {
        const Vector3 target{pedPosition.x, pedPosition.y, pedPosition.z + cfg.targetZOffset};
        const float historyDistance = distance > cfg.minHistoryDistance ? distance : cfg.minHistoryDistance;
        // A camera that has come closer (the ped walked at it, 0x523426) keeps the shorter
        // distance while it rests: history 1 is written at the distance used. The recorded
        // source tells it, as long as nothing pushed the camera in.
        const Vector3 offset{snapshot.source.x - target.x, snapshot.source.y - target.y, snapshot.source.z - target.z};
        const float recorded = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
        const float used = recorded < distance && recorded > cfg.minLagDistance ? recorded : distance;
        const Vector3 look = FrontFromAngles(s.alpha + heightOffset, s.beta);
        s.targetHistory[0] = {target.x - look.x * historyDistance, target.y - look.y * historyDistance,
                              target.z - look.z * historyDistance};
        s.targetHistory[1] = {target.x - look.x * used, target.y - look.y * used, target.z - look.z * used};
    }
}

void FollowCamera::ProcessFollowPed(const PadInput& pad, const FollowCameraPed& ped, Vector3 target,
                                    const FollowCameraInputs& in, CameraCollisionWorld* world,
                                    FollowCameraTaskHooks* hooks, bool scriptCall, FollowCameraOutputs& out) {
    auto& s = state_;
    const float step = in.timeStep;
    const int area = in.interior ? 1 : 0;
    const PedCameraSettings& cfg = kPedCameraSettings[area];

    // 0x522DC9: the wanted distance; zooming out lifts the lag floor to it.
    float zoomAdd = cfg.distanceOffset;
    if (!ped.isStanding && s.pedZoom == 3 && ped.usingParachute) {
        zoomAdd = zoomAdd + zoomAdd;
    }
    float distance = s.pedZoomSmoothed + zoomAdd;
    float lagFloor = cfg.minLagDistance;
    if (distance > s.lastDistance) {
        lagFloor = distance;
    }
    s.lastDistance = distance;
    float heightOffset = cfg.heightOffset;
    if (s.pedZoom == 1) {
        heightOffset = heightOffset + s.zoomOneZExtra;
    } else if (s.pedZoom == 2) {
        heightOffset = heightOffset + (area == 1 ? s.zoomTwoInteriorZExtra : s.zoomTwoZExtra);
    } else if (s.pedZoom == 3) {
        heightOffset = heightOffset + s.zoomThreeZExtra;
    }

    // 0x522EA9: swimming and jet pack factors.
    float swimFactor = 0.f;
    float pitchFactor = 0.f;
    if (ped.swimming) {
        swimFactor = 1.f;
        if (ped.swimState != 4) {
            pitchFactor = 0.5f;
        }
    } else if (ped.jetPack) {
        swimFactor = 0.5f;
        if (!ped.isStanding) {
            pitchFactor = 3.f;
        }
    }

    // 0x522F12: the field of view returns to 70 degrees by one degree per step, and snaps
    // to it within a step.
    if (!in.transitionState) {
        if (s.resetStatics) {
            s.fov = 70.f;
        } else {
            const float fovStep = step * 1.f;
            const float raised = fovStep + s.fov;
            if (70.f > raised) {
                s.fov = raised;
            } else {
                const float lowered = s.fov - fovStep;
                s.fov = 70.f < lowered ? lowered : 70.f;
            }
        }
    }
    target.z = target.z + cfg.targetZOffset;
    const float historyDistance = distance > cfg.minHistoryDistance ? distance : cfg.minHistoryDistance;

    // 0x522FAD: a reset (or a script call) places the camera behind the ped.
    const bool reset = s.resetStatics || s.camDirectlyBehind || s.camDirectlyInFront || scriptCall;
    if (!reset) {
        // 0x522FE1: on a train the history moves with it.
        if (ped.hasStandingOnEntity && ped.standingOnTrain) {
            const float speed = Magnitude(ped.standingOnMoveSpeed);
            const float over = speed - Bits(0x3C23D70A); // 0.01
            const float numerator = 0.f > over ? 0.f : over;
            const float denominator = Bits(0x3C23D70A) > speed ? Bits(0x3C23D70A) : speed;
            const float ratio = numerator / denominator;
            const Vector3& v = ped.standingOnMoveSpeed;
            const Vector3 moved{step * (ratio * v.x), step * (ratio * v.y), step * (ratio * v.z)};
            for (auto& point : s.targetHistory) {
                point = {moved.x + point.x, moved.y + point.y, moved.z + point.z};
            }
        }
    } else {
        if (scriptCall) {
            // 0x5230F3.
            s.previousTarget = ped.position;
            s.previousTargetSpeed = {};
            target = ped.position;
            target.z = target.z + cfg.targetZOffset;
        }
        // 0x523185: CCamera::ResetDuckingSystem (0x50CEF0).
        s.duckCamMotionFactor = 0.f;
        s.duckAimCamMotionFactor = 0.f;
        if (ped.duckLowersCamera) {
            const bool moving = SquaredXyz(ped.moveSpeed) > Bits(0x358637BD); // 1e-6
            s.duckCamMotionFactor = moving ? Bits(0x3E99999A) - 0.5f : Bits(0x3E99999A) - 1.f;
            s.duckAimCamMotionFactor = Bits(0xBEB33333); // -0.35
        }
        s.rotating = false;
        s.forceBehind = false;
        s.collisionChecksOn = true;
        const bool turnBehind = !in.justCameOutOfGarage && !scriptCall;
        if (turnBehind) {
            const float heading = HeadingMinusHalfPi(ped);
            s.beta = s.camDirectlyInFront ? heading + kPi : heading;
        }
        s.betaSpeed = 0.f;
        s.alphaSpeed = 0.f;
        s.distance = 1000.f;
        if (distance == s.pedZoomBase) {
            s.pedZoomSmoothed = s.pedZoomTotal;
            distance = s.pedZoomTotal;
        }
        if (turnBehind) {
            s.alpha = 0.f;
            if (ped.isStanding) {
                s.alpha = ToFloat(SlopePitch(ped));
            }
        }
        // 0x5232A3: the history is placed along the current angles.
        const Vector3 front = FrontFromAngles(s.alpha, s.beta);
        s.front = front;
        s.targetHistory[0] = {target.x - historyDistance * front.x, target.y - historyDistance * front.y,
                              target.z - historyDistance * front.z};
        s.targetHistoryTime0 = in.timeInMilliseconds;
        s.targetHistory[1] = {target.x - distance * front.x, target.y - distance * front.y,
                              target.z - distance * front.z};
        s.historyPoints = 0;
        if (turnBehind) {
            s.alpha = -heightOffset;
        }
        if (ped.swimming && ped.swimState != 4) {
            s.alpha = Bits(0xBE860A92) + s.alpha; // -15 degrees
        } else if (ped.jetPack) {
            s.alpha = Bits(0xBEB2B8C3) + s.alpha; // -20 degrees
        }
        // CPad::ClearMouseHistory clears the mouse buttons only.
    }

    // 0x523426: the front towards the target and the lagging distance.
    s.front = {target.x - s.targetHistory[0].x, target.y - s.targetHistory[0].y, target.z - s.targetHistory[0].z};
    Normalise(s.front);
    {
        const Vector3 d{target.x - s.targetHistory[1].x, target.y - s.targetHistory[1].y,
                        target.z - s.targetHistory[1].z};
        const float actual = std::sqrt((d.x * d.x + d.z * d.z) + d.y * d.y);
        if (actual < distance && distance > cfg.minLagDistance) {
            distance = lagFloor > actual ? lagFloor : actual;
        }
    }

    // 0x5234EC: yaw of the front and of the ped, the ped's within half a turn of it.
    float frontBeta = ToFloat(Atan2(-s.front.x, s.front.y) - static_cast<double>(kHalfPi));
    if (frontBeta < -kPi) {
        frontBeta = frontBeta + kTwoPi;
    }
    float pedBeta = HeadingMinusHalfPi(ped);
    {
        const float diff = pedBeta - frontBeta;
        if (diff > kPi) {
            pedBeta = pedBeta - kTwoPi;
        } else if (diff < -kPi) {
            pedBeta = pedBeta + kTwoPi;
        }
    }

    // 0x52358F: the force-behind latch holds until the ped moves, the camera is behind it or
    // the camera stick moves.
    const std::int16_t aimLr = AimStick(pad, in.useMouse3rdPerson, ped.aimWithEitherStick, pad.newState.leftStickX,
                                        pad.newState.rightStickX);
    const std::int16_t aimUd = AimStick(pad, in.useMouse3rdPerson, ped.aimWithEitherStick, pad.newState.leftStickY,
                                        pad.newState.rightStickY);
    if (pad.GetForceCameraBehindPlayer()) {
        s.forceBehind = true;
    } else if (s.forceBehind) {
        if (SquaredXyz(ped.moveSpeed) > Bits(0x3A83126F) || std::fabs(pedBeta - frontBeta) < Bits(0x3C23D70A)
            || aimLr != 0 || aimUd != 0) {
            s.forceBehind = false;
        }
    }

    // 0x523614: turn the camera behind a moving ped (not when it runs at the camera).
    const float behindDiff = pedBeta - frontBeta;
    float rotateRate = 0.f;
    float rotateLimit = 0.f;
    float rotation = 0.f;
    if (std::fabs(behindDiff) < Bits(0x403DE44F) || s.forceBehind || !(swimFactor == 0.f)) {
        rotateRate = step * cfg.rotateRate;
        rotateLimit = step * cfg.rotateLimit;
        if (!s.forceBehind && swimFactor == 0.f) {
            float speed;
            if (ped.hasStandingOnEntity) {
                speed = Magnitude({ped.moveSpeed.x - ped.standingOnMoveSpeed.x, ped.moveSpeed.y - ped.standingOnMoveSpeed.y,
                                   ped.moveSpeed.z - ped.standingOnMoveSpeed.z});
            } else {
                speed = Magnitude(ped.moveSpeed);
            }
            const float scaled = speed * rotateRate;
            rotateRate = scaled > 1.f ? 1.f : scaled;
        } else {
            const float halved = rotateRate * 0.5f;
            rotateRate = 1.f < halved ? 1.f : halved;
            rotateLimit = 2.f * rotateLimit;
            if (!(swimFactor == 0.f)) {
                rotateRate = rotateRate * swimFactor;
                rotateLimit = rotateLimit * swimFactor;
            }
        }
        rotation = ClampSymmetric(behindDiff * rotateRate, rotateLimit);
    }
    float wantedBeta = frontBeta + rotation;
    if (s.beta + kPi < wantedBeta) {
        wantedBeta = wantedBeta - kTwoPi;
    } else if (s.beta - kPi > wantedBeta) {
        wantedBeta = wantedBeta + kTwoPi;
    }
    // 0x52381D: max(1, step); followRateFix (a deviation) divides by the step itself.
    const float betaFromTurn = (wantedBeta - s.beta) / (in.followRateFix ? step : (1.f > step ? 1.f : step));

    // 0x52384C: pitch of the front; a ped running at the camera limits it.
    float frontZ = s.front.z;
    if (1.f < frontZ) {
        frontZ = 1.f;
    } else if (-1.f > frontZ) {
        frontZ = -1.f;
    }
    float wantedAlpha = ToFloat(Asin(frontZ));
    {
        const float away = std::fabs(pedBeta - wantedBeta);
        if (away > kHalfPi && SquaredXyz(ped.moveSpeed) > Bits(0x3B03126F)) { // 0.002
            float k = (away - kHalfPi) * Bits(0x3F99999A) / (kPi - kHalfPi); // 1.2
            if (1.f < k) {
                k = 1.f;
            }
            const float limit = kHalfPi - (kHalfPi - Bits(0x3EB2B8C3)) * k;
            const double keep = Pow(Bits(0x3F666666), step); // 0.9^step
            if (wantedAlpha > limit) {
                wantedAlpha = ToFloat(1.0 - keep) * limit + ToFloat(keep * static_cast<double>(wantedAlpha));
            } else if (-limit > wantedAlpha) {
                wantedAlpha = ToFloat(static_cast<double>(wantedAlpha) * keep) - ToFloat(1.0 - keep) * limit;
            }
        }
    }

    // 0x5239B7: swimming, a jet pack or a forced turn behind a standing ped pulls the pitch.
    float pitchPull = 0.f;
    if (!(pitchFactor == 0.f) || (s.forceBehind && ped.isStanding)) {
        double pitchTarget = 0.0;
        if (ped.jetPack) {
            pitchTarget = Bits(0xBEB2B8C3);
        } else if (ped.swimming) {
            pitchTarget = Bits(0xBE860A92);
        } else if (ped.isStanding) {
            pitchTarget = SlopePitch(ped);
        }
        float rate = 1.f * rotateRate;
        if (1.f < rate) {
            rate = 1.f;
        }
        float limit = 4.f * rotateLimit;
        if (!(pitchFactor == 0.f)) {
            rate = rate * pitchFactor;
            limit = limit * pitchFactor;
        }
        pitchPull = ClampSymmetric(ToFloat(pitchTarget - static_cast<double>(wantedAlpha)) * rate, limit);
    }
    wantedAlpha = (wantedAlpha + pitchPull) - heightOffset;
    if (wantedAlpha > cfg.alphaMax) {
        wantedAlpha = cfg.alphaMax;
    } else if (wantedAlpha < -cfg.alphaMin) {
        wantedAlpha = -cfg.alphaMin;
    }
    const float alphaLimit = step * cfg.alphaStep;
    const float alphaBlend = ToFloat(1.0 - Pow(cfg.alphaBlend, step));
    const float autoAlpha = ClampSymmetric((wantedAlpha - s.alpha) * alphaBlend, alphaLimit);

    // 0x523BDD: the camera stick, scaled by the field of view.
    float stickLr = static_cast<float>(-static_cast<std::int32_t>(aimLr));
    float stickUd = static_cast<float>(aimUd);
    if (ped.useGunTurnsWithWalkStick) {
        const std::int16_t walk = pad.GetPedWalkLeftRight();
        if (std::fabs(stickLr) < std::fabs(static_cast<float>(walk))) {
            stickLr = static_cast<float>(-static_cast<std::int32_t>(walk));
        }
    }
    if ((stickUd != 0.f || stickLr != 0.f) && pad.GetPedWalkLeftRight() == 0 && pad.GetPedWalkUpDown() == 0) {
        // 0x523CF0: CJ looks where the camera looks.
        const Vector3& c = in.cameraForward;
        const Vector3& f = ped.forward;
        if ((c.x * f.x + c.z * f.z) + c.y * f.y > Bits(0x3E99999A)) {
            out.lookAtRequested = true;
            out.lookAtPoint = {ped.position.x + c.x * 5.f, ped.position.y + c.y * 5.f, ped.position.z + c.z * 5.f};
        }
    }
    const float fovScale = s.fov * Bits(0x3C4CCCCD); // 0.0125
    stickLr = std::fabs(stickLr) * (fovScale * Bits(0x3D924925)) * Bits(0x3BE56042) * Bits(0x3BE56042) * stickLr;
    stickUd = std::fabs(stickUd) * (fovScale * Bits(0x3D2F8AF9)) * Bits(0x3BE56042) * Bits(0x3BE56042) * stickUd;
    if (ped.climbing) {
        if (hooks) {
            hooks->ClimbCameraStickModifier(s.alpha, s.beta, stickUd, stickLr);
        }
    } else if (ped.enterCarAsDriver && hooks) {
        hooks->EnterCarAsDriverCameraStickModifier(distance, s.alpha, s.beta, stickUd, stickLr);
    }

    // 0x523EA0: yaw speed (the mouse turns directly).
    const float blend = ToFloat(Pow(cfg.betaBlend, step));
    const float speedLimit = cfg.betaSpeedLimit;
    const float betaInput = ClampSymmetric(stickLr + betaFromTurn, speedLimit);
    const float blendRest = 1.f - blend;
    s.betaSpeed = blend * s.betaSpeed + blendRest * betaInput;
    if (std::fabs(s.betaSpeed) < Bits(0x38D1B717)) {
        s.betaSpeed = 0.f;
    }
    const bool mouseLook = in.useMouse3rdPerson && pad.disablePlayerControls == 0;
    if (mouseLook) {
        const float turn = in.mouseX * -2.5f * (s.fov * Bits(0x3C4CCCCD)) * in.mouseAccelHorizontal;
        s.betaSpeed = 0.f;
        s.beta = turn + s.beta;
    } else {
        s.beta = step * s.betaSpeed + s.beta;
    }
    // CCam::ClipBeta (0x509C50).
    if (s.beta > kPi) {
        s.beta = s.beta - kTwoPi;
    } else if (s.beta < -kPi) {
        s.beta = s.beta + kTwoPi;
    }

    // 0x523F9C: pitch speed (its blend weights are the other way round).
    s.alphaSpeed = ClampSymmetric(blendRest * s.alphaSpeed + stickUd * blend, speedLimit);
    if (std::fabs(s.alphaSpeed) < Bits(0x38D1B717)) {
        s.alphaSpeed = 0.f;
    }
    wantedAlpha = step * s.alphaSpeed + wantedAlpha;
    float alphaChange;
    if (mouseLook) {
        alphaChange = in.mouseY * 2.5f * (s.fov * Bits(0x3C4CCCCD)) * in.mouseAccelHorizontal;
        const bool fadingOut = in.fading && in.fadeOut && in.fadeValue > 45;
        if (fadingOut || in.fadeValue > 200) {
            // 0x524090: the pitch returns to its rest while the screen is dark.
            const float rest = -heightOffset;
            if (rest - Bits(0x3D4CCCCD) > s.alpha) {
                alphaChange = Bits(0x3D4CCCCD);
            } else if (s.alpha < rest) {
                alphaChange = rest - s.alpha;
            } else if (rest + Bits(0x3D4CCCCD) < s.alpha) {
                alphaChange = Bits(0xBD4CCCCD);
            } else if (s.alpha > rest) {
                alphaChange = rest - s.alpha;
            } else {
                alphaChange = 0.f;
            }
        }
        s.alphaSpeed = 0.f;
    } else {
        alphaChange = autoAlpha;
    }
    s.alpha = alphaChange + s.alpha;
    if (s.alpha > cfg.alphaMax) {
        s.alpha = cfg.alphaMax;
        s.alphaSpeed = 0.f;
    } else if (-cfg.alphaMin > s.alpha) {
        s.alpha = -cfg.alphaMin;
        s.alphaSpeed = 0.f;
    }
    // 0x524187: changes below 0.0001 keep the last angles.
    if (std::fabs(s.lastAlpha - s.alpha) < Bits(0x38D1B717)) {
        s.alpha = s.lastAlpha;
    }
    s.lastAlpha = s.alpha;
    if (std::fabs(s.lastBeta - s.beta) < Bits(0x38D1B717)) {
        s.beta = s.lastBeta;
    }
    s.lastBeta = s.beta;

    // 0x5241CC: front, up and source.
    s.front = FrontFromAngles(s.alpha, s.beta);
    GetVectorsReadyForRW(s.front, s.up);
    s.camDirectlyBehind = false;
    s.camDirectlyInFront = false;
    s.source = {target.x - distance * s.front.x, target.y - distance * s.front.y, target.z - distance * s.front.z};
    s.source = {RoundCameraCoordinate(s.source.x, 4), RoundCameraCoordinate(s.source.y, 4),
                RoundCameraCoordinate(s.source.z, 4)};

    // 0x5242BB: the history for the next frame along the wanted pitch.
    {
        const float lookPitch = wantedAlpha + heightOffset;
        const float cosPitch = ToFloat(std::cos(static_cast<double>(lookPitch)));
        const double sinPitch = std::sin(static_cast<double>(lookPitch));
        const float x = ToFloat(-(std::cos(static_cast<double>(s.beta)) * cosPitch));
        const float y = ToFloat(-(std::sin(static_cast<double>(s.beta)) * cosPitch));
        s.targetHistory[0] = {target.x - x * historyDistance, target.y - y * historyDistance,
                              target.z - ToFloat(sinPitch * static_cast<double>(historyDistance))};
        const float z = ToFloat(sinPitch);
        s.targetHistory[1] = {target.x - x * distance, target.y - y * distance, target.z - z * distance};
    }

    // 0x5243B7: a forced turn with the right stick turns the ped with the camera.
    if (pad.GetForceCameraBehindPlayer() && pad.AimWeaponLeftRight() != 0) {
        float d = s.beta - (ped.currentRotation - kHalfPi);
        if (d > kPi) {
            d = d - kTwoPi;
        } else if (d < -kPi) {
            d = d + kTwoPi;
        }
        if (step * Bits(0x3DCCCCCD) > std::fabs(d)) {
            out.aimingRotationSet = true;
            out.aimingRotation = s.beta + kHalfPi;
        }
    }

    // 0x52442B: CCamera::HandleCameraMotionForDucking (0x50CFA0).
    {
        float duckTarget = 0.f;
        if (ped.duckLowersCamera) {
            duckTarget = SquaredXyz(ped.moveSpeed) > Bits(0x358637BD) ? Bits(0x3E99999A) - 0.5f
                                                                      : Bits(0x3E99999A) - 1.f;
        }
        s.duckCamMotionFactor = (duckTarget - s.duckCamMotionFactor) * (step * Bits(0x3DCCCCCD)) + s.duckCamMotionFactor;
        s.source.z = s.duckCamMotionFactor + s.source.z;
        target.z = s.duckCamMotionFactor + target.z;
    }
    s.targetCoorsForFudgeInter = target;
    s.source = {RoundCameraCoordinate(s.source.x, 4), RoundCameraCoordinate(s.source.y, 4),
                RoundCameraCoordinate(s.source.z, 4)};
    // CCamera::SetColVarsPed (0x50CC50).
    {
        const std::uint32_t index = s.pedZoom + (area == 0 ? 3u : 6u);
        if (index != s.colVarsIndex) {
            s.colVarsIndex = static_cast<std::uint8_t>(index);
            s.curDistForCam = 1.f;
        }
    }
    if (s.cameraDirection == 3) {
        // CameraGenericModeSpecialCases (the held object: the collision world's extra entity),
        // bCamCollideWith* = true (0x5244B4), CameraColDetAndReact, ImproveNearClip.
        out.collisionTested = true;
        if (world) {
            world->PedModeSpecialCases();
        }
        CameraColDetAndReact(s.source, target, step, world, out);
        ImproveNearClip(s.source, target, nullptr, &ped, out);
        s.source = {RoundCameraCoordinate(s.source.x, 4), RoundCameraCoordinate(s.source.y, 4),
                    RoundCameraCoordinate(s.source.z, 4)};
    }
    s.camDirectlyBehind = false;
    s.camDirectlyInFront = false;
    s.source = {RoundCameraCoordinate(s.source.x, 4), RoundCameraCoordinate(s.source.y, 4),
                RoundCameraCoordinate(s.source.z, 4)};
    GetVectorsReadyForRW(s.front, s.up);

    // 0x52452D: the idle camera may take over a still player outdoors.
    out.idleCamProcess = area == 0 && !in.scriptControlsCamera && ped.isStanding && !in.coopGame && !in.scriptOverride
        && SquaredXyz(ped.moveSpeed) <= Bits(0x38D1B717);
    s.resetStatics = false;
}

}
