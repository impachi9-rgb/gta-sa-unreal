// Taking an occupied car: the door the player goes to, the pull-out of whoever sits behind it,
// the passengers who get out and what the peds on foot do next. The rules are the core's
// (CarJack.h); this file feeds them from the game mode and moves the peds.
// docs/notes/carjack.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "RemoveBodyPart.h"

#include "Components/PoseableMeshComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "AudioVehicle.h"
#include "CarAI.h"
#include "CarEnterExit.h"
#include "PoliceCars.h"
#include "TrafficOccupants.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaCarJack, Log, All);

namespace {

// SaBootstrapTrafficOccupants.cpp: the ambient ped id of a traffic car's seat.
int32 OccupantId(int32 Car, int32 Seat) { return -100000 - Car * 9 - (Seat + 1); }

// SaBootstrapPedReactions.cpp: the player as the source of a reaction event.
constexpr std::int32_t kPlayerThreatId = 1;
constexpr std::uint8_t kPedStateIdle = 1; // PEDSTATE_IDLE, what CTaskSimpleCarSetPedSlowDraggedOut sets

float HeadingOf(const sa::Matrix& M) { return std::atan2(-M.forward.x, M.forward.y); }

const sa::InCarPed* SeatPed(const sa::TrafficCrew& Crew, int32 Seat)
{
    if (Seat == -1)
    {
        return Crew.driver ? &*Crew.driver : nullptr;
    }
    if (Seat >= 0 && Seat < static_cast<int32>(Crew.passengers.size()) && Crew.passengers[static_cast<std::size_t>(Seat)])
    {
        return &*Crew.passengers[static_cast<std::size_t>(Seat)];
    }
    return nullptr;
}

void ClearSeat(sa::TrafficCrew& Crew, int32 Seat)
{
    if (Seat == -1)
    {
        Crew.driver.reset();
    }
    else if (Seat >= 0 && Seat < static_cast<int32>(Crew.passengers.size()))
    {
        Crew.passengers[static_cast<std::size_t>(Seat)].reset();
    }
}

// The first or last root translation of an anim (CVehicleAnimGroup::ComputeAnimDoorOffsets and
// SetAnimOffsetForEnterOrExitVehicle read them the same way).
sa::Vector3 RootTranslation(const sa::AnimManager& Anims, int32 Group, int32 Anim, bool bLast)
{
    const sa::AnimStaticAssociation* Association = Anims.GetAnimAssociation(Group, Anim);
    if (!Association || !Association->hierarchy || Association->hierarchy->sequences.empty())
    {
        return {};
    }
    const auto& Sequence = Association->hierarchy->sequences[0];
    if (!Sequence.hasTranslation || Sequence.frames.empty())
    {
        return {};
    }
    return bLast ? Sequence.frames.back().translation : Sequence.frames.front().translation;
}

const FSaScriptWorld::FCarOccupant* ScriptSeatPed(const TArray<FSaScriptWorld::FCarOccupant>& Seated, int32 Seat)
{
    return Seated.FindByPredicate([Seat](const FSaScriptWorld::FCarOccupant& Ped) { return Ped.Seat == Seat; });
}

bool AnimFinished(sa::AnimBlendClump& Clump, int32 Anim)
{
    const sa::AnimBlendAssociation* Association = sa::RpAnimBlendClumpGetAssociation(Clump, Anim);
    return !Association || !Association->hierarchy || Association->currentTime >= Association->hierarchy->totalTime;
}

}

std::span<sa::VehicleAnimationGroup> ASaBootstrapGameMode::VehicleAnimGroupData(const ASaVehicle& Car) const
{
    if (!bVehicleAnimGroupTableSet)
    {
        // CVehicleAnimGroupData::m_vehicleAnimGroups: the static table's constructors run at start-up
        // (CVehicleAnimGroup::CVehicleAnimGroup 0x5BD420). cHandlingDataMgr::LoadHandlingData (0x5BD830)
        // then makes a local CVehicleAnimGroup for each anim group line of handling.cfg, sets it
        // (InitAnimGroup 0x5B9EB0, 0x5BE179) and copies it into the table (CopyAnimGroup 0x5B9E40,
        // 0x5BE193): the cached door offsets stay as the constructor left them. Every car's
        // HandlingDataMgr parsed the same handling.cfg, so the first car's lines fill it.
        bVehicleAnimGroupTableSet = true;
        for (sa::VehicleAnimationGroup& Entry : VehicleAnimGroupTable)
        {
            sa::ConstructVehicleAnimationGroup(Entry);
        }
        const auto& Lines = Car.HandlingManager().AnimationGroups();
        const auto& Loaded = Car.HandlingManager().LoadedAnimations();
        int32 Count = 0;
        for (std::size_t Index = 0; Index < Lines.size(); ++Index)
        {
            if (!Loaded[Index])
            {
                continue;
            }
            const sa::VehicleAnimationGroup& Line = Lines[Index];
            sa::VehicleAnimationGroup Local;
            sa::ConstructVehicleAnimationGroup(Local);
            sa::InitializeVehicleAnimationGroup(Local, Line.firstGroup, Line.secondGroup, Line.animationFlags,
                Line.specialFlags, Line.generalTiming, Line.startTiming, Line.endTiming);
            sa::CopyVehicleAnimationGroup(VehicleAnimGroupTable[Index], Local);
            ++Count;
        }
        UE_LOG(LogSaCarJack, Display, TEXT("CVehicleAnimGroupData: %d anim groups set from handling.cfg."), Count);
    }
    return VehicleAnimGroupTable;
}

int32 ASaBootstrapGameMode::VehicleAnimGroupIndex(const ASaVehicle& Car) const
{
    return FMath::Clamp(Car.Model().AnimGroup, 0, 29);
}

int32 ASaBootstrapGameMode::VehicleGroupForAnim(const ASaVehicle& Car, int32 Anim) const
{
    return sa::VehicleDataGroupForAnim(VehicleAnimGroupData(Car), VehicleAnimGroupIndex(Car), Anim);
}

sa::Vector3 ASaBootstrapGameMode::VehicleAnimDoorOffset(const ASaVehicle& Car, int32 Kind) const
{
    // CVehicleAnimGroup::ComputeAnimDoorOffsets (0x6E3D10): the anim's association (0x4D3A60), its
    // root sequence uncompressed (0x4D41C0), the last key frame's translation; kept in the table
    // until the game ends. No frames: nothing is kept and the next query reads the anim again.
    return sa::VehicleDataDoorOffset(VehicleAnimGroupData(Car), VehicleAnimGroupIndex(Car), Kind,
        [this](std::int32_t Group, std::int32_t Anim) -> std::optional<sa::Vector3>
        {
            const sa::AnimStaticAssociation* Association = PedAnims.GetAnimAssociation(Group, Anim);
            if (!Association || !Association->hierarchy || Association->hierarchy->sequences.empty())
            {
                // The exe has the vehicle anim blocks loaded here; this host may ask before they
                // are, so the offset stays empty and is read again later.
                if (!bVehicleAnimDoorOffsetWarned)
                {
                    bVehicleAnimDoorOffsetWarned = true;
                    UE_LOG(LogSaCarJack, Display,
                        TEXT("CVehicleAnimGroupData: anim %d of group %d is not loaded for a door offset; it is read again on the next query."),
                        Anim, Group);
                }
                return std::nullopt;
            }
            const auto& Sequence = Association->hierarchy->sequences[0];
            if (Sequence.frames.empty())
            {
                return std::nullopt;
            }
            // A root without translation keys has no offset (the exe would read past a rotation-only
            // frame; none of the seven door anims is one).
            return Sequence.hasTranslation ? Sequence.frames.back().translation : sa::Vector3{};
        });
}

