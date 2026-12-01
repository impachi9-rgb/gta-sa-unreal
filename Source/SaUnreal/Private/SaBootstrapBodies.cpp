// Bodies (bugs 61, 62): the bloody footprints a ped leaves after stepping in a dead ped's pool
// (docs/notes/blood.ru.md, "Кровавые следы"), and a shot at a ped sitting in a traffic car with
// that ped's death in the seat (docs/notes/vehicle-occupant-shot.ru.md).
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "DamageEvent.h"
#include "RemoveBodyPart.h"
#include "SaVehicle.h"
#include "TrafficOccupants.h"

#include <algorithm>
#include <cmath>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaBodies, Log, All);

sa::Vector3 SaPedBonePosition(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M,
    int32 Bone);

namespace
{
constexpr int32 kBoneLeftFoot = 43;  // BONE_L_FOOT
constexpr int32 kBoneRightFoot = 53; // BONE_R_FOOT
constexpr int32 kBoneHead = 5;       // BONE_HEAD (PED_NODE_HEAD's tag)
constexpr std::int32_t kAnimCarDeadLhs = 0xBB, kAnimCarDeadRhs = 0xBC;
constexpr std::uint8_t kPedStateDead = 0x37;
}

// --- Bloody footprints ---------------------------------------------------------------------------

void ASaBootstrapGameMode::PedFootLanded(sa::PedPhysicsState& Ped, const sa::AnimBlendClump& Clump,
    const TArray<int32>& FrameParent, std::int32_t FootEvent, const TCHAR* Who)
{
    if (FootEvent == 0)
    {
        return;
    }
    // CPed::DoFootLanded(leftFoot = the 0x36 event): the drawn ped (bCalledPreRender, not off screen).
    const bool bLeft = FootEvent == 0x36;
    const bool bBloody = (Ped.pedFlags[0] & sa::PedFlag::kDoBloodyFootprints) != 0;
    const sa::Vector3 Bone = SaPedBonePosition(Clump, FrameParent, Ped.matrix, bLeft ? kBoneLeftFoot : kBoneRightFoot);
    sa::BloodyFootprint(Ped, Bone, true, true, BloodPermanentShadows, Timer.State().timeInMilliseconds);
    if (bBloody)
    {
        UE_LOG(LogSaBodies, Display, TEXT("Footprints: %s left a bloody %s footprint at %.2f, %.2f, %.2f, %u left%s."), Who,
            bLeft ? TEXT("left") : TEXT("right"), Bone.x, Bone.y, Bone.z, Ped.deathTime,
            (Ped.pedFlags[0] & sa::PedFlag::kDoBloodyFootprints) ? TEXT("") : TEXT(", the feet are clean again"));
    }
}

void ASaBootstrapGameMode::PedJumpBloodyFootprints(sa::PedPhysicsState& Ped, const sa::AnimBlendClump& Clump,
    const TArray<int32>& FrameParent, const TCHAR* Who)
{
    if ((Ped.pedFlags[0] & sa::PedFlag::kDoBloodyFootprints) == 0)
    {
        return;
    }
    const sa::Vector3 Left = SaPedBonePosition(Clump, FrameParent, Ped.matrix, kBoneLeftFoot);
    const sa::Vector3 Right = SaPedBonePosition(Clump, FrameParent, Ped.matrix, kBoneRightFoot);
    sa::JumpBloodyFootprints(Ped, Left, Right, true, BloodPermanentShadows, Timer.State().timeInMilliseconds);
    UE_LOG(LogSaBodies, Display, TEXT("Footprints: %s jumped off with bloody feet, %u left."), Who, Ped.deathTime);
}

