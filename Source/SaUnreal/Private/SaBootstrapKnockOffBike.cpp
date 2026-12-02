// The player thrown off a bike (KnockOffBike.h, docs/notes/knock-off-bike.ru.md): the
// CEventKnockOffBike that CBike::VehicleDamage or CBike::ProcessRiderAnims added during the bike's
// step, answered as CEventHandler::ComputeKnockOffBikeResponse (0x4B9FF0) does.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "BikeRiderAnims.h"
#include "CollisionWorld.h"
#include "KnockOffBike.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "PedFall.h"
#include "PedPhysics.h"
#include "SaVehicle.h"
#include "SaVehicleSession.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaKnockOffBike, Log, All);

namespace {

// The world tests of CEventKnockOffBike::SetPedSafePosition with the bike as the ignored entity
// (CPed::m_pEntityIgnoredCollision, which the caller sets).
struct FKnockOffWorld final : sa::KnockOffBikeWorld
{
    FKnockOffWorld(sa::PedPhysicsWorld& InWorld, ASaBootstrapGameMode& InMode) : World(InWorld), Mode(InMode) {}
    sa::PedPhysicsWorld& World;
    ASaBootstrapGameMode& Mode;
    bool bOutOfCollisionAsked{};

    bool PedCollides(const sa::PedPhysicsState& Ped) override
    {
        // CPed::TestCollision(false): the exe tests the ped itself (its flags change as there).
        return sa::TestPedCollision(World, const_cast<sa::PedPhysicsState&>(Ped), false);
    }
    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To) override
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.objects = true;
        return World.World().GetIsLineOfSightClear(From, To, Query);
    }
    bool PositionPedOutOfCollision(sa::PedPhysicsState& Ped, std::int32_t Door, bool bFindClosestNode) override
    {
        // CPed::PositionPedOutOfCollision (0x5E0820, PedOutOfCollision.h).
        bOutOfCollisionAsked = true;
        return Mode.PositionPlayerOutOfVehicleCollision(Door, TEXT("knock off"), &Ped, bFindClosestNode);
    }
};

}

