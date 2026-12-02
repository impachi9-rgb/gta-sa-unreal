// CCheat in the game: docs/notes/cheats.ru.md.

#include "SaCheats.h"
#include "SaScenarioSequence.h"

#include "SaBootstrapGameMode.h"

#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaCheats, Log, All);

namespace
{

// The keyboard's standard keys the cheat string takes here: letters (as capitals, which is
// what the keys of the exe's table are made of), digits and space.
struct FCheatKey
{
    FKey Key;
    uint8 Code;
};

const TArray<FCheatKey>& CheatKeys()
{
    static const TArray<FCheatKey> Keys = [] {
        TArray<FCheatKey> List;
        List.Add({EKeys::SpaceBar, ' '});
        const FKey Digits[]{EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
            EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
        for (int32 Index = 0; Index < 10; ++Index)
        {
            List.Add({Digits[Index], static_cast<uint8>('0' + Index)});
        }
        const FKey Letters[]{EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I,
            EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S,
            EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z};
        for (int32 Index = 0; Index < 26; ++Index)
        {
            List.Add({Letters[Index], static_cast<uint8>('A' + Index)});
        }
        return List; // ascending key codes: CCheat::DoCheats walks the keys in that order
    }();
    return Keys;
}

// A flag-only row whose reader is not in the port: what the flag would change.
const TCHAR* UnreadFlag(int32 Row)
{
    using namespace sa::cheat;
    switch (Row)
    {
    case EveryoneArmed: return TEXT("armed pedestrians (the ambient peds hold no weapons; CTaskComplexKillPedOnFootArmed)");
    case PerfectHandling: return TEXT("perfect handling (CAutomobile::ProcessControl's cheat branches)");
    case GreenLights: return TEXT("traffic lights (CTrafficLights)");
    case AggressiveDrivers: return TEXT("aggressive drivers (CCarCtrl::GenerateOneRandomCar)");
    case CarsOnWater: return TEXT("cars on water (CAutomobile::ProcessBuoyancy)");
    case AllCarsHaveNitro: return TEXT("nitro (CAutomobile::ProcessControl)");
    case CarsFloatAwayWhenHit: return TEXT("floating cars (CPhysical::ApplyCollision)");
    case Riot: return TEXT("the riots' other readers (the acquaintance scanner 0x606BA0, CPopulation::AddToPopulation, "
        "CCarCtrl::GenerateRandomCars, CFireManager::Update, the ambience, the traffic lights' look)");
    case ReducedTraffic: return TEXT("reduced traffic (CCarCtrl::ChooseModel, CPopulation::AddToPopulation)");
    case Driveby: return TEXT("the driver's free drive-by aim (CTaskSimpleGangDriveBy, camera mode 55)");
    case Script90:
    case Script91: return TEXT("the script cheats' readers");
    default: return nullptr;
    }
}

}

bool SaCheatActive(const UWorld* World, int32 Row)
{
    const ASaBootstrapGameMode* Mode = World ? Cast<ASaBootstrapGameMode>(World->GetAuthGameMode()) : nullptr;
    return Mode && Mode->CheatActive(Row);
}

FSaCheats::FSaCheats(ASaBootstrapGameMode& InMode) : Mode(InMode)
{
    // -SaCheat=<code>[,<code>...] types the codes from -SaCheatAt=<seconds> (3 by default) of
    // game time on, one key a step, for checks without a window.
    if (FParse::Value(SaCommandLine(), TEXT("SaCheat="), Code, false))
    {
        Code = Code.ToUpper().Replace(TEXT(","), TEXT(""));
        FParse::Value(SaCommandLine(), TEXT("SaCheatAt="), CodeAt);
        UE_LOG(LogSaCheats, Display, TEXT("Cheats: -SaCheat types %d keys from %.1f s on."), Code.Len(), CodeAt);
    }
    bMonsterTruckAsCar = !FParse::Param(SaCommandLine(), TEXT("SaNoMonsterTruckAsCar"));
}

void FSaCheats::PollKeys(APlayerController* Player)
{
    // The pause menu owns the keyboard while it is open (CGame::Process, and CCheat::DoCheats
    // in it, does not run while CTimer is paused).
    if (!Player || (Mode.Interface && Mode.Interface->MenuActive()))
    {
        return;
    }
    for (const FCheatKey& Entry : CheatKeys())
    {
        if (Player->WasInputKeyJustPressed(Entry.Key))
        {
            Keys.Add(Entry.Code);
        }
    }
}

void FSaCheats::Type(char Key)
{
    MissingNow.Reset();
    const bool bWasCheated = Core.HasPlayerCheated();
    const std::int32_t Row = Core.AddToCheatString(Key, *this);
    if (Row < 0)
    {
        return;
    }
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: %hs (row %d) ran, its flag is %s%s."), sa::CheatName(Row), Row,
        Core.Active(Row) ? TEXT("on") : TEXT("off"), bWasCheated ? TEXT("") : TEXT("; the first cheat of this game"));
    if (const TCHAR* Reader = UnreadFlag(Row))
    {
        MissingNow.AddUnique(Reader);
    }
    if (MissingNow.Num() > 0 && !Warned.Contains(Row))
    {
        Warned.Add(Row);
        UE_LOG(LogSaCheats, Warning, TEXT("Cheats: %hs (row %d) recognised, system not ported: %s."), sa::CheatName(Row),
            Row, *FString::Join(MissingNow, TEXT("; ")));
    }
}

