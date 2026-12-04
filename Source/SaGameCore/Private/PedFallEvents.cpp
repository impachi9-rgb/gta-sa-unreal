// The in-air event of CPedIntelligence::Process and the task slots the fall uses, from the
// gta_sa.exe 1.0 US disassembly.
#include "PedFall.h"

#include "PedJumpInternal.h"
#include "PedCombatInternal.h"
#include "PedReactionInternal.h"
#include "RemoveBodyPart.h"

#include <algorithm>
#include <limits>
#include <optional>

namespace sa {

using namespace jumptask;

namespace {

constexpr std::int32_t kRemoved = std::numeric_limits<std::int32_t>::min();
constexpr std::size_t kEventsPerGroup = 16;   // TOTAL_EVENTS_PER_EVENTGROUP

// CEvent::CanBeInterruptedBySameEvent (vtable +0x3C) of the ported event types: true for
// CEventDamage (0x4AD940), CEventGunShot (0x4AC700), CEventGunShotWhizzedBy (0x4B2050); CEvent's
// false (0x4AC000) for CEventDeadPed, CEventPotentialWalkIntoVehicle, CEventGunAimedAt,
// CEventInAir, CEventSeenPanickedPed, CEventDanger. The other ported types (in water, vehicle
// threat, potential run-over, the sounds) are taken as CEvent's (their vtables not read).
bool CanBeInterruptedBySameEvent(std::int32_t type) {
    return type == ped_event::Damage || type == ped_event::ShotFired || type == ped_event::ShotFiredWhizzedBy;
}
constexpr std::int32_t kEventInAir = 0x21;    // CEventInAir::GetEventType (0x4B0CD0)
constexpr std::int32_t kPedStateDie = 0x36, kPedStateDead = 0x37;

}

// CEventInAir::AffectsPed and CPedGeometryAnalyser::IsInAir read the same ped state all through
// one CPedIntelligence::Process; the frame keeps the answer.
struct PedIntelligence::Frame {
    std::optional<bool> affects;
};

PedIntelligence::PedIntelligence() = default;
PedIntelligence::~PedIntelligence() = default;

void PedIntelligence::StartJump(PedJumpContext& c, std::int32_t forceClimb, bool usePlayerLaunchForce) {
    // CTaskManager::SetTask (0x681AF0): the old task is deleted, then the new one gets its subtasks.
    primary_.reset();
    primary_ = std::make_unique<PedJumpTask>(c, forceClimb, usePlayerLaunchForce);
    primaryId_ = nextId_++;
    if (primary_->Status() != PedJumpStatus::Running) {
        primary_.reset();
    }
}

std::int32_t PedIntelligence::SimplestActiveTaskType() const {
    const PedJumpTask* active = ActiveTree();
    return active && active->root_ ? LastOf(active->root_.get())->Type() : -1;
}

std::int32_t PedIntelligence::ActiveTaskType() const {
    const PedJumpTask* active = ActiveTree();
    return active ? active->Type() : task_type::PlayerOnFoot;
}

PedInAirEventState PedIntelligence::Events() const {
    PedInAirEventState s;
    for (const GroupEvent& e : group_) {
        if (e.timeActive != kRemoved) {
            s.group.push_back(e.timeActive);
            s.damage.push_back(e.kind == Kind::Damage);
            s.inWater.push_back(e.kind == Kind::InWater);
        }
    }
    s.currentTempEvent = history_.temporary.has_value();
    if (history_.nonTemporary) {
        s.currentNonTempEvent = history_.nonTemporary->type;
    }
    if (aborted_ != 0) {
        if (physical_ && aborted_ == physicalId_) {
            s.abortedSlot = 0;
        } else if (response_ && aborted_ == responseId_) {
            s.abortedSlot = 1;
        } else if (persistent_ && aborted_ == persistentId_) {
            s.abortedSlot = 2;
        } else if (primary_ && aborted_ == primaryId_) {
            s.abortedSlot = 3;
        } else {
            s.abortedSlot = 99;
        }
    }
    return s;
}

// CPedGeometryAnalyser::IsInAir (0x5F1CB0). gta-reversed inverts the sphere test and puts the
// sphere at the origin; the exe tests 1 m below it and a touching sphere means "not in the air".
bool PedIntelligence::IsInAir(PedJumpContext& c) const {
    const PedPhysicsState& ped = c.ped;
    if ((ped.pedFlags[0] & PedFlag::kInVehicle) != 0) {
        return false;
    }
    // With an active task: no swim or jet pack task (the port has none), and the simplest task is
    // no CTaskSimpleClimb (0x5F1D09).
    const PedJumpTask* active = ActiveTree();
    if (active && active->root_ && LastOf(active->root_.get())->Type() == task_type::SimpleClimb) {
        return false;
    }
    const bool jumping = active && active->Type() == task_type::ComplexJump;
    const Vector3& p = ped.matrix.position;
    CollisionWorld::Query line;
    line.buildings = true;
    line.vehicles = true;
    line.objects = true;
    ColPoint point{};
    std::int32_t entity = -1;
    bool hit = c.physics.World().ProcessVerticalLine(p, p.z - 1.5f, point, entity, line);
    if (!hit && !jumping) {
        CollisionWorld::Query sphere; // buildings only
        hit = c.physics.World().TestSphereAgainstWorld({p.x, p.y, p.z - 1.0f}, 0.15f, -1, sphere) >= 0;
    }
    return !hit;
}

// CEventInAir::AffectsPed (0x4B0C00).
bool PedIntelligence::AffectsPed(PedJumpContext& c, Frame& f) const {
    if (f.affects) {
        return *f.affects;
    }
    const PedPhysicsState& ped = c.ped;
    bool affects = true;
    const PedJumpTask* active = ActiveTree();
    if (active) {
        const std::int32_t type = active->Type();
        // TASK_COMPLEX_USE_SWAT_ROPE (0x6C), TASK_COMPLEX_DIVE_FROM_ATTACHED_ENTITY_AND_GET_UP
        // (0x201) and CTaskComplexInAirAndLand.
        if (type == 0x6C || type == 0x201 || type == task_type::InAirAndLand) {
            affects = false;
        } else if (LastOf(active->root_.get())->Type() == task_type::SimpleFall) {
            affects = false;
        }
    }
    if (affects) {
        affects = ped.damageEntity < 0 && (ped.entityFlags & PedEntityFlag::kUsesCollision) != 0 && !c.in.attached &&
            IsInAir(c) && ped.pedState != kPedStateDie && ped.pedState != kPedStateDead;
    }
    f.affects = affects;
    return affects;
}

// CEventScanner::ScanForEvents, 0x607ECE..0x607F5A.
void PedIntelligence::ScanInAir(PedJumpContext& c, Frame& f) {
    PedPhysicsState& ped = c.ped;
    const bool standing = (ped.pedFlags[0] & PedFlag::kIsStanding) != 0;
    const bool inTheAir = (ped.pedFlags[0] & PedFlag::kIsInTheAir) != 0;
    if (!standing && (inTheAir || IsInAir(c))) {
        // CEventGroup::Add (0x4AB420) of a CEventInAir: AffectsPed, then a clone if there is room.
        if (AffectsPed(c, f) && group_.size() < kEventsPerGroup) {
            GroupEvent event;
            event.timeActive = MakeInAirEvent().timeActive;
            group_.push_back(event);
        }
        return;
    }
    // A standing ped is no longer in the air unless it is handling an in-air event.
    if (inTheAir && !(history_.temporary && history_.temporary->kind == Kind::InAir)) {
        ped.pedFlags[0] &= ~PedFlag::kIsInTheAir;
    }
}

// CEventHandler::ComputeEventResponseTask for EVENT_IN_AIR (0x4C3A79), RecordCurrentEvent
// (0x4BC4B0) and SetEventResponseTask (0x4BC600): a ped off the ground gets
// CTaskComplexInAirAndLand(false, false) in TASK_PRIMARY_EVENT_RESPONSE_TEMP.
void PedIntelligence::Respond(PedJumpContext& c) {
    if ((c.ped.pedFlags[0] & PedFlag::kIsStanding) != 0) {
        return;
    }
    RecordCurrentEvent({Kind::InAir, kInAirEvent.type, kInAirEvent.priority, {}, false});
    response_.reset();
    response_ = std::make_unique<PedJumpTask>(c, PedInAirResponse{});
    responseId_ = nextId_++;
    if (response_->Status() != PedJumpStatus::Running) {
        response_.reset();
    }
}

void PedIntelligence::AddDamageEvent(const PedDamageEvent& event, const PedDamageWorld& world) {
    // CEventGroup::Add (0x4AB420): the response type and AffectsPed (the response is calculated
    // and kept, so AffectsPed only rereads the ped), then a clone if there is room.
    if (group_.size() >= kEventsPerGroup) {
        return;
    }
    group_.push_back({0, Kind::Damage, event, world, 0.0f});
}

void PedIntelligence::AddDamageEvent(PedJumpContext& c, const PedDamageEvent& event, const PedDamageWorld& world,
                                     PedThreat source) {
    // CEventGroup::Add (0x4AB420) of an editable response: three ComputeResponseTaskOfType
    // (inform the group, inform the respected friends, look at the source; none is ported, each
    // takes its rand()), then ComputeResponseTaskType. A CEventDamage with m_bAddToEventGroup
    // joins the group even without a response (0x4AB4A0).
    GroupEvent added{0, Kind::Damage, event, world, 0.0f};
    added.damageSource = source;
    if (c.reactions && c.reactions->decisions && c.reactions->random) {
        PedThreatState state;
        const bool exists = source && c.reactions->threat && c.reactions->threat(source, state);
        const PedEventSource type = ComputeEventSourceType(reaction, c.ped.pedType,
                                                           exists && source.kind == PedThreat::Kind::Ped, state.pedType);
        const bool inVehicle = (c.ped.pedFlags[0] & PedFlag::kInVehicle) != 0;
        const auto decide = [&](std::int32_t a1, std::int32_t a2, std::int32_t a3, std::int32_t seek) {
            return c.reactions->decisions->MakeDecision(reaction.decisionMakerType, reaction.createdByMission,
                                                        ped_event::Damage, type, inVehicle, a1, a2, a3, seek,
                                                        *c.reactions->random);
        };
        decide(-1, -1, -1, ped_task::InformGroup);
        decide(-1, -1, -1, ped_task::InformRespectedFriends);
        decide(-1, -1, -1, ped_task::LookAtEntityOrCoord);
        added.damageTask = decide(ped_task::InformRespectedFriends, ped_task::InformGroup,
                                  ped_task::LookAtEntityOrCoord, -1);
        lastDamageDecision = added.damageTask;
    }
    if (group_.size() >= kEventsPerGroup) {
        return;
    }
    group_.push_back(added);
}

void PedIntelligence::ReceiveLandingDamage(PedJumpContext& c, PedDamageWorld& world) {
    for (const PedFallDamage& landing : c.physics.fallDamage) {
        if (landing.ped != c.ped.worldId) {
            continue;  // another ped of the world landed
        }
        PedDamageEvent e;
        e.source = landing.entity;
        e.sourceType = DamageSource::None;
        if (landing.entity >= 0) {
            e.sourceType = c.physics.World().KindAt(landing.entity) == CollisionWorld::EntityKind::Object
                ? DamageSource::Object : DamageSource::Building;
        }
        e.startTime = landing.timeInMilliseconds;
        e.weapon = weapon_type::Fall;
        e.piece = ped_piece::Torso;
        e.direction = landing.direction;
        world.timeInMilliseconds = landing.timeInMilliseconds;
        if (DamageAffectsPed(c.ped, e, world)) {
            ComputeDamageResponse(c.ped, e, landing.damage, false, true, world);
            AddDamageEvent(e, world);
        }
    }
}

// CEventHandler::ComputeDamageResponse (0x4C0170) for damage from the world or a vehicle on a ped
// on foot. A fatal one gets CTaskComplexDie with the event's animation or, without one, the
// death animation CEventHandler and CEventDamage::ComputeDeathAnim (0x4B3A60) choose. A ped a
// vehicle knocked down (WEAPON_RAMMEDBYCAR, WEAPON_RUNOVERBYCAR with the clip CPed::KillPedWithCar
// chose) gets CTaskComplexFallAndGetUp as its physical response (0x4C06D7); any other damage gets
// no response task (WEAPON_FALL and WEAPON_DROWNING are no weapons, and their animation is never
// computed).
void PedIntelligence::RespondToDamage(PedJumpContext& c, PedDamageEvent& e, PedThreat source, std::int32_t task,
                                      const PedDamageWorld* world) {
    PedPhysicsState& ped = c.ped;
    // 0x4C025B: CEventDamage::ProcessDamage for a living ped (CPed::IsAlive, 0x4C018D) whose
    // damage event joined the event group (m_bAddToEventGroup; the group holds only those).
    // Every ped model has the bones of the nodes it may remove.
    if (world && ped.pedState != 0x36 && ped.pedState != 0x37) {
        ProcessDamageBodyPart(ped, e.weapon, e.piece, e.response.forceDeath, world->shootLimbs, true, world->rand);
    }
    if (!e.response.healthZero && !(ped.health < 1.0f)) {
        // CEventHandler::ComputeDamageResponse 0x4C042B..0x4C0483: a melee knock-down.
        // The caller already ran ComputeDamageAnim, including the impulse and fallDown flag.
        if (e.sourceType == DamageSource::Ped && e.weapon <= 15 && e.fallDown) {
            const float time = 1000.f / (static_cast<float>(ped.weaponShootingRate) * .025f);
            const auto downTime = static_cast<std::int32_t>(time);
            physical_.reset();
            physical_ = std::make_unique<PedJumpTask>(c, PedFallAndGetUpResponse{e.animId,e.animGroup,downTime});
            physicalId_ = nextId_++;
            if (physical_->Status() != PedJumpStatus::Running) physical_.reset();
            // 0x4C0622 goes on to LAB_004C062D: the personality's answer.
            RespondToDamageByPersonality(c, e, source, task);
            return;
        }
        // 0x4C030F / 0x4C062D: any other damage from a ped with a weapon up to 46 (and any damage
        // in a vehicle) gets the personality's answer after its hit reaction (the reaction
        // animation is the host's; CTaskSimpleBeHit and CTaskSimpleChoking are not ported).
        if (e.sourceType == DamageSource::Ped &&
            (e.weapon <= weapon_type::Parachute || (ped.pedFlags[0] & PedFlag::kInVehicle) != 0)) {
            RespondToDamageByPersonality(c, e, source, task);
            return;
        }
        if (e.sourceType == DamageSource::None || e.weapon < weapon_type::LastWeapon ||
            (ped.pedFlags[0] & PedFlag::kInVehicle) != 0) {
            return;
        }
        if (e.animId == jump_anim::NoAnimationSet || e.animId == jump_anim::DoorLHingeO) {
            return;
        }
        if (e.weapon != weapon_type::RammedByCar && e.weapon != weapon_type::RunOverByCar &&
            e.weapon != weapon_type::Fall) {
            return;
        }
        // 0x4C070B: half the time on the ground for a player (m_pPlayerData). The task is the
        // handler's physical response: SetEventResponseTask (0x4BC600) puts it in
        // TASK_PRIMARY_PHYSICAL_RESPONSE and no current event is recorded.
        physical_.reset();
        physical_ = std::make_unique<PedJumpTask>(
            c, PedFallAndGetUpResponse{e.animId, e.animGroup, c.in.hasPlayerData ? 500 : 1000});
        physicalId_ = nextId_++;
        if (physical_->Status() != PedJumpStatus::Running) {
            physical_.reset();
        }
        // 0x4C0754: CEventGotKnockedOverByCar for the vehicle; AffectsPed (0x4B1C70) drops it for
        // a player.
        if (e.sourceType == DamageSource::Vehicle && !IsPlayer(ped)) {
            ++knockedOverByCarEvents;
        }
        return;
    }
    PedDieResponse die;
    die.weapon = e.weapon;
    die.animGroup = e.animGroup;
    die.animId = e.animId;
    die.blendDelta = e.animBlend; // 8 from the CEventDamage constructor
    die.speed = e.animSpeed;
    const bool chosen = die.animId != jump_anim::NoAnimationSet && die.animId != jump_anim::DoorLHingeO;
    const PedJumpTask* tree = ActiveTree();
    const Task* simplest = tree && tree->root_ ? LastOf(tree->root_.get()) : nullptr;
    const std::int32_t simplestType = simplest ? simplest->Type() : task_type::PlayerOnFoot;
    const auto floorHit = [&] {
        die.animGroup = 0;
        die.blendDelta = 4.0f;
        die.speed = 1.0f;
        die.animId = GetFirstAssociation(c.clump, 0x800) ? jump_anim::FloorHitF : jump_anim::FloorHit;
    };
    if (chosen) {
        // 0x4C07FF: the event came with its animation (CPed::KillPedWithCar).
    } else if (simplestType == task_type::SimpleFall) { // 0x4C0838 (the blood is the host's)
        const auto& fall = static_cast<const Fall&>(*simplest);
        const AnimBlendAssociation* a = fall.anim;
        if (a && a->blendAmount > 0.5f && !(a->blendDelta < 0.0f) && a->currentTime < a->hierarchy->totalTime) {
            die.animGroup = a->groupId;
            die.animId = a->animId;
            die.blendDelta = 4.0f;
            die.speed = 1.0f;
        } else if (fall.finished) {
            floorHit();
        }
    } else if (simplestType == task_type::SimpleGetUp) { // 0x4C0987
        const auto& getUp = static_cast<const GetUp&>(*simplest);
        const AnimBlendAssociation* a = getUp.anim;
        if (a && a->currentTime / a->hierarchy->totalTime < 0.5f) {
            die.animGroup = 0;
            die.blendDelta = 4.0f;
            die.speed = 1.0f;
            die.animId = a->animId == jump_anim::GetUpFront ? jump_anim::FloorHitF : jump_anim::FloorHit;
        } else if (!getUp.gotUp) {
            floorHit();
        }
    }
    if (die.animId == jump_anim::NoAnimationSet || die.animId == jump_anim::DoorLHingeO) {
        // ComputeDeathAnim(ped, false) for a ped on foot.
        die.animGroup = 0;
        die.animId = jump_anim::KoShotFront0;
        die.blendDelta = 4.0f;
        die.speed = 1.0f;
        if (e.weapon == weapon_type::Drowning ||
            ((ped.physicalFlags & PedPhysicalFlag::kSubmergedInWater) != 0 && !ped.IsStanding())) {
            die.animId = jump_anim::Drown;
        } else if (ped.matrix.position.z - 0.2f > c.headZ &&
                   (simplestType == task_type::SimpleFall || simplestType == task_type::SimpleGetUp)) {
            die.animId = GetFirstAssociation(c.clump, 0x800) ? jump_anim::FloorHitF : jump_anim::FloorHit;
        } else if (e.weapon == weapon_type::Fall) {
            die.animId = jump_anim::KoShotFront2;
        }
    }
    // RecordCurrentEvent (non-temporary) and SetEventResponseTask: the temporary slot is emptied
    // and CTaskComplexDie goes into TASK_PRIMARY_EVENT_RESPONSE_NONTEMP.
    RecordCurrentEvent({Kind::Damage, kEventDamage, kEventDamagePriority, source, false, e.weapon});
    // 0x4C0B4B: the physical response is dropped (CPedIntelligence::AddTaskPhysResponse(nullptr);
    // the exception for task 0x107 hit by weapons 0x11, 0x29, 0x2A is not reachable here).
    physical_.reset();
    response_.reset();
    persistent_.reset();
    persistent_ = std::make_unique<PedJumpTask>(c, die);
    persistentId_ = nextId_++;
    if (persistent_->Status() != PedJumpStatus::Running) {
        persistent_.reset();
    }
}

// CEventHandler::ComputeDamageResponse from LAB_004C062D (0x4C062D..0x4C0693): no answer while
// the current event is a CEventDamage of the same source and weapon (FUN_004ADBF0), while
// CTaskComplexReactToAttack (1006) runs, or for a player; else
// ComputePersonalityResponseToDamage (0x4BF9B0) for a source that is a ped. Its task goes into
// TASK_PRIMARY_EVENT_RESPONSE_NONTEMP and the event is recorded (HandleEvents 0x4C4149).
void PedIntelligence::RespondToDamageByPersonality(PedJumpContext& c, const PedDamageEvent& e, PedThreat source,
                                                   std::int32_t task) {
    const HistoryEvent* current = CurrentEvent(history_);
    const bool sameDamage = current && current->type == kEventDamage && current->source == source &&
                            current->weapon == e.weapon;
    const auto active = [this](std::int32_t type) {
        for (const PedJumpTask* tree : {physical_.get(), response_.get(), persistent_.get(), primary_.get()}) {
            for (const Task* t = tree && tree->root_ ? tree->root_.get() : nullptr; t;
                 t = t->IsSimple() ? nullptr : static_cast<const Complex*>(t)->sub.get()) {
                if (t->Type() == type) {
                    return true;
                }
            }
        }
        return false;
    };
    if (active(ped_task::ReactToAttack) || jumptask::IsPlayer(c.ped) || sameDamage) {
        return;
    }
    PedThreatState state;
    const bool exists = source && c.reactions && c.reactions->threat && c.reactions->threat(source, state);
    if (!exists || source.kind != PedThreat::Kind::Ped || !c.reactions->random) {
        return;
    }
    PedDamagePersonality in;
    in.taskId = task;
    in.source = source;
    in.sourceIsPlayer = state.IsPlayer();
    in.sourceWeaponMelee = state.meleeWeapon;
    in.sourcePedType = state.pedType;
    in.createdByMission = reaction.createdByMission;
    in.wantedByPolice = c.combatProfile && c.combatProfile->wantedByPolice;
    in.pedWeaponMelee = c.combatProfile ? c.combatProfile->weaponMelee : reaction.meleeWeapon;
    in.inVehicle = (c.ped.pedFlags[0] & PedFlag::kInVehicle) != 0;
    in.hasVehicle = in.inVehicle;
    in.hasDuckTask = active(ped_task::Duck);
    std::int32_t said = -1;
    const PedResponse response = ComputePersonalityResponseToDamage(in, *c.reactions->random, said);
    if (said >= 0) {
        c.said = said;
    }
    lastResponse = response;
    lastResponseEvent = ped_event::Damage;
    ++responses;
    if (response.kind == PedResponse::Kind::None || response.kind == PedResponse::Kind::NotPorted) {
        return;
    }
    auto tree = std::make_unique<PedJumpTask>(c, response);
    if (tree->Status() != PedJumpStatus::Running) {
        return;
    }
    RecordCurrentEvent({Kind::Damage, kEventDamage, kEventDamagePriority, source, in.sourceIsPlayer, e.weapon});
    response_.reset();
    persistent_ = std::move(tree);
    persistentId_ = nextId_++;
}

std::int32_t PedIntelligence::TypeOf(const GroupEvent& e) {
    return e.kind == Kind::Damage ? kEventDamage : e.kind == Kind::InWater ? kEventInWater
         : e.kind == Kind::Reaction ? e.reaction.type : kInAirEvent.type;
}

std::int32_t PedIntelligence::PriorityOf(const GroupEvent& e) {
    return e.kind == Kind::Damage ? kEventDamagePriority : e.kind == Kind::InWater ? kEventInWaterPriority
         : e.kind == Kind::Reaction ? PedEventPriority(e.reaction.type) : kInAirEvent.priority;
}

std::int32_t PedIntelligence::CurrentEventType() const {
    const HistoryEvent* current = CurrentEvent(history_);
    return current ? current->type : -1;
}

bool PedIntelligence::IsRespondingToEvent(std::int32_t type) const {
    return sa::IsRespondingToEvent(history_, type);
}

PedIntelligence::HistoryEvent PedIntelligence::History(PedJumpContext& c, const GroupEvent& e) const {
    HistoryEvent h{e.kind, TypeOf(e), PriorityOf(e), {}, false};
    if (e.kind == Kind::Reaction && e.reaction.type != ped_event::PotentialGetRunOver) {
        // GetSourceEntity: who fired or aims (the driver of a run-over's vehicle is not tracked).
        h.source = e.reaction.source;
        PedThreatState state;
        h.sourceIsPlayer = h.source.kind == PedThreat::Kind::Ped && c.reactions && c.reactions->threat &&
                           c.reactions->threat(h.source, state) && state.IsPlayer();
    }
    return h;
}

// CEventHandlerHistory::RecordCurrentEvent (0x4BC4B0): a temporary event puts the current
// non-temporary one aside (StoreActiveEvent 0x4B8BF0); a non-temporary one replaces all.
void PedIntelligence::RecordCurrentEvent(const HistoryEvent& e) {
    if (IsTemporaryPedEvent(e.type)) {
        if (history_.nonTemporary) {
            history_.stored = history_.nonTemporary;
            ClearNonTemporaryEvent(history_);
        }
        history_.temporary = e;
    } else {
        history_.nonTemporary = e;
        history_.stored.reset();
        ClearTemporaryEvent(history_);
    }
}

// TakesPriorityOver of each event class against an event of the history: CEvent's (0x4ABC30,
// priority >=), CEventInWater's (an acceleration above 1 beats a CEventDamage), CEventGunShot's
// (0x4AC780: between two shots only the player's beats another's) and CEventGunAimedAt's
// (0x4B0810: a player's aim beats damage and the hate and respect acquaintance events of others).
bool PedIntelligence::TakesPriorityOver(PedJumpContext& c, const GroupEvent& e, const HistoryEvent& other) const {
    const std::int32_t priority = PriorityOf(e);
    if (e.kind == Kind::InWater) {
        return (other.kind == Kind::Damage && e.acceleration > 1.0f) || priority >= other.priority;
    }
    if (e.kind == Kind::Reaction) {
        const HistoryEvent self = History(c, e);
        if (e.reaction.type == ped_event::ShotFired && other.type == ped_event::ShotFired) {
            return self.sourceIsPlayer && !other.sourceIsPlayer;
        }
        if (e.reaction.type == ped_event::GunAimedAt && self.sourceIsPlayer && !(other.source == self.source) &&
            (other.type == kEventDamage || other.type == 36 || other.type == 39)) {
            return true;
        }
        // CEventAcquaintancePed::TakesPriorityOver (0x4AF8F0): against its own type only the
        // player as the acquaintance beats another acquaintance; otherwise CEvent's.
        if (e.reaction.type == ped_event::AcquaintancePedHate && other.type == ped_event::AcquaintancePedHate) {
            return self.sourceIsPlayer && !other.sourceIsPlayer;
        }
    }
    return priority >= other.priority;
}

// CEventHandler::HandleEvents (0x4C3F10).
void PedIntelligence::HandleEvents(PedJumpContext& c, Frame& f) {
    // CEventHandlerHistory::TickStoredEvent (0x4B8C20).
    if (history_.stored && !history_.temporary) {
        history_.nonTemporary = history_.stored;
        history_.stored.reset();
    }
    const std::uint32_t lastAborted = aborted_;
    // GetActivePrimaryTask (0x4B85B0) reads slots 0..2 only (gta-reversed: slot 0 three times).
    PedJumpTask* primary = physical_ ? physical_.get() : response_ ? response_.get() : persistent_.get();
    const std::uint32_t primaryId = physical_ ? physicalId_ : response_ ? responseId_ : persistentId_;
    const bool tempResponse = response_ != nullptr, persistentResponse = persistent_ != nullptr;
    // CEventGroup::GetHighestPriorityEvent (0x4AB7C0): the last event of the highest priority that
    // affects the ped. The exe asks once, before TickEvents.
    std::optional<std::size_t> highest;
    std::int32_t best = -1;
    for (std::size_t i = 0; i < group_.size(); ++i) {
        GroupEvent& e = group_[i];
        if (e.timeActive == kRemoved) {
            continue;
        }
        const std::int32_t priority = PriorityOf(e);
        if (priority < best) {
            continue;
        }
        bool affects = false;
        if (e.kind == Kind::Damage) {
            affects = DamageAffectsPed(c.ped, e.event, e.world);
        } else if (e.kind == Kind::InWater) {
            // CEventInWater::AffectsPed (0x4B1450): alive, and for other peds not in water already.
            const bool inWaterTask = ActiveTree() && ActiveTree()->Type() == task_type::ComplexInWater;
            affects = (jumptask::IsPlayer(c.ped) || !inWaterTask) && c.ped.pedState != 0x36 && c.ped.pedState != 0x37;
        } else if (e.kind == Kind::Reaction) {
            affects = ReactionAffectsPed(c, e.reaction);
        } else {
            affects = AffectsPed(c, f);
        }
        if (affects) {
            highest = i;
            best = priority;
        }
    }
    for (GroupEvent& e : group_) { // TickEvents
        if (e.timeActive != kRemoved) {
            ++e.timeActive;
        }
    }
    if (lastAborted != 0) {
        aborted_ = primary && lastAborted == primaryId ? primaryId : 0;
    }
    if (!tempResponse) {
        if (!persistentResponse) {
            aborted_ = 0;
        }
        ClearTemporaryEvent(history_);
    }
    if (!persistentResponse) {
        ClearNonTemporaryEvent(history_);
    }
    const auto removeInvalidAndReorganise = [this] {
        // RemoveInvalidEvents (0x4AB760): CEvent::IsValid is m_bValid || m_nTimeActive <= 0.
        std::erase_if(group_, [](const GroupEvent& e) { return e.timeActive == kRemoved || e.timeActive > 0; });
    };
    if (!highest) {
        if (!primary) {
            aborted_ = 0;
            ClearCurrentEvents(history_);
        }
        return;
    }
    GroupEvent& chosen = group_[*highest];
    // The current event (the temporary one first) of the same type: the new one is dropped unless
    // the current one can be interrupted by the same event (CEvent vtable +0x3C in HandleEvents 0x4C3F10):
    // CEventDamage (0x4AD940), CEventGunShot (0x4AC700) and CEventGunShotWhizzedBy (0x4B2050)
    // can; CEvent's default (0x4AC000) cannot. A dying ped hit again would otherwise never get
    // the damage that kills it (bug 27).
    const std::int32_t current = CurrentEventType();
    if (current != -1 && current == TypeOf(chosen) && !CanBeInterruptedBySameEvent(current)) {
        chosen.timeActive = kRemoved;
        removeInvalidAndReorganise();
        if (!primary) {
            aborted_ = 0;
            ClearCurrentEvents(history_);
        }
        return;
    }
    // CEventHandlerHistory::TakesPriorityOverCurrentEvent (0x4BC580).
    bool takes = true;
    if (history_.nonTemporary) {
        takes = TakesPriorityOver(c, chosen, *history_.nonTemporary);
    } else if (history_.temporary) {
        takes = TakesPriorityOver(c, chosen, *history_.temporary);
        if (takes && !IsTemporaryPedEvent(TypeOf(chosen)) && history_.stored) {
            takes = TakesPriorityOver(c, chosen, *history_.stored);
        }
    }
    if (!takes) {
        removeInvalidAndReorganise();
        return;
    }
    const Event event = chosen.kind == Kind::Damage ? Event{kEventDamage, kEventDamagePriority, &chosen.event}
                                                    : Event{TypeOf(chosen), PriorityOf(chosen), nullptr};
    PedJumpTask* active = ActiveTree();
    const std::uint32_t activeId =
        physical_ ? physicalId_ : response_ ? responseId_ : persistent_ ? persistentId_ : primaryId_;
    const bool stopped = active ? active->root_->MakeAbortable(c, kAbortUrgent, &event) : defaultTaskAbortable;
    if (primary) {
        if (!stopped) {
            --chosen.timeActive;
            active->root_->MakeAbortable(c, kAbortLeisure, &event);
            aborted_ = activeId;
            removeInvalidAndReorganise();
            return;
        }
        aborted_ = 0;
    } else if (lastAborted != 0) {
        aborted_ = 0;
    } else if (!stopped) {
        --chosen.timeActive;
        removeInvalidAndReorganise();
        return;
    }
    if (chosen.kind == Kind::Damage) {
        PedDamageEvent damage = chosen.event;
        const PedThreat source = chosen.damageSource;
        const std::int32_t task = chosen.damageTask;
        const PedDamageWorld world = chosen.world;
        chosen.timeActive = kRemoved;
        RespondToDamage(c, damage, source, task, &world);
    } else if (chosen.kind == Kind::InWater) {
        chosen.timeActive = kRemoved;
        RespondToWater(c);
    } else if (chosen.kind == Kind::Reaction) {
        const PedReactionEvent answered = chosen.reaction;
        chosen.timeActive = kRemoved;
        RespondToReaction(c, answered);
    } else {
        Respond(c);
        chosen.timeActive = kRemoved;
    }
    removeInvalidAndReorganise();
}

// CEventGunShot::AffectsPed (0x4B2CD0), CEventGunAimedAt::AffectsPed (0x4B4EE0) and
// CEventPotentialGetRunOver::AffectsPed (0x4AE2D0) with this ped.
bool PedIntelligence::ReactionAffectsPed(PedJumpContext& c, const PedReactionEvent& e) const {
    if (!c.reactions || !c.reactions->threat) {
        return false;
    }
    const PedPhysicsState& ped = c.ped;
    PedThreatState source;
    const bool exists = e.source && c.reactions->threat(e.source, source);
    const bool alive = ped.pedState != kPedStateDie && ped.pedState != kPedStateDead;
    const bool inVehicle = (ped.pedFlags[0] & PedFlag::kInVehicle) != 0;
    switch (e.type) {
    case ped_event::ShotFired: {
        if (!exists) {
            return false;
        }
        PedGunShotInputs in;
        in.pedPosition = ped.matrix.position;
        in.pedForward = ped.matrix.forward;
        in.pedState = ped.pedState;
        in.pedIsPlayer = jumptask::IsPlayer(ped);
        in.inVehicleWithDriver = inVehicle;
        in.createdByMission = reaction.createdByMission;
        in.seeingRange = reaction.seeingRange;
        in.firedByPosition = source.matrix.position;
        in.start = e.start;
        in.noSound = e.noSound;
        return GunShotAffectsPed(in, c.reactions->lineOfSightClear);
    }
    case ped_event::GunAimedAt: {
        if (jumptask::IsPlayer(ped)) {
            return false;
        }
        const PedJumpTask* active = ActiveTree();
        if (active && active->Type() == ped_task::ReactToGunAimedAt) {
            return false;
        }
        return exists && IsInSeeingRange(ped.matrix.position, ped.matrix.forward, reaction.seeingRange,
                                         source.matrix.position) && alive && !inVehicle;
    }
    case ped_event::PotentialGetRunOver:
        return alive && !c.in.attached && !inVehicle && exists && source.vehicleType != 5;
    case ped_event::AcquaintancePedHate:
        return AcquaintancePedAffectsPed(reaction, alive, exists && e.source.kind == PedThreat::Kind::Ped, source);
    default:
        return false;
    }
}

bool PedIntelligence::AddReactionEvent(PedJumpContext& c, PedReactionEvent e) {
    if (!c.reactions || !c.reactions->decisions || !c.reactions->random || !c.reactions->threat) {
        return false;
    }
    const PedDecisionMakers& decisions = *c.reactions->decisions;
    CrtRandom& random = *c.reactions->random;
    // CEventSource::ComputeEventSourceType: the source entity is who fired or aims, and the
    // driver of the vehicle (CEventPotentialGetRunOver::GetSourceEntity 0x4AE230).
    PedThreatState source;
    const bool exists = e.source && c.reactions->threat(e.source, source);
    bool sourceIsPed = exists && e.source.kind == PedThreat::Kind::Ped;
    std::int32_t sourcePedType = source.pedType;
    if (e.type == ped_event::PotentialGetRunOver) {
        sourceIsPed = exists && source.hasDriver;
        sourcePedType = source.driverPedType;
    }
    const PedEventSource sourceType = ComputeEventSourceType(reaction, c.ped.pedType, sourceIsPed, sourcePedType);
    const bool inVehicle = (c.ped.pedFlags[0] & PedFlag::kInVehicle) != 0;
    const auto decide = [&](std::int32_t avoid1, std::int32_t avoid2, std::int32_t avoid3, std::int32_t seek) {
        return decisions.MakeDecision(reaction.decisionMakerType, reaction.createdByMission, e.type, sourceType, inVehicle,
                                      avoid1, avoid2, avoid3, seek, random);
    };
    // ComputeResponseTaskOfType (0x4B5730) three times: whether the decision would inform the
    // group or the respected friends, or look at the source. None of the three is ported; the
    // decisions are still made, each takes its rand().
    decide(-1, -1, -1, ped_task::InformGroup);
    decide(-1, -1, -1, ped_task::InformRespectedFriends);
    decide(-1, -1, -1, ped_task::LookAtEntityOrCoord);
    if (e.taskId == ped_task::None) {
        e.taskId = decide(ped_task::InformRespectedFriends, ped_task::InformGroup, ped_task::LookAtEntityOrCoord, -1);
    }
    if (!ReactionAffectsPed(c, e) || e.taskId == ped_task::None || group_.size() >= kEventsPerGroup) {
        return false;
    }
    GroupEvent added;
    added.kind = Kind::Reaction;
    added.reaction = e;
    group_.push_back(added);
    return true;
}

// CEventHandler::ComputeEventResponseTask (0x4C3870) for the reaction events, RecordCurrentEvent
// when a task was made, and SetEventResponseTask (0x4BC600): a temporary event's task goes into
// TASK_PRIMARY_EVENT_RESPONSE_TEMP, another's into _NONTEMP with the temporary slot emptied.
void PedIntelligence::RespondToReaction(PedJumpContext& c, PedReactionEvent e) {
    PedPhysicsState& ped = c.ped;
    PedThreatState source;
    const bool exists = e.source && c.reactions && c.reactions->threat && c.reactions->threat(e.source, source);
    const bool inVehicle = (ped.pedFlags[0] & PedFlag::kInVehicle) != 0;
    PedResponse response;
    switch (e.type) {
    case ped_event::ShotFired:
        response = ComputeShotFiredResponse(e, exists);
        break;
    case ped_event::GunAimedAt: {
        PedGunAimedAtInputs in;
        in.pedIsPlayer = jumptask::IsPlayer(ped);
        in.createdByMission = reaction.createdByMission;
        in.inVehicle = inVehicle;
        in.meleeWeapon = reaction.meleeWeapon;
        in.sourceExists = exists;
        in.sourceIsPlayer = exists && source.IsPlayer();
        in.friendlyWithSource = exists && ComputeEventSourceType(reaction, ped.pedType, true, source.pedType) ==
                                              PedEventSource::Friend;
        in.activeTaskType = ActiveTree() ? ActiveTree()->Type() : -1;
        response = ComputeGunAimedAtResponse(e, in);
        break;
    }
    case ped_event::PotentialGetRunOver: {
        PedRunOverInputs in;
        in.pedPosition = ped.matrix.position;
        in.inVehicle = inVehicle;
        in.createdByMission = reaction.createdByMission;
        in.pedIsCop = ped.pedType == 6;
        if (exists) {
            const Vector3& vehicle = source.matrix.position;
            const float dx = vehicle.x - ped.matrix.position.x, dy = vehicle.y - ped.matrix.position.y,
                        dz = vehicle.z - ped.matrix.position.z;
            in.vehicleInFront = dy * ped.matrix.forward.y + dz * ped.matrix.forward.z + dx * ped.matrix.forward.x > 0.0f;
        }
        in.currentEventType = CurrentEventType();
        if (c.reactions && c.reactions->random) {
            response = ComputeVehiclePotentialCollisionResponse(e, exists ? &source : nullptr, in, *c.reactions->random);
        }
        break;
    }
    case ped_event::AcquaintancePedHate: {
        PedDamagePersonality in;
        in.taskId = e.taskId;
        in.source = exists ? e.source : PedThreat{};
        in.sourceIsPlayer = exists && source.IsPlayer();
        in.sourceWeaponMelee = source.meleeWeapon;
        in.sourcePedType = source.pedType;
        in.createdByMission = reaction.createdByMission;
        in.wantedByPolice = reaction.wantedByPolice;
        in.pedWeaponMelee = reaction.meleeWeapon;
        in.inVehicle = inVehicle;
        in.hasVehicle = inVehicle;
        in.vehicleDriver = false; // CVehicle::IsDriver: the ported peds in vehicles are passengers' tasks
        response = ComputePedThreatResponse(in);
        break;
    }
    default:
        break;
    }
    lastResponse = response;
    lastResponseEvent = e.type;
    ++responses;
    if (response.setAimingRotation) {
        ped.aimingRotation = response.heading;
        c.player.aimingRotation = response.heading;
    }
    if (response.setCurrentRotation) {
        // CPed::SetHeading through CPlaceable::SetHeading (0x43E0C0).
        ped.currentRotation = response.heading;
        c.player.currentRotation = response.heading;
        const Vector3 position = ped.matrix.position;
        SetRotateZOnly(ped.matrix, response.heading);
        ped.matrix.position = position;
    }
    if (response.kind == PedResponse::Kind::None || response.kind == PedResponse::Kind::NotPorted) {
        return; // no m_EventResponseTask: nothing is recorded and no slot changes
    }
    auto task = std::make_unique<PedJumpTask>(c, response);
    if (task->Status() != PedJumpStatus::Running) {
        return;
    }
    GroupEvent recorded;
    recorded.kind = Kind::Reaction;
    recorded.reaction = e;
    RecordCurrentEvent(History(c, recorded));
    if (IsTemporaryPedEvent(e.type)) {
        response_ = std::move(task);
        responseId_ = nextId_++;
    } else {
        response_.reset();
        persistent_ = std::move(task);
        persistentId_ = nextId_++;
    }
}

bool PedIntelligence::StartReactionResponse(PedJumpContext& c, const PedReactionEvent& e, const PedResponse& response) {
    lastResponse = response;
    lastResponseEvent = e.type;
    ++responses;
    if (response.kind == PedResponse::Kind::None || response.kind == PedResponse::Kind::NotPorted) {
        return false;
    }
    auto task = std::make_unique<PedJumpTask>(c, response);
    if (task->Status() != PedJumpStatus::Running) {
        return false;
    }
    GroupEvent recorded;
    recorded.kind = Kind::Reaction;
    recorded.reaction = e;
    RecordCurrentEvent(History(c, recorded));
    if (IsTemporaryPedEvent(e.type)) {
        response_ = std::move(task);
        responseId_ = nextId_++;
    } else {
        response_.reset();
        persistent_ = std::move(task);
        persistentId_ = nextId_++;
    }
    return true;
}

// The events the water adds to the group: CEventInWater from CPed::ProcessBuoyancy (during
// CPed::ProcessControl, before CPedIntelligence::Process) and the drowning damage of
// CPlayerPed::HandlePlayerBreath, which CWeapon::GenerateDamageEvent (0x73A530) computes at once.
void PedIntelligence::ReceiveWaterEvents(PedJumpContext& c) {
    for (const float acceleration : c.physics.inWaterEvents) {
        if (group_.size() < kEventsPerGroup) { // CEventGroup::Add: AffectsPed is asked again when handled
            GroupEvent e;
            e.kind = Kind::InWater;
            e.acceleration = acceleration;
            group_.push_back(e);
        }
    }
    c.physics.inWaterEvents.clear();
    PedDamageWorld fallback;
    PedDamageWorld& world = c.damage ? *c.damage : fallback;
    for (const std::int32_t amount : c.physics.drowningDamage) {
        PedDamageEvent e;
        e.source = kPedPhysicsPed;
        e.sourceType = DamageSource::Self;
        e.startTime = c.in.timeInMilliseconds;
        e.weapon = weapon_type::Drowning;
        e.piece = ped_piece::Torso;
        world.timeInMilliseconds = c.in.timeInMilliseconds;
        if (c.ped.pedState == 0x36 || c.ped.pedState == 0x37 || !DamageAffectsPed(c.ped, e, world)) {
            continue;
        }
        ComputeDamageResponse(c.ped, e, static_cast<float>(amount), false, true, world);
        // CEventDamage::ComputeAnim(victim, true) for a weapon that fires as melee: the active task
        // is asked to abort for it (its animation choice only matters for a fatal one, which drowns).
        if (PedJumpTask* active = ActiveTree()) {
            const Event event{kEventDamage, kEventDamagePriority, &e};
            active->root_->MakeAbortable(c, kAbortUrgent, &event);
        }
        AddDamageEvent(e, world);
    }
    c.physics.drowningDamage.clear();
    // CTaskSimpleGetUp::StartAnim (0x67C8A9): CEventDamage(the vehicle found on the ped - none is
    // looked for, see the task - WEAPON_RUNOVERBYCAR, PED_PIECE_TORSO); an event that does not
    // affect the ped is added all the same, marked calculated (0x67C939).
    for (const float amount : c.physics.stuckUnderCarDamage) {
        PedDamageEvent e;
        e.startTime = c.in.timeInMilliseconds;
        e.weapon = weapon_type::RunOverByCar;
        e.piece = ped_piece::Torso;
        world.timeInMilliseconds = c.in.timeInMilliseconds;
        if (DamageAffectsPed(c.ped, e, world)) {
            ComputeDamageResponse(c.ped, e, amount, false, true, world);
        } else {
            e.response.damageCalculated = true;
        }
        AddDamageEvent(e, world);
    }
    c.physics.stuckUnderCarDamage.clear();
}

// CEventHandler::ComputeInWaterResponse (0x4BA1E0): CTaskComplexInWater, a non-temporary response.
void PedIntelligence::RespondToWater(PedJumpContext& c) {
    RecordCurrentEvent({Kind::InWater, kEventInWater, kEventInWaterPriority, {}, false});
    response_.reset();
    persistent_.reset();
    persistent_ = std::make_unique<PedJumpTask>(c, PedInWaterResponse{});
    persistentId_ = nextId_++;
    if (persistent_->Status() != PedJumpStatus::Running) {
        persistent_.reset();
    }
}

void PedIntelligence::ProcessEvents(PedJumpContext& c) {
    ReceiveWaterEvents(c);
    Frame f;
    // CEventScanner::ScanForEvents (0x607E50: CTimer::m_snTimeInMilliseconds > m_nNextScanTime).
    if (c.in.timeInMilliseconds > nextScanTime) {
        ScanInAir(c, f);
    }
    HandleEvents(c, f);
}

void PedIntelligence::ManageTasks(PedJumpContext& c) {
    // CTaskManager::ManageTasks (0x681C10): the first slot with a task.
    if (physical_) {
        if (physical_->Process(c) != PedJumpStatus::Running) {
            physical_.reset();
        }
    } else if (response_) {
        if (response_->Process(c) != PedJumpStatus::Running) {
            response_.reset();
        }
    } else if (persistent_) {
        if (persistent_->Process(c) != PedJumpStatus::Running) {
            persistent_.reset();
        }
    } else if (primary_) {
        if (primary_->Process(c) != PedJumpStatus::Running) {
            primary_.reset();
        }
    }
    c.ped.fallFallAnimation = RpAnimBlendClumpGetAssociation(c.clump, jump_anim::FallFall) != nullptr;
    // CPedIntelligence::GetTaskSwim for the next CPed::ProcessBuoyancy.
    const PedJumpTask* active = ActiveTree();
    c.ped.swimming = active && active->root_ && LastOf(active->root_.get())->Type() == task_type::SimpleSwim;
    ReceiveWaterEvents(c);
}

void PedIntelligence::Process(PedJumpContext& c) {
    ProcessEvents(c);
    ManageTasks(c);
}

}

