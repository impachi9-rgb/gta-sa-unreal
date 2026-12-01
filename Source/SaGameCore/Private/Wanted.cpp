// CWanted of gta_sa.exe 1.0 US, read from the executable's instructions (addresses below).
// gta-reversed (source/game_sa/Wanted.cpp) is a name map only; where it differs from the
// executable the executable is followed and docs/notes/wanted.ru.md lists the difference.
#include "Wanted.h"

#include <cmath>
#include <cstring>

namespace sa {
namespace {

// _ftol (0x821B40) of the x87 value: truncation, low 32 bits of the 64-bit result.
std::uint32_t Ftol(float value)
{
    if (!(value > -9223372036854775808.0f && value < 9223372036854775808.0f))
        return 0;  // fistp's integer indefinite 0x8000000000000000
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
}

// The crime table of ReportCrimeNow (jump table 0x5622A0); 0 means "no multiplication",
// and AimGun/HitCar use FADD ST0,ST0 (doubling).
float CrimeFactor(std::uint32_t type, bool& counted)
{
    counted = true;
    switch (type) {
    case 2: case 8: case 9: return 5.0f;
    case 3: return 45.0f;
    case 4: return 30.0f;
    case 5: case 11: case 14: return 80.0f;
    case 6: return 15.0f;
    case 7: return 10.0f;
    case 10: return 18.0f;
    case 12: case 16: return 400.0f;
    case 13: case 15: return 20.0f;
    case 17: return 25.0f;
    case 18: return 35.0f;
    case 19: return 100.0f;
    case 20: return 70.0f;
    case 21: case 22: return 2.0f;
    default: counted = false; return 0.0f;
    }
}

// 0x562DE0..0x562EEF, the end of Update's once-a-second branch: the count is re-read from the
// list, and a list with a gap before a cop is compacted. The compaction moves at most one cop
// into each empty slot, scanning from that slot on; a slot with nothing after it ends the
// loop only while nothing has been moved yet (0x562EB0..0x562EE8).
void RepairPursuitList(WantedState& wanted, WantedEvents& events)
{
    std::uint8_t total = 0;
    bool gap = false, misplaced = false;
    for (std::uint32_t cop : wanted.copsInPursuit) {
        if (cop == 0) {
            gap = true;
        } else {
            ++total;
            if (gap)
                misplaced = true;
        }
    }
    if (total != wanted.numCopsInPursuit) {
        ++events.pursuitTotalResets;
        wanted.numCopsInPursuit = total;
    }
    if (!misplaced)
        return;
    ++events.pursuitListResorts;
    bool nothingMoved = true;
    for (std::uint8_t i = 0; i < 10; ++i) {
        if (wanted.copsInPursuit[i] != 0)
            continue;
        bool moved = false;
        for (std::uint8_t j = i; j < 10; ++j) {
            if (wanted.copsInPursuit[j] != 0) {
                wanted.copsInPursuit[i] = wanted.copsInPursuit[j];
                wanted.copsInPursuit[j] = 0;
                nothingMoved = false;
                moved = true;
                break;
            }
        }
        if (!moved && nothingMoved)
            break;
    }
}

// The squared distances of the pursuit functions, each x87 step rounded to float (PC24),
// d = player - cop.
float DistanceSquaredZYX(const float a[3], const float b[3])  // 0x562B4D: (dz2 + dy2) + dx2
{
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return (dz * dz + dy * dy) + dx * dx;
}
float DistanceSquaredZXY(const float a[3], const float b[3])  // 0x5628E5: (dz2 + dx2) + dy2
{
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return (dz * dz + dx * dx) + dy * dy;
}

// The displacement loop of SetPursuitCop and RemoveExcessPursuitCops is declared below.
}  // namespace

// 0x562390. The cop list is cleared too.
void WantedInitialise(WantedState& wanted)
{
    const bool leave = wanted.leavePlayerAlone;  // Initialise does not touch +0x298
    wanted = WantedState{};
    wanted.leavePlayerAlone = leave;
}

bool WantedPoliceBackOff(const WantedState& wanted)
{
    return wanted.policeBackOff || wanted.policeBackOffGarage || wanted.everybodyBackOff;
}

// 0x561C90
void WantedUpdateWantedLevel(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                             WantedEvents& events)
{
    if (static_cast<std::int32_t>(wanted.chaosLevel) > limits.maximumChaosLevel)
        wanted.chaosLevel = static_cast<std::uint32_t>(limits.maximumChaosLevel);
    const std::int32_t old = wanted.wantedLevel;
    const std::int32_t chaos = static_cast<std::int32_t>(wanted.chaosLevel);
    struct Row { std::int32_t from, level; std::uint16_t roadBlock; std::uint8_t cops, cars; };
    static constexpr Row rows[] = {
        {4600, 6, 30, 10, 3}, {2400, 5, 24, 8, 3}, {1200, 4, 18, 6, 2},
        {550, 3, 12, 4, 2}, {180, 2, 0, 3, 2}, {50, 1, 0, 1, 1},
    };
    bool found = false;
    for (const Row& row : rows) {
        if (chaos >= row.from) {
            // FILD of the int32 difference, FSTP to the float argument of IncrementStat.
            events.starsAttained += static_cast<float>(row.level - old);
            wanted.wantedLevel = row.level;
            wanted.chanceOnRoadBlock = row.roadBlock;
            wanted.maxCopsInPursuit = row.cops;
            wanted.maxCopCarsInPursuit = row.cars;
            found = true;
            break;
        }
    }
    if (!found) {
        if (old == 1)
            ++events.starsEvaded;
        wanted.wantedLevel = 0;
        wanted.chanceOnRoadBlock = 0;
        wanted.maxCopsInPursuit = 0;
        wanted.maxCopCarsInPursuit = 0;
    }
    if (old != wanted.wantedLevel)
        wanted.lastTimeWantedLevelChanged = world.timeInMs;
    if (WantedPoliceBackOff(wanted)) {
        wanted.maxCopCarsInPursuit = 0;
        wanted.maxCopsInPursuit = 0;
        wanted.chanceOnRoadBlock = 0;
    }
}

// 0x561E70
void WantedSetMaximumWantedLevel(WantedLimits& limits, std::int32_t level)
{
    static constexpr std::int32_t chaos[] = {0, 115, 365, 875, 1800, 3500, 6900};
    limits.maximumWantedLevel = level;
    if (level >= 0 && level <= 6)
        limits.maximumChaosLevel = chaos[level];
}

bool WantedAreSwatRequired(const WantedState& wanted) { return wanted.wantedLevel == 4 || wanted.swatRequired; }
bool WantedAreFbiRequired(const WantedState& wanted) { return wanted.wantedLevel == 5 || wanted.fbiRequired; }
bool WantedAreArmyRequired(const WantedState& wanted) { return wanted.wantedLevel == 6 || wanted.armyRequired; }

// 0x561FA0
std::int32_t WantedNumOfHelisRequired(const WantedState& wanted)
{
    if (WantedPoliceBackOff(wanted))
        return 0;
    switch (wanted.wantedLevel) {
    case 3: return 1;
    case 4: case 5: case 6: return 2;
    default: return 0;
    }
}

// 0x561FE0
void WantedClearQdCrimes(WantedState& wanted)
{
    for (QueuedCrime& crime : wanted.crimes)
        crime.type = 0;
}

// 0x562000. Returns true only when the crime is already queued and already reported.
bool WantedAddCrimeToQ(WantedState& wanted, const WantedWorld& world, std::uint32_t type, std::uint32_t id,
                       const float position[3], bool alreadyReported, bool policeDontReallyCare)
{
    for (QueuedCrime& crime : wanted.crimes) {
        if (crime.type == type && crime.id == id) {
            if (crime.alreadyReported)
                return true;
            if (alreadyReported)
                crime.alreadyReported = true;
            return false;
        }
    }
    for (QueuedCrime& crime : wanted.crimes) {
        if (crime.type == 0) {
            crime.id = id;
            crime.type = type;
            std::memcpy(crime.position, position, sizeof crime.position);
            crime.startTime = world.timeInMs;
            crime.alreadyReported = alreadyReported;
            crime.policeDontReallyCare = policeDontReallyCare;
            return false;
        }
    }
    return false;
}

// 0x562120. The FPU runs at 24-bit precision in the game, so each x87 step rounds to float.
void WantedReportCrimeNow(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                          WantedEvents& events, std::uint32_t type, bool policeDontReallyCare)
{
    if (world.doAsIPleaseCheat)
        return;
    const std::int32_t old = wanted.wantedLevel;
    float mul = wanted.multiplier;
    if (world.frenzyOnGoing)
        mul = mul * 0.3f;
    if (!(0.0f > mul))  // FCOMP with 0.0: kept when greater, equal or unordered
        ;
    else
        mul = 0.0f;
    if (world.gangWarFighting)
        mul = 0.0f;
    if (policeDontReallyCare)
        mul = mul * 0.333f;  // 0x864E30 is 0.333f, a multiplication, not a division by 3
    if (world.gangWarFighting)
        mul = 0.0f;
    bool counted = false;
    const float factor = CrimeFactor(type, counted);
    if (counted) {
        const float product = mul * factor;
        // FIADD of the int32 chaos level, rounded to float, then _ftol.
        const float sum = static_cast<float>(static_cast<double>(product) +
                                             static_cast<double>(static_cast<std::int32_t>(wanted.chaosLevel)));
        wanted.chaosLevel = Ftol(sum);
    }
    if (!(static_cast<std::int32_t>(wanted.chaosLevel) > static_cast<std::int32_t>(wanted.chaosLevelBeforeParole)))
        wanted.chaosLevel = wanted.chaosLevelBeforeParole;
    WantedUpdateWantedLevel(wanted, limits, world, events);
    if (wanted.wantedLevel > old) {
        ++events.scannerEvents;
        events.lastScannerCrime = type;
    }
}

// 0x562760. Both time checks are unsigned "now > start + delay".
void WantedUpdateCrimesQ(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                         WantedEvents& events)
{
    for (QueuedCrime& crime : wanted.crimes) {
        if (crime.type == 0)
            continue;
        if (world.timeInMs > crime.startTime + 500u && !crime.alreadyReported) {
            WantedReportCrimeNow(wanted, limits, world, events, crime.type, crime.policeDontReallyCare);
            crime.alreadyReported = true;
        }
        if (world.timeInMs > crime.startTime + 10000u)
            crime.type = 0;
    }
}

// 0x562410
void WantedRegisterCrime(WantedState& wanted, const WantedWorld& world, std::uint32_t type,
                         const float position[3], std::uint32_t id, bool policeDontReallyCare)
{
    WantedAddCrimeToQ(wanted, world, type, id, position, false, policeDontReallyCare);
}

// 0x562430
void WantedRegisterCrimeImmediately(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                                    WantedEvents& events, std::uint32_t type, const float position[3],
                                    std::uint32_t id, bool policeDontReallyCare)
{
    if (!WantedAddCrimeToQ(wanted, world, type, id, position, true, policeDontReallyCare))
        WantedReportCrimeNow(wanted, limits, world, events, type, policeDontReallyCare);
}

// 0x562470
void WantedSetWantedLevel(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                          WantedEvents& events, std::int32_t level)
{
    if (world.doAsIPleaseCheat)
        return;
    if (level > limits.maximumWantedLevel)
        level = limits.maximumWantedLevel;
    WantedClearQdCrimes(wanted);
    static constexpr std::uint32_t chaos[] = {0, 70, 200, 570, 1220, 2420, 4620};
    if (level >= 0 && level <= 6)
        wanted.chaosLevel = chaos[level];
    WantedUpdateWantedLevel(wanted, limits, world, events);
}

// 0x562570
void WantedSetWantedLevelNoDrop(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                                WantedEvents& events, std::int32_t level)
{
    if (wanted.wantedLevel < wanted.wantedLevelBeforeParole)
        WantedSetWantedLevel(wanted, limits, world, events, wanted.wantedLevelBeforeParole);
    if (level > wanted.wantedLevel)
        WantedSetWantedLevel(wanted, limits, world, events, level);
}

// 0x562540
void WantedCheatWantedLevel(WantedState& wanted, WantedLimits& limits, const WantedWorld& world,
                            WantedEvents& events, std::int32_t level)
{
    if (level > limits.maximumWantedLevel)
        WantedSetMaximumWantedLevel(limits, level);
    WantedSetWantedLevel(wanted, limits, world, events, level);
    WantedUpdateWantedLevel(wanted, limits, world, events);
}

// 0x562C90
void WantedUpdate(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                  WantedEvents& events)
{
    const std::uint32_t now = world.timeInMs;
    if (wanted.wantedLevel < 5) {
        if (wanted.timeCounting) {
            ++events.chaseStatWrites;
            wanted.timeCounting = false;
        }
    } else {
        if (!wanted.timeCounting) {
            wanted.currentChaseTime = 0;
            wanted.currentChaseTimeCounter = now;
            wanted.timeCounting = true;
        }
        if (wanted.timeCounting && now - wanted.currentChaseTimeCounter > 1000u) {
            ++wanted.currentChaseTime;
            wanted.currentChaseTimeCounter = now;
        }
    }
    if (wanted.timeOfParole + 20000u < now) {
        wanted.chaosLevelBeforeParole = 0;
        wanted.wantedLevelBeforeParole = 0;
    }
    if (now - wanted.lastTimeWantedDecreased > 1000u) {
        const bool region = world.weatherRegion == 0 || world.weatherRegion == 4;
        // 0x562D66: above one star the stars only fall in the default or desert weather
        // region outside interiors; an eluding player vehicle stops the fall at any level.
        if (wanted.wantedLevel > 1 && !(region && world.currentArea == 0)) {
            wanted.lastTimeWantedDecreased = now;
        } else if (world.playerVehicleEludes) {
            wanted.lastTimeWantedDecreased = now;
        } else if (world.policePresence == 0) {
            wanted.lastTimeWantedDecreased = now;
            std::int32_t chaos = static_cast<std::int32_t>(wanted.chaosLevel) - (region ? 2 : 1);
            if (chaos < 0)
                chaos = 0;
            wanted.chaosLevel = static_cast<std::uint32_t>(chaos);
            WantedUpdateWantedLevel(wanted, limits, world, events);
            ++events.forbiddenTerritoryChecks;
        }
        WantedUpdateCrimesQ(wanted, limits, world, events);
        RepairPursuitList(wanted, events);
    }
    const bool backOff = WantedPoliceBackOff(wanted);
    if (wanted.leavePlayerAlone != backOff) {
        WantedUpdateWantedLevel(wanted, limits, world, events);
        wanted.leavePlayerAlone = WantedPoliceBackOff(wanted);
    }
}

// 0x5625F0. Both pools count the same way: sqrt((dz2 + dy2) + dx2) < radius, NaN never.
std::int32_t WantedWorkOutPolicePresence(const float position[3], float radius, const PresencePed* peds,
                                         std::size_t pedCount, const PresenceVehicle* vehicles,
                                         std::size_t vehicleCount)
{
    std::int32_t count = 0;
    auto isNear = [&](const float p[3]) {
        const float dx = position[0] - p[0], dy = position[1] - p[1], dz = position[2] - p[2];
        return std::sqrt((dz * dz + dy * dy) + dx * dx) < radius;
    };
    for (std::size_t i = 0; i < pedCount; ++i) {
        const PresencePed& ped = peds[i];
        if (ped.pedType == 6 && ped.alive && isNear(ped.position))
            ++count;
    }
    for (std::size_t i = 0; i < vehicleCount; ++i) {
        const PresenceVehicle& v = vehicles[i];
        if ((v.lawEnforcer || v.modelIndex == 497) && !v.isPlayerVehicle && v.status != 4 && v.status != 5 &&
            isNear(v.position))
            ++count;
    }
    return count;
}

// 0x5625A0. The parole copies come from FindPlayerWanted(-1), which is this state for the player.
void WantedClearWantedLevelAndGoOnParole(WantedState& wanted, const WantedWorld& world, WantedEvents& events)
{
    events.starsEvaded += wanted.wantedLevel;  // IncrementStat(0x84, float(level))
    wanted.chaosLevelBeforeParole = wanted.chaosLevel;
    wanted.wantedLevelBeforeParole = wanted.wantedLevel;
    wanted.timeOfParole = world.timeInMs;
    wanted.chaosLevel = 0;
    wanted.wantedLevel = 0;
}

// 0x562360
void WantedUpdateEachFrame(const WantedState& playerWanted, bool& newsHeliFlag)
{
    if (playerWanted.policeBackOff || playerWanted.policeBackOffGarage || playerWanted.everybodyBackOff ||
        playerWanted.wantedLevel < 3 || playerWanted.wantedLevel > 6)
        newsHeliFlag = true;
}

// 0x562330
bool WantedIsInPursuit(const WantedState& wanted, std::uint32_t cop)
{
    for (std::uint32_t c : wanted.copsInPursuit)
        if (c == cop)
            return true;
    return false;
}

// 0x562300
void WantedRemovePursuitCopFromList(std::uint32_t cop, std::uint32_t list[10], std::uint8_t& count)
{
    for (int i = 0; i < 10; ++i) {
        if (list[i] == cop) {
            list[i] = 0;
            --count;
            return;
        }
    }
}

// 0x562C10
void WantedRemovePursuitCop(WantedState& wanted, std::uint32_t cop)
{
    WantedRemovePursuitCopFromList(cop, wanted.copsInPursuit.data(), wanted.numCopsInPursuit);
}

// 0x562B00: the first dead cop, else the cop farthest from the player beyond the candidate's
// own squared distance (at least 1.0), else 0.
std::uint32_t WantedComputePursuitCopToDisplace(const PursuitWorld& world, std::uint32_t cop,
                                                const std::uint32_t list[10])
{
    std::uint32_t chosen = 0;
    float best = 1.0f;
    if (cop != 0) {
        const PursuitPed candidate = world.ped(cop);
        best = DistanceSquaredZYX(world.playerPosition, candidate.position);
        if (best < 1.0f)  // FCOMP 0x858624; NaN stays
            best = 1.0f;
    }
    for (int i = 0; i < 10; ++i) {
        if (list[i] == 0)
            continue;
        const PursuitPed ped = world.ped(list[i]);
        if (!ped.alive)
            return list[i];
        const float d = DistanceSquaredZYX(world.playerPosition, ped.position);
        if (d > best) {  // TEST AH,0x41: equal and unordered keep the old one
            chosen = list[i];
            best = d;
        }
    }
    return chosen;
}

// 0x562F60
bool WantedCanCopJoinPursuitList(const PursuitWorld& world, std::uint32_t cop, std::uint8_t maxCops,
                                 std::uint32_t list[10], std::uint8_t& count)
{
    if (maxCops == 0)
        return false;
    while (count >= maxCops) {
        const std::uint32_t displaced = WantedComputePursuitCopToDisplace(world, cop, list);
        if (displaced == 0)
            return false;
        WantedRemovePursuitCopFromList(displaced, list, count);
    }
    return true;
}

// 0x562FB0: on copies of the list and the count.
bool WantedCanCopJoinPursuit(const WantedState& wanted, const PursuitWorld& world, std::uint32_t cop)
{
    if (WantedPoliceBackOff(wanted))
        return false;
    std::array<std::uint32_t, 10> list = wanted.copsInPursuit;
    std::uint8_t count = wanted.numCopsInPursuit;
    return WantedCanCopJoinPursuitList(world, cop, wanted.maxCopsInPursuit, list.data(), count);
}

namespace {
// The displacement loop of SetPursuitCop and RemoveExcessPursuitCops: the displaced cop's slot
// is cleared; when no cop is chosen (0) the first empty slot is "removed" instead, which still
// lowers the count (0x5630A0, 0x562C60).
// When no slot matches (ten live cops all within 1 m of the player) the exe loops forever; the
// port stops (deviation, docs/notes/police.ru.md) and returns false.
bool DisplaceOne(WantedState& wanted, const PursuitWorld& world, std::uint32_t cop)
{
    const std::uint32_t displaced = WantedComputePursuitCopToDisplace(world, cop, wanted.copsInPursuit.data());
    for (int i = 0; i < 10; ++i) {
        if (wanted.copsInPursuit[i] == displaced) {
            wanted.copsInPursuit[i] = 0;
            --wanted.numCopsInPursuit;
            return true;
        }
    }
    return false;
}
}  // namespace

// 0x563060
bool WantedSetPursuitCop(WantedState& wanted, const PursuitWorld& world, std::uint32_t cop)
{
    if (!WantedCanCopJoinPursuit(wanted, world, cop))
        return false;
    while (wanted.maxCopsInPursuit <= wanted.numCopsInPursuit)
        if (!DisplaceOne(wanted, world, cop))
            break;
    for (int i = 0; i < 10; ++i) {
        if (wanted.copsInPursuit[i] == 0) {
            ++wanted.numCopsInPursuit;
            wanted.copsInPursuit[i] = cop;
            return true;
        }
    }
    return true;
}

// 0x562C40
void WantedRemoveExcessPursuitCops(WantedState& wanted, const PursuitWorld& world)
{
    while (wanted.maxCopsInPursuit < wanted.numCopsInPursuit)
        if (!DisplaceOne(wanted, world, 0))
            break;
}

// 0x5627D0. The cops are gathered without gaps, the `count` nearest picked one by one (strictly
// nearer than the best so far, starting from FLT_MAX); a round that picks none leaves a 0, which
// matches a null `cop`.
bool WantedIsClosestCop(const WantedState& wanted, const PursuitWorld& world, std::uint32_t cop,
                        std::int32_t count)
{
    constexpr float kMax = 3.4028234663852886e+38f;  // 0x863A3C
    std::array<std::uint32_t, 10> cops{};
    std::array<float, 10> distances;
    distances.fill(kMax);
    std::array<std::uint32_t, 10> closest{};
    int n = 0;
    for (std::uint32_t c : wanted.copsInPursuit)
        if (c != 0)
            cops[n++] = c;
    for (int i = 0; i < n; ++i)
        distances[i] = DistanceSquaredZXY(world.playerPosition, world.ped(cops[i]).position);
    if (count > 10)
        count = 10;  // the exe's result array has 10 entries
    for (int round = 0; round < count; ++round) {
        int best = -1;
        float bestDistance = kMax;
        for (int i = 0; i < n; ++i) {
            if (bestDistance > distances[i]) {
                bestDistance = distances[i];
                best = i;
            }
        }
        if (best != -1) {
            closest[round] = cops[best];
            cops[best] = 0;
            distances[best] = kMax;
        }
    }
    for (int i = 0; i < count; ++i)
        if (closest[i] == cop)
            return true;
    return false;
}

// 0x608A40
bool PoliceDontCareAboutCrimesAgainstPedType(std::int32_t pedType)
{
    return (pedType >= 7 && pedType <= 16) || pedType == 20 || pedType == 17;
}

// 0x531FC0 (jump table 0x531FFC over types 12..20).
float CrimeFindImmediateDetectionRange(std::uint32_t type)
{
    switch (type) {
    case 12: case 16: case 17: return 60.0f;
    case 20: return 30.0f;
    default: return 14.0f;
    }
}

// 0x532010
CrimeReportResult CrimeReportCrime(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                                   WantedEvents& events, const CrimeReport& report)
{
    CrimeReportResult result;
    if (!report.criminalIsPlayer)
        return result;
    const CrimeVictim& victim = report.victim;
    bool policeDontCare = false;
    if (victim.present && victim.isPed)
        policeDontCare = PoliceDontCareAboutCrimesAgainstPedType(victim.pedType);
    const std::uint32_t type = report.type;
    if (type == 2) {
        // The exe reads the victim without a null check here; a null victim counts as "not a ped".
        if (victim.present && victim.isPed && victim.validPed && report.criminalWantedLevel == 0 &&
            victim.beingChasedByPolice) {
            if (victim.pedState == 0x36 || victim.pedState == 0x37)
                return result;
            result.goodCitizenBonus = true;  // AddBigMessage("GOODBOY", 5000, 0); money + 50 (0x5320D2)
            return result;
        }
    } else if (type == 0) {
        return result;
    }
    // 0x532134: m_fMultiplier >= 0.0 (FCOMP; a NaN is "less").
    if (wanted.multiplier >= 0.0f) {
        const float range = CrimeFindImmediateDetectionRange(type);
        const std::int32_t presence =
            report.policePresence ? report.policePresence(report.criminalPosition, range) : 0;
        const bool german = (type == 4 || type == 5 || type == 13 || type == 14) && report.germanGame;
        if (presence == 0 && !german) {
            WantedRegisterCrime(wanted, world, type, report.criminalPosition, victim.id, policeDontCare);
        } else {
            WantedRegisterCrimeImmediately(wanted, limits, world, events, type, report.criminalPosition, victim.id,
                                           policeDontCare);
            WantedSetWantedLevelNoDrop(wanted, limits, world, events, 1);
        }
    }
    if (type == 3)
        WantedSetWantedLevelNoDrop(wanted, limits, world, events, 1);
    else if (type == 5 || type == 19)
        WantedSetWantedLevelNoDrop(wanted, limits, world, events, 2);
    return result;
}

}  // namespace sa