void ASaBootstrapGameMode::MarkFootprintsAroundBody(int32 PopulationId, const sa::DeadPedBlood& Task,
    const sa::PedPhysicsState& Body)
{
    // The body's CPedScanner list: its sixteen nearest peds (the scanner's period and range are
    // not ported; only peds within 0.75 m can matter).
    std::vector<std::pair<float, sa::PedPhysicsState*>> Near;
    const auto Consider = [&](sa::PedPhysicsState& Ped) {
        const float Dx = Ped.matrix.position.x - Body.matrix.position.x;
        const float Dy = Ped.matrix.position.y - Body.matrix.position.y;
        const float Dz = Ped.matrix.position.z - Body.matrix.position.z;
        Near.emplace_back(Dx * Dx + Dy * Dy + Dz * Dz, &Ped);
    };
    if (PedPhysicsWorld && !PlayerInVehicle)
    {
        Consider(PedPhysics);
    }
    for (auto& Pair : Streamed->AmbientPeds)
    {
        if (Pair.Key != PopulationId && Pair.Value && Pair.Value->Physics)
        {
            Consider(Pair.Value->Physics->State);
        }
    }
    std::sort(Near.begin(), Near.end(), [](const auto& A, const auto& B) { return A.first < B.first; });
    std::vector<sa::PedPhysicsState*> Scanned;
    std::vector<bool> Before;
    for (std::size_t I = 0; I < Near.size() && I < 16; ++I)
    {
        Scanned.push_back(Near[I].second);
        Before.push_back((Near[I].second->pedFlags[0] & sa::PedFlag::kDoBloodyFootprints) != 0);
    }
    sa::MarkBloodyFootprints(Task, Body.matrix.position, Timer.State().timeInMilliseconds, true, Scanned);
    for (std::size_t I = 0; I < Scanned.size(); ++I)
    {
        const bool bNow = (Scanned[I]->pedFlags[0] & sa::PedFlag::kDoBloodyFootprints) != 0;
        if (bNow && !Before[I])
        {
            UE_LOG(LogSaBodies, Display, TEXT("Footprints: %s stepped in the pool of ambient ped %d: bloody feet (200)."),
                Scanned[I] == &PedPhysics ? TEXT("the player") : TEXT("a ped"), PopulationId);
        }
    }
}

// --- A shot at a ped in a traffic car ------------------------------------------------------------

int32 ASaBootstrapGameMode::TrafficOccupantId(int32 Car, int32 Seat)
{
    return -100000 - Car * 9 - (Seat + 1);
}

bool ASaBootstrapGameMode::ShotHitsVehicleOccupant(sa::InstantHitResult& Shot)
{
    if (!Shot.occupantCheck || Shot.hit.kind != sa::ShotEntityKind::Vehicle || !Streamed)
    {
        return false;
    }
    ASaVehicle* Car = ShotVehicle(Shot.hit.id);
    const FTrafficCar* Entry = nullptr;
    for (const FTrafficCar& T : Streamed->TrafficCars)
    {
        if (Car && T.Actor.Get() == Car)
        {
            Entry = &T;
        }
    }
    if (!Entry)
    {
        return false; // the player's or a script's car: their occupants are not peds of the port
    }
    // CWeapon::CheckForShootingVehicleOccupant: the head of m_pDriver, then of m_apPassengers.
    std::array<sa::ShotOccupant, 9> Seats{};
    for (int32 Seat = -1; Seat < 8; ++Seat)
    {
        const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(TrafficOccupantId(Entry->Id, Seat));
        const FStreamedState::FAmbientPedModel* Model = Found && *Found ? Streamed->AmbientPedModels.Find((*Found)->Model) : nullptr;
        if (!Model || !Model->bValid)
        {
            continue;
        }
        const FSaVehicleModel& CarModel = Car->Model();
        const sa::Matrix SeatMatrix = sa::PedPositionInCar(Car->Physics().matrix, CarModel.FrontSeat, CarModel.BackSeat, Seat,
            CarModel.AnimGroup);
        sa::ShotOccupant& O = Seats[static_cast<std::size_t>(Seat + 1)];
        O.present = true;
        O.head = SaPedBonePosition((*Found)->Clump, Model->FrameParent, SeatMatrix, kBoneHead);
    }
    const sa::LineSegment Line{Shot.lineStart, Shot.lineEnd};
    const std::int32_t Hit = sa::CheckForShootingVehicleOccupant(Line, Seats, Shot.point);
    static TSaPerRun<bool> bLoggedWindscreen;
    if (!bLoggedWindscreen && Car->Physics().kind == sa::VehicleKind::Automobile)
    {
        bLoggedWindscreen = true;
        UE_LOG(LogSaBodies, Warning, TEXT("Occupant shot: the windscreen part of CheckForShootingVehicleOccupant (0x73F6E3) is not ported."));
    }
    if (Hit < 0)
    {
        return false;
    }
    const int32 Seat = Hit - 1;
    const int32 Id = TrafficOccupantId(Entry->Id, Seat);
    FInCarOccupant& Occupant = InCarOccupants.FindOrAdd(Id);
    if (Occupant.CarId < 0)
    {
        Occupant.CarId = Entry->Id;
        Occupant.Seat = Seat;
        Occupant.State.pedType = Seat < 0 && Entry->Crew.driver ? Entry->Crew.driver->pedType
            : Seat >= 0 && Entry->Crew.passengers[Seat] ? Entry->Crew.passengers[Seat]->pedType : 4;
        Occupant.State.pedFlags[0] |= sa::PedFlag::kInVehicle;
    }
    Occupant.State.matrix = sa::PedPositionInCar(Car->Physics().matrix, Car->Model().FrontSeat, Car->Model().BackSeat, Seat,
        Car->Model().AnimGroup);
    Shot.hit = sa::ShotEntity{};
    Shot.hit.id = Id;
    Shot.hit.kind = sa::ShotEntityKind::Ped;
    Shot.hit.position = Occupant.State.matrix.position;
    UE_LOG(LogSaBodies, Display, TEXT("Occupant shot: traffic car %d, %s hit in the head (piece %d) at %.2f, %.2f, %.2f."),
        Entry->Id, Seat < 0 ? TEXT("the driver") : TEXT("a passenger"), Shot.point.pieceB, Shot.point.point.x,
        Shot.point.point.y, Shot.point.point.z);
    return true;
}

