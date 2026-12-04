#include "SaBootstrapGameMode.h"

#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PedVehicles.h"
#include "SaVehicle.h"
#include "VehiclePad.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaPedReactions, Log, All);

// The reactions of the ambient peds to the player (docs/notes/ped-reactions.ru.md): the events
// the exe adds for a shot (CWeapon::FireInstantHit), an aimed gun
// (CPlayerPed::Compute3rdPersonMouseTarget) and a vehicle that is about to run a ped over
// (CCarCtrl::ScanForPedDanger), given to each ambient ped's CPedIntelligence, and the movement
// of a ped whose response task runs or walks it somewhere.

namespace
{
constexpr std::int32_t kMoveStill = 1, kMoveWalk = 4, kMoveRun = 6, kMoveSprint = 7;
constexpr std::int32_t kThreatPlayer = 1;

const TCHAR* ResponseName(sa::PedResponse::Kind Kind)
{
    switch (Kind)
    {
    case sa::PedResponse::Kind::SmartFleeEntity: return TEXT("CTaskComplexSmartFleeEntity");
    case sa::PedResponse::Kind::ReactToGunAimedAt: return TEXT("CTaskComplexReactToGunAimedAt");
    case sa::PedResponse::Kind::Cower: return TEXT("CTaskSimpleCower");
    case sa::PedResponse::Kind::HandsUp: return TEXT("CTaskSimpleHandsUp");
    case sa::PedResponse::Kind::EvasiveStep: return TEXT("CTaskComplexEvasiveStep");
    case sa::PedResponse::Kind::EvasiveDiveAndGetUp: return TEXT("CTaskComplexEvasiveDiveAndGetUp");
    case sa::PedResponse::Kind::ShakeFist: return TEXT("CTaskSimpleShakeFist");
    case sa::PedResponse::Kind::FaceAndShakeFist: return TEXT("CTaskSimpleAchieveHeading + CTaskSimpleShakeFist");
    case sa::PedResponse::Kind::AchieveHeading: return TEXT("CTaskSimpleAchieveHeading");
    case sa::PedResponse::Kind::KillPedOnFoot: return TEXT("CTaskComplexKillPedOnFoot");
    case sa::PedResponse::Kind::NotPorted: return TEXT("a task that is not ported");
    default: return TEXT("none");
    }
}

const TCHAR* EventName(std::int32_t Type)
{
    switch (Type)
    {
    case sa::ped_event::ShotFired: return TEXT("CEventGunShot");
    case sa::ped_event::GunAimedAt: return TEXT("CEventGunAimedAt");
    case sa::ped_event::PotentialGetRunOver: return TEXT("CEventPotentialGetRunOver");
    case sa::ped_event::Damage: return TEXT("CEventDamage");
    default: return TEXT("event");
    }
}
}

// CDecisionMakerTypesFileLoader::LoadDefaultDecisionMaker and CPedType::LoadPedData: the decision
// makers of data/decision and the acquaintances of data/ped.dat, read from the player's content.
void ASaBootstrapGameMode::LoadPedReactions(const FString& ContentRoot)
{
    const auto Text = [&ContentRoot](const FString& Logical, std::string& Out)
    {
        FString Result;
        if (!FFileHelper::LoadFileToString(Result, *FPaths::Combine(ContentRoot, Logical)))
        {
            return false;
        }
        Out = TCHAR_TO_UTF8(*Result);
        return true;
    };
    PedDecisions = MakeUnique<sa::PedDecisionMakers>();
    std::string Events, Error;
    bool Ok = Text(TEXT("data/decision/PedEvent.txt"), Events) && PedDecisions->LoadEventIndices(Events, &Error);
    Ok = Ok && PedDecisions->LoadDefaults([&](std::string_view Name, std::string& Out) {
        return Text(FString(TEXT("data/decision/allowed/")) + UTF8_TO_TCHAR(std::string(Name).c_str()), Out);
    }, &Error);
    std::string PedData;
    const bool Types = Text(TEXT("data/ped.dat"), PedData) && PedTypeTable.Initialise(PedData, &Error);
    PedReactionsLoaded = Ok;
    PedReactions.decisions = PedDecisions.Get();
    PedReactions.random = &Random;
    PedReactions.threat = [this](const sa::PedThreat& Threat, sa::PedThreatState& State) {
        return ResolvePedThreat(Threat, State);
    };
    PedReactions.lineOfSightClear = [this](const sa::Vector3& From, const sa::Vector3& To) {
        // CWorld::GetIsLineOfSightClear(buildings, vehicles, peds, objects, dummies); the peds
        // are not in the collision world's line tests.
        sa::CollisionWorld::Query Query;
        Query.buildings = Query.vehicles = Query.objects = Query.dummies = true;
        return Collision.GetIsLineOfSightClear(From, To, Query);
    };
    UE_LOG(LogSaPedReactions, Display, TEXT("Ped reactions: decision makers %s, ped types %s%hs."),
        Ok ? TEXT("loaded") : TEXT("missing (peds do not react)"), Types ? TEXT("loaded") : TEXT("missing"),
        Error.empty() ? "" : (std::string(": ") + Error).c_str());
}

