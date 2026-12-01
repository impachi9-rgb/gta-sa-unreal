// CRestart, the wasted half of CGameLogic::Update, CGameLogic::PassTime and
// CPlayerInfo::KillPlayer from the gta_sa.exe 1.0 US disassembly (GameLogic.h).
#include "GameLogic.h"
#include "SaveBytes.h"

#include <cmath>

namespace sa {
namespace {

// FLD x; FSUB [p.x]; FLD y; FSUB [p.y]; (FLD z; FSUB [p.z];) squares added and FSQRT on the
// x87 stack, then FSTP to a float.
float Distance2D(const Vector3& a, const Vector3& b) {
    const double dx = static_cast<double>(a.x) - static_cast<double>(b.x);
    const double dy = static_cast<double>(a.y) - static_cast<double>(b.y);
    return static_cast<float>(std::sqrt(dx * dx + dy * dy));
}

float Distance3D(const Vector3& a, const Vector3& b) {
    const double dx = static_cast<double>(a.x) - static_cast<double>(b.x);
    const double dy = static_cast<double>(a.y) - static_cast<double>(b.y);
    const double dz = static_cast<double>(a.z) - static_cast<double>(b.z);
    return static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz));
}

// The common body of FindClosestHospitalRestartPoint (0x460850) and
// FindClosestPoliceRestartPoint (0x460A50); they differ in the tables and the starting distance
// (1e7 for hospitals, 99999.9 for police stations).
template <std::size_t N>
bool FindClosest(Restart& r, Vector3 point, Vector3& outPos, float& outAngle, const Restart::World& world,
                 const Vector3& extraCoors, float extraRadius, float extraHeading, std::uint16_t count,
                 const std::array<Vector3, N>& points, const std::array<float, N>& headings,
                 const std::array<std::int32_t, N>& whenToUse, float startDistance) {
    if (r.overrideRestart) {
        outPos = r.overridePosition;
        outAngle = r.overrideHeading;
        r.overrideRestart = false;
        return true;
    }
    if (r.overrideRespawnBasePointForMission) {
        point = r.overrideRespawnBasePointForMissionPoint;
        r.overrideRespawnBasePointForMission = false;
    }
    if (extraRadius > 0.0f && Distance2D(point, extraCoors) < extraRadius) {
        outPos = extraCoors;
        outAngle = extraHeading;
        return true;
    }
    const std::int32_t level = world.levelFromPosition ? world.levelFromPosition(point) : 0;
    std::int16_t closest = -1;
    float best = startDistance;
    for (std::uint16_t i = 0; i < count; ++i) {
        // FILD whenToUse; FSTP float; CStats::GetStatValue(0xB5); FCOMP: used when the stat is
        // at least the point's town.
        if (!(world.cityUnlocked >= static_cast<float>(whenToUse[i]))) {
            continue;
        }
        float distance = Distance3D(point, points[i]);
        if (level != 0 && world.levelFromPosition && level != world.levelFromPosition(points[i])) {
            distance = distance * 6.0f;
        }
        if (distance < best) {
            best = distance;
            closest = static_cast<std::int16_t>(i);
        }
    }
    if (closest < 0) {
        return false;
    }
    outPos = points[static_cast<std::size_t>(closest)];
    outAngle = headings[static_cast<std::size_t>(closest)];
    return true;
}

}

void Restart::Initialise() {
    hospitalRestartHeadings.fill(0.0f);
    hospitalRestartPoints.fill(Vector3{});
    numberOfHospitalRestarts = 0;
    policeRestartHeadings.fill(0.0f);
    policeRestartPoints.fill(Vector3{});
    numberOfPoliceRestarts = 0;
    overridePosition = {};
    overrideHeading = 0.0f;
    overrideRestart = false;
    fadeInAfterNextDeath = true;
    fadeInAfterNextArrest = true;
    extraHospitalRestartRadius = 0.0f;
    extraPoliceStationRestartRadius = 0.0f;
    overrideRespawnBasePointForMission = false;
}

