#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sa {
namespace stat {
inline constexpr std::uint16_t Fat = 21, Stamina = 22, Muscle = 23, MaxHealth = 24, SexAppeal = 25,
                               Respect = 64, PistolSkill = 69, DrivingSkill = 160, Energy = 165,
                               TimesCheated = 137, FlyingSkill = 223, LungCapacity = 225, BikeSkill = 229,
                               CyclingSkill = 230;
}
struct StatMessage {
    std::uint16_t id{};
    bool displayed{};
    std::uint8_t condition{};
    float value{};
    std::array<char, 8> key{};
};
struct StatsMessageEvent {
    std::string textKey; // nonempty: SetHelpMessage; empty: SetHelpMessageStatUpdate
    bool increase{};
    std::uint16_t id{};
    float difference{}, maximum{};
    bool quickMessage{}, addToBrief{}; // SetHelpMessage's flags (NOTEAT passes both)
};
struct StatsPlayer {
    float health{100.f};
    std::uint8_t maxHealth{100}, groupMembers{};
    std::int16_t hunger{};
    std::int32_t money{};
    bool exists{true}, cheated{};
};
struct StatsVehicle {
    Vector3 velocity{};
    float gasPedal{}, upZ{1.f};
    std::int32_t vehicleType{};
    std::uint8_t wheelsOnGround{4};
    bool onGround{};
};
// What CPlayerInfo::WorkOutEnergyFromHunger (0x56E610) reads besides CStats and the player.
struct HungerInputs {
    bool neverHungry{};      // CCheat::m_aCheatsActive[NeverGetHungry] 0x969174
    bool controlsDisabled{}; // CPad 0 DisablePlayerControls (+0x10E) != 0
    bool menuInUse{};        // CMenuSystem::num_menus_in_use 0xBA82E3
    bool wideScreen{};       // TheCamera.m_bWideScreenOn 0xB6F065
    bool cutsceneRunning{};  // CCutsceneMgr::ms_running 0xB5F851
    bool coopGame{};         // CGameLogic::IsCoopGameGoingOn 0x441390
    bool remoteVehicle{};    // CPlayerInfo::m_pRemoteVehicle (+0xB0)
    bool pedExists{true};    // CPlayerInfo::m_pPed
    bool attached{};         // m_pPed->m_pAttachedTo (+0xFC)
    std::uint8_t clockHours{}; // CClock::ms_nGameClockHours 0xB70153
};
// The function's static locals 0xB9B8F0..0xB9B8F4. They are not saved and not reset by CStats::Init.
struct HungerState {
    bool initialised{};          // 0xB9B8F4 bit 0
    std::uint8_t lastHour{};     // 0xB9B8F2
    std::uint8_t lastHungry{};   // 0xB9B8F1, compared unsigned (MOVZX)
    bool messageShown{};         // 0xB9B8F0
};
struct HungerResult {
    bool rumble{}; // CPed::Say(0x151) and CPad::StartShake(400, 110, 0) of pad 0
};
// CStats of the reviewed 1.0 US image. The original's widths, side effects and
// serialization are kept; see docs/notes/stats.ru.md for addresses and boundaries.
class SA_CORE_API Stats {
  public:
    static constexpr std::size_t kSaveSize = 1940;
    std::array<float, 82> floats{};
    std::array<std::int32_t, 223> ints{};
    std::array<std::int32_t, 32> pedsKilled{};
    std::array<char, 8> lastMission{};
    std::array<std::int32_t, 14> favoriteRadio{};
    std::array<std::int32_t, 100> missionsAttempted{};
    std::array<float, 59> reactions{};
    std::array<StatMessage, 128> messages{};
    std::uint32_t messageCount{};
    bool messageDisplayed{}, showUpdates{true};
    // native B794D8..B79514, in order; Init deliberately resets only its nine counters.
    enum Counter : unsigned {
        Sprint,
        CycleStamina,
        CycleSkill,
        SwimStamina,
        SwimUnderwater,
        Driving,
        Flying,
        Boat,
        Bike,
        Fat,
        Running,
        Weapon,
        Death,
        Health,
        AddHealth,
        LastWeapon
    };
    std::array<std::uint32_t, 16> counters{};
    std::uint8_t fatMessageState{};
    float previousRespect{-99.f}, displayedRespect{-99.f};
    StatsPlayer player; // player.hunger is CPlayerInfo::m_nNumHoursDidntEat (+0x144, int16)
    HungerState hungerState;
    float timeStep{1.f};
    // These are CStats' own suppression conditions, in addition to CHud's blockers.
    bool controlsDisabled{}, wideScreen{}, replay{}, helpDisplayed{}, menuInUse{}, twoPlayer{};
    std::function<void(const StatsMessageEvent &)> report;

