#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaUserFiles.h"

#include "SaInterface.h"
#include "SaPlayerDeath.h"
#include "SaScriptWorld.h"
#include "SaWorldStreamer.h"
#include "SaveGame.h"

#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

// Saved games in the game (docs/notes/savegame.ru.md): C_PcSave::SaveSlot's order
// (DoGameSpecificStuffBeforeSave 0x618F50, GenericSave 0x5D13E0) and GenericLoad (0x5D17B0) over
// the systems the game mode has. The blocks of systems it lacks stay as the loaded file had
// them, or as the stand-ins of a new game.
DEFINE_LOG_CATEGORY_STATIC(LogSaSave, Log, All);

void ASaBootstrapGameMode::StartSaveGame()
{
    // -SaSaveAt=<seconds> -SaSaveFile=<path>: one save at that time of the run.
    // -SaLoadFile=<path>: the game starts from that file (before the first step).
    const TCHAR* CommandLine = SaCommandLine();
    SavedGame = MakeUnique<sa::save::SaveGame>();
    FParse::Value(CommandLine, TEXT("SaSaveAt="), SaveAtSeconds);
    FParse::Value(CommandLine, TEXT("SaSaveFile="), SaveFilePath, false);
    bLoadPending = FParse::Value(CommandLine, TEXT("SaLoadFile="), LoadFilePath, false);
    bSaveDone = false;
    StepsSinceLoad = -1;
}

void ASaBootstrapGameMode::LogSaveState(const TCHAR* What) const
{
    LogPlayerStats(What);
    const sa::Vector3& At = PedPhysics.matrix.position;
    const sa::Weapon& Weapon = PedWeaponSlots.Active();
    int32 Threads = 0;
    if (const sa::scm::ScriptVm* Vm = ScriptHost.GetVm())
    {
        for (int Index = Vm->activeScripts; Index >= 0; Index = Vm->scripts[Index].next)
        {
            ++Threads;
        }
    }
    UE_LOG(LogSaSave, Display,
        TEXT("SaveGame: %s: money %d, clock %02u:%02u day %u/%u weekday %u, timer %u ms, weather %d>%d, ")
        TEXT("player %.3f %.3f %.3f, health %.1f, armour %.1f, slot %d weapon %d ammo %u, %d script threads."),
        What, ScriptWorld ? ScriptWorld->Money() : (PickupState ? PickupState->Money : 0),
        static_cast<unsigned>(Clock.State().hours), static_cast<unsigned>(Clock.State().minutes),
        static_cast<unsigned>(Clock.State().day), static_cast<unsigned>(Clock.State().month),
        static_cast<unsigned>(Clock.State().weekday), Timer.State().timeInMilliseconds,
        static_cast<int>(GameWeather.State().oldWeatherType), static_cast<int>(GameWeather.State().newWeatherType),
        At.x, At.y, At.z, PedPhysics.health, PedPhysics.armour, static_cast<int>(PedWeaponSlots.activeSlot), Weapon.type,
        Weapon.totalAmmo, Threads);
}

