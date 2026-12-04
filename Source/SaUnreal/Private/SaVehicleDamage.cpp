#include "SaVehicle.h"
#include "SaScenarioSequence.h"
#include "SaCheats.h"

#include "AudioSpeech.h"
#include "AudioVehicle.h"
#include "BmxLifecycle.h"
#include "Explosion.h"
#include "PedPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"

// Collision damage of an automobile on the model (docs/notes/car-damage.ru.md): the core's
// sa::CarDamage runs where CAutomobile::ProcessControl and PreRender run it, and what it asks
// of the model (SetComponentVisibility, the door and bouncing panel frames, the scorched
// lighting) is applied here. A part that comes off (SpawnFlyingComponent) leaves as a copy of its
// frame's meshes with its CObject for the game mode (FlyingParts, SaBootstrapFlyingParts.cpp).
// Particles and the audio are logged only; the explosion, the fires and the camera shake go to
// the game mode (WorldEvents, SaBootstrapExplosions.cpp).
DEFINE_LOG_CATEGORY_STATIC(LogSaVehicleDamage, Log, All);

namespace {

int32 DoorOfNode(int32 Node)
{
    switch (Node)
    {
    case sa::CarNode::kBonnet: return sa::CarDoorId::kBonnet;
    case sa::CarNode::kBoot: return sa::CarDoorId::kBoot;
    case sa::CarNode::kDoorLF: return sa::CarDoorId::kLeftFront;
    case sa::CarNode::kDoorRF: return sa::CarDoorId::kRightFront;
    case sa::CarNode::kDoorLR: return sa::CarDoorId::kLeftRear;
    case sa::CarNode::kDoorRR: return sa::CarDoorId::kRightRear;
    default: return INDEX_NONE;
    }
}

// A frame the damage code turned: a swinging door's rotation, or the two entries a bouncing
// panel writes (CBouncingPanel::ProcessPanel leaves the diagonal at 1).
bool Turned(const sa::Matrix& M)
{
    return M.right.x != 1.f || M.right.y != 0.f || M.right.z != 0.f || M.forward.x != 0.f || M.forward.y != 1.f ||
        M.forward.z != 0.f || M.up.x != 0.f || M.up.y != 0.f || M.up.z != 1.f;
}

// The holder of the flying parts' meshes (one actor a run, made when the first part comes off).
TSaPerRun<TWeakObjectPtr<AActor>> GFlyingPartsHolder;

AActor* FlyingPartsHolder(UWorld* World)
{
    AActor* Holder = GFlyingPartsHolder.Get().Get();
    if (!Holder && World)
    {
        Holder = World->SpawnActor<AActor>();
        if (Holder)
        {
            USceneComponent* Root = NewObject<USceneComponent>(Holder);
            Holder->SetRootComponent(Root);
            Root->RegisterComponent();
            GFlyingPartsHolder = Holder;
        }
    }
    return Holder;
}

TSaPerRun<uint16> GTempObjects;

sa::Vector3 Blend(const sa::Vector3& A, const sa::Vector3& B, float Alpha)
{
    const FVector V = FMath::Lerp(FVector(A.x, A.y, A.z), FVector(B.x, B.y, B.z), static_cast<double>(Alpha)).GetSafeNormal();
    return {static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z)};
}

}

uint16& SaFlyingTempObjects()
{
    return GTempObjects.Get();
}

bool ASaVehicle::ComponentLtm(int32 Node, sa::Matrix& Ltm) const
{
    // GetCurrentAtomicObjectCB: a mesh of the node's frame that is drawn now; RwFrameGetLTM: the
    // frame (its rest pose turned as the damage code left it) in the world.
    const FSaVehicleFrame* Frame = nullptr;
    for (int32 I = 0; I < FrameMeshes.Num() && !Frame; ++I)
    {
        const FSaVehicleFrame& Candidate = VehicleModel->Frames[FrameOfMesh[I]];
        if (Candidate.CarNode == Node && MeshDrawn(I))
        {
            Frame = &Candidate;
        }
    }
    if (!Frame || Node < 0 || Node >= sa::CarNode::kCount)
    {
        return false;
    }
    sa::Matrix Local = Frame->Rest;
    const sa::Matrix& Turn = Damage.nodes[Node].frame;
    if (Turned(Turn))
    {
        sa::Matrix Axes;
        Axes.right = Turn.right;
        Axes.forward = Turn.forward;
        Axes.up = Turn.up;
        sa::Matrix Rotated = sa::Multiply(Local, Axes);
        Rotated.position = Local.position;
        Local = Rotated;
    }
    const sa::Matrix& Car = State.matrix;
    Ltm.right = sa::Multiply3x3(Car, Local.right);
    Ltm.forward = sa::Multiply3x3(Car, Local.forward);
    Ltm.up = sa::Multiply3x3(Car, Local.up);
    const sa::Vector3 Offset = sa::Multiply3x3(Car, Local.position);
    Ltm.position = {Car.position.x + Offset.x, Car.position.y + Offset.y, Car.position.z + Offset.z};
    return true;
}

