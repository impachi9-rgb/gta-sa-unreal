// Ambient peds getting round a car in their way (docs/notes/ped-avoidance.ru.md): the
// CVehiclePotentialCollisionScanner of a walking ped (sa::ScanForVehiclePotentialCollision), the
// CEventPotentialWalkIntoVehicle it raises and the CTaskComplexWalkRoundCar that answers it, whose
// route the ped follows corner by corner before its wander goes on.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "PedHeading.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SaVehicle.h"
#include "WeatherFx.h"

#include <algorithm>
#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaPedAvoidance, Log, All);

namespace
{
// tHandlingData::m_bIsBig: model flag bit 3 (handling.cfg, IS_BIG).
constexpr std::uint32_t kHandlingIsBig = 0x8;
// CTaskComplexFollowPointRoute's CTaskSimpleGoToPoint: a point is reached within 0.5 m.
constexpr float kRoutePointRadius = 0.5f;
// The wander's walk (SaBootstrapAmbientPeds.cpp): 1.25 m/s.
constexpr float kWalkSpeed = 1.25f;
// CTaskSimpleAchieveHeading's tolerance: 0.1 rad for the walk round a car (0x658497), 0.2 for an
// object (WalkRoundObject::heading).
constexpr float kWalkRoundCarHeadingTolerance = 0.1f;
constexpr float kWalkRoundObjectHeadingTolerance = 0.2f;
// eMoveState of a walking ped (PEDMOVE_WALK) and ePedState's dying and dead (CPed::IsAlive).
constexpr std::int32_t kMoveWalk = 4;
constexpr std::int32_t kPedStateDie = 54, kPedStateDead = 55;
// The ped scanner's range: CEntityScanner's own range and timer are not ported (see the note);
// the 16 nearest peds of the ped world within it are taken at each step.
constexpr float kPedScanRange = 15.f;
// Ped ids in the route's line answers, apart from the collision world's entities.
constexpr std::int32_t kPedHitIdBase = 1 << 24;

// CVehicle::m_nVehicleSubClass of the port's vehicle kinds.
std::int32_t SubClassOf(sa::VehicleKind Kind)
{
    switch (Kind)
    {
    case sa::VehicleKind::Bike: return 9;
    case sa::VehicleKind::Bmx: return 10;
    case sa::VehicleKind::Boat: return 5;
    case sa::VehicleKind::Heli: return 3;
    case sa::VehicleKind::Plane: return 4;
    default: return 0;
    }
}

bool WalkTowards(const sa::Vector3& From, const sa::Vector3& To, float StepSeconds, float& WalkX, float& WalkY, float& Heading)
{
    const float Dx = To.x - From.x, Dy = To.y - From.y;
    const float Length = std::sqrt(Dx * Dx + Dy * Dy);
    if (!(Length > 0.f))
    {
        return false;
    }
    const float Move = std::min(kWalkSpeed * StepSeconds, Length);
    WalkX = Dx / Length * Move;
    WalkY = Dy / Length * Move;
    Heading = std::atan2(-Dx, Dy);
    return true;
}
}

// The nearest car of the ped's vehicle scanner (+0x120): CEntityScanner's range and its own
// timer are not ported, the nearest car of the ped world is taken at each scan.
static ASaVehicle* NearestPedCar(const TMap<int32, TWeakObjectPtr<ASaVehicle>>& Cars, const sa::Vector3& P)
{
    ASaVehicle* Nearest = nullptr;
    float Best = TNumericLimits<float>::Max();
    for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : Cars)
    {
        ASaVehicle* Car = Pair.Value.Get();
        if (!Car || Car->PedWorldEntity == INDEX_NONE)
        {
            continue;
        }
        const sa::Vector3& C = Car->Physics().matrix.position;
        const float D = (C.x - P.x) * (C.x - P.x) + (C.y - P.y) * (C.y - P.y) + (C.z - P.z) * (C.z - P.z);
        if (D < Best)
        {
            Best = D;
            Nearest = Car;
        }
    }
    return Nearest;
}

sa::pedgeometry::LineHit ASaBootstrapGameMode::PedLineOfSight(const sa::Vector3& Start, const sa::Vector3& End,
    std::int32_t CarId, const sa::PedPhysicsState* Self)
{
    // CWorld::ProcessLineOfSight(start, end, buildings, vehicles, peds, objects): the
    // collision world's lists, then the peds' collision spheres, the nearest hit wins.
    sa::pedgeometry::LineHit Hit;
    sa::CollisionWorld::Query Lists;
    Lists.buildings = Lists.vehicles = Lists.objects = true;
    sa::ColPoint Point;
    std::int32_t HitEntity = -1;
    float Nearest = 2.f;
    const float Lx = End.x - Start.x, Ly = End.y - Start.y, Lz = End.z - Start.z;
    const float LengthSq = Lx * Lx + Ly * Ly + Lz * Lz;
    if (Collision.ProcessLineOfSight(Start, End, Point, HitEntity, Lists))
    {
        const float Px = Point.point.x - Start.x, Py = Point.point.y - Start.y, Pz = Point.point.z - Start.z;
        Nearest = LengthSq > 0.f ? std::sqrt((Px * Px + Py * Py + Pz * Pz) / LengthSq) : 0.f;
        Hit.hit = true;
        Hit.id = HitEntity;
        Hit.selfOrEntity = HitEntity == CarId;
        if (HitEntity >= 0)
        {
            Hit.boundRadius = Collision.Model(Collision.BuildingAt(HitEntity).model).sphereRadius;
        }
    }
    const sa::ColModel& PedCol = PedPhysicsWorld->PedColModel();
    for (sa::PedPhysicsState* Other : PedPhysicsWorld->Peds())
    {
        if (!Other || Other == Self)
        {
            continue;
        }
        for (const sa::ColSphere& Sphere : PedCol.spheres)
        {
            sa::ColSphere World = Sphere;
            World.centre = sa::TransformPoint(Other->matrix, Sphere.centre);
            sa::ColPoint PedPoint;
            float Touch = Nearest;
            if (sa::ProcessLineSphere({Start, End}, World, PedPoint, Touch) && Touch < Nearest)
            {
                Nearest = Touch;
                Hit.hit = true;
                Hit.selfOrEntity = false;
                Hit.id = kPedHitIdBase + Other->worldId;
                Hit.ped = true;
                Hit.moveState = Other->moveState;
                Hit.forward = Other->matrix.forward;
                Hit.boundRadius = PedCol.sphereRadius;
            }
        }
    }
    return Hit;
}

