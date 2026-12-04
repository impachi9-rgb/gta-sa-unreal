#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "PedHeading.h"
#include "RemoveBodyPart.h"

#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaAmbientPeds, Log, All);

// The physics of the ambient peds (docs/notes/ambient-ped-physics.ru.md). Each ped that walks the
// streets is a CPed of the peds' world (sa::PedPhysicsWorld::AddPed): cars find it in the ped
// lists and knock it down (CPed::KillPedWithCar), the player's ped and other peds collide with
// it, and its own CPedIntelligence runs the fall, the getting up and the death. While no task
// holds it the ped wanders its path as before (sa::PedWander), now moved by CPed::UpdatePosition
// instead of being slid along the ground.

namespace
{
// CPed::m_nMoveState.
constexpr std::int32_t kMoveStateStill = 1;
constexpr std::int32_t kMoveStateWalk = 4;
}

ASaBootstrapGameMode::FAmbientPedPhysics* ASaBootstrapGameMode::FindAmbientPedPhysics(const sa::PedPhysicsState& Ped)
{
    if (!Streamed)
    {
        return nullptr;
    }
    const int32* Id = Streamed->AmbientPedWorldIds.Find(Ped.worldId);
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Id ? Streamed->AmbientPeds.Find(*Id) : nullptr;
    if (!Found || !(*Found)->Physics || &(*Found)->Physics->State != &Ped)
    {
        return nullptr;
    }
    return (*Found)->Physics.Get();
}

// CPed::CPed and CWorld::Add for a ped CPopulation has just created.
void ASaBootstrapGameMode::CreateAmbientPedPhysics(const sa::PopulationPed& Ped, bool bStanding)
{
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped.id);
    if (!Found || !PedPhysicsWorld)
    {
        return;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    Ambient.Physics = MakeUnique<FAmbientPedPhysics>();
    FAmbientPedPhysics& Physics = *Ambient.Physics;
    Physics.PopulationId = Ped.id;
    Physics.Model = Ped.model;
    Physics.bStanding = bStanding;
    sa::PedPhysicsState& State = Physics.State;
    State.pedType = Ped.pedType;
    State.status = 4;                                   // not a player: as the oracle's peds
    State.pedFlags[1] |= 0x100000;                      // CPed::CPed: bDrownsInWater
    State.randomSeed = static_cast<std::uint16_t>(FMath::Rand()); // CEntity::m_nRandomSeed
    sa::SetRotateZOnly(State.matrix, Ped.heading);
    State.matrix.position = Ped.position;
    State.currentRotation = Ped.heading;
    State.aimingRotation = Ped.heading;
    Physics.Player.currentRotation = Ped.heading;
    Physics.Player.aimingRotation = Ped.heading;
    // CEventScanner::CEventScanner (0x605300): the first scan up to 3 s after the creation.
    Physics.Intelligence.nextScanTime = Timer.State().timeInMilliseconds + static_cast<std::uint32_t>(FMath::Rand() % 3000);
    Physics.Context = MakeUnique<sa::PedJumpContext>(sa::PedJumpContext{State, Physics.Player, nullptr, Ambient.Clump,
        PedAnims, *PedPhysicsWorld, {}});
    Physics.Context->in.hasPlayerData = false;
    Physics.Context->damage = &Physics.Damage;
    SetupAmbientPedReactions(Physics, Ped);
    SetupAmbientPedCombat(Physics);
    CheatNewAmbientPed(Physics, Ped);
    const std::int32_t WorldId = PedPhysicsWorld->AddPed(State);
    Streamed->AmbientPedWorldIds.Add(WorldId, Ped.id);
}

// CWorld::Remove of a ped CPopulation deletes.
void ASaBootstrapGameMode::RemoveAmbientPedPhysics(int32 PopulationId)
{
    if (!Streamed)
    {
        return;
    }
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(PopulationId);
    if (!Found || !(*Found)->Physics)
    {
        return;
    }
    FAmbientPedPhysics& Physics = *(*Found)->Physics;
    Streamed->AmbientPedWorldIds.Remove(Physics.State.worldId);
    if (PedPhysicsWorld)
    {
        PedPhysicsWorld->RemovePed(Physics.State);
    }
    // Its stored CEventGunAimedAt goes with its event group (0x4B07B0).
    (*Found)->GunAimedEvent.reset();
    (*Found)->Physics.Reset();
}

