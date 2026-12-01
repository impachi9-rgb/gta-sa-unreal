// Garages (docs/notes/garages.ru.md): the core's CGarages (Garages.h) fed from the game mode.
// The scene IPLs' grge lines load at the first step (CFileLoader::LoadScene, then
// CGarages::Init_AfterRestart from CGame::Init2); each step the garage door objects take their
// pose (CObject::ProcessGarageDoorBehaviour, run by CWorld::Process for objects with control
// code), then CGarages::Update runs where CGame::Process calls it, after CPickups::Update.
#include "SaBootstrapGameMode.h"

#include "SaAudio.h"
#include "SaCheats.h"
#include "SaInterface.h"
#include "SaScriptWorld.h"
#include "SaWorldStreamer.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaGarages, Log, All);

namespace garages = sa::garages;

namespace
{
constexpr garages::Handle kPlayerPed = 1; // vehicles are 2 + their index in the step's list
}

// What CGarage::Update reaches outside the garage, on the game mode's systems.
class FSaGarageWorld final : public garages::GarageWorld
{
public:
    FSaGarageWorld(ASaBootstrapGameMode& InMode, FSaGarageState& InState) : Mode(InMode), State(InState)
    {
        // CVehiclePool: the player's vehicle, the traffic, then the scripts' cars. The host has no
        // pool, so the slot order is this list's (docs/notes/garages.ru.md).
        const auto AddCar = [this](ASaVehicle* Car)
        {
            if (Car && !Cars.Contains(Car))
            {
                Cars.Add(Car);
            }
        };
        AddCar(Mode.Vehicle.Get());
        if (Mode.Streamed)
        {
            for (const auto& Entry : Mode.Streamed->TrafficCars)
            {
                AddCar(Entry.Actor.Get());
            }
        }
        for (const TObjectPtr<ASaVehicle>& Car : Mode.ScriptCars)
        {
            AddCar(Car.Get());
        }
        Fields.SetNum(Cars.Num());
        for (int32 I = 0; I < Cars.Num(); ++I)
        {
            const sa::VehiclePhysicsState& P = Cars[I]->Physics();
            garages::GarageVehicle& V = Fields[I];
            V.model = static_cast<std::uint16_t>(P.modelId);
            // CVehicle::m_nVehicleType (+0x590): CBmx keeps CBike's 9; helicopters and planes are
            // CAutomobile (0).
            V.vehicleType = P.kind == sa::VehicleKind::Bike || P.kind == sa::VehicleKind::Bmx ? 9
                : P.kind == sa::VehicleKind::Boat ? 5 : 0;
            V.subclass = P.kind == sa::VehicleKind::Bike ? 9 : P.kind == sa::VehicleKind::Bmx ? 10
                : P.kind == sa::VehicleKind::Heli ? 3 : P.kind == sa::VehicleKind::Plane ? 4
                : P.kind == sa::VehicleKind::Boat ? 5 : P.subTypeOverride;
            V.createdBy = P.missionVehicle ? 2 : 1;
            V.wrecked = P.status == 5;
            V.canBeDeleted = Cars[I] != Mode.Vehicle.Get();
            V.lawEnforcement = garages::IsLawEnforcementVehicle(P.modelId);
            V.shouldNotChangeColour = (P.autoFlags & 2) != 0;
            V.modelHandlingFlags = P.handlingFlags;
            V.moveSpeed = P.moveSpeed;
        }
        PedColModel = sa::PedPhysicsWorld::MakePedColModel();
    }

    std::vector<uint8> Sounds;