bool ASaVehicle::MeshDrawn(int32 I) const
{
    const UMeshComponent* Mesh = FrameMeshes[I];
    if (!Mesh || !Mesh->IsVisible())
    {
        return false;
    }
    const UProceduralMeshComponent* Procedural = Cast<UProceduralMeshComponent>(Mesh);
    if (!Procedural)
    {
        return true;
    }
    for (int32 Section = 0; Section < Procedural->GetNumSections(); ++Section)
    {
        if (Procedural->IsMeshSectionVisible(Section))
        {
            return true;
        }
    }
    return false;
}

void ASaVehicle::UpdateDamageCamera()
{
    // TheCamera's position, which SpawnFlyingComponent reads for the parts of a wreck in view.
    const APlayerController* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (Controller && Controller->PlayerCameraManager)
    {
        const FVector P = Controller->PlayerCameraManager->GetCameraLocation();
        DamageWorld.cameraPosition = {static_cast<float>(P.X / 100.0 + GtaOrigin.x), static_cast<float>(-P.Y / 100.0 + GtaOrigin.y),
            static_cast<float>(P.Z / 100.0 + GtaOrigin.z)};
    }
}

void ASaVehicle::TakeFlyingPart(const sa::CarDamageEvent& Event)
{
    if (Event.object < 0 || Event.object >= static_cast<int32>(DamageEvents.flying.size()))
    {
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: part %d comes off (flying component type %d: no object, as the exe's null)."),
            *VehicleModel->Name, Event.a, Event.b);
        return;
    }
    FFlyingPart Out;
    Out.Part = DamageEvents.flying[static_cast<std::size_t>(Event.object)];
    // RpAtomicClone of the frame's drawn atomic: copies of its drawn meshes, before
    // SetComponentVisibility hides the part on the car.
    AActor* Holder = FlyingPartsHolder(GetWorld());
    for (int32 I = 0; Holder && I < FrameMeshes.Num(); ++I)
    {
        if (VehicleModel->Frames[FrameOfMesh[I]].CarNode != Event.a || !MeshDrawn(I))
        {
            continue;
        }
        UMeshComponent* Copy = DuplicateObject<UMeshComponent>(FrameMeshes[I].Get(), Holder);
        if (!Copy)
        {
            continue;
        }
        Copy->SetupAttachment(Holder->GetRootComponent());
        Copy->RegisterComponent();
        Copy->SetWorldTransform(FrameMeshes[I]->GetComponentTransform());
        Out.Meshes.Add(Copy);
    }
    UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: part %d comes off as flying object model %d (type %d), speed %.3f, %.3f, %.3f, %d meshes."),
        *VehicleModel->Name, Event.a, Out.Part.object.modelId, Event.b, Out.Part.object.moveSpeed.x, Out.Part.object.moveSpeed.y,
        Out.Part.object.moveSpeed.z, Out.Meshes.Num());
    FlyingParts.Add(MoveTemp(Out));
}

void ASaVehicle::InitDamageWorld()
{
    DamageWorld.rand = [] { return static_cast<std::int32_t>(FMath::Rand()); };
    // CAutomobile::SpawnFlyingComponent: CObject::nNoTempObjects, the component's frame. The
    // port's objects do not collide with vehicles, so the overlap with this one (which would make
    // the object ignore it) is not tested.
    DamageWorld.tempObjects = &SaFlyingTempObjects();
    DamageWorld.componentFrame = [this](std::int32_t Node, sa::Matrix& Ltm) { return ComponentLtm(Node, Ltm); };
    DamageWorld.entity = [this](std::int32_t Id) {
        sa::CarDamager Entity;
        if (sa::IsPedPhysicsPed(Id))
        {
            Entity.type = 3;
            // Any ped of the peds' world: the player's or an ambient one.
            const sa::PedPhysicsState* Ped = World && World->pedWorld ? World->pedWorld->PedAt(Id) : nullptr;
            if (Ped)
            {
                Entity.standing = Ped->IsStanding();
                Entity.forward = Ped->matrix.forward;
                Entity.animMovingShiftY = Ped->animMovingShiftLocalY;
                Entity.mass = Ped->mass;
            }
        }
        else if (Id >= 0 && World)
        {
            // Another vehicle's model, driver and speed are not known here (vehicles do not
            // collide with each other yet).
            const auto Kind = World->World().KindAt(Id);
            Entity.type = Kind == sa::CollisionWorld::EntityKind::Object ? 4
                : Kind == sa::CollisionWorld::EntityKind::Vehicle ? 2 : 1;
        }
        return Entity;
    };
}

