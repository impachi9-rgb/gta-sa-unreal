#include "Fight.h"
#include "FollowCameraMath.h"
#include "ObjectPhysicsInternal.h"
#include <algorithm>
#include <cassert>
#include <bit>
#include <cmath>

namespace sa {
namespace {
std::int32_t Ftol(float v) {
    if (!(std::fabs(v) < 9223372036854775808.f))
        return 0;
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(v)));
}
bool Attack(std::int8_t c) { return c >= 11 && c <= 14; }
bool Ending(std::int8_t c) { return c == 1 || c == 15 || c == 16 || c == 17; }
struct FightCallback {
    FightTask* task;
    void operator()(AnimBlendAssociation& a) const { task->FinishMeleeAnim(a); }
};
const MeleeCombo& Combo(const FightInputs& in, std::int8_t id) {
    return in.melee->Combo(static_cast<std::uint8_t>(std::max<int>(id, 4)));
}
void Still(FightPed& p) { p.physics.moveState = 1; }
} // namespace

float FightSpeedModifier(float fat, float muscle) {
    const float a = (((fat - 200.f) * -.2f) / (1000.f - 200.f)) + 1.f;
    const float b = ((muscle - 50.f) * -.1f) / (1000.f - 50.f);
    const float result = b + a;
    return result < .8f ? .8f : result;
}
float FightDamageModifier(float fat, float muscle) {
    const float a = (((fat - 200.f) * .5f) / (1000.f - 200.f)) + 1.f;
    const float b = ((muscle - 50.f) * 1.f) / (1000.f - 50.f);
    const float result = b + a;
    return result > 2.f ? 2.f : result;
}

FightTask::FightTask(const FightEntity* entity, std::int32_t command, std::uint32_t period)
    : idlePeriod(static_cast<std::uint16_t>(std::min(period, 60000u))), hasTarget(entity != nullptr),
      target(entity ? *entity : FightEntity{}), nextCommand(static_cast<std::int8_t>(command)) {}
