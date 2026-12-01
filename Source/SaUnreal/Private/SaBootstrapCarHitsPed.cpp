#include "SaBootstrapGameMode.h"
#include "SaVehicle.h"
#include "CarHitsPed.h"
#include "PedVehicles.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaCarHitsPed, Log, All);

// A vehicle knocks a ped down (docs/notes/car-hits-ped.ru.md, ambient-ped-physics.ru.md): the
// collision event scan of CPedIntelligence::ProcessFirst, the vehicles' own collision passes
// against the peds and the vehicle CTaskSimpleGetUp looks at. The ped is the player's or an
// ambient one (FAmbientPedPhysics): each has its own CPedIntelligence and damage state.

// The vehicle as CPed::KillPedWithCar reads it. The status is the one the exe would have (see
// SyncPedVehicles): the driven player's car 0, the traffic STATUS_PHYSICS, anything else abandoned.
sa::CarHitVehicle ASaBootstrapGameMode::MakeCarHit(ASaVehicle* Car, const sa::VehiclePhysicsState& State,
    const sa::Matrix& Matrix, const sa::Vector3& MoveSpeed, const sa::Vector3& TurnSpeed) const
{
    const bool Driven = Car == Vehicle.Get() && PlayerInVehicle;
    const bool Traffic = !ScriptCars.Contains(Car) && Car != Vehicle.Get();
    sa::CarHitVehicle Hit;
    Hit.entity = Car->PedWorldEntity;
    Hit.matrix = Matrix;
    Hit.moveSpeed = MoveSpeed;
    Hit.turnSpeed = TurnSpeed;
    Hit.mass = State.mass;
    Hit.turnMass = State.turnMass;
    Hit.centreOfMass = State.centreOfMass;
    Hit.entityFlags = State.entityFlags;
    Hit.physicalFlags = State.physicalFlags;
    Hit.status = Driven ? 0 : Traffic ? 3 : 4;
    Hit.vehicleType = sa::PedVehicleTypeOf(State.kind);
    Hit.vehicleSubType = sa::PedVehicleSubTypeOf(State.kind);
    Hit.boxMin = State.collision.boxMin;
    Hit.boxMax = State.collision.boxMax;
    Hit.handlingModelFlags = State.handling.modelFlags;
    // The traffic has its drivers; the player's car has one while the player sits in it.
    Hit.hasDriver = Driven || Traffic;
    Hit.isPlayerVehicle = Driven;
    // CAutomobile::RemoveBonnetInPedCollision: an open bonnet past 0.4 of its range comes off
    // (ASaVehicle::Damage) as a flying object (SaBootstrapFlyingParts.cpp).
    Hit.bonnetWouldFly = Car && Car->BonnetWouldFly();
    return Hit;
}

sa::CarHitPed ASaBootstrapGameMode::MakeCarHitPed(sa::PedPhysicsState& Ped)
{
    FAmbientPedPhysics* Ambient = &Ped == &PedPhysics ? nullptr : FindAmbientPedPhysics(Ped);
    sa::CarHitPed Victim{Ped, Ambient ? Ambient->Intelligence : *PedIntelligence, Ambient ? Ambient->Damage : PedDamage};
    Victim.rand = [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); };
    Victim.timeInMilliseconds = Timer.State().timeInMilliseconds;
    if (Ped.contactEntity >= 0 && Collision.KindAt(Ped.contactEntity) == sa::CollisionWorld::EntityKind::Vehicle)
    {
        Victim.contactIsVehicle = true;
        Victim.contactVehicleType = PedPhysicsWorld->Vehicle(Ped.contactEntity).vehicleType;
    }
    return Victim;
}