// What GenerateDamageEvent asks of a ped in a car, the player's ped the creator.
class FSaInCarDamageHost final : public sa::GenerateDamageEventHost
{
public:
    FSaInCarDamageHost(ASaBootstrapGameMode::FInCarOccupant& InOccupant) : Occupant(InOccupant) {}
    ASaBootstrapGameMode::FInCarOccupant& Occupant;
    bool bEvent{};
    sa::PedDamageEvent Event;
    float Health() override { return Occupant.State.health; }
    bool Blood() override { return true; }
    bool KickingWhenDown() override { return true; }
    std::int32_t SimplestActiveTaskType() override { return -1; }
    std::int32_t ActiveTaskType() override { return -1; }
    std::int32_t SourceActiveTaskType() override { return -1; }
    bool HasFirstAssociation(std::uint32_t) override { return false; }
    bool IsAlive() override { return Occupant.State.pedState != 0x36 && Occupant.State.pedState != kPedStateDead; }
    void KickBody(std::int32_t) override {}
    bool AffectsPed(const sa::PedDamageEvent& E) override { return sa::DamageAffectsPed(Occupant.State, E, Occupant.Damage); }
    void ReportCrime() override {}
    void ComputeDamageResponse(sa::PedDamageEvent& E, float Damage) override
    {
        sa::ComputeDamageResponse(Occupant.State, E, Damage, false, true, Occupant.Damage);
    }
    void ComputeAnim(sa::PedDamageEvent&, bool) override {} // a ped in a vehicle gets none (0x73A6EE)
    void StartPartialAnim(std::int32_t, std::int32_t, float, float) override {}
    void BlendAnim(std::int32_t, std::int32_t, float, float) override {}
    void AddEvent(const sa::PedDamageEvent& E) override
    {
        bEvent = true;
        Event = E;
    }
};

