#include "Stats.h"
#include "DataScan.h"
#include "Fight.h"
#include "PedClimb.h"
#include "PedJump.h"
#include "PedPhysics.h"
#include "PedPhysicsInternal.h"
#include "PlayerControl.h"
#include "SurfaceHandlingText.h"
#include "WeaponInfo.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

// Existing gameplay was read from the reviewed gta_sa.exe. The CStats query additions
// use Almamu/gtasa-pc-matching b9840f3f9d4783aeb12f178732f70dabe4159495,
// src/Game/Core/Stats.cpp (GPL-3.0); also consulted gta-reversed Stats.cpp,
// 7beed6d04dc4a113dcce06e096c1d432882896de. See docs/notes/stats.ru.md.
/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
namespace sa {
namespace {
std::int64_t Ftol(float v) {
    if (!std::isfinite(v) || static_cast<double>(v) >= 9223372036854775808. ||
        static_cast<double>(v) < -9223372036854775808.)
        return INT64_MIN;
    return static_cast<std::int64_t>(v);
}
std::int32_t Short(float v) {
    return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(Ftol(v)));
}
std::int32_t WrapAdd(std::int32_t a, std::int32_t b) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}
float Nonnegative(float x) {
    return x > 0.f ? x : 0.f;
}
float Magnitude(const Vector3 &v) {
    return std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
}
} // namespace
void Stats::Init() {
    floats.fill(0.f);
    ints.fill(0);
    messageDisplayed = false;
    floats[stat::MaxHealth] = 569.f;
    CheckForStatsMessage();
    floats[stat::Stamina] = 100.f;
    CheckForStatsMessage();
    pedsKilled.fill(0);
    missionsAttempted.fill(0);
    lastMission.fill(0);
    for (auto c : {Sprint, CycleStamina, SwimStamina, Driving, Flying, Boat, Bike, Fat, Running})
        counters[c] = 0;
}
bool Stats::LoadActionReactionStats(std::string_view text, std::string *error) {
    datafile::Lines input(text, false);
    datascan::Frame frame(256);
    for (std::string line; input.Next(line);) {
        if (line.empty() || line[0] == '#')
            continue;
        frame.Scan(line, "%d %s %f", {8, 12, 4});
        const auto id = frame.Get<std::int32_t>(8);
        if (id < 0 || id >= 59) {
            if (error)
                *error = "ar_stats index exceeds native table";
            return false;
        }
        reactions[static_cast<std::size_t>(id)] = frame.Get<float>(4);
    }
    return true;
}
bool Stats::LoadStatUpdateConditions(std::string_view text, std::string *error) {
    messageCount = 0;
    datafile::Lines input(text, false);
    datascan::Frame frame(256);
    for (std::string line; input.Next(line);) {
        if (line.empty() || line[0] == '#')
            continue;
        frame.Scan(line, "%d %s %s %f %s", {0x14, 0x38, 0x2C, 0x18, 0x24});
        const auto key = frame.String(0x24), condition = frame.String(0x2C);
        if (messageCount >= 128 || key.size() > 7) {
            if (error)
                *error = "statdisp record exceeds native storage";
            return false;
        }
        auto &m = messages[messageCount++];
        m.id = frame.Get<std::uint16_t>(0x14);
        m.displayed = false;
        m.value = frame.Get<float>(0x18);
        if (condition == "lessthan")
            m.condition = 0;
        else if (condition == "morethan")
            m.condition = 1;
        std::copy(key.begin(), key.end(), m.key.begin());
        m.key[key.size()] = 0;
    }
    return true;
}
float Stats::GetStatValue(std::uint16_t id) const {
    if (IsStatFloat(id))
        return floats[id];
    assert(id >= 120 && id < 343); // native indices 82..119 alias unrelated globals; not a public stat
    return id >= 120 && id < 343 ? static_cast<float>(ints[id - 120]) : 0.f;
}
void Stats::SetStatValue(std::uint16_t id, float value) {
    if (IsStatFloat(id))
        floats[id] = value;
    else {
        assert(id >= 120 && id < 343);
        if (id >= 120 && id < 343)
            ints[id - 120] = Short(value);
    }
    CheckForStatsMessage();
}
// CStats::GetStatID, 0x558DE0.
std::string Stats::GetStatID(std::uint16_t id) {
    return std::string(IsStatFloat(id) ? "stat_f_" : "stat_i_") + std::to_string(id);
}
// CStats::GetTimesMissionAttempted, 0x558E70: MOV AL, not a 32-bit return.
std::uint8_t Stats::GetTimesMissionAttempted(std::uint8_t mission) const {
    assert(mission < missionsAttempted.size());
    return static_cast<std::uint8_t>(missionsAttempted[mission]);
}
// CStats::RegisterMissionAttempted, 0x558E80: native INC wraps; -1 is terminal.
void Stats::RegisterMissionAttempted(std::uint8_t mission) {
    assert(mission < missionsAttempted.size());
    auto& count = missionsAttempted[mission];
    if (count != -1) count = WrapAdd(count, 1);
}
// CStats::RegisterMissionPassed, 0x558EA0.
void Stats::RegisterMissionPassed(std::uint8_t mission) {
    assert(mission < missionsAttempted.size());
    missionsAttempted[mission] = -1;
}
// CStats::GetFullFavoriteRadioStationList, 0x558F90.
std::span<std::int32_t, 14> Stats::GetFullFavoriteRadioStationList() {
    return favoriteRadio;
}
// CStats::SafeToShowThisStat, 0x559590. CLocalisation::GermanGame is an explicit input.
bool Stats::SafeToShowThisStat(std::uint8_t id, bool germanGame) {
    if (!germanGame) return true;
    switch (id) {
    case 167: case 168: case 177:
    case 205: case 206: case 207: case 208: case 209:
        return false;
    default:
        return true;
    }
}
// CStats::CheckForThreshold, 0x5595F0. The native unordered branches preserve stored.
bool Stats::CheckForThreshold(float& stored, float value) {
    if (value > stored + 40.f || value < stored - 40.f) {
        stored = value;
        return true;
    }
    return false;
}
// CStats::IsStatCapped, 0x559630.
bool Stats::IsStatCapped(std::uint16_t id) {
    switch (id) {
    case 65:
    case 66:
    case 67:
    case 21:
    case 22:
    case 23:
    case 24:
    case 25:
    case 69:
    case 70:
    case 71:
    case 72:
    case 73:
    case 74:
    case 75:
    case 76:
    case 77:
    case 78:
    case 79:
    case 80:
    case 164:
    case 165:
    case 160:
    case 223:
    case 225:
    case 229:
    case 233:
    case 241:
    case 242:
    case 243:
    case 244:
    case 230:
        return true;
    default:
        return false;
    }
}
void Stats::ReactionIncrement(std::uint16_t id) {
    switch (static_cast<std::uint8_t>(id)) {
    case 22:
    case 225:
        if (GetStatValue(165) < 0.f) {
            floats[21] = Nonnegative(floats[21] - 23.f);
            CheckForStatsMessage();
        }
        break;
    case 165:
        if (GetStatValue(165) > 1000.f)
            IncrementStat(21, GetStatValue(165) - 1000.f);
        break;
    }
}
void Stats::IncrementStat(std::uint16_t id, float value) {
    if (!(value > 0.f))
        return;
    if (IsStatFloat(id)) {
        auto &x = floats[id];
        x = value + x;
        if (IsStatCapped(id) && !(x < 1000.f))
            x = 1000.f;
    } else if (id == 335) {
        float hunger = static_cast<float>(player.hunger) - value * .5f;
        hunger = std::clamp(hunger, 0.f, 36.f);
        player.hunger = static_cast<std::int16_t>(Ftol(hunger));
        const auto needed =
            static_cast<std::int32_t>(Ftol(static_cast<float>(player.maxHealth) - player.health));
        if (!(value < static_cast<float>(needed))) {
            value = static_cast<float>(needed);
            player.hunger = 0;
        }
        player.health = value + player.health;
        UpdateStatsAddToHealth(static_cast<std::uint32_t>(Ftol(value)));
    } else if (id == 245) {
        const auto needed =
            static_cast<std::int32_t>(Ftol(static_cast<float>(player.maxHealth) - player.health));
        IncrementStat(335, value);
        if (value > static_cast<float>(needed))
            IncrementStat(21, (value - static_cast<float>(needed)) * .5f);
    } else {
        assert(id >= 120 && id < 343);
        if (id < 120 || id >= 343)
            return;
        auto &x = ints[id - 120];
        x = WrapAdd(x, Short(value));
        if (IsStatCapped(id)) {
            float f = static_cast<float>(x);
            if (!(f < 1000.f))
                f = 1000.f;
            x = static_cast<std::int32_t>(Ftol(f));
        }
    }
    ReactionIncrement(id);
    CheckForStatsMessage();
}
void Stats::DecrementStat(std::uint16_t id, float value) {
    if (!(value > 0.f))
        return;
    if (IsStatFloat(id))
        floats[id] = Nonnegative(floats[id] - value);
    else {
        assert(id >= 120 && id < 343);
        if (id < 120 || id >= 343)
            return;
        const auto sub = std::bit_cast<std::int32_t>(0u - static_cast<std::uint32_t>(Short(value)));
        ints[id - 120] =
            static_cast<std::int32_t>(Ftol(Nonnegative(static_cast<float>(WrapAdd(ints[id - 120], sub)))));
    }
    if (static_cast<std::uint8_t>(id) == 165 && GetStatValue(165) < 0.f)
        DecrementStat(21, 23.f);
    CheckForStatsMessage();
}
void Stats::ModifyStat(std::uint16_t id, float value) {
    if (!(value >= 0.f))
        DecrementStat(id, -value);
    else
        IncrementStat(id, value);
}
void Stats::CheckForStatsMessage() {
    if (controlsDisabled || !showUpdates || wideScreen || replay || helpDisplayed || menuInUse)
        return;
    for (std::size_t i = 0; i < std::min<std::size_t>(messageCount, 128); ++i) {
        auto &m = messages[i];
        if (m.displayed)
            continue;
        const float value = GetStatValue(m.id);
        if (m.condition ? value >= m.value : value <= m.value) {
            m.displayed = true;
            if (report)
                report({std::string(m.key.data()), false, m.id, 0.f, 0.f});
            messageDisplayed = true;
        }
    }
}
void Stats::DisplayScriptStatUpdateMessage(bool increase, std::uint16_t id, float difference) {
    if (controlsDisabled || !showUpdates || wideScreen || helpDisplayed || messageDisplayed || menuInUse) {
        messageDisplayed = false;
        return;
    }
    if (IsStatCapped(id) && GetStatValue(id) >= 1000.f)
        return;
    float maximum{};
    if (id == 64)
        maximum = 1000.f;
    else if (id == 210)
        maximum = 10.f;
    else if (id >= 252 && id <= 257)
        maximum = 100.f;
    else if (id == 336) {
        if (!player.exists)
            return;
        difference = static_cast<float>(std::min<int>(FindMaxNumberOfGroupMembers(), player.groupMembers));
        maximum = 1000.f;
    } else {
        switch (id) {
        case 21:
        case 22:
        case 23:
        case 24:
        case 25:
        case 69:
        case 70:
        case 71:
        case 72:
        case 73:
        case 74:
        case 75:
        case 76:
        case 77:
        case 78:
        case 79:
        case 81:
        case 160:
        case 164:
        case 165:
        case 223:
        case 225:
        case 229:
        case 230:
        case 233:
            if (!(difference > 1.f))
                return;
            maximum = 1000.f;
            break;
        default:
            return;
        }
    }
    if (report)
        report({{}, increase, id, difference, maximum});
}
std::uint32_t Stats::StepMilliseconds() const {
    return static_cast<std::uint32_t>(Ftol((timeStep * .02f) * 1000.f));
}
bool Stats::SkillTick(Counter counter, float seconds, std::uint16_t id, float amount) {
    if (seconds * 1000.f < static_cast<float>(counters[counter])) {
        counters[counter] = 0;
        IncrementStat(id, amount);
        DisplayScriptStatUpdateMessage(true, id, amount);
        return true;
    }
    return false;
}
void Stats::UpdateFatAndMuscleStats(std::uint32_t activity) {
    if (reactions[42] * 1000.f < static_cast<float>(counters[Fat])) {
        counters[Fat] = 0;
        if (floats[21] > 0.f) {
            if (reactions[23] > 0.f) {
                floats[21] = Nonnegative(floats[21] - reactions[23]);
                CheckForStatsMessage();
            }
            IncrementStat(23, reactions[9]);
            if (fatMessageState == 1) {
                fatMessageState = 2;
                DisplayScriptStatUpdateMessage(true, 23, reactions[9]);
            } else {
                fatMessageState = 1;
                DisplayScriptStatUpdateMessage(false, 21, reactions[23]);
            }
        } else {
            if (reactions[24] > 0.f) {
                floats[23] = Nonnegative(floats[23] - reactions[24]);
                CheckForStatsMessage();
            }
            fatMessageState = 3;
            DisplayScriptStatUpdateMessage(false, 23, reactions[24]);
        }
    } else
        counters[Fat] += (StepMilliseconds() * activity) / 10u;
    if (!SkillTick(Health, reactions[45], 24, reactions[11]))
        counters[Health] += StepMilliseconds();
}
void Stats::UpdateStatsWhenRunning() {
    UpdateFatAndMuscleStats(static_cast<std::uint32_t>(Ftol(reactions[31])));
    if (!SkillTick(Running, reactions[36], 22, reactions[3]))
        counters[Running] += StepMilliseconds();
}
void Stats::UpdateStatsWhenSprinting() {
    UpdateFatAndMuscleStats(static_cast<std::uint32_t>(Ftol(reactions[30])));
    if (!SkillTick(Sprint, reactions[35], 22, reactions[2]))
        counters[Sprint] += StepMilliseconds();
}
void Stats::UpdateStatsWhenSwimming(bool underwater, bool fast) {
    UpdateFatAndMuscleStats(static_cast<std::uint32_t>(Ftol(reactions[underwater || fast ? 29 : 28])));
    if (!SkillTick(SwimStamina, reactions[34], 22, reactions[1]))
        counters[SwimStamina] += StepMilliseconds();
    if (underwater && !SkillTick(SwimUnderwater, reactions[44], 225, reactions[10]))
        counters[SwimUnderwater] += StepMilliseconds();
}
void Stats::UpdateStatsWhenCycling(bool sprint, const StatsVehicle &v) {
    if (std::fabs(v.gasPedal) > 0.f || sprint) {
        UpdateFatAndMuscleStats(static_cast<std::uint32_t>(Ftol(reactions[sprint ? 27 : 26])));
        if (!SkillTick(CycleStamina, reactions[33], 22, reactions[0]))
            counters[CycleStamina] += StepMilliseconds();
    }
    if (SkillTick(CycleSkill, reactions[39], 230, reactions[6]))
        return;
    const float squared =
        (v.velocity.x * v.velocity.x + v.velocity.y * v.velocity.y) + v.velocity.z * v.velocity.z;
    float multiplier = 0.f;
    if (v.wheelsOnGround < 2 && squared > .05f * .05f)
        multiplier = 3.f;
    else if (squared > .2f * .2f)
        multiplier = sprint ? 1.5f : 1.f;
    if (multiplier > 0.f)
        counters[CycleSkill] += static_cast<std::uint32_t>(Ftol(static_cast<float>(
            std::ceil(static_cast<double>(multiplier * static_cast<float>(StepMilliseconds()))))));
}
void Stats::UpdateStatsWhenDriving(const StatsVehicle &v) {
    if (SkillTick(Driving, reactions[37], 160, reactions[4]))
        return;
    const float speed = Magnitude(v.velocity);
    const bool high = speed > .8f || (v.vehicleType == 0 && !v.onGround);
    if (high || speed > .2f) {
        const float added = static_cast<float>(StepMilliseconds()) * (high ? 1.5f : .5f);
        counters[Driving] = static_cast<std::uint32_t>(Ftol(added + static_cast<float>(counters[Driving])));
    }
}
void Stats::UpdateStatsWhenFlying(const StatsVehicle &v) {
    if (v.vehicleType != 0)
        return;
    if (SkillTick(Flying, reactions[38], 223, reactions[5]) || v.onGround)
        return;
    const float speed = Magnitude(v.velocity);
    const bool high = speed > 1.3f || v.upZ < 0.f;
    if (high || speed > .5f) {
        const float added = static_cast<float>(StepMilliseconds()) * (high ? 1.5f : .5f);
        counters[Flying] = static_cast<std::uint32_t>(Ftol(added + static_cast<float>(counters[Flying])));
    }
}
void Stats::UpdateStatsWhenOnMotorBike(const StatsVehicle &v) {
    if (SkillTick(Bike, reactions[40], 229, reactions[7]))
        return;
    const float speed = Magnitude(v.velocity);
    const bool high = speed > .6f || (v.wheelsOnGround < 3 && speed > .1f);
    if (high || speed > .2f) {
        const float added = static_cast<float>(StepMilliseconds()) * (high ? 1.5f : .5f);
        counters[Bike] = static_cast<std::uint32_t>(Ftol(added + static_cast<float>(counters[Bike])));
    }
}
void Stats::UpdateStatsWhenWeaponHit(std::int32_t type) {
    const auto id = WeaponInfoTable::SkillStatIndex(type);
    assert(id >= 69 && id <= 79);
    if (id < 69 || id > 79)
        return;
    if (twoPlayer || !(GetStatValue(static_cast<std::uint16_t>(id)) < 1000.f))
        return;
    const auto index = static_cast<std::uint32_t>(id - 69);
    IncrementStat(static_cast<std::uint16_t>(id), reactions[12 + index]);
    if (counters[LastWeapon] != index) {
        counters[LastWeapon] = index;
        counters[Weapon] = 0;
        return;
    }
    if (static_cast<float>(counters[Weapon]) > reactions[46 + index]) {
        DisplayScriptStatUpdateMessage(true, static_cast<std::uint16_t>(id),
                                       static_cast<float>(counters[Weapon]) * reactions[12 + index]);
        counters[Weapon] = 0;
    } else
        ++counters[Weapon];
}
void Stats::UpdateStatsWhenFighting() {
    UpdateFatAndMuscleStats(static_cast<std::uint32_t>(Ftol(reactions[32])));
}
void Stats::UpdateStatsAddToHealth(std::uint32_t amount) {
    counters[AddHealth] += amount;
    if (static_cast<float>(counters[AddHealth]) > reactions[58]) {
        IncrementStat(24, reactions[11]);
        DisplayScriptStatUpdateMessage(true, 24, reactions[11]);
        counters[AddHealth] = 0;
    }
}
void Stats::UpdateStatsOnRespawn() {
    if (static_cast<float>(counters[Death]) > reactions[57]) {
        if (floats[24] > 400.f) {
            IncrementStat(24, reactions[25]);
            DisplayScriptStatUpdateMessage(false, 24, reactions[25]);
        }
        counters[Death] = 0;
    } else
        ++counters[Death];
}
HungerResult Stats::WorkOutEnergyFromHunger(const HungerInputs &in) {
    // 0x56E610. The order of the early exits and of the clock comparisons is the executable's.
    HungerResult result;
    if (in.neverHungry)
        return result;
    HungerState &h = hungerState;
    if (!h.initialised) {
        h.initialised = true;
        h.lastHour = in.clockHours;
    }
    if (in.controlsDisabled || in.menuInUse || in.wideScreen || in.cutsceneRunning || in.coopGame ||
        in.remoteVehicle || !in.pedExists || in.attached)
        return result;
    const std::uint8_t last = h.lastHour; // DL at 0x56E6AC, compared again at 0x56E6E4
    if (in.clockHours != last) {
        if (player.hunger == 0)
            h.lastHungry = 0;
        player.hunger = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(player.hunger + 1));
    }
    if (player.hunger <= 48) {
        h.messageShown = false;
    } else {
        if (in.clockHours == last)
            return result; // 0x56E6EA jumps past the hour update
        result.rumble = true;
        if (!h.messageShown) {
            if (report) {
                StatsMessageEvent e;
                e.textKey = "NOTEAT";
                e.quickMessage = true; // SetHelpMessage(text, 1, 0, 1)
                e.addToBrief = true;
                report(e);
            }
            h.messageShown = true;
        } else {
            bool fatLost = false;
            if (GetStatValue(stat::Fat) > 0.f) { // FCOMP / TEST AH,0x41: NaN and 0 skip
                DecrementStat(stat::Fat, 25.f);
                DisplayScriptStatUpdateMessage(false, stat::Fat, 25.f);
                fatLost = true;
                if (h.lastHungry == 0)
                    h.lastHungry = static_cast<std::uint8_t>(static_cast<std::uint8_t>(player.hunger) + 24);
            }
            if (GetStatValue(stat::Muscle) > 0.f &&
                (static_cast<std::int32_t>(player.hunger) > static_cast<std::int32_t>(h.lastHungry) ||
                 h.lastHungry == 0)) {
                DecrementStat(stat::Muscle, 25.f);
                DisplayScriptStatUpdateMessage(false, stat::Muscle, 25.f);
            } else if (!fatLost) {
                player.health = player.health - 2.f; // FLD / FSUB 0x858CA0 / FSTP, float
            }
        }
    }
    if (in.clockHours != h.lastHour)
        h.lastHour = in.clockHours;
    return result;
}
// CStats::ConvertToMins, 0x559540.
std::int32_t Stats::ConvertToMins(std::int32_t value) {
    return value <= 59 ? 0 : value / 60;
}
// CStats::ConvertToSecs, 0x559560: NEG wraps for INT32_MIN.
std::int32_t Stats::ConvertToSecs(std::int32_t value) {
    return value <= 59
               ? (value < 0 ? std::bit_cast<std::int32_t>(0u - static_cast<std::uint32_t>(value)) : value)
               : value % 60;
}
std::int32_t Stats::FindMaxNumberOfGroupMembers() const {
    // 0x559A50: total respect (float stat 64) against six stored thresholds in turn; the first one
    // it is below gives the size. Each test is FCOMP + TEST AH,5 + JP, so a NaN passes them all.
    struct Step {
        float below;
        std::int32_t members;
    };
    static constexpr Step kSteps[] = {
        {10.f, 0},  // 0x85862C
        {60.f, 2},  // 0x858B34
        {160.f, 3}, // 0x858970
        {330.f, 4}, // 0x85A5B8
        {540.f, 5}, // 0x863FB4
        {800.f, 6}, // 0x8594DC
    };
    const float respect = floats[64];
    for (const Step& step : kSteps) {
        if (respect < step.below) {
            return step.members;
        }
    }
    return 7;
}
// CStats::GetPercentageProgress, 0x5591E0: FDIV precedes FMUL despite matching's expression.
float Stats::GetPercentageProgress() const {
    if (floats[1] == 0.f)
        return 0.f;
    // Both results stay on x87's stack: PC=24 keeps a wider exponent than float.
    const double ratio = pedphys::Round24(static_cast<double>(floats[0]) / floats[1]);
    const double value = pedphys::Round24(ratio * 100.0);
    return static_cast<float>(100.0 < value ? 100.0 : value);
}
void Stats::UpdateRespectStat(bool reset, bool maximumCheat, float gangTerritoryFraction,
                              std::int32_t taggedPercentage) {
    if (reset) {
        previousRespect = displayedRespect = -99.f;
        return;
    }
    float value = floats[68] * .4f;
    float denominator = GetStatValue(228);
    if (1.f > denominator)
        denominator = 1.f;
    float missions = GetStatValue(224) * 1000.f / denominator * .36f;
    value = value + missions;
    value = value + floats[65] * .03f;
    float gang = gangTerritoryFraction - .2f;
    if (0.f > gang)
        gang = 0.f;
    value = gang * 1250.f * .05f + value;
    float money = static_cast<float>(player.money) * .0000001f;
    if (1.f < money)
        money = 1.f;
    value = money * 1000.f * .05f + value;
    value = value + floats[23] * .03f;
    value = value + floats[66] * .03f;
    value = value +
            static_cast<float>(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(taggedPercentage) * 10u)) *
                .05f;
    if (value < 0.f)
        value = 0.f;
    if (maximumCheat)
        value = 1000.f;
    if (Ftol(previousRespect) == Ftol(value))
        return;
    floats[64] = value;
    CheckForStatsMessage();
    const auto threshold = [&]() { return CheckForThreshold(displayedRespect, value); };
    if (value <= displayedRespect && !(previousRespect < 2.f)) {
        if (previousRespect != -99.f && displayedRespect != -99.f && (threshold() || value < 2.f))
            DisplayScriptStatUpdateMessage(false, 64, value);
        if (value > previousRespect)
            displayedRespect = value;
    } else {
        if (previousRespect != -99.f && displayedRespect != -99.f && (threshold() || previousRespect < 2.f))
            DisplayScriptStatUpdateMessage(true, 64, value);
        if (value < previousRespect)
            displayedRespect = value;
    }
    previousRespect = value;
}
void Stats::UpdateSexAppealStat(bool maximumCheat, float weightedVehicleAppeal) {
    float value = weightedVehicleAppeal * .5f + floats[80] * .5f;
    if (value < 0.f)
        value = 0.f;
    else if (value > 1000.f)
        value = 1000.f;
    if (maximumCheat)
        value = 1000.f;
    floats[25] = value;
    CheckForStatsMessage();
}
float Stats::GetFatAndMuscleModifier(std::uint32_t ability) const {
    const float fat = floats[21], muscle = floats[23];
    switch (ability) {
    case 0:
        return static_cast<float>(ClimbFatModifier(fat));
    case 1:
        return ClimbSpeedModifier(fat, muscle);
    case 2:
        return JumpStatModifier(fat, muscle);
    case 3:
        return FightSpeedModifier(fat, muscle);
    case 4:
        return FightDamageModifier(fat, muscle);
    case 5: {
        float v = (fat - 200.f) * -1.f / (1000.f - 200.f) + 1.f;
        v = v + (muscle - 50.f) * .5f / (1000.f - 50.f);
        v = v + floats[22] * .001f * .5f;
        v = v + GetStatValue(230) * .001f * 1.f;
        if (v > 2.f)
            v = 2.f;
        return v < .25f ? .25f : v;
    }
    case 6: {
        float v = (fat - 200.f) * -.5f / (1000.f - 200.f) + 1.f;
        v = v + GetStatValue(230) * .001f * 1.f;
        if (v > 2.f)
            v = 2.f;
        return v < .5f ? .5f : v;
    }
    case 7:
        return TimeCanRunModifier(floats[22]);
    case 8:
        return AirInLungModifier(ints[225 - 120], floats[22]);
    case 9:
        return MaxHealthModifier(floats[24]);
    case 10:
        return 176.f;
    case 11:
    case 12:
    case 13: {
        float v = GetStatValue(229) * .001f;
        v = 1.f < v ? 1.f : v;
        v = v * (ability == 11 ? .5f : ability == 12 ? .3f : .25f);
        return v + 1.f;
    }
    case 14: {
        float a = (fat - 200.f) * .5f / (1000.f - 200.f);
        float b = GetStatValue(160) * .001f * .5f + 1.f;
        float v = a + b;
        return v > 1.f ? 1.f : v;
    }
    case 15: {
        float v = (fat - 200.f) * -.5f / (1000.f - 200.f) + 1.f;
        v = v + (muscle - 50.f) * -.25f / (1000.f - 50.f);
        return v < .5f ? .5f : v;
    }
    default:
        return 1.f;
    }
}
// CStats::FindCriminalRatingNumber, 0x559080.
std::int32_t Stats::FindCriminalRatingNumber() const {
    // FILD/FIADD use the int32 operand exactly. Round after arithmetic, not before.
    const auto integer = [&](std::uint16_t id) { return static_cast<double>(ints[id - 120]); };
    const auto x = [](double value) { return pedphys::Round24(value); };
    const auto toInt = [](double value) {
        return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(Ftol(static_cast<float>(value))));
    };
    double v = x(integer(177) - x(integer(133) * 3.0));
    v = x(v - x(integer(135) * 3.0));
    const double bonus = x(x(integer(159) + integer(158)) * 10.0);
    v = x(v + bonus);
    v = x(v + player.money / 5000);
    v = x(v + x(integer(124) * 30.0));
    v = x(v + integer(153));
    v = x(v + integer(152));
    v = x(v + integer(151));
    auto result = toInt(v);
    if (player.cheated || integer(137) > 0.0) {
        result = toInt(x(static_cast<double>(result) - x(integer(137) * 10.0)));
        if (result <= -10000)
            result = -10000;
    } else if (result <= 0)
        result = 0;
    if (integer(126) > 100.0) {
        v = x(integer(128) / integer(126));
        v = x(v * 500.0);
        result = toInt(x(v + result));
    }
    if (floats[1] != 0.f) {
        v = x(static_cast<double>(floats[0]) / floats[1]);
        v = x(v * 1000.0);
        result = toInt(x(v + result));
    }
    return result;
}
std::vector<std::uint8_t> Stats::Save() {
    IncrementStat(177, GetStatValue(176));
    SetStatValue(176, 0.f);
    std::vector<std::uint8_t> out;
    out.reserve(kSaveSize);
    const auto word = [&](std::uint32_t w) {
        for (int k = 0; k < 4; ++k)
            out.push_back(static_cast<std::uint8_t>(w >> (k * 8)));
    };
    for (float x : floats)
        word(std::bit_cast<std::uint32_t>(x));
    for (auto x : ints)
        word(static_cast<std::uint32_t>(x));
    for (auto x : pedsKilled)
        word(static_cast<std::uint32_t>(x));
    for (char x : lastMission)
        out.push_back(static_cast<std::uint8_t>(x));
    for (auto x : favoriteRadio)
        word(static_cast<std::uint32_t>(x));
    for (auto x : missionsAttempted)
        word(static_cast<std::uint32_t>(x));
    for (const auto &m : messages)
        out.push_back(static_cast<std::uint8_t>(m.displayed));
    return out;
}
bool Stats::Load(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != kSaveSize)
        return false;
    std::size_t at = 0;
    const auto word = [&]() {
        std::uint32_t w = 0;
        for (int k = 0; k < 4; ++k)
            w |= std::uint32_t(bytes[at++]) << (k * 8);
        return w;
    };
    for (auto &x : floats)
        x = std::bit_cast<float>(word());
    for (auto &x : ints)
        x = std::bit_cast<std::int32_t>(word());
    for (auto &x : pedsKilled)
        x = std::bit_cast<std::int32_t>(word());
    for (auto &x : lastMission)
        x = static_cast<char>(bytes[at++]);
    for (auto &x : favoriteRadio)
        x = std::bit_cast<std::int32_t>(word());
    for (auto &x : missionsAttempted)
        x = std::bit_cast<std::int32_t>(word());
    for (auto &m : messages)
        m.displayed = bytes[at++] != 0;
    return true;
}
} // namespace sa