void ASaBootstrapGameMode::ReportCarHit(sa::PedPhysicsState& Ped, const sa::CarHitVehicle& Hit,
    const sa::CarHitEffects& Effects, float Intensity, float HealthBefore, const TCHAR* Source)
{
    FAmbientPedPhysics* Ambient = &Ped == &PedPhysics ? nullptr : FindAmbientPedPhysics(Ped);
    // The vehicle: the traffic's, or the player's own (driven or rolling empty).
    const TWeakObjectPtr<ASaVehicle>* Car = PedVehicleEntities.Find(Hit.entity);
    if (Audio && Car && Car->IsValid())
    {
        // CPed::KillPedWithCar: m_vehicleAudio.AddAudioEvent of the vehicle (bug 40).
        for (const std::int32_t Event : Effects.vehicleAudio)
        {
            Audio->VehiclePedHitAudio(Car->Get(), Car->Get()->Physics().modelId, Hit.matrix.position, Event);
        }
    }
    if (!Effects.said.empty())
    {
        (Ambient ? Ambient->Damage : PedDamage).said = Effects.said.back();
    }
    if (Effects.events.empty())
    {
        return;
    }
    const sa::PedDamageEvent& Event = Effects.events.back();
    if (!Ambient)
    {
        UE_LOG(LogSaCarHitsPed, Display,
            TEXT("Ped: knocked down by vehicle %d (%s; speed %.3f %.3f, intensity %.1f): weapon %d, clip %d, health %.1f -> %.1f at %.2f, %.2f, %.2f."),
            Hit.entity, Source, Hit.moveSpeed.x, Hit.moveSpeed.y, Intensity, Event.weapon, Event.animId, HealthBefore,
            Ped.health, Ped.matrix.position.x, Ped.matrix.position.y, Ped.matrix.position.z);
        return;
    }
    const bool Players = Car && Car->Get() == Vehicle.Get();
    ++Streamed->AmbientPedsKnockedDown;
    UE_LOG(LogSaCarHitsPed, Display,
        TEXT("Ambient ped %d (model %d): knocked down by %s vehicle %d (%s; speed %.3f %.3f, intensity %.1f): weapon %d, clip %d, health %.1f -> %.1f at %.2f, %.2f, %.2f."),
        Ambient->PopulationId, Ambient->Model, Players ? TEXT("the player's") : TEXT("traffic"), Hit.entity, Source,
        Hit.moveSpeed.x, Hit.moveSpeed.y, Intensity, Event.weapon, Event.animId, HealthBefore, Ped.health,
        Ped.matrix.position.x, Ped.matrix.position.y, Ped.matrix.position.z);
}

// CPedIntelligence::ProcessFirst (0x6073A0) of a ped, called from CPed::ProcessControl:
// the collision event scanner on the record the last step left. Only its vehicle case is ported:
// a vehicle that touched the ped while moving knocks it down (CPed::KillPedWithCar), which hurts
// it, starts its fall and slows the vehicle.
void ASaBootstrapGameMode::PedProcessFirst(sa::PedPhysicsState& Ped)
{
    FAmbientPedPhysics* Ambient = &Ped == &PedPhysics ? nullptr : FindAmbientPedPhysics(Ped);
    sa::PedIntelligence* Intelligence = Ambient ? &Ambient->Intelligence : PedIntelligence.Get();
    if (!Intelligence || !PedPhysicsWorld || (!Ambient && &Ped != &PedPhysics))
    {
        return;
    }
    const std::int32_t Entity = Ped.damageEntity;
    ASaVehicle* Car = nullptr;
    if (Entity >= 0 && Collision.KindAt(Entity) == sa::CollisionWorld::EntityKind::Vehicle)
    {
        if (const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Entity))
        {
            Car = Found->Get();
        }
    }
    if (!Car)
    {
        // The object case (0x604F70): a light touch raises CEventObjectCollision (bug 247).
        if (Ambient && Entity >= 0 && Ped.damageIntensity != 0.f &&
            Collision.KindAt(Entity) == sa::CollisionWorld::EntityKind::Object)
        {
            QueueAmbientPedCollisionEvent(*Ambient, Ped, Entity, Ped.damageIntensity);
        }
        // The scan clears the flag whatever the ped touched (0x6052C4).
        Intelligence->alreadyHitByCar = false;
        return;
    }
    // The vehicle as the peds' world holds it for this frame (SyncPedVehicles).
    sa::PedPhysicsVehicle& Mirror = PedPhysicsWorld->Vehicle(Entity);
    sa::CarHitVehicle Hit = MakeCarHit(Car, Car->Physics(), Collision.BuildingAt(Entity).matrix, Mirror.moveSpeed,
        Mirror.turnSpeed);
    sa::CarHitPed Victim = MakeCarHitPed(Ped);
    sa::CarHitEffects Effects;
    const float Health = Ped.health;
    const float Intensity = Ped.damageIntensity;
    const sa::Vector3 Normal = Ped.lastCollisionImpactVelocity;
    sa::ScanVehicleCollisionEvent(Victim, Hit, Effects);
    // CEventVehicleCollision of a slow car (0x604ACA): the ped walks round it (bug 247).
    if (Ambient && Effects.vehicleCollisionEvents > 0)
    {
        QueueAmbientPedCollisionEvent(*Ambient, Ped, Entity, Intensity);
        Ambient->PendingVehicleCollision.impactNormal = Normal;
    }
    // CPhysical::ApplyForce on the vehicle: its next step starts from the slowed speeds
    // (ApplyPedVehicles).
    Mirror.moveSpeed = Hit.moveSpeed;
    Mirror.turnSpeed = Hit.turnSpeed;
    if (Effects.bonnetRemoved)
    {
        Car->RemoveBonnetInPedCollision(Effects);
    }
    ReportCarHit(Ped, Hit, Effects, Intensity, Health, TEXT("scan"));
}