bool ASaBootstrapGameMode::ShootVehicleOccupant(int32 Id, std::int32_t Weapon, std::int32_t Damage, std::int32_t Piece,
    std::int32_t Direction)
{
    FInCarOccupant* Occupant = InCarOccupants.Find(Id);
    if (!Occupant)
    {
        return false;
    }
    sa::PedDamageWorld& Rules = Occupant->Damage;
    Rules.playerPed = sa::PedDamageWorld::PlayerPed::Other;
    Rules.sourceInSameGroup = false;
    Rules.inVehicle = true;
    Rules.timeInMilliseconds = Timer.State().timeInMilliseconds;
    Rules.rand = [this] { return static_cast<std::int32_t>(Random.Next()); };
    Rules.attacker = {};
    Rules.attacker.isPlayer = Rules.attacker.isFocusPlayer = true;
    Rules.attacker.freeAiming = PedCameraMode == 53;
    const sa::WeaponInfo* Std = WeaponTable.Get(Weapon);
    Rules.instantHitWeapon = Std && Std->fire == sa::WeaponFire::InstantHit;
    sa::GenerateDamageEventInputs In;
    In.source = PedPhysics.worldId;
    In.sourceType = sa::DamageSource::Ped;
    In.sourceIsFocusPlayer = true;
    In.weapon = Weapon;
    In.damage = Damage;
    In.piece = Piece;
    In.direction = static_cast<std::uint8_t>(Direction);
    In.timeInMilliseconds = Rules.timeInMilliseconds;
    In.victimInVehicle = true;
    const sa::WeaponInfo* Poor = WeaponTable.Get(Weapon, 1);
    In.weaponFireMelee = Poor && Poor->fire == sa::WeaponFire::Melee;
    const float Before = Occupant->State.health;
    FSaInCarDamageHost Host(*Occupant);
    sa::PedDamageEvent Event;
    const sa::GenerateDamageEventResult Result = sa::GenerateDamageEvent(In, Event, Host);
    UE_LOG(LogSaBodies, Display, TEXT("Occupant shot: ped %d in car %d, %hs, damage %d, piece %d, health %.1f -> %.1f%s."), Id,
        Occupant->CarId, sa::WeaponInfoTable::WeaponName(Weapon), Damage, Piece, Before, Occupant->State.health,
        Event.response.healthZero || Event.response.forceDeath ? TEXT(", killed") : TEXT(""));
    // CEventHandler::ComputeDamageResponse (0x4C025B): CEventDamage::ProcessDamage for a living ped
    // whose event joined the group, before any response (RemoveBodyPart.h).
    if (Host.bEvent && Occupant->State.pedState != 0x36 && Occupant->State.pedState != kPedStateDead &&
        sa::ProcessDamageBodyPart(Occupant->State, Event.weapon, Event.piece, Event.response.forceDeath,
            Rules.shootLimbs, true, Rules.rand) != 0)
    {
        UE_LOG(LogSaBodies, Display, TEXT("Body part: ped %d in car %d loses node %d (head removed %d)."), Id,
            Occupant->CarId, Occupant->State.bodyPartToRemove, sa::HeadRemoved(Occupant->State) ? 1 : 0);
    }
    if (Host.bEvent && Occupant->State.health <= 0.f && !Occupant->bDying)
    {
        // CEventHandler's response to the damage of a dead ped in a vehicle: CTaskComplexDieInCar.
        Occupant->bDying = true;
        Occupant->Task = sa::DieInCarTask{};
        Occupant->Task.weapon = Weapon;
        Occupant->bTaskStarted = false;
    }
    else if (Host.bEvent && !Occupant->bDying)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaBodies, Warning, TEXT("Occupant shot: the response of a wounded ped in a car (CEventDamage in a vehicle) is not ported."));
        }
    }
    return Result.returned;
}