// 0x5D3620: the counts are u16, each point 12 bytes, its heading and its town 4 bytes each.
// bFadeInAfterNextDeath (0xA4325D) is written before bFadeInAfterNextArrest (0xA4325C).
std::vector<std::uint8_t> Restart::Save() const {
    savebytes::Out out;
    out.Put(numberOfHospitalRestarts);
    for (std::size_t i = 0; i < numberOfHospitalRestarts && i < kMaxRestartPoints; ++i) {
        out.Put(hospitalRestartPoints[i]);
        out.Put(hospitalRestartHeadings[i]);
        out.Put(hospitalRestartWhenToUse[i]);
    }
    out.Put(numberOfPoliceRestarts);
    for (std::size_t i = 0; i < numberOfPoliceRestarts && i < kMaxRestartPoints; ++i) {
        out.Put(policeRestartPoints[i]);
        out.Put(policeRestartHeadings[i]);
        out.Put(policeRestartWhenToUse[i]);
    }
    out.Put(static_cast<std::uint8_t>(overrideRestart));
    out.Put(overridePosition);
    out.Put(static_cast<std::uint8_t>(fadeInAfterNextDeath));
    out.Put(static_cast<std::uint8_t>(fadeInAfterNextArrest));
    out.Put(extraHospitalRestartCoors);
    out.Put(extraHospitalRestartRadius);
    out.Put(extraHospitalRestartHeading);
    out.Put(extraPoliceStationRestartCoors);
    out.Put(extraPoliceStationRestartRadius);
    out.Put(extraPoliceStationRestartHeading);
    return std::move(out.bytes);
}

// 0x5D3770. The bools are bytes in the executable: a loaded byte other than 0 or 1 stays as it
// is there; here it becomes true (every reader of these flags only tests them).
std::size_t Restart::Load(const std::uint8_t* data, std::size_t size) {
    Initialise();
    savebytes::In in{data, size};
    numberOfHospitalRestarts = in.Get<std::uint16_t>();
    if (numberOfHospitalRestarts > kMaxRestartPoints) {
        return 0;
    }
    for (std::size_t i = 0; i < numberOfHospitalRestarts; ++i) {
        hospitalRestartPoints[i] = in.Get<Vector3>();
        hospitalRestartHeadings[i] = in.Get<float>();
        hospitalRestartWhenToUse[i] = in.Get<std::int32_t>();
    }
    numberOfPoliceRestarts = in.Get<std::uint16_t>();
    if (numberOfPoliceRestarts > kMaxRestartPoints) {
        return 0;
    }
    for (std::size_t i = 0; i < numberOfPoliceRestarts; ++i) {
        policeRestartPoints[i] = in.Get<Vector3>();
        policeRestartHeadings[i] = in.Get<float>();
        policeRestartWhenToUse[i] = in.Get<std::int32_t>();
    }
    overrideRestart = in.Get<std::uint8_t>() != 0;
    overridePosition = in.Get<Vector3>();
    fadeInAfterNextDeath = in.Get<std::uint8_t>() != 0;
    fadeInAfterNextArrest = in.Get<std::uint8_t>() != 0;
    extraHospitalRestartCoors = in.Get<Vector3>();
    extraHospitalRestartRadius = in.Get<float>();
    extraHospitalRestartHeading = in.Get<float>();
    extraPoliceStationRestartCoors = in.Get<Vector3>();
    extraPoliceStationRestartRadius = in.Get<float>();
    extraPoliceStationRestartHeading = in.Get<float>();
    return in.ok ? in.at : 0;
}

void Restart::AddHospitalRestartPoint(const Vector3& point, float angle, std::int32_t townId) {
    // The exe does not check the count: an eleventh point writes past the table. The port keeps
    // the table's size.
    if (numberOfHospitalRestarts >= kMaxRestartPoints) {
        return;
    }
    hospitalRestartPoints[numberOfHospitalRestarts] = point;
    hospitalRestartHeadings[numberOfHospitalRestarts] = angle;
    hospitalRestartWhenToUse[numberOfHospitalRestarts] = townId;
    ++numberOfHospitalRestarts;
}

void Restart::AddPoliceRestartPoint(const Vector3& point, float angle, std::int32_t townId) {
    if (numberOfPoliceRestarts >= kMaxRestartPoints) {
        return;
    }
    policeRestartPoints[numberOfPoliceRestarts] = point;
    policeRestartHeadings[numberOfPoliceRestarts] = angle;
    policeRestartWhenToUse[numberOfPoliceRestarts] = townId;
    ++numberOfPoliceRestarts;
}

void Restart::OverrideNextRestart(const Vector3& point, float angle) {
    overridePosition = point;
    overrideHeading = angle;
    overrideRestart = true;
}