void ASaVehicle::InitDamage()
{
    bDamage = true;
    Damage = {};
    sa::InitCarDamage(State, Damage);
    Damage.id = -3; // kVehiclePhysicsVehicle: what this vehicle is called in its own records
    // CAutomobile::m_aCarNodes: the frames the damage code reads, with the model's damaged atomics.
    Damage.nodes[sa::CarNode::kWheelLF].present = true;
    for (const FSaVehicleFrame& Frame : VehicleModel->Frames)
    {
        if (Frame.CarNode == INDEX_NONE)
        {
            continue;
        }
        sa::CarDamageNode& Node = Damage.nodes[Frame.CarNode];
        Node.present = true;
        Node.frame = {};
        Node.frame.position = Frame.Rest.position;
        for (const FSaVehicleMesh& Mesh : Frame.Meshes)
        {
            Node.damageable = Node.damageable || Mesh.Damaged;
        }
    }
    InitDamageWorld();
    World->vehicleDamage = [this](sa::VehiclePhysicsState& Car) {
        // The virtual VehicleDamage: CPlane's (subtype 4) or CAutomobile's (helicopters too).
        if (Damage.subType == 4)
        {
            sa::PlaneVehicleDamage(Car, Damage, DamageWorld, DamageEvents);
        }
        else
        {
            sa::VehicleCollisionDamage(Car, Damage, DamageWorld, DamageEvents);
        }
    };
    World->carOnFire = [this](sa::VehiclePhysicsState& Car) {
        sa::ProcessCarOnFireAndExplode(Car, Damage, DamageWorld, DamageEvents);
    };
    for (std::size_t N = 0; N < Damage.nodes.size(); ++N)
    {
        DamageFramesPrevious[N] = DamageFramesCurrent[N] = Damage.nodes[N].frame;
    }
}

// A bike has no CAutomobile damage manager: CBike::ProcessControl calls the bike's own
// VehicleDamage (0x6B9A95), and CVehicle's constructor sets bCanBeDamaged (0x6D5FBC) for every
// vehicle. Without this the bike was never damaged and its rider never knocked off (bug 123).
void ASaVehicle::InitBikeDamage()
{
    State.vehicleFlags |= 0x200000u; // bCanBeDamaged
    InitDamageWorld();
    World->vehicleDamage = [this](sa::VehiclePhysicsState& Bike) {
        sa::BikeDamager Damager;
        if (Bike.damageEntity != -1)
        {
            Damager.type = static_cast<std::uint8_t>(DamageWorld.entity(Bike.damageEntity).type);
        }
        const float Health = Bike.health;
        const std::uint8_t Flags = Bike.bike.flags;
        const sa::BikeDamageResult Result = sa::BikeVehicleDamage(Bike, Damager, BikeDriver, BikePassenger, BikeWorld);
        if (Result.knockOff)
        {
            BikeKnockOff = Result;
        }
        if (Bike.health != Health)
        {
            UE_LOG(LogSaVehicleDamage, Display, TEXT("Bike %s: collision %.1f takes %.1f, health %.1f -> %.1f."),
                *VehicleModel->Name, Bike.damageIntensity, Health - Bike.health, Health, Bike.health);
        }
        if (Result.driverSays)
        {
            // 0x6B9145: the rider's CPed::Say(CTX_GLOBAL_CRASH_BIKE).
            sa::CarDamageEvent Say{};
            Say.kind = sa::CarDamageEvent::Kind::DriverSay;
            Say.a = sa::speech_context::kCrashBike;
            Say.f = 1.f;
            WorldEvents.Add(Say);
        }
        if (Result.caughtFire || Result.wantedLevelNoDrop)
        {
            static TSaPerRun<bool> bWarned;
            if (!bWarned)
            {
                bWarned = true;
                UE_LOG(LogSaVehicleDamage, Display,
                    TEXT("Bike %s: CBike::VehicleDamage asks for a burning bike (CBike::BlowUpCar) or a wanted level; neither is ported for bikes."),
                    *VehicleModel->Name);
            }
        }
        if ((Flags & 0x10) != 0 && (Bike.bike.flags & 0x10) == 0)
        {
            UE_LOG(LogSaVehicleDamage, Display, TEXT("Bike %s: knocked off its side stand."), *VehicleModel->Name);
        }
    };
}