bool ASaBootstrapGameMode::SaveGameTo(const FString& Path)
{
    using namespace sa::save;
    // DoGameSpecificStuffBeforeSave: the pickups' objects go, health becomes the smaller of the
    // maximum and 200, six hours pass, the wanted level clears. Not done here, with no system
    // to do it on: CRopes::Shutdown, CGangWars::EndGangWar, the safehouse-visits stat (0x88),
    // the days-passed stat (0x86) is accounted for below.
    if (PickupState)
    {
        PickupState->Pool.RemovePickupObjects();
        PickupState->WantedLevel = 0;
    }
    PedPhysics.health = static_cast<float>(FMath::Min(static_cast<uint8>(FMath::Clamp(PedPhysics.maxHealth,0.f,255.f)),uint8(200)));
    PedPlayer.State().timeCanRun=PlayerStats.GetFatAndMuscleModifier(7);
    PlayerStats.player.hunger=0;
    IncrementPlayerStat(136,1.f);
    sa::Pickups NoPickups;
    const auto Passed=PassTime(Clock, PickupState ? PickupState->Pool : NoPickups, 360, Timer.State().timeInMilliseconds);
    DaysPassed+=Passed; IncrementPlayerStat(134,static_cast<float>(Passed));
    if (PlayerInVehicle)
    {
        UE_LOG(LogSaSave, Warning,
            TEXT("SaveGame: the player is in a vehicle; the executable saves no ped then, the ped is written here."));
    }

    SaveGame& Game = *SavedGame;
    // Block 0. What the game mode has no global for keeps the block's value (a new game's, or
    // the loaded file's).
    SimpleVariables Variables = Game.GetSimpleVariables();
    Variables.versionId = CurrentVersionNumber();
    // CStats carries the last mission's GXT key, empty in a new game.
    std::string Name = "In the beginning";
    if (Interface)
    {
        if (const sa::ui::GxtChar* Text = Interface->GetText(PlayerStats.lastMission[0] ? std::string(PlayerStats.lastMission.data(),strnlen(PlayerStats.lastMission.data(),8)).c_str():"ITBEG"); Text && *Text)
        {
            Name.clear();
            for (; *Text; ++Text)
            {
                Name.push_back(static_cast<char>(*Text));
            }
        }
    }
    Variables.SetSaveName(Name);
    Variables.cameraPosition = GtaCamera(nullptr);
    const sa::ClockState& Time = Clock.State();
    Variables.millisecondsPerGameMinute = Time.millisecondsPerMinute;
    Variables.lastClockTick = Time.lastTick;
    Variables.gameMonth = Time.month;
    Variables.gameMonthDay = Time.day;
    Variables.gameHours = Time.hours;
    Variables.gameMinutes = Time.minutes;
    Variables.gameDayOfWeek = Time.weekday;
    Variables.storedGameMonth = Clock.Stored().month;
    Variables.storedGameMonthDay = Clock.Stored().day;
    Variables.storedGameHours = Clock.Stored().hours;
    Variables.storedGameMinutes = Clock.Stored().minutes;
    Variables.clockHasBeenStored = Clock.HasStoredClock();
    Variables.timeInMilliseconds = Timer.State().timeInMilliseconds;
    Variables.timeScale = Timer.State().timeScale;
    Variables.timeStep = Timer.State().timeStep;
    Variables.timeStepNonClipped = Timer.State().timeStepNonClipped;
    // The frames of the 30 FPS count with sim-rate (docs/notes/sim-rate.ru.md).
    Variables.frameCounter = StepFrameCounter();
    const sa::WeatherState& Weather = GameWeather.State();
    Variables.oldWeatherType = Weather.oldWeatherType;
    Variables.newWeatherType = Weather.newWeatherType;
    Variables.forcedWeatherType = Weather.forcedWeatherType;
    Variables.weatherInterpolation = Weather.interpolationValue;
    Variables.weatherTypeInList = Weather.weatherTypeInList;
    Variables.rain = Weather.rain;
    // TheCamera.m_nCarZoom and m_nPedZoom (CSimpleVariablesSaveStructure::Construct).
    Variables.cameraCarZoom = static_cast<std::uint32_t>(PedCamera.State().carZoom);
    Variables.cameraPedZoom = PedCamera.State().pedZoom;
    const FDateTime Now = FDateTime::Now();
    Variables.systemTime = {static_cast<std::uint16_t>(Now.GetYear()), static_cast<std::uint16_t>(Now.GetMonth()),
        static_cast<std::uint16_t>((static_cast<int32>(Now.GetDayOfWeek()) + 1) % 7), static_cast<std::uint16_t>(Now.GetDay()),
        static_cast<std::uint16_t>(Now.GetHour()), static_cast<std::uint16_t>(Now.GetMinute()),
        static_cast<std::uint16_t>(Now.GetSecond()), static_cast<std::uint16_t>(Now.GetMillisecond())};
    Game.SetSimpleVariables(Variables);

    // Block 1.
    if (const sa::scm::ScriptVm* Vm = ScriptHost.GetVm())
    {
        Game.SaveScripts(*Vm);
    }

    // Block 2: the player ped. The objects of the block stay as they are.
    PlayerPedSave Ped;
    Game.GetPlayerPed(Ped);
    Ped.poolRef = FSaScriptWorld::kPlayerPed;
    Ped.modelIndex = 0;
    Ped.pedType = 0;
    Ped.position = PedPhysics.matrix.position;
    Ped.health = PedPhysics.health;
    Ped.armour = PedPhysics.armour;
    for (int32 Slot = 0; Slot < sa::PedWeapons::kSlotCount; ++Slot)
    {
        const sa::Weapon& Weapon = PedWeaponSlots.slots[Slot];
        // The effect pointer of a saved weapon is not written (the executable writes its own).
        Ped.weapons[Slot] = {Weapon.type, static_cast<std::uint32_t>(Weapon.state), Weapon.ammoInClip, Weapon.totalAmmo,
            Weapon.timeForNextShot, static_cast<std::uint8_t>(Weapon.firstPerson),
            static_cast<std::uint8_t>(Weapon.dontPlaceInHand), 0};
    }
    Ped.activeWeaponSlot = PedWeaponSlots.activeSlot;
    Ped.chosenWeapon = PedWeaponSlots.chosenWeapon;
    Ped.chaosLevel = 0;
    Ped.wantedLevel = 0;
    // CPlayerPedData::m_pPedClothesDesc: what the shops and wardrobes changed, else the new game's.
    if (const sa::PedClothesDesc* Clothes = PlayerClothesDesc())
    {
        Ped.clothes = *Clothes;
    }
    else
    {
        sa::SetNewGameClothes(Ped.clothes);
    }
    Game.SetPlayerPed(Ped);

    // Block 6.
    if (PickupState)
    {
        Game.SavePickups(PickupState->Pool);
    }

    // Block 8: CRestart::Save (the scripts' hospitals and police stations, the override).
    Game.SaveRestart(PlayerDeath().Restart);
    // Block 10: CTheZones::Save. The executable has one CTheZones; the port's population zones
    // carry the scripts' gang, dealer and population settings and the visited areas, the map
    // page's copy is used only when the world is not streamed.
    if (Streamed && Streamed->bPopulationZonesLoaded)
    {
        Game.SaveZones(Streamed->PopZones);
    }
    else if (sa::TheZones* MapZones = Interface ? Interface->MapZones() : nullptr)
    {
        Game.SaveZones(*MapZones);
    }

    // Block 3 (CGarages) stays as loaded: the host has no garages yet (docs/notes/savegame.ru.md).
    // Block 4: CGameLogic::Save (penalties, game state, time of the last event).
    Game.SaveGameLogic(PlayerDeath().Logic);
    // Block 19: CPedType::Save, the acquaintances the scripts changed.
    Game.SavePedTypes(PedTypeTable);
    // Block 21: CIplStore::Save, the IPLs a script requested and keeps.
    if (Streamer && Streamer->Streaming().IplSlots().size() > 1)
    {
        Game.blocks[sa::save::kIpls] = Streamer->Streaming().SaveIplBlock();
    }
    // Block 5: CPathFind::Save, the scripts' road switches.
    if (Streamed)
    {
        Game.blocks[sa::save::kPaths] = Streamed->Paths.SaveSwitches();
    }
    // Block 23: CGangWars::Save; the zone indices are the population zones'.
    if (Streamed && Streamed->bPopulationZonesLoaded)
    {
        Game.SaveGangWars(Streamed->GangWars, Streamed->PopZones);
    }
    // Block 26: CAERadioTrackManager::Save, the stations' histories.
    if (Audio)
    {
        Game.SaveRadioTracks(Audio->Core().Radio());
    }

    // Block 15.
    PlayerInfoSave Info = Game.GetPlayerInfo();
    Info.money = ScriptWorld ? ScriptWorld->Money() : (PickupState ? PickupState->Money : 0);
    Info.displayMoney = Info.money;
    Info.numHoursDidntEat = PlayerStats.player.hunger;
    Info.maxHealth = static_cast<std::uint8_t>(FMath::Clamp(PedPhysics.maxHealth, 0.f, 255.f));
    Info.canDoDriveBy = bPlayerCanDoDriveBy ? 1 : 0;
    Game.SetPlayerInfo(Info);

    // Block 16: CStats::Save, after the player info as in GenericSave.
    if (Audio) PlayerStats.favoriteRadio=Audio->Core().Radio().ListenTimes();
    Game.SaveStats(PlayerStats);
    // Block 22: CShopping::Save.
    if (sa::scm::ScriptShops* ShopsWorld = ScriptShops())
    {
        Game.SaveShopping(ShopsWorld->shopping);
    }
    // Block 20: CTagManager::Save, the alpha of every tag building of the map.
    Game.SaveTags(Tags());
    // Block 25: CEntryExitManager::Save, once CEntryExitManager::Init and the IPL lines ran.
    if (Streamed && bStreamSceneLoaded && !bEntryExitsLoadPending)
    {
        Game.SaveEntryExits(Streamed->EntryExits);
    }
    const std::vector<std::uint8_t> File = Game.Write();
    const bool bValid = CheckDataNotCorrupt(File);
    if (!SaUserFiles::MayWrite(Path, TEXT("SaveGame")) ||
        !FFileHelper::SaveArrayToFile(TArrayView<const uint8>(File.data(), static_cast<int32>(File.size())), *Path))
    {
        UE_LOG(LogSaSave, Error, TEXT("SaveGame: %s could not be written."), *Path);
        return false;
    }
    UE_LOG(LogSaSave, Display, TEXT("SaveGame: wrote %s (%d bytes, checksum %s, name \"%hs\")."), *Path,
        static_cast<int32>(File.size()), bValid ? TEXT("valid") : TEXT("NOT valid"), Variables.SaveName().c_str());
    LogSaveState(TEXT("saved"));
    return true;
}