namespace sa {

// CEventHandler::ComputeKnockOffBikeResponse (0x4B9FF0) sets m_EventResponseTask (+0x24); for the
// non-temporary EVENT_KNOCK_OFF_BIKE (8) HandleEvents records the event and SetEventResponseTask
// (0x4BC600) empties the temporary slot and puts the task in TASK_PRIMARY_EVENT_RESPONSE_NONTEMP.
bool PedIntelligence::StartKnockOffBikeResponse(PedJumpContext& c, const KnockOffBikeResponse& r) {
    std::unique_ptr<PedJumpTask> task;
    switch (r.kind) {
    case KnockOffBikeResponse::Kind::FallAndGetUp:
        task = std::make_unique<PedJumpTask>(c, PedFallAndGetUpResponse{r.animId, r.animGroup, r.downTime});
        break;
    case KnockOffBikeResponse::Kind::InAirAndLand:
        task = std::make_unique<PedJumpTask>(c, PedInAirResponse{});
        break;
    case KnockOffBikeResponse::Kind::Die: {
        PedDieResponse die;
        die.weapon = r.weapon;
        die.animGroup = r.animGroup;
        die.animId = r.animId;
        die.blendDelta = 4.0f; // 0x40800000
        die.speed = 0.0f;      // the constructor's sixth argument is 0 here (0x4BA6D6)
        task = std::make_unique<PedJumpTask>(c, die);
        break;
    }
    case KnockOffBikeResponse::Kind::None:
        return false;
    }
    if (!task || task->Status() != PedJumpStatus::Running) {
        return false;
    }
    RecordCurrentEvent({Kind::Reaction, 8, 70, {}, false});
    response_.reset();
    persistent_ = std::move(task);
    persistentId_ = nextId_++;
    return true;
}

}
