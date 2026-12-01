// The player's death and resurrection: CRestart (0x460630..0x460A50), the wasted half of
// CGameLogic::Update (0x442AD0), CGameLogic::PassTime (0x4414C0) and CPlayerInfo::KillPlayer
// (0x56E580), from the gta_sa.exe 1.0 US code; gta-reversed's Restart.cpp and GameLogic.cpp are
// the map of names. docs/notes/player-death.ru.md.
#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h" // Vector3

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace sa {

// CRestart: the hospitals and police stations the scripts add (ADD_HOSPITAL_RESTART 0x016C,
// ADD_POLICE_RESTART 0x016D), the override of the next restart and the mission's base point.
class SA_CORE_API Restart {
public:
    static constexpr std::size_t kMaxRestartPoints = 10;

    // What FindClosest* reads from other systems: CTheZones::GetLevelFromPosition and
    // CStats::GetStatValue(STAT_CITY_UNLOCKED 0xB5).
    struct World {
        std::function<std::int32_t(const Vector3&)> levelFromPosition;
        float cityUnlocked{};
    };

    void Initialise();                                                            // 0x460630
    void AddHospitalRestartPoint(const Vector3& point, float angle, std::int32_t townId); // 0x460730
    void AddPoliceRestartPoint(const Vector3& point, float angle, std::int32_t townId);   // 0x460780
    void OverrideNextRestart(const Vector3& point, float angle);                 // 0x4607D0
    void CancelOverrideRestart() { overrideRestart = false; }                    // 0x460800
    void SetRespawnPointForDurationOfMission(const Vector3& point);              // 0x460810
    void ClearRespawnPointForDurationOfMission() { overrideRespawnBasePointForMission = false; } // 0x460840
    // 0x460850 / 0x460A50. The out values are written only when a point is chosen; the exe
    // leaves its caller's stack as it was otherwise. Returns whether they were written.
    bool FindClosestHospitalRestartPoint(Vector3 point, Vector3& outPos, float& outAngle, const World& world);
    bool FindClosestPoliceRestartPoint(Vector3 point, Vector3& outPos, float& outAngle, const World& world);
    // CRestart::Save (0x5D3620) / Load (0x5D3770), block 8 of a saved game. overrideHeading and
    // the mission's base point are not in the block. Load runs Initialise first, as the
    // executable does; it returns the bytes used, or 0 for a short block or a count over 10
    // (the executable would read past its tables).
    std::vector<std::uint8_t> Save() const;
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    std::uint16_t numberOfHospitalRestarts{};
    std::array<Vector3, kMaxRestartPoints> hospitalRestartPoints{};
    std::array<float, kMaxRestartPoints> hospitalRestartHeadings{};
    std::array<std::int32_t, kMaxRestartPoints> hospitalRestartWhenToUse{};
    std::uint16_t numberOfPoliceRestarts{};
    std::array<Vector3, kMaxRestartPoints> policeRestartPoints{};
    std::array<float, kMaxRestartPoints> policeRestartHeadings{};
    std::array<std::int32_t, kMaxRestartPoints> policeRestartWhenToUse{};
    Vector3 overridePosition{};
    float overrideHeading{};
    bool overrideRestart{};
    bool fadeInAfterNextDeath{true};
    bool fadeInAfterNextArrest{true};
    bool overrideRespawnBasePointForMission{};
    Vector3 overrideRespawnBasePointForMissionPoint{};
    Vector3 extraHospitalRestartCoors{};
    float extraHospitalRestartRadius{};
    float extraHospitalRestartHeading{};
    Vector3 extraPoliceStationRestartCoors{};
    float extraPoliceStationRestartRadius{};
    float extraPoliceStationRestartHeading{};
};

// CGameLogic::PassTime (0x4414C0): the clock after `minutes` more, and the days it crossed
// (STAT_DAYS_PASSED_IN_GAME). CPickups::PassTime is the host's.
struct PassTimeResult {
    std::uint8_t hours{}, minutes{}, weekDay{};
    std::uint32_t days{};
};
SA_CORE_API PassTimeResult PassTime(std::uint32_t minutes, std::uint8_t hours, std::uint8_t clockMinutes,
                                    std::uint8_t weekDay);

// CGameLogic::GameState (0x96A8B0).
enum class GameLogicState : std::uint8_t { Playing = 0, Wasted = 1, Busted = 2, MissionFailed = 3, MissionPassed = 4 };

// The player 1 the death half of CGameLogic::Update reads.
struct GameLogicInputs {
    std::uint32_t timeInMilliseconds{};         // CTimer::m_snTimeInMilliseconds
    std::uint32_t previousTimeInMilliseconds{}; // CTimer::m_snPreviousTimeInMilliseconds
    bool cutsceneProcessing{};                  // CCutsceneMgr::ms_cutsceneProcessing: Update returns
    bool playerExists{true};
    std::int32_t pedState{1};                   // m_nPedState (+0x530)
    bool dyingStuck{};                          // bIsDyingStuck (+0x478 & 0x20)
    bool cameraFading{};                        // TheCamera.m_bFading
    // The busted path.
    bool onMission{};                           // 0x464D50 (CTheScripts' "player on a mission")
    std::int32_t wantedLevel{};                 // CPlayerInfo::m_PlayerData.m_pWanted->m_nWantedLevel
    std::int32_t randomRoll{-1};                // CGeneral::GetRandomNumberInRange(0, 4) when drawn; the
                                                // host draws it only if bustedAudioRollNeeded()
};

// What this step of CGameLogic::Update asks of the game, in the exe's order.
struct GameLogicActions {
    bool killPlayer{};       // CPlayerPed::ClearAdrenaline, CPlayerInfo::KillPlayer
    bool clearCrossHairs{};  // CWeaponEffects::ClearCrossHairs
    bool fadeToBlack{};      // TheCamera.SetFadeColour(0, 0, 0); Fade(2.0, FADE_IN)
    bool punishPlayer{};     // m_nMoney = max(m_nMoney - 100, 0) when positive; ClearWeapons
    bool resurrect{};        // ResetForResurrectionAndFadeOut with the closest hospital
    bool fadeBack{};         // TheCamera.SetFadeColour(0, 0, 0); Fade(3.0, FADE_OUT)
    // CPlayerInfo::ArrestPlayer (0x56E5D0) ran: CDarkel::ResetOnPlayerDeath, STAT 0x85 + 1,
    // CGangWars::EndGangWar(false); then CPed::Say(15, 2300, 1.0, 1, 1, 1) (0x442D48).
    bool arrestPlayer{};
    // 0x44318F: the fine of the arrest (100..1500 by wanted level) and CPed::ClearWeapons; 0 none.
    std::int32_t arrestFine{};
    bool arrestClearWeapons{};
    bool resurrectAtPolice{};  // as resurrect, at CRestart::FindClosestPoliceRestartPoint
};

// CGameLogic::LaRiotsActiveHere (0x441C10): the player at or below z 950 (0x858F4C) with the Riot
// cheat (0x969175), or with the scripts' riots (0xB72958) inside one of the two LA rectangles:
// 1620 < x < 2824, -2178 < y < -1067 or 157 < x < 1630, -1950 < y < -1192 (open bounds).
SA_CORE_API bool LaRiotsActiveHere(const Vector3& playerCoors, bool riotCheat, bool laRiotsActive);

// CGameLogic's state and the wasted and busted paths of Update; the mission-failed / -passed
// paths (3, 4) and the second player are not ported.
class SA_CORE_API GameLogic {
public:
    // CPlayerInfo::m_nPlayerState (0 playing, 1 wasted); the host keeps CPlayerInfo's money.
    std::uint8_t playerState{};
    GameLogicState state{GameLogicState::Playing};
    std::uint32_t timeOfLastEvent{};   // 0x96A8AC
    bool penaltyForDeathApplies{true}; // 0x8A5E48
    bool freeHealthCare{};             // CPlayerInfo::m_bFreeHealthCare (0xB7CEEA)
    bool penaltyForArrestApplies{true}; // 0x8A5E49
    bool getOutOfJailFree{};           // CPlayerInfo::m_bGetOutOfJailFree (0xB7CEE9)
    std::uint8_t bustedAudioStatus{};  // CPlayerInfo::m_nBustedAudioStatus (0xB7CEEC): 1 a line, 2 none
    std::uint16_t lastBustMessageNumber{}; // CPlayerInfo +0x156 (0xB7CEEE): 1..28
    // The two-player game's restart points (AfterDeathStartPoints 0x96A8E0, their headings
    // 0x96A850, NumAfterDeathStartPoints 0x96A890). Only the saved game reads and writes them in
    // single player; the count is written by nothing the port has.
    static constexpr std::size_t kMaxAfterDeathStartPoints = 16;
    std::int32_t numAfterDeathStartPoints{};
    std::array<Vector3, kMaxAfterDeathStartPoints> afterDeathStartPoints{};
    std::array<float, kMaxAfterDeathStartPoints> afterDeathStartPointOrientations{};

    // CGameLogic::Save (0x5D33C0) / Load (0x5D3440), block 4: the count, the two penalty flags,
    // GameState and TimeOfLastEvent, then each point and its heading. Load returns the bytes
    // used, or 0 for a short block or a count over 16 (the executable reads past its tables).
    std::vector<std::uint8_t> Save() const;
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    // CPlayerInfo::ArrestPlayer (0x56E5D0): true when it ran (the player was playing).
    bool ArrestPlayer();
    // The busted path rolls CGeneral::GetRandomNumberInRange(0, 4) this step.
    bool BustedAudioRollNeeded(const GameLogicInputs& in) const {
        return state == GameLogicState::Busted && !in.onMission && bustedAudioStatus == 0;
    }

    // CPlayerInfo::KillPlayer (0x56E580): true when it ran (the player was playing): the host
    // adds the "DEAD" big message (4000 ms, style 2) and STAT 0x87.
    bool KillPlayer();
    // The wasted part of CGameLogic::Update (0x442AD0). restart is CRestart::bFadeInAfterNextDeath:
    // when false, the fade back is skipped once and the flag set again.
    GameLogicActions Update(const GameLogicInputs& in, Restart& restart);

private:
    GameLogicActions UpdateBusted(const GameLogicInputs& in, Restart& restart, GameLogicActions a);
};

}
