// CTaskSimpleJetPack from the gta_sa.exe 1.0 US instructions (docs/notes/jetpack.ru.md). The
// x87 runs at precision control 24, so plain float arithmetic follows it operation by
// operation; fsin, fcos, fpatan and the CRT pow leave unrounded results that the next
// operation rounds once (pedphys::MulPow).
#include "JetPack.h"

#include "PedPhysicsInternal.h"
#include "PlayerControl.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

using pedphys::MulPow;
using pedphys::PowDouble;
using pedphys::Round24;

constexpr float kMagic = 0.008f;                                     // 0x863984
constexpr float kThrustNominal = 0.8f;                               // 0x8D2F38
constexpr float kThrustFull = 0.6f;                                  // 0x8D2F3C
constexpr float kThrustStrafe = 0.3f;                                // 0x8D2F40
constexpr float kThrustStop = 0.5f;                                  // 0x8D2F44
constexpr float kThrustMaxAngle = std::bit_cast<float>(0x3FA78D36u); // 0x8D2F48, 1.309
constexpr float kMoveDamping = std::bit_cast<float>(0x3CA3D70Au);    // 0x8D2F4C, 0.02
constexpr float kTurnRate = std::bit_cast<float>(0xBD4CCCCDu);       // 0x8D2F50, -0.05
constexpr float kAngleRate = std::bit_cast<float>(0x3F666666u);      // 0x8D2F54, 0.9
constexpr float kLegSwingMax = std::bit_cast<float>(0x3F490FDBu);    // 0x8D2F58, pi / 4
constexpr float kLegSwingDeltaV = -0.2f;                             // 0x8D2F5C
constexpr float kLegSwingGravity = 0.01f;                            // 0x8D2F60
constexpr float kLegSwingDamp = std::bit_cast<float>(0x3F7AE148u);   // 0x8D2F64, 0.98
constexpr float kPadToAngle = 0.0078125f;                            // 0x858B88, 1 / 128
constexpr float kOneSixtieth = std::bit_cast<float>(0x3C888889u);    // 0x859044
constexpr float kPi = std::bit_cast<float>(0x40490FDBu);             // 0x858CB8
constexpr float kTwoPi = std::bit_cast<float>(0x40C90FDBu);          // 0x858CBC
constexpr float kStandingThrustAngle = -0.3515625f;                  // 0x870638
constexpr float kBlendRate = std::bit_cast<float>(0x3D8F5C29u);      // 0x858CA8, 0.07
constexpr float kDyingTurnTime = std::bit_cast<float>(0x3ACDE32Eu);  // 0x870640, pi / 2000
constexpr float kInvRandMax = std::bit_cast<float>(0x38000100u);     // 0x858C7C, 1 / 32767
constexpr float kRadToDeg = std::bit_cast<float>(0x42652EE0u);       // 0x859878
constexpr float kStopSpinPeriod = std::bit_cast<float>(0x429F27AAu); // 0x8D2F80, 250 / pi

// a + b of two binary64 stack values, rounded once to 24 bits (round to odd keeps the double
// rounding exact).
float AddRounded(double a, double b) {
    double sum = a + b;
    const double bb = sum - a;
    const double error = (a - (sum - bb)) + (b - bb);
    if (error != 0.0) {
        const auto bits = std::bit_cast<std::uint64_t>(sum);
        if ((bits & 1u) == 0) {
            sum = std::nextafter(sum, error > 0.0 ? HUGE_VAL : -HUGE_VAL);
        }
    }
    return static_cast<float>(Round24(sum));
}

// FILD of the unsigned millisecond counter (0x6802F6, 0x67F7D0): a negative int gets 2^32 added,
// which rounds at precision control 24.
double MillisecondsOnStack(std::uint32_t ms) {
    const auto asInt = static_cast<std::int32_t>(ms);
    double value = static_cast<double>(asInt);
    if (asInt < 0) {
        value = Round24(value + 4294967296.0);
    }
    return value;
}

Vector3 Scale(Vector3 v, float k) { return {v.x * k, v.y * k, v.z * k}; }

// The forces the task builds: ((v * 0.008) * k) * mass * timeStep, one rounding per operation.
Vector3 Thrust(Vector3 dir, float k, float mass, float timeStep) {
    const Vector3 a = Scale(dir, kMagic);
    return Scale(Scale(Scale(a, k), mass), timeStep);
}