// The entity behind an event: the player's ped, or a vehicle by its entity of the peds' world.
bool ASaBootstrapGameMode::ResolvePedThreat(const sa::PedThreat& Threat, sa::PedThreatState& State)
{
    State = {};
    if (Threat.kind == sa::PedThreat::Kind::Ped)
    {
        if (Threat.id != kThreatPlayer || !PedActor)
        {
            return false;
        }
        State.matrix = PedPhysics.matrix;
        State.moveSpeed = PedPhysics.moveSpeed;
        State.pedType = 0;
        // What the combat tasks read (PedCombat.h); no wanted level is kept by the port.
        State.health = PedPhysics.health;
        State.inVehicle = PlayerInVehicle;
        State.submergedInWater = (PedPhysics.physicalFlags & sa::PedPhysicalFlag::kSubmergedInWater) != 0;
        const sa::WeaponInfo* Info = WeaponsLoaded ? WeaponTable.Get(PedWeaponSlots.Active().type) : nullptr;
        State.meleeWeapon = !Info || Info->fire == sa::WeaponFire::Melee;
        return true;
    }
    if (Threat.kind != sa::PedThreat::Kind::Vehicle)
    {
        return false;
    }
    ASaVehicle* Car = Vehicle && Vehicle->PedWorldEntity == Threat.id ? Vehicle.Get() : nullptr;
    bool Traffic = false;
    if (!Car && Streamed)
    {
        for (const FTrafficCar& Entry : Streamed->TrafficCars)
        {
            if (Entry.Actor.IsValid() && Entry.Actor->PedWorldEntity == Threat.id)
            {
                Car = Entry.Actor.Get();
                Traffic = true;
                break;
            }
        }
    }
    if (!Car)
    {
        return false;
    }
    const sa::VehiclePhysicsState& Physics = Car->Physics();
    // The status the exe would have: the driven player's car 0, the traffic STATUS_PHYSICS (3),
    // an empty car abandoned (5). -SaVehiclePushDriven makes the car -SaVehiclePushAt rolls
    // count as driven by the player (an abandoned car warns no ped in the exe).
    const bool Driven = !Traffic && (PlayerInVehicle || bPushedVehicleDriven);
    State.matrix = Physics.matrix;
    State.moveSpeed = Physics.moveSpeed;
    State.boxMin = Physics.collision.boxMin;
    State.boxMax = Physics.collision.boxMax;
    State.vehicleType = static_cast<std::int32_t>(sa::PedVehicleTypeOf(Physics.kind));
    State.status = Driven ? 0 : Traffic ? (Car->bOnRails ? 2 : 3) : 5;
    State.isPlayersVehicle = Driven;
    State.hasDriver = Driven || Traffic;
    State.driverPedType = Driven ? 0 : 4;
    State.hornCounter = Driven && PlayerInVehicle && sa::GetHorn(PedPad) ? 1u : 0u; // m_nHornCounter while the horn sounds
    return true;
}

