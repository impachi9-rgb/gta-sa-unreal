#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace sa {

// CWanted of gta_sa.exe 1.0 US: crimes, the chaos level, wanted stars and their decay.
// docs/notes/wanted.ru.md. Per-player state; the two class statics of the executable
// (MaximumWantedLevel 0x8CDEE4, MaximumChaosLevel 0x8CDEE8) are an explicit WantedLimits
// the caller owns. Cop pursuit lists, police spawning and the scanner audio are not ported.

enum class CrimeType : std::uint32_t {
    None = 0, FireWeapon, DamagedPed, DamagedCop, DamageCar, DamageCopCar, CarSteal, RunRedLight,
    VehicleDamage, Speeding, KillPedWithCar, KillCopPedWithCar, DestroyHeli, SetPedOnFire,
    SetCopPedOnFire, SetCarOnFire, DestroyPlane, Explosion, StabPed, StabCop, DestroyVehicle,
    HitCar, AimGun,
};

struct WantedLimits {
    std::int32_t maximumWantedLevel = 6;    // 0x561C70
    std::int32_t maximumChaosLevel = 9200;
};

struct QueuedCrime {
    std::uint32_t type = 0;
    std::uint32_t id = 0;
    std::uint32_t startTime = 0;
    float position[3]{};
    bool alreadyReported = false;
    bool policeDontReallyCare = false;
};

struct WantedState {
    std::uint32_t chaosLevel = 0;              // m_nChaosLevel (compared as int32 by the exe)
    std::uint32_t chaosLevelBeforeParole = 0;
    std::uint32_t lastTimeWantedDecreased = 0;
    std::uint32_t lastTimeWantedLevelChanged = 0;
    std::uint32_t timeOfParole = 0;
    float multiplier = 1.0f;
    std::uint8_t numCopsInPursuit = 0;
    std::uint8_t maxCopsInPursuit = 0;
    std::uint8_t maxCopCarsInPursuit = 0;
    std::uint16_t chanceOnRoadBlock = 0;
    bool policeBackOff = false;
    bool policeBackOffGarage = false;
    bool everybodyBackOff = false;
    bool swatRequired = false;
    bool fbiRequired = false;
    bool armyRequired = false;
    std::uint32_t currentChaseTime = 0;
    std::uint32_t currentChaseTimeCounter = 0;
    bool timeCounting = false;
    std::int32_t wantedLevel = 0;
    std::int32_t wantedLevelBeforeParole = 0;
    std::array<QueuedCrime, 16> crimes{};
    bool leavePlayerAlone = false;              // +0x298, compared with the back-off flags
    std::array<std::uint32_t, 10> copsInPursuit{}; // m_pCopsInPursuit (+0x1F4), host handles
};

// What the executable reads from the rest of the game.
struct WantedWorld {
    std::uint32_t timeInMs = 0;                 // CTimer::m_snTimeInMilliseconds
    bool doAsIPleaseCheat = false;              // 0x969171
    bool frenzyOnGoing = false;                 // CDarkel status word 0x96A704 == 1
    bool gangWarFighting = false;               // CGangWars::GangWarFightingGoingOn 0x443AC0
    std::uint16_t weatherRegion = 0;            // CWeather::WeatherRegion 0xC81314
    std::int32_t currentArea = 0;               // CGame::currArea 0xB72914
    bool playerVehicleEludes = false;           // law enforcer, or vehicle subclass heli/plane
    std::int32_t policePresence = 0;            // WorkOutPolicePresence(player, 18.0f)
};

// Effects the executable sends elsewhere, recorded for the host.
struct WantedEvents {
    float starsAttained = 0.0f;                 // STAT 0x83 increments
    std::int32_t starsEvaded = 0;               // STAT 0x84 increments by UpdateWantedLevel
    std::int32_t scannerEvents = 0;             // AddAudioEvent(AE_CRIME_COMMITTED) count
    std::uint32_t lastScannerCrime = 0;
    std::int32_t forbiddenTerritoryChecks = 0;  // SetPlayerWantedLevelForForbiddenTerritories(1)
    std::int32_t chaseStatWrites = 0;           // STAT 0x33/0x34 on leaving 5+ stars
    std::int32_t pursuitTotalResets = 0;        // "CopPursuit total messed up" in Update
    std::int32_t pursuitListResorts = 0;        // "CopPursuit pointer list messed up" in Update
};

