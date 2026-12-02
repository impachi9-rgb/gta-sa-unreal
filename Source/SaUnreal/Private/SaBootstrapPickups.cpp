// Pickups in the game (docs/notes/pickups.ru.md): CPickups on the fixed step, the scripts'
// pickup commands, the drawn object of each pickup and what collecting one does to CJ.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaProfile.h"

#include "AudioEntities.h"
#include "ColModel.h"
#include "EntityLighting.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "SaPickups.h"
#include "TextureResource.h"
#include "WorldRenderer.h"
#include "SaRenderOnly.h"

#include <cmath>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaPickups, Log, All);

namespace {

// The entity id CPointLights sees for pickup object i: kPickupEntityBase - i (no point light
// belongs to a pickup).
constexpr std::int32_t kPickupEntityBase = -1000;

// A part of the executable that is not ported, logged once.
void Once(const TCHAR* Text)
{
    static TSaPerRun<TSet<FString>> Seen;
    if (!Seen->Contains(Text))
    {
        Seen->Add(Text);
        UE_LOG(LogSaPickups, Warning, TEXT("%s"), Text);
    }
}

UTexture2D* MakePickupTexture(const FSaWeaponImage& Image, UObject* Outer)
{
    if (Image.Width <= 0 || Image.Height <= 0 || Image.Bgra.Num() != Image.Width * Image.Height * 4)
    {
        return nullptr;
    }
    UTexture2D* Texture = UTexture2D::CreateTransient(Image.Width, Image.Height, PF_B8G8R8A8);
    if (!Texture)
    {
        return nullptr;
    }
    Texture->SRGB = true;
    void* Pixels = Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
    FMemory::Memcpy(Pixels, Image.Bgra.GetData(), Image.Bgra.Num());
    Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
    Texture->UpdateResource();
    return Texture;
}

// The world queries of CPickup::Update on the game mode's systems.
class FPickupWorld : public sa::PickupWorld
{
public:
    FPickupWorld(sa::CollisionWorld& InCollision, sa::CrtRandom& InRandom, const sa::Vector3* InVehicle)
        : Collision(InCollision), Random(InRandom), Vehicle(InVehicle) {}

    // The converted content is local: a weapon's models are there when asked for.
    bool ModelLoaded(std::int32_t) override { return true; }
    // CVehicle::IsSphereTouchingVehicle (0x6D84D0) is not ported: the player's vehicle touches a
    // sphere whose centre is within the radius plus 2 m of the vehicle's position.
    bool PlayerVehicleTouchesSphere(const sa::Vector3& Centre, float Radius) override
    {
        if (!Vehicle)
        {
            return false;
        }
        const float X = Centre.x - Vehicle->x, Y = Centre.y - Vehicle->y, Z = Centre.z - Vehicle->z;
        return std::sqrt(X * X + Y * Y + Z * Z) < Radius + 2.0f;
    }
    bool GroundZ(float X, float Y, float Z, float& Ground) override
    {
        bool Found = false;
        Ground = Collision.FindGroundZFor3DCoord({X, Y, Z}, &Found);
        return Found;
    }
    std::int32_t Rand() override { return Random.Next(); }
    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To, bool Vehicles, bool Objects) override
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.vehicles = Vehicles;
        Query.objects = Objects;
        return Collision.GetIsLineOfSightClear(From, To, Query);
    }
    bool SphereTouchesVehicle(const sa::Vector3& Centre, float Radius) override
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = false;
        Query.vehicles = true;
        return Collision.TestSphereAgainstWorld(Centre, Radius, -1, Query) >= 0;
    }

private:
    sa::CollisionWorld& Collision;
    sa::CrtRandom& Random;
    const sa::Vector3* Vehicle;
};

// "id, name, txd, ..." rows of every IDE under maps: the glb of a model is
// objects/<ide file name>/<name>.glb.
void ScanIdeModels(const FString& ContentRoot, TMap<int32, FString>& Paths, TMap<FString, int32>& Ids)
{
    TArray<FString> Files;
    IFileManager::Get().FindFilesRecursive(Files, *FPaths::Combine(ContentRoot, TEXT("maps")), TEXT("*.ide"), true, false);
    for (const FString& File : Files)
    {
        TArray<FString> Lines;
        if (!FFileHelper::LoadFileToStringArray(Lines, *File))
        {
            continue;
        }
        const FString Folder = FPaths::GetBaseFilename(File).ToLower();
        for (const FString& Line : Lines)
        {
            TArray<FString> Fields;
            Line.ParseIntoArray(Fields, TEXT(","));
            if (Fields.Num() < 3 || !Fields[0].TrimStartAndEnd().IsNumeric())
            {
                continue;
            }
            const int32 Id = FCString::Atoi(*Fields[0]);
            const FString Name = Fields[1].TrimStartAndEnd();
            Ids.Add(Name.ToLower(), Id);
            Paths.Add(Id, FPaths::Combine(ContentRoot, TEXT("objects"), Folder, Name + TEXT(".glb")));
        }
    }
}

}