void FSaCheats::Missing(const TCHAR* System)
{
    MissingNow.AddUnique(System);
}

void FSaCheats::Step()
{
    for (uint8 Key : Keys)
    {
        Type(static_cast<char>(Key));
    }
    Keys.Reset();
    if (CodeNext < Code.Len() && Mode.ElapsedMilliseconds >= static_cast<double>(CodeAt) * 1000.0)
    {
        Type(static_cast<char>(Code[CodeNext++]));
    }
    ApplyFlags();
    Messages.Process(Mode.Timer.State().timeInMilliseconds);
}

void FSaCheats::ApplyFlags()
{
    // The flags the ported code reads through fields that live between steps; the rest are read
    // where their inputs are built (ASaBootstrapGameMode::CheatActive).
    using namespace sa::cheat;
    if (Mode.PedJumpContext)
    {
        Mode.PedJumpContext->in.megaJumpCheat = Core.Active(MegaJump);             // CTaskSimpleJump::Launch
        Mode.PedJumpContext->in.infiniteOxygenCheat = Core.Active(InfiniteOxygen); // CPlayerPed::HandlePlayerBreath
    }
    Mode.PedDamage.infiniteHealthCheat = Core.Active(InfiniteHealth); // CPedDamageResponseCalculator::ComputeWillKillPed
    Mode.PedDamage.megaPunchCheat = Core.Active(MegaPunch);
}

void FSaCheats::ShowMessage()
{
    if (!Mode.Interface)
    {
        return;
    }
    const std::vector<std::uint8_t>& Message = Messages.Current();
    if (!Message.empty() && Message[0] != 0)
    {
        Mode.Interface->Cutscene.Message = TArray<uint8>(Message.data(), static_cast<int32>(Message.size()));
        bMessageShown = true;
    }
    else if (bMessageShown)
    {
        // Without the scripts' world nothing else clears the line.
        bMessageShown = false;
        if (!Mode.ScriptWorld)
        {
            Mode.Interface->Cutscene.Message.Reset();
        }
    }
}

sa::ClockControls FSaCheats::ClockControls() const
{
    sa::ClockControls Controls;
    Controls.faster = Core.Active(sa::cheat::FasterClock);
    Controls.alwaysMidnight = Core.Active(sa::cheat::Midnight);
    Controls.orangeSky = Core.Active(sa::cheat::Dusk);
    return Controls;
}

std::int32_t FSaCheats::Money() const
{
    return Mode.ScriptWorld ? Mode.ScriptWorld->Money() : OwnMoney;
}

bool FSaCheats::CutsceneRunning()
{
    return Mode.CutscenePlayer && Mode.CutscenePlayer->IsRunning();
}

void FSaCheats::HelpMessage(bool bDeactivated)
{
    const char* Key=bDeactivated ? "CHEAT8" : "CHEAT1";
    if (Mode.Interface)
    {
        Mode.PrepareHelpBox();
        Mode.Interface->Help.SetHelpMessage(Mode.Interface->GetText(Key),true,false,false,Mode.Interface->HelpBlockers);
    }
    UE_LOG(LogSaCheats,Display,TEXT("Cheats: help message %hs."),Key);
}