void ASaBootstrapGameMode::ScanAmbientPedForCars(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    const sa::PedWander& Wander)
{
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    if (Physics.WalkRound || !Physics.CarScanner.Due(Now))
    {
        return;
    }
    const sa::Vector3& P = Physics.State.matrix.position;
    ASaVehicle* Car = NearestPedCar(PedVehicleEntities, P);
    if (!Car)
    {
        return;
    }
    const std::int32_t CarId = Car->PedWorldEntity;
    sa::pedgeometry::Entity Entity;
    Entity.matrix = Car->Physics().matrix;
    Entity.model = &Collision.Model(Collision.BuildingAt(CarId).model);
    const std::int32_t SubClass = SubClassOf(Car->Physics().kind);
    // CPed::bHasJustLeftCar is not set for a wandering ped.
    if (!sa::ScanForVehiclePotentialCollision(P, false, Wander.target, Entity, SubClass))
    {
        return;
    }
    // CEventPotentialWalkIntoVehicle(car, PEDMOVE_WALK): GetMoveStateFromGoToTask of the wander's
    // CTaskSimpleGoToPoint. The event group, the priorities against other events and the
    // CTaskComplexWander's own abort are not ported: the event is handled at once.
    sa::WalkIntoVehicleQuery Query;
    Query.alive = !Physics.bDead;
    Query.goToTarget = Wander.target;
    Query.carSubClass = SubClass;
    if (!sa::WalkIntoVehicleAffectsPed(Query, P, Entity))
    {
        return;
    }
    // CEventHandler::ComputeVehiclePotentialPassiveCollisionResponse (0x4B96D0).
    StartAmbientPedWalkRoundCar(Physics, Ped, Car, Query.eventMoveState, 0, Wander.target, TEXT("in the way"));
}

// CTaskComplexWalkRoundCar(moveState, the go-to's target, car, going for the door, direction): its
// first subtask, or nothing when there is no route.
bool ASaBootstrapGameMode::StartAmbientPedWalkRoundCar(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    ASaVehicle* Car, std::int32_t MoveState, std::int32_t ForceDirection, const sa::Vector3& Target, const TCHAR* Why)
{
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const std::int32_t CarId = Car->PedWorldEntity;
    sa::pedgeometry::Entity Entity;
    Entity.matrix = Car->Physics().matrix;
    Entity.model = &Collision.Model(Collision.BuildingAt(CarId).model);
    const sa::Vector3& P = Physics.State.matrix.position;
    TUniquePtr<sa::WalkRoundCar> Task = MakeUnique<sa::WalkRoundCar>();
    Task->moveState = MoveState;
    Task->target = Target;
    Task->vehicle = CarId;
    Task->forceDirection = ForceDirection;
    const bool bBig = Car->Physics().kind == sa::VehicleKind::Plane ||
        (Car->Physics().kind == sa::VehicleKind::Automobile && (Car->Handling().modelFlags & kHandlingIsBig) != 0);
    const sa::Matrix& M = Physics.State.matrix;
    const sa::WalkRoundCar::SubTask Sub = Task->CreateFirstSubTask(P, M.forward, Entity, bBig, Now,
        [this, CarId, &Physics](const sa::Vector3& Start, const sa::Vector3& End) {
            return PedLineOfSight(Start, End, CarId, &Physics.State);
        });
    UE_LOG(LogSaPedAvoidance, Display,
        TEXT("Ambient ped %d (model %d): walks round car %d%s at %.2f, %.2f: %d corners on side %d, %s (%s)."), Ped.id,
        Ped.model, CarId, bBig ? TEXT(" (big)") : TEXT(""), P.x, P.y, Task->route.count, Task->routeSide,
        Sub == sa::WalkRoundCar::SubTask::None ? TEXT("no route") :
        Sub == sa::WalkRoundCar::SubTask::AchieveHeading ? TEXT("turning first") : TEXT("straight onto the route"), Why);
    if (Sub == sa::WalkRoundCar::SubTask::None)
    {
        return false;
    }
    ++Streamed->WalkRoundsStarted;
    Physics.WalkRound = MoveTemp(Task);
    Physics.WalkRoundPoint = 0;
    return true;
}