sa::WaitPedOutCarServices ASaBootstrapGameMode::PlayerWaitPedOutCarServices()
{
    sa::WaitPedOutCarServices Services;
    // REGISTER_REFERENCE / CLEAN_UP_REFERENCE (0x571B70, 0x571A00): the target is the pulled-out
    // ped's ambient id, not a pointer; a ped that is gone answers the flags query as out of the car,
    // as a cleared m_pTargetPed ends the task.
    Services.registerReference = [](sa::WaitPedOutCarTask&) {};
    Services.unregisterReference = [](sa::WaitPedOutCarTask&) {};
    Services.standstill = [this](sa::WaitPedOutCarActor&, const sa::WaitPedOutCarStandstill& Still)
    {
        // CTaskSimpleStandStill::ProcessPed (0x62F370), duration 0, on foot: PEDMOVE_STILL, ANIM_STD_IDLE
        // blended in at the task's delta, the player's m_moveBlendRatio 0. Its duck branch is not
        // taken: entering a car has aborted the duck task (UpdatePed's AbortPedDuck).
        PedPlayer.State().moveState = sa::PedMoveState::Still;
        PedPlayer.State().moveBlendRatio = 0.f;
        PedAnims.BlendAnimation(PedClump, PedAnimGroup, sa::move_anim::Idle, Still.blendDelta);
    };
    Services.pedFlags = [this](std::uint32_t Target) -> std::uint32_t
    {
        // CPed::m_nPedFlags bit 0x100, bInVehicle: the pulled-out ped is in the car until its
        // CAR_jacked anim has ended (StepCarJack's stages 0 and 1, CTaskSimpleCarSetPedSlowDraggedOut).
        const int32 Id = static_cast<int32>(Target);
        return CarJackPeds.ContainsByPredicate([Id](const FCarJackPed& Ped) { return Ped.OccupantId == Id && Ped.Stage <= 1; })
            ? 0x100u : 0u;
    };
    // CTaskSimpleWaitUntilPedIsOutCar::Clone (0x64A4B0) is not reached: the host keeps the one task.
    return Services;
}

void ASaBootstrapGameMode::StartWaitPedOutCar()
{
    // CTaskComplexEnterCar::CreateSubTask(TASK_SIMPLE_WAIT_UNTIL_PED_OUT_CAR): the car's right axis,
    // turned round for the left doors (CAR_DOOR_LF..CAR_DOOR_LR), m_pDraggedPed as the target.
    FSaVehicleSession& Session = *VehicleSession;
    const sa::Matrix& M = Vehicle->Physics().matrix;
    sa::Vector3 Direction = M.right;
    if (Session.Door >= sa::car_door::LeftFront && Session.Door <= sa::car_door::LeftRear)
    {
        Direction = {Direction.x * -1.0f, Direction.y * -1.0f, Direction.z * -1.0f};
    }
    sa::InitializeWaitPedOutCar(Session.WaitPedOutCar, static_cast<std::uint32_t>(Session.JackVictimId), Direction,
        PlayerWaitPedOutCarServices());
    Session.CarTask = ESaCarTask::WaitPedOutCar;
    Session.CarTaskSeconds = 0.f;
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: the player quit after the pull-out; CTaskSimpleWaitUntilPedIsOutCar (%d) waits for ped %d."),
        sa::WaitPedOutCarTaskType(), Session.JackVictimId);
}

bool ASaBootstrapGameMode::StepWaitPedOutCar()
{
    FSaVehicleSession& Session = *VehicleSession;
    const sa::WaitPedOutCarServices Services = PlayerWaitPedOutCarServices();
    sa::WaitPedOutCarActor Actor;
    Actor.aimingRotation = PedPlayer.State().aimingRotation;
    const bool bDone = sa::ProcessWaitPedOutCar(Session.WaitPedOutCar, Actor, Services);
    // m_fAimingRotation: CPed's heading turn (CalculateNewHeading after this hook) faces it.
    PedPlayer.State().aimingRotation = Actor.aimingRotation;
    if (!bDone)
    {
        return true;
    }
    // CTaskComplexEnterCar::CreateNextSubTask: TASK_FINISHED; CreateSubTask (0x63E67A) turns the
    // ped's collision back on (CTaskSimpleCarSetPedOut::PositionPedOutOfCollision is not called here,
    // as in QuitEnterCar).
    sa::DestroyWaitPedOutCar(Session.WaitPedOutCar, Services);
    Session.WaitPedOutCar = {};
    Session.CarTask = ESaCarTask::None;
    Session.CarTaskSeconds = 0.f;
    Session.QuitAfterOpeningDoor = Session.QuitAfterDraggingPedOut = false;
    PedPhysics.entityFlags |= sa::PedEntityFlag::kUsesCollision;
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: ped %d is out of the car; the enter task ends at %.2f, %.2f, %.2f facing %.3f."),
        Session.JackVictimId, PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z,
        PedPlayer.State().aimingRotation);
    return false;
}

bool ASaBootstrapGameMode::IsTrafficCar(const ASaVehicle* Car) const
{
    if (!Car || !Streamed)
    {
        return false;
    }
    return Streamed->TrafficCars.ContainsByPredicate([Car](const FTrafficCar& Entry) { return Entry.Actor.Get() == Car; });
}

void ASaBootstrapGameMode::TakeTrafficCar(ASaVehicle* Car, FSaVehicleSession& Session)
{
    // The car leaves CCarCtrl's random cars for the player with whoever sits in it. Deviation:
    // its autopilot stops when the player picks it (the car stands on its handbrake like the
    // player's parked cars); in the exe the driver keeps driving until the pull-out starts, and
    // a car faster than 0.2 makes the player give up at the door.
    const int32 Index = Streamed->TrafficCars.IndexOfByPredicate([Car](const FTrafficCar& Entry) { return Entry.Actor.Get() == Car; });
    if (Index == INDEX_NONE)
    {
        return;
    }
    FTrafficCar& Entry = Streamed->TrafficCars[Index];
    // A car CCarCtrl keeps on rails (STATUS_SIMPLE) leaves the traffic step that moves it, and
    // the player's car step runs its physics from now on. Under STATUS_SIMPLE that physics
    // skips gravity (CPhysical::ProcessControl 0x5485E0) while the suspension still pushes, and
    // the car flew off into the sky (bug 23). Part of the deviation above: in the exe the car
    // stays STATUS_SIMPLE while its driver drives on and is switched by the ped's touch
    // (0x54C91B) or by CTaskSimpleCarSetPedInAsDriver; here it stops at once, so it goes under
    // real physics at once (CCarCtrl::SwitchVehicleToRealPhysics, 0x423FC0) with its speed.
    sa::VehiclePhysicsState& State = Car->Physics();
    if (Entry.Pilot.onRails || Car->bOnRails || State.status == 2 || State.status == 3)
    {
        const bool bWasOnRails = Entry.Pilot.onRails || Car->bOnRails;
        sa::CarAI::SwitchVehicleToRealPhysics(Entry.Pilot, Timer.State().timeInMilliseconds);
        Entry.Pilot.onRails = false;
        Car->bOnRails = false;
        State.status = 0; // the host's cars under physics keep status 0 (docs/notes/vehicle-ingame.ru.md)
        UE_LOG(LogSaCarJack, Display, TEXT("Car jack: traffic car %d %s, now under real physics at speed %.3f, %.3f, %.3f."),
            Entry.Id, bWasOnRails ? TEXT("was on rails") : TEXT("was switched by a touch"), State.moveSpeed.x,
            State.moveSpeed.y, State.moveSpeed.z);
    }
    Session.bHasCrew = true;
    Session.CrewCarId = Entry.Id;
    Session.CrewModel = Entry.Model;
    Session.Crew = Entry.Crew;
    Streamed->TrafficCars.RemoveAtSwap(Index);
    --Streamed->Cars.numRandomCars;
    int32 Count = 0;
    for (int32 Seat = -1; Seat < 8; ++Seat)
    {
        Count += SeatPed(Session.Crew, Seat) ? 1 : 0;
    }
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: traffic car %d (%s) taken with %d occupants; its autopilot stops."),
        Session.CrewCarId, *Car->Model().Name, Count);
}