FightTask::~FightTask() {
    if (anim)
        anim->SetDeleteCallback(nullptr);
    if (idleAnim)
        idleAnim->SetDeleteCallback(nullptr);
}
void FightTask::DropAnim() {
    if (anim)
        anim->SetDeleteCallback(nullptr);
    anim = nullptr;
}
bool FightTask::ControlFight(const FightEntity* entity, std::uint8_t command) {
    inControl = true;
    hasTarget = entity != nullptr;
    target = entity ? *entity : FightEntity{};
    const auto c = std::bit_cast<std::int8_t>(command);
    if (c > nextCommand)
        nextCommand = c;
    return true;
}
float FightTask::GetRange(const MeleeData& data) const {
    return data.Combo(static_cast<std::uint8_t>(std::max<int>(comboSet, 4))).range;
}
float FightTask::GetStrikeDamage(const FightPed& ped, const MeleeData& data) const {
    const float damage = data.Combo(static_cast<std::uint8_t>(comboSet)).damage[static_cast<unsigned>(currentMove)];
    if (ped.IsPlayer())
        return ped.adrenaline ? 50.f : ped.damageModifier * damage;
    if (ped.weapons.Active().type == weapon::BrassKnuckle)
        return damage * 1.5f;
    if (ped.weapons.Active().type == weapon::Unarmed)
        return damage * ped.npcUnarmedDamage;
    return damage;
}
bool FightTask::IsComboSet(const MeleeData& data) const {
    const auto flags = data.Combo(static_cast<std::uint8_t>(std::max<int>(comboSet, 4))).flags;
    return (flags & (0x10u << (static_cast<std::uint8_t>(currentMove) & 31))) != 0;
}
bool FightTask::IsHitComboSet(const MeleeData& data) const {
    if (currentMove > 2)
        return false;
    const auto flags = data.Combo(static_cast<std::uint8_t>(std::max<int>(comboSet, 4))).flags;
    return (flags & (0x1000u << (static_cast<std::uint8_t>(currentMove) & 31))) != 0;
}
std::int32_t FightTask::GetComboAnimGroupID(const MeleeData& data) const {
    return data.Combo(static_cast<std::uint8_t>(std::max<int>(comboSet, 4))).animGroup;
}
void FightTask::FinishMeleeAnim(AnimBlendAssociation& a) {
    if (anim == &a)
        anim = nullptr;
    else if (idleAnim == &a)
        idleAnim = nullptr;
    if (a.animId == 0x2F)
        finished = true;
    if (!idleAnim && Ending(lastCommand))
        finished = true;
}
std::uint8_t FightTask::GetAvailableComboSet(FightPed& ped, const FightInputs& in, FightHost& host,
                                             std::int8_t command) {
    if (command < 0) {
        if (requiredAnimGroup != 33 && !animsReferenced && host.AnimGroupLoaded(requiredAnimGroup)) {
            host.AnimBlockReference(requiredAnimGroup, true);
            animsReferenced = true;
        }
        return 0;
    }
    if (command != 0 && command != 2 && !Attack(command))
        return 0;
    const WeaponInfo* weapon = in.weapons->Get(ped.weapons.Active().type);
    std::uint8_t id = weapon->baseCombo;
    if (command == 12 || (id == 4 && (command == 0 || command == 2)))
        id = ped.fightingStyle;
    if (command == 0 && !(in.melee->Combo(id).flags & 0x400))
        return 4;
    const auto group = in.melee->Combo(id).animGroup;
    if (group == 33)
        return id;
    if (group != requiredAnimGroup) {
        if (animsReferenced) {
            host.AnimBlockReference(requiredAnimGroup, false);
            animsReferenced = false;
        }
        requiredAnimGroup = group;
    } else if (animsReferenced)
        return id;
    if (host.AnimGroupLoaded(group)) {
        host.AnimBlockReference(group, true);
        animsReferenced = true;
        return id;
    }
    host.RequestAnimGroup(group);
    if (Attack(nextCommand))
        nextCommand = 11;
    return 4;
}
void FightTask::SetPlayerMoveAnim(FightPed& p, const FightInputs& in) {
    auto* f = RpAnimBlendClumpGetAssociation(p.clump, 0x29);
    auto* l = RpAnimBlendClumpGetAssociation(p.clump, 0x2A);
    auto* b = RpAnimBlendClumpGetAssociation(p.clump, 0x2B);
    auto* r = RpAnimBlendClumpGetAssociation(p.clump, 0x2C);
    const float len = std::sqrt(p.moveX * p.moveX + p.moveY * p.moveY);
    if ((!nextCommand && !comboSet) || len < .1f) {
        for (auto* a : {f, l, b, r})
            if (a)
                a->blendDelta = -8.f;
        comboSet = lastCommand = nextCommand = 0;
        return;
    }
    const float inverse = 1.f / (std::fabs(p.moveY) + std::fabs(p.moveX));
    const float x = inverse * p.moveX, y = inverse * p.moveY;
    const auto set = [&](AnimBlendAssociation*& a, int id, float blend) {
        if (!a)
            a = in.anims->AddAnimation(p.clump, 0, id);
        if (a)
            a->blendAmount = blend;
    };
    if (x > 0.f) {
        if (l)
            l->blendAmount = 0.f;
        set(r, 0x2C, x);
    } else if (x < 0.f) {
        if (r)
            r->blendAmount = 0.f;
        set(l, 0x2A, -x);
    }
    if (y < 0.f) {
        if (b)
            b->blendAmount = 0.f;
        set(f, 0x29, -y);
    } else if (y > 0.f) {
        if (f)
            f->blendAmount = 0.f;
        set(b, 0x2B, y);
    }
    comboSet = 1;
    lastCommand = nextCommand;
    nextCommand = 0;
}
void FightTask::StartAnim(FightPed& p, const FightInputs& in, FightHost& host, std::int32_t move) {
    if (move < 0) {
        nextCommand = 0;
        return;
    }
    DropAnim();
    if (Attack(nextCommand)) {
        currentMove = static_cast<std::int8_t>(move);
        continueStrike = 1;
        anim = in.anims->BlendAnimation(p.clump, Combo(in, comboSet).animGroup, 0xD6 + move, 8.f);
        if (anim) {
            anim->SetFinishCallback(FightCallback{this});
            if (move == 3 && anim->currentTime == 0.f)
                anim->SetCurrentTime(Combo(in, comboSet).groundLoopStart);
            if (p.hasPlayerData) {
                anim->speed = p.attackSpeedModifier;
                if (move < 4)
                    Still(p);
            }
        }
    } else if (nextCommand == 2) {
        currentMove = 0;
        continueStrike = 0;
        if (!(Combo(in, comboSet).flags & 0x200))
            comboSet = 4;
        anim = in.anims->BlendAnimation(p.clump, Combo(in, comboSet).animGroup, 0xDE, 8.f);
        if (anim)
            anim->SetFinishCallback(FightCallback{this});
    } else if (nextCommand == 0) {
        comboSet = currentMove = continueStrike = 0;
        if (p.physics.moveState >= 4 && p.IsPlayer())
            finished = true;
        else {
            comboSet = static_cast<std::int8_t>(GetAvailableComboSet(p, in, host, 0));
            if (!idleAnim) {
                idleAnim = in.anims->BlendAnimation(p.clump, Combo(in, comboSet).animGroup, 0xDF, 8.f);
                if (idleAnim)
                    idleAnim->SetDeleteCallback(FightCallback{this});
            } else if (idleAnim->blendAmount < 1.f && idleAnim->blendDelta <= 0.f)
                idleAnim = in.anims->BlendAnimation(p.clump, Combo(in, comboSet).animGroup, 0xDF, 8.f);
            if (p.IsPlayer()) {
                p.moveX = p.moveY = 0.f;
                SetPlayerMoveAnim(p, in);
            }
        }
    } else if (Ending(nextCommand) || nextCommand == 18) {
        const auto command = nextCommand;
        if (p.hasPlayerData) {
            p.moveX = p.moveY = 0.f;
            SetPlayerMoveAnim(p, in);
            if (command == 17)
                p.moveBlendRatio = 2.f;
            else if (command == 16)
                p.moveBlendRatio = 1.f;
        }
        const int id = command == 17 ? 1 : command == 16 ? 0 : 3;
        in.anims->BlendAnimation(p.clump, p.animGroup, id,
                                 command == 17 || command == 16 ? 8.f
                                 : command == 15                ? 4.f
                                                                : 2.f);
        if (idleAnim)
            idleAnim->flags &= ~kAnimPlaying;
        else
            finished = true;
        nextCommand = 16;
    }
    lastCommand = nextCommand;
    nextCommand = 0;
}