bool ASaBootstrapGameMode::StepAmbientPedWalkRound(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, float StepSeconds,
    float& WalkX, float& WalkY)
{
    sa::WalkRoundCar& Task = *Physics.WalkRound;
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Task.vehicle);
    const ASaVehicle* Car = Found ? Found->Get() : nullptr;
    const auto End = [&](const TCHAR* Why) {
        UE_LOG(LogSaPedAvoidance, Display, TEXT("Ambient ped %d (model %d): walk round car %d ends (%s) at %.2f, %.2f."),
            Ped.id, Ped.model, Task.vehicle, Why, Physics.State.matrix.position.x, Physics.State.matrix.position.y);
        Physics.WalkRound.Reset();
        return false;
    };
    // CTaskComplexWalkRoundCar::ControlSubTask: the car moved or turned, or the route ran out of time.
    if (!Task.ControlSubTask(Car ? &Car->Physics().matrix : nullptr, Now))
    {
        ++Streamed->WalkRoundsAborted;
        return End(TEXT("the car moved or the time ran out"));
    }
    float Heading = Physics.State.currentRotation;
    if (Task.subTask == sa::WalkRoundCar::SubTask::AchieveHeading)
    {
        // CTaskSimpleStandStill, then CTaskSimpleAchieveHeading(heading, 1.0, 0.1) (0x668060): the
        // ped stands and turns at its stats' rate (TurnAmbientPedHeading, bug 320) until the heading
        // is within 0.1 rad. Standing, it is no go-to: a car it touches meanwhile starts nothing.
        Physics.State.aimingRotation = Task.heading;
        WalkX = WalkY = 0.f;
        if (!sa::HeadingAchieved(Task.heading, Physics.State.currentRotation, kWalkRoundCarHeadingTolerance))
        {
            return false;
        }
        Physics.State.aimingRotation = Physics.State.currentRotation;
        // CreateNextSubTask: the route.
        Task.subTask = sa::WalkRoundCar::SubTask::FollowRoute;
        Physics.WalkRoundPoint = 0;
        WalkX = WalkY = 0.f;
        return false;
    }
    // CTaskComplexFollowPointRoute: point by point.
    const sa::Vector3& P = Physics.State.matrix.position;
    while (Physics.WalkRoundPoint < Task.route.count)
    {
        const sa::Vector3& Point = Task.route.points[static_cast<size_t>(Physics.WalkRoundPoint)];
        const float Dx = Point.x - P.x, Dy = Point.y - P.y;
        if (Dx * Dx + Dy * Dy > kRoutePointRadius * kRoutePointRadius)
        {
            break;
        }
        ++Physics.WalkRoundPoint;
    }
    if (Physics.WalkRoundPoint >= Task.route.count)
    {
        ++Streamed->WalkRoundsDone;
        return End(TEXT("route walked"));
    }
    const sa::Vector3& Point = Task.route.points[static_cast<size_t>(Physics.WalkRoundPoint)];
    if (!WalkTowards(P, Point, StepSeconds, WalkX, WalkY, Heading))
    {
        return false;
    }
    Physics.State.aimingRotation = Heading;
    return true;
}

// What the ped scanner and the avoid task read of another ped of the ped world. Its simplest
// active task is a go-to when it walks (an ambient ped's wander or walk round, not the player).
sa::AvoidPed ASaBootstrapGameMode::AvoidPedOf(const sa::PedPhysicsState& Other) const
{
    sa::AvoidPed P;
    // The scanner's handle is the ped world's slot: worldIds are negative (kPedPhysicsPed,
    // PedPhysicsPedId) and the core reads a negative id as an empty slot (bug 303).
    P.id = sa::PedPhysicsPedSlot(Other.worldId);
    P.position = Other.matrix.position;
    P.forward = Other.matrix.forward;
    P.moveSpeed = Other.moveSpeed;
    P.alive = Other.pedState != kPedStateDie && Other.pedState != kPedStateDead;
    P.usesCollision = true;
    P.goingTo = Other.pedType > 1 && Other.moveState == kMoveWalk;
    // CPedGroups::AreInSameGroup: ambient peds are in no group.
    P.sameGroup = false;
    return P;
}

// CPedIntelligence's ped scanner (+0x130): the 16 nearest other peds, nearest first.
sa::AvoidPedList ASaBootstrapGameMode::AmbientPedScanner(const sa::PedPhysicsState& Self) const
{
    TArray<TPair<float, const sa::PedPhysicsState*>, TInlineAllocator<32>> Near;
    const sa::Vector3& P = Self.matrix.position;
    for (const sa::PedPhysicsState* Other : PedPhysicsWorld->Peds())
    {
        if (!Other || Other == &Self)
        {
            continue;
        }
        const sa::Vector3& O = Other->matrix.position;
        const float D = (O.x - P.x) * (O.x - P.x) + (O.y - P.y) * (O.y - P.y) + (O.z - P.z) * (O.z - P.z);
        if (D < kPedScanRange * kPedScanRange)
        {
            Near.Emplace(D, Other);
        }
    }
    Near.Sort([](const TPair<float, const sa::PedPhysicsState*>& A, const TPair<float, const sa::PedPhysicsState*>& B) {
        return A.Key < B.Key;
    });
    sa::AvoidPedList List;
    for (int32 I = 0; I < Near.Num() && I < 16; ++I)
    {
        List[static_cast<size_t>(I)] = AvoidPedOf(*Near[I].Value);
    }
    return List;
}

