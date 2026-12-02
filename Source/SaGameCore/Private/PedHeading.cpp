// CPed::CalculateNewVelocity's heading turn (docs/notes/ped-heading.ru.md).

#include "PedHeading.h"

#include "PlayerControl.h"

#include <cmath>

namespace sa {

namespace {

constexpr float kDegToRad = 0.017453292f;  // 0x8595EC
constexpr float kPi = 3.1415927f;          // 0x858CB8
constexpr float kTwoPi = 6.2831855f;       // 0x858CBC
constexpr float kFactorMin = 0.1f;         // 0x86C284
constexpr float kFactorRamp = 0.1f;        // 0x86C288, per 1/50 s
constexpr float kHalf = 0.5f;              // 0x858B8C

bool IsPlayerType(std::int32_t pedType) {
    return pedType == 0 || pedType == 1;
}

} // namespace

// 0x5E4C50 .. 0x5E4F3D. The x87 runs at the game's precision control (24 bits), so every
// operation rounds to float as here.
void CalculateNewHeading(PedHeadingState& s, const PedHeadingInputs& in) {
    if (in.inAirOrLanding || in.pedState == 0x36 || in.pedState == 0x37 || in.pedState == 0x3F) {
        return;
    }
    const float limit = in.headingChangeRate * kDegToRad * in.timeStep;
    s.current = LimitRadianAngle(s.current);
    float goal = LimitRadianAngle(s.goal);
    if (s.current + kPi < goal) {
        goal = goal - kTwoPi;
    } else if (s.current - kPi > goal) {
        goal = goal + kTwoPi;
    }
    const float delta = goal - s.current;
    const bool player = IsPlayerType(in.pedType);
    if (player) {
        s.turnFactor = 1.0f;
    } else if (delta >= 0.0f) {
        if (s.turnFactor < 0.0f) {
            s.turnFactor = kFactorMin;
        }
    } else if (delta < 0.0f && s.turnFactor > 0.0f) {
        s.turnFactor = -kFactorMin;
    }
    bool turned = false;
    const float step = std::fabs(s.turnFactor) * limit;
    if (delta > step) {
        s.current = step + s.current;
        s.turnFactor = in.timeStep * kFactorRamp + s.turnFactor;
        if (s.turnFactor > 1.0f) {
            s.turnFactor = 1.0f;
        }
        turned = true;
    } else if (-1.0f * step > delta) {
        s.current = s.current - step;
        s.turnFactor = s.turnFactor - in.timeStep * kFactorRamp;
        if (s.turnFactor < -1.0f) {
            s.turnFactor = -1.0f;
        }
        turned = true;
    } else if (!player && kFactorMin * limit < std::fabs(delta)) {
        s.current = delta * kHalf + s.current;
        s.turnFactor = s.turnFactor * kHalf;
    } else {
        s.current = delta + s.current;
        const float share = std::fabs(delta) / limit;
        s.turnFactor = kFactorMin <= share ? share : kFactorMin;
    }
    const bool standing = s.moveState == pedheadingmove::Still || s.moveState == pedheadingmove::None;
    if (!player && standing && turned && !in.useGunTask && !in.fightingTask) {
        s.moveState = delta > 0.0f ? pedheadingmove::TurnL : pedheadingmove::TurnR;
    } else if (s.moveState == pedheadingmove::TurnL || s.moveState == pedheadingmove::TurnR) {
        s.moveState = pedheadingmove::Still;
    }
}

// 0x668060: done once |LimitRadianAngle(|heading - current|)| < tolerance.
bool HeadingAchieved(float heading, float current, float tolerance) {
    return !(tolerance <= std::fabs(LimitRadianAngle(std::fabs(heading - current))));
}

} // namespace sa
