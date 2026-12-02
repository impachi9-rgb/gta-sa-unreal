// CPed::CalculateNewVelocity's heading turn (PedHeading.h, bug 320): behaviour checks, and with a
// fixture from tools/prepare_ped_heading_oracle.py the executable's own results, bit for bit.
#include "PedHeading.h"
#include "PlayerControl.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

float FromBits(std::uint32_t value) {
    float f;
    std::memcpy(&f, &value, sizeof f);
    return f;
}

std::uint32_t Bits(float f) {
    std::uint32_t value;
    std::memcpy(&value, &f, sizeof value);
    return value;
}

constexpr float kPi = 3.14159265f;

// A ped wedged between two cars: its goal flips between two corners every step (the walk round
// of each car turns it to that car's corner). The heading must stay bounded per second and swing
// by little, not snap from corner to corner.
void WedgedPed(float timeStep) {
    sa::PedHeadingState s;
    s.current = 0.0f;
    sa::PedHeadingInputs in;
    in.headingChangeRate = 7.5f; // STAT_STD_FEMALE's rate in ped.dat
    in.timeStep = timeStep;
    const int steps = static_cast<int>(std::lround(50.0f / timeStep)); // one second
    float total = 0.0f, lowest = 0.0f, highest = 0.0f;
    for (int k = 0; k < steps; ++k) {
        s.goal = (k % 2 == 0) ? 1.4f : -1.4f;
        const float before = s.current;
        sa::CalculateNewHeading(s, in);
        total += std::fabs(sa::LimitRadianAngle(s.current - before));
        lowest = std::fmin(lowest, s.current);
        highest = std::fmax(highest, s.current);
    }
    // The factor never ramps past 0.1 while the side flips: at most 0.1 * 7.5 deg per 1/50 s.
    const float bound = 0.1f * 7.5f * 0.017453292f * 50.0f * 1.001f;
    std::printf("wedged ped at time step %.3f: %.3f rad turned in 1 s (bound %.3f), swing %.4f rad\n", timeStep, total,
                bound, highest - lowest);
    Check(total <= bound, "a ped whose goal flips every step turns at most 0.1 of its rate");
    Check(highest - lowest < 0.05f, "a ped whose goal flips every step does not swing between the corners");
}

// A full turn takes about the same game time whatever the step (the factor ramps per 1/50 s).
float TimeToTurn(float timeStep, float angle) {
    sa::PedHeadingState s;
    s.goal = angle;
    sa::PedHeadingInputs in;
    in.headingChangeRate = 7.5f;
    in.timeStep = timeStep;
    float t = 0.0f;
    for (int k = 0; k < 10000 && std::fabs(s.current - angle) > 1e-4f; ++k) {
        sa::CalculateNewHeading(s, in);
        t += timeStep / 50.0f;
    }
    return t;
}

void Behaviour() {
    WedgedPed(50.0f / 30.0f);
    WedgedPed(1.0f);
    const float at30 = TimeToTurn(50.0f / 30.0f, kPi * 0.75f), at50 = TimeToTurn(1.0f, kPi * 0.75f),
                at60 = TimeToTurn(50.0f / 60.0f, kPi * 0.75f);
    std::printf("135 degree turn: %.3f s at 30 Hz, %.3f s at 50 Hz, %.3f s at 60 Hz\n", at30, at50, at60);
    Check(std::fabs(at30 - at50) < 0.1f && std::fabs(at60 - at50) < 0.1f, "the turn takes the same time at any step");
    Check(at50 > 0.3f && at50 < 1.5f, "a 135 degree turn of a civilian takes about half a second");

    // The direction: the shorter way round, through +-pi.
    sa::PedHeadingState s;
    s.current = 3.0f;
    s.goal = -3.0f;
    sa::PedHeadingInputs in;
    sa::CalculateNewHeading(s, in);
    Check(s.current > 3.0f || s.current < -3.0f + 1e-3f, "the turn crosses pi the short way");

    // Standing peds play the turn: TURN_L for a left (positive) turn, back to STILL when done.
    s = {};
    s.goal = 1.0f;
    s.moveState = sa::pedheadingmove::Still;
    sa::CalculateNewHeading(s, in);
    Check(s.moveState == sa::pedheadingmove::TurnL, "a standing ped turning left is TURN_L");
    s.goal = s.current;
    sa::CalculateNewHeading(s, in);
    Check(s.moveState == sa::pedheadingmove::Still, "TURN_L ends in STILL");

    Check(!sa::HeadingAchieved(1.0f, 0.0f, 0.1f), "a heading 1 rad away is not achieved");
    Check(sa::HeadingAchieved(1.0f, 0.95f, 0.1f), "a heading within the tolerance is achieved");
    Check(sa::HeadingAchieved(0.02f, 0.02f - 2.0f * kPi, 0.1f), "a full turn apart is the same heading");
}

int Compare(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::printf("cannot read %s\n", path);
        return 1;
    }
    std::string text;
    int cases = 0, bad = 0;
    while (std::getline(file, text)) {
        std::istringstream words(text);
        std::string kind;
        words >> kind;
        if (kind == "limit") {
            std::uint32_t heading, current, limited;
            words >> std::hex >> heading >> current >> limited;
            ++cases;
            const float port = sa::LimitRadianAngle(std::fabs(FromBits(heading) - FromBits(current)));
            if (Bits(port) != limited && ++bad <= 10) {
                std::printf("limit %08x %08x: port %08x, exe %08x\n", heading, current, Bits(port), limited);
            }
            continue;
        }
        if (kind != "step" && kind != "seq") {
            continue;
        }
        std::uint32_t rate, timeStep, current, goal, factor, outCurrent, outGoal, outFactor;
        int pedType, pedState, air, useGun, fighting, move, outMove;
        words >> std::hex >> rate >> timeStep >> std::dec >> pedType >> pedState >> air >> useGun >> fighting >> std::hex >>
            current >> goal >> factor >> std::dec >> move >> std::hex >> outCurrent >> outGoal >> outFactor >> std::dec >>
            outMove;
        if (!words) {
            continue;
        }
        ++cases;
        sa::PedHeadingState s{FromBits(current), FromBits(goal), FromBits(factor), move};
        sa::PedHeadingInputs in;
        in.headingChangeRate = FromBits(rate);
        in.timeStep = FromBits(timeStep);
        in.pedType = pedType;
        in.pedState = pedState;
        in.inAirOrLanding = air != 0;
        in.useGunTask = useGun != 0;
        in.fightingTask = fighting != 0;
        sa::CalculateNewHeading(s, in);
        // The goal is not written by the turn (the exe keeps m_fHeadingGoal as it was).
        if ((Bits(s.current) != outCurrent || Bits(s.goal) != outGoal || Bits(s.turnFactor) != outFactor ||
             s.moveState != outMove) &&
            ++bad <= 10) {
            std::printf("%s: %s\n  port %08x %08x %08x %d\n", kind.c_str(), text.c_str(), Bits(s.current), Bits(s.goal),
                        Bits(s.turnFactor), s.moveState);
        }
    }
    std::printf("ped heading oracle: %d cases, %d differ\n", cases, bad);
    return cases > 0 && bad == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        return Compare(argv[1]);
    }
    Behaviour();
    std::printf("%s\n", failures == 0 ? "ped heading behaviour: ok" : "ped heading behaviour: FAILED");
    return failures == 0 ? 0 : 1;
}