bool FightTask::FindTargetOnGround(FightPed& p, const FightInputs& in) {
    if (!in.kickingWhenDown)
        return false;
    const float radius = Combo(in, comboSet).radius[3];
    const float side = (in.melee->levels[2].y + radius) + .2f;
    const float reach = (in.melee->levels[2].y + radius) + .4f;
    const auto delta = [&](const FightEntity& e) {
        return Vector3{e.matrix.position.x - p.physics.matrix.position.x,
                       e.matrix.position.y - p.physics.matrix.position.y,
                       e.matrix.position.z - p.physics.matrix.position.z};
    };
    const auto dot = [](const Vector3& a, const Vector3& b) { return (a.z * b.z + a.y * b.y) + a.x * b.x; };
    if (hasTarget && target.type == 3) {
        const float boneZ = target.collision ? target.collision->sphereCentre.z : target.matrix.position.z;
        if (target.alive && !(boneZ < p.physics.matrix.position.z - .2f) && !target.ducking)
            return false;
        if (target.fallAnimationPlaying)
            return false;
        const Vector3 d = delta(target);
        const float targetReach = target.alive && target.ducking ? reach - .4f : reach;
        if (std::fabs(dot(d, target.matrix.forward)) >= targetReach)
            return false;
        const Vector3 cross{d.y * target.matrix.forward.z - d.z * target.matrix.forward.y,
                            d.z * target.matrix.forward.x - d.x * target.matrix.forward.z,
                            d.x * target.matrix.forward.y - d.y * target.matrix.forward.x};
        return std::sqrt((cross.z * cross.z + cross.y * cross.y) + cross.x * cross.x) < side;
    }
    if (hasTarget || !p.IsPlayer())
        return false;
    FightEntity* best = nullptr;
    float bestAngle = follow_camera::kPi, bestHeading = 0.f;
    for (auto& e : in.nearbyPeds.first(std::min<std::size_t>(16, in.nearbyPeds.size()))) {
        const float boneZ = e.collision ? e.collision->sphereCentre.z : e.matrix.position.z;
        if (e.alive && !(boneZ < p.physics.matrix.position.z - .2f))
            continue;
        const Vector3 d = delta(e);
        if (std::fabs(dot(d, e.matrix.forward)) >= side || std::fabs(dot(d, e.matrix.right)) >= reach)
            continue;
        const float heading = follow_camera::ToFloat(follow_camera::Atan2(-d.x, d.y));
        float angle = heading - p.physics.currentRotation;
        if (angle < -follow_camera::kPi)
            angle += follow_camera::kTwoPi;
        if (angle > follow_camera::kPi)
            angle -= follow_camera::kTwoPi;
        angle = std::fabs(angle);
        if (angle >= 1.0471976f)
            continue;
        if (best && !(best->health <= 0.f && e.health > 0.f) && !(angle < bestAngle))
            continue;
        best = &e;
        bestAngle = angle;
        bestHeading = heading;
    }
    if (best) {
        p.physics.aimingRotation = bestHeading;
        return true;
    }
    return false;
}