// The tail of the vehicle's own collision pass (CPhysical::ProcessCollisionSectorList 0x54C5CC):
// CPed::KillPedWithCar on the ped it touched, with that ped's largest intensity of the pass.
void ASaBootstrapGameMode::PedHitByVehiclePass(ASaVehicle* Car, sa::VehiclePhysicsState& State, sa::PedPhysicsState& Ped,
    float Intensity)
{
    const bool Players = &Ped == &PedPhysics;
    if (!PedPhysicsWorld || !Car || (Players ? !PedIntelligence : !FindAmbientPedPhysics(Ped)))
    {
        return;
    }
    sa::CarHitVehicle Hit = MakeCarHit(Car, State, State.matrix, State.moveSpeed, State.turnSpeed);
    sa::CarHitPed Victim = MakeCarHitPed(Ped);
    sa::CarHitEffects Effects;
    const float Health = Ped.health;
    sa::KillPedWithCar(Victim, Hit, Intensity, false, Effects);
    State.moveSpeed = Hit.moveSpeed;
    State.turnSpeed = Hit.turnSpeed;
    if (Effects.bonnetRemoved)
    {
        Car->RemoveBonnetInPedCollision(Effects);
    }
    ReportCarHit(Ped, Hit, Effects, Intensity, Health, TEXT("pass"));
}

// Each car's physics world sees the peds' world (VehiclePhysicsWorld::pedWorld): its own passes
// then collide with every ped of the ped lists as CPhysical::ProcessCollisionSectorList walks
// them - the player's ped while it is on foot and the ambient peds.
void ASaBootstrapGameMode::SyncVehiclePed(ASaVehicle* Car)
{
    sa::VehiclePhysicsWorld* World = Car->PhysicsWorld();
    if (!World)
    {
        return;
    }
    Car->Physics().worldEntity = Car->PedWorldEntity;
    World->pedWorld = PedPhysicsWorld.Get();
    // The game's rand() for a burst tyre's wobble and sinking (sa CarTyres.h).
    World->random = &Random;
    // The other vehicles of the vehicle lists: the car collides with them in its own passes
    // (sa VehiclePhysicsVehicles, docs/notes/traffic-collide.ru.md).
    if (!World->vehicleAt)
    {
        World->vehicleAt = [this](std::int32_t Entity) -> sa::VehiclePhysicsState* {
            const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Entity);
            ASaVehicle* Other = Found ? Found->Get() : nullptr;
            return Other ? &Other->Physics() : nullptr;
        };
    }
    if (!World->pedHit)
    {
        World->pedHit = [this, Weak = TWeakObjectPtr<ASaVehicle>(Car)](sa::VehiclePhysicsState& State,
                                                                         sa::PedPhysicsState& Ped, float Intensity) {
            PedHitByVehiclePass(Weak.Get(), State, Ped, Intensity);
        };
    }
}

// CWorld::Process runs every moving entity's passes in one loop; here the vehicles step after
// the peds, so the peds a vehicle (or another ped) took out of their safe positions
// (CPhysical::UnsetIsInSafePosition) run their collision and shift passes again, each pass over
// all of them.
// CWorld::Process runs each collision pass over every moving entity; the cars of
// StepVehiclesJointly do so, but a vehicle that steps on its own (a ridden bike, a car stepped
// outside SimulationStep's vehicle stage) and was in a safe position after its step, then hit by
// another (CPhysical::UnsetIsInSafePosition moved it back), runs its passes again.
// The vehicle entities take the matrices of the steps first (CPhysical::RemoveAndAdd).
void ASaBootstrapGameMode::VehiclePassesAfterVehicles()
{
    const uint32 Frame = Timer.State().frameCounter;
    const auto Place = [this](ASaVehicle* Car) {
        Collision.MutableMatrix(Car->PedWorldEntity) = Car->Physics().matrix;
        Collision.RemoveAndAddVehicle(Car->PedWorldEntity);
    };
    for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : PedVehicleEntities)
    {
        if (ASaVehicle* Car = Pair.Value.Get(); Car && Car->LastStepFrame == Frame)
        {
            Place(Car);
        }
    }
    for (int32 Round = 0; Round < 3; ++Round)
    {
        bool Any = false;
        for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : PedVehicleEntities)
        {
            ASaVehicle* Car = Pair.Value.Get();
            if (!Car || Car->LastStepFrame != Frame || !Car->bSafeAfterStep || !Car->PhysicsWorld() ||
                (Car->Physics().entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) != 0)
            {
                continue;
            }
            Car->PhysicsWorld()->ProcessCollisionPasses(Car->Physics());
            Place(Car);
            // The step's pose again; a second SnapshotVisual made the last step's pose this
            // step's, so the drawn car (and the camera on it) stood still for a step and then
            // jumped: the shake while one car pushes another (bug 37).
            Car->ResnapshotVisual();
            ++VehicleRepasses;
            Any = true;
        }
        if (!Any)
        {
            break;
        }
    }
}