void FSaCheats::IncrementStat(std::int32_t Stat, float Value)
{
    Mode.IncrementPlayerStat(Stat,Value);
}

void FSaCheats::SetStatValue(std::int32_t Stat, float Value)
{
    Mode.SetPlayerStat(Stat,Value);
}

std::uint8_t FSaCheats::MaxHealth()
{
    return static_cast<std::uint8_t>(FMath::Clamp(Mode.PlayerStats.GetFatAndMuscleModifier(9),0.f,255.f));
}

void FSaCheats::ForceWeatherNow(std::int32_t Weather)
{
    Mode.GameWeather.ForceWeatherNow(static_cast<std::int16_t>(Weather));
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: ForceWeatherNow(%d)."), Weather);
}

void FSaCheats::ReleaseWeather()
{
    Mode.GameWeather.ReleaseWeather();
}

void FSaCheats::SetRainAndWind(float Rain, float Wind)
{
    Mode.GameWeather.SetRainAndWind(Rain, Wind);
}

float FSaCheats::TimeScale()
{
    return Mode.Timer.State().timeScale;
}

void FSaCheats::SetTimeScale(float Scale)
{
    Mode.Timer.SetTimeScale(Scale);
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: time scale %.3f."), Scale);
}

void FSaCheats::SetClock(std::uint8_t Hours, std::uint8_t Minutes, std::uint16_t Seconds)
{
    sa::ClockState& State = Mode.Clock.State();
    State.hours = Hours;
    State.minutes = Minutes;
    State.seconds = Seconds;
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: clock %02d:%02d."), Hours, Minutes);
}

void FSaCheats::AddMoney(std::int32_t Amount)
{
    if (Mode.ScriptWorld)
    {
        Mode.ScriptWorld->AddMoney(Amount);
    }
    else
    {
        OwnMoney = static_cast<std::int32_t>(static_cast<std::uint32_t>(OwnMoney) + static_cast<std::uint32_t>(Amount));
    }
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: money %d."), Money());
}

void FSaCheats::SetPlayerHealth(float Health)
{
    Mode.PedPhysics.health = Health;
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: health %.1f."), Health);
}

void FSaCheats::SetPlayerArmour(float Armour)
{
    Mode.PedPhysics.armour = Armour;
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: armour %.1f."), Armour);
}

bool FSaCheats::PlayerDriving()
{
    return Mode.PlayerInVehicle;
}

std::int32_t FSaCheats::WantedLevel()
{
    return Mode.PlayerWantedLevel();
}

void FSaCheats::CheatWantedLevel(std::int32_t Level)
{
    Mode.CheatWantedLevel(Level);
}

void FSaCheats::RebuildPlayer()
{
    // CClothes::RebuildPlayer(player, false): the body from the clothes and the fat and muscle
    // stats (21, 23) the cheat has just set.
    if (!Mode.PedBody || Mode.CjContentRoot.IsEmpty())
    {
        Missing(TEXT("the player's clothes-built body (-SaPed with -SaContentRoot)"));
        return;
    }
    Mode.RebuildCjBody();
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: player rebuilt, fat %.1f, muscle %.1f."), Mode.PlayerStats.GetStatValue(21),
        Mode.PlayerStats.GetStatValue(23));
}

void FSaCheats::SetPlayerClothes(const char* Texture, const char* Model, std::int32_t Part)
{
    // CPedClothesDesc::SetTextureAndModel (0x5A8080) on CPlayerPedData::m_pPedClothesDesc.
    sa::PedClothesDesc* Desc = Mode.PlayerClothesDesc();
    if (!Desc)
    {
        Missing(TEXT("the player's clothes description (the shops' world, -SaContentRoot)"));
        return;
    }
    Desc->SetTextureAndModel(Texture, Model, Part);
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: clothes part %d = %hs / %hs."), Part, Texture ? Texture : "(none)",
        Model ? Model : "(none)");
}

void FSaCheats::ClearAdrenaline()
{
    Mode.PickupClearAdrenaline();
}

void FSaCheats::GiveAdrenalinePickup()
{
    if (!Mode.PickupGiveAdrenaline())
    {
        Missing(TEXT("the adrenaline pickup (CPickups without -SaContentRoot)"));
    }
}

