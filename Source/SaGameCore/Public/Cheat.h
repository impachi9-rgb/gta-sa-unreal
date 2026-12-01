#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace sa {

// CCheat of gta_sa.exe 1.0 US (docs/notes/cheats.ru.md): the string of the last typed keys
// (m_CheatString 0x969110), the key table (m_aCheatHashKeys 0x8A5CC8), the function table
// (m_aCheatFunctions 0x8A5B58) and the active flags (m_aCheatsActive 0x969130).
//
// The index of a cheat is its row in the exe's two tables; the names follow what the row's
// function does, not gta-reversed's eCheats (its rows 43..89 are shifted against the exe).
namespace cheat {
enum Id : std::int32_t {
    WeaponSet1 = 0,
    WeaponSet2 = 1,
    WeaponSet3 = 2,
    MoneyArmourHealth = 3,
    WantedLevelUp = 4,
    WantedLevelDown = 5,
    SunnyWeather = 6,
    ExtraSunnyWeather = 7,
    CloudyWeather = 8,
    RainyWeather = 9,
    FoggyWeather = 10,
    FasterClock = 11,
    FastTime = 12,
    SlowTime = 13,
    Mayhem = 14,
    EverybodyAttacksPlayer = 15,
    EveryoneArmed = 16,
    Tank = 17,
    StockCar = 18,
    StockCar2 = 19,
    StockCar3 = 20,
    StockCar4 = 21,
    Hearse = 22,
    Lovefist = 23,
    Trashmaster = 24,
    Golfcart = 25,
    BlowUpCars = 26,
    InvisibleCars = 27,
    PerfectHandling = 28,
    Suicide = 29,
    GreenLights = 30,
    AggressiveDrivers = 31,
    PinkCars = 32,
    BlackCars = 33,
    CarsOnWater = 34,
    BoatsFly = 35,
    Fat = 36,
    Muscle = 37,
    Skinny = 38,
    ElvisLives = 39,
    VillagePeople = 40,
    BeachParty = 41,
    Gangs = 42,
    GangLand = 43,
    Ninja = 44,
    LoveConquersAll = 45,
    AllCarsAreShit = 46,
    AllCarsAreGreat = 47,
    CarsFly = 48,
    HugeBunnyHop = 49,
    Flyboy = 50,
    Vortex = 51,
    SmashNBoom = 52,
    AllCarsHaveNitro = 53,
    CarsFloatAwayWhenHit = 54,
    Midnight = 55,
    Dusk = 56,
    Storm = 57,
    Sandstorm = 58,
    Predator = 59,
    MegaJump = 60,
    InfiniteHealth = 61,
    InfiniteOxygen = 62,
    Parachute = 63,
    Jetpack = 64,
    NotWanted = 65,
    Wanted = 66,
    MegaPunch = 67,
    NeverGetHungry = 68,
    Riot = 69,
    Funhouse = 70,
    Adrenaline = 71,
    InfiniteAmmo = 72,
    Driveby = 73,
    ReducedTraffic = 74,
    CountrysideInvasion = 75,
    WannaBeInMyGang = 76,
    NoOneCanStopUs = 77,
    RocketMayhem = 78,
    MaxRespect = 79,
    MaxSexAppeal = 80,
    Stamina = 81,
    WeaponSkills = 82,
    VehicleSkills = 83,
    Apache = 84,
    Quad = 85,
    Tanker = 86,
    Dozer = 87,
    StuntPlane = 88,
    MonsterTruck = 89,
    Script90 = 90, // no key and no function: the scripts toggle these two through ApplyCheat
    Script91 = 91,
    Count = 92,
};
}

constexpr std::int32_t kCheatStringSize = 30;
constexpr std::int32_t kCheatMinKeyLength = 6;

// CKeyGen::GetKey (0x53CF00): CRC-32 (table 0x8CD068) from 0xFFFFFFFF without the final
// complement and without case folding.
SA_CORE_API std::uint32_t CheatKey(const char* text);
// m_aCheatHashKeys[index]; rows 19, 34, 59, 90 and 91 hold 0.
SA_CORE_API std::uint32_t CheatHashKey(std::int32_t index);
// m_aCheatFunctions[index] is not null (a row without a function only toggles its flag).
SA_CORE_API bool CheatHasFunction(std::int32_t index);
// A name for logs and notes (the enumerator's name).
SA_CORE_API const char* CheatName(std::int32_t index);

// Everything CCheat's functions call or write outside CCheat, one method per call. The default
// implementations do nothing; a host overrides those whose system it has.
class SA_CORE_API CheatGame {
public:
    virtual ~CheatGame() = default;

    virtual bool CutsceneRunning() { return false; }                     // CCutsceneMgr::ms_running (0xB5F851)
    // CHud::SetHelpMessage(TheText.Get(deactivated ? "CHEAT8" : "CHEAT1"), true, false, false).
    virtual void HelpMessage(bool deactivated) { (void)deactivated; }
    virtual void IncrementStat(std::int32_t stat, float value) { (void)stat; (void)value; } // 0x55C180
    virtual void SetStatValue(std::int32_t stat, float value) { (void)stat; (void)value; }  // 0x55A070