// The interpolation of the thrust angle towards the stick (0x67E938 and 0x67EAF3): pow(0.9,
// step) p, then (1 - p) * up/down * 1.309 + p * angle.
float InterpolateThrustAngle(float angle, float upDownScaled, float timeStep) {
    const double p = PowDouble(kAngleRate, timeStep);
    const float oneMinus = AddRounded(1.0, -p);
    const float towards = oneMinus * upDownScaled * kThrustMaxAngle;
    return towards + MulPow(p, angle);
}

// The strafe decay to zero (0x67ED69 .. 0x67EEA6).
float DecayStrafe(float strafe, float timeStep) {
    if (strafe > 0.f) {
        const float v = strafe - timeStep * 0.05f;
        return v < 0.f ? 0.f : v;
    }
    if (strafe < 0.f) {
        const float v = timeStep * 0.05f + strafe;
        return v > 0.f ? 0.f : v;
    }
    return strafe;
}

float StrafeLeft(float strafe, float timeStep) {
    const float v = strafe - timeStep * 0.1f;
    return v < -1.f ? -1.f : v;
}

float StrafeRight(float strafe, float timeStep) {
    const float v = timeStep * 0.1f + strafe;
    return v > 1.f ? 1.f : v;
}

// One leg swing of ProcessThrust (0x67F49F .. 0x67F544): speed and angle along an axis.
void Swing(const JetPackPed& ped, const Vector3& delta, const Vector3& axis, double damping, float timeStep,
           float& speed, float& angle) {
    float along = (delta.z * axis.z + delta.y * axis.y) + delta.x * axis.x;
    if (ped.isStanding || ped.wasStanding) {
        along = 0.f;
    }
    speed = speed - along * kLegSwingDeltaV;
    const float gravity = MulPow(std::sin(static_cast<double>(angle)), timeStep) * kLegSwingGravity;
    speed = MulPow(damping, speed - gravity);
    const float next = speed * timeStep + angle;
    if (next > kLegSwingMax) {
        angle = kLegSwingMax;
    } else if (next < -kLegSwingMax) {
        angle = -kLegSwingMax;
    } else {
        angle = next;
    }
}

} // namespace

void JetPackApplyMoveForce(JetPackPed& ped, Vector3 force) {
    // 0x5429F0: bit 0x20/0x40 of the physical flags block it, 0x80 drops the vertical part.
    if (ped.physicalFlags & 0x60u) {
        return;
    }
    if (ped.physicalFlags & 0x80u) {
        force.z = 0.f;
    }
    const float inverse = 1.f / ped.mass;
    ped.moveSpeed.x = force.x * inverse + ped.moveSpeed.x;
    ped.moveSpeed.y = force.y * inverse + ped.moveSpeed.y;
    ped.moveSpeed.z = force.z * inverse + ped.moveSpeed.z;
}

JetPackTask JetPackTask::Make(float cruiseHeight, std::int32_t hoverTime) {
    JetPackTask task;
    task.cruiseHeight = cruiseHeight;
    task.hoverTime = hoverTime;
    return task;
}

bool JetPackTask::ProcessPed(JetPackPed& ped, const JetPackFrame& frame, bool modelLoaded, JetPackRequests& out) {
    if (isFinished) {
        if (switchedWeapons && ped.isPlayer) {
            out.replaceWeapon = true;
        }
        if (hasFx[0] || hasFx[1]) {
            out.killFx = true;
        }
        hasFx[0] = hasFx[1] = false;
        return true;
    }
    if (!switchedWeapons) {
        if (ped.isPlayer) {
            out.removeWeapon = true;
        }
        switchedWeapons = true;
    }
    ped.checkColAboveHead = true;

    // ProcessAnims (0x67B5C0): the clump once the model is loaded (it is requested otherwise).
    if (modelLoaded && !hasClump) {
        hasClump = true;
    }
    if (!hasClump) {
        return false;
    }
    out.animsNeeded = true;
    if (!ped.isStanding) {
        ped.moveState = 1; // BlendAnimation(group, ANIM_IDLE, 4.0) and SetMoveState(PEDMOVE_STILL)
    }

    if (ped.health >= 1.f || std::isnan(ped.health)) {
        if (ped.isPlayer) {
            ProcessControlInput(ped, frame, out);
        }
    } else {
        // 0x68029B: the dying ped spins and drifts.
        thrustStop = false;
        thrustFwd = 0;
        thrustAngle = 0.f;
        const std::int32_t coin = frame.rand ? frame.rand() : 0;
        thrustStrafe = (coin & 1) ? thrustStrafe + 1.f : thrustStrafe - 1.f;
        if (thrustStrafe > 3.f) {
            thrustStrafe = 3.f;
        } else if (thrustStrafe < -3.f) {
            thrustStrafe = -3.f;
        }
        const float t = MulPow(MillisecondsOnStack(frame.timeInMilliseconds), kDyingTurnTime);
        const std::int32_t draw = frame.rand ? frame.rand() : 0;
        const float random = static_cast<float>(static_cast<double>(draw) * static_cast<double>(kInvRandMax));
        const float turn = MulPow(std::sin(static_cast<double>(t)), frame.timeStep) * kTurnRate * random;
        ped.aimingRotation = turn + ped.aimingRotation;
        if (ped.hasPlayerData) {
            ped.moveBlendRatio = 0.f;
        }
    }
    ProcessThrust(ped, frame, out);
    if (thrustFwd > 0 || std::fabs(thrustStrafe) > 0.1f) {
        ped.isStanding = false;
    }
    return false;
}