void ASaBootstrapGameMode::LoadPickups(const FString& ContentRoot)
{
    PickupState = MakeUnique<FSaPickupState>();
    FSaPickupState& State = *PickupState;
    State.Pool.Init();
    State.Player.weapons = &PedWeaponSlots;
    State.Player.ownerFor = [this](std::int32_t Type) { return PedWeaponOwner(Type); };

    // MatchAllModelStrings: the ModelIndices of the pickup models by name.
    TMap<FString, int32> Ids;
    ScanIdeModels(ContentRoot, State.ModelPaths, Ids);
    for (const TPair<int32, FString>& Weapon : WeaponModelPaths)
    {
        State.ModelPaths.Add(Weapon.Key, Weapon.Value);
        State.WeaponModels.Add(Weapon.Key);
    }
    // default.dat: IDE DEFAULT.IDE gives every weapon CTempColModels::ms_colModelWeapon
    // (LoadWeaponObject 0x5B3FB0), then COLFILE 0 WEAPONS.COL replaces it for the models it names.
    {
        TArray<uint8> Bytes;
        std::vector<sa::ColFileEntry> Entries;
        std::string Error;
        const FString ColPath = FPaths::Combine(ContentRoot, TEXT("maps"), TEXT("coll"), TEXT("WEAPONS.COL"));
        if (FFileHelper::LoadFileToArray(Bytes, *ColPath, FILEREAD_Silent) &&
            sa::LoadCollisionFile(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), Entries, &Error))
        {
            for (const sa::ColFileEntry& Entry : Entries)
            {
                State.WeaponColBoxes.Add(FString(UTF8_TO_TCHAR(Entry.name.c_str())).ToUpper(),
                    TPair<sa::Vector3, sa::Vector3>(Entry.model.boxMin, Entry.model.boxMax));
            }
        }
        else
        {
            UE_LOG(LogSaPickups, Warning, TEXT("Pickups: %s not read (%hs); every weapon pickup takes the 0.5 m weapon box."),
                *ColPath, Error.c_str());
        }
    }
    sa::PickupModels& Models = State.Pool.models;
    const auto Match = [&Ids](const TCHAR* Name, std::uint16_t& Index) {
        const int32* Id = Ids.Find(Name);
        Index = Id ? static_cast<std::uint16_t>(*Id) : 0xFFFF;
    };
    Match(TEXT("money"), Models.money);
    Match(TEXT("adrenaline"), Models.adrenaline);
    Match(TEXT("bodyarmour"), Models.bodyArmour);
    Match(TEXT("info"), Models.info);
    Match(TEXT("health"), Models.health);
    Match(TEXT("bonus"), Models.bonus);
    Match(TEXT("bribe"), Models.bribe);
    Match(TEXT("killfrenzy"), Models.killFrenzy);
    Match(TEXT("camerapickup"), Models.camera);
    Match(TEXT("bigdollar"), Models.revenue);
    Match(TEXT("pickupsave"), Models.saveGame);
    Match(TEXT("property_locked"), Models.property);
    Match(TEXT("property_fsale"), Models.propertyForSale);
    Match(TEXT("clothesp"), Models.clothes);
    Match(TEXT("killfrenzy2plyr"), Models.twoPlayerKillFrenzy);
    Match(TEXT("2player"), Models.twoPlayerCoop);
    Match(TEXT("cj_oyster"), Models.oyster);
    Match(TEXT("cj_horse_shoe"), Models.horseshoe);
    UE_LOG(LogSaPickups, Display, TEXT("Pickups: %d models known, health %d, armour %d, money %d."), State.ModelPaths.Num(),
        Models.health, Models.bodyArmour, Models.money);

    // -SaPickupAt=type,model,x,y,z[,ammo][;type,model,...]: CPickups::GenerateNewOne for each
    // (z of -100 or lower: on the ground, as the script command does). StepPickups creates them:
    // an item on the ground waits until the collision under its point is loaded.
    FString Text;
    if (FParse::Value(SaCommandLine(), TEXT("SaPickupAt="), Text, false))
    {
        Text.ParseIntoArray(State.Waiting, TEXT(";"));
    }
}

void ASaBootstrapGameMode::CreateWaitingPickups()
{
    for (int32 Index = PickupState->Waiting.Num() - 1; Index >= 0; --Index)
    {
        const FString Item = PickupState->Waiting[Index];
        TArray<FString> Fields;
        Item.ParseIntoArray(Fields, TEXT(","));
        if (Fields.Num() < 5)
        {
            UE_LOG(LogSaPickups, Warning, TEXT("Pickups: -SaPickupAt needs type,model,x,y,z: %s"), *Item);
            PickupState->Waiting.RemoveAt(Index);
            continue;
        }
        const sa::Vector3 Position{FCString::Atof(*Fields[2]), FCString::Atof(*Fields[3]), FCString::Atof(*Fields[4])};
        if (Position.z <= -100.f)
        {
            sa::ColPoint Point;
            std::int32_t Entity = -1;
            sa::CollisionWorld::Query Query;
            Query.dummies = true;
            if (!Collision.ProcessVerticalLine({Position.x, Position.y, 1000.f}, -1000.f, Point, Entity, Query, nullptr))
            {
                continue;
            }
        }
        PickupState->Waiting.RemoveAt(Index);
        const std::int32_t Handle = ScriptCreatePickup(FCString::Atoi(*Fields[1]), FCString::Atoi(*Fields[0]), Position,
            Fields.Num() > 5 ? static_cast<std::uint32_t>(FCString::Atoi(*Fields[5])) : 0u, 0, nullptr);
        UE_LOG(LogSaPickups, Display, TEXT("Pickups: -SaPickupAt %s -> handle 0x%X."), *Item, Handle);
    }
}