void ASaBootstrapGameMode::ScanAmbientPedForPeds(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    const sa::PedWander& Wander)
{
    if (Physics.AvoidPed || Physics.WalkRound || !PedPhysicsWorld)
    {
        return;
    }
    const sa::PedPhysicsState& State = Physics.State;
    const sa::AvoidPedList Scanner = AmbientPedScanner(State);
    sa::AvoidSelf Self;
    Self.position = State.matrix.position;
    Self.forward = State.matrix.forward;
    Self.moveSpeed = State.moveSpeed;
    Self.goingTo = true;                     // the wander's CTaskSimpleGoToPoint
    Self.moveState = kMoveWalk;
    Self.goToTarget = Wander.target;
    ++Streamed->AvoidPedScans;
    Streamed->AvoidPedScansNear += Scanner[0].id != -1 ? 1 : 0;
    // +0x170, the scanner's closest entity: set when any ped is in the list.
    const std::int32_t Slot = sa::ScanForPedPotentialCollision(Self, Scanner, Scanner[0].id != -1);
    if (Slot < 0)
    {
        return;
    }
    ++Streamed->AvoidPedEvents;
    const sa::AvoidPed& Other = Scanner[static_cast<size_t>(Slot)];
    // CEventPotentialWalkIntoPed(other, target, PEDMOVE_WALK). The event group, the priorities
    // against other events and the decision maker are not ported: the response is task 917 at once.
    sa::WalkIntoPedQuery Query;
    Query.alive = !Physics.bDead;
    Query.eventMoveState = kMoveWalk;
    if (!sa::WalkIntoPedAffectsPed(Query))
    {
        return;
    }
    // CEventHandler::ComputePotentialPedCollideResponse (0x4C2610).
    TUniquePtr<sa::AvoidOtherPedWhileWandering> Task = MakeUnique<sa::AvoidOtherPedWhileWandering>(
        Other.id, Wander.target, sa::AvoidOtherPedMoveState(true, Query.eventMoveState));
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const sa::AvoidOtherPedWhileWandering::SubTask Sub = Task->CreateFirstSubTask(Self.position, &Other, Scanner, Now);
    if (Sub == sa::AvoidOtherPedWhileWandering::SubTask::None)
    {
        return;
    }
    UE_LOG(LogSaPedAvoidance, Verbose, TEXT("Ambient ped %d (model %d): avoids ped %d at %.2f, %.2f by %.2f, %.2f."),
        Ped.id, Ped.model, Other.id, Self.position.x, Self.position.y, Task->detour.x, Task->detour.y);
    ++Streamed->AvoidPedsStarted;
    Physics.AvoidPed = MoveTemp(Task);
}

bool ASaBootstrapGameMode::StepAmbientPedAvoidPed(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, float StepSeconds,
    float& WalkX, float& WalkY)
{
    sa::AvoidOtherPedWhileWandering& Task = *Physics.AvoidPed;
    sa::PedPhysicsState& State = Physics.State;
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const sa::AvoidPedList Scanner = AmbientPedScanner(State);
    // The avoided ped: gone when it left the ped world (CEntity::RegisterReference clears it).
    const sa::AvoidPed* Avoided = nullptr;
    sa::AvoidPed Found;
    for (const sa::PedPhysicsState* Other : PedPhysicsWorld->Peds())
    {
        if (Other && sa::PedPhysicsPedSlot(Other->worldId) == Task.avoided)
        {
            Found = AvoidPedOf(*Other);
            Avoided = &Found;
            break;
        }
    }
    sa::AvoidSelf Self;
    Self.position = State.matrix.position;
    Self.forward = State.matrix.forward;
    Self.moveSpeed = State.moveSpeed;
    Self.goingTo = Task.subTask == sa::AvoidOtherPedWhileWandering::SubTask::GoToPoint;
    Self.moveState = Task.moveState;
    const auto End = [&](bool bDone) {
        ++(bDone ? Streamed->AvoidPedsDone : Streamed->AvoidPedsQuit);
        Physics.AvoidPed.Reset();
        return false;
    };
    using Control = sa::AvoidOtherPedWhileWandering::Control;
    // ControlSubTask's SetUpIK (0x66A850), after its first checks: the look 2 m past the target
    // when the way turns away from the ped's forward (SaBootstrapIkLookAt.cpp). Not blocked by
    // the player test or the parent task: an ambient ped wanders under CTaskComplexWander.
    if (Avoided && !Task.wantsToQuit)
    {
        const bool bOnScreen = Streamed->bHasInputs && Streamed->LastInputs.camera.IsSphereVisible(Self.position, 1.0f);
        if (const std::optional<sa::Vector3> LookPoint =
                Task.SetUpIk(Self.position, Self.forward, !bOnScreen || AmbientPedIkBusy(Ped.id)))
        {
            // g_ikChainMan.LookAt("TaskAvoidOthPed", ped, null, 5000, -1, point, false, 0.25, 500, 3, false).
            sa::IkLookAtInfo Look;
            Look.duration = 5000;
            Look.offset = *LookPoint;
            Look.speed = 0.25f;
            Look.blendDuration = 500;
            AmbientPedLookAtRequest(Ped, TEXT("TaskAvoidOthPed"), Look, 3);
        }
    }
    const Control C = Task.ControlSubTask(Self, Avoided, Scanner, Physics.StaticCounter.anotherCounter, Now,
        sa::weatherfx::RandomInt(Random, 0, 2000));
    if (C == Control::Quit)
    {
        return End(false);
    }
    if (C == Control::StandStill)
    {
        Physics.AvoidStandUntil = Now + Task.standStillMs;
    }
    if (Task.subTask == sa::AvoidOtherPedWhileWandering::SubTask::StandStill)
    {
        if (Now < Physics.AvoidStandUntil)
        {
            return false;
        }
        // CreateNextSubTask: the detour again, or the end.
        if (Task.CreateNextSubTask(Self.position, Avoided, Scanner, Now) == sa::AvoidOtherPedWhileWandering::SubTask::None)
        {
            return End(false);
        }
    }
    // CTaskSimpleGoToPoint to the detour (radius 0.5 m, the height ignored), at the wander's walk.
    const float Dx = Task.detour.x - State.matrix.position.x, Dy = Task.detour.y - State.matrix.position.y;
    if (Dx * Dx + Dy * Dy <= 0.25f)
    {
        Task.CreateNextSubTask(Self.position, Avoided, Scanner, Now);
        return End(true);
    }
    float Heading = State.currentRotation;
    if (!WalkTowards(State.matrix.position, Task.detour, StepSeconds, WalkX, WalkY, Heading))
    {
        return false;
    }
    State.aimingRotation = Heading;
    return true;
}

