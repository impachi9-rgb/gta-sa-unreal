// CGangWars (gta_sa.exe 1.0 US, 0x443920..0x446F46): gang territories, the war the player
// starts by killing Ballas or Vagos in their zone (three waves), and the attacks on Grove zones.
// Read in the executable's disassembly; gta-reversed's GangWars.cpp/.h are the map of names.
// The world effects (peds, cars, text, radar, stats, streaming) go through GangWarsWorld.
#pragma once

#include "SaCoreExport.h"
#include "TheZones.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace sa {

namespace gang {
// eGangID; ped type = gang + 7 (PED_TYPE_GANG1).
constexpr std::int32_t kBallas = 0, kGrove = 1, kVagos = 2, kRifa = 3, kDaNang = 4, kMafia = 5,
                       kTriad = 6, kAztecas = 7, kCount = 10;
// eGangWarState (State, 0x96AB64) and eGangAttackState (State2, 0x96AB4C).
constexpr std::int32_t kNotInWar = 0, kPreFirstWave = 1, kFirstWave = 2, kPreSecondWave = 3,
                       kSecondWave = 4, kPreThirdWave = 5, kThirdWave = 6;
constexpr std::int32_t kNoAttack = 0, kWarNotified = 1, kPlayerCameToWar = 2;
// The CStats ids the wars touch.
constexpr std::uint16_t kStatRespect = 0x44, kStatCityUnlocked = 0xB5, kStatTerritoriesTaken = 0xEA,
                        kStatTerritoriesLost = 0xEB, kStatTerritoriesHeld = 0xEC,
                        kStatHighestTerritoriesHeld = 0xED;
}

// gaGangColorsR/G/B (0x8D1344, 0x8D1350, 0x8D135C).
SA_CORE_API ZoneRadarColour GangColour(std::int32_t gang);
// The colour SetCoordBlip/SetEntityBlip get: r << 24 | g << 16 | b << 8 | 0xFF.
SA_CORE_API std::uint32_t GangBlipColour(std::int32_t gang);

// The globals of CGangWars (0x96AB28..0x96ABD0, ZoneInfoForTraining 0x8A5F40). A zone is a
// navigation zone index, a zone info an index of the zone info array (-1: none; the executable
// keeps pointers). The attack-wave drive-by car (pDriveByCar 0x96AB28) is the host's.
struct GangWarsState {
    std::array<std::int32_t, 3> gangRatingStrength{}; // 0x96AB2C
    std::array<std::int32_t, 3> gangRatings{};        // 0x96AB38
    std::int32_t fightTimer{};                        // 0x96AB44, ms
    float timeTillNextAttack{};                       // 0x96AB48, ms
    std::int32_t state2{};                            // 0x96AB4C
    std::int32_t gang2{};                             // 0x96AB50
    std::uint32_t lastTimeInArea{};                   // 0x96AB54
    std::int32_t warFerocity{};                       // 0x96AB58
    float provocation{};                              // 0x96AB5C
    std::uint32_t timeStarted{};                      // 0x96AB60
    std::int32_t state{};                             // 0x96AB64
    std::array<std::int32_t, 6> specificZones{};      // 0x96AB68
    float difficulty{};                               // 0x96AB80
    std::int32_t gang1{};                             // 0x96AB84
    std::int32_t zoneToFightOver{-1};                 // 0x96AB88
    std::int32_t zoneInfoToFightOver{-1};             // 0x96AB8C
    bool gangWarsActive{};                            // 0x96AB90
    bool trainingMission{};                           // 0x96AB91
    bool playerIsCloseby{};                           // 0x96AB92
    bool canTriggerGangWarWhenOnAMission{};           // 0x96AB93
    std::int32_t numSpecificZones{};                  // 0x96AB94
    std::int32_t radarBlip{};                         // 0x96AB98
    float territoryUnderControlPercentage{};          // 0x96AB9C
    bool isPlayerOnAMission{};                        // 0x96ABA0
    Vector3 coorsOfPlayerAtStartOfWar{};              // 0x96ABBC
    Vector3 pointOfAttack{};                          // 0x96ABC8
    std::int32_t zoneInfoForTraining{-1};             // 0x8A5F40
};