sa::PickupFrame ASaBootstrapGameMode::PickupFrame() const
{
    sa::PickupFrame Frame;
    Frame.timeInMilliseconds = Timer.State().timeInMilliseconds;
    Frame.frameCounter = PickupState ? PickupState->FrameCounter : 0;
    // With sim-rate the update stands for a whole 30 FPS frame (docs/notes/sim-rate.ru.md).
    Frame.timeStep = Rate.scaled ? Timer.State().timeStep / Rate.frames : Timer.State().timeStep;
    Frame.cameraPosition = StepCameraPosition(nullptr);
    Frame.cutsceneRunning = CutscenePlayer && CutscenePlayer->IsProcessing();
    Frame.cutsceneLoaded = Frame.cutsceneRunning;
    Frame.widescreen = ScriptWorld && ScriptWorld->WideScreen();
    Frame.onMission = ScriptHost.GetVm() && ScriptHost.GetVm()->IsPlayerOnAMission();
    return Frame;
}

std::int32_t ASaBootstrapGameMode::ScriptCreatePickup(int Model, int Type, sa::Vector3 Position, std::uint32_t Ammo,
    std::uint32_t MoneyPerDay, const char* Message)
{
    if (!PickupState)
    {
        return -1;
    }
    // The command cases (0x47E57A and the like): z <= -100 is the ground under the point + 0.5.
    if (Position.z <= -100.f)
    {
        Position.z = Collision.FindGroundZForCoord(Position.x, Position.y) + 0.5f;
    }
    FPickupWorld World(Collision, Random, nullptr);
    const std::int32_t Handle = PickupState->Pool.GenerateNewOne(WeaponTable, PickupFrame(), World, Position,
        static_cast<std::uint32_t>(Model), static_cast<std::uint8_t>(Type), Ammo, MoneyPerDay, false, Message);
    UE_LOG(LogSaPickups, Display, TEXT("Pickups: model %d type %d at %.2f, %.2f, %.2f -> handle 0x%X."), Model, Type,
        Position.x, Position.y, Position.z, Handle);
    return Handle;
}

std::int32_t ASaBootstrapGameMode::ScriptCreateSpecialPickup(int Kind, sa::Vector3 Position, int Value, int MoneyPerDay,
    const char* Message)
{
    if (!PickupState)
    {
        return -1;
    }
    const sa::PickupModels& Models = PickupState->Pool.models;
    switch (Kind)
    {
    case 0: // CREATE_MONEY_PICKUP
        return ScriptCreatePickup(Models.money, MoneyPerDay ? sa::pickup_type::MoneyDoesntDisappear : sa::pickup_type::Money,
            Position, static_cast<std::uint32_t>(Value), 0, nullptr);
    case 1: // CREATE_PROTECTION_PICKUP
        return ScriptCreatePickup(Models.revenue, sa::pickup_type::AssetRevenue, Position, static_cast<std::uint32_t>(Value),
            static_cast<std::uint32_t>(MoneyPerDay), nullptr);
    case 2: // CREATE_LOCKED_PROPERTY_PICKUP
        return ScriptCreatePickup(Models.property, sa::pickup_type::PropertyLocked, Position, 0, 0, Message);
    case 3: // CREATE_FORSALE_PROPERTY_PICKUP
        return ScriptCreatePickup(Models.propertyForSale, sa::pickup_type::PropertyForSale, Position,
            static_cast<std::uint32_t>(Value), 0, Message);
    case 4: // CREATE_SNAPSHOT_PICKUP
        return ScriptCreatePickup(Models.camera, sa::pickup_type::Snapshot, Position, 0, 0, nullptr);
    case 5: // CREATE_HORSESHOE_PICKUP
        return ScriptCreatePickup(Models.horseshoe, sa::pickup_type::Once, Position, 0, 0, nullptr);
    default: // CREATE_OYSTER_PICKUP
        return ScriptCreatePickup(Models.oyster, sa::pickup_type::Once, Position, 0, 0, nullptr);
    }
}

bool ASaBootstrapGameMode::ScriptPickupCollected(std::int32_t Handle)
{
    return PickupState && PickupState->Pool.IsPickUpPickedUp(Handle);
}

void ASaBootstrapGameMode::ScriptRemovePickup(std::int32_t Handle)
{
    if (PickupState)
    {
        std::vector<sa::PickupEvent> Events;
        PickupState->Pool.RemovePickUp(Handle, Events);
    }
}

sa::Vector3 ASaBootstrapGameMode::ScriptPickupCoordinates(std::int32_t Handle) const
{
    const std::int32_t Index = PickupState ? PickupState->Pool.GetActualPickupIndex(Handle) : -1;
    return Index < 0 ? sa::Vector3{0.f, 0.f, -100.f} : PickupState->Pool.pickups[Index].Position();
}

void ASaBootstrapGameMode::ScriptPickupMoneyPerDay(std::int32_t Handle, std::uint16_t Money)
{
    if (PickupState)
    {
        PickupState->Pool.UpdateMoneyPerDay(Handle, Money);
    }
}