void JetPackTask::ProcessControlInput(JetPackPed& ped, const JetPackFrame& frame, JetPackRequests& out) {
    const JetPackPad& pad = frame.pad;
    const float dt = frame.timeStep;
    if (frame.armWeaponWithPlayerOnFoot) {
        out.processPlayerWeapon = true; // 0x67E81C
    }
    if (ped.isStanding && ped.moveState < 4 && pad.exitVehicle) {
        DropJetPack(ped, out);
        return;
    }

    const float upDown = static_cast<float>(pad.walkUpDown);
    const float leftRight = static_cast<float>(pad.walkLeftRight);
    const float magnitude = std::sqrt(upDown * upDown + leftRight * leftRight) * kOneSixtieth;
    // [esp+0x24]: the up/down value the forward thrust test reads (0x67ED4F). Every path that
    // reaches that test has scaled it by 1/128 first.
    float upDownScaled = upDown;
    const bool mouseSteering = frame.useMouse3rdPerson && !ped.isStanding;

    if (mouseSteering) {
        // 0x67E8BA: the heading follows the camera.
        const float leftRightScaled = leftRight * kPadToAngle;
        upDownScaled = upDown * kPadToAngle;
        float a = frame.cameraFront.x;
        float b = frame.cameraFront.y;
        if (frame.lookDirection != 3) {
            a = a * -1.f;
            b = b * -1.f;
        }
        ped.aimingRotation = static_cast<float>(std::atan2(static_cast<double>(-a), static_cast<double>(b)));
        thrustAngle = InterpolateThrustAngle(thrustAngle, upDownScaled, dt);
        if (leftRightScaled < 0.f) {
            thrustStrafe = StrafeLeft(thrustStrafe, dt);
        } else if (leftRightScaled > 0.f) {
            thrustStrafe = StrafeRight(thrustStrafe, dt);
        } else if (thrustStrafe > 0.f) {
            const float v = thrustStrafe - dt * 0.05f; // FUN_00420800(0, v): 0 > v ? 0 : v
            thrustStrafe = 0.f > v ? 0.f : v;
        } else if (thrustStrafe < 0.f) {
            const float v = dt * 0.05f + thrustStrafe; // FUN_00404330(0, v): 0 < v ? 0 : v
            thrustStrafe = 0.f < v ? 0.f : v;
        }
    } else if (ped.hasTargetedObject || ped.isStanding || pad.target) {
        // 0x67EB22: the stick turns the ped at once.
        if (magnitude > 0.f) {
            const float angle = GetRadianAngleBetweenPoints(0.f, 0.f, -leftRight, upDown) - frame.cameraOrientation;
            ped.aimingRotation = LimitRadianAngle(angle);
            thrustAngle = kThrustMaxAngle * magnitude * kStandingThrustAngle;
        } else {
            ped.moveBlendRatio = 0.f;
        }
    } else {
        // 0x67EA7A: left/right turns, up/down tilts.
        const float leftRightScaled = leftRight * kPadToAngle;
        upDownScaled = upDown * kPadToAngle;
        if (!(leftRightScaled == 0.f)) {
            const float turned = leftRightScaled * dt * kTurnRate + ped.aimingRotation;
            if (turned > kPi) {
                ped.aimingRotation = turned - kTwoPi;
            } else if (turned < -kPi) {
                ped.aimingRotation = turned + kTwoPi;
            } else {
                ped.aimingRotation = turned;
            }
        }
        thrustAngle = InterpolateThrustAngle(thrustAngle, upDownScaled, dt);
    }

    if (ped.hasTargetedObject && !ped.isStanding) {
        // 0x67EB90: a push away from the targeted object when close to it.
        const Vector3& p = ped.matrix.position;
        const Vector3& t = ped.targetedObjectPosition;
        const float dx = p.x - t.x;
        const float dy = p.y - t.y;
        const float dz = p.z - t.z;
        const float threshold = std::fabs(dz) * 0.2f + 3.f;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (distance < threshold) {
            const float divisor = 0.1f > distance ? 0.1f : distance;
            const float inverse = 1.f / divisor;
            const float fx = dx * inverse, fy = dy * inverse, fz = inverse * 0.f;
            const float k = (1.f - distance / threshold) * 3.f;
            const Vector3 push{fx * k, fy * k, k * fz};
            JetPackApplyMoveForce(ped, Thrust(push, kThrustFull, ped.mass, dt));
        }
    }

    if (mouseSteering) {
        thrustStop = false;
        if (pad.brake != 0) {
            thrustFwd = -1;
        } else if (pad.accelerate != 0 || !(upDownScaled == 0.f)) {
            thrustFwd = 1;
        } else {
            thrustFwd = 0;
        }
        thrustStrafe = DecayStrafe(thrustStrafe, dt);
    } else if (pad.lookBehind) {
        thrustStop = true;
        thrustFwd = 0;
        thrustStrafe = 0.f;
    } else {
        thrustStop = false;
        thrustFwd = pad.brake != 0 ? -1 : (pad.accelerate != 0 ? 1 : 0);
        if (pad.lookLeft && !pad.target) {
            thrustStrafe = StrafeLeft(thrustStrafe, dt);
        } else if (pad.lookRight && !pad.target) {
            thrustStrafe = StrafeRight(thrustStrafe, dt);
        } else {
            thrustStrafe = DecayStrafe(thrustStrafe, dt);
        }
    }

    // 0x67EEA9: the move blend ratio follows the stick at 0.07 per step.
    if (magnitude > 0.f) {
        const float delta = dt * kBlendRate;
        if (magnitude - ped.moveBlendRatio > delta) {
            ped.moveBlendRatio = delta + ped.moveBlendRatio;
        } else {
            ped.moveBlendRatio = magnitude;
        }
    } else {
        ped.moveBlendRatio = 0.f;
    }
}