void ASaVehicle::StepDamagedControl(const sa::VehicleFrameInput& In)
{
    sa::VehicleFrameInput Input = In;
    const bool Wrecked = State.status == 5;
    if (Wrecked)
    {
        // A wreck has no driver: the pad and the AI are dropped and the car holds its brakes
        // (the exe's STATUS_WRECKED branch of ProcessAI is not ported).
        Input.pad = {};
        Input.aiDriven = false;
        Input.driverLeaving = true;
    }
    DamageWorld.timeStep = Input.timeStep;
    DamageWorld.rate = Input.rate;
    UpdateDamageCamera();
    DamageWorld.timeInMilliseconds = Input.timeInMilliseconds;
    DamageWorld.frameCounter = Input.frameCounter;
    DamageWorld.percentageProgress = Input.percentageProgress;
    DamageWorld.playerPed = sa::kPedPhysicsPed;
    // FindPlayerVehicle: the car the player drives.
    DamageWorld.playerVehicle = State.status == 0 ? Damage.id : -1;
    DamageWorld.smashNBoom = SaCheatActive(GetWorld(), sa::cheat::SmashNBoom); // CCheat 0x969164
    // m_vehicleAudio.GetVehicleTypeForAudio (0x4F4F00): the driver's crash line by the vehicle type.
    DamageWorld.audioVehicleType = sa::VehicleTypeForAudio(sa::GetVehicleAudioSettings(State.modelId).typeForName);
    Damage.hasDriver = State.status == 0 || State.status == 3;
    Damage.manager.wheelStatus = State.wheelStatus;
    HealthBeforeStep = State.health;
    StatusBeforeStep = State.status;
    World->ProcessControl(State, Input);
}

void ASaVehicle::FinishDamagedStep()
{
    const float Health = HealthBeforeStep;
    const std::uint8_t Status = StatusBeforeStep;
    // CAutomobile::PreRender's doors and panels run once a drawn frame of the exe with no time
    // step in CDoor's damping, the wind under the bonnet and the panels' kicks: with sim-rate they
    // run once a 30 FPS frame with that frame's time step (docs/notes/sim-rate.ru.md), so a loose
    // bonnet swings and tears off at the speeds it does at 30 FPS.
    const sa::StepRate& Rate = DamageWorld.rate;
    if (Rate.Tick())
    {
        const float StepTime = DamageWorld.timeStep;
        if (Rate.scaled)
        {
            DamageWorld.timeStep = StepTime / Rate.frames;
        }
        sa::PreRenderCarDamage(State, Damage, DamageWorld, DamageEvents);
        DamageWorld.timeStep = StepTime;
        bDamageTicked = true;
    }
    State.wheelStatus = Damage.manager.wheelStatus;
    if (State.health != Health && State.health < Health - 1.f)
    {
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: health %.1f -> %.1f, engine %d, doors %d %d %d %d %d %d, panels %07x, lights %x."),
            *VehicleModel->Name, Health, State.health, Damage.manager.engineStatus, Damage.manager.doorStatus[0],
            Damage.manager.doorStatus[1], Damage.manager.doorStatus[2], Damage.manager.doorStatus[3],
            Damage.manager.doorStatus[4], Damage.manager.doorStatus[5], Damage.manager.panels, Damage.manager.lights);
    }
    if (State.status == 5 && Status != 5)
    {
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: blown up."), *VehicleModel->Name);
        bLightsApplied = false; // the scorched lighting at the next SetLights
    }
    ApplyDamageEvents();
}