// CPed::SetPedDefaultDecisionMaker (0x5E06E0) and the ped type's acquaintances for a ped
// CPopulation created.
void ASaBootstrapGameMode::SetupAmbientPedReactions(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped)
{
    sa::PedReactionProfile& Profile = Physics.Intelligence.reaction;
    const sa::PopulationModel* Info = Streamed->PopGroups.Model(Ped.model);
    const sa::PedStat* Stat = Info ? Streamed->PopStats.GetPedStatByArrayIndex(static_cast<unsigned>(Info->pedStat)) : nullptr;
    Profile.decisionMakerType = Stat ? Stat->defaultDecisionMaker : 2;
    Profile.statFlags = Stat ? Stat->flags : 0;
    Physics.HeadingChangeRate = Stat ? Stat->headingChangeRate : 7.5f;
    if (const sa::PedAcquaintances* Acquaintances = PedTypeTable.GetPedTypeAcquaintances(static_cast<unsigned>(Ped.pedType)))
    {
        Profile.acquaintances = *Acquaintances;
    }
    // CPedIntelligence::CPedIntelligence (0x607140): gang members see 40 m, the others 15 m.
    Profile.seeingRange = Ped.pedType >= 7 && Ped.pedType <= 16 ? 40.f : 15.f;
    Physics.Context->reactions = PedReactionsLoaded ? &PedReactions : nullptr;
    Physics.Context->profile = &Profile;
}

void ASaBootstrapGameMode::AddAmbientPedEvent(const sa::PedReactionEvent& Event, int32 OnlyPopulationId)
{
    if (!Streamed || !PedReactionsLoaded || !PedPhysicsWorld)
    {
        return;
    }
    PedReactions.paths = &Streamed->Paths;
    for (const TPair<int32, TUniquePtr<FStreamedState::FAmbientPed>>& Entry : Streamed->AmbientPeds)
    {
        FAmbientPedPhysics* Physics = Entry.Value->Physics.Get();
        if (!Physics || Physics->bDead || (OnlyPopulationId != INDEX_NONE && Entry.Key != OnlyPopulationId))
        {
            continue;
        }
        if (Physics->Intelligence.AddReactionEvent(*Physics->Context, Event))
        {
            const sa::Vector3& P = Physics->State.matrix.position;
            UE_LOG(LogSaPedReactions, Display, TEXT("Ped reactions: ambient ped %d (model %d) at %.2f, %.2f, %.2f gets %s."),
                Entry.Key, Physics->Model, P.x, P.y, P.z, EventName(Event.type));
        }
    }
}

// CWeapon::FireInstantHit (0x73FB10): CEventGunShot (and CEventGunShotWhizzedBy, which no random
// ped's decision maker answers) added to the global event group, which CWorld::Process hands to
// every ped.
void ASaBootstrapGameMode::PedGunShotEvent(const sa::Vector3& Start, const sa::Vector3& End, bool bNoSound)
{
    // FireInstantHit also hands the shot to CBirds::HandleGunShot (SaBootstrapSky.cpp).
    SkyGunShot(Start, End);
    sa::PedReactionEvent Event;
    Event.type = sa::ped_event::ShotFired;
    Event.source = {sa::PedThreat::Kind::Ped, kThreatPlayer};
    Event.start = Start;
    Event.end = End;
    Event.noSound = bNoSound;
    AddAmbientPedEvent(Event, INDEX_NONE);
}