    garages::Handle PlayerPed() override { return kPlayerPed; }
    garages::Handle PlayerVehicle() override { return Mode.PlayerInVehicle ? HandleOf(Mode.Vehicle.Get()) : garages::kNone; }
    sa::Vector3 PlayerCoors() override
    {
        return Mode.PlayerInVehicle && Mode.Vehicle ? Mode.Vehicle->Physics().matrix.position : Mode.PedPhysics.matrix.position;
    }
    bool PlayerInVehicleFlag() override { return Mode.PlayerInVehicle; }
    garages::Handle PlayerPedVehicle() override { return HandleOf(Mode.Vehicle.Get()); }
    bool PlayerLeavingCar() override
    {
        // An active CTaskComplexLeaveCar: its subtasks in the host's driver task.
        if (!Mode.VehicleSession)
        {
            return false;
        }
        switch (Mode.VehicleSession->CarTask)
        {
        case ESaCarTask::GetOut:
        case ESaCarTask::CloseOutside:
        case ESaCarTask::WaitToSlowDown:
        case ESaCarTask::JumpOut:
        case ESaCarTask::RollOut: return true;
        default: return false;
        }
    }
    garages::EntityShape Shape(garages::Handle Entity) override
    {
        garages::EntityShape E;
        if (Entity == kPlayerPed)
        {
            const sa::Matrix& M = Mode.PedPhysics.matrix;
            E.right = M.right; E.forward = M.forward; E.up = M.up; E.position = M.position;
            E.spheres = PedColModel.spheres;
            E.boundRadius = PedColModel.sphereRadius;
            return E;
        }
        if (ASaVehicle* Car = CarOf(Entity))
        {
            const sa::VehiclePhysicsState& P = Car->Physics();
            E.right = P.matrix.right; E.forward = P.matrix.forward; E.up = P.matrix.up; E.position = P.matrix.position;
            E.spheres = P.collision.spheres;
            E.boundRadius = P.collision.sphereRadius;
        }
        return E;
    }
    garages::GarageVehicle* Vehicle(garages::Handle H) override
    {
        const int32 I = H - 2;
        return Fields.IsValidIndex(I) ? &Fields[I] : nullptr;
    }
    std::vector<garages::Handle> Vehicles() override
    {
        std::vector<garages::Handle> Out;
        for (int32 I = 0; I < Cars.Num(); ++I)
        {
            Out.push_back(2 + I);
        }
        return Out;
    }
    std::int32_t PoolSlot(garages::Handle H) override { return H - 1; } // never slot 0: TidyUp skips no car
    std::int32_t& PlayerMoney() override
    {
        // The money CurrentMoney shows: the scripts' player, else the cheats' own.
        static std::int32_t NoMoney = 0;
        return Mode.ScriptWorld ? Mode.ScriptWorld->PlayerMoney() : Mode.Cheats ? Mode.Cheats->OwnMoneyRef() : NoMoney;
    }
    std::int32_t WantedLevel() override { return Mode.PlayerWantedLevel(); }
    void ClearWantedLevelAndGoOnParole() override { Mode.ClearWantedLevelAndGoOnParole(); }
    void SetPoliceBackOffGarage(bool On) override
    {
        if (Mode.WantedState)
        {
            Mode.WantedState->Wanted.policeBackOffGarage = On;
        }
    }
    void SetGarageControlsDisabled(bool On) override { State.bControlsOff = On; }
    std::uint16_t PadMode() override { return static_cast<std::uint16_t>(Mode.PedPad.mode); }
    void ReportFrontendAudio(std::int32_t Event) override { Sounds.push_back(static_cast<uint8>(Event)); }
    void DoorAudio(std::int32_t Garage, std::int32_t Event, sa::Vector3 Position) override
    {
        // CGarage::m_GarageAudio (+0x50): one CAEDoorAudioEntity per garage.
        if (Mode.Audio && Mode.Audio->Initialised() && Garage >= 0 && Garage < garages::kMaxGarages)
        {
            Mode.Audio->Core().GarageDoor(Garage).AddAudioEvent(Event, Position, 0.f, 1.f);
        }
    }
    void HelpMessage(std::string_view Key) override
    {
        // CHud::SetHelpMessage(TheText.Get(key), false, false, true) (0x44B773).
        const std::string Text(Key);
        if (Mode.Interface)
        {
            Mode.PrepareHelpBox();
            Mode.Interface->Help.SetHelpMessage(Mode.Interface->GetText(Text.c_str()), false, false, true, Mode.Interface->HelpBlockers);
        }
        UE_LOG(LogSaGarages, Display, TEXT("Garages: help message %hs."), Text.c_str());
    }
    void IncrementStat(std::uint16_t Stat, float Value) override { Mode.IncrementPlayerStat(Stat, Value); }
    float GetStat(std::uint16_t Stat) override { return Mode.PlayerStats.GetStatValue(Stat); }
    void SetStat(std::uint16_t Stat, float Value) override { Mode.SetPlayerStat(Stat, Value); }
    void CallOffChaseForArea(float, float, float, float) override
    {
        Missing(TEXT("CCarCtrl / CWorld::CallOffChaseForArea (no police chase in the port)"));
    }
    void RequestModel(std::int32_t, std::int32_t) override {}
    bool ModelLoaded(std::int32_t) override { return true; } // the converted content is local
    void GivePlayerDetonator() override { Missing(TEXT("the bomb shop's detonator (0x448660)")); }
    std::int32_t Rand() override { return Mode.Random.Next(); }
    std::array<std::uint8_t, 4> ChooseVehicleColour(std::uint16_t) override
    {
        ASaVehicle* Car = Mode.Vehicle.Get();
        return Car ? Car->ChooseVehicleColour() : std::array<std::uint8_t, 4>{};
    }
    std::array<std::uint8_t, 4> Colours(garages::Handle H) override
    {
        ASaVehicle* Car = CarOf(H);
        return Car ? std::array<std::uint8_t, 4>{static_cast<std::uint8_t>(Car->PaintIndex(0)),
                         static_cast<std::uint8_t>(Car->PaintIndex(1)), 0, 0}
                   : std::array<std::uint8_t, 4>{};
    }
    std::int32_t GetRemapIndex(garages::Handle) override { return -1; } // the port has no remaps
    float Health(garages::Handle H) override { ASaVehicle* Car = CarOf(H); return Car ? Car->Physics().health : 0.f; }
    void SetHealth(garages::Handle H, float Value) override
    {
        if (ASaVehicle* Car = CarOf(H))
        {
            Car->Physics().health = Value;
        }
    }
    void ClearBurnTimer(garages::Handle H, bool AutomobileOffset) override
    {
        ASaVehicle* Car = CarOf(H);
        if (!Car)
        {
            return;
        }
        const bool bBike = Car->Physics().kind == sa::VehicleKind::Bike || Car->Physics().kind == sa::VehicleKind::Bmx;
        if (!bBike && AutomobileOffset)
        {
            Car->ClearBurnTimer();
        }
        else if (bBike && !AutomobileOffset)
        {
            Car->Physics().bike.blowUpTimer = 0.f;
        }
        else if (bBike)
        {
            // The closing door writes +0x8E4 whatever the class: past a CBike's fields.
            Missing(TEXT("the closing Pay'n'Spray's write at +0x8E4 of a bike (outside CBike)"));
        }
    }
    void Fix(garages::Handle H) override
    {
        ASaVehicle* Car = CarOf(H);
        if (Car && !Car->CheatFix())
        {
            Missing(TEXT("CHeli::Fix / CPlane::Fix"));
        }
    }
    void FlipUpright(garages::Handle H) override
    {
        if (ASaVehicle* Car = CarOf(H))
        {
            sa::Matrix& M = Car->Physics().matrix;
            M.up = {-M.up.x, -M.up.y, -M.up.z};
            M.right = {-M.right.x, -M.right.y, -M.right.z};
        }
    }
    void SetColours(garages::Handle H, std::array<std::uint8_t, 4> C) override
    {
        if (ASaVehicle* Car = CarOf(H))
        {
            Car->SetPaint(C[0], C[1]);
            UE_LOG(LogSaGarages, Display, TEXT("Garages: respray colours %u %u."), C[0], C[1]);
        }
    }
    void SetRemap(garages::Handle, std::int32_t) override {}
    void SetDirt(garages::Handle H, float Dirt) override
    {
        if (ASaVehicle* Car = CarOf(H))
        {
            Car->SetDirt(Dirt);
        }
    }
    void SetDisableParticles(garages::Handle, bool) override
    {
        Missing(TEXT("CVehicle::bDisableParticles (+0x42E bit 0x80); nothing in the port reads it"));
    }
    void SetHasBeenResprayed(garages::Handle) override
    {
        Missing(TEXT("CVehicle::bHasBeenResprayed (+0x42F bit 1); nothing in the port reads it"));
    }
    void SetBomb(garages::Handle, std::uint8_t, garages::Handle) override { Missing(TEXT("car bombs (CVehicle +0x4A8)")); }
    std::uint8_t Bomb(garages::Handle) override { return 0; }
    void RespraySmoke(sa::Vector3, sa::Vector3, std::uint8_t) override
    {
        Missing(TEXT("the respray's coloured smoke (g_fx.AddParticle)"));
    }
    void SetMoveSpeed(garages::Handle H, sa::Vector3 Speed) override
    {
        if (ASaVehicle* Car = CarOf(H))
        {
            Car->Physics().moveSpeed = Speed;
        }
    }
    void DestroyVehicleAndDriverAndPassengers(garages::Handle) override { Missing(TEXT("the crusher (DestroyVehicleAndDriverAndPassengers)")); }
    void RemoveVehicle(garages::Handle) override { Missing(TEXT("CWorld::Remove of a vehicle by the garages (TidyUpGarage, stores)")); }
    void CancelPlayerEnteringCars(garages::Handle) override {}
    garages::VehicleSnapshot Snapshot(garages::Handle) override
    {
        Missing(TEXT("CStoredCar::StoreCar of a host vehicle (safehouse and impound stores)"));
        return {};
    }
    garages::Handle CreateStoredCar(const garages::RestoredCar&, bool) override
    {
        Missing(TEXT("CStoredCar::RestoreCar into a host vehicle"));
        return garages::kNone;
    }
    void PlaceOnRoadProperly(garages::Handle) override {}
    std::vector<std::pair<garages::Handle, sa::Vector3>> DoorsOf(std::int32_t Garage) override
    {
        std::vector<std::pair<garages::Handle, sa::Vector3>> Out;
        for (const auto& Pair : State.Doors)
        {
            if (Pair.Value.bObject && Pair.Value.Garage == Garage && Mode.PedPhysicsWorld)
            {
                Out.emplace_back(100 + Pair.Key, Mode.PedPhysicsWorld->ObjectMatrix(Pair.Key).position);
            }
        }
        return Out;
    }
    std::vector<garages::Handle> EntitiesInCube(sa::Vector3 Min, sa::Vector3 Max) override
    {
        // CWorld::FindObjectsIntersectingCube's test of each entity's bounding sphere; the objects
        // are not listed (logged).
        Missing(TEXT("objects in CWorld::FindObjectsIntersectingCube for the garages"));
        std::vector<garages::Handle> Out;
        const auto Test = [&](garages::Handle H)
        {
            const garages::EntityShape E = Shape(H);
            const float R = E.boundRadius;
            const sa::Vector3& P = E.position;
            if (P.x + R >= Min.x && P.x - R <= Max.x && P.y + R >= Min.y && P.y - R <= Max.y && P.z + R >= Min.z &&
                P.z - R <= Max.z && Out.size() < 16)
            {
                Out.push_back(H);
            }
        };
        for (int32 I = 0; I < Cars.Num(); ++I)
        {
            Test(2 + I);
        }
        if (!Mode.PlayerInVehicle)
        {
            Test(kPlayerPed);
        }
        return Out;
    }

private:
    garages::Handle HandleOf(const ASaVehicle* Car) const
    {
        const int32 I = Cars.IndexOfByKey(const_cast<ASaVehicle*>(Car));
        return Car && I != INDEX_NONE ? 2 + I : garages::kNone;
    }
    ASaVehicle* CarOf(garages::Handle H) const
    {
        const int32 I = H - 2;
        return Cars.IsValidIndex(I) ? Cars[I] : nullptr;
    }
    void Missing(const TCHAR* What)
    {
        bool bSeen = false;
        State.Logged.Add(What, &bSeen);
        if (!bSeen)
        {
            UE_LOG(LogSaGarages, Display, TEXT("Garages: not ported, %s."), What);
        }
    }