void ASaBootstrapGameMode::StepPickups()
{
    if (!PickupState || !WeaponsLoaded)
    {
        return;
    }
    FSaPickupState& State = *PickupState;
    CreateWaitingPickups();
    // CPad::CollectPickupJustDown (0x540A70): left shoulder 1 in layout 0, on foot the answer
    // phone action (Tab) of the player's action table.
    const bool CollectDown = PedPad.disablePlayerControls == 0 && StepPadState.leftShoulder1 != 0;
    bPickupCollectLatched = bPickupCollectLatched || (CollectDown && !State.CollectDown);
    State.CollectDown = CollectDown;
    // CPickups::Update counts frames (its pool slices, the collect buffer of 6 frames): with
    // sim-rate it runs once per 30 FPS frame, and a press between two of them waits for the next.
    if (!Rate.Tick())
    {
        return;
    }
    sa::PickupFrame Frame = PickupFrame();
    Frame.helpMessageDisplayed=Interface && Interface->Help.HelpMessageDisplayed();
    ++State.FrameCounter;
    Frame.collectPickupJustDown = bPickupCollectLatched;
    bPickupCollectLatched = false;
    Frame.padTarget = PedAimWanted();
    Frame.playerBusy = VehicleSession && !PlayerInVehicle && VehicleSession->CarTask != ESaCarTask::None;

    sa::PickupPlayer& Player = State.Player;
    const bool Driving = PlayerInVehicle && Vehicle;
    const bool OnFoot = PedActor != nullptr;
    if (!OnFoot && !Driving)
    {
        return;
    }
    const sa::Vector3 VehiclePosition = Vehicle ? Vehicle->Physics().matrix.position : sa::Vector3{};
    Player.position = OnFoot ? PedPhysics.matrix.position : VehiclePosition;
    Player.coors = Driving ? VehiclePosition : Player.position;
    Player.inVehicle = Driving;
    Player.health = PedPhysics.health;
    Player.armour = PedPhysics.armour;
    Player.pedState = PedDead() ? 55 : 1;
    Player.maxHealth = static_cast<std::uint8_t>(FMath::Clamp(PedPhysics.maxHealth, 0.f, 255.f));
    Player.wantedLevel = State.WantedLevel;
    Player.money = ScriptWorld ? ScriptWorld->PlayerMoney() : State.Money;
    Player.canStartMission = !ScriptWorld || ScriptWorld->PlayerControl();
    Player.jetPack = JetPackActive();
    Player.controlsDisabled = ScriptWorld && !ScriptWorld->PlayerControl();

    FPickupWorld World(Collision, Random, Driving ? &VehiclePosition : nullptr);
    std::vector<sa::PickupEvent> Events;
    const sa::Weapon Before = PedWeaponSlots.Active();
    // CPed::ProcessControl repeats the delayed weapon's model wait; then CPickups::Update.
    sa::ProcessDelayedWeapon(WeaponTable, Player, World);
    State.Pool.Update(WeaponTable, Frame, Player, World, Events);
    PickupPreRender(Frame, World);

    PedPhysics.health = Player.health;
    PedPhysics.armour = Player.armour;
    if (ScriptWorld)
    {
        ScriptWorld->PlayerMoney() = Player.money;
    }
    State.Money = Player.money;
    std::vector<std::int32_t> Sounds;
    for (const sa::PickupEvent& Event : Events)
    {
        switch (Event.kind)
        {
        case sa::PickupEventKind::Audio:
            Sounds.push_back(Event.a);
            ++State.Collected;
            UE_LOG(LogSaPickups, Display,
                TEXT("Pickups: collected (sound %d): health %.1f, armour %.1f, money %d, slot %d weapon %d ammo %u."), Event.a,
                PedPhysics.health, PedPhysics.armour, Player.money, PedWeaponSlots.activeSlot, PedWeaponSlots.Active().type,
                PedWeaponSlots.Active().totalAmmo);
            break;
        case sa::PickupEventKind::SetWantedLevel:
            State.WantedLevel = Event.a;
            UE_LOG(LogSaPickups, Display, TEXT("Pickups: bribe, wanted level %d (CWanted is not ported)."), Event.a);
            break;
        case sa::PickupEventKind::Help:
        case sa::PickupEventKind::HelpWithNumber:
            if (Interface)
            {
                PrepareHelpBox();
                const auto* Text=Interface->GetText(Event.text);
                if (Event.kind==sa::PickupEventKind::HelpWithNumber)
                    Interface->Help.SetHelpMessageWithNumber(Text,Event.a,false,false,Interface->HelpBlockers);
                else Interface->Help.SetHelpMessage(Text,Event.a!=0,false,Event.b!=0,Interface->HelpBlockers);
            }
            break;
        case sa::PickupEventKind::IncrementStat:
            IncrementPlayerStat(Event.a,1.f);
            break;
        case sa::PickupEventKind::ClearHelp:
            PrepareHelpBox();
            if (Interface) Interface->Help.SetHelpMessage(nullptr,true,false,false,Interface->HelpBlockers);
            break;
        case sa::PickupEventKind::JetPack:
            // GivePlayerGoodiesWithPickUpMI: CEventScriptCommand(new CTaskSimpleJetPack) for the player.
            StartJetPack(TEXT("pickup"));
            break;
        case sa::PickupEventKind::Oyster:
        case sa::PickupEventKind::Horseshoe:
        case sa::PickupEventKind::Explosion:
        case sa::PickupEventKind::PickupCamera:
        case sa::PickupEventKind::TwoPlayerStart:
            UE_LOG(LogSaPickups, Warning, TEXT("Pickups: event %d is not ported in the game."), static_cast<int32>(Event.kind));
            break;
        case sa::PickupEventKind::GarageMessage:
            Once(TEXT("Pickups: CGarages::TriggerMessage is not ported; its messages go to the log."));
            UE_LOG(LogSaPickups, Display, TEXT("Pickups: garage message %hs %d %d."), Event.text, Event.a, Event.b);
            break;
        case sa::PickupEventKind::ClearBlip:
            // CRadar::ClearBlipForEntity(BLIP_PICKUP, handle).
            if (Interface) Interface->RadarState().ClearBlipForEntity(sa::ui::kBlipPickup, Event.a);
            break;
        default: // the pad's shake, stats and speech have no system here yet
            break;
        }
    }
    if (Audio && !Sounds.empty())
    {
        // AudioEngine.ReportFrontendAudioEvent: the frontend entity plays the pickup sounds.
        Audio->MenuEvents(Sounds);
    }
    if (Before.type != PedWeaponSlots.Active().type)
    {
        UE_LOG(LogSaPickups, Display, TEXT("Pickups: the active slot now holds weapon %d."), PedWeaponSlots.Active().type);
    }
}