void ASaBootstrapGameMode::StepVehiclesJointly()
{
    std::vector<sa::VehiclePassEntry> Entries;
    Entries.reserve(JointVehicles.Num());
    for (const FJointVehicle& Joint : JointVehicles)
    {
        ASaVehicle* Car = Joint.Car.Get();
        if (Car && Car->PhysicsWorld())
        {
            Entries.push_back({Car->PhysicsWorld(), &Car->Physics()});
        }
    }
    sa::ProcessVehicleCollisionPasses(Entries);
    for (const FJointVehicle& Joint : JointVehicles)
    {
        if (ASaVehicle* Car = Joint.Car.Get())
        {
            if (Joint.bFinish)
            {
                Car->FinishStep();
            }
            else
            {
                // A car put off its rails this step: no ProcessControl and no PreRender physics ran.
                Car->bSafeAfterStep = (Car->Physics().entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) != 0;
            }
        }
    }
    JointVehicles.Reset();
    FinishVehicleStep();
    FinishTrafficStep();
    FinishParkedScriptBikes();
}

void ASaBootstrapGameMode::PedPassesAfterVehicles()
{
    if (!PedPhysicsWorld)
    {
        return;
    }
    VehiclePassesAfterVehicles();
    std::vector<sa::PedPhysicsState*> Moved;
    const auto Unsafe = [](const sa::PedPhysicsState& Ped) {
        return (Ped.entityFlags & sa::PedEntityFlag::kIsInSafePosition) == 0;
    };
    if (PedActor && !PedPhysicsWorld->PedRemoved() && PedSafeBeforeVehicles && Unsafe(PedPhysics))
    {
        Moved.push_back(&PedPhysics);
    }
    if (Streamed)
    {
        for (const TPair<int32, TUniquePtr<FStreamedState::FAmbientPed>>& Pair : Streamed->AmbientPeds)
        {
            FAmbientPedPhysics* Physics = Pair.Value->Physics.Get();
            if (Physics && Physics->bSafeAfterFrame && Unsafe(Physics->State))
            {
                Moved.push_back(&Physics->State);
            }
        }
    }
    if (Moved.empty())
    {
        return;
    }
    PedPhysicsWorld->timeStep = Timer.State().timeStep;
    PedPhysicsWorld->timeInMilliseconds = Timer.State().timeInMilliseconds;
    PedPhysicsWorld->fallDamage.clear();
    PedPhysicsWorld->ProcessCollisionPasses(Moved);
    // CPed::ProcessEntityCollision: the landings of these passes (a ped a car threw comes down).
    for (sa::PedPhysicsState* Ped : Moved)
    {
        if (Ped == &PedPhysics)
        {
            PedIntelligence->ReceiveLandingDamage(*PedJumpContext, PedDamage);
        }
        else if (FAmbientPedPhysics* Ambient = FindAmbientPedPhysics(*Ped))
        {
            Ambient->Intelligence.ReceiveLandingDamage(*Ambient->Context, Ambient->Damage);
        }
    }
    PedPhysicsWorld->fallDamage.clear();
}

// CTaskSimpleGetUp::StartAnim (0x67C7CA): the vehicle the ped ignores since it was knocked down,
// if it still lives (IsVehiclePointerValid), keeps the ped down while it stands on it.
void ASaBootstrapGameMode::SyncPedIgnoredVehicle(const sa::PedPhysicsState& Ped, sa::PedJumpContext& Context)
{
    sa::PedJumpInputs::IgnoredVehicle& Ignored = Context.in.ignoredVehicle;
    Ignored = {};
    const std::int32_t Entity = Ped.entityIgnoredCollision;
    if (Entity < 0 || Collision.KindAt(Entity) != sa::CollisionWorld::EntityKind::Vehicle)
    {
        return;
    }
    const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Entity);
    if (!Found || !Found->IsValid())
    {
        return;
    }
    const sa::PedPhysicsVehicle& Mirror = PedPhysicsWorld->Vehicle(Entity);
    const sa::CollisionWorld::Building& Placed = Collision.BuildingAt(Entity);
    Ignored.valid = true;
    Ignored.vehicleType = Mirror.vehicleType;
    Ignored.vehicleSubType = Mirror.vehicleSubType;
    Ignored.matrix = Placed.matrix;
    Ignored.model = &Collision.Model(Placed.model);
}
