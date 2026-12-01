#include "CameraTransition.h"

#include "FollowCameraMath.h"

#include <cmath>

// The camera transition of gta_sa.exe 1.0 US (see CameraTransition.h). Float operations round
// like x87 with the precision control at 24 bits; fcos, fsin and fpatan leave their results
// unrounded, so they stay double until the next operation (FollowCameraMath.h).
namespace sa {
using namespace follow_camera;

namespace {

constexpr float kThreeHalfPi = Bits(0x4096CBE4);       // 0x863AC4
constexpr float kMinDistanceFromTarget = Bits(0x3FA66666); // 0x8CCF20: 1.3 m in the ground plane
constexpr float kJustSwitchedTurn = Bits(0x3E99999A);  // 0x858C24: 0.3 rad
constexpr float kTransitionBetaOffset = Bits(0x40833FAF); // 0x8631DC
// The tunables StartTransition reads; nothing in the executable writes them.
constexpr std::uint32_t kAimWeaponDuration = 400;      // 0x8CCCBC
constexpr float kAimWeaponCatchUp = Bits(0x3F800000);  // 0x8CCCC0
constexpr float kAimWeaponStopMoving = 0.f;            // 0xB70044 (zero-initialised, only read)
constexpr std::uint32_t kSpecialFixedDuration = 1000;  // 0x8CCCC4
constexpr float kSpecialFixedCatchUp = Bits(0x3F4CCCCD);   // 0x8CCCC8
constexpr float kSpecialFixedStopMoving = Bits(0x3E4CCCCD); // 0x8CCCCC

// CGeneral::GetATanOfXY (0x53CC70): the angle of (x, y) in [0, 2 pi). A quadrant sum rounds
// once to float; the first octant's bare arc tangent comes back unrounded, hence the double
// (the same reading as CarAI.cpp's).
double GetATanOfXYWide(float x, float y) {
    if (x == 0.0f && y == 0.0f) {
        return 0.0;
    }
    const auto arc = [](float ratio) { return std::atan(static_cast<double>(ratio)); };
    const auto rounded = [](double value) { return static_cast<double>(static_cast<float>(value)); };
    const float ax = x < 0.0f ? -x : x, ay = y < 0.0f ? -y : y;
    if (ax < ay) {
        if (y > 0.0f) {
            return rounded(x > 0.0f ? double{kHalfPi} - arc(x / y) : arc(-1.0f / y * x) + double{kHalfPi});
        }
        return rounded(x > 0.0f ? arc(-1.0f / y * x) + double{kThreeHalfPi} : double{kThreeHalfPi} - arc(x / y));
    }
    if (y > 0.0f) {
        return x > 0.0f ? arc(y / x) : rounded(double{kPi} - arc(-1.0f / x * y));
    }
    return rounded(x > 0.0f ? double{kTwoPi} - arc(-1.0f / x * y) : arc(y / x) + double{kPi});
}

float GetATanOfXY(float x, float y) { return ToFloat(GetATanOfXYWide(x, y)); }

// CCam::WrapAngle (0x509BE0), and the same loops inline in CCamera::Process (0x52B9AF).
float WrapAngle(float angle) {
    while (angle >= kPi) {
        angle -= kTwoPi;
    }
    while (angle < -kPi) {
        angle += kTwoPi;
    }
    return angle;
}

// The angle of the camera's front in the ground plane, 0 for a vertical front (0x52B8A8).
float FrontAngle(const Vector3& front) {
    return front.x == 0.f && front.y == 0.f ? 0.f : GetATanOfXY(front.x, front.y);
}

// An unsigned 32-bit time as CCamera::Process loads it: fild of the signed value, plus 2^32
// (rounded to float) when the sign bit is set.
double TimeOperand(std::uint32_t value) {
    return value >= 0x80000000u ? static_cast<double>(static_cast<float>(value)) : static_cast<double>(value);
}

// 0.5 - cos(x * pi) * 0.5: the ease of both phases of the blend.
float Ease(float x) {
    const float angle = x * kPi;
    return 0.5f - ToFloat(std::cos(static_cast<double>(angle)) * 0.5);
}

Vector3 Scaled(float k, const Vector3& speed, const Vector3& start) {
    return {k * speed.x + start.x, k * speed.y + start.y, k * speed.z + start.z};
}

// from + (to - from) * k, component by component (0x40FE60, 0x40FEC0, 0x40FE30).
Vector3 Blend(const Vector3& from, const Vector3& to, float k) {
    return {from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k, from.z + (to.z - from.z) * k};
}

// Keeps the source at least 1.3 m from the target in the ground plane (0x52BD96, 0x52C0E6).
void KeepAwayFromTarget(Vector3& source, const Vector3& target) {
    const float dx = source.x - target.x;
    const float dy = source.y - target.y;
    if (std::sqrt(dx * dx + dy * dy) < kMinDistanceFromTarget) {
        const double angle = GetATanOfXYWide(dx, dy);
        source.x = ToFloat(std::cos(angle) * double{kMinDistanceFromTarget}) + target.x;
        source.y = ToFloat(std::sin(angle) * double{kMinDistanceFromTarget}) + target.y;
    }
}

// The camera frame from a front and an up (0x52BF32, 0x52C258): the top-down modes take a
// fixed right vector.
void RebuildUp(Vector3& front, Vector3& up, std::int16_t mode) {
    if (mode == cam_mode::TopDown || mode == cam_mode::TopDownPed) {
        Normalise(front);
        up = Cross(front, Vector3{-1.f, 0.f, 0.f});
    } else {
        Normalise(front);
        Normalise(up);
        Vector3 right = Cross(front, up);
        Normalise(right);
        up = Cross(right, front);
    }
    Normalise(up);
}

bool IsFirstPersonMode(std::int16_t mode) {
    using namespace cam_mode;
    return mode == Sniper || mode == RocketLauncher || mode == RocketLauncherHs || mode == M16FirstPerson ||
           mode == SniperRunabout || mode == RocketLauncherRunabout || mode == RocketLauncherRunaboutHs ||
           mode == M16FirstPersonRunabout || mode == FightCamRunabout || mode == HeliCannonFirstPerson ||
           mode == Camera || mode == FirstPersonRunabout;
}

}

CameraTransitionStartResult CameraTransition::StartTransition(const CameraTransitionStart& start) {
    using namespace cam_mode;
    auto& s = state_;
    CameraTransitionStartResult result;
    const std::int16_t oldMode = start.oldMode;
    const std::int16_t newMode = start.newMode;
    s.itsOkToLookJustAtThePlayer = false;
    s.useTransitionBeta = false;
    s.fractionInterToStopMoving = Bits(0x3E800000);
    s.fractionInterToStopCatchUp = Bits(0x3F400000);
    // 0x515236: leaving a first-person mode turns the ped to where the camera looked.
    if (IsFirstPersonMode(oldMode) && start.targetIsPed) {
        result.pedRotationSet = true;
        result.pedRotation = ToFloat(GetATanOfXYWide(start.cam.front.x, start.cam.front.y) - double{kHalfPi});
    }
    float horizontalAngle = start.horizontalAngle;
    // 0x5153A7: what the new mode wants from the old camera.
    switch (newMode) {
    case BehindCar:
    case BehindBoat:
        result.betaSpeedCleared = true;
        break;
    case FollowPed:
        if (start.justCameOutOfGarage) {
            horizontalAngle = ToFloat(GetATanOfXYWide(start.cam.front.x, start.cam.front.y) + double{kPi});
            result.transitionBetaSet = true;
            result.transitionBeta = 0.f;
        }
        if (start.targetJustCameOffTrain) {
            result.camDirectlyInFront = true;
        }
        if (oldMode == CamOnAString) {
            s.useTransitionBeta = true;
            // 0x5154CF: the executable wraps a constant zero and tests it against pi/2, so
            // the first offset is always the one added.
            result.transitionBetaSet = true;
            result.transitionBeta =
                ToFloat(GetATanOfXYWide(start.cam.front.x, start.cam.front.y) + double{kTransitionBetaOffset});
        }
        break;
    case Sniper:
    case RocketLauncher:
    case M16FirstPerson:
    case SniperRunabout:
    case RocketLauncherRunabout:
    case FirstPersonRunabout:
    case M16FirstPersonRunabout:
    case FightCamRunabout:
    case HeliCannonFirstPerson:
    case Camera:
    case RocketLauncherHs:
    case RocketLauncherRunaboutHs:
        horizontalAngle = ToFloat(Atan2(start.playerForward.x, start.playerForward.y));
        result.verticalAngleSet = true;
        result.verticalAngle = 0.f;
        break;
    case CamOnAString:
        if (start.lookingAtPlayer && !start.justCameOutOfGarage) {
            s.useTransitionBeta = true;
            result.transitionBetaSet = true;
            result.transitionBeta = GetATanOfXY(start.cam.front.x, start.cam.front.y);
        }
        break;
    case PedDeadBaby:
        result.verticalAngleSet = true;
        result.verticalAngle = Bits(0x3E860A92);
        break;
    default:
        break;
    }
    // 0x515603: every switch but the one between the ped and the car camera restarts the
    // camera, keeping its horizontal angle.
    result.camInit = !((oldMode == FollowPed && newMode == CamOnAString) ||
                       (oldMode == CamOnAString && newMode == FollowPed));
    result.horizontalAngle = horizontalAngle;
    if (result.camInit) {
        result.betaSpeedCleared = true; // CCam::Init
    }

    // 0x515675: the length and the shape of the flight by the pair of modes.
    constexpr std::uint32_t kDefaultDuration = 1350;
    bool shortTarget = false;
    s.transitionDuration = kDefaultDuration;
    const auto set = [&s](float stopMoving, float catchUp, std::uint32_t duration) {
        s.fractionInterToStopMoving = stopMoving;
        s.fractionInterToStopCatchUp = catchUp;
        s.transitionDuration = duration;
    };
    const auto fromFootModes = [&] {
        // 0x5157F0
        if (oldMode == SyphonCrimInFront || oldMode == FollowPed || oldMode == Syphon || oldMode == AimWeapon) {
            set(Bits(0x3DCCCCCD), Bits(0x3F666666), 350);
            shortTarget = true;
        } else {
            s.transitionDuration = kDefaultDuration;
        }
    };
    const auto pick = [&] {
        if (newMode == Syphon) {
            if (oldMode == SyphonCrimInFront) {
                s.transitionDuration = 1800;
                return;
            }
        } else if (newMode == CamOnAString &&
                   (oldMode == SyphonCrimInFront || oldMode == FollowPed || oldMode == Syphon ||
                    oldMode == SpecialFixedForSyphon || oldMode == AimWeapon)) {
            set(Bits(0x3DCCCCCD), Bits(0x3F666666), 750);
            return;
        }
        if (oldMode == SpecialFixedForSyphon) {
            set(kSpecialFixedStopMoving, kSpecialFixedCatchUp, kSpecialFixedDuration);
            return;
        }
        if (oldMode == Fixed) {
            s.fractionInterToStopMoving = Bits(0x3D4CCCCD);
            s.fractionInterToStopCatchUp = Bits(0x3F733333);
            return;
        }
        if (start.playerWasOnBike && newMode == FollowPed) {
            if (oldMode == CamOnAString) {
                set(Bits(0x3CA3D70A), Bits(0x3F7AE148), 800);
                return;
            }
            fromFootModes();
            return;
        }
        if ((newMode == CamOnAString || newMode == BehindBoat) &&
            (oldMode == SniperRunabout || oldMode == RocketLauncherRunabout || oldMode == RocketLauncherRunaboutHs ||
             oldMode == FirstPersonRunabout || oldMode == M16FirstPersonRunabout || oldMode == FightCamRunabout ||
             oldMode == Camera)) {
            set(0.f, 1.f, 1);
            return;
        }
        if (newMode == AimWeapon) {
            set(kAimWeaponStopMoving, kAimWeaponCatchUp, kAimWeaponDuration);
            shortTarget = true;
            return;
        }
        if (newMode == FollowPed || newMode == SyphonCrimInFront || newMode == Syphon ||
            newMode == SpecialFixedForSyphon) {
            fromFootModes();
            return;
        }
        s.transitionDuration = kDefaultDuration;
    };
    pick();

    // 0x515847: where the flight starts.
    s.transitionState = true;
    s.timeTransitionStart = start.timeInMilliseconds;
    s.transitionJustStarted = true;
    if (s.doingSpecialInterPolation) {
        s.startingSourceForInterPol = s.sourceDuringInter;
        s.startingTargetForInterPol = s.targetDuringInter;
        s.startingUpForInterPol = s.upDuringInter;
        s.startingAlphaForInterPol = s.alphaDuringInterPol;
        s.startingBetaForInterPol = s.betaDuringInterPol;
    } else {
        s.startingSourceForInterPol = start.cam.source;
        s.startingTargetForInterPol = start.cam.targetCoorsForFudgeInter;
        // CCam::Init has already put the camera's up back to (0, 0, 1).
        s.startingUpForInterPol = result.camInit ? Vector3{0.f, 0.f, 1.f} : start.cam.up;
        s.startingAlphaForInterPol = s.trueAlpha;
        s.startingBetaForInterPol = s.trueBeta;
    }
    s.startingFovForInterPol = start.cam.fov;
    s.sourceSpeedAtStartInter = s.sourceSpeedOverOneFrame;
    s.targetSpeedAtStartInter = s.targetSpeedOverOneFrame;
    s.upSpeedAtStartInter = s.upOverOneFrame;
    s.alphaSpeedAtStartInter = s.alphaSpeedOverOneFrame;
    s.betaSpeedAtStartInter = s.betaSpeedOverOneFrame;
    s.fovSpeedAtStartInter = s.fovSpeedOverOneFrame;
    if (start.lookingAtPlayer) {
        s.fractionInterToStopMovingTarget = 0.f;
        s.fractionInterToStopCatchUpTarget = 1.f;
        s.transitionDurationTargetCoors = shortTarget ? 350 : 600;
        return result;
    }
    if (start.scriptParametersSet) {
        s.fractionInterToStopMoving = start.scriptStopMoving;
        s.fractionInterToStopCatchUp = start.scriptCatchUp;
        s.transitionDuration = start.scriptTime;
    }
    s.transitionDurationTargetCoors = s.transitionDuration;
    s.fractionInterToStopMovingTarget = s.fractionInterToStopMoving;
    s.fractionInterToStopCatchUpTarget = s.fractionInterToStopCatchUp;
    return result;
}

void CameraTransition::StoreValuesDuringInterPol(const Vector3& source, const Vector3& target, const Vector3& up,
                                                 float fov) {
    auto& s = state_;
    s.sourceDuringInter = source;
    s.targetDuringInter = target;
    s.upDuringInter = up;
    s.fovDuringInter = fov;
    const float dx = source.x - target.x;
    const float dy = source.y - target.y;
    const float dz = source.z - target.z;
    s.betaDuringInterPol = GetATanOfXY(dx, dy);
    s.alphaDuringInterPol = GetATanOfXY(std::sqrt(dy * dy + dx * dx), dz);
}

void CameraTransition::KeepTrackOfTheSpeed(const Vector3& source, const Vector3& target, const Vector3& up,
                                           float alpha, float beta, float fov, bool justSwitched) {
    auto& s = state_;
    if ((s.speedGuard & 1) == 0) {
        s.previousSource = source;
        s.speedGuard |= 1;
    }
    if ((s.speedGuard & 2) == 0) {
        s.previousTarget = target;
        s.speedGuard |= 2;
    }
    if ((s.speedGuard & 4) == 0) {
        s.previousUp = up;
        s.speedGuard |= 4;
    }
    const float previousBeta = (s.speedGuard & 8) != 0 ? s.previousBeta : beta;
    s.speedGuard |= 8;
    if ((s.speedGuard & 0x10) == 0) {
        s.previousAlpha = alpha;
        s.speedGuard |= 0x10;
    }
    const float previousFov = (s.speedGuard & 0x20) != 0 ? s.previousFov : fov;
    s.speedGuard |= 0x20;
    if (justSwitched) {
        s.previousSource = source;
        s.previousTarget = target;
        s.previousUp = up;
    }
    s.sourceSpeedOverOneFrame = {source.x - s.previousSource.x, source.y - s.previousSource.y,
                                 source.z - s.previousSource.z};
    s.targetSpeedOverOneFrame = {target.x - s.previousTarget.x, target.y - s.previousTarget.y,
                                 target.z - s.previousTarget.z};
    s.upOverOneFrame = {up.x - s.previousUp.x, up.y - s.previousUp.y, up.z - s.previousUp.z};
    s.fovSpeedOverOneFrame = fov - previousFov;
    s.betaSpeedOverOneFrame = WrapAngle(beta - previousBeta);
    s.alphaSpeedOverOneFrame = WrapAngle(alpha - s.previousAlpha);
    s.previousSource = source;
    s.previousTarget = target;
    s.previousUp = up;
    s.previousBeta = beta;
    s.previousAlpha = alpha;
    s.previousFov = fov;
}

void CameraTransition::TrackCamera(const CameraTransitionCam& cam, bool justSwitched) {
    auto& s = state_;
    const float dx = cam.source.x - cam.targetCoorsForFudgeInter.x;
    const float dy = cam.source.y - cam.targetCoorsForFudgeInter.y;
    const float dz = cam.source.z - cam.targetCoorsForFudgeInter.z;
    s.trueBeta = GetATanOfXY(dx, dy);
    s.trueAlpha = GetATanOfXY(std::sqrt(dy * dy + dx * dx), dz);
    if (!s.transitionState) {
        KeepTrackOfTheSpeed(cam.source, cam.targetCoorsForFudgeInter, cam.up, s.trueAlpha, s.trueBeta, cam.fov,
                            justSwitched);
    }
}

CameraTransitionOutputs CameraTransition::Process(const CameraTransitionFrame& frame, CameraTransitionWorld* world) {
    auto& s = state_;
    CameraTransitionOutputs out;
    const CameraTransitionCam& cam = frame.cam;
    const float angleBefore = FrontAngle(frame.frontBefore);
    const float angleAfter = FrontAngle(cam.front);
    // 0x52B967: the flight is over once its time has passed.
    if (s.transitionState &&
        static_cast<std::uint32_t>(s.transitionDuration + s.timeTransitionStart) < frame.timeInMilliseconds) {
        s.transitionState = false;
        s.doingSpecialInterPolation = false;
        s.waitForInterpolToFinish = false;
    }
    // 0x52B9A7: a camera that turned more than 0.3 rad this frame has just switched.
    bool justSwitched = frame.justSwitched;
    if (std::fabs(WrapAngle(angleAfter - angleBefore)) > kJustSwitchedTurn) {
        justSwitched = true;
    }
    out.justSwitched = justSwitched;
    // 0x52BA06: a vehicle's side and rear views are not blended.
    const bool vehicleLook = frame.directionWasLooking != 3 && frame.targetIsVehicle;

    Vector3 source = cam.source, up = cam.up, front = cam.front;
    float fov = cam.fov;
    if (s.transitionState && !vehicleLook) {
        std::uint32_t elapsed = frame.timeInMilliseconds - s.timeTransitionStart;
        if (elapsed >= s.transitionDuration) {
            elapsed = s.transitionDuration;
        }
        const float fraction = ToFloat(TimeOperand(elapsed) / TimeOperand(s.transitionDuration));
        float targetFraction = ToFloat(TimeOperand(elapsed) / TimeOperand(s.transitionDurationTargetCoors));
        if (targetFraction < 0.f) {
            targetFraction = 0.f;
        } else if (targetFraction > 1.f) {
            targetFraction = 1.f;
        }

        // 0x52BB05: the point the camera looks at coasts on its old speed, then catches up
        // with the new camera's.
        Vector3 target{};
        bool haveTarget = false;
        const float stopTarget = s.fractionInterToStopMovingTarget;
        if (targetFraction <= stopTarget) {
            const float k = Ease(stopTarget == 0.f ? 0.f : (stopTarget - targetFraction) / stopTarget);
            target = Scaled(k, s.targetSpeedAtStartInter, s.startingTargetForInterPol);
            s.targetWhenInterPol = target;
            haveTarget = true;
        } else if (targetFraction > stopTarget) {
            const float k = Ease(s.fractionInterToStopCatchUpTarget == 0.f
                                     ? 1.f
                                     : (targetFraction - stopTarget) / s.fractionInterToStopCatchUpTarget);
            if (stopTarget == 0.f) {
                s.targetWhenInterPol = s.startingTargetForInterPol;
            }
            const Vector3& when = s.targetWhenInterPol;
            target = {(cam.targetCoorsForFudgeInter.x - when.x) * k + when.x,
                      (cam.targetCoorsForFudgeInter.y - when.y) * k + when.y,
                      (cam.targetCoorsForFudgeInter.z - when.z) * k + when.z};
            haveTarget = true;
        }

        // 0x52BCD9: the same two phases for the source, the up vector and the FOV.
        const float stopMoving = s.fractionInterToStopMoving;
        bool haveSource = false;
        if (!haveTarget) {
            // A zero duration divides zero by zero; the executable then reads stack slots it
            // never wrote. The port shows the camera's own view.
        } else if (fraction <= stopMoving) {
            const float k = Ease(stopMoving == 0.f ? 0.f : (stopMoving - fraction) / stopMoving);
            s.sourceWhenInterPol = Scaled(k, s.sourceSpeedAtStartInter, s.startingSourceForInterPol);
            if (frame.lookingAtPlayer) {
                KeepAwayFromTarget(s.sourceWhenInterPol, target);
            }
            s.upWhenInterPol = Scaled(k, s.upSpeedAtStartInter, s.startingUpForInterPol);
            s.fovWhenInterPol = k * s.fovSpeedAtStartInter + s.startingFovForInterPol;
            source = s.sourceWhenInterPol;
            front = {target.x - source.x, target.y - source.y, target.z - source.z};
            StoreValuesDuringInterPol(source, s.targetWhenInterPol, s.upWhenInterPol, s.fovWhenInterPol);
            Normalise(front);
            up = frame.lookingAtPlayer ? Vector3{0.f, 0.f, 1.f} : s.upWhenInterPol;
            Normalise(up);
            RebuildUp(front, up, frame.mode);
            fov = s.fovWhenInterPol;
            out.cameraWeight = 0.f;
            haveSource = true;
        } else if (fraction > stopMoving && fraction <= 1.f) {
            const float k = Ease(s.fractionInterToStopCatchUp == 0.f
                                     ? 1.f
                                     : (fraction - stopMoving) / s.fractionInterToStopCatchUp);
            source = Blend(s.sourceWhenInterPol, cam.source, k);
            if (frame.lookingAtPlayer) {
                KeepAwayFromTarget(source, target);
            }
            const float blendedFov = (cam.fov - s.fovWhenInterPol) * k + s.fovWhenInterPol;
            up = Blend(s.upWhenInterPol, cam.up, k);
            front = {target.x - source.x, target.y - source.y, target.z - source.z};
            StoreValuesDuringInterPol(source, target, up, blendedFov);
            Normalise(front);
            if (frame.lookingAtPlayer) {
                up = {0.f, 0.f, 1.f};
            }
            RebuildUp(front, up, frame.mode);
            // 0x52C336: the blended FOV only goes into m_fFOVDuringInter; what is shown is
            // the FOV the first phase stopped at.
            fov = s.fovWhenInterPol;
            out.cameraWeight = k;
            haveSource = true;
        }
        if (haveSource) {
            // 0x52C340: the camera's speed is tracked on the blended view.
            const float dx = source.x - target.x;
            const float dy = source.y - target.y;
            const float dz = source.z - target.z;
            const float alpha = GetATanOfXY(std::sqrt(dy * dy + dx * dx), dz);
            const float beta = GetATanOfXY(dx, dy);
            KeepTrackOfTheSpeed(source, target, up, alpha, beta, fov, justSwitched);
            out.blended = true;
        }
    }

    // 0x52C53D: nothing may stand between the player and the flying camera.
    if (s.transitionState && !frame.lookingAtVector && frame.lookingAtPlayer && !frame.camStairsForPlayer &&
        !frame.playerIsInGarage && world) {
        Vector3 point{};
        if (world->ProcessLineOfSight(frame.targetPosition, source, point)) {
            source = point;
            out.lineOfSightHit = true;
            out.nearClipSet = true;
            out.nearClip = Bits(0x3D4CCCCD);
        }
    }
    out.source = source;
    out.front = front;
    out.up = up;
    out.fov = fov;
    // CCamera::CalculateDerivedValues (0x515186): m_fOrientation from the camera matrix forward.
    out.orientation = ToFloat(Atan2(front.x, front.y));
    return out;
}

void InitFollowCameraCam(FollowCameraState& state) {
    state.front = {0.f, 0.f, -1.f};
    state.up = {0.f, 0.f, 1.f};
    state.rotating = false;
    state.doCollisionChecksOnFrameNum = 1;
    state.doCollisionCheckEveryNumOfFrames = 9;
    state.frameNumWereAt = 0;
    state.collisionChecksOn = true;
    state.betaSpeed = 0.f;
    state.alphaSpeed = 0.f;
    state.distance = 30.f;
    state.resetStatics = true;
    state.beta = 0.f;
    state.directionWasLooking = 3;
    state.targetHistory[0] = {};
    state.targetHistory[1] = {};
    state.targetHistory2 = {};
    state.targetHistoryTime0 = 0;
    state.historyPoints = 0;
    state.cameraDirection = 3; // gCameraDirection 0x8CC384
}

void CarryOverCam(const FollowCameraState& from, FollowCameraState& to) {
    // CCam.
    to.resetStatics = from.resetStatics;
    to.rotating = from.rotating;
    to.collisionChecksOn = from.collisionChecksOn;
    to.doCollisionChecksOnFrameNum = from.doCollisionChecksOnFrameNum;
    to.doCollisionCheckEveryNumOfFrames = from.doCollisionCheckEveryNumOfFrames;
    to.frameNumWereAt = from.frameNumWereAt;
    to.directionWasLooking = from.directionWasLooking;
    to.alpha = from.alpha;
    to.alphaSpeed = from.alphaSpeed;
    to.fov = from.fov;
    to.beta = from.beta;
    to.betaSpeed = from.betaSpeed;
    to.distance = from.distance;
    to.zoomOneZExtra = from.zoomOneZExtra;
    to.zoomTwoZExtra = from.zoomTwoZExtra;
    to.zoomTwoInteriorZExtra = from.zoomTwoInteriorZExtra;
    to.zoomThreeZExtra = from.zoomThreeZExtra;
    to.zoomGroundOne = from.zoomGroundOne;
    to.zoomGroundTwo = from.zoomGroundTwo;
    to.zoomGroundThree = from.zoomGroundThree;
    to.targetCoorsForFudgeInter = from.targetCoorsForFudgeInter;
    to.front = from.front;
    to.source = from.source;
    to.up = from.up;
    to.targetHistory[0] = from.targetHistory[0];
    to.targetHistory[1] = from.targetHistory[1];
    to.targetHistory2 = from.targetHistory2;
    to.targetHistoryTime0 = from.targetHistoryTime0;
    to.historyPoints = from.historyPoints;
    to.caMaxDistance = from.caMaxDistance;
    to.initialPlayerOrientation = from.initialPlayerOrientation;
    to.lookingBehind = from.lookingBehind;
    to.lookingLeft = from.lookingLeft;
    to.lookingRight = from.lookingRight;
    // CCamera fields and globals both modes read and write.
    to.camDirectlyBehind = from.camDirectlyBehind;
    to.camDirectlyInFront = from.camDirectlyInFront;
    to.resetOldMatrix = from.resetOldMatrix;
    to.cameraDirection = from.cameraDirection;
    to.colVarsIndex = from.colVarsIndex;
    to.curDistForCam = from.curDistForCam;
    to.colLastSourceSet = from.colLastSourceSet;
    to.colLastSource = from.colLastSource;
    to.lastCollisionRadius = from.lastCollisionRadius;
}

void SetCameraDirectlyBehind(FollowCameraState& state) {
    state.camDirectlyBehind = true;
}

void ApplyRestoreWithJumpCut(FollowCameraState& state) {
    // 0x52A350 and again after 0x52A47E: m_bResetStatics; then the smoothed zooms.
    state.resetStatics = true;
    state.carZoomSmoothed = state.carZoomBase;
    state.pedZoomSmoothed = state.pedZoomBase;
}

}