// CObjectScanner::ScanForObjectsInRange (0x5FFF30, CEntityScanner::ScanForEntitiesInRange 0x5FFA20):
// the nearest object of the repeat sectors round the ped within the scanner's range (the larger of
// CPedIntelligence +0xBC and +0xC0; the ambient peds' 15 m is taken, as for the ped scanner).
std::int32_t ASaBootstrapGameMode::NearestPedObject(const sa::Vector3& P)
{
    const float Range = kPedScanRange;
    const int32 X0 = FMath::Clamp(sa::CollisionWorld::SectorX(P.x - Range), 0, 119);
    const int32 X1 = FMath::Clamp(sa::CollisionWorld::SectorX(P.x + Range), 0, 119);
    const int32 Y0 = FMath::Clamp(sa::CollisionWorld::SectorY(P.y - Range), 0, 119);
    const int32 Y1 = FMath::Clamp(sa::CollisionWorld::SectorY(P.y + Range), 0, 119);
    std::int32_t Nearest = -1;
    float Best = Range * Range;
    TSet<int32> Seen;
    for (int32 Y = Y0; Y <= Y1; ++Y)
    {
        for (int32 X = X0; X <= X1; ++X)
        {
            for (const std::int32_t Entity : Collision.RepeatSectorObjects(X, Y))
            {
                bool bSeen = false;
                Seen.Add(Entity, &bSeen);
                if (bSeen)
                {
                    continue;
                }
                const sa::Vector3& O = Collision.BuildingAt(Entity).matrix.position;
                const float D = (O.y - P.y) * (O.y - P.y) + (O.x - P.x) * (O.x - P.x) + (O.z - P.z) * (O.z - P.z);
                if (D < Best)
                {
                    Best = D;
                    Nearest = Entity;
                }
            }
        }
    }
    return Nearest;
}