// What the pursuit functions read of a cop: its position (the matrix position, or the
// placement when the entity has no matrix) and CPed::IsAlive (0x5E0170: not DIE 0x36 / DEAD 0x37).
struct PursuitPed {
    float position[3]{};
    bool alive = true;
};
struct PursuitWorld {
    float playerPosition[3]{};                  // FindPlayerPed(-1)
    std::function<PursuitPed(std::uint32_t)> ped;
};

// CWanted::WorkOutPolicePresence (0x5625F0) reads the ped and vehicle pools.
struct PresencePed {
    std::int32_t pedType = 0;                   // +0x598, cops are 6
    bool alive = true;
    float position[3]{};
};
struct PresenceVehicle {
    bool lawEnforcer = false;                   // +0x428 bit 0
    std::int32_t modelIndex = 0;                // +0x22, 497 (police Maverick) counts too
    bool isPlayerVehicle = false;               // FindPlayerVehicle(-1, false)
    std::uint8_t status = 0;                    // +0x36 >> 3; 4 and 5 do not count
    float position[3]{};
};

SA_CORE_API void WantedInitialise(WantedState& wanted);                           // 0x562390
SA_CORE_API void WantedUpdateWantedLevel(WantedState& wanted, const WantedLimits& limits,
                                         const WantedWorld& world, WantedEvents& events);  // 0x561C90
SA_CORE_API void WantedSetMaximumWantedLevel(WantedLimits& limits, std::int32_t level); // 0x561E70
SA_CORE_API bool WantedAreSwatRequired(const WantedState& wanted);                // 0x561F40
SA_CORE_API bool WantedAreFbiRequired(const WantedState& wanted);                 // 0x561F60
SA_CORE_API bool WantedAreArmyRequired(const WantedState& wanted);                // 0x561F80
SA_CORE_API std::int32_t WantedNumOfHelisRequired(const WantedState& wanted);     // 0x561FA0
SA_CORE_API bool WantedPoliceBackOff(const WantedState& wanted);
SA_CORE_API void WantedClearQdCrimes(WantedState& wanted);                        // 0x561FE0
SA_CORE_API bool WantedAddCrimeToQ(WantedState& wanted, const WantedWorld& world, std::uint32_t type,
                                   std::uint32_t id, const float position[3], bool alreadyReported,
                                   bool policeDontReallyCare);                     // 0x562000
SA_CORE_API void WantedReportCrimeNow(WantedState& wanted, const WantedLimits& limits,
                                      const WantedWorld& world, WantedEvents& events,
                                      std::uint32_t type, bool policeDontReallyCare); // 0x562120
SA_CORE_API void WantedUpdateCrimesQ(WantedState& wanted, const WantedLimits& limits,
                                     const WantedWorld& world, WantedEvents& events);   // 0x562760
SA_CORE_API void WantedRegisterCrime(WantedState& wanted, const WantedWorld& world, std::uint32_t type,
                                     const float position[3], std::uint32_t id,
                                     bool policeDontReallyCare);                   // 0x562410
SA_CORE_API void WantedRegisterCrimeImmediately(WantedState& wanted, const WantedLimits& limits,
                                                const WantedWorld& world, WantedEvents& events,
                                                std::uint32_t type, const float position[3],
                                                std::uint32_t id, bool policeDontReallyCare); // 0x562430
SA_CORE_API void WantedSetWantedLevel(WantedState& wanted, const WantedLimits& limits,
                                      const WantedWorld& world, WantedEvents& events,
                                      std::int32_t level);                         // 0x562470
// 0x562570: back to the level before parole if below it, then up to `level` if above.
SA_CORE_API void WantedSetWantedLevelNoDrop(WantedState& wanted, const WantedLimits& limits,
                                           const WantedWorld& world, WantedEvents& events,
                                           std::int32_t level);
SA_CORE_API void WantedCheatWantedLevel(WantedState& wanted, WantedLimits& limits,
                                        const WantedWorld& world, WantedEvents& events,
                                        std::int32_t level);                       // 0x562540