void FSaCheats::GiveWeapon(std::int32_t Player, std::int32_t Type, std::int32_t Ammo)
{
    if (Player != 0)
    {
        return;
    }
    if (!Mode.WeaponsLoaded || Type < 0 || Type >= sa::weapon::LastWeapon || Mode.WeaponTable.Get(Type)->slot < 0)
    {
        Missing(TEXT("weapons (weapon.dat not loaded, or a type without a slot)"));
        return;
    }
    const std::int32_t Slot = Mode.PedWeaponSlots.GiveWeapon(Mode.WeaponTable, Type, static_cast<std::uint32_t>(Ammo),
        Mode.PedWeaponOwner(Type), Mode.PlayerInVehicle);
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: weapon %hs (%d) in slot %d, ammo %u."), sa::WeaponInfoTable::WeaponName(Type),
        Type, Slot, Mode.PedWeaponSlots.slots[Slot].totalAmmo);
}

void FSaCheats::SetCurrentWeapon(std::int32_t Type)
{
    if (Mode.WeaponsLoaded)
    {
        Mode.PedWeaponSlots.SetCurrentWeapon(Mode.WeaponTable, Type);
    }
}

void FSaCheats::GiveDelayedWeapon(std::int32_t Type, std::int32_t Ammo)
{
    if (!Mode.PickupGiveDelayedWeapon(Type, Ammo))
    {
        Missing(TEXT("CPed::GiveDelayedWeapon (the pickups' player, weapon.dat)"));
    }
}

std::int32_t FSaCheats::WeaponInSlot(std::int32_t Slot)
{
    return Mode.WeaponsLoaded ? Mode.PedWeaponSlots.slots[Slot].type : 0;
}

void FSaCheats::GiveJetpack()
{
    // 0x439600: CTaskSimpleJetPack(nullptr, 10.0, 0, nullptr) through CEventScriptCommand.
    Mode.StartJetPack(TEXT("cheat"));
}

void FSaCheats::Suicide()
{
    // 0x438FF0: CEventDamage(no source, now, unarmed, torso) with a response of 1000 points
    // computed at once when it affects the player, added to his event group.
    if (!Mode.PedIntelligence || !Mode.PedActor)
    {
        Missing(TEXT("the player ped (-SaPed)"));
        return;
    }
    sa::PedDamageEvent Event;
    Event.startTime = Mode.Timer.State().timeInMilliseconds;
    Event.weapon = sa::weapon_type::Unarmed;
    Event.piece = sa::ped_piece::Torso;
    const float Before = Mode.PedPhysics.health;
    if (sa::DamageAffectsPed(Mode.PedPhysics, Event, Mode.PedDamage))
    {
        sa::ComputeDamageResponse(Mode.PedPhysics, Event, 1000.f, false, true, Mode.PedDamage);
    }
    else
    {
        Event.response.damageCalculated = true;
    }
    Mode.PedIntelligence->AddDamageEvent(Event, Mode.PedDamage);
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: suicide, health %.1f -> %.1f."), Before, Mode.PedPhysics.health);
}

std::int32_t FSaCheats::PlayerVehicleType()
{
    if (!Mode.PlayerInVehicle || !Mode.Vehicle)
    {
        return -1;
    }
    // CVehicle::m_nVehicleType (+0x590): CBmx keeps CBike's 9 and sets only the subtype 10
    // (0x6BF85E); helicopters and planes are CAutomobile (0).
    switch (Mode.Vehicle->Physics().kind)
    {
    case sa::VehicleKind::Bike:
    case sa::VehicleKind::Bmx: return 9;
    case sa::VehicleKind::Boat: return 5;
    default: return 0;
    }
}

void FSaCheats::SetPlayerVehicleHealth(float Health)
{
    Mode.Vehicle->Physics().health = Health;
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: vehicle health %.1f."), Health);
}

void FSaCheats::FixPlayerVehicle()
{
    if (!Mode.Vehicle->CheatFix())
    {
        Missing(TEXT("repair of a helicopter or plane (CHeli::Fix, CPlane::Fix)"));
    }
}