// What the object scanner, the events and the task read of a CObject of the collision world.
bool ASaBootstrapGameMode::PedObjectTarget(std::int32_t Entity, sa::WalkRoundObjectTarget& Out)
{
    if (Entity < 0 || Collision.KindAt(Entity) != sa::CollisionWorld::EntityKind::Object)
    {
        return false;
    }
    const sa::CollisionWorld::Building& Placed = Collision.BuildingAt(Entity);
    Out.entity.matrix = Placed.matrix;
    Out.entity.model = &Collision.Model(Placed.model);
    Out.entity.object = true;
    Out.usesCollision = Placed.usesCollision;
    if (PedPhysicsWorld)
    {
        const sa::PedPhysicsObject& Object = PedPhysicsWorld->Object(Entity);
        Out.objectFlags = Object.objectFlags;
        Out.physicalFlags = Object.physicalFlags;
        Out.usesCollision = Out.usesCollision && (Object.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0;
    }
    // A smashed object (ObjectDamage) stands for CObject::bIsBroken.
    if (HiddenObjects.Contains(Entity))
    {
        Out.objectFlags |= sa::objectflag::Broken;
    }
    return true;
}

void ASaBootstrapGameMode::ScanAmbientPedForObjects(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    const sa::PedWander& Wander)
{
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    if (Physics.WalkRound || Physics.WalkRoundObject || Physics.AvoidPed || !Physics.ObjectScanner.Due(Now))
    {
        return;
    }
    const sa::Vector3& P = Physics.State.matrix.position;
    const std::int32_t ObjectId = NearestPedObject(P);
    sa::WalkRoundObjectTarget Object;
    if (!PedObjectTarget(ObjectId, Object))
    {
        return;
    }
    // The wander's CTaskSimpleGoToPoint walks (PEDMOVE_WALK): CObjectPotentialCollisionScanner (0x606890).
    if (!sa::ScanForObjectPotentialCollision(P, Wander.target, Object,
            Collision.Model(Collision.BuildingAt(ObjectId).model)))
    {
        return;
    }
    // CEventPotentialWalkIntoObject(object, PEDMOVE_WALK); the event group and the priorities against
    // other events are not ported: the event is handled at once.
    sa::WalkIntoObjectQuery Query;
    Query.alive = !Physics.bDead;
    Query.eventMoveState = kMoveWalk;
    if (!sa::WalkIntoObjectAffectsPed(Query, Object) ||
        !sa::ObjectPassiveCollisionStartsWalkRound(true, Query.eventMoveState, true, false))
    {
        return;
    }
    StartAmbientPedWalkRoundObject(Physics, Ped, ObjectId, Query.eventMoveState, Wander.target, TEXT("in the way"));
}

// CTaskComplexWalkRoundObject(moveState, the go-to's target, object) (0x655020) and its first subtask.
bool ASaBootstrapGameMode::StartAmbientPedWalkRoundObject(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    std::int32_t ObjectId, std::int32_t MoveState, const sa::Vector3& Target, const TCHAR* Why)
{
    sa::WalkRoundObjectTarget Object;
    if (!PedObjectTarget(ObjectId, Object))
    {
        return false;
    }
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const sa::Matrix& M = Physics.State.matrix;
    TUniquePtr<sa::WalkRoundObject> Task = MakeUnique<sa::WalkRoundObject>(MoveState, Target, ObjectId);
    const sa::WalkRoundObject::SubTask Sub = Task->CreateFirstSubTask(M.position, M.forward, &Object.entity, Now,
        [this, ObjectId, &Physics](const sa::Vector3& Start, const sa::Vector3& End) {
            return PedLineOfSight(Start, End, ObjectId, &Physics.State);
        });
    UE_LOG(LogSaPedAvoidance, Display,
        TEXT("Ambient ped %d (model %d): walks round object %d at %.2f, %.2f: %d corners, %s (%s)."), Ped.id, Ped.model,
        ObjectId, M.position.x, M.position.y, Task->route.count,
        Sub == sa::WalkRoundObject::SubTask::None ? TEXT("no route") :
        Sub == sa::WalkRoundObject::SubTask::AchieveHeading ? TEXT("turning first") : TEXT("straight onto the route"), Why);
    if (Sub == sa::WalkRoundObject::SubTask::None)
    {
        return false;
    }
    ++Streamed->WalkRoundObjectsStarted;
    Physics.WalkRound.Reset();
    Physics.AvoidPed.Reset();
    Physics.WalkRoundObject = MoveTemp(Task);
    Physics.WalkRoundObjectPoint = 0;
    return true;
}

bool ASaBootstrapGameMode::StepAmbientPedWalkRoundObject(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    float StepSeconds, float& WalkX, float& WalkY)
{
    using Sub = sa::WalkRoundObject::SubTask;
    sa::WalkRoundObject& Task = *Physics.WalkRoundObject;
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const sa::Vector3 P = Physics.State.matrix.position;
    sa::WalkRoundObjectTarget Object;
    const sa::pedgeometry::Entity* Entity = PedObjectTarget(Task.object, Object) ? &Object.entity : nullptr;
    const std::int32_t ObjectId = Task.object;
    const auto End = [&](bool bDone, const TCHAR* Why) {
        ++(bDone ? Streamed->WalkRoundObjectsDone : Streamed->WalkRoundObjectsAborted);
        UE_LOG(LogSaPedAvoidance, Display, TEXT("Ambient ped %d (model %d): walk round object %d ends (%s) at %.2f, %.2f."),
            Ped.id, Ped.model, ObjectId, Why, P.x, P.y);
        Physics.WalkRoundObject.Reset();
        return false;
    };
    // ControlSubTask (0x6575F0): the object gone, moved or turned, the route out of time or the ped
    // stuck put the ped to CTaskSimpleStandStill(500), after which the task ends.
    if (Task.ControlSubTask(Entity ? &Entity->matrix : nullptr, Physics.StaticCounter.anotherCounter, Now))
    {
        Physics.WalkRoundObjectStandUntil = Now + Task.standStillMs;
    }
    const auto Next = [&] {
        Task.CreateNextSubTask(P, Entity);
        Physics.WalkRoundObjectPoint = 0;
    };
    float Heading = Physics.State.currentRotation;
    switch (Task.subTask)
    {
    case Sub::StandStill:
        if (Now < Physics.WalkRoundObjectStandUntil)
        {
            return false;
        }
        Next();
        return Task.subTask == Sub::None ? End(false, TEXT("the object moved, the time ran out or the ped was stuck")) : false;
    case Sub::AchieveHeading:
        // CTaskSimpleAchieveHeading(heading, 1.0, 0.2) (0x668060): the ped stands and turns at its
        // stats' rate until the heading is within 0.2 rad (bug 320), as for the walk round a car.
        Physics.State.aimingRotation = Task.heading;
        if (!sa::HeadingAchieved(Task.heading, Physics.State.currentRotation, kWalkRoundObjectHeadingTolerance))
        {
            return false;
        }
        Physics.State.aimingRotation = Physics.State.currentRotation;
        Next();
        return Task.subTask == Sub::None ? End(false, TEXT("no route after turning")) : false;
    case Sub::GoToPointAndStandStill:
    {
        // CTaskComplexGoToPointAndStandStill(4, point, 0.5, 2.0): its stand still at the point is not
        // played; the route follows once the point is reached.
        const float Dx = Task.goToPoint.x - P.x, Dy = Task.goToPoint.y - P.y;
        if (Dx * Dx + Dy * Dy <= kRoutePointRadius * kRoutePointRadius)
        {
            Next();
            return Task.subTask == Sub::None ? End(true, TEXT("point reached")) : false;
        }
        if (!WalkTowards(P, Task.goToPoint, StepSeconds, WalkX, WalkY, Heading))
        {
            return false;
        }
        Physics.State.aimingRotation = Heading;
        return true;
    }
    case Sub::FollowRoute:
    {
        while (Physics.WalkRoundObjectPoint < Task.route.count)
        {
            const sa::Vector3& Point = Task.route.points[static_cast<size_t>(Physics.WalkRoundObjectPoint)];
            const float Dx = Point.x - P.x, Dy = Point.y - P.y;
            if (Dx * Dx + Dy * Dy > kRoutePointRadius * kRoutePointRadius)
            {
                break;
            }
            ++Physics.WalkRoundObjectPoint;
        }
        if (Physics.WalkRoundObjectPoint >= Task.route.count)
        {
            Next();
            return End(true, TEXT("route walked"));
        }
        if (!WalkTowards(P, Task.route.points[static_cast<size_t>(Physics.WalkRoundObjectPoint)], StepSeconds, WalkX, WalkY,
                Heading))
        {
            return false;
        }
        Physics.State.aimingRotation = Heading;
        return true;
    }
    default:
        return End(false, TEXT("no subtask"));
    }
}

// The car and object cases of CCollisionEventScanner::ScanForCollisionEvents for an ambient ped
// (called from PedProcessFirst): a slow car raises CEventVehicleCollision (0x604ACA), a light touch
// of an object CEventObjectCollision (0x6050C9); the wander's next step answers them.
void ASaBootstrapGameMode::QueueAmbientPedCollisionEvent(FAmbientPedPhysics& Physics, const sa::PedPhysicsState& Ped,
    std::int32_t Entity, float Intensity)
{
    const bool bObject = Collision.KindAt(Entity) == sa::CollisionWorld::EntityKind::Object;
    if (bObject)
    {
        sa::ObjectCollisionTouch Touch;
        Touch.damageIntensity = Intensity;
        Touch.impactNormal = Ped.lastCollisionImpactVelocity;
        Touch.animMovingShiftX = Ped.animMovingShiftX;
        Touch.animMovingShiftY = Ped.animMovingShiftY;
        Touch.mass = Ped.mass;
        Touch.standing = Ped.IsStanding();
        Touch.objectStatic = PedPhysicsWorld &&
            (PedPhysicsWorld->Object(Entity).entityFlags &
                (sa::PedEntityFlag::kIsStatic | sa::PedEntityFlag::kIsStaticWaitingForCollision)) != 0;
        Touch.objectIsContact = Ped.contactEntity == Entity;
        if (!sa::ObjectCollisionIsLight(Touch))
        {
            static bool bLogged = false;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogSaPedAvoidance, Display,
                    TEXT("CCollisionEventScanner: the damage of a heavy object hitting a ped (0x605036) is not ported."));
            }
            return;
        }
    }
    Physics.PendingCollisionEntity = Entity;
    Physics.bPendingObjectCollision = bObject;
    Physics.PendingVehicleCollision = {};
    Physics.PendingVehicleCollision.damageIntensity = Intensity;
    Physics.PendingVehicleCollision.impactNormal = Ped.lastCollisionImpactVelocity;
    // GetMoveStateFromGoToTask (0x601D70): the wander's go-to walks, else PEDMOVE_STILL.
    Physics.PendingVehicleCollision.moveState = Ped.moveState == kMoveWalk ? kMoveWalk : sa::pedmove::Still;
}