SA_CORE_API std::int32_t WantedWorkOutPolicePresence(const float position[3], float radius,
                                                     const PresencePed* peds, std::size_t pedCount,
                                                     const PresenceVehicle* vehicles,
                                                     std::size_t vehicleCount);        // 0x5625F0
SA_CORE_API void WantedClearWantedLevelAndGoOnParole(WantedState& wanted, const WantedWorld& world,
                                                     WantedEvents& events);            // 0x5625A0
// 0x562360: sets CWanted's news-helicopter flag (0xB7CB8C) when the police back off or the
// level is outside 3..6; it never clears it.
SA_CORE_API void WantedUpdateEachFrame(const WantedState& playerWanted, bool& newsHeliFlag);

// The cop pursuit list.
SA_CORE_API bool WantedIsInPursuit(const WantedState& wanted, std::uint32_t cop);           // 0x562330
SA_CORE_API void WantedRemovePursuitCop(WantedState& wanted, std::uint32_t cop);             // 0x562C10
SA_CORE_API void WantedRemovePursuitCopFromList(std::uint32_t cop, std::uint32_t list[10],
                                                std::uint8_t& count);                       // 0x562300
SA_CORE_API std::uint32_t WantedComputePursuitCopToDisplace(const PursuitWorld& world, std::uint32_t cop,
                                                            const std::uint32_t list[10]);  // 0x562B00
SA_CORE_API bool WantedCanCopJoinPursuitList(const PursuitWorld& world, std::uint32_t cop,
                                             std::uint8_t maxCops, std::uint32_t list[10],
                                             std::uint8_t& count);                          // 0x562F60
SA_CORE_API bool WantedCanCopJoinPursuit(const WantedState& wanted, const PursuitWorld& world,
                                         std::uint32_t cop);                                // 0x562FB0
SA_CORE_API bool WantedSetPursuitCop(WantedState& wanted, const PursuitWorld& world,
                                     std::uint32_t cop);                                    // 0x563060
SA_CORE_API void WantedRemoveExcessPursuitCops(WantedState& wanted, const PursuitWorld& world); // 0x562C40
// 0x5627D0: is `cop` among the `count` cops in pursuit closest to the player (count <= 10).
SA_CORE_API bool WantedIsClosestCop(const WantedState& wanted, const PursuitWorld& world,
                                    std::uint32_t cop, std::int32_t count);

// CCrime::ReportCrime (0x532010) and FindImmediateDetectionRange (0x531FC0).
struct CrimeVictim {
    bool present = false;                       // the victim entity pointer is not null
    bool isPed = false;                         // entity type 3
    std::int32_t pedType = 0;
    bool validPed = false;                      // 0x5E8A30: in the ped pool and in the world
    bool beingChasedByPolice = false;           // +0x46C bit 23
    std::int32_t pedState = 0;                  // +0x530
    std::uint32_t id = 0;                       // the crime id is the victim pointer
};
struct CrimeReport {
    std::uint32_t type = 0;
    CrimeVictim victim;
    bool criminalIsPlayer = false;              // pedType 0 or 1
    std::int32_t criminalWantedLevel = 0;       // 0x41BE60 on the criminal
    float criminalPosition[3]{};
    bool germanGame = false;                    // CLocalisation::GermanGame
    // WorkOutPolicePresence(criminal position, range) of the host.
    std::function<std::int32_t(const float[3], float)> policePresence;
};
struct CrimeReportResult {
    bool goodCitizenBonus = false;              // "GOODBOY" big message, +$50 to the player in focus
};
SA_CORE_API float CrimeFindImmediateDetectionRange(std::uint32_t type);                    // 0x531FC0
// `wanted` is FindPlayerPed(-1)'s; the exe reports every crime there, whoever the criminal is.
SA_CORE_API CrimeReportResult CrimeReportCrime(WantedState& wanted, const WantedLimits& limits,
                                               const WantedWorld& world, WantedEvents& events,
                                               const CrimeReport& report);                 // 0x532010
SA_CORE_API bool PoliceDontCareAboutCrimesAgainstPedType(std::int32_t pedType);            // 0x608A40

SA_CORE_API void WantedUpdate(WantedState& wanted, const WantedLimits& limits, const WantedWorld& world,
                              WantedEvents& events);                               // 0x562C90

}  // namespace sa