void FSaCheats::StreamPedsIntoRandomSlots(const std::array<std::int32_t, 8>& Models)
{
    if (!Mode.Streamed)
    {
        Missing(TEXT("themed pedestrians (the streamed world: -SaContentRoot)"));
        return;
    }
    auto& Streamed = *Mode.Streamed;
    for (const std::int32_t Request : Streamed.PedSlots.StreamPedsIntoRandomSlots(Models))
    {
        // CStreaming::RequestModel(model, 8): the population's ped meshes load as the zone's do.
        const FSoftObjectPath* Path = Streamed.PedMeshPaths.Find(Request);
        if (Path && !Streamed.PedMeshes.Contains(Request) && !Streamed.PedMeshReads.Contains(Request))
        {
            Streamed.PedMeshReads.Add(Request, Streamed.PedLoader.RequestAsyncLoad(*Path, FStreamableDelegate()));
        }
        else if (!Path)
        {
            UE_LOG(LogSaCheats, Warning, TEXT("Cheats: ped model %d has no mesh"), Request);
        }
    }
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: ped slots %d %d %d %d %d %d %d %d"), Streamed.PedSlots.pedsLoaded[0],
        Streamed.PedSlots.pedsLoaded[1], Streamed.PedSlots.pedsLoaded[2], Streamed.PedSlots.pedsLoaded[3],
        Streamed.PedSlots.pedsLoaded[4], Streamed.PedSlots.pedsLoaded[5], Streamed.PedSlots.pedsLoaded[6],
        Streamed.PedSlots.pedsLoaded[7]);
}

void FSaCheats::ReclassifyLoadedCars()
{
    // The traffic applies the theme group itself each step (sa::CheatCarGroup in
    // SaBootstrapTraffic.cpp): the loaded cars of other groups are no longer picked.
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: loaded cars reclassified for the theme (traffic picks its group)."));
}

void FSaCheats::SetOnlyCreateRandomGangMembers(bool)
{
    Missing(TEXT("gang-only population (CPopulation::m_bOnlyCreateRandomGangMembers)"));
}

void FSaCheats::SetHeatHaze(bool bOn)
{
    // CPostEffects::m_bHeatHazeFX: StepWeatherFx gives it to HeatHazeFX as the scripts' haze.
    bHeatHaze = bOn;
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: heat haze %s."), bOn ? TEXT("on") : TEXT("off"));
}

void FSaCheats::Mayhem()
{
    Mode.CheatMayhem();
    Missing(TEXT("peds fighting peds (the combat host fights only the player) and the civilians' weapons "
        "(CPopulation::AddPed)"));
}

void FSaCheats::EverybodyAttacksPlayer()
{
    Mode.CheatPedsAttackPlayer();
}

void FSaCheats::BlowUpAllCars()
{
    // 0x439D80: every vehicle of the pool, last slot first, BlowUpCar(nullptr, false). The
    // port's vehicles are actors without pool slots: they go in the world's actor order.
    int32 Count = 0;
    for (TActorIterator<ASaVehicle> It(Mode.GetWorld()); It; ++It)
    {
        It->BlowUp(-1, false);
        ++Count;
    }
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: BlowUpCar on %d vehicles."), Count);
}

bool FSaCheats::ModelLoaded(std::int32_t Model)
{
    if (Model == 584)
    {
        Missing(TEXT("trailers (CTrailer and its tow link)"));
    }
    return false;
}

bool FSaCheats::VehicleModel(std::int32_t Model, FString& Name, FString& Class)
{
    if (!bVehicleModelsRead)
    {
        bVehicleModelsRead = true;
        FString ContentRoot, Ide;
        if (FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot) &&
            FFileHelper::LoadFileToString(Ide, *FPaths::Combine(ContentRoot, TEXT("maps/VEHICLES.IDE"))))
        {
            TArray<FString> Lines;
            Ide.ParseIntoArrayLines(Lines);
            for (const FString& Line : Lines)
            {
                // id, model, txd, class, handling, ...
                TArray<FString> Fields;
                Line.ParseIntoArray(Fields, TEXT(","));
                if (Fields.Num() >= 4 && Fields[0].TrimStartAndEnd().IsNumeric())
                {
                    VehicleModels.Add(FCString::Atoi(*Fields[0]),
                        TPair<FString, FString>(Fields[1].TrimStartAndEnd(), Fields[3].TrimStartAndEnd().ToLower()));
                }
            }
        }
    }
    const TPair<FString, FString>* Found = VehicleModels.Find(Model);
    if (!Found)
    {
        return false;
    }
    Name = Found->Key;
    Class = Found->Value;
    return true;
}