void JetPackTask::ProcessThrust(JetPackPed& ped, const JetPackFrame& frame, JetPackRequests& out) {
    const float dt = frame.timeStep;
    const Matrix& m = ped.matrix;
    const Vector3 before = ped.moveSpeed;

    if (thrustStop) {
        JetPackApplyMoveForce(ped, Scale(Scale(Scale(m.up, kMagic), ped.mass), dt));
        const Vector3& v = ped.moveSpeed;
        const float speedSq = (v.x * v.x + v.y * v.y) + v.z * v.z;
        float stop = dt * kThrustStop * kMagic;
        if (stop * stop > speedSq) {
            stop = stop * 0.75f;
        }
        if (stop * stop > speedSq) {
            ped.moveSpeed = {0.f, 0.f, 0.f};
        } else {
            const float inverse = 1.f / std::sqrt(speedSq);
            const Vector3 negated{v.x * -1.f, v.y * -1.f, v.z * -1.f};
            const Vector3 force{inverse * negated.x * stop * ped.mass, negated.y * inverse * stop * ped.mass,
                                stop * (negated.z * inverse) * ped.mass};
            JetPackApplyMoveForce(ped, force);
        }
    } else {
        const float nominal = thrustFwd < 0 ? kThrustNominal * 0.5f : kThrustNominal;
        JetPackApplyMoveForce(ped, Thrust(m.up, nominal, ped.mass, dt));
        if (thrustFwd > 0) {
            // 0x67F1C2: the up axis tilted forward by the thrust angle; the sum's z is capped.
            const double c = std::cos(static_cast<double>(thrustAngle));
            const double s = -std::sin(static_cast<double>(thrustAngle));
            Vector3 dir{MulPow(s, m.forward.x) + MulPow(c, m.up.x), MulPow(s, m.forward.y) + MulPow(c, m.up.y),
                        MulPow(s, m.forward.z) + MulPow(c, m.up.z)};
            if (dir.z > 0.75f) {
                dir.z = 0.75f;
            }
            // Full thrust fades out between 100 and 120 units above the ground under the camera.
            const float ground = frame.groundHeightBbTop + 100.f;
            float height = 1.f;
            if (ground < m.position.z) {
                height = 1.f - (m.position.z - ground) * 0.05f;
                if (0.f > height) {
                    height = 0.f;
                }
            }
            const Vector3 a = Scale(dir, kMagic);
            JetPackApplyMoveForce(ped, Scale(Scale(Scale(Scale(a, height), kThrustFull), ped.mass), dt));
        }
        if (!(thrustStrafe == 0.f)) {
            const Vector3 side = Scale(m.right, thrustStrafe);
            JetPackApplyMoveForce(ped, Thrust(side, kThrustStrafe, ped.mass, dt));
        }
    }

    // 0x67F43D: the legs swing with the change of speed.
    const Vector3& v = ped.moveSpeed;
    const Vector3 applied{v.x - before.x, v.y - before.y, v.z - before.z};
    const Vector3 delta{(v.x - prevVelocity.x) + applied.x, (v.y - prevVelocity.y) + applied.y,
                        (v.z - prevVelocity.z) + applied.z};
    const double damping = PowDouble(kLegSwingDamp, dt);
    Swing(ped, delta, m.forward, damping, dt, legSwingFwdSpeed, legSwingFwd);
    Swing(ped, delta, m.right, damping, dt, legSwingSideSpeed, legSwingSide);
    legTwist = MulPow(damping, legTwist);

    // 0x67F5EA: drag growing with the speed.
    const float speed = std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
    const double drag = PowDouble(1.f - speed * kMoveDamping, dt);
    ped.moveSpeed = {MulPow(drag, v.x), MulPow(drag, v.y), MulPow(drag, v.z)};
    prevVelocity = ped.moveSpeed;

    if (!isFinished) {
        out.audioTurnOn = true;
        out.audioUpdate = true;
        out.audioThrustFwd = static_cast<float>(thrustFwd);
        out.audioThrustAngle = thrustAngle;
    }
}

