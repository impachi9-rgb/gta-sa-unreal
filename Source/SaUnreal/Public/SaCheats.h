#pragma once

#include "CoreMinimal.h"

#include "Cheat.h"
#include "Cutscene.h"
#include "GameClock.h"

class ASaBootstrapGameMode;
class APlayerController;
class UWorld;

// CCheat::m_aCheatsActive[Row] of the world's game mode, for the systems that do not hold the
// game mode (vehicles: SmashNBoom in CAutomobile::VehicleDamage, the traffic colours of
// CVehicleModelInfo::ChooseVehicleColour). False without cheats.
SAUNREAL_API bool SaCheatActive(const UWorld* World, int32 Row);

// CCheat in the game (docs/notes/cheats.ru.md): the keyboard's letters go into the ported
// cheat string on the game step, and the cheats act on the systems the game mode has. A cheat
// whose system is not ported still sets its flag and logs one warning naming what is missing.
class SAUNREAL_API FSaCheats : public sa::CheatGame
{
public:
    explicit FSaCheats(ASaBootstrapGameMode& InMode);

    // Every Unreal frame: the letter, digit and space keys pressed since the frame before.
    void PollKeys(APlayerController* Player);
    // CCheat::DoCheats on the game step (CGame::Process, before CClock::Update): the keys
    // polled since the last step and the -SaCheat= code, then the flags the ported code reads.
    void Step();
    // After the scripts' step: the "Cheat activated" message on the interface's subtitle line.
    void ShowMessage();

    bool Active(int32 Row) const { return Core.Active(Row); }
    bool HasPlayerCheated() const { return Core.HasPlayerCheated(); }
    // CClock::Update's three cheat flags.
    sa::ClockControls ClockControls() const;
    std::int32_t Money() const;
    // CPlayerInfo::m_nMoney while there is no scripts' world (the garages charge it).
    std::int32_t& OwnMoneyRef() { return OwnMoney; }
    // CPostEffects::m_bHeatHazeFX (0xC402BA) as the cheats set it (FunhouseCheat).
    bool HeatHaze() const { return bHeatHaze; }
    // CCheat::IsZoneStreamingAllowed (0x407410): a cheat of themed peds is on, so the zone streams
    // no peds and any loaded ped suits the zone.
    bool ThemedPeds() const { return Core.IsZoneStreamingAllowed(); }

    // sa::CheatGame.
    bool CutsceneRunning() override;
    void HelpMessage(bool bDeactivated) override;
    void IncrementStat(std::int32_t Stat, float Value) override;
    void SetStatValue(std::int32_t Stat, float Value) override;
    std::uint8_t MaxHealth() override;
    void ForceWeatherNow(std::int32_t Weather) override;
    void ReleaseWeather() override;
    void SetRainAndWind(float Rain, float Wind) override;
    float TimeScale() override;
    void SetTimeScale(float Scale) override;
    void SetClock(std::uint8_t Hours, std::uint8_t Minutes, std::uint16_t Seconds) override;
    void AddMoney(std::int32_t Amount) override;
    void SetPlayerHealth(float Health) override;
    void SetPlayerArmour(float Armour) override;
    bool PlayerDriving() override;
    std::int32_t WantedLevel() override;
    void CheatWantedLevel(std::int32_t Level) override;
    void RebuildPlayer() override;
    void SetPlayerClothes(const char* Texture, const char* Model, std::int32_t Part) override;
    void ClearAdrenaline() override;
    void GiveAdrenalinePickup() override;
    void GiveWeapon(std::int32_t Player, std::int32_t Type, std::int32_t Ammo) override;
    void SetCurrentWeapon(std::int32_t Type) override;
    void GiveDelayedWeapon(std::int32_t Type, std::int32_t Ammo) override;
    std::int32_t WeaponInSlot(std::int32_t Slot) override;
    void GiveJetpack() override;
    void Suicide() override;
    std::int32_t PlayerVehicleType() override;
    void SetPlayerVehicleHealth(float Health) override;
    void FixPlayerVehicle() override;
    bool ModelLoaded(std::int32_t Model) override;
    void StreamPedsIntoRandomSlots(const std::array<std::int32_t, 8>& Models) override;
    void ReclassifyLoadedCars() override;
    void SetOnlyCreateRandomGangMembers(bool bOn) override;
    void SetHeatHaze(bool bOn) override;
    void Mayhem() override;
    void EverybodyAttacksPlayer() override;
    void BlowUpAllCars() override;
    bool SpawnVehicle(std::int32_t Model) override;

private:
    void Type(char Key);
    void Missing(const TCHAR* System);
    void ApplyFlags();
    bool VehicleModel(std::int32_t Model, FString& Name, FString& Class);

    ASaBootstrapGameMode& Mode;
    sa::Cheats Core;
    TArray<uint8> Keys;            // typed since the last step, in order
    FString Code;                  // -SaCheat=: codes typed one key a step from CodeAt seconds on
    float CodeAt{3.f};
    // Deviation (docs/notes/cheats.ru.md): CMonsterTruck (0x6C7D20..0x6C8D60) is not ported, so
    // an mtruck model (MONSTERMASH, 556) is made as a CAutomobile with its own handling row.
    // -SaNoMonsterTruckAsCar refuses it as before.
    bool bMonsterTruckAsCar{true};
    bool bMonsterTruckLogged{};
    int32 CodeNext{};
    TArray<FString> MissingNow;    // what the cheat running now asked for and the game lacks
    TSet<int32> Warned;            // rows whose warning is in the log
    sa::BriefMessages Messages;    // the help message, on the subtitle line
    bool bMessageShown{};
    std::int32_t OwnMoney{};       // CPlayerInfo::m_nMoney without the scripts' world
    TMap<int32, TPair<FString, FString>> VehicleModels; // VEHICLES.IDE: id -> name, class
    bool bVehicleModelsRead{};
    bool bHeatHaze{};
};