    ASaBootstrapGameMode& Mode;
    FSaGarageState& State;
    TArray<ASaVehicle*> Cars;
    TArray<garages::GarageVehicle> Fields;
    sa::ColModel PedColModel;
};

void ASaBootstrapGameMode::GarageDoorStreamed(int32 CollisionEntity, bool bAdded)
{
    if (!GarageState)
    {
        GarageState = MakeUnique<FSaGarageState>();
    }
    if (!bAdded)
    {
        GarageState->Doors.Remove(CollisionEntity);
        GarageState->DoorsPosed.Remove(CollisionEntity);
        return;
    }
    // The dummy's placement and its model's collision box (CGarages::FindDoorHeightForMI).
    const sa::CollisionWorld::Building& B = Collision.BuildingAt(CollisionEntity);
    const sa::ColModel& Model = Collision.Model(B.model);
    FSaGarageDoor Door;
    Door.DummyPosition = B.matrix.position;
    Door.DummyRight = B.matrix.right;
    Door.MinZ = Model.boxMin.z;
    Door.MaxZ = Model.boxMax.z;
    GarageState->Doors.Add(CollisionEntity, Door);
}

void ASaBootstrapGameMode::StepGarages()
{
    if (!GarageState)
    {
        GarageState = MakeUnique<FSaGarageState>();
    }
    FSaGarageState& State = *GarageState;
    if (!State.bLoaded)
    {
        if (!Streamer)
        {
            return;
        }
        // CGarages::Init, CFileLoader::LoadGarage for each grge line in LoadScene's order, then
        // CGarages::Init_AfterRestart (CGame::Init2).
        State.bLoaded = true;
        State.Garages.Init();
        for (const std::string& Line : Streamer->Streaming().GarageLines())
        {
            State.Garages.LoadGarageLine(Line);
        }
        State.Garages.InitAfterRestart();
        State.LoggedDoorState.Init(0xFF, sa::garages::kMaxGarages);
        UE_LOG(LogSaGarages, Display, TEXT("Garages: %d garages from %d grge lines."), State.Garages.numGarages,
            static_cast<int32>(Streamer->Streaming().GarageLines().size()));
    }
    sa::garages::Garages& Garages = State.Garages;

    // CObject::ProcessGarageDoorBehaviour (0x44A4D0) of every door object, as CWorld::Process runs
    // it before CGarages::Update: the door stands where the last update left the garage.
    if (PedPhysicsWorld)
    {
        sa::CollisionWorld& World = PedPhysicsWorld->World();
        for (auto& Pair : State.Doors)
        {
            const int32 Entity = Pair.Key;
            FSaGarageDoor& Door = Pair.Value;
            const bool bObject = PedDummies.IsObject(Entity);
            if (!bObject)
            {
                // A new CObject starts with m_nGarageDoorGarageIndex -1; the dummy is drawn at its placement.
                Door.bObject = false;
                Door.Garage = -1;
                State.DoorsPosed.Remove(Entity);
                continue;
            }
            Door.bObject = true;
            const sa::Matrix Before = World.BuildingAt(Entity).matrix;
            if (Door.Garage < 0)
            {
                Door.Garage = sa::garages::FindGarageForObject(Garages, Before.position);
                if (Door.Garage < 0)
                {
                    continue;
                }
                UE_LOG(LogSaGarages, Display, TEXT("Garages: door object %d belongs to garage %d (%hs)."), Entity, Door.Garage,
                    Garages.garages[Door.Garage].name.data());
            }
            const sa::garages::GarageDoorPose Pose = sa::garages::ProcessGarageDoorBehaviour(
                Garages.garages[Door.Garage], Before, Door.DummyPosition, Door.MinZ, Door.MaxZ);
            World.MutableMatrix(Entity) = Pose.matrix;
            World.RemoveAndAddObject(Entity);
            World.SetUsesCollision(Entity, Pose.usesCollision);
            std::uint32_t& Flags = PedPhysicsWorld->Object(Entity).entityFlags;
            Flags = Pose.usesCollision ? (Flags | sa::PedEntityFlag::kUsesCollision) : (Flags & ~sa::PedEntityFlag::kUsesCollision);
            // Drawn between the pose of the step before and this one (as UpdateMovingObjects does).
            const int32* StreamEntity = StreamObjectEntity.Find(Entity);
            if (!StreamEntity || !Streamer)
            {
                continue;
            }
            const FTransform Target = FSaWorldStreamer::ToUnreal(Pose.matrix);
            Streamer->SetEntityMatrix(*StreamEntity, Pose.matrix);
            FObjectPose* Existing = ObjectPoses.Find(Entity);
            const bool bFirst = !State.DoorsPosed.Contains(Entity);
            FObjectPose& Entry = Existing ? *Existing : ObjectPoses.Add(Entity, {Target, Target});
            Entry.Previous = bFirst ? Target : Entry.Current;
            Entry.Current = Target;
            State.DoorsPosed.Add(Entity);
        }
    }

    // CGarages::Update (0x44C8C0) with this step's timer and camera.
    FSaGarageWorld World(*this, State);
    const float TimeStep = Rate.scaled ? Timer.State().timeStep / Rate.frames : Timer.State().timeStep;
    Garages.Update(World, Timer.State().timeInMilliseconds, TimeStep, StepFrameCounter(), StepCameraPosition(nullptr));
    for (std::int32_t I = 0; I < Garages.numGarages; ++I)
    {
        const sa::garages::Garage& G = Garages.garages[I];
        if (State.LoggedDoorState[I] != G.doorState)
        {
            if (State.LoggedDoorState[I] != 0xFF)
            {
                UE_LOG(LogSaGarages, Display, TEXT("Garages: %hs (type %u) door %u -> %u, position %.3f, money %d, wanted %d."),
                    G.name.data(), G.type, State.LoggedDoorState[I], G.doorState, G.doorPosition, CurrentMoney(),
                    PlayerWantedLevel());
                if (Audio && Audio->Initialised())
                {
                    // The door's CAEDoorAudioEntity: 0 none, 1 requested, 2 playing, per event 0x9F..0xA2.
                    sa::AudioEngine& Engine = Audio->Core();
                    const sa::AudioDoorEntity* Door = &Engine.GarageDoor(I);
                    UE_LOG(LogSaGarages, Display, TEXT("Garages: %hs door sounds: opening %d opened %d closing %d closed %d."),
                        G.name.data(), Engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(0x9F, Door),
                        Engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(0xA0, Door),
                        Engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(0xA1, Door),
                        Engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(0xA2, Door));
                }
            }
            State.LoggedDoorState[I] = G.doorState;
        }
    }
    if (Audio && !World.Sounds.empty())
    {
        std::vector<std::int32_t> Events(World.Sounds.begin(), World.Sounds.end());
        Audio->MenuEvents(Events);
        for (const std::int32_t Event : Events)
        {
            // AE_FRONTEND_CAR_RESPRAY (bug 294): whether the frontend entity requested its sounds.
            UE_LOG(LogSaGarages, Display, TEXT("Garages: frontend audio event 0x%X, sounds %d."), Event,
                Audio->Initialised() ? Audio->Core().Sounds().AreSoundsOfThisEventPlayingForThisEntity(Event, &Audio->Core().Frontend()) : -1);
        }
    }
    // CGarages::PrintMessages draws while the message shows (SaInterface.cpp); CHud's help box
    // waits behind it (CGarages::MessageIDString).
    const bool bShowing = Garages.MessageShowing(Timer.State().timeInMilliseconds);
    const std::string Key = bShowing ? std::string(Garages.messageKey.data()) : std::string();
    if (Key != State.LoggedMessage)
    {
        if (!Key.empty())
        {
            UE_LOG(LogSaGarages, Display, TEXT("Garages: message %hs (%d, %d)."), Key.c_str(), Garages.messageA, Garages.messageB);
        }
        State.LoggedMessage = Key;
    }
    if (Interface)
    {
        Interface->GarageMessageKey = Key;
        Interface->GarageMessageA = Garages.messageA;
        Interface->GarageMessageB = Garages.messageB;
        Interface->HelpBlockers.garageMessage = Garages.messageKey[0] != 0;
    }
}