bool JetPackTask::MakeAbortable(const JetPackPed& ped, JetPackRequests& out) {
    if (switchedWeapons && ped.isPlayer) {
        out.replaceWeapon = true;
        switchedWeapons = false;
    }
    isFinished = true;
    if (hasFx[0] || hasFx[1]) {
        out.killFx = true;
    }
    hasFx[0] = hasFx[1] = false;
    out.audioTurnOff = true;
    return true;
}

void JetPackTask::DropJetPack(const JetPackPed& ped, JetPackRequests& out) {
    if (!isFinished) {
        out.createPickup = true;
        out.pickupNear = ped.matrix.position;
    }
    MakeAbortable(ped, out);
    thrustStop = false;
    thrustFwd = 0;
    thrustStrafe = 0.f;
}

bool JetPackTask::RenderJetBalls(const JetPackPed& ped, std::uint32_t timeInMilliseconds, JetBallRotation balls[2],
                                 JetPackRequests& out) {
    if (!hasClump || isFinished) {
        if (hasFx[0] || hasFx[1]) {
            out.killFx = true;
        }
        hasFx[0] = hasFx[1] = false;
        prevHeading = ped.currentRotation;
        return false;
    }
    float heading = ped.aimingRotation;
    if (heading > prevHeading + kPi) {
        heading = heading - kTwoPi;
    } else if (heading < prevHeading - kPi) {
        heading = heading + kTwoPi;
    }
    float turn = heading - prevHeading;
    if (turn > 0.2f) {
        turn = 0.2f;
    } else if (turn < -0.2f) {
        turn = -0.2f;
    }
    turn = turn * kRadToDeg * 10.f;
    const float strafeDegrees = thrustStrafe * 45.f;
    for (int ball = 0; ball < 2; ++ball) {
        JetBallRotation& r = balls[ball];
        if (!thrustStop) {
            float x = ball == 0 ? thrustAngle * kRadToDeg + turn : thrustAngle * kRadToDeg - turn;
            if (x > 90.f) {
                x = 90.f;
            } else if (x < -90.f) {
                x = -90.f;
            }
            r.x = x;
            // jetball1 tilts only to the right, jetball2 only to the left.
            r.y = ball == 0 ? (0.f <= strafeDegrees ? strafeDegrees : 0.f) : (strafeDegrees <= 0.f ? strafeDegrees : 0.f);
        } else {
            // Braking: both balls circle (0x67F7D0).
            const double t = MillisecondsOnStack(timeInMilliseconds) / static_cast<double>(kStopSpinPeriod);
            const double q = Round24(t);
            r.x = static_cast<float>(std::sin(q) * (ball == 0 ? 45.0 : -45.0));
            r.y = static_cast<float>(std::cos(q) * 45.0);
        }
    }
    prevHeading = ped.currentRotation;
    return true;
}