void ASaBootstrapGameMode::StepInCarDeath(FTrafficCar& Entry, int32 Seat)
{
    const int32 Id = TrafficOccupantId(Entry.Id, Seat);
    FInCarOccupant* Occupant = InCarOccupants.Find(Id);
    ASaVehicle* Car = Entry.Actor.Get();
    TUniquePtr<FStreamedState::FAmbientPed>* Ambient = Streamed->AmbientPeds.Find(Id);
    if (!Occupant || !Occupant->bDying || !Car || !Ambient || !*Ambient)
    {
        return;
    }
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const sa::VehiclePhysicsState& State = Car->Physics();
    sa::DieInCarVehicle CarState;
    CarState.automobileAppearance = State.kind == sa::VehicleKind::Automobile;
    CarState.planeOrHeli = State.kind == sa::VehicleKind::Plane || State.kind == sa::VehicleKind::Heli;
    CarState.onRails = Entry.Pilot.onRails;
    CarState.stepOut.upZ = State.matrix.up.z;
    CarState.stepOut.moveSpeed = State.moveSpeed;
    CarState.stepOut.turnSpeed = State.turnSpeed;
    CarState.stepOut.boat = State.kind == sa::VehicleKind::Boat;
    sa::DieInCarPed Who;
    Who.isDriver = Seat < 0;
    std::int32_t Before = Occupant->Task.subTask;
    if (!Occupant->bTaskStarted)
    {
        Occupant->bTaskStarted = true;
        bool bPrepared = false, bLeftRails = false;
        sa::DieInCarFirstSubTask(Occupant->Task, Occupant->State, Who, CarState, Entry.Pilot, Now, &bPrepared, &bLeftRails);
        if (bLeftRails)
        {
            // CCarCtrl::SwitchVehicleToRealPhysics as the car jack does it (SaBootstrapCarJack.cpp).
            Entry.Pilot.onRails = false;
            Car->bOnRails = false;
            Car->Physics().status = 0;
        }
        UE_LOG(LogSaBodies, Display, TEXT("Occupant death: car %d %s, CTaskComplexDieInCar starts with 0x%X%s at speed %.3f."),
            Entry.Id, Seat < 0 ? TEXT("driver") : TEXT("passenger"), Occupant->Task.subTask,
            bPrepared ? TEXT(", the car rolls on the handbrake for 2 s (no cruise, MISSION_NONE)") : TEXT(""),
            std::sqrt(State.moveSpeed.x * State.moveSpeed.x + State.moveSpeed.y * State.moveSpeed.y));
        Before = sa::die_in_car_task::None;
    }
    else
    {
        sa::DieInCarControlSubTask(Occupant->Task, Who, CarState, Now);
    }
    if (Occupant->Task.subTask == sa::die_in_car_task::LeaveCarAndDie)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaBodies, Warning, TEXT("Occupant death: CTaskComplexLeaveCarAndDie is not ported; it ends at once with the ped in the car, and CreateNextSubTask gives TASK_SIMPLE_DIE_IN_CAR."));
        }
        sa::DieInCarNextSubTask(Occupant->Task, Who);
    }
    sa::AnimBlendClump& Clump = (*Ambient)->Clump;
    if (Occupant->Task.subTask == sa::die_in_car_task::DieInCar && Before != sa::die_in_car_task::DieInCar)
    {
        // CTaskSimpleDieInCar: CTaskSimpleDie with CAR_DEAD_LHS (driver) or RHS, blend 4.
        PedAnims.BlendAnimation(Clump, 0, Seat < 0 ? kAnimCarDeadLhs : kAnimCarDeadRhs, 4.f);
        UE_LOG(LogSaBodies, Display, TEXT("Occupant death: car %d %s dies in the seat."), Entry.Id,
            Seat < 0 ? TEXT("driver") : TEXT("passenger"));
    }
    if (Occupant->Task.subTask == sa::die_in_car_task::DieInCar)
    {
        // CTaskSimpleDie::ProcessPed: the animation over, the ped is dead and the task ends.
        const sa::AnimBlendAssociation* A = sa::RpAnimBlendClumpGetAssociation(Clump, Seat < 0 ? kAnimCarDeadLhs : kAnimCarDeadRhs);
        if (!A || (A->hierarchy && A->currentTime >= A->hierarchy->totalTime))
        {
            Occupant->State.pedState = kPedStateDead;
            sa::DieInCarNextSubTask(Occupant->Task, Who);
            UE_LOG(LogSaBodies, Display, TEXT("Occupant death: car %d %s is dead in the seat."), Entry.Id,
                Seat < 0 ? TEXT("driver") : TEXT("passenger"));
        }
    }
}