void ASaVehicle::ApplyDamageEvents()
{
    using EKind = sa::CarDamageEvent::Kind;
    for (const sa::CarDamageEvent& Event : DamageEvents.list)
    {
        switch (Event.kind)
        {
        case EKind::ComponentVisibility:
            ShowDamageNode(Event.a, Event.b);
            break;
        case EKind::AllComponentsIntact:
            // HideAllComponentsAtomicCB(2): the damaged atomics hidden, every other one shown,
            // as BuildMeshes first set them (the hidden wheel included).
            for (int32 I = 0; I < FrameMeshes.Num(); ++I)
            {
                if (DamagedOfMesh[I] >= 0)
                {
                    FrameMeshes[I]->SetVisibility(DamagedOfMesh[I] == 0);
                    continue;
                }
                const FSaVehicleFrame& Frame = VehicleModel->Frames[FrameOfMesh[I]];
                UProceduralMeshComponent* Procedural = Cast<UProceduralMeshComponent>(FrameMeshes[I]);
                for (int32 Section = 0; Procedural && Section < Frame.Meshes.Num(); ++Section)
                {
                    Procedural->SetMeshSectionVisible(Section, !Frame.Meshes[Section].Damaged);
                }
            }
            break;
        case EKind::WheelHidden:
            for (int32 I = 0; I < FrameMeshes.Num(); ++I)
            {
                if (WheelOfMesh[I] == 0)
                {
                    FrameMeshes[I]->SetVisibility(false);
                }
            }
            break;
        case EKind::FlyingComponent:
            TakeFlyingPart(Event);
            break;
        case EKind::Explosion:
            UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: explosion type %d at %.2f, %.2f, %.2f."),
                *VehicleModel->Name, Event.b, Event.v.x, Event.v.y, Event.v.z);
            WorldEvents.Add(Event);
            break;
        case EKind::FireFxCreate:
            UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: engine on fire."), *VehicleModel->Name);
            bEngineFire = true;
            break;
        case EKind::FireFxKill:
            bEngineFire = false;
            break;
        case EKind::FireParticle:
            // The burning aircraft's fire particle (FxSystem_c::AddParticle): the particle
            // system is not ported; logged once.
            if (!bFireParticleLogged)
            {
                bFireParticleLogged = true;
                UE_LOG(LogSaVehicleDamage, Warning, TEXT("Vehicle %s: aircraft fire particles (g_fxMan fire AddParticle) are not drawn."),
                    *VehicleModel->Name);
            }
            break;
        case EKind::SmokeFxCreate:
            UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: smoke at %.2f, %.2f, %.2f (fire_med, not drawn)."),
                *VehicleModel->Name, Event.v.x, Event.v.y, Event.v.z);
            break;
        case EKind::OccupantHidden:
            // CPlane::BlowUpCar: bDontRender on the occupant (a = 0 the driver, 1..8 a passenger).
            WorldEvents.Add(Event);
            break;
        case EKind::StartFire:
        case EKind::CamShake:
        case EKind::KillPedsInVehicle:
        case EKind::DriverSay:
        case EKind::PassengerSay:
            WorldEvents.Add(Event);
            break;
        default:
            break;
        }
    }
    DamageEvents.list.clear();
    DamageEvents.flying.clear();
}

void ASaVehicle::ShowDamageNode(int32 Node, int32 Flag)
{
    // CVehicle::SetComponentVisibility: 0 hides the part, 2 shows its damaged atomic instead
    // of the intact one, 1 the intact one.
    for (int32 I = 0; I < FrameMeshes.Num(); ++I)
    {
        const FSaVehicleFrame& Frame = VehicleModel->Frames[FrameOfMesh[I]];
        if (Frame.CarNode != Node)
        {
            continue;
        }
        if (DamagedOfMesh[I] >= 0)
        {
            // A shared static mesh holds only the intact or only the damaged atomics.
            const bool Damaged = DamagedOfMesh[I] == 1;
            FrameMeshes[I]->SetVisibility(Flag == 0 ? false : Flag == 2 ? Damaged : !Damaged);
            continue;
        }
        UProceduralMeshComponent* Procedural = Cast<UProceduralMeshComponent>(FrameMeshes[I]);
        for (int32 Section = 0; Procedural && Section < Frame.Meshes.Num(); ++Section)
        {
            const bool Damaged = Frame.Meshes[Section].Damaged;
            Procedural->SetMeshSectionVisible(Section, Flag == 0 ? false : Flag == 2 ? Damaged : !Damaged);
        }
    }
}