bool ASaBootstrapGameMode::CameraPlayerIsInGarage() const
{
    return GarageState && GarageState->Camera.playerIsInGarage;
}

int16 ASaBootstrapGameMode::StepGarageCamera(const sa::Vector3& Target)
{
    if (!GarageState || !GarageState->bLoaded)
    {
        bCameraJustCameOutOfGarage = false;
        return sa::cam_mode::CamOnAString;
    }
    FSaGarageState& State = *GarageState;
    const garages::Garages& Garages = State.Garages;
    garages::GarageCameraInputs In;
    In.targetPosition = Target;
    In.inCameraZone = Garages.IsPointInAGarageCameraZone(Target);
    In.camShouldBeOutside = Garages.camShouldBeOutside;
    In.lookingAtPlayer = CameraZoomConditionsNow().lookingAtPlayer;
    // m_nWhoIsInControlOfTheCamera 2 (the cinematic camera's TakeControl) is not kept by the host:
    // the cinematic camera is off in a garage, so only a visit that starts under it differs.
    In.whoIsInControl = 0;
    std::array<garages::GarageCameraDoor, 2> Doors;
    if (Garages.garageWeAreIn >= 0 && Garages.garageWeAreIn < Garages.numGarages)
    {
        In.garageWeAreIn = &Garages.garages[Garages.garageWeAreIn];
        // CGarage::FindDoorsWithGarage over the garage's door objects (the host's door map stands
        // in for the object pool's order) and their CDummyObjects.
        TArray<const FSaGarageDoor*> Objects;
        std::vector<sa::Vector3> Positions;
        for (const auto& Pair : State.Doors)
        {
            if (Pair.Value.bObject && Pair.Value.Garage == Garages.garageWeAreIn && PedPhysicsWorld)
            {
                Objects.Add(&Pair.Value);
                Positions.push_back(PedPhysicsWorld->ObjectMatrix(Pair.Key).position);
            }
        }
        const std::array<std::int32_t, 2> Found = garages::FindDoorsWithGarage(*In.garageWeAreIn, Positions);
        for (int32 I = 0; I < 2; ++I)
        {
            if (Found[I] >= 0)
            {
                const FSaGarageDoor& Door = *Objects[Found[I]];
                Doors[I].position = Positions[static_cast<std::size_t>(Found[I])];
                Doors[I].dummyPosition = Door.DummyPosition;
                Doors[I].dummyRight = Door.DummyRight;
            }
        }
        In.door1 = Found[0] >= 0 ? &Doors[0] : nullptr;
        In.door2 = Found[1] >= 0 ? &Doors[1] : nullptr;
    }
    const bool bWasIn = State.Camera.playerIsInGarage;
    const garages::GarageCameraResult Result = garages::ProcessGarageCamera(State.Camera, In);
    bCameraJustCameOutOfGarage = State.Camera.justCameOutOfGarage;
    if (Result.positionSet)
    {
        const sa::Vector3& S = State.Camera.fixedModeSource;
        UE_LOG(LogSaGarages, Display, TEXT("Garages: camera position for %hs at (%.2f, %.2f, %.2f), %d door(s)."),
            In.garageWeAreIn->name.data(), S.x, S.y, S.z, (In.door1 ? 1 : 0) + (In.door2 ? 1 : 0));
    }
    if (bWasIn != State.Camera.playerIsInGarage)
    {
        UE_LOG(LogSaGarages, Display, TEXT("Garages: camera %s."),
            State.Camera.playerIsInGarage ? TEXT("fixed outside the garage") : TEXT("back on the car"));
    }
    return Result.mode;
}