    virtual void ForceWeatherNow(std::int32_t weather) { (void)weather; } // CWeather::ForceWeatherNow (0x72A4F0)
    virtual void ReleaseWeather() {}                                      // CWeather::ReleaseWeather (0x72A510)
    virtual void SetRainAndWind(float rain, float wind) { (void)rain; (void)wind; } // CWeather::Rain 0xC81324, Wind 0xC812F0
    virtual float TimeScale() { return 1.0f; }                            // CTimer::ms_fTimeScale (0xB7CB64)
    virtual void SetTimeScale(float scale) { (void)scale; }
    // CClock::ms_nGameClockHours / Minutes / Seconds (0xB70153, 0xB70152, 0xB70150).
    virtual void SetClock(std::uint8_t hours, std::uint8_t minutes, std::uint16_t seconds) {
        (void)hours; (void)minutes; (void)seconds;
    }

    // The player (FindPlayerPed(-1)) and its CPlayerInfo.
    virtual void AddMoney(std::int32_t amount) { (void)amount; }          // CPlayerInfo::m_nMoney
    virtual std::uint8_t MaxHealth() { return 100; }                      // CPlayerInfo::m_nMaxHealth (0xB7CEE7)
    virtual std::uint8_t MaxArmour() { return 100; }                      // CPlayerInfo::m_nMaxArmour (0xB7CEE8)
    virtual void SetPlayerHealth(float health) { (void)health; }          // CPed::m_fHealth
    virtual void SetPlayerArmour(float armour) { (void)armour; }          // CPed::m_fArmour
    virtual bool PlayerDriving() { return false; }                        // m_nPedState == PEDSTATE_DRIVING (50)
    virtual std::int32_t WantedLevel() { return 0; }                      // CWanted::m_nWantedLevel
    virtual void CheatWantedLevel(std::int32_t level) { (void)level; }    // CPlayerPed::CheatWantedLevel (0x609F50)
    virtual void RebuildPlayer() {}                                       // CClothes::RebuildPlayer(player, false) (0x5A82C0)
    // CPedClothesDesc::SetTextureAndModel (0x5A8080); a null name is passed as null.
    virtual void SetPlayerClothes(const char* texture, const char* model, std::int32_t part) {
        (void)texture; (void)model; (void)part;
    }
    virtual void ClearAdrenaline() {}                                     // CPlayerPedData flags (+0x34) &= ~2
    virtual void GiveAdrenalinePickup() {}                                // CPickups::GivePlayerGoodiesWithPickUpMI(MI_PICKUP_ADRENALINE, 0)
    virtual bool SecondPlayer() { return false; }                         // FindPlayerPed(1) != nullptr
    // CPed::GiveWeapon(type, ammo, true) (0x5E6080) for player 0 or 1.
    virtual void GiveWeapon(std::int32_t player, std::int32_t type, std::int32_t ammo) {
        (void)player; (void)type; (void)ammo;
    }
    virtual void SetCurrentWeapon(std::int32_t type) { (void)type; }      // 0x5E6280
    virtual void GiveDelayedWeapon(std::int32_t type, std::int32_t ammo) { (void)type; (void)ammo; } // 0x5E89B0
    virtual std::int32_t WeaponInSlot(std::int32_t slot) { (void)slot; return 0; } // m_aWeapons[slot].m_Type
    virtual void GiveJetpack() {}                                         // the body of 0x439600
    virtual void Suicide() {}                                             // the body of 0x438FF0

    // The player's vehicle (FindPlayerVehicle(-1, false)): -1 without one, else its
    // m_nVehicleType (0 automobile, 9 bike).
    virtual std::int32_t PlayerVehicleType() { return -1; }
    virtual void SetPlayerVehicleHealth(float health) { (void)health; }   // CVehicle::m_fHealth
    // Automobile: m_fBurnTimer = 0, bike: m_BlowUpTimer = 0; then the virtual Fix().
    virtual void FixPlayerVehicle() {}

    // CStreaming.
    virtual void RequestModel(std::int32_t model, std::int32_t flags) { (void)model; (void)flags; } // 0x4087E0
    virtual void LoadAllRequestedModels() {}                              // 0x40EA10 (false)
    virtual void SetModelIsDeletable(std::int32_t model) { (void)model; } // 0x409C10
    virtual bool ModelLoaded(std::int32_t model) { (void)model; return false; } // ms_aInfoForModel[model].loadState == 1
    virtual void StreamPedsIntoRandomSlots(const std::array<std::int32_t, 8>& models) { (void)models; } // 0x40BDA0
    virtual void ReclassifyLoadedCars() {}                                // 0x40AFA0