bool ASaVehicle::CheatFix()
{
    if (State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx)
    {
        State.bike.blowUpTimer = 0.f;
        sa::FixBike(State);
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: fixed (CBike::Fix)."), *VehicleModel->Name);
        return true;
    }
    if (!bDamage)
    {
        return false;
    }
    Damage.burnTimer = 0.f;
    if (State.kind == sa::VehicleKind::Heli || State.kind == sa::VehicleKind::Plane)
    {
        // CHeli::Fix (0x6C4530), CPlane::Fix (0x6CABB0): the damage manager and bIsDamaged only.
        const bool bPlane = State.kind == sa::VehicleKind::Plane;
        bPlane ? sa::FixPlane(State, Damage) : sa::FixHeli(State, Damage);
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: fixed (%s)."), *VehicleModel->Name,
            bPlane ? TEXT("CPlane::Fix") : TEXT("CHeli::Fix"));
        return true;
    }
    sa::FixCar(State, Damage, DamageEvents);
    State.wheelStatus = Damage.manager.wheelStatus;
    for (std::size_t N = 0; N < Damage.nodes.size(); ++N)
    {
        // No blend from the swung door to the reset frame.
        DamageFramesPrevious[N] = DamageFramesCurrent[N] = Damage.nodes[N].frame;
    }
    ApplyDamageEvents();
    UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: fixed (CAutomobile::Fix), doors %d %d %d %d %d %d, panels %07x."),
        *VehicleModel->Name, Damage.manager.doorStatus[0], Damage.manager.doorStatus[1], Damage.manager.doorStatus[2],
        Damage.manager.doorStatus[3], Damage.manager.doorStatus[4], Damage.manager.doorStatus[5], Damage.manager.panels);
    return true;
}

void ASaVehicle::SnapshotDamage()
{
    if (!bDamage)
    {
        return;
    }
    // The frames move on the 30 FPS frames (FinishDamagedStep): drawn between the last two.
    if (!bDamageTicked)
    {
        ++DamageStepsSinceTick;
        return;
    }
    bDamageTicked = false;
    DamageStepsSinceTick = 0;
    for (std::size_t N = 0; N < Damage.nodes.size(); ++N)
    {
        DamageFramesPrevious[N] = DamageFramesCurrent[N];
        DamageFramesCurrent[N] = Damage.nodes[N].frame;
    }
}

bool ASaVehicle::DamageFrame(const FSaVehicleFrame& Frame, float Alpha, sa::Matrix& Local) const
{
    if (!bDamage || Frame.CarNode == INDEX_NONE)
    {
        return false;
    }
    bool bBouncing = false;
    for (const sa::CarBouncingPanel& Panel : Damage.panels)
    {
        bBouncing = bBouncing || Panel.frameId == Frame.CarNode;
    }
    if (DoorOfNode(Frame.CarNode) == INDEX_NONE && !bBouncing)
    {
        return false;
    }
    const sa::Matrix& A = DamageFramesPrevious[Frame.CarNode];
    const sa::Matrix& B = DamageFramesCurrent[Frame.CarNode];
    if (!Turned(A) && !Turned(B))
    {
        return false;
    }
    // Between two 30 FPS frames: the steps since the last one and this step's share.
    const sa::StepRate& Rate = DamageWorld.rate;
    if (Rate.scaled)
    {
        Alpha = FMath::Clamp((static_cast<float>(DamageStepsSinceTick) + Alpha) * Rate.frames, 0.f, 1.f);
    }
    // The frame's rotation as CAutomobile::ProcessSwingingDoor or CBouncingPanel::ProcessPanel
    // left it, between the two steps.
    sa::Matrix Turn;
    Turn.right = Blend(A.right, B.right, Alpha);
    Turn.forward = Blend(A.forward, B.forward, Alpha);
    Turn.up = Blend(A.up, B.up, Alpha);
    sa::Matrix Rotated = sa::Multiply(Local, Turn);
    Rotated.position = Local.position;
    Local = Rotated;
    return true;
}

bool ASaVehicle::BonnetWouldFly() const
{
    if (!bDamage || !Damage.nodes[sa::CarNode::kBonnet].present)
    {
        return false;
    }
    const std::uint32_t Status = Damage.manager.GetDoorStatus(sa::CarDoorId::kBonnet);
    const sa::CarDoor& Bonnet = Damage.doors[sa::CarDoorId::kBonnet];
    return (Status == 1 || Status == 3) && Bonnet.openAngle * 0.4f < Bonnet.angle;
}

void ASaVehicle::RemoveBonnetInPedCollision(const sa::CarHitEffects& Effects)
{
    if (!bDamage)
    {
        return;
    }
    const std::int32_t Index = sa::RemoveBonnetInPedCollision(State, Damage, DamageWorld, DamageEvents);
    if (Index == -2)
    {
        return;
    }
    if (Index >= 0)
    {
        // CPed::KillPedWithCar (0x5F0D85): the thrown bonnet's speed and turn.
        sa::FlyingComponent& Bonnet = DamageEvents.flying[static_cast<std::size_t>(Index)];
        Bonnet.object.moveSpeed = Effects.bonnetMoveSpeed;
        sa::ApplyFlyingComponentTurnForce(Bonnet, Effects.bonnetTurnForce, Effects.bonnetTurnPoint);
    }
    ApplyDamageEvents();
}