sa::CarDoorVehicle ASaBootstrapGameMode::CarDoorVehicleOf(const ASaVehicle& Car, const FSaVehicleSession& Session) const
{
    const sa::VehiclePhysicsState& State = Car.Physics();
    const FSaVehicleModel& Model = Car.Model();
    sa::CarDoorVehicle V;
    V.matrix = State.matrix;
    V.modelIndex = State.modelId;
    V.vehicleType = Model.IsBike ? 9 : Model.Boat ? 5 : Model.Train ? 6 : 0;
    V.vehicleSubType = Model.Heli ? 3 : Model.Plane ? 4 : Model.MonsterTruck ? 1 : Model.Quad ? 2
        : State.kind == sa::VehicleKind::Bmx ? 10 : Model.IsBike ? 9 : 0;
    V.modelInfoType = V.vehicleType == 5 ? 5 : 0;
    V.frontSeat = Model.FrontSeat;
    V.backSeat = Model.BackSeat;
    V.modelFlags = State.handling.modelFlags;
    V.animGroup = State.handling.animGroup;
    V.seatOffsetDistance = State.handling.seatOffsetDistance;
    // CVehicleAnimGroupData::ComputeAnimDoorOffsets (0x645600) 0..2: CAR_getin_LHS (359),
    // CAR_getin_LHS_1 (361), CAR_jumpin_LHS (363), cached in the anim group.
    for (int32 Kind = 0; Kind < 3; ++Kind)
    {
        V.doorOffsets[static_cast<std::size_t>(Kind)] = VehicleAnimDoorOffset(Car, Kind);
    }
    if (Model.IsBike)
    {
        // A bike's ComputeAnimDoorOffsets(0): its get-in group's CAR_getin_LHS (UpdatePedCarTask
        // keeps it in DoorOffset).
        V.doorOffsets[0] = Car.DoorOffset;
    }
    V.boxMax = State.collision.boxMax;
    V.heightAboveRoad = State.frontHeightAboveRoad; // CAutomobile::GetHeightAboveRoad 0x6A62B0: +0x898
    V.isBus = (V.modelFlags & 2) != 0;
    V.isLowVehicle = (V.modelFlags & 4) != 0;
    // m_nCreatedBy: GetNearestCarDoor keeps a mission car's front passenger (0x652D3A).
    V.createdBy = ScriptWorld && ScriptWorld->IsMissionCar(&Car) ? 2 : 1;
    V.hasLeftFrontDoorNode = V.hasRightFrontDoorNode = false;
    for (const FSaVehicleFrame& Frame : Model.Frames)
    {
        if (Frame.Kind == ESaVehicleFrameKind::Door)
        {
            V.hasLeftFrontDoorNode |= Frame.Side == TEXT("lf");
            V.hasRightFrontDoorNode |= Frame.Side == TEXT("rf");
        }
    }
    V.passengerSeats = static_cast<std::uint8_t>(Session.bHasCrew ? Session.Crew.passengers.size() : 0);
    if (Session.bHasCrew)
    {
        V.driver.present = Session.Crew.driver.has_value();
        for (int32 Seat = 0; Seat < 8 && Seat < static_cast<int32>(Session.Crew.passengers.size()); ++Seat)
        {
            V.passengers[static_cast<std::size_t>(Seat)].present = SeatPed(Session.Crew, Seat) != nullptr;
        }
    }
    else if (ScriptWorld)
    {
        // A script car's peds (bug 309): CVehicle's m_pDriver / m_apPassengers with their flags,
        // m_nMaxPassengers of the model (CVehicleModelInfo::GetMaximumNumberOfPassengersFromNumberOfDoors).
        const TArray<FSaScriptWorld::FCarOccupant> Seated = ScriptWorld->CarOccupants(&Car);
        if (!Seated.IsEmpty())
        {
            int32 Doors = 0;
            for (const FSaVehicleFrame& Frame : Model.Frames)
            {
                Doors += Frame.Kind == ESaVehicleFrameKind::Door ? 1 : 0;
            }
            V.passengerSeats = static_cast<std::uint8_t>(
                sa::MaximumPassengers(State.modelId, 0, Doors, (V.modelFlags & 0x200) != 0, Model.BackSeat));
            for (const FSaScriptWorld::FCarOccupant& Ped : Seated)
            {
                sa::CarSeatOccupant& Seat = Ped.Seat == -1 ? V.driver : V.passengers[static_cast<std::size_t>(Ped.Seat)];
                Seat.present = true;
                Seat.dontDragMeOutCar = Ped.bDontDragMeOutCar;
                Seat.inSameGroupAsPed = Ped.bInPlayersGroup;
                Seat.getOutOfCarAnimFlag = Ped.bStayInCarOnJack;
            }
        }
    }
    return V;
}

sa::CarDoorWorld ASaBootstrapGameMode::CarDoorWorldFor(const ASaVehicle& Car)
{
    sa::CarDoorWorld World;
    const int32 Ignore = Car.PedWorldEntity;
    World.lineOfSightClear = [this](const sa::Vector3& A, const sa::Vector3& B)
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.objects = true;
        return Collision.GetIsLineOfSightClear(A, B, Query);
    };
    World.testSphere = [this, Ignore](const sa::Vector3& Centre, float Radius, bool bBuildings)
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = bBuildings;
        Query.vehicles = true;
        Query.objects = true;
        const std::int32_t Hit = Collision.TestSphereAgainstWorld(Centre, Radius, Ignore, Query);
        sa::CarDoorSphereHit Out;
        Out.hit = Hit >= 0;
        return Out;
    };
    World.verticalLine = [this](const sa::Vector3& From, float ToZ, float& ColZ)
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.objects = true;
        sa::ColPoint Point;
        std::int32_t Entity = -1;
        if (!Collision.ProcessVerticalLine(From, ToZ, Point, Entity, Query))
        {
            return false;
        }
        ColZ = Point.point.z;
        return true;
    };
    World.pathToDoorBlocked = [](const sa::Vector3&) { return false; }; // no trailers in the host
    return World;
}

bool ASaBootstrapGameMode::ChoosePlayerCarDoor(bool bLog)
{
    FSaVehicleSession& Session = *VehicleSession;
    const sa::CarDoorVehicle V = CarDoorVehicleOf(*Vehicle, Session);
    sa::CarDoorPed Ped;
    Ped.position = PedPhysics.matrix.position;
    sa::Vector3 Position{};
    std::int32_t Door = sa::car_door::None;
    bool bJumpOnSkipped = false;
    const bool bFound = sa::GetNearestCarDoor(Ped, V, CarDoorWorldFor(*Vehicle), Position, Door, &bJumpOnSkipped);
    static TSaPerRun<bool> bJumpOnLogged;
    if (bJumpOnSkipped && !bJumpOnLogged)
    {
        bJumpOnLogged = true;
        UE_LOG(LogSaCarJack, Display, TEXT("Car door: the jump-on from behind a motorbike or quad (door 18, "
            "CCarEnterExit::GetNearestCarDoor 0x652955) is not ported; the side doors are chosen."));
    }
    if (!bFound)
    {
        if (!bLog)
        {
            return false;
        }
        UE_LOG(LogSaCarJack, Display, TEXT("Car jack: no door of %s has room (CCarEnterExit::GetNearestCarDoor); the press does nothing."),
            *Vehicle->Model().Name);
        return false;
    }
    if (!bLog)
    {
        Session.Door = Door;
        return true;
    }
    Session.Door = Door;
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: %s door %d at %.2f, %.2f, %.2f, driver %s, passenger 0 %s."),
        *Vehicle->Model().Name, Door, Position.x, Position.y, Position.z, V.driver.present ? TEXT("in") : TEXT("none"),
        V.passengers[0].present ? TEXT("in") : TEXT("none"));
    return true;
}

void ASaBootstrapGameMode::StartCarJack()
{
    FSaVehicleSession& Session = *VehicleSession;
    Session.JackSeat = sa::kNoSeat;
    Session.JackVictimId = INDEX_NONE;
    const sa::CarDoorVehicle V = CarDoorVehicleOf(*Vehicle, Session);
    // CTaskComplexEnterCar::CreateNextSubTask after CTaskSimpleCarOpenDoorFromOutside (0x63EEBE):
    // a slow jack when the seat behind the door is taken by a ped of no group of the player's
    // who may be pulled out (traffic peds are both).
    if (!sa::IsCarSlowJackRequired(V, Session.Door))
    {
        return;
    }
    const int32 Seat = sa::ComputeSlowJackedSeat(V, Session.Door);
    if (!Session.bHasCrew)
    {
        StartScriptCarJack(V, Seat);
        return;
    }
    const sa::InCarPed* Victim = SeatPed(Session.Crew, Seat);
    if (!Victim)
    {
        return;
    }
    Session.JackSeat = Seat;
    Session.JackVictimId = OccupantId(Session.CrewCarId, Seat);
    FCarJackPed& Jacked = CarJackPeds.AddDefaulted_GetRef();
    Jacked.OccupantId = OccupantId(Session.CrewCarId, Seat);
    Jacked.Model = Victim->model;
    Jacked.PedType = Victim->pedType;
    Jacked.Car = Vehicle.Get();
    Jacked.Door = Session.Door;
    Jacked.Anim = sa::SlowBeDraggedOutAnim(Session.Door);
    Jacked.Event = sa::kDraggedOutCarEvent;
    Jacked.bWasDriver = Seat == -1;
    Jacked.Stage = 1;
    // CEventGroup::Add of CEventDraggedOutCar while the ped still sits in the car: the decision
    // maker of its ped stat takes its task now (in the vehicle's column), CEventHandler answers
    // once CTaskComplexCarSlowBeDraggedOutAndStandUp lets it (MakeAbortable refuses all but
    // urgent aborts, 0x6486F0), i.e. when it stands again.
    if (PedReactionsLoaded && PedDecisions)
    {
        sa::PedReactionProfile Profile;
        const sa::PopulationModel* Info = Streamed->PopGroups.Model(Victim->model);
        const sa::PedStat* Stat = Info ? Streamed->PopStats.GetPedStatByArrayIndex(static_cast<unsigned>(Info->pedStat)) : nullptr;
        Profile.decisionMakerType = Stat ? Stat->defaultDecisionMaker : 2;
        if (const sa::PedAcquaintances* Acquaintances = PedTypeTable.GetPedTypeAcquaintances(static_cast<unsigned>(Victim->pedType)))
        {
            Profile.acquaintances = *Acquaintances;
        }
        Jacked.Task = sa::DecideEditableEventTask(*PedDecisions, Profile, Victim->pedType, sa::kDraggedOutCarEvent, true,
            PedPhysics.pedType, true, Random);
    }
    Session.JackTask = Jacked.Task;
    // The ped's anim: CTaskSimpleCarSlowBeDraggedOut (CAR_jackedLHS / RHS), lined up at the door.
    if (TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Jacked.OccupantId))
    {
        PedAnims.BlendAnimation((*Found)->Clump, VehicleGroupForAnim(*Vehicle, Jacked.Anim), Jacked.Anim, 1000.f);
    }
    ClearSeat(Session.Crew, Seat);
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: pulling out the %s (model %d) through door %d; its CEventDraggedOutCar task %d."),
        Seat == -1 ? TEXT("driver") : TEXT("passenger"), Jacked.Model, Session.Door, Jacked.Task);
    // CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateFirstSubTask: the punch or head bang of the
    // ped's CAEPedAudioEntity, by the anim group and the door.
    if (Audio)
    {
        Audio->PedAudioEvent(Jacked.OccupantId, sa::GetPositionToOpenCarDoor(V, Session.Door),
            sa::CarSlowBeDraggedOutAudioEvent(static_cast<uint8>(Vehicle->Model().AnimGroup), Session.Door));
    }
}