// CPed::CalculateNewVelocity's heading turn (0x5E4C50 .. 0x5E4F3D, sa::CalculateNewHeading): the turn
// factor ramps while the ped keeps turning one way, so a goal that flips side every step (a ped
// wedged between two cars, bug 320) turns it by a tenth of its rate, not from corner to corner.
// The TURN_L / TURN_R move states it gives a standing ped are not played by the ambient peds (their
// move clip follows walking or standing, as before). CPed::bIsInTheAir and bIsLanding are read as
// clear: the turn runs only for a ped no task holds, and a fall is a task (CTaskComplexFall).
void ASaBootstrapGameMode::TurnAmbientPedHeading(FAmbientPedPhysics& Physics, float RateMultiplier)
{
    sa::PedPhysicsState& State = Physics.State;
    sa::PedHeadingState Heading;
    Heading.current = State.currentRotation;
    Heading.goal = State.aimingRotation;
    Heading.turnFactor = Physics.HeadingTurnFactor;
    Heading.moveState = sa::pedheadingmove::Still;
    sa::PedHeadingInputs In;
    In.headingChangeRate = Physics.HeadingChangeRate * RateMultiplier;
    In.timeStep = Timer.State().timeStep;
    In.pedType = State.pedType;
    In.pedState = State.pedState;
    sa::CalculateNewHeading(Heading, In);
    State.currentRotation = Heading.current;
    Physics.HeadingTurnFactor = Heading.turnFactor;
    Physics.Player.currentRotation = State.currentRotation;
}