std::int16_t FightTask::ChooseAttackPlayer(FightPed& p, const FightInputs& in) {
    std::int16_t move = -1;
    const bool turnToNearby = !hasTarget;
    if (!Attack(nextCommand) || comboSet < 4)
        move = 1;
    std::uint8_t flags = static_cast<std::uint8_t>(Combo(in, comboSet).flags);
    if (comboSet > 4 && comboSet <= 7)
        flags &= p.allowedMoves;
    if (move < 0) {
        if (anim && currentMove != 3 && currentMove != 4) {
            Still(p);
            const int last = (flags & 2) ? 2 : (flags & 1) ? 1 : 0;
            if (!FindTargetOnGround(p, in)) {
                if (nextCommand != lastCommand && chainCounter <= 2) {
                    ++chainCounter;
                    const auto which = static_cast<std::uint8_t>(currentMove - lastCommand + nextCommand);
                    move = (which & 1) ? 0 : (which & 2) ? 1 : 2;
                    if (move > last)
                        move = 0;
                } else {
                    move = static_cast<std::int16_t>(currentMove + 1);
                    if (move > last)
                        move = -1;
                }
            }
        } else if (p.physics.moveState > 4) {
            if (!(flags & 8))
                comboSet = 4;
            move = 4;
        } else if (FindTargetOnGround(p, in)) {
            if (anim && nextCommand != lastCommand)
                return -1;
            if (!(flags & 4) || (hasTarget && target.type == 3 && !target.ducking))
                comboSet = 4;
            return 3;
        } else {
            chainCounter = 0;
            move = 0;
        }
    }
    if (turnToNearby) {
        float best = 1000.f, heading = -1000.f;
        const auto& at = p.physics.matrix.position;
        for (const auto& e : in.nearbyPeds.first(std::min<std::size_t>(16, in.nearbyPeds.size()))) {
            if (!e.alive)
                continue;
            const auto& b = e.matrix.position;
            const float x = b.x - at.x, y = b.y - at.y, z = b.z - at.z;
            if (!((z * z + y * y) + x * x < 4.f))
                continue;
            const float h = follow_camera::ToFloat(follow_camera::Atan2(-x, y));
            float a = h - p.physics.currentRotation;
            if (a > follow_camera::kPi)
                a -= follow_camera::kTwoPi;
            else if (a < -follow_camera::kPi)
                a += follow_camera::kTwoPi;
            a = std::fabs(a);
            if (a < best) {
                best = a;
                heading = h;
            }
        }
        if (heading > -10.f)
            p.physics.aimingRotation = heading;
    }
    return move;
}

// ChooseAttackAI (0x624A40): one rand() / 32767 picks the move the combo's flags allow: the
// heavy hit (2) above 0.8 unless the flag 0x40 spares a wanted player with more than 20 health,
// the ground kick (3) on a target on the ground, the second hit (1) above 0.5, else the first.
// Below combo set 4 the exe reads the flags before the table; the commands that get there (3,
// 7..10) start no move in StartAnim, so only the rand() and the ground test count.
std::int16_t ChooseAttackAIMove(std::uint8_t flags, std::int8_t comboSet, std::uint8_t allowedMoves,
                                bool targetSparesHeavy, std::int32_t rand, const std::function<bool()>& onGround) {
    if (comboSet > 4 && comboSet <= 7)
        flags &= allowedMoves;
    const float roll = static_cast<float>(rand) * 3.0518509e-05f; // fst: kept as a float
    if (roll > .8f && (flags & 2)) {
        if (!((flags & 0x40) && targetSparesHeavy))
            return 2;
    } else if (onGround() && (flags & 4))
        return 3;
    if (roll > .5f && (flags & 1))
        return 1;
    return 0;
}

std::int16_t FightTask::ChooseAttackAI(FightPed& p, const FightInputs& in, FightHost& host) {
    const std::uint8_t flags = comboSet >= 4 ? static_cast<std::uint8_t>(Combo(in, comboSet).flags) : 0;
    const bool spares = hasTarget && target.type == 3 && target.isPlayer && target.wantedLevel > 0 && target.health > 20.f;
    const auto rand = static_cast<std::int32_t>(host.Random());
    return ChooseAttackAIMove(flags, comboSet, p.allowedMoves, spares, rand, [&] { return FindTargetOnGround(p, in); });
}