void ASaBootstrapGameMode::SayCarJackLines()
{
    // CTaskSimpleCarSlowDragPedOut::ProcessPed (0x64E0EA) as the pull-out anim starts: the ped in
    // the seat or the player speaks, the other one if that line was refused.
    const FSaVehicleSession& Session = *VehicleSession;
    if (!Audio || !Vehicle || Session.JackSeat == sa::kNoSeat || Session.JackVictimId == INDEX_NONE)
    {
        return;
    }
    const int32 VictimId = Session.JackVictimId;
    const std::int16_t Type =
        sa::VehicleTypeForAudio(sa::GetVehicleAudioSettings(Vehicle->Physics().modelId).typeForName);
    sa::SlowDragPedOutSpeech(Type, Audio->PedFemaleForAudio(VictimId), Random,
        [this, VictimId](bool bJacker, std::int16_t Context)
        {
            return (bJacker ? Audio->PlayerSay(Context) : Audio->PedSay(VictimId, Context)) != -1;
        });
}

void ASaBootstrapGameMode::VehicleDriverSay(ASaVehicle* Car, int32 Context, float Probability)
{
    if (!Audio || !Car)
    {
        return;
    }
    if (Car == Vehicle.Get() && PlayerInVehicle) // the player only drives
    {
        Audio->PlayerSay(static_cast<std::int16_t>(Context), 0, Probability);
        return;
    }
    if (!Streamed)
    {
        return;
    }
    for (const FTrafficCar& Entry : Streamed->TrafficCars)
    {
        if (Entry.Actor.Get() == Car && Entry.Crew.driver)
        {
            AmbientPedSay(TrafficOccupantId(Entry.Id, -1), Context, Probability);
            return;
        }
    }
}

void ASaBootstrapGameMode::StartPassengersLeaving()
{
    FSaVehicleSession& Session = *VehicleSession;
    sa::CarDoorVehicle V = CarDoorVehicleOf(*Vehicle, Session);
    if (!Session.bHasCrew)
    {
        StartScriptPassengersLeaving(V);
        return;
    }
    for (const sa::CarLeavingPassenger& Leaving : sa::MakeUndraggedPassengerPedsLeaveCar(V, Session.JackSeat))
    {
        const sa::InCarPed* Ped = SeatPed(Session.Crew, Leaving.seat);
        if (!Ped)
        {
            continue;
        }
        std::int32_t Task = 200;
        if (PedReactionsLoaded && PedDecisions)
        {
            sa::PedReactionProfile Profile;
            const sa::PopulationModel* Info = Streamed->PopGroups.Model(Ped->model);
            const sa::PedStat* Stat = Info ? Streamed->PopStats.GetPedStatByArrayIndex(static_cast<unsigned>(Info->pedStat)) : nullptr;
            Profile.decisionMakerType = Stat ? Stat->defaultDecisionMaker : 2;
            Task = sa::DecideEditableEventTask(*PedDecisions, Profile, Ped->pedType, sa::kPedEnteredMyVehicleEvent, true,
                PedPhysics.pedType, true, Random);
        }
        sa::PedReactionEvent Event;
        Event.type = sa::kPedEnteredMyVehicleEvent;
        Event.source = {sa::PedThreat::Kind::Ped, kPlayerThreatId};
        Event.taskId = Task;
        sa::PedEnteredVehicleInputs In;
        In.vehicleAnimGroup = V.animGroup;
        const sa::PedEnteredVehicleResponse Response = sa::ComputePedEnteredVehicleResponse(Event, In, Random);
        UE_LOG(LogSaCarJack, Display, TEXT("Car jack: passenger in seat %d (model %d) gets CEventPedEnteredMyVehicle: task %d, response %d, delay %d ms."),
            Leaving.seat, Ped->model, Task, static_cast<int32>(Response.kind), Response.delay);
        using K = sa::PedEnteredVehicleResponse::Kind;
        if (Response.kind == K::None)
        {
            continue; // it stays in the player's car
        }
        if (Response.kind == K::KillPedOnFoot || Response.kind == K::DestroyCar || Response.kind == K::KillCriminal)
        {
            UE_LOG(LogSaCarJack, Display,
                TEXT("Car jack: response task %d of a passenger (fight) is not ported; it gets out and flees instead."), Response.task);
        }
        FCarJackPed& Out = CarJackPeds.AddDefaulted_GetRef();
        Out.OccupantId = OccupantId(Session.CrewCarId, Leaving.seat);
        Out.Model = Ped->model;
        Out.PedType = Ped->pedType;
        Out.Car = Vehicle.Get();
        Out.Door = Leaving.door;
        // CTaskSimpleCarGetOut: CAR_getout_LHS / RHS of the front doors, _1 of the rear ones.
        const bool bRight = Leaving.door == sa::car_door::RightFront || Leaving.door == sa::car_door::RightRear;
        const bool bRear = Leaving.door == sa::car_door::LeftRear || Leaving.door == sa::car_door::RightRear;
        Out.Anim = (bRear ? 375 : sa::car_anim::GetOutLhs) + (bRight ? 1 : 0);
        Out.Event = sa::kPedEnteredMyVehicleEvent;
        Out.Task = Response.kind == K::LeaveCarAndWander || Response.kind == K::LeaveCar ? sa::ped_task::Wander
                                                                                         : sa::ped_task::SmartFleeEntity;
        Out.DelaySeconds = Response.delay / 1000.f;
        Out.Stage = 0;
        ClearSeat(Session.Crew, Leaving.seat);
    }
}

void ASaBootstrapGameMode::StartDriverLeaving()
{
    FSaVehicleSession& Session = *VehicleSession;
    if (!Session.bHasCrew)
    {
        StartScriptDriverLeaving();
        return;
    }
    const sa::InCarPed* Driver = SeatPed(Session.Crew, -1);
    if (!Driver)
    {
        return;
    }
    // CTaskComplexEnterCar after CTaskSimpleCarGetIn through door 8 (0x63F4FB): the driver gets
    // CEventDraggedOutCar (wasDriver) and CTaskComplexLeaveCar through its own door.
    const sa::CarDoorVehicle V = CarDoorVehicleOf(*Vehicle, Session);
    FCarJackPed& Out = CarJackPeds.AddDefaulted_GetRef();
    Out.OccupantId = OccupantId(Session.CrewCarId, -1);
    Out.Model = Driver->model;
    Out.PedType = Driver->pedType;
    Out.Car = Vehicle.Get();
    Out.Door = sa::ComputeTargetDoorToExit(V, -1);
    Out.Anim = Out.Door == sa::car_door::RightFront ? sa::car_anim::GetOutRhs : sa::car_anim::GetOutLhs;
    Out.Event = sa::kDraggedOutCarEvent;
    Out.bWasDriver = true;
    if (PedReactionsLoaded && PedDecisions)
    {
        sa::PedReactionProfile Profile;
        const sa::PopulationModel* Info = Streamed->PopGroups.Model(Driver->model);
        const sa::PedStat* Stat = Info ? Streamed->PopStats.GetPedStatByArrayIndex(static_cast<unsigned>(Info->pedStat)) : nullptr;
        Profile.decisionMakerType = Stat ? Stat->defaultDecisionMaker : 2;
        Out.Task = sa::DecideEditableEventTask(*PedDecisions, Profile, Driver->pedType, sa::kDraggedOutCarEvent, true,
            PedPhysics.pedType, true, Random);
    }
    Out.Stage = 0;
    ClearSeat(Session.Crew, -1);
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: the driver (model %d) gets out through door %d; its CEventDraggedOutCar task %d."),
        Out.Model, Out.Door, Out.Task);
}