// What CGangWars asks of the rest of the game. Messages are CMessages::AddMessageQ(text, 4500,
// 1, true) followed by AddToPreviousBriefArray(brief): the executable passes GW_WARN as the brief
// of GW_FLEE.
class GangWarsWorld {
public:
    virtual ~GangWarsWorld() = default;
    virtual bool IsPlayerOnAMission() = 0;           // CTheScripts::IsPlayerOnAMission 0x464D50
    virtual bool IsCoopGameGoingOn() = 0;            // CGameLogic::IsCoopGameGoingOn 0x441390
    virtual Vector3 PlayerCoors() = 0;               // CWorld::FindPlayerCoors 0x56E010
    // CWorld::FindPlayerVehicle's m_nVehicleSubType is 3 (heli) or 4 (plane).
    virtual bool PlayerInHeliOrPlane() = 0;
    virtual bool CreateAttackWave(std::int32_t warFerocity, std::int32_t wave) = 0; // 0x444810
    virtual bool CreateDefendingGroup() = 0;                                        // 0x4453D0
    virtual bool AttackWaveOvercome() = 0;                                          // 0x445B30
    virtual std::uint32_t ReleasePedsInAttackWave(bool endOfWar, bool restoreAcquaintance) = 0; // 0x445C30
    virtual void ReleaseCarsInAttackWave() = 0;      // 0x445E20
    virtual void ClearTheStreets() = 0;              // 0x4444B0
    virtual void TellGangMembersTo(bool warEnding) = 0; // 0x444530
    virtual void CheerVictory(std::int32_t zone) = 0;   // 0x444040, zone = pZoneToFightOver
    virtual void AddMessage(const char* text, const char* brief) = 0;
    virtual void SetHelpMessage(const char* text) = 0;  // CHud::SetHelpMessage(text, true, false, true)
    virtual void IncrementStat(std::uint16_t stat, float value) = 0;
    virtual void DecrementStat(std::uint16_t stat, float value) = 0;
    virtual void SetStatValue(std::uint16_t stat, float value) = 0;
    virtual float GetStatValue(std::uint16_t stat) = 0;
    // CRadar::SetCoordBlip(BLIP_COORD, point, colour, BLIP_DISPLAY_BLIPONLY, "CODEGW1").
    virtual std::int32_t SetCoordBlip(const Vector3& point, std::uint32_t colour) = 0;
    virtual void SetBlipSprite(std::int32_t blip, std::int32_t sprite) = 0;
    virtual void ChangeBlipDisplay(std::int32_t blip, std::int32_t display) = 0;
    virtual void ClearBlip(std::int32_t blip) = 0;
    virtual void StreamZoneModelsGangs(const Vector3& point) = 0; // CStreaming 0x40AA10
};

// CGame::Process's view of the frame when it calls CGangWars::Update.
// A territory CRadar::DrawRadarGangOverlay (0x586650) draws: a navigation zone's rectangle in
// its zone info's colour (ui::RadarArea for the radar).
struct GangTerritory {
    float minX{}, minY{}, maxX{}, maxY{};
    ZoneRadarColour colour{};
};

struct GangWarsFrame {
    std::uint32_t timeInMilliseconds{};         // CTimer::m_snTimeInMilliseconds 0xB7CB84
    std::uint32_t previousTimeInMilliseconds{}; // 0xB7CB78
    float timeStep{};                           // CTimer::ms_fTimeStep 0xB7CB5C
    std::uint32_t frameCounter{};               // CTimer::m_FrameCounter 0xB7CB4C
    bool cutsceneProcessing{};                  // CCutsceneMgr::ms_cutsceneProcessing 0xB5F852
    std::int32_t currArea{};                    // CGame::currArea 0xB72914
    std::int16_t weatherRegion{};               // CWeather::WeatherRegion 0xC81314
};

class SA_CORE_API GangWars {
public:
    GangWarsState& State() { return state_; }
    const GangWarsState& State() const { return state_; }