void ASaVehicle::TestDoorDamage(int32 Door, int32 Status)
{
    if (!bDamage || Door < 0 || Door >= 6)
    {
        return;
    }
    // A bashed and swinging door (3) was bashed (2) first: the damaged atomic is shown then.
    const int32 Target = FMath::Clamp(Status, 0, 4);
    if (Target == 3)
    {
        Damage.manager.SetDoorStatus(Door, 2);
        sa::SetDoorDamage(State, Damage, Door, true, DamageWorld, DamageEvents);
    }
    Damage.manager.SetDoorStatus(Door, static_cast<std::uint32_t>(Target));
    sa::SetDoorDamage(State, Damage, Door, true, DamageWorld, DamageEvents);
    ApplyDamageEvents();
    UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: door %d set to damage state %d."), *VehicleModel->Name, Door,
        Damage.manager.GetDoorStatus(Door));
}

void ASaVehicle::StepPlayerUpsideDown(sa::PlayerUpsideDownState& Player, uint32 FrameCounter)
{
    // m_nVehicleType: every CAutomobile (the monster truck, the quad, helis and planes too) 0,
    // a boat 5, a bike or a BMX 9.
    const bool Bike = State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx;
    sa::CarDamageState Plain;
    sa::CarDamageState& Target = bDamage ? Damage : Plain;
    if (!bDamage)
    {
        Plain.manager.engineStatus = PlainEngineStatus;
    }
    Target.vehicleType = Bike ? 9 : State.kind == sa::VehicleKind::Boat ? 5 : 0;
    const float Health = State.health;
    sa::ProcessPlayerUpsideDown(Player, FrameCounter, &State, &Target);
    if (!bDamage)
    {
        PlainEngineStatus = Plain.manager.engineStatus;
    }
    if (State.health != Health)
    {
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: on its roof (count %u), health %.1f -> %.1f, engine %d."),
            *VehicleModel->Name, Player.timesUpsideDownInARow, Health, State.health, Target.manager.engineStatus);
    }
}

bool ASaVehicle::InflictDamage(const sa::VehicleDamager& Damager, int32 Culprit, int32 Weapon, float Amount,
    const sa::Vector3& Coords)
{
    // CVehicle::InflictDamage (sa::InflictVehicleDamage) on the vehicle's own fields.
    const bool Bike = State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx;
    sa::DamageVehicle Target;
    Target.id = PedWorldEntity;
    Target.status = State.status == 5 ? 5 : GameStatus;
    Target.physicalFlags = State.physicalFlags;
    Target.canBeDamaged = (State.vehicleFlags & 0x200000) != 0;
    Target.lawEnforcer = (State.vehicleFlags & 1) != 0;
    // CVehicle::CVehicle sets bPetrolTankIsWeakPoint (+0x42E bit 6).
    Target.petrolTankIsWeakPoint = true;
    Target.vehicleType = Bike ? 9 : State.kind == sa::VehicleKind::Boat ? 5 : 0;
    Target.subType = State.kind == sa::VehicleKind::Bmx ? 10 : Bike ? 9 : State.kind == sa::VehicleKind::Boat ? 5
        : State.IsQuad() ? 2 : 0;
    Target.modelId = static_cast<std::int16_t>(State.modelId);
    Target.appearance = Bike ? 2 : 1;
    Target.hasDriver = bHasDriver;
    Target.health = State.health;
    Target.matrix = State.matrix;
    Target.engineStatus = bDamage ? static_cast<std::uint8_t>(Damage.manager.engineStatus) : PlainEngineStatus;
    Target.lastWeaponDamageType = Damage.lastWeaponDamageType;
    Target.lastDamageEntity = Damage.lastDamageEntity;
    Target.bombTimer = Damage.bombTimer;
    Target.whoDetonatedMe = Damage.whoDetonatedMe;
    Target.explosionVictim = Damage.explosionVictim;
    if (const sa::Vector3* Cap = VehicleModel->Dummies.Find(TEXT("petrolcap")))
    {
        Target.gasCap = *Cap;
    }
    sa::VehicleDamageWorld DamageRules;
    DamageRules.rand = [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); };
    // CVehicle::FindTyreNearestPoint (0x6D7BC0): a bike is m_nVehicleType 9 (a BMX is 10).
    const bool bBikeType = State.kind == sa::VehicleKind::Bike;
    DamageRules.nearestTyre = [this, bBikeType](float X, float Y) { return sa::FindTyreNearestPoint(State.matrix, bBikeType, X, Y); };
    sa::VehicleDamageEvents Events;
    const float Before = State.health;
    sa::InflictVehicleDamage(Target, Damager, Weapon, Amount, Coords, DamageRules, Events);
    State.health = Target.health;
    // 0x6D7D8F: a ped's bullets burst the tyre nearest to the hit (BurstTyre, SaVehicleTyres.cpp).
    for (const auto& [Piece, bEffect] : Events.tyreBursts)
    {
        if (World && World->random)
        {
            BurstTyre(static_cast<uint8>(Piece), bEffect, *World->random);
        }
        else
        {
            UE_LOG(LogSaVehicleDamage, Warning, TEXT("Vehicle %s: a tyre burst without the game's rand (no SyncVehiclePed); skipped."),
                *VehicleModel->Name);
        }
    }
    if (bDamage)
    {
        Damage.manager.engineStatus = Target.engineStatus;
        Damage.lastWeaponDamageType = Target.lastWeaponDamageType;
        Damage.lastDamageEntity = Target.lastDamageEntity;
        Damage.bombTimer = Target.bombTimer;
        Damage.whoDetonatedMe = Target.whoDetonatedMe;
        // The entity blamed for the fire is the damager as the game mode names it.
        if (Events.engineStatusSet)
        {
            Damage.explosionVictim = Culprit;
        }
    }
    else
    {
        PlainEngineStatus = Target.engineStatus;
    }
    if (Weapon != 0x25 || Events.blownUp || Events.engineStatusSet)
    {
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: weapon %d takes %.1f, health %.1f -> %.1f%s%s."),
            *VehicleModel->Name, Weapon, Amount, Before, State.health,
            Events.engineStatusSet ? TEXT(", the engine burns") : TEXT(""), Events.blownUp ? TEXT(", BlowUpCar") : TEXT(""));
    }
    if (Events.blownUp)
    {
        BlowUp(Culprit, false);
    }
    return Events.blownUp;
}