void ASaBootstrapGameMode::StepCarJack(float StepSeconds)
{
    if (!Streamed)
    {
        return;
    }
    // The occupants still seated in the player's car keep their sit anims (StepTrafficCrew does
    // what the traffic did for them).
    if (VehicleSession && VehicleSession->bHasCrew && Vehicle)
    {
        FTrafficCar Seated;
        Seated.Actor = Vehicle.Get();
        Seated.Model = VehicleSession->CrewModel;
        Seated.Id = VehicleSession->CrewCarId;
        Seated.Crew = VehicleSession->Crew;
        StepTrafficCrew(Seated, StepSeconds);
    }
    for (int32 Index = CarJackPeds.Num() - 1; Index >= 0; --Index)
    {
        FCarJackPed& Jacked = CarJackPeds[Index];
        ASaVehicle* Car = Jacked.Car.Get();
        TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Jacked.OccupantId);
        // A ped that leaves its seat never to reach the population releases the model reference
        // its crew seat held (the population's peds hold theirs, sa::Population::Update).
        const auto ReleaseModel = [this](int32 Model)
        {
            if (sa::PopulationModel* Info = Streamed->PopGroups.Model(Model))
            {
                --Info->references;
            }
        };
        if (Jacked.ScriptPed && Jacked.Stage <= 1 && (!Car || !Found))
        {
            // A script ped not drawn (no cooked mesh) or whose car is gone: out at its door at once.
            if (Car && ScriptWorld && ScriptWorld->IsScriptPed(Jacked.ScriptPed))
            {
                FSaVehicleSession Empty;
                const sa::Vector3 Door = sa::GetPositionToOpenCarDoor(
                    CarDoorVehicleOf(*Car, VehicleSession && Vehicle.Get() == Car ? *VehicleSession : Empty), Jacked.Door);
                ScriptWorld->PutOutOfCarForCarJack(Jacked.ScriptPed, {Door.x, Door.y, Door.z + 1.f}, HeadingOf(Car->Physics().matrix));
            }
            if (ScriptWorld)
            {
                ScriptWorld->ReleaseFromCarJack(Jacked.ScriptPed);
            }
            CarJackPeds.RemoveAtSwap(Index);
            continue;
        }
        if (Jacked.ScriptPed && Jacked.Stage >= 2)
        {
            if (StepScriptCarJackPed(Jacked))
            {
                CarJackPeds.RemoveAtSwap(Index);
            }
            continue;
        }
        if (Jacked.Stage <= 1 && (!Car || !Found))
        {
            ReleaseModel(Jacked.Model);
            CarJackPeds.RemoveAtSwap(Index);
            continue;
        }
        if (Jacked.Stage == 0)
        {
            Jacked.DelaySeconds -= StepSeconds;
            if (Jacked.DelaySeconds <= 0.f)
            {
                PedAnims.BlendAnimation((*Found)->Clump, VehicleGroupForAnim(*Car, Jacked.Anim), Jacked.Anim, 1000.f);
                Jacked.Stage = 1;
            }
        }
        if (Jacked.Stage == 1)
        {
            // Lined up at its door (CTaskUtilityLineUpPedWithCar is not ported: the ped is put at the
            // door with the car's heading), the anim carries it out of the seat.
            FStreamedState::FAmbientPed& Ambient = **Found;
            sa::CarDoorVehicle V;
            if (VehicleSession && Vehicle.Get() == Car)
            {
                V = CarDoorVehicleOf(*Car, *VehicleSession);
            }
            else
            {
                FSaVehicleSession Empty;
                V = CarDoorVehicleOf(*Car, Empty);
            }
            const sa::Vector3 Door = sa::GetPositionToOpenCarDoor(V, Jacked.Door);
            const sa::Matrix& M = Car->Physics().matrix;
            const sa::Vector3 Rel{Door.x - M.position.x, Door.y - M.position.y, Door.z - M.position.z};
            const sa::Vector3 Local{Rel.x * M.right.x + Rel.y * M.right.y + Rel.z * M.right.z,
                Rel.x * M.forward.x + Rel.y * M.forward.y + Rel.z * M.forward.z,
                Rel.x * M.up.x + Rel.y * M.up.y + Rel.z * M.up.z};
            Ambient.InCarLocal = FTransform(FQuat::Identity, FVector(Local.x * 100., -Local.y * 100., Local.z * 100.));
            Ambient.Clump.Update(StepSeconds, true);
            sa::PopulationPed Snapshot;
            Snapshot.id = Jacked.OccupantId;
            Snapshot.model = Jacked.Model;
            Snapshot.position = Door;
            Snapshot.heading = HeadingOf(M);
            SnapshotAmbientPed(Snapshot);
            if (Audio)
            {
                Audio->UpdatePedAudio(Jacked.OccupantId, Door);
                Audio->PedSpeechState(Jacked.OccupantId, Door, true);
            }
            if (!AnimFinished(Ambient.Clump, Jacked.Anim))
            {
                continue;
            }
            // CTaskSimpleCarSetPedSlowDraggedOut / CTaskSimpleCarSetPedOut: out of the car, on foot.
            sa::Matrix PedMatrix = M;
            PedMatrix.position = Door;
            sa::Vector3 Place = Door;
            if (Jacked.Event == sa::kDraggedOutCarEvent && Jacked.Anim == sa::SlowBeDraggedOutAnim(Jacked.Door))
            {
                // CTaskSimpleCarSetPedSlowDraggedOut::ProcessPed (0x64C3FE): ComputeAnimDoorOffsets
                // ANIM_OFFSET_JACKED_RHS (6) for the right doors, else JACKED_LHS (5).
                const bool bRightDoor = Jacked.Door == sa::car_door::RightFront || Jacked.Door == sa::car_door::RightRear;
                const sa::Vector3 JackedOffset = VehicleAnimDoorOffset(*Car, bRightDoor ? 6 : 5);
                const sa::Vector3 GetUpOffset = RootTranslation(PedAnims, 0, 0x70, false);
                Place = sa::SlowDraggedOutPosition(PedMatrix, JackedOffset, GetUpOffset);
            }
            // CPedPlacement::FindZCoorForPed is not ported: the ground under the place plus 1 m.
            bool bGround = false;
            const float Ground = Collision.FindGroundZFor3DCoord({Place.x, Place.y, Place.z + 1.f}, &bGround);
            if (bGround)
            {
                Place.z = Ground + 1.f;
            }
            if (Jacked.ScriptPed)
            {
                // The script's CPed itself leaves the seat: the same handle on foot (bug 309).
                const sa::AnimBlendAssociation* Out = sa::RpAnimBlendClumpGetAssociation(Ambient.Clump, Jacked.Anim);
                const std::uint16_t OutFlags = Out ? Out->flags : 0;
                const bool bSlowDragged = Jacked.Event == sa::kDraggedOutCarEvent && Jacked.Anim == sa::SlowBeDraggedOutAnim(Jacked.Door);
                ScriptWorld->PutOutOfCarForCarJack(Jacked.ScriptPed, Place, HeadingOf(M));
                UE_LOG(LogSaCarJack, Display, TEXT("Car jack: script ped %d (model %d) is out of the car at %.2f, %.2f, %.2f."),
                    Jacked.ScriptPed, Jacked.Model, Place.x, Place.y, Place.z);
                TUniquePtr<FStreamedState::FAmbientPed>* OnFoot = Streamed->AmbientPeds.Find(Jacked.OccupantId);
                if (bSlowDragged && sa::CarSlowBeDraggedOutNext(kPedStateIdle, Jacked.Health) == sa::SlowBeDraggedOutNext::Death)
                {
                    // Killed in the seat: CEventDeath, it lies in FLOOR_HIT / FLOOR_HIT_F; the
                    // script ped host keeps its clips (no move clip).
                    if (OnFoot && *OnFoot)
                    {
                        PedAnims.BlendAnimation((*OnFoot)->Clump, 0, sa::SlowBeDraggedOutFloorAnim(OutFlags), 1000.f);
                    }
                    ScriptWorld->ReleaseFromCarJack(Jacked.ScriptPed, true);
                    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: script ped %d was killed in the seat (health %.1f); it lies out of the car."),
                        Jacked.ScriptPed, Jacked.Health);
                    CarJackPeds.RemoveAtSwap(Index);
                    continue;
                }
                if (bSlowDragged && OnFoot && *OnFoot)
                {
                    // CTaskComplexGetUpAndStandStill: GETUP_0 (112), drawn by the script ped host.
                    PedAnims.BlendAnimation((*OnFoot)->Clump, 0, 112, 1000.f);
                    ScriptWorld->ReleaseFromCarJack(Jacked.ScriptPed, true);
                    Jacked.Stage = 2;
                    continue;
                }
                ScriptWorld->ReleaseFromCarJack(Jacked.ScriptPed);
                Jacked.Stage = 3;
                if (StepScriptCarJackPed(Jacked))
                {
                    CarJackPeds.RemoveAtSwap(Index);
                }
                continue;
            }
            // The exe's CPed stays the same ped out of the car; here a new one replaces it, so the
            // seated ped's state that stays on the CPed is kept first (bug 177).
            sa::PedPhysicsState Seated;
            if (const sa::PedPhysicsState* SeatedState = AmbientPedState(Jacked.OccupantId))
            {
                Seated = *SeatedState;
            }
            const sa::AnimBlendAssociation* JackedAssoc = sa::RpAnimBlendClumpGetAssociation(Ambient.Clump, Jacked.Anim);
            const std::uint16_t JackedFlags = JackedAssoc ? JackedAssoc->flags : 0;
            // CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateNextSubTask (0x6488F0) after
            // CTaskSimpleCarSetPedSlowDraggedOut set PEDSTATE_IDLE: a ped killed in the seat
            // (health 0, bug 200) gets CEventDeath instead of getting up.
            const bool bSlowDrag = Jacked.Event == sa::kDraggedOutCarEvent && Jacked.Anim == sa::SlowBeDraggedOutAnim(Jacked.Door);
            const bool bDeadOut = bSlowDrag &&
                sa::CarSlowBeDraggedOutNext(kPedStateIdle, Seated.health) == sa::SlowBeDraggedOutNext::Death;
            if (AActor* Actor = Ambient.Mesh.IsValid() ? Ambient.Mesh->GetOwner() : nullptr)
            {
                Actor->Destroy();
            }
            RemoveAmbientPedPhysics(Jacked.OccupantId);
            InCarOccupants.Remove(Jacked.OccupantId);
            Streamed->AmbientPeds.Remove(Jacked.OccupantId);
            sa::PopulationPed Ped;
            Ped.id = NextCarJackPedId--;
            Ped.model = Jacked.Model;
            Ped.pedType = Jacked.PedType;
            Ped.position = Place;
            Ped.heading = HeadingOf(M);
            const TStrongObjectPtr<USkeletalMesh>* Mesh = Streamed->PedMeshes.Find(Jacked.Model);
            AActor* Actor = Mesh && Mesh->IsValid() ? SpawnAmbientPed(Ped, Mesh->Get()) : nullptr;
            if (!Actor)
            {
                UE_LOG(LogSaCarJack, Warning, TEXT("Car jack: model %d has no mesh; the ped out of the car is not drawn."), Jacked.Model);
                ReleaseModel(Jacked.Model);
                CarJackPeds.RemoveAtSwap(Index);
                continue;
            }
            if (TUniquePtr<FStreamedState::FAmbientPed>* OnFoot = Streamed->AmbientPeds.Find(Ped.id);
                OnFoot && *OnFoot && (*OnFoot)->Physics)
            {
                // CPed::RemoveBodyPart's head stays off (RemoveBodyPart.h, KeepRemovedBodyPart).
                sa::KeepRemovedBodyPart(Seated, (*OnFoot)->Physics->State);
                if (sa::HeadRemoved(Seated))
                {
                    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: population ped %d keeps its removed head out of the car."), Ped.id);
                }
            }
            else if (sa::HeadRemoved(Seated))
            {
                UE_LOG(LogSaCarJack, Warning, TEXT("Car jack: population ped %d has no ped state; its removed head is not kept."), Ped.id);
            }
            Streamed->PedPopulation.Peds().push_back(Ped);
            Streamed->PopulationActors.Add(Ped.id, Actor);
            Jacked.PopulationId = Ped.id;
            if (Audio)
            {
                Audio->MovePedSpeech(Jacked.OccupantId, Ped.id); // the same CPed and voice on foot
            }
            UE_LOG(LogSaCarJack, Display, TEXT("Car jack: model %d is out of the car at %.2f, %.2f, %.2f (population ped %d)."),
                Jacked.Model, Place.x, Place.y, Place.z, Ped.id);
            if (bDeadOut)
            {
                // CTaskSimpleCarSlowBeDraggedOut left it in FLOOR_HIT / FLOOR_HIT_F (0x64E1B5);
                // CEventDeath's response CTaskSimpleDead keeps the body there (SaBootstrapAmbientPeds.cpp).
                TUniquePtr<FStreamedState::FAmbientPed>* OnFoot = Streamed->AmbientPeds.Find(Ped.id);
                const std::int32_t FloorAnim = sa::SlowBeDraggedOutFloorAnim(JackedFlags);
                if (OnFoot && *OnFoot)
                {
                    PedAnims.BlendAnimation((*OnFoot)->Clump, 0, FloorAnim, 1000.f);
                }
                if (OnFoot && *OnFoot && (*OnFoot)->Physics)
                {
                    FAmbientPedPhysics& Body = *(*OnFoot)->Physics;
                    Body.State.health = Seated.health;
                    Body.bDead = true;
                    StartDeadPedBlood(Ped.id); // CTaskSimpleDead with CEventDeath's time
                    ReportAmbientAccident(Ped.id); // and its CAccidentManager::ReportAccident
                }
                UE_LOG(LogSaCarJack, Display,
                    TEXT("Car jack: population ped %d was killed in the seat (health %.1f); out of the car it gets CEventDeath, lies in anim %d and stays dead (CTaskSimpleDead)."),
                    Ped.id, Seated.health, FloorAnim);
                CarJackPeds.RemoveAtSwap(Index);
                continue;
            }
            if (bSlowDrag)
            {
                // CTaskComplexGetUpAndStandStill after the pull-out: the get-up anim (GETUP_0, 112).
                if (TUniquePtr<FStreamedState::FAmbientPed>* OnFoot = Streamed->AmbientPeds.Find(Ped.id))
                {
                    PedAnims.BlendAnimation((*OnFoot)->Clump, 0, 112, 1000.f);
                }
                Jacked.Stage = 2;
                continue;
            }
            Jacked.Stage = 3;
        }
        TUniquePtr<FStreamedState::FAmbientPed>* OnFoot = Streamed->AmbientPeds.Find(Jacked.PopulationId);
        if (!OnFoot || !(*OnFoot)->Physics)
        {
            CarJackPeds.RemoveAtSwap(Index);
            continue;
        }
        FAmbientPedPhysics& Physics = *(*OnFoot)->Physics;
        if (Jacked.Stage == 2)
        {
            Physics.bStanding = true; // no wander while it gets up
            if (!AnimFinished((*OnFoot)->Clump, 112))
            {
                continue;
            }
            Physics.bStanding = false;
            Jacked.Stage = 3;
        }
        // The response: CEventHandler::ComputeDraggedOutCarResponse for the pulled-out ped, the
        // flee or wander of CTaskComplexLeaveCarAndFlee / ...AndWander for a passenger.
        sa::PedReactionEvent Event;
        Event.type = Jacked.Event;
        Event.source = {sa::PedThreat::Kind::Ped, kPlayerThreatId};
        Event.taskId = Jacked.Task;
        sa::PedResponse Response;
        if (Jacked.Event == sa::kDraggedOutCarEvent)
        {
            sa::DraggedOutCarInputs In;
            In.vehicleAnimGroup = Car ? static_cast<std::uint8_t>(Car->Physics().handling.animGroup) : 0;
            In.wasDriver = Jacked.bWasDriver;
            const sa::DraggedOutCarResponse Answer = sa::ComputeDraggedOutCarResponse(Event, In, Random);
            Response = Answer.response;
            if (Answer.says)
            {
                // 0x4BCF0C, 0x4BD3EF: the ped's CPed::Say(CTX_GLOBAL_JACKED_ON_STREET).
                AmbientPedSay(Jacked.PopulationId, sa::speech_context::kJackedOnStreet);
            }
            if (Answer.response.kind == sa::PedResponse::Kind::NotPorted)
            {
                // The fight (CTaskComplexKillPedOnFoot), getting back in, stealing the car back and
                // destroying it are not ported: the ped flees from the carjacker instead.
                UE_LOG(LogSaCarJack, Display,
                    TEXT("Car jack: CEventDraggedOutCar response task %d is not ported (fight / get back in); population ped %d flees instead."),
                    Answer.task, Jacked.PopulationId);
                Event.taskId = sa::ped_task::SmartFleeEntity;
                Response = sa::ComputeDraggedOutCarResponse(Event, In, Random).response;
            }
        }
        else if (Jacked.Task == sa::ped_task::SmartFleeEntity)
        {
            // CTaskComplexLeaveCarAndFlee flees the car's position (CTaskComplexSmartFleePoint), which
            // the reactions have not: the ped flees the player who took the car.
            Response.kind = sa::PedResponse::Kind::SmartFleeEntity;
            Response.task = sa::ped_task::SmartFleeEntity;
            Response.source = Event.source;
        }
        if (Response.kind != sa::PedResponse::Kind::None)
        {
            const bool bStarted = Physics.Intelligence.StartReactionResponse(*Physics.Context, Event, Response);
            UE_LOG(LogSaCarJack, Display, TEXT("Car jack: population ped %d (model %d) answers event %d with task %d%s."),
                Jacked.PopulationId, Jacked.Model, Jacked.Event, Response.task, bStarted ? TEXT("") : TEXT(" (not started)"));
        }
        else
        {
            UE_LOG(LogSaCarJack, Display, TEXT("Car jack: population ped %d (model %d) wanders off."), Jacked.PopulationId, Jacked.Model);
        }
        CarJackPeds.RemoveAtSwap(Index);
    }
}