bool ASaBootstrapGameMode::LoadGameFrom(const FString& Path)
{
    using namespace sa::save;
    TArray<uint8> File;
    if (!FFileHelper::LoadFileToArray(File, *Path))
    {
        UE_LOG(LogSaSave, Error, TEXT("SaveGame: %s could not be read."), *Path);
        return false;
    }
    const std::span<const std::uint8_t> Bytes(File.GetData(), static_cast<std::size_t>(File.Num()));
    // CheckSlotDataValid before the load, as the menu does.
    if (!CheckDataNotCorrupt(Bytes))
    {
        UE_LOG(LogSaSave, Error, TEXT("SaveGame: %s fails the checksum (the slot is corrupted)."), *Path);
        return false;
    }
    auto Loaded = MakeUnique<SaveGame>();
    std::string Error;
    if (!Loaded->Parse(Bytes, &Error))
    {
        UE_LOG(LogSaSave, Error, TEXT("SaveGame: %s: %hs."), *Path, Error.c_str());
        return false;
    }
    SavedGame = MoveTemp(Loaded);
    const SaveGame& Game = *SavedGame;

    // Block 0: CSimpleVariablesSaveStructure::Extract.
    SimpleVariables Variables = Game.GetSimpleVariables();
    Variables.ApplyExtractRules();
    sa::ClockState& Time = Clock.State();
    Time.millisecondsPerMinute = Variables.millisecondsPerGameMinute;
    Time.lastTick = Variables.lastClockTick;
    Time.month = Variables.gameMonth;
    Time.day = Variables.gameMonthDay;
    Time.hours = Variables.gameHours;
    Time.minutes = Variables.gameMinutes;
    Time.weekday = Variables.gameDayOfWeek;
    sa::StoredClock Stored = Clock.Stored();
    Stored.month = Variables.storedGameMonth;
    Stored.day = Variables.storedGameMonthDay;
    Stored.hours = Variables.storedGameHours;
    Stored.minutes = Variables.storedGameMinutes;
    Clock.SetStored(Stored, Variables.clockHasBeenStored != 0);
    sa::TimerState& GameTime = Timer.MutableState();
    GameTime.timeInMilliseconds = Variables.timeInMilliseconds;
    // Not in Extract: the previous-frame times follow, so that the first step after the load
    // does not see the jump as a frame of that length (the executable loads before its timer
    // has run a frame of the new game).
    GameTime.previousTimeInMilliseconds = GameTime.pPreviousTimeInMilliseconds = GameTime.ppPreviousTimeInMilliseconds =
        GameTime.pppPreviousTimeInMilliseconds = Variables.timeInMilliseconds;
    GameTime.timeScale = Variables.timeScale;
    GameTime.timeStep = Variables.timeStep;
    GameTime.timeStepNonClipped = Variables.timeStepNonClipped;
    GameTime.frameCounter = Variables.frameCounter;
    Rate.frameCounter = Variables.frameCounter;
    sa::WeatherState& Weather = GameWeather.MutableState();
    Weather.oldWeatherType = Variables.oldWeatherType;
    Weather.newWeatherType = Variables.newWeatherType;
    Weather.forcedWeatherType = Variables.forcedWeatherType;
    Weather.interpolationValue = Variables.weatherInterpolation;
    Weather.weatherTypeInList = Variables.weatherTypeInList;
    Weather.rain = Variables.rain;
    // CGame::ReInitGameObjectVariables (0x53BCF8) runs CCamera::Init before the blocks are read,
    // so the first camera step after the load turns behind the loaded player (bug 229).
    CameraReinitialiseForLoad();
    // CGame::ReInitGameObjectVariables (0x53BDFA): CHeli::InitHelis.
    sa::heli::InitHelis(HeliLights);
    bHeliLightsInitialised = true;
    // CMenuManager::DoSettingsBeforeStartingAGame (0x573393): CHud::SetZoneName(nullptr, true),
    // so the loaded place's name is shown again (bug 232).
    if (Interface)
    {
        Interface->ResetZoneName();
    }
    // CSimpleVariablesSaveStructure::Extract: TheCamera's zooms.
    PedCamera.State().carZoom = static_cast<std::int32_t>(Variables.cameraCarZoom);
    PedCamera.State().pedZoom = Variables.cameraPedZoom;

    // Block 1: CTheScripts::Load.
    bool bScripts = false;
    if (sa::scm::ScriptVm* Vm = ScriptHost.GetVm())
    {
        bScripts = Game.LoadScripts(*Vm, &Error);
        if (!bScripts)
        {
            UE_LOG(LogSaSave, Error, TEXT("SaveGame: scripts: %hs."), Error.c_str());
        }
    }

    // Block 2: CPools::LoadPedPool makes the player ped; CPedSaveStructure::Extract and
    // CPlayerPed::Load fill it.
    PlayerPedSave Ped;
    if (Game.GetPlayerPed(Ped))
    {
        // The saved CPedClothesDesc for the shops and wardrobes, and CJ's body from it
        // (CGenericGameStorage::DoGameSpecificStuffAfterSucessLoad, 0x618F17: CClothes::RebuildPlayer).
        if (sa::PedClothesDesc* Clothes = PlayerClothesDesc())
        {
            *Clothes = Ped.clothes;
            RebuildCjBody();
        }
        PedPhysics.matrix.position = Ped.position;
        PedPhysics.moveSpeed = {};
        PedPhysics.turnSpeed = {};
        PedPosePrevious.bValid = false;
        PedPoseCurrent.bValid = false;
        CameraPrevious.bValid = false;
        CameraCurrent.bValid = false;
        PedPhysics.health = Ped.health;
        PedPhysics.armour = Ped.armour;
        if (WeaponsLoaded)
        {
            PedWeaponSlots = sa::PedWeapons();
            PedWeaponSlots.hasPlayerData = true;
            for (int32 Slot = 0; Slot < sa::PedWeapons::kSlotCount; ++Slot)
            {
                const SavedWeapon& Saved = Ped.weapons[Slot];
                if (Saved.type == 0)
                {
                    continue;
                }
                if (Saved.type < 0 || Saved.type >= sa::weapon::LastWeapon || WeaponTable.Get(Saved.type)->slot < 0)
                {
                    UE_LOG(LogSaSave, Warning, TEXT("SaveGame: saved weapon type %d has no slot."), Saved.type);
                    continue;
                }
                // GiveWeapon(type, total ammo), then the saved clip into the slot of the file.
                PedWeaponSlots.GiveWeapon(WeaponTable, Saved.type, Saved.totalAmmo, PedWeaponOwner(Saved.type), false);
                PedWeaponSlots.slots[Slot].ammoInClip = Saved.ammoInClip;
            }
            if (Ped.activeWeaponSlot >= 0 && Ped.activeWeaponSlot < sa::PedWeapons::kSlotCount)
            {
                PedWeaponSlots.SetCurrentWeaponSlot(WeaponTable, Ped.activeWeaponSlot);
            }
            PedWeaponSlots.chosenWeapon = Ped.chosenWeapon;
        }
        if (ScriptWorld)
        {
            ScriptWorld->PlayerLoaded();
        }
    }
    else
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the file has no player ped; the player stays where the game put it."));
    }

    // Block 2, objects: CPools::LoadObjectPool (0x5D4A40) creates each mission object at its saved
    // reference. The host has no script objects yet; the records are parsed and reported once.
    {
        const std::vector<sa::save::ObjectSave> Objects = Game.GetObjects();
        for (const sa::save::ObjectSave& Object : Objects)
        {
            UE_LOG(LogSaSave, Log, TEXT("SaveGame: mission object ref 0x%X model %d at %.3f %.3f %.3f"),
                   Object.reference, Object.model, Object.matrix.position.x, Object.matrix.position.y,
                   Object.matrix.position.z);
        }
        if (!Objects.empty())
        {
            UE_LOG(LogSaSave, Warning,
                   TEXT("SaveGame: %d mission objects of the pools block are not created (no script objects in the host)."),
                   static_cast<int32>(Objects.size()));
        }
    }

    // Block 6: CPickups::Load.
    if (PickupState)
    {
        Game.LoadPickups(PickupState->Pool);
    }

    // Block 8: CRestart::Load.
    if (!Game.LoadRestart(PlayerDeath().Restart))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the restart block could not be read; the restart points are cleared."));
    }
    // Block 10: CTheZones::Load, into both copies of the zones.
    if (Streamed && Streamed->bPopulationZonesLoaded && !Game.LoadZones(Streamed->PopZones))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the zones block could not be read."));
    }
    if (sa::TheZones* MapZones = Interface ? Interface->MapZones() : nullptr)
    {
        Game.LoadZones(*MapZones);
    }

    // Block 4: CGameLogic::Load.
    if (!Game.LoadGameLogic(PlayerDeath().Logic))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the game logic block could not be read."));
    }
    // Block 19: CPedType::Load.
    if (!Game.LoadPedTypes(PedTypeTable))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the ped types block could not be read."));
    }
    // Block 21: CIplStore::Load requests or removes the IPLs the scripts kept; it needs the IPL
    // slots of the streamed world.
    if (!Streamer || Streamer->Streaming().IplSlots().size() <= 1)
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: no IPL slots yet; the IPLs block is not applied."));
    }
    else if (!Streamer->Streaming().LoadIplBlock(Game.blocks[sa::save::kIpls]))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the IPLs block could not be read."));
    }
    // Block 5: CPathFind::Load replaces the road switches; an area takes them when it loads.
    if (Streamed)
    {
        const std::vector<std::uint8_t>& Paths = Game.blocks[sa::save::kPaths];
        if (Streamed->Paths.LoadSwitches(Paths.data(), Paths.size()) != Paths.size())
        {
            UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the paths block could not be read."));
        }
    }
    // Block 23: CGangWars::Load.
    if (Streamed && !Game.LoadGangWars(Streamed->GangWars))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the gang wars block could not be read."));
    }
    // Block 26: CAERadioTrackManager::Load.
    if (Audio && !Game.LoadRadioTracks(Audio->Core().Radio()))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the radio tracks block could not be read."));
    }

    // Block 15: CPlayerInfo::Load.
    const PlayerInfoSave Info = Game.GetPlayerInfo();
    bPlayerCanDoDriveBy = Info.canDoDriveBy != 0;
    if (ScriptWorld)
    {
        ScriptWorld->PlayerMoney() = Info.money;
    }
    if (PickupState)
    {
        PickupState->Money = Info.money;
    }

    // Block 16: CStats::Load. Counters deliberately remain outside this block.
    if (!Game.LoadStats(PlayerStats)) return false;
    // Block 22: CShopping::Load (bought items and price modifiers).
    if (sa::scm::ScriptShops* ShopsWorld = ScriptShops())
    {
        if (!Game.LoadShopping(ShopsWorld->shopping))
        {
            UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the shopping block could not be read."));
        }
    }
    // Block 20: CTagManager::Load reads the alphas of the map's tags; UpdateNumTagged follows in
    // DoGameSpecificStuffAfterSucessLoad (0x618E90).
    if (!Game.LoadTags(Tags()))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the tags block is shorter than the map's %d tags."),
            static_cast<int32>(Tags().tags.size()));
    }
    Tags().UpdateNumTagged();
    // Block 25: CEntryExitManager::Load, now or once the world's entry-exits exist.
    bEntryExitsLoadPending = true;
    ApplyLoadedEntryExits();
    PlayerStats.player.hunger=Info.numHoursDidntEat;
    if (Audio) Audio->Core().Radio().RestoreListenTimes(PlayerStats.favoriteRadio);
    ApplyPlayerStats();

    UE_LOG(LogSaSave, Display, TEXT("SaveGame: loaded %s (name \"%hs\", scripts %s)."), *Path, Variables.SaveName().c_str(),
        bScripts ? TEXT("loaded") : TEXT("not loaded"));
    LogSaveState(TEXT("loaded"));
    StepsSinceLoad = 0;
    return true;
}