    // The world.
    virtual void SetOnlyCreateRandomGangMembers(bool on) { (void)on; }    // CPopulation (0xC0FCB3)
    virtual void SetHeatHaze(bool on) { (void)on; }                       // CPostEffects::m_bHeatHazeFX (0xC402BA)
    // 0x439B20 with the flag on: every ped type 4..22 hates all 20 types, every ped that is not a
    // player hates them too and attacks its closest ped.
    virtual void Mayhem() {}
    // 0x439C70 with the flag on: every ped that is not a player hates the player and attacks.
    virtual void EverybodyAttacksPlayer() {}
    virtual void BlowUpAllCars() {}                                       // 0x439D80
    // CCheat::VehicleCheat (0x43A0B0): a vehicle of the model in front of the player; false when
    // none was created.
    virtual bool SpawnVehicle(std::int32_t model) { (void)model; return false; }
    // The trailer of 0x43A570: a CTrailer (model 584) at the tanker, heading 3.4907 rad
    // (200 degrees), status 4, added to the world and linked to the tanker.
    virtual void AttachTankerTrailer() {}
};

// CCheat::VehicleCheat's placement of the new vehicle: the player's position plus his forward
// (the matrix's up row) times the model's bound radius + 2, and his heading + pi/2.
struct CheatVehiclePlacement {
    float x{}, y{}, z{};
    float heading{};
};
SA_CORE_API CheatVehiclePlacement PlaceCheatVehicle(const float playerPosition[3], const float playerForward[3],
                                                   float playerHeading, float boundRadius);

// CVehicleModelInfo::ChooseVehicleColour (0x4C8500), its first branch: a model without colours
// or the black traffic cheat (0x969151) gives colour 0 to all four slots, else the pink traffic
// cheat (0x969150) gives 126; in both cases the model's m_nLastColorVariation stays. Returns
// whether the branch decided (false: the model's own pairs are chosen).
SA_CORE_API bool CheatVehicleColour(bool pinkCars, bool blackCars, std::int32_t numColours, std::uint8_t& colour);
// InvisibleCars (row 27, flag 0x96914B). CAutomobile::Render (0x6A2B4B) then skips
// CVehicle::Render and draws only the first atomic of m_aCarNodes 4, 7, 2, 5 and, when the
// model has them, 3 and 6: the wheels. CBoat::Render (0x6F0226) skips CVehicle::Render too.
// CHeli::Render and CPlane::Render (0x6CAB70) do not read the flag. vehicleType: 0 automobile
// (subType 3 heli and 4 plane excepted), 5 boat.
enum class InvisibleCarsDraw : std::uint8_t { Everything, WheelsOnly, Nothing };
SA_CORE_API InvisibleCarsDraw InvisibleCarsRender(bool invisibleCars, std::int32_t vehicleType, std::int32_t subType);
SA_CORE_API bool InvisibleCarsDrawsNode(std::int32_t carNode);

class SA_CORE_API Cheats {
public:
    // CCheat::AddToCheatString (0x438480). Returns the row whose cheat ran, -1 without one
    // (the exe returns nothing).
    std::int32_t AddToCheatString(char key, CheatGame& game);
    // 0x438370, as the scripts call it: the row's function, or its flag toggled.
    void ApplyCheat(std::int32_t index, CheatGame& game);
    // CCheat::ResetCheats (0x438450).
    void ResetCheats(CheatGame& game);
    // CCheat::DoCheats (0x439AF0): every standard key that is down now and was not on the frame
    // before goes into the string, in key order. Returns how many cheats ran.
    std::int32_t DoCheats(const std::int16_t* newKeys, const std::int16_t* oldKeys, CheatGame& game);

    bool Active(std::int32_t index) const { return active_[static_cast<std::size_t>(index)]; }
    void SetActive(std::int32_t index, bool on) { active_[static_cast<std::size_t>(index)] = on; }
    const std::array<bool, cheat::Count>& Flags() const { return active_; }
    const char* String() const { return string_.data(); }
    bool HasPlayerCheated() const { return hasPlayerCheated_; } // m_bHasPlayerCheated (0x96918C)
    void SetHasPlayerCheated(bool on) { hasPlayerCheated_ = on; }
    // The string's bytes as they are (29 at most; the 30th stays 0), for saves and tests.
    void SetString(const char* bytes, std::size_t size);

    // CCheat::IsZoneStreamingAllowed (0x407410).
    bool IsZoneStreamingAllowed() const;

private:
    void Run(std::int32_t index, CheatGame& game);
    void Toggle(std::int32_t index) { active_[static_cast<std::size_t>(index)] = !active_[static_cast<std::size_t>(index)]; }
    void HealthCheat(CheatGame& game);
    void HandleSpecialCheats(std::int32_t index, CheatGame& game);
    void RebuildPlayer(CheatGame& game);
    void WeaponSet(CheatGame& game, const std::int32_t* request, std::size_t requests, const std::int32_t (*weapons)[2],
                   std::size_t count, const std::int32_t* deletable, std::size_t deletables);
    void EverybodyAttacksPlayerCheat(CheatGame& game);
    void BeachPartyCheat(CheatGame& game);
    void FunhouseCheat(CheatGame& game);
    void CountrysideInvasionCheat(CheatGame& game);
    void NinjaCheat(CheatGame& game);

    std::array<char, kCheatStringSize> string_{};
    std::array<bool, cheat::Count> active_{};
    bool hasPlayerCheated_{};
};

}