    void Init();
    bool LoadStatUpdateConditions(std::string_view text, std::string *error = nullptr);
    bool LoadActionReactionStats(std::string_view text, std::string *error = nullptr);
    float GetStatValue(std::uint16_t id) const;
    void SetStatValue(std::uint16_t id, float value);
    void IncrementStat(std::uint16_t id, float value = 1.f);
    void DecrementStat(std::uint16_t id, float value = 1.f);
    void ModifyStat(std::uint16_t id, float value);
    // CStats::GetStatID 0x558DE0: copied text instead of the native shared scratch buffer.
    static std::string GetStatID(std::uint16_t id);
    // CStats::IsStatFloat (matching name GetStatType), 0x558E30.
    static bool IsStatFloat(std::uint16_t id) {
        return id < 82;
    }
    // 0x558E70 / 0x558E80 / 0x558EA0. Valid mission indices are 0..99.
    // The getter returns only the native low byte; the counter itself is int32.
    std::uint8_t GetTimesMissionAttempted(std::uint8_t mission) const;
    void RegisterMissionAttempted(std::uint8_t mission);
    void RegisterMissionPassed(std::uint8_t mission);
    // 0x558F90: a writable view into this Stats object's persistent station list.
    std::span<std::int32_t, 14> GetFullFavoriteRadioStationList();
    // 0x559590 uses the LOW BYTE of the stat ID, as the original entry point does.
    static bool SafeToShowThisStat(std::uint8_t id, bool germanGame);
    // 0x5595F0: strict +/-40, no update for unordered comparisons.
    static bool CheckForThreshold(float& stored, float value);
    static bool IsStatCapped(std::uint16_t id);
    void CheckForStatsMessage();
    void DisplayScriptStatUpdateMessage(bool increase, std::uint16_t id, float difference);
    void UpdateFatAndMuscleStats(std::uint32_t activity);
    void UpdateStatsWhenRunning();
    void UpdateStatsWhenSprinting();
    void UpdateStatsWhenCycling(bool sprint, const StatsVehicle &vehicle);
    void UpdateStatsWhenSwimming(bool underwater, bool fast);
    void UpdateStatsWhenDriving(const StatsVehicle &vehicle);
    void UpdateStatsWhenFlying(const StatsVehicle &vehicle);
    void UpdateStatsWhenOnMotorBike(const StatsVehicle &vehicle);
    void UpdateStatsWhenWeaponHit(std::int32_t weaponType);
    void UpdateStatsWhenFighting();
    void UpdateStatsAddToHealth(std::uint32_t amount);
    void UpdateStatsOnRespawn();
    // CPlayerInfo::WorkOutEnergyFromHunger (0x56E610): once per CPlayerInfo::Process, the hours
    // without food, the NOTEAT help after 48 and then each game hour -25 fat, -25 muscle or -2 health.
    HungerResult WorkOutEnergyFromHunger(const HungerInputs &in);
    float GetFatAndMuscleModifier(std::uint32_t ability) const;
    float GetPercentageProgress() const;
    void UpdateRespectStat(bool reset, bool maximumCheat, float gangTerritoryFraction,
                           std::int32_t taggedPercentage);
    // weightedVehicleAppeal is the nearby-car query's result (0 without a vehicle).
    void UpdateSexAppealStat(bool maximumCheat, float weightedVehicleAppeal);
    std::int32_t FindCriminalRatingNumber() const;
    std::int32_t FindMaxNumberOfGroupMembers() const;
    static std::int32_t ConvertToMins(std::int32_t value);
    static std::int32_t ConvertToSecs(std::int32_t value);
    std::vector<std::uint8_t> Save();
    bool Load(std::span<const std::uint8_t> bytes);

  private:
    void ReactionIncrement(std::uint16_t id);
    bool SkillTick(Counter counter, float seconds, std::uint16_t id, float amount);
    std::uint32_t StepMilliseconds() const;
};
} // namespace sa