bool ASaBootstrapGameMode::PickupGiveDelayedWeapon(int32 Type, int32 Ammo)
{
    // CCheat::DrivebyCheat: CPed::GiveDelayedWeapon (0x5E89B0) on the player; the model wait
    // (0x5E8910) is repeated by StepPickups as CPed::ProcessControl does.
    if (!PickupState || !WeaponsLoaded)
    {
        return false;
    }
    FPickupWorld World(Collision, Random, nullptr);
    sa::GiveDelayedWeapon(WeaponTable, PickupState->Player, World, Type, static_cast<std::uint32_t>(Ammo));
    UE_LOG(LogSaPickups, Display, TEXT("Pickups: delayed weapon %d, ammo %d (slot weapon now %d)."), Type, Ammo,
        PedWeaponSlots.slots[WeaponTable.Get(Type)->slot].type);
    return true;
}

bool ASaBootstrapGameMode::PickupGiveAdrenaline()
{
    // CCheat::AdrenalineCheat switched on: CPickups::GivePlayerGoodiesWithPickUpMI(MI_PICKUP_ADRENALINE, 0).
    if (!PickupState || PickupState->Pool.models.adrenaline == 0)
    {
        return false;
    }
    std::vector<sa::PickupEvent> Events;
    PickupState->Pool.GivePlayerGoodiesWithPickUpMI(PickupState->Pool.models.adrenaline, PickupFrame(),
        PickupState->Player, Events);
    std::vector<std::int32_t> Sounds;
    for (const sa::PickupEvent& Event : Events)
    {
        if (Event.kind == sa::PickupEventKind::Audio)
        {
            Sounds.push_back(Event.a);
        }
    }
    if (Audio && !Sounds.empty())
    {
        Audio->MenuEvents(Sounds);
    }
    UE_LOG(LogSaPickups, Display, TEXT("Pickups: adrenaline until %u ms (player flags 0x%X)."),
        PickupState->Player.adrenalineEndTime, PedWeaponSlots.playerFlags);
    return true;
}

bool ASaBootstrapGameMode::PickupClearAdrenaline()
{
    // CCheat::AdrenalineCheat switched off: CPlayerPedData::m_nPlayerFlags &= ~2.
    PedWeaponSlots.playerFlags &= ~sa::PickupPlayer::kAdrenalineFlag;
    return true;
}