bool ASaBootstrapGameMode::StepAmbientPedPhysics(sa::PopulationPed& Ped, float StepSeconds)
{
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped.id);
    if (!Found || !(*Found)->Physics || !PedPhysicsWorld)
    {
        return false;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    FAmbientPedPhysics& Physics = *Ambient.Physics;
    sa::PedPhysicsState& State = Physics.State;
    sa::PedJumpContext& Context = *Physics.Context;
    const sa::TimerState& Time = Timer.State();
    // A follower of the player's group riding in his car (SaBootstrapPlayerGroup.cpp).
    if (StepSeatedFollower(Physics, Ped))
    {
        return true;
    }
    // The primary task: CTaskComplexWanderStandard unless CPedIntelligence holds a response (the
    // fall and getting up of a ped a car knocked down, the death, the in-air landing).
    const bool Tasked = Physics.Intelligence.HasActiveTask();
    if ((Tasked || Physics.bDead) && Physics.AvoidPed)
    {
        // A response task over the wander aborts the avoid task (MakeAbortable, 0x66A260).
        Physics.AvoidPed.Reset();
    }
    if (Tasked || Physics.bDead)
    {
        Physics.WalkRoundObject.Reset();
        Physics.PendingCollisionEntity = -1;
    }
    bool bWalking = false;
    float WalkX = 0.f, WalkY = 0.f;
    // A follower of the player's group runs CTaskComplexGangFollower instead of the wander; its
    // move clip moves it (CPed::UpdatePosition), as a task's does.
    bool bFollowerMoving = false;
    const bool bFollower = !Tasked && !Physics.bDead && StepPlayerGroupFollower(Physics, Ped, bFollowerMoving);
    // A ped at a seat, step or shelter attractor: its CTaskComplexUseAttractor holds it in place
    // (SaBootstrapPedAttractorUse.cpp); a response task, the death or the player's group end it.
    const bool bAtAttractor = StepAmbientPedAttractorUse(Ped, Tasked || Physics.bDead || bFollower);
    // A body with no task tree (CEventDeath after the pull-out of a ped killed in a car, bug 200)
    // holds CTaskSimpleDead: no wander and no move anim.
    if (!bFollower && !Tasked && !Physics.bStanding && !Physics.bDead && !bAtAttractor)
    {
        sa::PedWander* Wander = Streamed->PedWanders.Find(Ped.id);
        if (!Wander)
        {
            Wander = &Streamed->PedWanders.Add(Ped.id);
            Wander->direction = static_cast<std::uint8_t>(Random.Next() % 8);
            Wander->randomSeed = static_cast<std::uint16_t>(Random.Next());
        }
        // The CEventVehicleCollision / CEventObjectCollision of the last collision scan (bug 247):
        // a walk round the car or the object the ped touched.
        if (Physics.PendingCollisionEntity >= 0)
        {
            AnswerAmbientPedCollisionEvent(Physics, Ped, *Wander);
        }
        // CTaskComplexWander::ControlSubTask while its go-to walks: ScanForBlockedNodes (0x674560).
        if (!Physics.WalkRoundObject && !Physics.WalkRound && !Physics.AvoidPed &&
            Time.timeInMilliseconds >= Wander->waitUntil)
        {
            ScanAmbientPedWanderNodes(Physics, *Wander);
        }
        if (Physics.WalkRoundObject)
        {
            // CTaskComplexWalkRoundObject over the wander (bug 247): the wander's point waits.
            bWalking = StepAmbientPedWalkRoundObject(Physics, Ped, StepSeconds, WalkX, WalkY);
        }
        else if (Physics.WalkRound)
        {
            // CTaskComplexWalkRoundCar over the wander (SaBootstrapPedAvoidance.cpp): the wander's
            // point waits until the car is passed.
            bWalking = StepAmbientPedWalkRound(Physics, Ped, StepSeconds, WalkX, WalkY);
        }
        else if (Physics.AvoidPed)
        {
            // CTaskComplexAvoidOtherPedWhileWandering over the wander (bug 247): the detour first.
            bWalking = StepAmbientPedAvoidPed(Physics, Ped, StepSeconds, WalkX, WalkY);
        }
        else if (Wander->Step(Streamed->Paths, State.matrix.position, StepFrameCounter(), Time.timeInMilliseconds))
        {
            const float Dx = Wander->target.x - State.matrix.position.x, Dy = Wander->target.y - State.matrix.position.y;
            const float Length = std::sqrt(Dx * Dx + Dy * Dy);
            if (Length > 0.f)
            {
                // 1.25 m/s towards the point, as before; CTaskSimpleGoToPoint aims the heading at
                // it and the turn below follows at the stats' rate (bug 320).
                const float Move = std::min(1.25f * StepSeconds, Length);
                WalkX = Dx / Length * Move;
                WalkY = Dy / Length * Move;
                State.aimingRotation = std::atan2(-Dx, Dy);
                bWalking = true;
            }
            // CTaskComplexWander::ControlSubTask (0x674D1F): CPed::Say(CHAT, 0, 0.1) on the way.
            if (Rate.Tick())
            {
                AmbientPedSay(Ped.id, sa::speech_context::kChat, 0.1f);
            }
            // CVehiclePotentialCollisionScanner of the walking ped: a car in the way starts the
            // walk round it at once.
            ScanAmbientPedForCars(Physics, Ped, *Wander);
            if (Physics.WalkRound)
            {
                WalkX = WalkY = 0.f;
                bWalking = StepAmbientPedWalkRound(Physics, Ped, StepSeconds, WalkX, WalkY);
            }
            else
            {
                // CObjectPotentialCollisionScanner (0x606890): an object in the way starts the walk
                // round it at once.
                ScanAmbientPedForObjects(Physics, Ped, *Wander);
                if (Physics.WalkRoundObject)
                {
                    WalkX = WalkY = 0.f;
                    bWalking = StepAmbientPedWalkRoundObject(Physics, Ped, StepSeconds, WalkX, WalkY);
                }
                else
                {
                    // The ped check of CEventScanner::ScanForEvents (0x606580): a ped in the way
                    // starts the walk round it at once.
                    ScanAmbientPedForPeds(Physics, Ped, *Wander);
                    if (Physics.AvoidPed)
                    {
                        WalkX = WalkY = 0.f;
                        bWalking = StepAmbientPedAvoidPed(Physics, Ped, StepSeconds, WalkX, WalkY);
                    }
                }
            }
        }
    }
    if (!bFollower && !Tasked && !Physics.bStanding && !Physics.bDead && !bAtAttractor)
    {
        // CPed::CalculateNewVelocity (0x5E4C50) after the tasks: the wander, the walk rounds and the
        // avoid task set the aiming heading, the ped turns towards it at its stats' rate.
        TurnAmbientPedHeading(Physics, 1.f);
    }
    if (!bFollower)
    {
        State.moveState = bWalking ? kMoveStateWalk : kMoveStateStill;
    }
    // CPedIntelligence::ProcessStaticCounter (0x605650): the walking ped's go-to is a walk.
    Physics.StaticCounter.Process(bWalking ? 4 : -1, State.damageEntity != -1, State.matrix.position);
    // CPed::SetMoveAnim: the group's walk or idle blended in at 4 per time step unit; after a
    // task the move animation is blended in again whatever it was.
    if (!bFollower && !Tasked && !Physics.bDead && !bAtAttractor && (bWalking != Ambient.bWalking || Physics.bTasked))
    {
        Ambient.bWalking = bWalking;
        const int32 Group = Streamed->PedModelAnimGroups.FindRef(Ped.model);
        const std::int32_t Anim = bWalking ? sa::move_anim::Walk : sa::move_anim::Idle;
        if (!PedAnims.BlendAnimation(Ambient.Clump, Group, Anim, 4.f))
        {
            PedAnims.BlendAnimation(Ambient.Clump, sa::move_anim::GroupDefault, Anim, 4.f);
        }
    }
    if (Physics.bTasked && !Tasked && !Physics.bDead)
    {
        UE_LOG(LogSaAmbientPeds, Display, TEXT("Ambient ped %d (model %d): on its feet again at %.2f, %.2f, %.2f, health %.1f; %s."),
            Ped.id, Ped.model, State.matrix.position.x, State.matrix.position.y, State.matrix.position.z, State.health,
            Physics.bStanding ? TEXT("standing") : TEXT("wandering on"));
    }
    Physics.bTasked = Tasked;
    // CTaskSimpleIKManager::ProcessPed, the ped's secondary IK task (SaBootstrapIkLookAt.cpp).
    ProcessAmbientPedLookAt(Ambient);
    // CEntity::UpdateAnim before CPed::ProcessControl.
    Ambient.Clump.Update(StepSeconds);
    // CPed::PlayFootSteps in CPed::ProcessControl: the bloody feet's count, then a landing foot's
    // footprint (CPed::DoFootLanded); an ambient ped's footstep sounds are not played.
    // The footprint count runs down once a frame (sim-rate: once per 30 FPS frame; HighFpsFixes
    // bloodyFootprints).
    if (Rate.Tick())
    {
        sa::TickBloodyFootprints(State);
    }
    if (const FStreamedState::FAmbientPedModel* Model = Streamed->AmbientPedModels.Find(Ped.model); Model && Model->bValid)
    {
        const sa::AudioFootstep Step = FSaAudio::Footstep(Ambient.Clump, static_cast<sa::PedMoveState>(State.moveState),
            State.IsStanding(), false, false);
        PedFootLanded(State, Ambient.Clump, Model->FrameParent, Step.event, TEXT("an ambient ped"));
    }

    Context.said = -1;
    Context.saidProbability = 1.f;
    Context.pedAudioEvent = 0;
    Physics.Damage.said = -1;
    Context.in.timeStep = Time.timeStep;
    Context.in.rate = Rate;
    Context.in.timeInMilliseconds = Time.timeInMilliseconds;
    Context.in.frameCounter = StepFrameCounter();
    Context.in.water = WaterLoaded ? &Water : nullptr;
    Context.in.waterWaves = PedPhysicsWorld->waterWaves;
    Context.in.climb.currArea = 0;
    Context.in.climb.animGroup = Streamed->PedModelAnimGroups.FindRef(Ped.model);
    // The head about 0.7 m above the ped's origin: no bone position is read for ambient peds.
    Context.headZ = State.matrix.position.z + 0.7f;
    // The reactions: the path nodes of the flee and the wander it hands its direction back to.
    PedReactions.paths = &Streamed->Paths;
    Context.defaultWander = Physics.bStanding ? nullptr : Streamed->PedWanders.Find(Ped.id);
    State.animMovingShiftLocalX = Ambient.Clump.movement.x;
    State.animMovingShiftLocalY = Ambient.Clump.movement.y;
    SyncPedIgnoredVehicle(State, Context);
    sa::PedPhysicsFrameInput Frame;
    Frame.timeStep = Time.timeStep;
    Frame.rate = Rate;
    Frame.timeInMilliseconds = Time.timeInMilliseconds;
    Frame.headZ = Context.headZ;
    Frame.airInLung = Context.in.airInLung;
    const sa::Vector3 Before = State.matrix.position;
    const float HealthBefore = State.health;
    // CCollisionEventScanner (0x604500, CPedIntelligence::ProcessFirst) on the last collision: a
    // ped that ran into the player says CTX_GLOBAL_BUMP (0x604C4F); CJ has no bump line.
    if (State.damageEntity == sa::kPedPhysicsPed && State.damageIntensity != 0.f)
    {
        AmbientPedSay(Ped.id, sa::speech_context::kBump);
    }
    // CPed::ProcessControl and the ped's collision passes. The other moving entities have had
    // or will have theirs (the exe runs each pass over all of them, see the note).
    PedPhysicsWorld->ProcessFrame(State, Frame, [&](sa::PedPhysicsState& Stepped, sa::PedPhysicsFrameInput& Input) {
        // CPedIntelligence::Process: the event scan, then the tasks.
        Physics.Intelligence.Process(Context);
        // CTaskSimpleDead after CEventDeath: the body (docs/notes/blood.ru.md).
        if (sa::DeadPedBlood* Dead = DeadPedBloods.Find(Ped.id))
        {
            const bool bHadCollision = (Stepped.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0;
            sa::ProcessDeadPedBody(*Dead, Stepped, false); // the player's lock-on target is not ported
            if (bHadCollision && (Stepped.entityFlags & sa::PedEntityFlag::kUsesCollision) == 0)
            {
                UE_LOG(LogSaAmbientPeds, Display, TEXT("Ambient ped %d (model %d): the body lies without collision at %.2f, %.2f, %.2f."),
                    Ped.id, Ped.model, Stepped.matrix.position.x, Stepped.matrix.position.y, Stepped.matrix.position.z);
            }
        }
        if (Physics.Intelligence.HasActiveTask() || bFollowerMoving)
        {
            // The head of CPed::CalculateNewVelocity: the task's animation moves the ped.
            const sa::PedAnimShift Shift = sa::PedAnimShiftToWorld(Ambient.Clump.movement.x, Ambient.Clump.movement.y,
                Stepped.matrix.right, Stepped.matrix.forward, Stepped.groundNormal);
            Input.rootShiftX = Shift.x;
            Input.rootShiftY = Shift.y;
        }
        else if (!Tasked)
        {
            // The walk: the wander's 1.25 m/s instead of the clip's root movement.
            Input.rootShiftX = WalkX;
            Input.rootShiftY = WalkY;
        }
    });
    Physics.bSafeAfterFrame = (State.entityFlags & sa::PedEntityFlag::kIsInSafePosition) != 0;
    StepAmbientPedReaction(Physics, Ped, Ambient.Clump);
    StepAmbientPedCombat(Physics, Ped, Ambient.Clump);
    // CPed::ProcessEntityCollision: the landings' CEventDamage with its damage response.
    Physics.Intelligence.ReceiveLandingDamage(Context, Physics.Damage);
    if (State.health != HealthBefore)
    {
        UE_LOG(LogSaAmbientPeds, Display, TEXT("Ambient ped %d (model %d): landing damage, health %.1f -> %.1f."), Ped.id,
            Ped.model, HealthBefore, State.health);
    }
    const std::int32_t TaskType = Physics.Intelligence.ActiveTaskType();
    if (TaskType != Physics.LastTaskType)
    {
        UE_LOG(LogSaAmbientPeds, Display, TEXT("Ambient ped %d (model %d): active task 0x%X at %.2f, %.2f, %.2f."), Ped.id,
            Ped.model, TaskType, State.matrix.position.x, State.matrix.position.y, State.matrix.position.z);
        Physics.LastTaskType = TaskType;
    }
    // CEventDamage::ProcessDamage took a body part off (RemoveBodyPart.h).
    if (!Physics.bBodyPartLogged && State.bodyPartToRemove >= 0)
    {
        Physics.bBodyPartLogged = true;
        UE_LOG(LogSaAmbientPeds, Display, TEXT("Body part: ambient ped %d loses node %d (head removed %d)."), Ped.id,
            State.bodyPartToRemove, sa::HeadRemoved(State) ? 1 : 0);
    }
    // -SaBodyLog (checks only): where a dead ped's body is, twice a second.
    if (Physics.bDead && Time.timeInMilliseconds - Physics.BodyLogMs >= 500u && FParse::Param(SaCommandLine(), TEXT("SaBodyLog")))
    {
        Physics.BodyLogMs = Time.timeInMilliseconds;
        UE_LOG(LogSaAmbientPeds, Display, TEXT("Body: ped %d at %.2f, %.2f, %.2f, speed %.3f, %.3f, %.3f, standing %d on %d, collision %d."),
            Ped.id, State.matrix.position.x, State.matrix.position.y, State.matrix.position.z, State.moveSpeed.x,
            State.moveSpeed.y, State.moveSpeed.z, State.IsStanding() ? 1 : 0, State.standingOnEntity,
            (State.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0 ? 1 : 0);
    }
    if (Context.deathEvent)
    {
        // CEventDeath: the body stays where it fell until CPopulation removes the ped.
        Context.deathEvent = false;
        Physics.bDead = true;
        ++Streamed->AmbientPedsKilled;
        StartDeadPedBlood(Ped.id); // CTaskSimpleDead: the pool two seconds later
        ReportAmbientAccident(Ped.id); // CTaskSimpleDead's first step: CAccidentManager::ReportAccident
        UE_LOG(LogSaAmbientPeds, Display, TEXT("Ambient ped %d (model %d): dead at %.2f, %.2f, %.2f."), Ped.id, Ped.model,
            State.matrix.position.x, State.matrix.position.y, State.matrix.position.z);
    }
    // The CPed::Say calls of the ped's tasks and damage response this step (the player's go
    // through FSaAudio::PlayerTaskAudio).
    if (Context.said >= 0)
    {
        AmbientPedSay(Ped.id, Context.said, Context.saidProbability);
    }
    if (Physics.Damage.said >= 0)
    {
        AmbientPedSay(Ped.id, Physics.Damage.said);
    }
    // The population, the traffic's view of the peds and the drawing follow the CPed.
    Ped.position = State.matrix.position;
    Ped.heading = State.currentRotation;
    if (bWalking)
    {
        const float Dx = State.matrix.position.x - Before.x, Dy = State.matrix.position.y - Before.y;
        Streamed->PedDistance += std::sqrt(Dx * Dx + Dy * Dy);
    }
    // IKChainManager_c::Update turns the head on the animated pose before it is taken.
    UpdateAmbientPedLookAtChain(Ambient, Ped);
    SnapshotAmbientPed(Ped);
    return true;
}

// The player's ped against the ambient peds: logged when it first touches one, and once a
// second while it stays against it (checks: the ped is stopped, it does not walk through).
void ASaBootstrapGameMode::ReportPlayerAgainstPeds()
{
    if (!Streamed || !PedPhysicsWorld)
    {
        return;
    }
    for (std::uint8_t I = 0; I < PedPhysics.numEntitiesCollided && I < PedPhysics.collidedEntities.size(); ++I)
    {
        const std::int32_t Hit = PedPhysics.collidedEntities[I];
        sa::PedPhysicsState* Other = sa::IsPedPhysicsPed(Hit) ? PedPhysicsWorld->PedAt(Hit) : nullptr;
        FAmbientPedPhysics* Physics = Other ? FindAmbientPedPhysics(*Other) : nullptr;
        if (!Physics)
        {
            continue;
        }
        if (Physics->bTouchedByPlayer && Timer.State().frameCounter % 30 != 0)
        {
            continue;
        }
        const sa::Vector3& A = PedPhysics.matrix.position;
        const sa::Vector3& B = Other->matrix.position;
        const float Distance = std::sqrt((A.x - B.x) * (A.x - B.x) + (A.y - B.y) * (A.y - B.y));
        UE_LOG(LogSaAmbientPeds, Display,
            TEXT("Ped: %s ambient ped %d (model %d): ped at %.2f, %.2f, %.2f speed %.3f %.3f, the other at %.2f, %.2f, %.2f, %.2f m apart."),
            Physics->bTouchedByPlayer ? TEXT("still against") : TEXT("touched"), Physics->PopulationId, Physics->Model,
            A.x, A.y, A.z, PedPhysics.moveSpeed.x, PedPhysics.moveSpeed.y, B.x, B.y, B.z, Distance);
        Physics->bTouchedByPlayer = true;
    }
}

// -SaTestPedAt=x,y,heading[,z] [-SaTestPedAfter=ms]: one ambient ped of the first loaded ped model standing at that spot,
// for checks (a car run into it, the player's ped walked into it). It is a ped of CPopulation's
// pool like the others, only it does not wander.
void ASaBootstrapGameMode::SpawnTestPed()
{
    FString Text;
    if (Streamed->bTestPedSpawned || !PedPhysicsWorld ||
        !FParse::Value(SaCommandLine(), TEXT("SaTestPedAt="), Text, false))
    {
        return;
    }
    TArray<FString> Parts;
    Text.ParseIntoArray(Parts, TEXT(","));
    if (Parts.Num() != 3 && Parts.Num() != 4)
    {
        Streamed->bTestPedSpawned = true;
        return;
    }
    // -SaTestPedAfter=ms: not before this CTimer time (after a script's CLEAR_AREA at the start).
    int32 After = 0;
    if (FParse::Value(SaCommandLine(), TEXT("SaTestPedAfter="), After) &&
        Timer.State().timeInMilliseconds < static_cast<uint32>(After))
    {
        return;
    }
    for (const TPair<int32, TStrongObjectPtr<USkeletalMesh>>& Mesh : Streamed->PedMeshes)
    {
        const sa::PopulationModel* Info = Streamed->PopGroups.Model(Mesh.Key);
        if (!Info || !Mesh.Value.IsValid())
        {
            continue;
        }
        const float X = FCString::Atof(*Parts[0]), Y = FCString::Atof(*Parts[1]);
        bool GroundFound = false;
        const float Ground = Collision.FindGroundZFor3DCoord({X, Y, GtaOrigin.z + 50.f}, &GroundFound);
        if (!GroundFound)
        {
            return; // the collision there is not in yet
        }
        sa::PopulationPed Ped;
        Ped.id = -1000;
        Ped.model = Mesh.Key;
        Ped.pedType = Info->pedType;
        // An optional fourth number puts the ped at that height instead (on a car's roof).
        Ped.position = {X, Y, Parts.Num() == 4 ? FCString::Atof(*Parts[3]) : Ground + 1.f};
        Ped.heading = FMath::DegreesToRadians(FCString::Atof(*Parts[2]));
        Streamed->bTestPedSpawned = true;
        Streamed->PedPopulation.Peds().push_back(Ped);
        if (AActor* Actor = SpawnAmbientPed(Ped, Mesh.Value.Get()))
        {
            // A ped of the population holds a reference to its model (sa::Population::Update).
            if (sa::PopulationModel* Model = Streamed->PopGroups.Model(Ped.model))
            {
                ++Model->references;
            }
            Streamed->PopulationActors.Add(Ped.id, Actor);
            if (TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped.id); Found && (*Found)->Physics)
            {
                (*Found)->Physics->bStanding = true;
            }
            StepAmbientPed(Ped, false, 0.f);
            UE_LOG(LogSaAmbientPeds, Display, TEXT("Ambient ped %d (model %d, type %d): test ped standing at %.2f, %.2f, %.2f."),
                Ped.id, Ped.model, Ped.pedType, Ped.position.x, Ped.position.y, Ped.position.z);
        }
        else
        {
            Streamed->PedPopulation.Peds().pop_back();
        }
        return;
    }
    // No ped mesh loaded yet: the check waits for one that is being read, so the ped stands
    // there at the same game time however busy the disk is (several games at once); the next
    // UpdatePopulation takes the finished read as usual.
    for (const auto& Read : Streamed->PedMeshReads)
    {
        if (Streamed->PopGroups.Model(Read.Key) && Read.Value.IsValid() && !Read.Value->HasLoadCompleted())
        {
            const double Start = FPlatformTime::Seconds();
            Read.Value->WaitUntilComplete();
            UE_LOG(LogSaAmbientPeds, Display, TEXT("Ambient ped: -SaTestPedAt waited %.0f ms for ped model %d's mesh."),
                (FPlatformTime::Seconds() - Start) * 1000.0, Read.Key);
            return;
        }
    }
}

void ASaBootstrapGameMode::AmbientPedSay(int32 PedId, int32 Context, float Probability)
{
    if (Audio)
    {
        Audio->PedSay(PedId, static_cast<std::int16_t>(Context), 0, Probability);
    }
}