void Restart::SetRespawnPointForDurationOfMission(const Vector3& point) {
    overrideRespawnBasePointForMission = true;
    overrideRespawnBasePointForMissionPoint = point;
}

bool Restart::FindClosestHospitalRestartPoint(Vector3 point, Vector3& outPos, float& outAngle, const World& world) {
    return FindClosest(*this, point, outPos, outAngle, world, extraHospitalRestartCoors, extraHospitalRestartRadius,
                       extraHospitalRestartHeading, numberOfHospitalRestarts, hospitalRestartPoints,
                       hospitalRestartHeadings, hospitalRestartWhenToUse, 1.0e7f);
}

bool Restart::FindClosestPoliceRestartPoint(Vector3 point, Vector3& outPos, float& outAngle, const World& world) {
    return FindClosest(*this, point, outPos, outAngle, world, extraPoliceStationRestartCoors,
                       extraPoliceStationRestartRadius, extraPoliceStationRestartHeading, numberOfPoliceRestarts,
                       policeRestartPoints, policeRestartHeadings, policeRestartWhenToUse, 99999.9f);
}

PassTimeResult PassTime(std::uint32_t minutes, std::uint8_t hours, std::uint8_t clockMinutes, std::uint8_t weekDay) {
    // 0x4414C0: unsigned divisions; one IncrementStat(STAT_DAYS_PASSED 0x86, 1.0) and one week
    // day per day crossed, the day going back to 1 after 7.
    std::uint32_t mins = clockMinutes + minutes;
    std::uint32_t hrs = hours;
    std::uint32_t day = weekDay;
    PassTimeResult r;
    if (static_cast<std::int32_t>(mins) >= 60) {
        hrs += mins / 60;
        mins %= 60;
    }
    if (static_cast<std::int32_t>(hrs) >= 24) {
        const std::uint32_t days = hrs / 24;
        hrs %= 24;
        for (std::uint32_t i = 0; i < days; ++i) {
            ++day;
            if (static_cast<std::int32_t>(day) > 7) {
                day = 1;
            }
        }
        r.days = days;
    }
    r.hours = static_cast<std::uint8_t>(hrs);
    r.minutes = static_cast<std::uint8_t>(mins);
    r.weekDay = static_cast<std::uint8_t>(day);
    return r;
}

bool GameLogic::KillPlayer() {
    if (playerState != 0) {
        return false;
    }
    playerState = 1;
    return true;
}

GameLogicActions GameLogic::Update(const GameLogicInputs& in, Restart& restart) {
    GameLogicActions a;
    if (in.cutsceneProcessing) {
        return a;
    }
    // 0x442CB0: each player in the playing state; PEDSTATE_DEAD, or PEDSTATE_DIE while stuck.
    if (in.playerExists && playerState == 0) {
        if (in.pedState == 0x37 || (in.pedState == 0x36 && in.dyingStuck)) {
            a.killPlayer = true;
            KillPlayer();
            state = GameLogicState::Wasted;
            timeOfLastEvent = in.timeInMilliseconds;
        }
        // 0x442D20: PEDSTATE_ARRESTED. The "BUSTED" big message here is the second player's
        // only (0x442D4D); the first player's comes from CCam::ProcessArrestCamOne (0x518705).
        if (in.pedState == 0x3F) {
            a.arrestPlayer = ArrestPlayer();
            state = GameLogicState::Busted;
            timeOfLastEvent = in.timeInMilliseconds;
        }
    }
    if (state == GameLogicState::Busted) {
        return UpdateBusted(in, restart, a);
    }
    if (state != GameLogicState::Wasted) {
        return a;
    }
    a.clearCrossHairs = true;
    if (in.timeInMilliseconds - timeOfLastEvent <= 3000u) {
        return a;
    }
    bool fading = in.cameraFading;
    if (in.previousTimeInMilliseconds - timeOfLastEvent <= 3000u) {
        a.fadeToBlack = true; // CCamera::Fade sets m_bFading at once
        fading = true;
    }
    if (fading) {
        return a;
    }
    if (penaltyForDeathApplies) {
        if (!freeHealthCare) {
            a.punishPlayer = true;
        } else {
            freeHealthCare = false;
        }
    }
    playerState = 0;
    state = GameLogicState::Playing;
    a.resurrect = true;
    if (restart.fadeInAfterNextDeath) {
        a.fadeBack = true;
    } else {
        restart.fadeInAfterNextDeath = true;
    }
    return a;
}