bool FightTask::ProcessPed(FightPed& p, const FightInputs& in, FightHost& host) {
    if (finished) {
        if (idleAnim) {
            idleAnim->SetDeleteCallback(nullptr);
            if (idleAnim->blendAmount > 0.f && idleAnim->blendDelta >= 0.f)
                in.anims->BlendAnimation(p.clump, p.animGroup, 3, 8.f);
            idleAnim = nullptr;
        }
        return true;
    }
    if (comboSet != 0 && inControl)
        idleCounter = 0;
    else
        idleCounter = static_cast<std::uint16_t>(idleCounter + Ftol((in.timeStep * .02f) * 1000.f));
    if (!inControl && (nextCommand < 1 || (anim && anim->animId == 0x2F)))
        return false;
    if (!idleAnim) {
        if (Ending(lastCommand))
            finished = true;
        else if (!anim && !(p.physics.moveState > 4 && p.IsPlayer())) {
            std::uint8_t id = in.weapons->Get(p.weapons.Active().type)->baseCombo;
            if (id == 4)
                id = p.fightingStyle;
            if (!(in.melee->Combo(id).flags & 0x400))
                id = 4;
            else
                id = GetAvailableComboSet(p, in, host, 0);
            comboSet = static_cast<std::int8_t>(id);
            idleAnim = in.anims->BlendAnimation(p.clump, Combo(in, comboSet).animGroup, 0xDF, 4.f);
            if (idleAnim)
                idleAnim->SetDeleteCallback(FightCallback{this});
            Still(p);
            p.swimmingMoveState = 1;
            comboSet = lastCommand = 0;
        }
    }
    if (requiredAnimGroup != 33 && !animsReferenced)
        GetAvailableComboSet(p, in, host, -1);
    if (!anim) {
        if (p.IsPlayer() && idleCounter > idlePeriod && !nextCommand && !comboSet)
            nextCommand = 1;
        if ((nextCommand || comboSet) && lastCommand != 16) {
            comboSet = static_cast<std::int8_t>(GetAvailableComboSet(p, in, host, nextCommand));
            if (p.IsPlayer()) {
                if (nextCommand >= 3 && nextCommand <= 6)
                    SetPlayerMoveAnim(p, in);
                else
                    StartAnim(p, in, host, ChooseAttackPlayer(p, in));
            } else
                StartAnim(p, in, host, ChooseAttackAI(p, in, host)); // 0x629C40
        }
    } else if (comboSet < 4) {
        if ((lastCommand == 8 || lastCommand == 10) && anim->currentTime / anim->hierarchy->totalTime > .4f &&
            anim->blendDelta > -4.f)
            anim->blendDelta = -4.f;
        else if (lastCommand == 3) {
            if (nextCommand == 3)
                nextCommand = 0;
            else if (anim->blendDelta > -4.f)
                anim->blendDelta = -4.f;
        }
    } else {
        const auto& combo = Combo(in, comboSet);
        if (p.weapons.Active().type == weapon::Chainsaw)
            host.Audio(0x9A, 0.f, 1.f, -1);
        if (lastCommand == 2) {
            if (nextCommand == 2) {
                if (anim->HasFlag(kAnimPlaying) &&
                    ((anim->currentTime < combo.blockStart && anim->currentTime + anim->timeStep >= combo.blockStart) ||
                     (anim->currentTime < combo.blockEnd && anim->currentTime + anim->timeStep >= combo.blockEnd))) {
                    anim->flags &= ~kAnimPlaying;
                    anim->SetCurrentTime(combo.blockStart);
                }
            } else {
                if (!anim->HasFlag(kAnimPlaying) && anim->blendAmount > 0.f && anim->blendDelta >= 0.f)
                    anim->blendDelta = -4.f;
                if (nextCommand >= 11)
                    DropAnim();
            }
            if (nextCommand == 2)
                nextCommand = 0;
        } else if (anim->blendAmount > .9f && anim->blendDelta >= 0.f) {
            const unsigned move = static_cast<std::uint8_t>(currentMove);
            if (move < 5 && anim->currentTime > combo.fireTime[move] &&
                anim->currentTime - anim->timeStep <= combo.fireTime[move]) {
                host.Audio(0x3C, 0.f, 1.f, -1, combo.hitAnim[move]);
                if (comboSet == 5 && currentMove >= 0 && currentMove <= 2) {
                    static constexpr std::int32_t extra[] = {300, 400, 500};
                    host.Audio(0x3C, 0.f, 1.f, -1, combo.hitAnim[move], extra[move]);
                }
                if (Attack(nextCommand))
                    nextCommand = 0;
                const auto level = combo.hitLevel[move];
                if (level != 7 && level < in.melee->levels.size()) {
                    const auto& offset = in.melee->levels[level];
                    Vector3 at = TransformPoint(p.physics.matrix, {offset.x, offset.y, offset.z});
                    if (move == 4) {
                        at.x += p.physics.moveSpeed.x * in.timeStep;
                        at.y += p.physics.moveSpeed.y * in.timeStep;
                        at.z += p.physics.moveSpeed.z * in.timeStep;
                    }
                    FightStrike(p, in, host, at);
                }
            } else if (move < 5 && anim->currentTime >= combo.comboFollowOnTime[move] && Attack(nextCommand)) {
                if (currentMove == 0 || currentMove == 1 || currentMove == 4) {
                    if (currentMove == 4 && comboSet == 12 && p.IsPlayer())
                        anim->SetCurrentTime(combo.fireTime[move] - .01f);
                    else {
                        comboSet = static_cast<std::int8_t>(GetAvailableComboSet(p, in, host, nextCommand));
                        // 0x629FBC: the AI chains to the next move of the combo.
                        StartAnim(p, in, host,
                                  p.IsPlayer() ? ChooseAttackPlayer(p, in) : static_cast<std::int16_t>(currentMove + 1));
                    }
                } else if (currentMove == 3 && p.IsPlayer() && ChooseAttackPlayer(p, in) == 3)
                    StartAnim(p, in, host, 3);
            }
        }
    }
    if (hasTarget) {
        const float x = target.matrix.position.x - p.physics.matrix.position.x,
                    y = target.matrix.position.y - p.physics.matrix.position.y;
        p.physics.aimingRotation = follow_camera::ToFloat(follow_camera::Atan2(-x, y));
    } else if (p.IsPlayer() && in.mouse3rdPerson && in.padTarget)
        p.physics.aimingRotation = follow_camera::ToFloat(follow_camera::Atan2(-in.cameraFront.x, in.cameraFront.y));
    inControl = false;
    return false;
}

