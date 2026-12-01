#include "PlayerControl.h"

#include <cmath>

// Ported from the gta_sa.exe 1.0 US disassembly. Every comparison keeps the x87 branch the
// original takes, including its result for NaN; float operations round like x87 with the
// precision control at 24 bits.
namespace sa {
namespace {

constexpr float kPi = 3.14159274f;       // 0x858CB8
constexpr float kTwoPi = 6.28318548f;    // 0x858CBC
constexpr float kHalfPi = 1.57079637f;   // 0x858FE4
constexpr float kDegToRad = 0.0174532924f; // 0x8595EC

// PLAYER_SPRINT_SET (0x8D2460): tap increment, hold and release decay per step, threshold,
// maximum, energy rate at and above the threshold, and the speed scale above it.
struct SprintSet {
    float tap, holdDecay, releaseDecay, threshold, maximum, rateLow, rateHigh, speedScale;
};
constexpr SprintSet kSprintSets[] = {
    {4.f, 0.7f, 0.2f, 5.f, 10.f, 1.f, 0.5f, 0.3f}, // ground
    {4.f, 0.7f, 0.2f, 5.f, 10.f, 0.f, 0.4f, 1.f},  // BMX
    {4.f, 0.7f, 0.2f, 5.f, 10.f, 1.f, 0.3f, 0.3f}, // water
    {4.f, 0.7f, 0.2f, 5.f, 10.f, 0.f, 0.f, 1.f},   // underwater
};
constexpr float kSprintThreshold = 5.f; // PLAYER_SPRINT_THRESHOLD, 0x8D2458

}

// CPad queries. Mode 0, 1 and 3 share the PC layout; mode 2 swaps sprint to circle.
std::int16_t PadInput::GetPedWalkLeftRight() const {
    if (disablePlayerControls != 0 || static_cast<std::uint16_t>(mode) > 3) {
        return 0;
    }
    return newState.leftStickX;
}

std::int16_t PadInput::GetPedWalkUpDown() const {
    if (disablePlayerControls != 0 || static_cast<std::uint16_t>(mode) > 3) {
        return 0;
    }
    return newState.leftStickY;
}

std::int16_t PadInput::GetPedWalkLeftRight(bool pedAttached, bool mouseOrB73403) const {
    if (disablePlayerControls != 0 || !mouseOrB73403 || pedAttached) {
        return 0;
    }
    return newState.leftStickX;
}

std::int16_t PadInput::GetPedWalkUpDown(bool pedAttached, bool mouseOrB73403) const {
    if (disablePlayerControls != 0 || !mouseOrB73403 || pedAttached) {
        return 0;
    }
    return newState.leftStickY;
}

std::int16_t ScriptPadState(const ControllerState& state, int button) {
    switch (button) {
    case 0: return state.leftStickX;
    case 1: return state.leftStickY;
    case 2: return state.rightStickX;
    case 3: return state.rightStickY;
    case 4: return state.leftShoulder1;
    case 5: return state.leftShoulder2;
    case 6: return state.rightShoulder1;
    case 7: return state.rightShoulder2;
    case 8: return state.dPadUp;
    case 9: return state.dPadDown;
    case 10: return state.dPadLeft;
    case 11: return state.dPadRight;
    case 12: return state.start;
    case 13: return state.select;
    case 14: return state.buttonSquare;
    case 15: return state.buttonTriangle;
    case 16: return state.buttonCross;
    case 17: return state.buttonCircle;
    case 18: return state.shockButtonL;
    case 19: return state.shockButtonR;
    default: return 0;
    }
}

bool PadInput::GetSprint() const {
    if (disablePlayerControls != 0 || static_cast<std::uint16_t>(mode) > 3) {
        return false;
    }
    return (mode == 2 ? newState.buttonCircle : newState.buttonCross) != 0;
}

bool PadInput::SprintJustDown() const {
    if (disablePlayerControls != 0 || static_cast<std::uint16_t>(mode) > 3) {
        return false;
    }
    return mode == 2 ? newState.buttonCircle != 0 && oldState.buttonCircle == 0
                     : newState.buttonCross != 0 && oldState.buttonCross == 0;
}

bool PadInput::DuckJustDown() const {
    if (disablePlayerControls != 0 || disablePlayerDuck) {
        return false;
    }
    return newState.shockButtonL != 0 && oldState.shockButtonL == 0;
}

bool PadInput::GetDuck() const {
    return disablePlayerControls == 0 && !disablePlayerDuck && newState.shockButtonL != 0;
}

bool PadInput::ExitVehicleJustDown() const {
    if (disablePlayerControls != 0 || disablePlayerExitCar || static_cast<std::uint16_t>(mode) > 3) {
        return false;
    }
    return mode == 2 ? newState.leftShoulder1 != 0 && oldState.leftShoulder1 == 0
                     : newState.buttonTriangle != 0 && oldState.buttonTriangle == 0;
}

bool PadInput::NextStationJustUp() const {
    return disablePlayerControls == 0 && newState.dPadUp == 0 && oldState.dPadUp != 0;
}

bool PadInput::LastStationJustUp() const {
    return disablePlayerControls == 0 && newState.dPadDown == 0 && oldState.dPadDown != 0;
}

bool PadInput::JumpJustDown() const {
    if (disablePlayerControls != 0 || disablePlayerJump) {
        return false;
    }
    return newState.buttonSquare != 0 && oldState.buttonSquare == 0;
}

bool PadInput::WeaponJustDown() const {
    return WeaponJustDown(WeaponPed{});
}

bool PadInput::GetTarget() const {
    if (disablePlayerControls != 0) {
        return false;
    }
    const auto m = static_cast<std::uint16_t>(mode);
    if (m <= 2) {
        return newState.rightShoulder1 != 0;
    }
    return m == 3 && newState.leftShoulder1 != 0;
}

bool PadInput::GetForceCameraBehindPlayer() const {
    if (disablePlayerControls != 0 || static_cast<std::uint16_t>(mode) > 3) {
        return false;
    }
    if (mode == 2) {
        return newState.buttonTriangle != 0;
    }
    if (mode == 3) {
        return newState.buttonCircle != 0;
    }
    return newState.leftShoulder1 != 0;
}

std::int16_t PadInput::AimWeaponLeftRight() const {
    return disablePlayerControls != 0 ? std::int16_t{} : newState.rightStickX;
}

float LimitRadianAngle(float angle) {
    float x = angle;
    if (-25.f > x) {
        x = -25.f;
    } else {
        bool subtract = x >= kPi; // NaN takes the "below pi" branch
        if (25.f < x) {
            x = 25.f;
            subtract = true;
        }
        if (subtract) {
            do {
                x -= kTwoPi;
            } while (x >= kPi);
        }
    }
    if (x < -kPi) {
        do {
            x += kTwoPi;
        } while (x < -kPi);
    }
    return x;
}

float GetRadianAngleBetweenPoints(float x1, float y1, float x2, float y2) {
    const float x = x2 - x1;
    float y = y2 - y1;
    if (y == 0.f) {
        y = 0.0001f; // 0x858FC4
    }
    // FPATAN(x / y, 1) is not rounded by the precision control; the next operation is.
    const double a = std::atan2(static_cast<double>(x / y), 1.0);
    const double h = kHalfPi;
    if (x > 0.f) {
        if (y > 0.f) {
            return static_cast<float>(h - a) + kHalfPi;
        }
        return kHalfPi - static_cast<float>(a + h);
    }
    if (y > 0.f) {
        return -kHalfPi - static_cast<float>(a + h);
    }
    return static_cast<float>(h - a) - kHalfPi;
}

float TimeCanRunModifier(float staminaStat) {
    return staminaStat * 0.001f * 3000.f + 150.f; // 0x559DC9; 3000 is the global at 0x8CDE80
}

PlayerControlOutputs PlayerControl::ProcessFrame(const PadInput& pad, const PlayerControlInputs& in,
    PlayerMoveAnims& anims) {
    PlayerControlOutputs out;
    state_.moveState = PedMoveState::Still; // CTaskSimplePlayerOnFoot::ProcessPed, 0x68886E
    PlayerControlZelda(pad, in, anims, out);
    if (in.pedState != 0x37) { // CPed::ProcessControl, 0x5E92E2
        CalculateNewHeading(in);
    }
    UpdateSprintEnergy(in);
    return out;
}

void PlayerControl::PlayerControlZelda(const PadInput& pad, const PlayerControlInputs& in,
    PlayerMoveAnims& anims, PlayerControlOutputs& out) {
    auto& s = state_;
    const float cameraOrientation = in.cameraOrientation; // read on entry, 0x6883E8
    const float leftRight = static_cast<float>(pad.GetPedWalkLeftRight());
    const float upDown = static_cast<float>(pad.GetPedWalkUpDown());
    float ratio = std::sqrt(upDown * upDown + leftRight * leftRight) * (1.f / 60.f);
    if (in.attached) {
        ratio = 0.f;
    }
    bool update = true;
    if (pad.newState.pedWalk != 0 && ratio > 1.f) {
        ratio = 1.f;
    } else if (!(ratio > 0.f)) {
        s.moveBlendRatio = 0.f;
        update = false;
    }
    if (update) {
        const float angle = GetRadianAngleBetweenPoints(0.f, 0.f, -leftRight, upDown) - cameraOrientation;
        s.aimingRotation = LimitRadianAngle(angle);
        // CGameLogic::IsPlayerAllowedToGoInThisDirection is true without a second player.
        const float maximum = in.timeStep * 0.07f;
        if (ratio - s.moveBlendRatio > maximum) {
            s.moveBlendRatio = maximum + s.moveBlendRatio;
        } else if (-maximum > ratio - s.moveBlendRatio) {
            s.moveBlendRatio = s.moveBlendRatio - maximum;
        } else {
            s.moveBlendRatio = ratio;
        }
    }

    if (!in.heavyWeapon && !in.standingOnUntouchedStatic && !in.holdingEntityWithAnim) {
        if (s.sprintDisabled || in.surfaceCantSprint || in.runAnimIsSprintAnim) {
            if (pad.GetSprint()) {
                s.moveState = PedMoveState::Run;
            }
        } else if (ControlButtonSprint(pad, in, SprintType::Ground) >= 1.f) {
            s.moveState = PedMoveState::Sprint;
        }
    }

    SetRealMoveAnim(pad, in, anims, out);
    anims.GetAssociation(move_anim::IdleArmed); // results unused by the original
    anims.GetAssociation(move_anim::IdleChat);

    if (pad.DuckJustDown() && in.canDuck) {
        if (in.avoidJumpingAndDucking) {
            return;
        }
        out.duckRequested = true;
    } else if (in.avoidJumpingAndDucking) {
        return;
    }

    if (!in.inTheAir && !in.heavyWeapon && pad.JumpJustDown() && !pad.GetTarget() && !in.attached) {
        switch (in.cameraMode) {
        case 7:    // MODE_SNIPER
        case 8:    // MODE_ROCKETLAUNCHER
        case 0x33: // MODE_ROCKETLAUNCHER_HS
        case 0x22: // MODE_M16_1STPERSON
        case 0x2D: // MODE_HELICANNON_1STPERSON
        case 0x2E: // MODE_CAMERA
            break;
        default:
            out.clearWeaponTarget = true;
            if (in.activeTaskType != -1 && in.activeTaskType != 0xD3) { // TASK_COMPLEX_JUMP
                out.jumpRequested = true;
            }
        }
    }
    // PlayIdleAnimations (0x6872C0) and the IK slope flag are not ported.
}

float PlayerControl::ControlButtonSprint(const PadInput& pad, const PlayerControlInputs& in, SprintType type) {
    auto& s = state_;
    const auto& set = kSprintSets[static_cast<int>(type)];
    bool canSprint = false;
    if (!s.sprintDisabled && (s.moveSpeed > 0.f || s.timeCanRun > 0.f)) {
        canSprint = true;
    }
    if (pad.SprintJustDown() && canSprint) {
        const float sum = set.tap + s.moveSpeed;
        s.moveSpeed = set.maximum < sum ? set.maximum : sum;
    } else if (pad.GetSprint() && canSprint) {
        const float value = s.moveSpeed - in.timeStep * set.holdDecay;
        s.moveSpeed = 1.f > value ? 1.f : value;
    } else if (s.moveSpeed > 0.f) {
        const float value = s.moveSpeed - in.timeStep * set.releaseDecay;
        s.moveSpeed = 0.f > value ? 0.f : value;
    }

    float ratio = 1.f;
    float rate = set.rateLow;
    if (s.moveSpeed > set.threshold) {
        ratio = s.moveSpeed / set.threshold;
        rate = set.rateHigh;
        if (!(ratio > 0.f)) {
            return 0.f;
        }
    } else if (!(s.moveSpeed > 0.f) || !canSprint) {
        return 0.f;
    }
    if (HandleSprintEnergy(true, rate, in)) {
        float over = ratio - 1.f;
        if (0.f > over) {
            over = 0.f;
        }
        return over * set.speedScale + 1.f;
    }
    s.moveSpeed = 0.f;
    return 0.f;
}

float PlayerControl::GetButtonSprintResults(SprintType type) const {
    const float counter = state_.moveSpeed;
    if (counter > kSprintThreshold) {
        float over = counter / kSprintThreshold - 1.f;
        if (0.f > over) {
            over = 0.f;
        }
        return over * kSprintSets[static_cast<int>(type)].speedScale + 1.f;
    }
    return counter > 0.f ? 1.f : 0.f;
}

bool PlayerControl::HandleSprintEnergy(bool sprint, float rate, const PlayerControlInputs& in) {
    auto& s = state_;
    if (sprint) {
        if (in.doesNotGetTired || s.adrenaline || rate == 0.f) {
            return true;
        }
        if (!(s.timeCanRun > -150.f)) {
            return false;
        }
        const float value = s.timeCanRun - in.timeStep * rate;
        s.timeCanRun = -150.f > value ? -150.f : value; // max() at 0x420800
        return true;
    }
    if (in.timeCanRunMax > s.timeCanRun) {
        s.timeCanRun = in.timeStep * rate * 0.5f + s.timeCanRun;
    }
    return false;
}

void PlayerControl::CalculateNewHeading(const PlayerControlInputs& in) {
    auto& s = state_;
    if (in.inTheAir || in.landing || in.pedState == 0x36 || in.pedState == 0x37 || in.pedState == 0x3F) {
        return;
    }
    const float limit = s.headingChangeRate * kDegToRad * in.timeStep;
    s.currentRotation = LimitRadianAngle(s.currentRotation);
    float aim = LimitRadianAngle(s.aimingRotation);
    if (s.currentRotation + kPi < aim) {
        aim -= kTwoPi;
    } else if (s.currentRotation - kPi > aim) {
        aim += kTwoPi;
    }
    const float delta = aim - s.currentRotation;
    // Players use a turn factor of exactly 1 (CPed +0x564), so the step is the limit.
    if (delta > limit) {
        s.currentRotation = limit + s.currentRotation;
    } else if (-1.f * limit > delta) {
        s.currentRotation = s.currentRotation - limit;
    } else {
        s.currentRotation = delta + s.currentRotation;
    }
    if (s.moveState == PedMoveState::TurnL || s.moveState == PedMoveState::TurnR) {
        s.moveState = PedMoveState::Still;
    }
}

void PlayerControl::UpdateSprintEnergy(const PlayerControlInputs& in) {
    auto& s = state_;
    switch (s.moveState) {
    case PedMoveState::None: // the in-vehicle branch is not part of the on-foot player
    case PedMoveState::Sprint:
        break;
    case PedMoveState::Run:
        if (in.timeCanRunMax > s.timeCanRun) {
            s.timeCanRun = in.timeStep * 0.15f + s.timeCanRun;
        }
        break;
    default:
        HandleSprintEnergy(false, 1.f, in);
    }
}


namespace {
// CTaskSimpleFight commands PlayerControlFighter gives (sa::fight_command in Fight.h).
namespace fighter_command {
constexpr std::int8_t Forward = 3, Left = 4, Back = 5, Right = 6, EndLeisure = 15, WalkAway = 16, RunAway = 17,
                      EndDuck = 18;
}
// The game runs the x87 at single precision (control word 0x7F): every add, multiply and square
// root rounds to float, only FSIN / FCOS keep their extended result until the next multiply.
// The step towards a target value with the clamp of 0x6879D1 / 0x687836: |target - v| within
// the step takes the target, otherwise v moves by the step towards it.
void FighterApproach(float& value, float difference, float target, float step) {
    if (std::fabs(difference) <= step) {
        value = target;
    } else if (static_cast<float>(difference) <= 0.f) {
        value = value - step;
    } else {
        value = step + value;
    }
}
} // namespace

FighterOutputs PlayerControl::PlayerControlFighter(const PadInput& pad, const FighterInputs& in) {
    auto& s = state_;
    FighterOutputs out;
    const std::int16_t leftRight = pad.GetPedWalkLeftRight();
    const std::int16_t upDown = pad.GetPedWalkUpDown();
    float x = static_cast<float>(leftRight) * 0.0078125f; // [esp+0x24]
    float y = static_cast<float>(upDown) * 0.0078125f;    // [esp+0x28]
    const float step = in.timeStep * 0.07f;
    float length = 0.f; // [esp+0x3c]
    if (in.use2PlayerControls) {
        // CGameLogic::IsPlayerAllowedToGoInThisDirection's branch for the second player.
        out.twoPlayerNotPorted = true;
        return out;
    }
    const bool targeting = in.hasTarget || (in.mouse3rdPerson && pad.GetTarget());
    if (targeting) {
        // 0x6876F4: the stick turned from the camera's frame into the ped's.
        length = std::sqrt(x * x + y * y);
        if (length > 0.f) {
            if (length > 1.f) {
                length = 1.f;
            }
            const float angle = GetRadianAngleBetweenPoints(0.f, 0.f, -x, y) - in.cameraOrientation;
            const double limited = LimitRadianAngle(angle);
            const double sine = -std::sin(limited), cosine = std::cos(limited);
            const auto turn = [&](float a, float b, float c) {
                const float sum = static_cast<float>(cosine * b) + static_cast<float>(sine * a);
                return (sum + c * 0.f) * length;
            };
            x = turn(in.rightX, in.rightY, in.rightZ);
            y = -turn(in.forwardX, in.forwardY, in.forwardZ);
        }
        // 0x6879D1: the stance's step follows the stick at 0.07 a time step.
        FighterApproach(s.fightMoveY, y - s.fightMoveY, y, step);
        FighterApproach(s.fightMoveX, x - s.fightMoveX, x, step);
        bool end = false;
        if (in.hasTarget) {
            const float dx = in.targetX - in.positionX, dy = in.targetY - in.positionY, dz = in.targetZ - in.positionZ;
            end = dz * dz + dy * dy + dx * dx > 16.f && in.lastCommand < 11;
        }
        if (end || pad.GetSprint() || in.weaponFires) {
            // 0x687AE1: run away, walk away (stick pulled back) or leave the stance.
            out.command = pad.GetSprint() ? fighter_command::RunAway
                          : y < -0.5f   ? fighter_command::WalkAway
                                        : fighter_command::EndLeisure;
            return out;
        }
    } else {
        // 0x6877D5: the stick turns the ped; pushed forward, the stance steps forward.
        const float angle = GetRadianAngleBetweenPoints(0.f, 0.f, -static_cast<float>(leftRight),
                                                        static_cast<float>(upDown));
        length = std::sqrt(x * x + y * y);
        bool move = true;
        if (length > 1.f) {
            length = 1.f;
        } else if (length == 0.f) {
            s.fightMoveX = 0.f;
            s.fightMoveY = 0.f;
            move = false;
        }
        if (move && !(y > 0.f)) {
            FighterApproach(s.fightMoveY, -length - s.fightMoveY, -length, step);
            s.fightMoveX = 0.f;
            s.aimingRotation = LimitRadianAngle(angle - in.cameraOrientation);
        }
        // 0x6878D3: idle time with the stick not pulled back and no attack under way.
        if (!in.hasTarget && !(y > 0.f) && in.lastCommand < 11) {
            // _ftol of timeStep * 0.02 * 1000, rounded to float: 20 ms a 1.0 time step.
            s.onFootTimer += static_cast<std::int32_t>(in.timeStep * 0.02f * 1000.f);
        } else {
            s.onFootTimer = 0;
        }
        const bool idle = !pad.GetSprint() && !pad.GetDuck() && !in.weaponFires && !(y > 0.f);
        if (!idle || !(static_cast<float>(static_cast<std::uint32_t>(s.onFootTimer)) < 2000.f)) {
            // 0x687967: leave the stance, or duck out of it.
            const std::int8_t end = length > 0.5f ? fighter_command::WalkAway : fighter_command::EndLeisure;
            out.canDuckAsked = pad.DuckJustDown();
            if (out.canDuckAsked && in.canDuck) {
                out.duckRequested = true;
                out.command = fighter_command::EndDuck;
                return out;
            }
            out.command = end;
            return out;
        }
    }
    // 0x687B6C: the larger of the two steps picks the stance move.
    if (std::fabs(s.fightMoveY) > 0.f && std::fabs(s.fightMoveY) > std::fabs(s.fightMoveX)) {
        out.command = s.fightMoveY < 0.f ? fighter_command::Forward : fighter_command::Back;
    } else if (std::fabs(s.fightMoveX) > 0.f) {
        out.command = s.fightMoveX > 0.f ? fighter_command::Right : fighter_command::Left;
    }
    return out;
}
}