void ASaBootstrapGameMode::DrawPickups(float Alpha)
{
    if (!PickupState)
    {
        return;
    }
    FSaPickupState& State = *PickupState;
    // CPickups::DoPickUpEffects (0x455720): a turn about z every 2048 ms, the model scaled
    // towards 1.2 m (sa::PickupObjectScale). The time between two steps is interpolated.
    const double Milliseconds = static_cast<double>(Timer.State().timeInMilliseconds) + Alpha * 1000.0 / SimHz;
    const double Angle = FMath::Fmod(Milliseconds, 2048.0) * (2.0 * PI / 2048.0);
    UMaterialInterface* Parent = nullptr;
    UMaterialInterface* BlendedParent = nullptr;
    // A pickup is a CObject whose atomic has no building pipeline (the pickup DFFs carry no
    // pipeline plugin), so CEntity::CreateRwObject sets m_bLightObject and CObject::SetupLighting
    // (0x554FA0) lights it with CRenderer::SetupLightingForEntity (0x553E40). RenderWare's D3D9
    // pipeline adds a prelit geometry's colours to that light (the prelight is the emissive
    // source): the "i" of info.dff has bright prelight and is drawn near white times its yellow
    // texture at any hour (bug 286), where the ped material without prelight drew it dim.
    const bool bVertexLight = PedVertexLighting && TimeCycleLoaded;
    const sa::FrameLights FrameLight = bVertexLight
        ? sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), GameWeather.State().lightningFlash)
        : sa::FrameLights{};
    if (!bVertexLight)
    {
        Once(TEXT("Pickups: M_GtaPedVertex or the timecycle is missing; pickups are lit per pixel with the player's "
            "light and without their prelight."));
    }
    for (int32 Index = 0; Index < sa::Pickups::kCount; ++Index)
    {
        const sa::PickupObject& Object = State.Pool.objects[Index];
        const sa::Pickup& Pickup = State.Pool.pickups[Index];
        const bool Drawn = Pickup.type != sa::pickup_type::None && Object.present &&
            !(Object.objectFlags & sa::pickup_object_flag::DoNotRender);
        FSaPickupState::FVisual* Visual = State.Visuals.Find(Index);
        if (Visual && (!Drawn || Visual->Model != Object.model || Visual->Reference != Pickup.referenceIndex))
        {
            if (AActor* Actor = Visual->Actor.Get())
            {
                Actor->Destroy();
            }
            State.Visuals.Remove(Index);
            Visual = nullptr;
        }
        if (!Drawn)
        {
            continue;
        }
        if (!State.Models.Contains(Object.model))
        {
            FSaWeaponModel Loaded;
            FString Error;
            const FString* Path = State.ModelPaths.Find(Object.model);
            if (!Path || !SaLoadWeaponModel(*Path, Loaded, Error))
            {
                UE_LOG(LogSaPickups, Warning, TEXT("Pickups: model %d is not drawn: %s"), Object.model,
                    Path ? *Error : TEXT("no glb"));
                Loaded = FSaWeaponModel();
            }
            State.Models.Add(Object.model, MoveTemp(Loaded));
        }
        const FSaWeaponModel& Model = State.Models[Object.model];
        // DoPickUpEffects scales by the model's collision box (CBaseModelInfo::m_pColModel), not
        // by its mesh (bug 285: the brass knuckles' 0.16 m mesh gave 4.9 where the weapon box
        // gives 1.84).
        sa::Vector3 BoxMin{}, BoxMax{};
        bool bHasBox = true;
        if (State.WeaponModels.Contains(Object.model))
        {
            const TPair<sa::Vector3, sa::Vector3>* Col = State.WeaponColBoxes.Find(Model.Name.ToUpper());
            BoxMin = Col ? Col->Key : sa::kWeaponColBoxMin;
            BoxMax = Col ? Col->Value : sa::kWeaponColBoxMax;
        }
        else if (Model.bHasColBounds)
        {
            BoxMin = {Model.ColMin.X, Model.ColMin.Y, Model.ColMin.Z};
            BoxMax = {Model.ColMax.X, Model.ColMax.Y, Model.ColMax.Z};
        }
        else
        {
            bHasBox = false;
            Once(*FString::Printf(TEXT("Pickups: model %d (%s) has no collision bounds; drawn at scale 1."), Object.model,
                *Model.Name));
        }
        if (!Visual)
        {
            FSaPickupState::FVisual Made;
            Made.Model = Object.model;
            Made.Reference = Pickup.referenceIndex;
            AActor* Actor = GetWorld()->SpawnActor<AActor>();
            UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Actor);
            Actor->SetRootComponent(Mesh);
            SaRenderOnly(*Mesh);
            Mesh->RegisterComponent();
            if (!Parent)
            {
                Parent = LoadObject<UMaterialInterface>(nullptr, bVertexLight
                    ? TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex.M_GtaPedVertex") : TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed"));
            }
            int32 Section = 0;
            for (int32 PartIndex = 0; PartIndex < Model.Parts.Num(); ++PartIndex)
            {
                const FSaWeaponPart& Part = Model.Parts[PartIndex];
                if (Part.GunFlash)
                {
                    continue;
                }
                TArray<FVector> Positions, Normals;
                TArray<FVector2D> Uvs;
                for (int32 V = 0; V < Part.Positions.Num(); ++V)
                {
                    const FVector3f& P = Part.Positions[V];
                    Positions.Add(FVector(P.X, -P.Y, P.Z) * 100.0);
                    const FVector3f N = Part.Normals.IsValidIndex(V) ? Part.Normals[V] : FVector3f::UpVector;
                    Normals.Add(FVector(N.X, -N.Y, N.Z));
                    Uvs.Add(Part.Uvs.IsValidIndex(V) ? FVector2D(Part.Uvs[V]) : FVector2D::ZeroVector);
                }
                Mesh->CreateMeshSection_LinearColor(Section, Positions, Part.Triangles, Normals, Uvs, TArray<FLinearColor>(),
                    TArray<FProcMeshTangent>(), false);
                // The pickup is a CObject of the weapon model: RenderWare draws a material whose
                // texture has alpha (glTF BLEND, e.g. the brass knuckles' DXT3) blended with what is
                // behind (bug 148: drawn opaque, its transparent texels showed as a grey box), lit
                // as every object (SetLightColoursForPedsCarsAndObjects) like the opaque parts.
                // M_GtaPed_Alpha is that lighting with the texture's alpha; the world material
                // M_GtaWorld_Alpha took the missing prelight as white plus the ambient and drew
                // the knuckles flat and glowing (bug 266). It stays the fallback for content
                // cooked without M_GtaPed_Alpha.
                if (Part.Blend && !BlendedParent)
                {
                    BlendedParent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPed_Alpha.M_GtaPed_Alpha"),
                        nullptr, LOAD_NoWarn | LOAD_Quiet);
                    if (!BlendedParent)
                    {
                        Once(TEXT("Pickups: M_GtaPed_Alpha is missing (tools/ue_ped_import.py); alpha parts use the world material."));
                        BlendedParent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/World/M_GtaWorld_Alpha.M_GtaWorld_Alpha"));
                    }
                }
                UMaterialInterface* PartParent = Part.Blend && BlendedParent ? BlendedParent : Parent;
                if (!Part.Blend && bVertexLight)
                {
                    Made.Lit.Add({Section, PartIndex, Positions});
                }
                else if (Part.Blend && Part.Prelit.Num())
                {
                    Once(TEXT("Pickups: an alpha-blended pickup part has prelight; M_GtaPed_Alpha lights it without."));
                }
                if (PartParent)
                {
                    UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(PartParent, Mesh);
                    if (Model.Images.IsValidIndex(Part.Image))
                    {
                        if (UTexture2D* Texture = MakePickupTexture(Model.Images[Part.Image], Mesh))
                        {
                            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
                        }
                    }
                    Mesh->SetMaterial(Section, Material);
                }
                ++Section;
            }
            Made.Actor = Actor;
            Visual = &State.Visuals.Add(Index, Made);
            UE_LOG(LogSaPickups, Display, TEXT("Pickups: object of pickup %d, model %d (%s), %d parts, at %.2f, %.2f, %.2f."),
                Index, Object.model, *Model.Name, Section, Object.position.x, Object.position.y, Object.position.z);
        }
        if (AActor* Actor = Visual->Actor.Get())
        {
            const double Scale = bHasBox ? sa::PickupObjectScale(Object.model, BoxMin, BoxMax) : 1.0;
            const FVector Location((Object.position.x - GtaOrigin.x) * 100.0, -(Object.position.y - GtaOrigin.y) * 100.0,
                (Object.position.z - GtaOrigin.z) * 100.0);
            // A turn about GTA's z by the angle is the opposite yaw with y mirrored.
            Actor->SetActorTransform(FTransform(FQuat(FVector::ZAxisVector, -Angle), Location, FVector(Scale)));
            if (Visual->Lit.Num())
            {
                // SetupLightingForEntity: CPhysical::m_fContactSurfaceBrightness of a pickup
                // object stays at the constructor's 1 (it does not process collision).
                sa::EntityLights Extra;
                float Dynamic = 0.0f;
                const float PointLights = PointLightsAffecting(Object.position, kPickupEntityBase - Index, &Dynamic, Extra);
                sa::EntityLights Lights = sa::SetLightColoursForPedsCarsAndObjects(TimeCycle, FrameLight,
                    sa::EntityLightingMultiplier(TimeCycle, 1.0f, PointLights));
                Lights.extra = Extra.extra;
                Lights.extraAtD3dIndex1 = Extra.extraAtD3dIndex1;
                const float Cos = static_cast<float>(FMath::Cos(Angle));
                const float Sin = static_cast<float>(FMath::Sin(Angle));
                UProceduralMeshComponent* Mesh = Cast<UProceduralMeshComponent>(Actor->GetRootComponent());
                for (const FSaPickupState::FVisual::FLitSection& Lit : Visual->Lit)
                {
                    const FSaWeaponPart& Part = Model.Parts[Lit.Part];
                    TArray<FColor> Colours;
                    Colours.SetNumUninitialized(Part.Positions.Num());
                    for (int32 V = 0; V < Part.Positions.Num(); ++V)
                    {
                        // The object's matrix (DoPickUpEffects): right (cos, sin, 0), forward
                        // (-sin, cos, 0), up (0, 0, 1), each times the scale.
                        const FVector3f N = Part.Normals.IsValidIndex(V) ? Part.Normals[V] : FVector3f::UpVector;
                        const sa::Vector3 World{N.X * Cos - N.Y * Sin, N.X * Sin + N.Y * Cos, N.Z};
                        const sa::VertexColour Light = sa::LightPedVertex(Lights, World);
                        const FColor Pre = Part.Prelit.IsValidIndex(V) ? Part.Prelit[V] : FColor(0, 0, 0, 255);
                        const auto Byte = [](float Value, uint8 Prelit) {
                            return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.f) + Prelit, 0, 255));
                        };
                        Colours[V] = FColor(Byte(Light.red, Pre.R), Byte(Light.green, Pre.G), Byte(Light.blue, Pre.B), 255);
                    }
                    if (Mesh)
                    {
                        CSV_CUSTOM_STAT(SaUnreal, ProcSectionsPickups, 1, ECsvCustomStatOp::Accumulate);
                        Mesh->UpdateMeshSection(Lit.Section, Lit.Positions, TArray<FVector>(), TArray<FVector2D>(), Colours,
                            TArray<FProcMeshTangent>());
                    }
                }
            }
        }
    }
}

