#include "FollowCamera.h"

#include "FollowCameraMath.h"

#include <cmath>

// CCam::Process_AimWeapon (0x521500 .. 0x522C71) from the gta_sa.exe 1.0 US disassembly (not
// reversed in gta-reversed). Only the player on foot without a targeted entity
// (m_pTargetedObject) and without CTheScripts::fCameraHeadingStepWhenPlayerIsAttached is
// ported; the vehicle, lock-on and attached branches are listed in docs/notes/weapons.ru.md.
namespace sa {
using namespace follow_camera;

namespace {

constexpr float kDegToRad = Bits(0x3C8EFA35); // 0x8595EC

// The aim settings at 0x8CC4C0, one row of 0x1C bytes per aim type: 0 on foot with a gun,
// 1 jet pack or bike, 2 other vehicles, 3 a melee weapon.
struct AimSettings {
    float distance;      // +0x00
    float distanceScale; // +0x04 the cosine of the pitch adds this much
    float pitchScale;    // +0x08 the pitch above the horizon counts this much
    float defaultPitch;  // +0x0C
    float lookAtZ;       // +0x10 above the ped's position + 0.5
    float maxPitch;      // +0x14
    float minPitch;      // +0x18 lowest pitch is -minPitch
};
constexpr AimSettings kAimSettings[4] = {
    {Bits(0x3F800000), Bits(0x3FCCCCCD), Bits(0x3F800000), Bits(0xBDF5C28F), 0.f, Bits(0x3F490FDB), Bits(0x3FC6D3F2)},
    {Bits(0x40600000), Bits(0x3F333333), Bits(0x3F800000), Bits(0xBE23D70A), Bits(0x3E4CCCCD), Bits(0x3F1C61AA),
     Bits(0x3F9C61AA)},
    {Bits(0x40C00000), Bits(0x3F333333), Bits(0x3F800000), Bits(0xBE23D70A), Bits(0x3ECCCCCD), Bits(0x3F1C61AA),
     Bits(0x3F9C61AA)},
    {Bits(0x40200000), Bits(0x3F333333), Bits(0x3F800000), Bits(0xBDF5C28F), Bits(0x3E19999A), Bits(0x3F490FDB),
     Bits(0x3F4B4BC4)},
};

constexpr std::int32_t kWeaponCountryRifle = 33, kWeaponAk47 = 30, kWeaponM4 = 31, kWeaponSpraycan = 41,
                       kWeaponExtinguisher = 42;

// min((70 - fov) / (70 - zoomed), 1) for a field of view below 70; the caller checks it.
float ZoomFraction(float fov, float zoomed) {
    float r = (70.f - fov) / (70.f - zoomed);
    if (1.f < r) {
        r = 1.f;
    }
    return r;
}

}

void FollowCamera::ProcessAimWeapon(const PadInput& pad, const FollowCameraPed& ped, const AimWeaponPed& aim,
                                    Vector3 target, const FollowCameraInputs& in, CameraCollisionWorld* world,
                                    FollowCameraOutputs& out) {
    auto& s = state_;
    const float step = in.timeStep;
    if (!(s.aimGuard & 1)) {
        s.aimGuard |= 1;
        s.aimLockOnPoint = {};
    }

    // 0x52159F: the aim type (a ped in a vehicle is not ported).
    std::uint32_t aimType = 0;
    if (ped.jetPack) {
        aimType = 1;
    } else if (aim.meleeWeapon) {
        aimType = 3;
    }
    const AimSettings& cfg = kAimSettings[aimType];

    // 0x52161A: the rifles zoom the field of view in at one degree per step.
    float zoomedFov = 70.f;
    if (aim.weaponType == kWeaponAk47 || aim.weaponType == kWeaponM4) {
        zoomedFov = 50.f;
    } else if (aim.weaponType == kWeaponCountryRifle) {
        zoomedFov = 35.f;
    }
    if (!in.transitionState) {
        if (s.resetStatics && aim.weaponType != kWeaponCountryRifle) {
            s.fov = zoomedFov;
        } else {
            const float fovStep = step * 1.f;
            const float raised = fovStep + s.fov;
            if (zoomedFov > raised) {
                s.fov = raised;
            } else {
                const float lowered = s.fov - fovStep;
                s.fov = zoomedFov < lowered ? lowered : zoomedFov;
            }
        }
    }

    // The angles from the camera's axis to the aim point: the crosshair's for a gun, eased
    // angles for a melee weapon.
    float angleX{};
    float angleY{};
    if (aim.meleeFire) {
        // 0x5216DB.
        if (!(s.aimGuard & 2)) {
            s.aimGuard |= 2;
            s.meleeAimPitch = 3.f;
        }
        if (!(s.aimGuard & 4)) {
            s.aimGuard |= 4;
            s.meleeAimYaw = 20.f;
        }
        const float pitchTarget = 3.f;
        const float yawTarget = 20.f;
        const float blendTarget = 0.f;
        if (s.resetStatics) {
            s.meleeAimPitch = pitchTarget;
            s.meleeAimYaw = yawTarget;
            s.lockOnBlend = 0.f;
        } else if (!in.transitionState) {
            const double keep = Pow(Bits(0x3F75C28F), step); // 0.96^step
            const float towards = ToFloat(1.0 - keep);
            s.meleeAimPitch = pitchTarget * towards + ToFloat(static_cast<double>(s.meleeAimPitch) * keep);
            s.meleeAimYaw = yawTarget * towards + ToFloat(static_cast<double>(s.meleeAimYaw) * keep);
            s.lockOnBlend = towards * blendTarget + ToFloat(static_cast<double>(s.lockOnBlend) * keep);
        }
        angleX = s.meleeAimYaw * kDegToRad;
        angleY = s.meleeAimPitch * kDegToRad;
    } else {
        // 0x52198E: through the crosshair at m_f3rdPersonCHairMultX/Y.
        s.lockOnBlend = 0.f;
        const double tangent = std::tan(static_cast<double>(s.fov * 0.5f * kDegToRad));
        float x = in.crossHairMultX - 0.5f;
        x = x + x;
        angleX = ToFloat(std::atan2(static_cast<double>(ToFloat(static_cast<double>(x) * tangent)), 1.0));
        float y = 0.5f - in.crossHairMultY;
        y = y + y;
        const float scaled = y * (1.f / in.aspectRatio);
        angleY = ToFloat(std::atan2(static_cast<double>(ToFloat(tangent * static_cast<double>(scaled))), 1.0));
    }

    if (s.resetStatics) {
        // 0x5219F7: CCamera::ResetDuckingSystem (0x50CEF0).
        s.duckCamMotionFactor = 0.f;
        s.duckAimCamMotionFactor = 0.f;
        if (ped.duckLowersCamera) {
            const float squared = ped.moveSpeed.x * ped.moveSpeed.x + ped.moveSpeed.y * ped.moveSpeed.y
                + ped.moveSpeed.z * ped.moveSpeed.z;
            s.duckCamMotionFactor = squared > Bits(0x358637BD) ? Bits(0x3E99999A) - 0.5f : Bits(0x3E99999A) - 1.f;
            s.duckAimCamMotionFactor = Bits(0xBEB33333);
        }
        s.rotating = false;
        s.collisionChecksOn = true;
        s.alphaSpeed = 0.f;
        s.betaSpeed = 0.f;
        s.aimTurnDone = true;
        s.aimTurnTime = 60000;
        s.aimHeading = -1001.f;
        s.aimEnterTime = 0;
        // 0x521A4C: the pad camera starts behind the ped; the mouse camera keeps its angles.
        if (!in.useMouse3rdPerson) {
            s.alpha = cfg.defaultPitch;
            s.beta = ped.currentRotation - kHalfPi + angleX;
            if (ped.isStanding) {
                float dot = ped.groundNormal.z * ped.forward.z + ped.groundNormal.y * ped.forward.y
                    + ped.groundNormal.x * ped.forward.x;
                if (-1.f > dot) {
                    dot = -1.f;
                } else if (1.f < dot) {
                    dot = 1.f;
                }
                s.alpha = ToFloat(static_cast<double>(s.alpha) - Asin(dot));
                if (aim.weaponType == kWeaponExtinguisher) {
                    s.alpha = s.alpha + Bits(0xBEB2B8C3); // -20 degrees
                }
            }
        }
    }

    // 0x521C65: the point the camera looks at, raised over the ped and moved to its side.
    Vector3 lookAt = target;
    float lookAtZ = ped.position.z + 0.5f + cfg.lookAtZ;
    if (s.fov < 70.f) {
        lookAtZ = ZoomFraction(s.fov, 50.f) * Bits(0x3DCCCCCD) + lookAtZ;
    }
    lookAt.z = lookAtZ;
    float side = Bits(0x3E4CCCCD); // 0.2
    if (!aim.aimWithArm && aim.newHairCut) {
        side = Bits(0x3E99999A); // 0.3
    } else if (s.fov < 70.f) {
        side = ZoomFraction(s.fov, 35.f) * Bits(0x3DCCCCCD) + Bits(0x3E4CCCCD);
    }
    {
        // 0x521D9C: along the camera's right, less the more the ped faces away from it.
        const Vector3 right = Cross(s.front, s.up);
        const float dot = right.y * aim.right.y + right.z * aim.right.z + right.x * aim.right.x;
        float c = 1.f;
        if (!(1.f < dot)) {
            c = 0.f > dot ? 0.f : dot;
        }
        const float angle = ToFloat(std::acos(static_cast<double>(c)) * static_cast<double>(Bits(0x3F22F983)));
        const float amount = (1.f - angle) * side;
        lookAt.x = right.x * amount + lookAt.x;
        lookAt.y = right.y * amount + lookAt.y;
        lookAt.z = right.z * amount + lookAt.z;
    }

    // 0x5221FC: the mouse turns the camera directly; the stick through eased speeds.
    if (in.useMouse3rdPerson && pad.disablePlayerControls == 0 && (in.mouseX != 0.f || in.mouseY != 0.f)) {
        const float scale = s.fov * Bits(0x3C4CCCCD); // 0.0125
        const float pitch = in.mouseY * 4.f * scale * in.mouseAccelVertical;
        const float yaw = in.mouseX * -2.5f * scale * in.mouseAccelHorizontal;
        s.betaSpeed = 0.f;
        s.alphaSpeed = 0.f;
        s.beta = yaw + s.beta;
        s.alpha = pitch + s.alpha;
    } else {
        // 0x5222CF.
        const float x = static_cast<float>(-static_cast<std::int32_t>(AimStick(pad, in.useMouse3rdPerson,
            ped.aimWithEitherStick, pad.newState.leftStickX, pad.newState.rightStickX)));
        const float y = static_cast<float>(AimStick(pad, in.useMouse3rdPerson, ped.aimWithEitherStick,
            pad.newState.leftStickY, pad.newState.rightStickY));
        float blend = Bits(0x3F4CCCCD); // 0.8
        const float scale = s.fov * Bits(0x3C4CCCCD);
        const float absX = std::fabs(x);
        const float absY = std::fabs(y);
        const float k = Bits(0x3BE56042); // 0.007
        const float yawSpeed = Bits(0x3D924925) * scale * absX * x * step * k * k;
        const float pitchSpeed = scale * Bits(0x3D2F8AF9) * absY * y * step * k * k;
        if (absX < 2.f && absY < 2.f) {
            blend = 0.5f;
        }
        const float keep = ToFloat(Pow(blend, step));
        const float towards = 1.f - keep;
        s.betaSpeed = keep * s.betaSpeed + towards * yawSpeed;
        s.alphaSpeed = towards * pitchSpeed + keep * s.alphaSpeed;
        if (s.aimTurnDone) {
            // 0x5225B9 also forgets the heading taken for the turn.
            s.aimHeading = -1001.f;
            s.beta = s.betaSpeed + s.beta;
        } else {
            // 0x522641: turn to the ped's heading first, 0.1 rad per step.
            float heading = ped.currentRotation - kHalfPi;
            if (s.aimHeading < -1000.f) {
                s.aimHeading = heading;
            } else {
                heading = s.aimHeading;
            }
            if (!aim.aimWithArm && !aim.meleeFire) {
                const float rotation = s.aimHeading + kHalfPi;
                out.aimingRotationSet = true;
                out.aimingRotation = rotation;
                out.currentRotationSet = true;
                out.currentRotation = rotation;
                out.headingSet = true;
                out.heading = rotation;
            }
            float wanted = heading - angleX;
            const float rate = step * Bits(0x3DCCCCCD);
            const float difference = wanted - s.beta;
            if (difference > kPi) {
                wanted = wanted - kTwoPi;
            } else if (difference < -kPi) {
                wanted = wanted + kTwoPi;
            }
            const float delta = wanted - s.beta;
            if (std::fabs(delta) < rate) {
                s.aimTurnDone = true;
                s.beta = delta + s.beta;
            } else if (!(delta < 0.f)) {
                s.beta = rate + s.beta;
            } else {
                s.beta = s.beta - rate;
            }
        }
        s.alpha = s.alphaSpeed + s.alpha;
    }

    // 0x5225E3: CCam::ClipBeta (0x509C50) and the pitch limits.
    if (s.beta > kPi) {
        s.beta = s.beta - kTwoPi;
    } else if (s.beta < -kPi) {
        s.beta = s.beta + kTwoPi;
    }
    if (s.alpha > cfg.maxPitch) {
        s.alpha = cfg.maxPitch;
    } else if (-cfg.minPitch > s.alpha) {
        s.alpha = -cfg.minPitch;
    }

    // 0x522915: the distance grows with the cosine of the pitch.
    double cosine;
    if (s.alpha > 0.f) {
        float raised = cfg.pitchScale * s.alpha;
        if (kHalfPi < raised) {
            raised = kHalfPi;
        }
        cosine = std::cos(static_cast<double>(raised));
    } else {
        cosine = std::cos(static_cast<double>(s.alpha));
    }
    const float distance = cfg.distance + ToFloat(cosine * static_cast<double>(cfg.distanceScale));
    {
        const double cosAlpha = std::cos(static_cast<double>(s.alpha));
        s.front = {-ToFloat(std::cos(static_cast<double>(s.beta)) * cosAlpha),
                   -ToFloat(std::sin(static_cast<double>(s.beta)) * cosAlpha), ToFloat(std::sin(static_cast<double>(s.alpha)))};
    }
    s.source = {lookAt.x - distance * s.front.x, lookAt.y - distance * s.front.y, lookAt.z - distance * s.front.z};

    // CCamera::HandleCameraMotionForDuckingDuringAim (0x50D090).
    {
        const float duckTarget = ped.duckLowersCamera ? Bits(0xBEB33333) : 0.f;
        s.duckAimCamMotionFactor = (duckTarget - s.duckAimCamMotionFactor) * (step * Bits(0x3E051EB8))
            + s.duckAimCamMotionFactor;
        s.source.z = s.duckAimCamMotionFactor + s.source.z;
        lookAt.z = s.duckAimCamMotionFactor + lookAt.z;
    }
    s.targetCoorsForFudgeInter = lookAt;
    // CCamera::SetColVarsAimWeapon (0x50CBF0).
    if (aimType != s.colVarsIndex) {
        s.colVarsIndex = static_cast<std::uint8_t>(aimType);
        s.curDistForCam = 1.f;
    }
    if (s.cameraDirection == 3) {
        // CameraGenericModeSpecialCases, CameraPedAimModeSpecialCases (0x50CDA0: the flags; the
        // entity an attached ped hangs on is not added), CameraColDetAndReact, ImproveNearClip.
        out.collisionTested = true;
        if (world) {
            world->PedModeSpecialCases();
        }
        CameraColDetAndReact(s.source, lookAt, step, world, out);
        ImproveNearClip(s.source, lookAt, nullptr, &ped, out);
    }
    s.camDirectlyBehind = false;
    s.camDirectlyInFront = false;
    GetVectorsReadyForRW(s.front, s.up);

    // 0x522B69: the ped faces where the camera aims (arm-aimed weapons only while ducking).
    if ((!aim.aimWithArm || aim.isDucking) && !aim.meleeFire) {
        if (aim.weaponType == kWeaponSpraycan || s.aimTurnDone) {
            const float heading = ToFloat(Atan2(-s.front.x, s.front.y) - static_cast<double>(angleX));
            if (heading > -100.f) {
                const float rotation = heading + Bits(0xBD4CCCCD); // -0.05
                out.currentRotationSet = true;
                out.currentRotation = rotation;
                out.aimingRotationSet = true;
                out.aimingRotation = rotation;
                out.headingSet = true;
                out.heading = heading;
            }
        }
        // CCamera::Find3rdPersonQuickAimPitch (0x50AD40) of this camera (Cams[0] is active).
        const double tangent = std::tan(static_cast<double>(s.fov * 0.5f * kDegToRad));
        float y = 0.5f - in.crossHairMultY;
        y = y + y;
        const float scaled = ToFloat(tangent * static_cast<double>(y)) * (1.f / in.aspectRatio);
        out.lookPitchSet = true;
        out.lookPitch = -ToFloat(std::atan2(static_cast<double>(scaled), 1.0) + static_cast<double>(s.alpha));
    }
    s.resetStatics = false;
}

}