void ASaBootstrapGameMode::AnswerAmbientPedCollisionEvent(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    const sa::PedWander& Wander)
{
    const std::int32_t Entity = Physics.PendingCollisionEntity;
    const bool bObject = Physics.bPendingObjectCollision;
    const sa::VehicleCollisionEvent Event = Physics.PendingVehicleCollision;
    Physics.PendingCollisionEntity = -1;
    if (Entity < 0 || Physics.bDead || Physics.WalkRoundObject || Physics.AvoidPed)
    {
        return;
    }
    const sa::PedPhysicsState& State = Physics.State;
    // The simplest task: the wander's go-to while the ped walks.
    const bool bGoTo = State.moveState == kMoveWalk;
    if (bObject)
    {
        // CEventObjectCollision::AffectsPed (0x4ACE30) and ComputeObjectCollisionResponse (0x4B92B0).
        sa::WalkRoundObjectTarget Object;
        if (!PedObjectTarget(Entity, Object) ||
            !sa::ObjectCollisionAffectsPed(false, true, Object.physicalFlags, false, true) ||
            !sa::ObjectCollisionStartsWalkRound(bGoTo, Event.moveState, true))
        {
            return;
        }
        if (StartAmbientPedWalkRoundObject(Physics, Ped, Entity, Event.moveState, Wander.target, TEXT("touched")))
        {
            ++Streamed->CollisionWalkRounds;
        }
        return;
    }
    const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Entity);
    ASaVehicle* Car = Found ? Found->Get() : nullptr;
    if (!Car || !PedPhysicsWorld)
    {
        return;
    }
    sa::pedgeometry::Entity CarEntity;
    CarEntity.matrix = Car->Physics().matrix;
    CarEntity.model = &Collision.Model(Collision.BuildingAt(Entity).model);
    // CEventVehicleCollision::AffectsPed (0x4B2EE0); m_nVehicleType 5 is a boat.
    sa::VehicleCollisionQuery Query;
    Query.alive = true;
    Query.vehicleType = Car->Physics().kind == sa::VehicleKind::Boat ? 5u : 0u;
    Query.pedForward = State.matrix.forward;
    Query.simplestIsGoTo = bGoTo;
    Query.goToTarget = Wander.target;
    if (Physics.WalkRound)
    {
        Query.activeTaskType = sa::tasktype::WalkRoundCar;
        Query.activeTaskOnVehicle = Physics.WalkRound->vehicle == Entity;
    }
    if (!sa::VehicleCollisionAffectsPed(Event, Query, State.matrix.position, CarEntity))
    {
        return;
    }
    // CEventHandler::ComputeVehicleCollisionResponse (0x4BD6A0). CanPedJumpObstacle (0x5F1B00) is
    // not ported: it is asked only of a ped standing on the car, and answers false here.
    sa::VehicleCollisionPed Responder;
    Responder.vehicleMoveSpeed = PedPhysicsWorld->Vehicle(Entity).moveSpeed;
    Responder.simplestIsGoTo = bGoTo;
    Responder.standingOnVehicle = State.standingOnEntity == Entity;
    Responder.headingCurrent = State.currentRotation;
    Responder.headingGoal = State.aimingRotation;
    Responder.ignoresVehicle = State.entityIgnoredCollision == Entity;
    const sa::VehicleCollisionResponse Response = sa::ComputeVehicleCollisionResponse(Event, Responder);
    if (Response.kind == sa::VehicleCollisionResponse::Kind::WalkRoundCar)
    {
        if (StartAmbientPedWalkRoundCar(Physics, Ped, Car, Response.moveState, Response.forceDirection, Wander.target,
                TEXT("touched")))
        {
            ++Streamed->CollisionWalkRounds;
        }
        return;
    }
    if (Response.kind != sa::VehicleCollisionResponse::Kind::None)
    {
        static bool bLogged = false;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaPedAvoidance, Display,
                TEXT("CEventVehicleCollision: the evasive step, CTaskComplexHitPedWithCar and the jump onto the car are not ported for ambient peds (response %d)."),
                static_cast<int32>(Response.kind));
        }
    }
}