float JetPackTask::UpdateFxKeyTime(bool createdFx) {
    if (createdFx) {
        fxKeyTime = 0.f;
    }
    const float target = (thrustFwd == 0 && thrustStrafe == 0.f) ? 0.f : 1.f;
    if (target > fxKeyTime) {
        fxKeyTime = fxKeyTime + 0.1f;
        if (fxKeyTime > 1.f) {
            fxKeyTime = 1.f;
        }
    } else if (target < fxKeyTime) {
        fxKeyTime = fxKeyTime - 0.1f;
        if (fxKeyTime < 0.f) {
            fxKeyTime = 0.f;
        }
    }
    return fxKeyTime;
}

bool JetPackTask::RollAndPitch(const JetPackPed& ped, float& aboutZ, float& aboutY) const {
    if (ped.isStanding || ped.wasStanding) {
        return false;
    }
    aboutZ = legSwingFwd * kRadToDeg;
    aboutY = legSwingSide * kRadToDeg;
    return true;
}

void JetPackAudio::TurnOn(bool hasPed) {
    if (!hasPed || playing || sounds[0] || sounds[1] || sounds[2]) {
        return;
    }
    volume2 = -100.f; // 0x8AE5F0
    volume1 = -100.f; // 0x8AE600
    volume3 = 2.f;    // 0x8AE610
    speedMult = 0.4f; // 0x8AE618
    playing = true;
    sounds[0] = sounds[1] = sounds[2] = true;
}

void JetPackAudio::TurnOff() {
    sounds[0] = sounds[1] = sounds[2] = false;
    playing = false;
}

void JetPackAudio::Update(float thrustFwd, float thrustAngle) {
    if (!playing || !sounds[1] || !sounds[0] || !sounds[2]) {
        return;
    }
    if (static_cast<double>(thrustFwd) > 0.5) {
        volume1 = 15.f + volume1;
        if (!(volume1 < -15.f)) volume1 = -15.f;
        volume2 = volume2 - 7.1f;
        if (!(volume2 > -100.f)) volume2 = -100.f;
        volume3 = 0.3f + volume3;
        if (!(volume3 < 11.f)) volume3 = 11.f;
        speedMult = 0.031f + speedMult;
        if (!(speedMult < 0.71f)) speedMult = 0.71f;
    } else {
        volume1 = volume1 - 5.f;
        if (!(volume1 > -100.f)) volume1 = -100.f;
        volume2 = 6.f + volume2;
        if (!(volume2 < -17.f)) volume2 = -17.f;
        volume3 = volume3 - 0.3f;
        if (!(volume3 > 2.f)) volume3 = 2.f;
        speedMult = speedMult - 0.031f;
        if (!(speedMult > 0.4f)) speedMult = 0.4f;
    }
    const double s = std::sin(static_cast<double>(thrustAngle));
    const float stored = static_cast<float>(s);
    const double magnitude = s < 0.0 ? -s : s;
    const float storedMagnitude = stored < 0.f ? -stored : stored;
    constexpr float kSpeedScale = std::bit_cast<float>(0x3F6E147Bu) - 1.f; // 0x84C7E0: 0.93 - 1
    constexpr float kOffset = 0.f;                                          // 0xB61384, never written
    soundVolume[0] = kOffset + volume1;
    soundSpeed[0] = MulPow(magnitude, kSpeedScale) + 1.f;
    soundVolume[1] = kOffset + volume2;
    soundSpeed[1] = 0.56f;
    soundVolume[2] = kOffset + volume3;
    soundSpeed[2] = (storedMagnitude * 0.2f + 1.f) * speedMult;
}

}