std::int32_t ASaBootstrapGameMode::ScriptOccupantEventTask(const FSaScriptWorld::FCarOccupant& Ped, std::int32_t EventType)
{
    if (!PedReactionsLoaded || !PedDecisions)
    {
        return 200;
    }
    // CPed::SetCharCreatedBy (0x5E47E0): a mission ped's decision maker type is -1, CDecisionMakerTypes'
    // m_norm for mission peds (PedDecisionMakers::kDefault with createdByMission).
    sa::PedReactionProfile Profile;
    Profile.decisionMakerType = sa::PedDecisionMakers::kDefault;
    Profile.createdByMission = true;
    if (const sa::PedAcquaintances* Acquaintances = PedTypeTable.GetPedTypeAcquaintances(static_cast<unsigned>(Ped.PedType)))
    {
        Profile.acquaintances = *Acquaintances;
    }
    static TSaPerRun<bool> bLogged;
    if (Ped.bScriptDecisionMaker && !bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaCarJack, Display, TEXT("Car jack: SET_CHAR_DECISION_MAKER of script ped %d is not read; the mission peds' default "
            "decision maker answers its events."), Ped.Handle);
    }
    return sa::DecideEditableEventTask(*PedDecisions, Profile, Ped.PedType, EventType, true, PedPhysics.pedType, true, Random);
}