void ASaBootstrapGameMode::KnockOffBikeRider(const sa::KnockOffBikeEvent& Event, const TCHAR* Source)
{
    if (!Vehicle || !VehicleSession || !PlayerInVehicle || !PedPhysicsWorld || !PedIntelligence || !PedJumpContext)
    {
        return;
    }
    sa::VehiclePhysicsState& Car = Vehicle->Physics();
    // CEventKnockOffBike::AffectsPed (0x4AFEE0): the player is the bike's driver.
    if (!sa::KnockOffBikeAffectsPed(Event, !PedDead(), true, Car.status, sa::cant_be_knocked_off::Default))
    {
        return;
    }
    // 0x4BA03A: CEventDamage(the bike, WEAPON_FALL, PED_PIECE_TORSO, direction 2) and the
    // response calculator with the event's damage (+0x28).
    const float HealthBefore = PedPhysics.health;
    sa::PedDamageEvent Damage;
    Damage.source = Vehicle->PedWorldEntity;
    Damage.sourceType = sa::DamageSource::Vehicle;
    Damage.startTime = Timer.State().timeInMilliseconds;
    Damage.weapon = sa::weapon_type::Fall;
    Damage.piece = sa::ped_piece::Torso;
    Damage.direction = 2;
    PedDamage.timeInMilliseconds = Timer.State().timeInMilliseconds;
    if (sa::DamageAffectsPed(PedPhysics, Damage, PedDamage))
    {
        sa::ComputeDamageResponse(PedPhysics, Damage, Event.damage, true, true, PedDamage);
    }
    // CInterestingEvents::Add(16, ped) is not ported (no interesting-events list).
    // SetPedSafePosition 0x4B4ADC: the bike's lean is cleared and the ped seated on the bike's
    // matrix (the lean matrix of a bike without lean).
    Car.bike.leanAngle = 0.f;
    sa::KnockOffBikeSafePosition In;
    In.seated = Car.matrix;
    In.seated.position = sa::TransformPoint(Car.matrix, sa::BikeDriverSeat(Car));
    SyncPedVehicles();
    PedPhysics.entityIgnoredCollision = Vehicle->PedWorldEntity;
    const sa::Vector3 Seat = In.seated.position;
    FKnockOffWorld World(*PedPhysicsWorld, *this);
    if (!sa::SetKnockOffPedSafePosition(Event, Car, In, PedPhysics, World))
    {
        UE_LOG(LogSaKnockOffBike, Display,
            TEXT("Knock off bike (%s): no safe position by the bike%s; the rider stays on."), Source,
            World.bOutOfCollisionAsked ? TEXT(" (CPed::PositionPedOutOfCollision found none)") : TEXT(""));
        PlaceBikeRider();
        return;
    }
    // CEventKnockOffBike::SetPedOutCar (0x4AFF60): CTaskSimpleCarSetPedOut with bKnockedOffBike
    // and the engine left on, then CCarEnterExit::RemoveCarSitAnim.
    SetPlayerKnockedOffBike();
    const std::uint8_t Contacts = Car.numContactWheels;
    const std::int32_t Anim = sa::KnockOffBikeForcesAndAnims(Event, Car, Contacts, PedPhysics, Random);
    const sa::KnockOffBikeResponse Response = sa::ComputeKnockOffBikeResponseTask(Event, Anim, PedPhysics.health);
    const bool bTask = PedIntelligence->StartKnockOffBikeResponse(*PedJumpContext, Response);
    PedHeading = PedPhysics.currentRotation;
    PedPlayer.State().currentRotation = PedPlayer.State().aimingRotation = PedHeading;
    UE_LOG(LogSaKnockOffBike, Display,
        TEXT("Knock off bike (%s): type 0x%02x, direction %d, damage %.2f, health %.1f -> %.1f, seat %.2f %.2f %.2f -> %.2f %.2f %.2f, speed %.3f %.3f %.3f, anim %d, task %d (%s)."),
        Source, Event.type, Event.direction, Event.damage, HealthBefore, PedPhysics.health, Seat.x, Seat.y, Seat.z,
        PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z,
        PedPhysics.moveSpeed.x, PedPhysics.moveSpeed.y, PedPhysics.moveSpeed.z, Anim,
        static_cast<int32>(Response.kind), bTask ? TEXT("started") : TEXT("none"));
}

void ASaBootstrapGameMode::ApplyBikeKnockOff(const sa::BikeRiderAnimsState& RiderAnims)
{
    if (!Vehicle || !PlayerInVehicle)
    {
        return;
    }
    // The events of the step: CBike::VehicleDamage's (CBike::ProcessControl, 0x6B9A95) is added
    // before CBike::ProcessRiderAnims' (CTaskSimpleCarDrive's ProcessDrivingAnims after the bike's
    // step). Both have priority 70 and CEventGroup::GetHighestPriorityEvent (0x4AB7C0) takes the
    // last of the highest priority, so the rider animations' event is answered when both come.
    // The exe answers it in the ped's next HandleEvents; here it is answered after the step.
    TOptional<sa::BikeDamageResult> Damage = MoveTemp(Vehicle->BikeKnockOff);
    Vehicle->BikeKnockOff.Reset();
    if (FParse::Param(SaCommandLine(), TEXT("SaNoKnockOffBike")))
    {
        return;
    }
    if (RiderAnims.knockOffRider)
    {
        KnockOffBikeRider(sa::RiderAnimsKnockOffEvent(Vehicle->Physics(), true), TEXT("rider anims"));
    }
    else if (Damage && Damage->driverEvent)
    {
        KnockOffBikeRider(Damage->driver, TEXT("collision"));
    }
}