// CPlayerPed::Compute3rdPersonMouseTarget (0x60B650): the ped under the mouse aim gets a
// CEventGunAimedAt from the player (SaBootstrapMouseTarget.cpp decides when). The exe makes the
// event on the stack (0x4B0700, the player's reference registered), CPedIntelligence::AddEvent ->
// CEventGroup::Add (0x4AB420) stores its clone (0x4B7630) and calls the clone's
// ReportCriminalEvent (0x4B09E0) with the ped, and the stack event dies (0x4B07B0). The clone
// stays the ped's until its event handler drops it (StepAmbientPedReaction).
void ASaBootstrapGameMode::PedGunAimedEvent(int32 PopulationId)
{
    if (!Streamed || !PedReactionsLoaded || !PedPhysicsWorld)
    {
        return;
    }
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(PopulationId);
    FAmbientPedPhysics* Physics = Found && *Found ? (*Found)->Physics.Get() : nullptr;
    if (!Physics || Physics->bDead)
    {
        return;
    }
    const sa::GunAimedAtEvent Aimed(Streamed->EntityReferences, FSaEntityReferences::kPlayer);
    sa::PedReactionEvent Event;
    Event.type = Aimed.GetEventType();
    // CEventEditableResponse's m_TaskId: TASK_NONE until CEventGroup::Add's decision computes it.
    const sa::GunAimedAtResponse& Response = Aimed.response();
    Event.taskId = Response.taskId;
    // CEventGunAimedAt::m_AimedBy: only the player aims here (the AI's aim is not ported).
    if (Aimed.GetSourceEntity() == FSaEntityReferences::kPlayer)
    {
        Event.source = {sa::PedThreat::Kind::Ped, kThreatPlayer};
    }
    PedReactions.paths = &Streamed->Paths;
    if (!Physics->Intelligence.AddReactionEvent(*Physics->Context, Event))
    {
        return;
    }
    // CEventGroup::Add: the clone replaces the ped's earlier one (the exe keeps both in the group
    // until the handler takes the higher; the host keeps the one it gave the ped last).
    std::unique_ptr<sa::GunAimedAtEvent>& Stored = (*Found)->GunAimedEvent;
    Stored = Aimed.CloneEditable();
    if (Stored)
    {
        // CPed::IsPlayer of the source: the player is PED_TYPE_PLAYER1 (0).
        Stored->ReportCriminalEvent(0, Physics->State.pedType);
    }
    const sa::Vector3& P = Physics->State.matrix.position;
    UE_LOG(LogSaPedReactions, Display,
        TEXT("Ped reactions: ambient ped %d (model %d) at %.2f, %.2f, %.2f gets %s (criminal %d, lifetime %d)."),
        PopulationId, Physics->Model, P.x, P.y, P.z, EventName(Event.type), Stored && Stored->IsCriminalEvent(0) ? 1 : 0,
        Stored ? Stored->GetLifeTime() : -1);
}