bool FSaCheats::SpawnVehicle(std::int32_t Model)
{
    // CCheat::VehicleCheat (0x43A0B0): nothing indoors or with more than 50 vehicles; else the
    // model's class is made at the player's position + forward * (bound radius + 2), heading
    // + pi/2, abandoned and unlocked, the space cleared and the vehicle put on the road.
    if (!Mode.PedActor)
    {
        Missing(TEXT("the player ped (-SaPed)"));
        return false;
    }
    if (Mode.CurrArea != 0)
    {
        return false;
    }
    int32 Vehicles = Mode.ScriptCars.Num() + (Mode.Vehicle ? 1 : 0);
    if (Mode.Streamed)
    {
        Vehicles += Mode.Streamed->TrafficCars.Num();
    }
    if (Vehicles > 50)
    {
        UE_LOG(LogSaCheats, Display, TEXT("Cheats: vehicle %d not made: %d vehicles exist."), Model, Vehicles);
        return false;
    }
    FString Name, Class;
    if (!VehicleModel(Model, Name, Class))
    {
        Missing(TEXT("vehicle models (VEHICLES.IDE of -SaContentRoot)"));
        return false;
    }
    const bool bMonsterTruck = Class == TEXT("mtruck");
    if (bMonsterTruck && bMonsterTruckAsCar && !bMonsterTruckLogged)
    {
        bMonsterTruckLogged = true;
        UE_LOG(LogSaCheats, Warning,
            TEXT("Cheats: CMonsterTruck is not ported (ProcessSuspension, SetupSuspensionLines, ProcessEntityCollision): "
                 "%s is made as a CAutomobile (deviation; -SaNoMonsterTruckAsCar refuses it)."), *Name);
    }
    // 0x43A162: the model's vehicle type picks the class; helicopters, planes and quads
    // (CQuadBike, 0x6CE370) are made and put on the road as automobiles are. CTrailer (0x6D03A0) is
    // not ported.
    const bool bPorted = Class == TEXT("car") || Class == TEXT("heli") || Class == TEXT("plane") ||
        Class == TEXT("quad") || (bMonsterTruck && bMonsterTruckAsCar);
    if (!bPorted)
    {
        Missing(*FString::Printf(TEXT("vehicle class '%s' of %s"), *Class, *Name));
        return false;
    }
    const sa::Matrix& Ped = Mode.PedPhysics.matrix;
    ASaVehicle* Car = Mode.ScriptSpawnCar(Name, Ped.position, false);
    if (!Car)
    {
        Missing(*FString::Printf(TEXT("the model of %s (vehicles/%s.glb)"), *Name, *Name));
        return false;
    }
    const float Position[3]{Ped.position.x, Ped.position.y, Ped.position.z};
    const float Forward[3]{Ped.forward.x, Ped.forward.y, Ped.forward.z};
    const sa::CheatVehiclePlacement Place = sa::PlaceCheatVehicle(Position, Forward, Mode.PedPhysics.currentRotation,
        Car->Physics().collision.sphereRadius);
    // CAutomobile::PlaceOnRoadProperly is not ported: the ground under the point, with the
    // centre above it by the collision box's depth (as the scripts' cars are parked).
    bool bFound = false;
    const float Ground = Mode.Collision.FindGroundZFor3DCoord({Place.x, Place.y, Place.z + 2.f}, &bFound);
    const float Z = bFound ? Ground - Car->Physics().collision.boxMin.z : Place.z;
    // ScriptPlaceCar takes the model's base.
    const sa::Vector3 Base{Place.x, Place.y, Z + Car->Physics().collision.boxMin.z};
    Mode.ScriptPlaceCar(*Car, &Base, Place.heading);
    UE_LOG(LogSaCheats, Display, TEXT("Cheats: vehicle %s (%d) at %.2f %.2f %.2f, heading %.3f, bound radius %.2f."), *Name,
        Model, Place.x, Place.y, Z, Place.heading, Car->Physics().collision.sphereRadius);
    return true;
}