// CTaskComplexWander::ScanForBlockedNodes (0x674560) from its ControlSubTask: the closest ped of the
// ped scanner and the closest car of the vehicle scanner (the nearest of the ped world).
void ASaBootstrapGameMode::ScanAmbientPedWanderNodes(FAmbientPedPhysics& Physics, sa::PedWander& Wander)
{
    if (!PedPhysicsWorld)
    {
        return;
    }
    const sa::PedPhysicsState& State = Physics.State;
    sa::WanderBlocker PedBlocker, CarBlocker;
    const sa::WanderBlocker* ClosestPed = nullptr;
    const sa::WanderBlocker* ClosestCar = nullptr;
    const sa::AvoidPedList Scanner = AmbientPedScanner(State);
    if (Scanner[0].id != -1)
    {
        PedBlocker.position = Scanner[0].position;
        PedBlocker.boundRadius = PedPhysicsWorld->PedColModel().sphereRadius;
        ClosestPed = &PedBlocker;
    }
    if (ASaVehicle* Car = NearestPedCar(PedVehicleEntities, State.matrix.position))
    {
        CarBlocker.position = Car->Physics().matrix.position;
        CarBlocker.boundRadius = Collision.Model(Collision.BuildingAt(Car->PedWorldEntity).model).sphereRadius;
        ClosestCar = &CarBlocker;
    }
    if (Wander.ScanForBlockedNodes(Streamed->Paths, State.matrix.position, ClosestPed, ClosestCar))
    {
        ++Streamed->WanderNodesBlocked;
        UE_LOG(LogSaPedAvoidance, Verbose, TEXT("Ambient ped %d: its next node is blocked%s."), State.worldId,
            Wander.allNodesBlocked ? TEXT(", and the one after it: it scratches its head first") : TEXT(""));
    }
}

// -SaTestCrowd=x,y,count: wandering peds on a ring round x, y, of the loaded ped models in turn.
void ASaBootstrapGameMode::SpawnTestCrowd()
{
    FString Text;
    if (Streamed->bTestCrowdSpawned || !PedPhysicsWorld || !FParse::Value(SaCommandLine(), TEXT("SaTestCrowd="), Text, false))
    {
        return;
    }
    TArray<FString> Parts;
    Text.ParseIntoArray(Parts, TEXT(","));
    if (Parts.Num() != 3)
    {
        Streamed->bTestCrowdSpawned = true;
        UE_LOG(LogSaPedAvoidance, Warning, TEXT("-SaTestCrowd needs x,y,count."));
        return;
    }
    TArray<int32> Models;
    for (const TPair<int32, TStrongObjectPtr<USkeletalMesh>>& Mesh : Streamed->PedMeshes)
    {
        if (Mesh.Value.IsValid() && Streamed->PopGroups.Model(Mesh.Key))
        {
            Models.Add(Mesh.Key);
        }
    }
    if (Models.IsEmpty())
    {
        return; // the ped models are not in yet
    }
    const float X = FCString::Atof(*Parts[0]), Y = FCString::Atof(*Parts[1]);
    const int32 Count = FMath::Clamp(FCString::Atoi(*Parts[2]), 0, 60);
    int32 Spawned = 0;
    for (int32 I = 0; I < Count; ++I)
    {
        // Two rings, 4 and 6 m out (clear of a car in the middle).
        const float Angle = 2.f * PI * static_cast<float>(I) / static_cast<float>(FMath::Max(Count, 1)) + (I % 2) * 0.3f;
        const float Radius = (I % 2) ? 6.f : 4.f;
        const float Px = X + Radius * std::cos(Angle), Py = Y + Radius * std::sin(Angle);
        bool GroundFound = false;
        const float Ground = Collision.FindGroundZFor3DCoord({Px, Py, GtaOrigin.z + 50.f}, &GroundFound);
        if (!GroundFound)
        {
            return; // the collision there is not in yet; tried again next step
        }
        const int32 ModelId = Models[I % Models.Num()];
        const sa::PopulationModel* Info = Streamed->PopGroups.Model(ModelId);
        sa::PopulationPed Ped;
        Ped.id = -2000 - I;
        Ped.model = ModelId;
        Ped.pedType = Info->pedType;
        Ped.position = {Px, Py, Ground + 1.f};
        Ped.heading = Angle + PI; // facing the middle
        Streamed->PedPopulation.Peds().push_back(Ped);
        if (AActor* Actor = SpawnAmbientPed(Ped, Streamed->PedMeshes[ModelId].Get()))
        {
            if (sa::PopulationModel* Model = Streamed->PopGroups.Model(Ped.model))
            {
                ++Model->references;
            }
            Streamed->PopulationActors.Add(Ped.id, Actor);
            StepAmbientPed(Ped, false, 0.f);
            // CPed's CAEPedSpeechAudioEntity::Initialise (0x4E68D0) with the model's next voice.
            if (Audio)
            {
                if (sa::AudioPedVoice* Voice = Streamed->PedVoices.Find(Ped.model))
                {
                    Audio->AddPedSpeech(Ped.id, *Voice, Ped.pedType, Ped.position);
                }
            }
            ++Spawned;
        }
        else
        {
            Streamed->PedPopulation.Peds().pop_back();
        }
    }
    Streamed->bTestCrowdSpawned = true;
    UE_LOG(LogSaPedAvoidance, Display, TEXT("Test crowd: %d wandering peds round %.1f, %.1f."), Spawned, X, Y);
}