void ASaBootstrapGameMode::StartScriptCarJack(const sa::CarDoorVehicle& V, int32 Seat)
{
    FSaVehicleSession& Session = *VehicleSession;
    if (!ScriptWorld)
    {
        return;
    }
    const TArray<FSaScriptWorld::FCarOccupant> Seated = ScriptWorld->CarOccupants(Vehicle.Get());
    const FSaScriptWorld::FCarOccupant* Victim = ScriptSeatPed(Seated, Seat);
    if (!Victim)
    {
        return;
    }
    if (Victim->bInPlayersGroup || Victim->bDontDragMeOutCar)
    {
        // 0x63EEBE / 0x63FC41: a ped of the player's group or one that may not be dragged out
        // stays; a driver's door is closed again from outside (CTaskSimpleCarCloseDoorFromOutside
        // is not ported: the player stands at the open door) and the entry ends.
        UE_LOG(LogSaCarJack, Display, TEXT("Car jack: script ped %d in seat %d may not be dragged out (%s); the player gives up at the door."),
            Victim->Handle, Seat, Victim->bInPlayersGroup ? TEXT("the player's group") : TEXT("bDontDragMeOutCar"));
        Session.QuitAfterDraggingPedOut = true;
        return;
    }
    // CTaskComplexEnterCar::CreateDragPedOutSubTask: AddTaskPrimaryMaybeInGroup(
    // CTaskComplexCarSlowBeDraggedOutAndStandUp) replaces the script's task, and CEventDraggedOutCar.
    Session.JackSeat = Seat;
    Session.JackVictimId = Victim->DrawId;
    FCarJackPed& Jacked = CarJackPeds.AddDefaulted_GetRef();
    Jacked.ScriptPed = Victim->Handle;
    Jacked.OccupantId = Victim->DrawId;
    Jacked.Model = Victim->DrawModel;
    Jacked.PedType = Victim->PedType;
    Jacked.Health = Victim->Health;
    Jacked.Car = Vehicle.Get();
    Jacked.Door = Session.Door;
    Jacked.Anim = sa::SlowBeDraggedOutAnim(Session.Door);
    Jacked.Event = sa::kDraggedOutCarEvent;
    Jacked.bWasDriver = Seat == -1;
    Jacked.Stage = 1;
    Jacked.Task = ScriptOccupantEventTask(*Victim, sa::kDraggedOutCarEvent);
    Session.JackTask = Jacked.Task;
    ScriptWorld->HoldForCarJack(Victim->Handle, true);
    if (TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed ? Streamed->AmbientPeds.Find(Jacked.OccupantId) : nullptr)
    {
        PedAnims.BlendAnimation((*Found)->Clump, VehicleGroupForAnim(*Vehicle, Jacked.Anim), Jacked.Anim, 1000.f);
    }
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: pulling out the script %s %d (model %d) through door %d; its CEventDraggedOutCar task %d."),
        Seat == -1 ? TEXT("driver") : TEXT("passenger"), Victim->Handle, Victim->Model, Session.Door, Jacked.Task);
    if (Audio)
    {
        Audio->PedAudioEvent(Jacked.OccupantId, sa::GetPositionToOpenCarDoor(V, Session.Door),
            sa::CarSlowBeDraggedOutAudioEvent(static_cast<uint8>(Vehicle->Model().AnimGroup), Session.Door));
    }
}

void ASaBootstrapGameMode::StartScriptPassengersLeaving(const sa::CarDoorVehicle& V)
{
    const FSaVehicleSession& Session = *VehicleSession;
    if (!ScriptWorld)
    {
        return;
    }
    const TArray<FSaScriptWorld::FCarOccupant> Seated = ScriptWorld->CarOccupants(Vehicle.Get());
    for (const sa::CarLeavingPassenger& Leaving : sa::MakeUndraggedPassengerPedsLeaveCar(V, Session.JackSeat))
    {
        const FSaScriptWorld::FCarOccupant* Ped = ScriptSeatPed(Seated, Leaving.seat);
        if (!Ped)
        {
            continue;
        }
        // CEventPedEnteredMyVehicle (0x4AEAC0) through the ped's decision maker.
        sa::PedReactionEvent Event;
        Event.type = sa::kPedEnteredMyVehicleEvent;
        Event.source = {sa::PedThreat::Kind::Ped, kPlayerThreatId};
        Event.taskId = ScriptOccupantEventTask(*Ped, sa::kPedEnteredMyVehicleEvent);
        sa::PedEnteredVehicleInputs In;
        In.vehicleAnimGroup = V.animGroup;
        const sa::PedEnteredVehicleResponse Response = sa::ComputePedEnteredVehicleResponse(Event, In, Random);
        UE_LOG(LogSaCarJack, Display, TEXT("Car jack: script passenger %d in seat %d gets CEventPedEnteredMyVehicle: task %d, response %d, delay %d ms."),
            Ped->Handle, Leaving.seat, Event.taskId, static_cast<int32>(Response.kind), Response.delay);
        using K = sa::PedEnteredVehicleResponse::Kind;
        if (Response.kind == K::None)
        {
            continue; // it stays in the player's car
        }
        FCarJackPed& Out = CarJackPeds.AddDefaulted_GetRef();
        Out.ScriptPed = Ped->Handle;
        Out.OccupantId = Ped->DrawId;
        Out.Model = Ped->DrawModel;
        Out.PedType = Ped->PedType;
        Out.Health = Ped->Health;
        Out.Car = Vehicle.Get();
        Out.Door = Leaving.door;
        const bool bRight = Leaving.door == sa::car_door::RightFront || Leaving.door == sa::car_door::RightRear;
        const bool bRear = Leaving.door == sa::car_door::LeftRear || Leaving.door == sa::car_door::RightRear;
        Out.Anim = (bRear ? 375 : sa::car_anim::GetOutLhs) + (bRight ? 1 : 0);
        Out.Event = sa::kPedEnteredMyVehicleEvent;
        Out.Task = Response.task;
        Out.DelaySeconds = Response.delay / 1000.f;
        Out.Stage = 0;
        // The response is an event response task: the script's primary task stays for later.
        ScriptWorld->HoldForCarJack(Ped->Handle, false);
    }
}