bool FightTask::MakeAbortable(FightPed& p, const FightInputs& in, FightHost&, std::int32_t priority) {
    if (priority != 1 && priority != 2) {
        nextCommand = 1;
        return false;
    }
    if (anim) {
        if (priority == 2)
            anim->blendDelta = -1000.f;
        DropAnim();
    }
    if (idleAnim) {
        idleAnim->SetDeleteCallback(nullptr);
        if (idleAnim->blendAmount > 0.f && idleAnim->blendDelta >= 0.f)
            in.anims->BlendAnimation(p.clump, p.animGroup, 3, priority == 2 ? 1000.f : 16.f);
        idleAnim = nullptr;
    }
    if (p.hasPlayerData) {
        p.moveX = p.moveY = 0.f;
        SetPlayerMoveAnim(p, in);
    }
    finished = true;
    return true;
}

ColModel FightTask::FightSetUpCol(float radius) {
    ColModel model;
    model.sphereRadius = radius;
    model.boxMin = {-radius, -radius, -radius};
    model.boxMax = {radius, radius, radius};
    model.spheres.push_back({{}, radius, {0, 0, 0, 255}});
    return model;
}

bool FightTask::FightHitPed(FightPed& p, const FightInputs& in, FightHost& host, FightEntity& victim,
                            const Vector3& point, const Vector3&, std::int16_t piece) {
    if (victim.gettingUp && victim.type == 3 && victim.isPlayer)
        return false;
    const auto& combo = Combo(in, comboSet);
    const int move = static_cast<std::uint8_t>(currentMove), weapon = p.weapons.Active().type;
    const auto damage = Ftol(GetStrikeDamage(p, *in.melee));
    continueStrike = -1;
    const auto& at = p.physics.matrix.position;
    // GetLocalDirectionPed (0x5F13F0), including its single negative-angle adjustment.
    const auto heading = follow_camera::Atan2(-(at.x - victim.matrix.position.x), at.y - victim.matrix.position.y);
    float angle = follow_camera::ToFloat(heading - double(victim.currentRotation));
    angle += follow_camera::Bits(0x3F490FDB);
    if (angle < 0.f)
        angle += follow_camera::kTwoPi;
    const auto direction = static_cast<std::uint8_t>(Ftol(angle * follow_camera::Bits(0x3F22F983)));
    const bool accepted = host.DamagePed(victim, weapon, damage, piece, direction);
    if (weapon == weapon::Chainsaw)
        host.Audio(0x9B, 0.f, 1.f, -1);
    const int sound = direction == 0 ? combo.hitAnim[move] : combo.altHitAnim[move];
    host.Audio(sound, 0.f, 1.f, victim.id, 0, direction == 0 && comboSet == 7 && move == 1 ? 400 : 0);
    static constexpr int extra[] = {300, 400, 500};
    if (comboSet == 5 && move <= 2)
        host.Audio(sound, 0.f, 1.f, victim.id, 0, extra[move]);
    else if (direction == 0 && comboSet == 7 && move == 1)
        host.Audio(combo.hitAnim[1], 0.f, 1.f, victim.id, 0, Ftol(400.f * 2.8f));
    if (p.IsPlayer())
        host.Say(0x59);
    host.ExternalEvent(0x5E05B0, victim.id, point); // CEventSoundQuiet, source radius 55
    // The blood selection advances rand even when presentation does not draw particles.
    const bool sharp = comboSet == 8 || comboSet == 9 || comboSet == 10 || comboSet == 11 || comboSet == 12;
    const int chance = sharp ? 100 : comboSet == 4 && move == 4 ? -1 : Ftol(100.f - victim.health);
    const int roll = Ftol((static_cast<float>(host.Random() & 0xFFFF) * .000030517578125f) * 100.f);
    if (roll < chance)
        host.ExternalEvent(0x49EB00, victim.id, point);
    return accepted;
}