void ASaBootstrapGameMode::ApplyLoadedEntryExits()
{
    if (!bEntryExitsLoadPending || !SavedGame || !Streamed || !bStreamSceneLoaded)
    {
        return;
    }
    bEntryExitsLoadPending = false;
    if (!SavedGame->LoadEntryExits(Streamed->EntryExits))
    {
        UE_LOG(LogSaSave, Warning, TEXT("SaveGame: the entry-exits block could not be read."));
        return;
    }
    UE_LOG(LogSaSave, Display, TEXT("SaveGame: entry-exits loaded (stack depth %d)."), Streamed->EntryExits.StackPosition());
}

void ASaBootstrapGameMode::StepSaveGame(bool bBeforeStep)
{
    if (bBeforeStep)
    {
        if (bLoadPending)
        {
            bLoadPending = false;
            LoadGameFrom(LoadFilePath);
        }
        return;
    }
    // A line one second of game steps after the load: what the game made of the loaded state.
    if (StepsSinceLoad >= 0 && ++StepsSinceLoad == SimHz)
    {
        LogSaveState(TEXT("one second after the load"));
        StepsSinceLoad = -1;
    }
    if (!bSaveDone && SaveAtSeconds >= 0.f && !SaveFilePath.IsEmpty() &&
        ElapsedMilliseconds >= static_cast<double>(SaveAtSeconds) * 1000.0)
    {
        bSaveDone = true;
        LogSaveState(TEXT("before the save"));
        SaveGameTo(SaveFilePath);
    }
}