void ASaBootstrapGameMode::StartScriptDriverLeaving()
{
    FSaVehicleSession& Session = *VehicleSession;
    if (!ScriptWorld)
    {
        return;
    }
    const TArray<FSaScriptWorld::FCarOccupant> Seated = ScriptWorld->CarOccupants(Vehicle.Get());
    const FSaScriptWorld::FCarOccupant* Driver = ScriptSeatPed(Seated, -1);
    if (!Driver)
    {
        return;
    }
    // 0x63F4FB: CEventDraggedOutCar (wasDriver); its response CTaskComplexLeaveCar through its door.
    const sa::CarDoorVehicle V = CarDoorVehicleOf(*Vehicle, Session);
    FCarJackPed& Out = CarJackPeds.AddDefaulted_GetRef();
    Out.ScriptPed = Driver->Handle;
    Out.OccupantId = Driver->DrawId;
    Out.Model = Driver->DrawModel;
    Out.PedType = Driver->PedType;
    Out.Health = Driver->Health;
    Out.Car = Vehicle.Get();
    Out.Door = sa::ComputeTargetDoorToExit(V, -1);
    Out.Anim = Out.Door == sa::car_door::RightFront ? sa::car_anim::GetOutRhs : sa::car_anim::GetOutLhs;
    Out.Event = sa::kDraggedOutCarEvent;
    Out.bWasDriver = true;
    Out.Task = ScriptOccupantEventTask(*Driver, sa::kDraggedOutCarEvent);
    Out.Stage = 0;
    ScriptWorld->HoldForCarJack(Driver->Handle, false);
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: the script driver %d (model %d) gets out through door %d; its CEventDraggedOutCar task %d."),
        Driver->Handle, Driver->Model, Out.Door, Out.Task);
}

bool ASaBootstrapGameMode::StepScriptCarJackPed(FCarJackPed& Jacked)
{
    if (!ScriptWorld || !ScriptWorld->IsScriptPed(Jacked.ScriptPed))
    {
        return true;
    }
    if (Jacked.Stage == 2)
    {
        // Getting up: the script ped host draws it with its clips held (no move clip).
        TUniquePtr<FStreamedState::FAmbientPed>* OnFoot = Streamed->AmbientPeds.Find(Jacked.OccupantId);
        if (OnFoot && *OnFoot && !AnimFinished((*OnFoot)->Clump, 112))
        {
            return false;
        }
        ScriptWorld->ReleaseFromCarJack(Jacked.ScriptPed);
        Jacked.Stage = 3;
    }
    // The response the ped's decision maker took (ComputeDraggedOutCarResponse for the pulled-out
    // ped or the driver, ComputePedEnteredVehicleResponse's for a passenger).
    int32 Task = Jacked.Task;
    if (Jacked.Event == sa::kDraggedOutCarEvent)
    {
        sa::PedReactionEvent Event;
        Event.type = Jacked.Event;
        Event.source = {sa::PedThreat::Kind::Ped, kPlayerThreatId};
        Event.taskId = Jacked.Task;
        sa::DraggedOutCarInputs In;
        ASaVehicle* Car = Jacked.Car.Get();
        In.vehicleAnimGroup = Car ? static_cast<std::uint8_t>(Car->Physics().handling.animGroup) : 0;
        In.wasDriver = Jacked.bWasDriver;
        Task = sa::ComputeDraggedOutCarResponse(Event, In, Random).task;
    }
    // Not ported: the script peds have no event responses in the port (FSaScriptPedHost runs only
    // their scripted tasks), so the response task is not run; the ped stands where it got out.
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: script ped %d answers event %d with task %d; the script peds' event responses "
        "are not run (it stands)."), Jacked.ScriptPed, Jacked.Event, Task);
    return true;
}

void ASaBootstrapGameMode::SpawnCarJackTestCar()
{
    // -SaCarJackCarAt=x,y,heading[,simple[,speed]]: for unattended checks, one car of the first
    // loaded traffic model that is an automobile, made like a traffic car (with CTrafficOccupants'
    // crew) but parked: real physics, cruise speed 0. With "simple" it is on rails (STATUS_SIMPLE)
    // without a route, as CCarCtrl::StopCarIfNodesAreInvalid keeps it, with the move speed of a
    // car on rails along its heading (game units per 1/50 s; 0 by default). It is a car of
    // CCarCtrl's random cars like the others.
    if (bCarJackTestCarDone || !Streamed || !Streamed->VehicleData)
    {
        return;
    }
    FString Text;
    if (!FParse::Value(SaCommandLine(), TEXT("SaCarJackCarAt="), Text, false))
    {
        bCarJackTestCarDone = true;
        return;
    }
    TArray<FString> Parts;
    Text.ParseIntoArray(Parts, TEXT(","));
    const bool bSimple = (Parts.Num() == 4 || Parts.Num() == 5) && Parts[3].TrimStartAndEnd() == TEXT("simple");
    const float RailsSpeed = Parts.Num() == 5 ? FCString::Atof(*Parts[4]) : 0.f;
    if (Parts.Num() != 3 && !bSimple)
    {
        bCarJackTestCarDone = true;
        UE_LOG(LogSaCarJack, Warning, TEXT("Car jack: -SaCarJackCarAt wants x,y,heading[,simple[,speed]]."));
        return;
    }
    const TSharedPtr<FSaVehicleModel>* Chosen = nullptr;
    int32 ModelId = -1;
    // The test car is a civilian automobile: a law enforcement model (CVehicle::
    // IsLawEnforcementVehicle) has a cop crew whose decision maker answers CEventDraggedOutCar
    // differently, and police traffic streams those models in first in some zones (bug 303).
    for (const TPair<int32, TSharedPtr<FSaVehicleModel>>& Entry : Streamed->CarModels)
    {
        const FSaVehicleModel* M = Entry.Value.Get();
        if (M && !M->IsBike && !M->Boat && !M->Heli && !M->Plane && !M->Train && !sa::police::IsLawEnforcementVehicle(Entry.Key) &&
            Streamed->PedMeshes.Num() > 0)
        {
            Chosen = &Entry.Value;
            ModelId = Entry.Key;
            break;
        }
    }
    if (!Chosen)
    {
        return; // no car model streamed in yet
    }
    const float X = FCString::Atof(*Parts[0]), Y = FCString::Atof(*Parts[1]);
    bool bGround = false;
    const float Ground = Collision.FindGroundZFor3DCoord({X, Y, GtaOrigin.z + 50.f}, &bGround);
    if (!bGround)
    {
        return; // the collision there is not in yet
    }
    bCarJackTestCarDone = true;
    ASaVehicle* Car = GetWorld()->SpawnActor<ASaVehicle>();
    FString Error;
    const float Heading = FMath::DegreesToRadians(FCString::Atof(*Parts[2]));
    if (!Car || !Car->Spawn(*Streamed->VehicleData, *Chosen, {X, Y, Ground}, Heading, Collision, GtaOrigin, -1, Error))
    {
        UE_LOG(LogSaCarJack, Warning, TEXT("Car jack: the test car (model %d) was not made: %s"), ModelId, *Error);
        if (Car)
        {
            Car->Destroy();
        }
        return;
    }
    sa::VehiclePhysicsState& State = Car->Physics();
    State.matrix.position.z = Ground - State.collision.boxMin.z;
    Car->UpdateVisual();
    if (sa::PopulationModel* Info = Streamed->PopGroups.Model(ModelId))
    {
        ++Info->references;
    }
    FTrafficCar& Entry = Streamed->TrafficCars.AddDefaulted_GetRef();
    Entry.Actor = Car;
    Entry.Model = ModelId;
    Entry.Pilot.onRails = bSimple;
    Entry.Pilot.cruiseSpeed = 0;
    if (bSimple)
    {
        State.status = 2;
        Car->bOnRails = true;
        State.moveSpeed = {State.matrix.forward.x * RailsSpeed, State.matrix.forward.y * RailsSpeed, 0.f};
    }
    Entry.Pilot.timeToStartMission = Timer.State().timeInMilliseconds;
    Entry.Pilot.timeSwitchedToRealPhysics = Timer.State().timeInMilliseconds;
    Entry.Id = ++Streamed->NextCarId;
    Entry.Rails.id = Entry.Id;
    Entry.Rails.model = ModelId;
    ++Streamed->Cars.numRandomCars;
    CreateTrafficCrew(Entry, 0);
    UE_LOG(LogSaCarJack, Display, TEXT("Car jack: test car %d (%s, model %d) %s at %.2f, %.2f, %.2f."), Entry.Id,
        *Car->Model().Name, ModelId, bSimple ? TEXT("on rails") : TEXT("parked"), X, Y, State.matrix.position.z);
}