// -SaPedWalkToBody (checks only, not in the executable): once an ambient ped's pool has grown for
// half a second, the player stops shooting and walks across the body to a point 3 m beyond it, the
// left stick pointed through PlayerControlZelda's own angle (GetRadianAngleBetweenPoints of the
// stick minus the camera's orientation).
bool ASaBootstrapGameMode::PedWalkToBodyPad(sa::ControllerState& Pad)
{
    if (!PedWalkToBody || !Streamed)
    {
        return false;
    }
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const sa::Vector3& Me = PedPhysics.matrix.position;
    if (PedWalkBody == INDEX_NONE)
    {
        for (const auto& Pair : DeadPedBloods)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Pair.Key);
            if (Now - Pair.Value.deathTime < 2500u || !Found || !*Found || !(*Found)->Physics)
            {
                continue;
            }
            const sa::Vector3 Body = (*Found)->Physics->State.matrix.position;
            const float Dx = Body.x - Me.x, Dy = Body.y - Me.y;
            const float Length = std::max(std::sqrt(Dx * Dx + Dy * Dy), 0.01f);
            PedWalkBody = Pair.Key;
            PedWalkTarget = {Body.x + Dx / Length * 3.f, Body.y + Dy / Length * 3.f, Body.z};
            UE_LOG(LogSaBodies, Display, TEXT("Walk to body: ambient ped %d lies at %.2f, %.2f, %.2f, %.2f m away; walking across it."),
                Pair.Key, Body.x, Body.y, Body.z, Length);
            break;
        }
        if (PedWalkBody == INDEX_NONE)
        {
            return false;
        }
    }
    Pad.buttonCircle = 0;
    Pad.rightShoulder1 = 0;
    const float Dx = PedWalkTarget.x - Me.x, Dy = PedWalkTarget.y - Me.y;
    const float Distance = std::sqrt(Dx * Dx + Dy * Dy);
    if (!bPedWalkDone && Now - PedWalkLogTime >= 1000u)
    {
        PedWalkLogTime = Now;
        const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(PedWalkBody);
        const sa::Vector3 Body = Found && *Found && (*Found)->Physics ? (*Found)->Physics->State.matrix.position : PedWalkTarget;
        UE_LOG(LogSaBodies, Display, TEXT("Walk to body: player at %.2f, %.2f, %.2f, %.2f m from the body, %.2f m to go."),
            Me.x, Me.y, Me.z, std::sqrt((Body.x - Me.x) * (Body.x - Me.x) + (Body.y - Me.y) * (Body.y - Me.y)), Distance);
    }
    if (Distance < 0.5f)
    {
        if (!bPedWalkDone)
        {
            bPedWalkDone = true;
            UE_LOG(LogSaBodies, Display, TEXT("Walk to body: the player crossed the body and stands 3 m beyond it."));
        }
        Pad.leftStickX = Pad.leftStickY = 0;
        return true;
    }
    const float Wanted = std::atan2(-Dx, Dy);
    float Best = 10.f;
    for (int32 K = 0; K < 128; ++K)
    {
        const float A = 6.2831855f * K / 128.f;
        const std::int16_t X = static_cast<std::int16_t>(std::lround(127.f * std::sin(A)));
        const std::int16_t Y = static_cast<std::int16_t>(std::lround(127.f * std::cos(A)));
        const float Angle = sa::GetRadianAngleBetweenPoints(0.f, 0.f, -static_cast<float>(X), static_cast<float>(Y)) -
            PedCameraOrientation;
        const float Diff = std::fabs(std::remainder(Angle - Wanted, 6.2831855f));
        if (Diff < Best)
        {
            Best = Diff;
            Pad.leftStickX = X;
            Pad.leftStickY = Y;
        }
    }
    return true;
}

// --- A ped that lost its head (bug 132) ---------------------------------------------------------

const sa::PedPhysicsState* ASaBootstrapGameMode::AmbientPedState(int32 PopulationId) const
{
    if (const FInCarOccupant* Occupant = InCarOccupants.Find(PopulationId))
    {
        return &Occupant->State;
    }
    const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed ? Streamed->AmbientPeds.Find(PopulationId) : nullptr;
    return Found && *Found && (*Found)->Physics ? &(*Found)->Physics->State : nullptr;
}

void ASaBootstrapGameMode::StepHeadlessPeds()
{
    // CPed::PreRenderAfterTest (0x5E6F68) runs once a drawn frame of the executable: here on the
    // steps that start a 30 FPS frame, with that frame's counter (StepRate).
    if (!Streamed || !Rate.Tick())
    {
        return;
    }
    for (const auto& Pair : Streamed->AmbientPeds)
    {
        const sa::PedPhysicsState* State = AmbientPedState(Pair.Key);
        const FStreamedState::FAmbientPedModel* Model = Pair.Value ? Streamed->AmbientPedModels.Find(Pair.Value->Model) : nullptr;
        // bIsDyingStuck (CTaskSimpleDie's stuck test) is not ported: it stays false.
        if (!State || !Model || !Model->bValid || !sa::HeadBleeds(*State, false, Rate.frameCounter))
        {
            continue;
        }
        // The ped's matrix: a car's occupant sits at the seat of the car's matrix of this step.
        sa::Matrix M = State->matrix;
        const FInCarOccupant* Occupant = InCarOccupants.Find(Pair.Key);
        if (const ASaVehicle* Car = Occupant ? Pair.Value->InCarVehicle.Get() : nullptr)
        {
            M = sa::PedPositionInCar(Car->Physics().matrix, Car->Model().FrontSeat, Car->Model().BackSeat, Occupant->Seat,
                Car->Model().AnimGroup);
        }
        // Fx_c::AddBlood(head bone's position, 0.6 * the matrix's up axis, 16, brightness).
        const sa::Vector3 Head = SaPedBonePosition(Pair.Value->Clump, Model->FrameParent, M, kBoneHead);
        const sa::Vector3 Up{M.up.x * sa::kHeadBloodSpeed, M.up.y * sa::kHeadBloodSpeed, M.up.z * sa::kHeadBloodSpeed};
        AddBlood(Head, Up, sa::kHeadBloodCount, State->contactSurfaceBrightness, TEXT("headless"));
    }
}