namespace
{
// The camera drawn this frame as CCamera's frustum (as UpdateRenderer builds it) and
// CCamera::FindCamFOV: the Unreal camera's horizontal FOV, which the GTA cameras set.
bool PickupView(const UWorld* World, const sa::Vector3& Position, const sa::Vector3& Forward, const sa::Vector3& Up,
    sa::CameraFrustum& Frustum, float& Fov)
{
    const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
    if (!Player || !Player->PlayerCameraManager)
    {
        return false;
    }
    const sa::Vector3 Right{Forward.y * Up.z - Forward.z * Up.y, Forward.z * Up.x - Forward.x * Up.z,
        Forward.x * Up.y - Forward.y * Up.x};
    FVector2D ViewportSize(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(ViewportSize);
    }
    Fov = Player->PlayerCameraManager->GetFOVAngle();
    Frustum = sa::CameraFrustum::Make(Position, Right, Forward, Up, Fov, static_cast<std::int32_t>(ViewportSize.X),
        static_cast<std::int32_t>(ViewportSize.Y), GNearClippingPlane / 100.f, 10000.f);
    return true;
}

class FPickupStats final : public sa::PickupStats
{
public:
    explicit FPickupStats(ASaBootstrapGameMode& InMode, TFunction<float(std::int32_t)> InGet)
        : Mode(InMode), Get(MoveTemp(InGet)) {}
    void IncrementStat(std::int32_t Stat, float Value) override { Mode.IncrementPlayerStat(Stat, Value); }
    float GetStatValue(std::int32_t Stat) override { return Get(Stat); }

private:
    ASaBootstrapGameMode& Mode;
    TFunction<float(std::int32_t)> Get;
};
}