// CCarCtrl::ScanForPedDanger (0x42CE40) of CAutomobile::ProcessControl for the bootstrap car and
// the traffic: the peds around each vehicle get a CEventPotentialGetRunOver when its horn
// sounds or it is about to reach them (sa::ScanPedDanger).
void ASaBootstrapGameMode::PedDangerScan()
{
    if (!Streamed || !PedReactionsLoaded || !PedPhysicsWorld)
    {
        return;
    }
    const auto Scan = [this](ASaVehicle* Car) {
        sa::PedThreatState State;
        const sa::PedThreat Threat{sa::PedThreat::Kind::Vehicle, Car->PedWorldEntity};
        if (Car->PedWorldEntity == INDEX_NONE || !ResolvePedThreat(Threat, State))
        {
            return;
        }
        for (const TPair<int32, TUniquePtr<FStreamedState::FAmbientPed>>& Entry : Streamed->AmbientPeds)
        {
            const FAmbientPedPhysics* Physics = Entry.Value->Physics.Get();
            if (!Physics || Physics->bDead)
            {
                continue;
            }
            const sa::PedDangerResult Danger = sa::ScanPedDanger(State, Physics->State.matrix.position,
                (Physics->State.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0);
            sa::PedReactionEvent Event;
            Event.type = sa::ped_event::PotentialGetRunOver;
            Event.source = Threat;
            if (Danger.horn)
            {
                AddAmbientPedEvent(Event, Entry.Key);
            }
            if (Danger.approach)
            {
                AddAmbientPedEvent(Event, Entry.Key);
            }
        }
    };
    if (Vehicle)
    {
        Scan(Vehicle.Get());
    }
    for (const FTrafficCar& Entry : Streamed->TrafficCars)
    {
        if (Entry.Actor.IsValid())
        {
            Scan(Entry.Actor.Get());
        }
    }
}

// What the reactions add to an ambient ped's step after CPedIntelligence::Process: the log of
// a new response, the move animation of a ped its task walks or runs somewhere (CPed::SetMoveAnim
// reduced to the group's idle, walk, run and sprint clips), and the turn of the heading towards
// the aiming rotation at the stats' rate (the tail of CPed::CalculateNewOrientation).
void ASaBootstrapGameMode::StepAmbientPedReaction(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
    sa::AnimBlendClump& Clump)
{
    sa::PedIntelligence& Intelligence = Physics.Intelligence;
    sa::PedPhysicsState& State = Physics.State;
    // The handler has run (Intelligence.Process): a CEventGunAimedAt that is not the current event
    // was discarded or replaced, and the exe deletes it (0x4B07B0, the player's reference cleaned).
    if (TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed ? Streamed->AmbientPeds.Find(Ped.id) : nullptr)
    {
        std::unique_ptr<sa::GunAimedAtEvent>& Stored = (*Found)->GunAimedEvent;
        if (Stored && Intelligence.CurrentEventType() != Stored->GetEventType())
        {
            Stored.reset();
        }
    }
    if (Intelligence.responses != Physics.LastResponses)
    {
        Physics.LastResponses = Intelligence.responses;
        const sa::PedResponse& Response = Intelligence.lastResponse;
        UE_LOG(LogSaPedReactions, Display,
            TEXT("Ped reactions: ambient ped %d (model %d) answers %s with %s (task %d of decision maker %d), active task %d."),
            Ped.id, Ped.model, EventName(Intelligence.lastResponseEvent), ResponseName(Response.kind), Response.task,
            Intelligence.reaction.decisionMakerType, Intelligence.ActiveTaskType());
    }
    // The active task is one the reactions made (not the fall, the death or the in-air task).
    const std::int32_t Root = Intelligence.HasActiveTask() ? Intelligence.ActiveTaskType() : -1;
    const bool Reacting = Root == sa::ped_task::SmartFleeEntity || Root == sa::ped_task::ReactToGunAimedAt ||
                          Root == sa::ped_task::Cower || Root == sa::ped_task::HandsUp ||
                          Root == sa::ped_task::ComplexEvasiveStep || Root == sa::ped_task::EvasiveDiveAndGetUp ||
                          Root == sa::ped_task::ShakeFist || Root == sa::ped_task::AchieveHeading ||
                          Root == sa::ped_task::Sequence || Root == sa::ped_task::KillPedOnFoot;
    const sa::Vector3& Threat = PedPhysics.matrix.position;
    const float Dx = State.matrix.position.x - Threat.x, Dy = State.matrix.position.y - Threat.y;
    const float Distance = std::sqrt(Dx * Dx + Dy * Dy);
    if (Reacting != Physics.bReacting)
    {
        Physics.bReacting = Reacting;
        Physics.MoveAnim = -1;
        if (Reacting)
        {
            Physics.ReactionStartDistance = Distance;
        }
        UE_LOG(LogSaPedReactions, Display,
            TEXT("Ped reactions: ambient ped %d (model %d) %s task %d at %.2f, %.2f, %.2f, %.2f m from the player (%.2f m when it began)."),
            Ped.id, Ped.model, Reacting ? TEXT("starts") : TEXT("is done with"), Reacting ? Root : Physics.ReactionRoot,
            State.matrix.position.x, State.matrix.position.y, State.matrix.position.z, Distance, Physics.ReactionStartDistance);
        Physics.ReactionRoot = Root;
    }
    if (!Reacting)
    {
        return;
    }
    if (Timer.State().frameCounter % 30 == 0)
    {
        UE_LOG(LogSaPedReactions, Display,
            TEXT("Ped reactions: ambient ped %d task %d (simplest %d), move state %d, %.2f m from the player (%.2f m when it began), speed %.3f %.3f."),
            Ped.id, Root, Intelligence.SimplestActiveTaskType(), State.moveState, Distance, Physics.ReactionStartDistance,
            State.moveSpeed.x, State.moveSpeed.y);
    }
    // The move animation follows the move state a CTaskSimpleGoToPoint sets.
    if (Intelligence.SimplestActiveTaskType() == sa::ped_task::GoToPoint)
    {
        if (State.moveState != Physics.MoveAnim)
        {
            Physics.MoveAnim = State.moveState;
            const int32 Group = Streamed->PedModelAnimGroups.FindRef(Ped.model);
            const std::int32_t Anim = State.moveState == kMoveSprint ? sa::move_anim::Sprint
                : State.moveState == kMoveRun ? sa::move_anim::Run
                : State.moveState == kMoveWalk ? sa::move_anim::Walk : sa::move_anim::Idle;
            if (!PedAnims.BlendAnimation(Clump, Group, Anim, 4.f))
            {
                PedAnims.BlendAnimation(Clump, sa::move_anim::GroupDefault, Anim, 4.f);
            }
        }
    }
    else
    {
        Physics.MoveAnim = -1;
    }
    // The heading turns towards the aiming rotation by the stats' degrees per time step.
    // CPed::CalculateNewVelocity's turn with its ramping factor (sa::CalculateNewHeading, bug 320).
    TurnAmbientPedHeading(Physics, Physics.Context->headingRateMultiplier);
}