void ASaBootstrapGameMode::DrawGarageCameraView(const sa::Vector3& Target, sa::FollowCameraState& Camera)
{
    // CCam::Process_Fixed (0x51D470) on the active camera: m_nDirectionWasLooking 3 and the
    // target as m_vecTargetCoorsForFudgeInter, which the transition reads.
    sa::ObbeCameraView View;
    View.fixedSource = GarageState->Camera.fixedModeSource;
    View.fixedUpOffset = GarageState->Camera.fixedModeUpOffset;
    sa::ProcessFixedCam(View, Target);
    Camera.directionWasLooking = 3;
    Camera.targetCoorsForFudgeInter = Target;
    sa::FollowCameraOutputs Raw;
    Raw.source = View.source;
    Raw.front = View.front;
    Raw.up = View.up;
    Raw.fov = View.fov;
    const sa::FollowCameraOutputs Out = BlendCamera(Raw, Camera, ActiveCameraView.front, true, Target);
    PushCameraPose(Out, Target, 1);
    // CCamera::Process's near plane (0x52B899) unless the transition's clamp set one.
    CameraCurrent.NearClip = Out.nearClipSet ? Out.nearClip : 0.3f;
}

void ASaBootstrapGameMode::StepGarageCameraOnFoot()
{
    if (!GarageState || !GarageState->bLoaded)
    {
        return;
    }
    FSaGarageState& State = *GarageState;
    if (State.Garages.IsPointInAGarageCameraZone(PedPhysics.matrix.position))
    {
        bool bSeen = false;
        State.Logged.Add(TEXT("cam"), &bSeen);
        if (!bSeen)
        {
            UE_LOG(LogSaGarages, Display, TEXT("Garages: not ported, the garage camera of a player on foot (CCamera::CamControl's ped branch)."));
        }
    }
    State.Camera.playerIsInGarage = false;
    State.Camera.garageFixedCamPositionSet = false;
    State.Camera.justCameOutOfGarage = false;
}