void ASaVehicle::BlowUp(int32 Culprit, bool bHideExplosion)
{
    if (State.kind == sa::VehicleKind::Bmx)
    {
        sa::BlowUpBmx(Culprit, bHideExplosion);
        return;
    }
    if (State.status == 5)
    {
        return; // the host's guard against blowing a wreck up again
    }
    if (bDamage)
    {
        // The virtual BlowUpCar: CHeli and CPlane first give a vehicle that is not the player's the
        // crash-and-burn mission (not ported: it keeps flying with health 0).
        UpdateDamageCamera();
        sa::BlowUpVehicle(State, Damage, Culprit, bHideExplosion, DamageWorld, DamageEvents);
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: %s."), *VehicleModel->Name,
            State.status == 5 ? TEXT("blown up") : TEXT("crash-and-burn mission (not ported)"));
        bLightsApplied = false;
        ApplyDamageEvents();
        return;
    }
    if (State.kind == sa::VehicleKind::Bike)
    {
        // CBike::BlowUpCar (0x6BEA10).
        sa::BikeBlowUp Bike;
        Bike.moveSpeed = State.moveSpeed;
        Bike.status = State.status;
        Bike.physicalFlags = State.physicalFlags;
        Bike.vehicleFlags = State.vehicleFlags;
        Bike.health = State.health;
        if (!sa::BlowUpBike(Bike))
        {
            return;
        }
        State.moveSpeed = Bike.moveSpeed;
        State.status = Bike.status;
        State.physicalFlags = Bike.physicalFlags;
        State.vehicleFlags = Bike.vehicleFlags;
        State.health = Bike.health;
        UE_LOG(LogSaVehicleDamage, Display, TEXT("Vehicle %s: blown up."), *VehicleModel->Name);
        bLightsApplied = false;
        sa::CarDamageEvent Shake;
        Shake.kind = sa::CarDamageEvent::Kind::CamShake;
        Shake.f = 0.4f;
        Shake.v = State.matrix.position;
        WorldEvents.Add(Shake);
        sa::CarDamageEvent Kill;
        Kill.kind = sa::CarDamageEvent::Kind::KillPedsInVehicle;
        WorldEvents.Add(Kill);
        sa::CarDamageEvent Blast;
        Blast.kind = sa::CarDamageEvent::Kind::Explosion;
        Blast.a = Culprit;
        Blast.b = sa::explosion_type::Car;
        Blast.f = bHideExplosion ? 1.f : 0.f;
        Blast.v = State.matrix.position;
        WorldEvents.Add(Blast);
        return;
    }
    UE_LOG(LogSaVehicleDamage, Warning, TEXT("Vehicle %s: BlowUpCar of this vehicle type is not ported."), *VehicleModel->Name);
}