void ASaBootstrapGameMode::PickupPreRender(const sa::PickupFrame& Frame, sa::PickupWorld& World)
{
    FSaPickupState& State = *PickupState;
    // CEntity::PreRender (0x536541) calls DoPickUpEffects for the pickup objects of the render
    // list after the frame's process. The port runs it on the pickup step for every object, so
    // the drawn-or-not bit is current before an object comes into view (the executable leaves
    // it as it was for objects outside the render list). Only the objects whose 1 m sphere the
    // camera sees (the render list's frustum test; its draw distance is not applied) may
    // register the corona and draw a rand for it, in pool order, so the last snapshot of the
    // pool in view holds the shared corona.
    sa::CameraFrustum Frustum;
    float Fov = 70.f;
    const bool bView = PickupView(GetWorld(), DrawnCameraPosition, DrawnCameraForward, DrawnCameraUp, Frustum, Fov);
    sa::PickupEffectsFrame Effects;
    Effects.activeCameraMode = ActiveCameraMode;
    Effects.clockHours = static_cast<std::uint8_t>(Clock.State().hours);
    // CPostEffects' night and infrared vision (the goggles) are not ported: never active.
    Effects.visionFxActive = false;
    Effects.timeInMilliseconds = Frame.timeInMilliseconds;
    sa::PickupEffectsFrame OutOfView = Effects;
    OutOfView.clockHours = 12; // no corona and no rand outside the view
    OutOfView.visionFxActive = false;
    State.bCorona = false;
    for (int32 Index = 0; Index < sa::Pickups::kCount; ++Index)
    {
        const sa::PickupObject& Object = State.Pool.objects[Index];
        if (State.Pool.pickups[Index].type == sa::pickup_type::None || !Object.present)
        {
            continue;
        }
        const bool bInView = !bView || Frustum.IsSphereVisible(Object.position, 1.f);
        sa::PickupCorona Corona;
        if (State.Pool.DoPickUpEffects(Index, WeaponTable, Frame, bInView ? Effects : OutOfView, World, Corona))
        {
            State.Corona = Corona;
            State.bCorona = true;
        }
    }
}

bool ASaBootstrapGameMode::TakePlayerPhotograph()
{
    // CWeapon::TakePhotograph (0x73C1F0) after its "camflash" FX (SaBootstrapPhoto.cpp): nothing
    // more unless the active camera is MODE_CAMERA.
    if (ActiveCameraMode != sa::cam_mode::Camera || !PickupState)
    {
        return false;
    }
    FSaPickupState& State = *PickupState;
    sa::PictureCamera Camera;
    sa::CameraFrustum Frustum;
    Camera.position = DrawnCameraPosition;
    if (PickupView(GetWorld(), DrawnCameraPosition, DrawnCameraForward, DrawnCameraUp, Frustum, Camera.fov))
    {
        Camera.sphereVisible = [&Frustum](const sa::Vector3& P, float Radius) { return Frustum.IsSphereVisible(P, Radius); };
    }
    // The mirror (TheCamera.m_bMirrorActive) is not ported: no second view.
    FPickupStats Stats(*this, [this](std::int32_t Stat) { return PlayerStats.GetStatValue(static_cast<std::uint16_t>(Stat)); });
    std::int32_t& Money = ScriptWorld ? ScriptWorld->PlayerMoney() : State.Money;
    std::vector<sa::PickupEvent> Events;
    const std::int32_t Taken = State.Pool.PictureTaken(Camera, Money, Stats, Events);
    State.Money = Money;
    std::vector<std::int32_t> Sounds;
    for (const sa::PickupEvent& Event : Events)
    {
        switch (Event.kind)
        {
        case sa::PickupEventKind::ClearBlip:
            if (Interface) Interface->RadarState().ClearBlipForEntity(sa::ui::kBlipPickup, Event.a);
            break;
        case sa::PickupEventKind::Audio:
            Sounds.push_back(Event.a);
            break;
        case sa::PickupEventKind::GarageMessage:
            Once(TEXT("Pickups: CGarages::TriggerMessage is not ported; its messages go to the log."));
            UE_LOG(LogSaPickups, Display, TEXT("Pickups: garage message %hs %d %d."), Event.text, Event.a, Event.b);
            break;
        default:
            break;
        }
    }
    if (Audio && !Sounds.empty())
    {
        Audio->MenuEvents(Sounds);
    }
    if (Taken >= 0)
    {
        UE_LOG(LogSaPickups, Display, TEXT("Pickups: snapshot %d photographed, money %d."), Taken, Money);
    }
    // 0x73C24B: CStats::IncrementStat(STAT_PHOTOGRAPHS_TAKEN 0xA6, 1).
    IncrementPlayerStat(0xA6, 1.f);
    return true;
}


// CTaskSimpleJetPack::DropJetPack (0x67B660): CPickups::GenerateNewOne(MODEL_JETPACK,
// PICKUP_ONCE_TIMEOUT_SLOW (5), 0, 0, isEmpty) at CreatePickupCoorsCloseToCoors(the ped's position)
// (0x458A80): 1.5 m away, out of the 1.34 m the player collects from, so CJ does not take it back
// at once (bug 251).
void ASaBootstrapGameMode::CreateJetPackPickup(const sa::Vector3& Near)
{
    if (!PickupState)
    {
        JetPackMissing(TEXT("the dropped jetpack pickup without the pickups system"));
        return;
    }
    FPickupWorld World(Collision, Random, nullptr);
    // CWorld::FindPlayerCoors(-1) inside it is the same ped: only the player wears the jetpack.
    const sa::Vector3 At = PickupState->Pool.CreatePickupCoorsCloseToCoors(Near, Near, World);
    const std::int32_t Handle = PickupState->Pool.GenerateNewOne(WeaponTable, PickupFrame(), World, At,
        static_cast<std::uint32_t>(sa::PickupModels::kJetpack), 5, 0, 0, true, nullptr);
    UE_LOG(LogSaPickups, Display, TEXT("Pickups: dropped jetpack at %.2f, %.2f, %.2f (CJ at %.2f, %.2f, %.2f) -> handle 0x%X."),
        At.x, At.y, At.z, Near.x, Near.y, Near.z, Handle);
}