    void InitAtStartOfGame();                                              // 0x443920
    void AddKillToProvocation(const TheZones& zones, std::int32_t pedType, bool playerOnMission); // 0x443950
    bool DontCreateCivilians() const { return state_.state != gang::kNotInWar; } // 0x4439C0
    bool GangWarGoingOn() const;                                           // 0x443AA0
    bool GangWarFightingGoingOn() const;                                   // 0x443AC0
    static bool DoesPlayerControlThisZone(const ZoneInfo& info);           // 0x443AE0
    bool CanPlayerStartAGangWarHere(const TheZones& zones, std::int32_t info) const; // 0x443F80
    // CTheZones::FillZonesWithGangColours (0x572440) with this war state's eligibility.
    void FillZonesWithGangColours(TheZones& zones, bool disabled) const;
    bool PickZoneToAttack(const TheZones& zones, GangWarsWorld& world, CrtRandom& random); // 0x443B00
    static float CalculateTimeTillNextAttack(CrtRandom& random);           // 0x443DB0
    void UpdateTerritoryUnderControlPercentage(const TheZones& zones, GangWarsWorld& world); // 0x443DE0
    void ClearSpecificZonesToTriggerGangWar(TheZones& zones);              // 0x443FF0
    void SetSpecificZoneToTriggerGangWar(TheZones& zones, std::int32_t zone); // 0x444010
    void StartDefensiveGangWar(TheZones& zones, GangWarsWorld& world, CrtRandom& random); // 0x444300
    bool MakePlayerGainInfluenceInZone(TheZones& zones, GangWarsWorld& world, float removeMult); // 0x445E80
    void StrengthenPlayerInfluenceInZone(TheZones& zones, GangWarsWorld& world, std::int32_t density); // 0x445F50
    void MakeEnemyGainInfluenceInZone(TheZones& zones, GangWarsWorld& world, std::int32_t gang,
                                      std::int32_t density);              // 0x445FD0
    void StartOffensiveGangWar(TheZones& zones, GangWarsWorld& world, std::uint32_t now); // 0x446050
    void DoStuffWhenPlayerVictorious(TheZones& zones, GangWarsWorld& world); // 0x446400
    void EndGangWar(TheZones& zones, GangWarsWorld& world, CrtRandom& random, bool end); // 0x4464C0
    void SetGangWarsActive(TheZones& zones, GangWarsWorld& world, CrtRandom& random, bool active); // 0x446570
    void SwitchGangWarsActive(TheZones& zones, GangWarsWorld& world, CrtRandom& random) { // 0x4465F0
        SetGangWarsActive(zones, world, random, !state_.gangWarsActive);
    }
    // CGangWars::TellStreamingWhichGangsAreNeeded (0x443D50).
    void TellStreamingWhichGangsAreNeeded(const Vector3& player, std::uint32_t& gangs) const;
    void Update(TheZones& zones, GangWarsWorld& world, CrtRandom& random, const GangWarsFrame& frame); // 0x446610
    // The zone loop of CRadar::DrawRadarGangOverlay (0x586650): with gang wars active and the map
    // legend's gang areas shown (FrontEndMenuManager +0x49, 0xBA6791), each zone whose radar mode is
    // 1 (its colour) or 2 (the alpha pulses with timeMs & 0x3FF) where a war can start. timeMs is
    // CTimer::m_snTimeInMilliseconds, or the pause-mode time while the menu is active.
    std::vector<GangTerritory> RadarGangAreas(const TheZones& zones, std::uint32_t timeMs, bool showGangAreas) const;

    // CGangWars::Save (0x5D5530) with CGangWarsSaveStructure::Construct (0x5D2620), block 23:
    // u32 0x58 and the structure. Construct names the fought-over zone info and navigation zone
    // by their index only when it is below the current count (NumberOfZoneInfos 0xBA1DE8,
    // NumberOfNavigationZones 0xBA3794), otherwise -1. The structure is a local in the exe: its
    // padding after the two bools is stack. The port writes what the last loaded block held
    // there (zeros in a new game), so a loaded file is written back bit for bit.
    static constexpr std::size_t kSaveStructureSize = 0x58;
    std::vector<std::uint8_t> Save(std::int32_t numberOfZoneInfos, std::int32_t numberOfNavigationZones) const;
    // CGangWars::Load (0x5D3EB0) with Extract (0x5D2740): the size is read and not used; an
    // index is kept as it is (the exe makes a pointer of it without a check). Returns the bytes
    // used, or 0 for a short block.
    std::size_t Load(const std::uint8_t* data, std::size_t size);

private:
    ZoneInfo* FoughtOver(TheZones& zones) const;
    void MarkZoneAttacked(TheZones& zones) const;
    GangWarsState state_;
    std::array<std::uint8_t, 3> savePaddingActive_{}, savePaddingCloseby_{};
};

// CGangWars::AttackWaveOvercome (0x445B30) over the peds with bPartOfAttackWave: a dying or dead
// one leaves the wave (the host clears its flag); the wave is overcome when at most one is
// alive and none of them is within 45 of the player.
struct GangWarsWavePed {
    Vector3 position{};
    bool dying{};
};
SA_CORE_API bool GangWarsAttackWaveOvercome(std::span<const GangWarsWavePed> peds, const Vector3& player);

// The weapons of CreateAttackWave (0x444810): the model pair it streams and the weapon pair it
// gives, by war ferocity; the training mission's table. A ped gets the second weapon when
// GetRandomNumberInRange(-0.3, 1.3) <= Difficulty.
struct GangWarsWaveWeapons {
    std::int32_t firstModel{}, firstWeapon{}, secondModel{}, secondWeapon{};
    bool valid{};
};
SA_CORE_API GangWarsWaveWeapons GangWarsAttackWaveWeapons(std::int32_t warFerocity, bool trainingMission);

}