// 0x56E5D0
bool GameLogic::ArrestPlayer() {
    if (playerState != 0) {
        return false;
    }
    playerState = 2;
    bustedAudioStatus = 0;
    return true;
}

// 0x4430C3: case 2 of CGameLogic::Update.
GameLogicActions GameLogic::UpdateBusted(const GameLogicInputs& in, Restart& restart, GameLogicActions a) {
    a.clearCrossHairs = true;
    const std::uint32_t since = in.timeInMilliseconds - timeOfLastEvent;
    bool fading = in.cameraFading;
    if (since > 3000u && in.previousTimeInMilliseconds - timeOfLastEvent <= 3000u) {
        a.fadeToBlack = true;
        fading = true;
    }
    if (!in.onMission && bustedAudioStatus == 0) {
        // 0x44311C: one time in four a line of the busted speech (1..28 in turn), else none.
        if (in.randomRoll == 0) {
            bustedAudioStatus = 1;
            lastBustMessageNumber = static_cast<std::uint16_t>(lastBustMessageNumber % 28 + 1);
        } else {
            bustedAudioStatus = 2;
        }
    }
    if (since < 4000u || fading) {
        return a;
    }
    playerState = 0;
    state = GameLogicState::Playing;
    static constexpr std::int32_t fines[] = {200, 400, 600, 900, 1500};  // jump table 0x4438D4
    const std::int32_t fine = in.wantedLevel >= 2 && in.wantedLevel <= 6 ? fines[in.wantedLevel - 2] : 100;
    if (penaltyForArrestApplies) {
        if (!getOutOfJailFree) {
            a.arrestFine = fine;
            a.arrestClearWeapons = true;
        } else {
            getOutOfJailFree = false;
        }
    }
    a.resurrectAtPolice = true;
    if (restart.fadeInAfterNextArrest) {
        a.fadeBack = true;
    } else {
        restart.fadeInAfterNextArrest = true;
    }
    return a;
}

bool LaRiotsActiveHere(const Vector3& p, bool riotCheat, bool laRiotsActive) { // 0x441C10
    // FCOMP with TEST AH,0x41 / 0x05: an unordered z goes on, an unordered x or y fails.
    if (p.z > 950.0f) {
        return false;
    }
    if (riotCheat) {
        return true;
    }
    if (!laRiotsActive) {
        return false;
    }
    if (p.x > 1620.0f && p.x < 2824.0f && p.y > -2178.0f && p.y < -1067.0f) {
        return true;
    }
    return p.x > 157.0f && p.x < 1630.0f && p.y > -1950.0f && p.y < -1192.0f;
}


// 0x5D33C0. The exe stores GameState and the flags as bytes; a loaded flag byte other than 0 or
// 1 becomes true here (the readers only test them).
std::vector<std::uint8_t> GameLogic::Save() const {
    savebytes::Out out;
    out.Put(numAfterDeathStartPoints);
    out.Put(static_cast<std::uint8_t>(penaltyForDeathApplies));
    out.Put(static_cast<std::uint8_t>(penaltyForArrestApplies));
    out.Put(static_cast<std::uint8_t>(state));
    out.Put(timeOfLastEvent);
    for (std::int32_t i = 0; i < numAfterDeathStartPoints && i < static_cast<std::int32_t>(kMaxAfterDeathStartPoints); ++i) {
        out.Put(afterDeathStartPoints[i]);
        out.Put(afterDeathStartPointOrientations[i]);
    }
    return std::move(out.bytes);
}

// 0x5D3440. Nothing is reset first.
std::size_t GameLogic::Load(const std::uint8_t* data, std::size_t size) {
    savebytes::In in{data, size};
    const auto count = in.Get<std::int32_t>();
    if (count > static_cast<std::int32_t>(kMaxAfterDeathStartPoints)) {
        return 0;
    }
    numAfterDeathStartPoints = count;
    penaltyForDeathApplies = in.Get<std::uint8_t>() != 0;
    penaltyForArrestApplies = in.Get<std::uint8_t>() != 0;
    state = static_cast<GameLogicState>(in.Get<std::uint8_t>());
    timeOfLastEvent = in.Get<std::uint32_t>();
    for (std::int32_t i = 0; i < count; ++i) {
        afterDeathStartPoints[i] = in.Get<Vector3>();
        afterDeathStartPointOrientations[i] = in.Get<float>();
    }
    return in.ok ? in.at : 0;
}

}