void FightTask::FightHitCar(FightPed& p, const FightInputs& in, FightHost& host, FightEntity& victim,
                            const Vector3& point, const Vector3& direction, std::int16_t piece, std::int8_t surface) {
    const auto damage = GetStrikeDamage(p, *in.melee);
    const int weapon = p.weapons.Active().type;
    const float before = victim.health;
    const float amount = (victim.mass * damage) * (weapon == weapon::Chainsaw ? .00075f : .01f);
    if (weapon == weapon::Chainsaw)
        host.ExternalEvent(0x49F040, victim.id, point);
    host.DamageVehicle(victim, weapon, amount, piece, point, direction);
    host.ExternalEvent(0x532010, victim.id, point); // CCrime::ReportCrime, type 21
    for (unsigned i = 0; i < victim.vehicleOccupants; ++i)
        host.ExternalEvent(0x4B18D0, victim.id, point);
    if (victim.health < before) {
        victim.lastWeaponDamage = weapon;
        victim.lastDamageEntity = p.physics.worldId;
    }
    if (weapon == weapon::Chainsaw)
        host.Audio(0x9B, 0.f, 1.f, -1);
    host.Audio(Combo(in, comboSet).hitAnim[static_cast<unsigned>(currentMove)], 0.f, 1.f, victim.id, surface);
    host.ExternalEvent(0x49F670, victim.id, point); // bullet impact particle's melee entry, type 4
}

void FightTask::FightHitObj(FightPed& p, const FightInputs& in, FightHost& host, FightEntity& victim,
                            const Vector3& point, const Vector3& direction, std::int16_t, std::int8_t surface) {
    const float damage = GetStrikeDamage(p, *in.melee);
    if (victim.colDamageEffect < 200 && !victim.disableCollisionForce &&
        victim.objectCollisionDamageMultiplier < 99.9f) {
        if ((victim.staticObject || victim.movingComponent) && victim.objectUprootLimit <= 0.f) {
            victim.staticObject = false;
            victim.movingComponent = false;
            host.ExternalEvent(0x542800, victim.id, point); // CPhysical::AddToMovingList
        }
        if (!victim.staticObject && !victim.movingComponent) {
            const float scale = victim.disableZ ? -.1f : -.5f;
            host.ApplyForce(victim, {direction.x * scale, direction.y * scale, direction.z * scale},
                            {point.x - victim.matrix.position.x, point.y - victim.matrix.position.y,
                             point.z - victim.matrix.position.z},
                            true);
        }
    }
    host.DamageObject(victim, p.weapons.Active().type, damage * 10.f, point, direction);
    if (p.weapons.Active().type == weapon::Chainsaw)
        host.Audio(0x9B, 0.f, 1.f, -1);
    host.Audio(Combo(in, comboSet).hitAnim[static_cast<unsigned>(currentMove)], 0.f, 1.f, victim.id, surface);
    host.ExternalEvent(0x49F670, victim.id, point);
}

void FightTask::FightStrike(FightPed& p, const FightInputs& in, FightHost& host, const Vector3& position) {
    const unsigned move = static_cast<std::uint8_t>(currentMove);
    const auto& combo = Combo(in, comboSet);
    const float radius = combo.radius[move];
    if (p.IsPlayer() && p.weapons.Active().type != 0)
        host.ExternalEvent(0x71CF50, -1, position); // glass
    ColModel hit = FightSetUpCol(radius);
    Matrix hitMatrix = p.physics.matrix;
    hitMatrix.position = position;
    Vector3 at = position;
    bool noPedHit = true;
    FightEntity* accepted = nullptr;
    const auto squared = [](const Vector3& d) { return (d.x * d.x + d.y * d.y) + d.z * d.z; };
    for (auto& e : in.nearbyPeds.first(std::min<std::size_t>(16, in.nearbyPeds.size()))) {
        if (!e.collision || (!e.collisionEnabled && e.alive))
            continue;
        const Vector3 bound = e.collisionSpheresInWorldSpace ? e.collision->sphereCentre
                                                             : TransformPoint(e.matrix, e.collision->sphereCentre);
        const float boundRadius =
            (e.collision->sphereRadius + radius) + (combo.hitLevel[move] >= 4 ? radius * .5f : 0.f);
        const float x = bound.x - at.x, y = bound.y - at.y;
        if (x * x + y * y >= boundRadius * boundRadius)
            continue;
        for (int attempt = 0; attempt < 2; ++attempt) {
            bool touched = false;
            for (const auto& sphere : e.collision->spheres) {
                const Vector3 c =
                    e.collisionSpheresInWorldSpace ? sphere.centre : TransformPoint(e.matrix, sphere.centre);
                const Vector3 d{c.x - at.x, c.y - at.y, c.z - at.z};
                const float reach = sphere.radius + radius;
                if (squared(d) < reach * reach) {
                    if (FightHitPed(p, in, host, e, at, d, 3))
                        accepted = &e;
                    noPedHit = false;
                    touched = true;
                    break;
                }
            }
            if (touched || combo.hitLevel[move] < 4)
                break;
            at.x += (p.physics.matrix.forward.x * 1.5f) * radius;
            at.y += (p.physics.matrix.forward.y * 1.5f) * radius;
            at.z += (p.physics.matrix.forward.z * 1.5f) * radius;
        }
    }
    const auto others = [&](std::span<FightEntity> entities, bool cars) {
        for (auto& e : entities) {
            if (!e.collision || (!cars && !e.collisionEnabled))
                continue;
            const Vector3 bound = TransformPoint(e.matrix, e.collision->sphereCentre);
            const Vector3 d{bound.x - at.x, bound.y - at.y, bound.z - at.z};
            const float reach = e.collision->sphereRadius + radius;
            if (squared(d) >= reach * reach)
                continue;
            std::array<ColPoint, 32> points;
            if (ProcessColModels(hitMatrix, hit, e.matrix, *e.collision, points, nullptr, nullptr, false) > 0) {
                const auto& c = points[0];
                if (cars)
                    FightHitCar(p, in, host, e, c.point, c.normal, c.pieceB, static_cast<std::int8_t>(c.surfaceB));
                else
                    FightHitObj(p, in, host, e, c.point, c.normal, c.pieceB, static_cast<std::int8_t>(c.surfaceB));
            }
        }
    };
    others(in.nearbyVehicles.first(std::min<std::size_t>(16, in.nearbyVehicles.size())), true);
    others(in.nearbyObjects, false);
    if (noPedHit && p.IsPlayer())
        host.ExternalEvent(0x5E05B0, -1, position); // quiet event, source radius 40
    if (comboSet == 7 && currentMove == 1 && anim && (!accepted || !accepted->hasHitReaction)) {
        anim->blendDelta = -4.f;
        anim->flags = (anim->flags & ~kAnimPlaying) | 4;
    }
}

void ProcessPlayerFight(FightPed& p, std::unique_ptr<FightTask>& task, const PlayerFightInputs& buttons,
                        const FightInputs& in, FightHost&) {
    if (buttons.attached)
        return;
    const WeaponInfo* weapon = in.weapons->Get(p.weapons.Active().type);
    if (!weapon || weapon->fire != WeaponFire::Melee)
        return;
    std::int8_t command = 0;
    const auto melee = buttons.meleeCommand ? buttons.meleeCommand : buttons.attackJustDown ? 1 : 0;
    if (melee == 1)
        command = 11;
    else if (melee == 4)
        command = weapon->Has(weapon_flag::Heavy) ? 11 : 12;
    else if (melee == 3)
        command = 2;
    else if (buttons.attack && p.weapons.Active().type == weapon::Chainsaw && task)
        command = 11;
    if (command) {
        if (!task && !buttons.otherAttackTask)
            task = std::make_unique<FightTask>(nullptr, command, 2000);
        else if (task)
            task->ControlFight(nullptr, static_cast<std::uint8_t>(command));
    } else if (task) {
        if (p.physics.moveState == 1 && buttons.sprint) // 0x685F70: move state 1 and CPad::GetSprint
            task->ControlFight(nullptr, 15);
        else
            task->ControlFight(nullptr, p.weapons.chosenWeapon != p.weapons.activeSlot ? 1 : 0);
    }
}

void ApplyFightObjectForce(PedPhysicsWorld& world, std::int32_t entity, const Vector3& force, const Vector3& point,
                           bool turn) {
    auto body = objphys::ObjectBody(world, entity);
    objphys::ApplyForce(body, force, point, turn);
}

ColModel MakeFightPedHitModel(const std::function<Matrix(std::int32_t)>& matrix) {
    // Table 0x8A6308, stride 0x1C: bone id, piece, local x, radius (local y/z are zero).
    struct Sphere {
        int bone;
        std::uint8_t piece;
        float x, radius;
    };
    static constexpr Sphere spheres[] = {{5, 9, .05f, .15f},  {3, 3, .2f, .2f},     {3, 3, 0.f, .2f},
                                         {2, 4, -.1f, .2f},   {32, 5, .06f, .14f},  {22, 6, .06f, .14f},
                                         {33, 5, .05f, .14f}, {23, 6, .05f, .14f},  {42, 7, -.1f, .18f},
                                         {52, 8, -.1f, .18f}, {43, 7, -.18f, .16f}, {53, 8, -.18f, .16f}};
    ColModel model;
    model.sphereCentre = matrix(3).position;
    model.sphereRadius = 1.5f;
    const auto c = model.sphereCentre;
    model.boxMin = {c.x - 1.2f, c.y - 1.2f, c.z - 1.2f};
    model.boxMax = {c.x + 1.2f, c.y + 1.2f, c.z + 1.2f};
    for (const auto& s : spheres)
        model.spheres.push_back({TransformPoint(matrix(s.bone), {s.x, 0, 0}), s.radius, {62, s.piece, 0, 0}});
    return model;
}
} // namespace sa
