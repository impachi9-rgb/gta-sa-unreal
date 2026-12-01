#include "PlayerGroup.h"

#include "Weather.h" // DistToLine (CCollision::DistToLine 0x417610)

#include <cmath>
#include <cstdint>
#include <limits>

namespace sa {
namespace {

// _ftol (0x821B40): truncation; out of range gives 0x80000000.
std::int32_t Ftol(float value)
{
    if (!(value > -2147483648.0f && value < 2147483648.0f)) {
        return std::numeric_limits<std::int32_t>::min();
    }
    return static_cast<std::int32_t>(value);
}

// The counters' step: FLD ms_fTimeStep, FMUL 0.02 (0x858B38), FMUL 1000 (0x858C4C), _ftol, ADD word.
std::uint16_t AddStep(std::uint16_t timer, float timeStep)
{
    const float scaled = timeStep * 0.02f;
    const float ms = scaled * 1000.0f;
    return static_cast<std::uint16_t>(timer + static_cast<std::uint16_t>(Ftol(ms)));
}

constexpr std::uint16_t kHoldToDisband = 0x4B0; // 1200 ms

} // namespace

GroupBehaviourActions ProcessGroupBehaviour(PlayerGroupControl& control, const GroupBehaviourInputs& in)
{
    GroupBehaviourActions out;
    const bool targetPed = in.target != -1 && in.targetIsPed;
    // 0x60D36F: the forward key, on foot only.
    if (!in.inVehicle) {
        if (in.forwardDown) {
            control.forwardTimer = AddStep(control.forwardTimer, in.timeStep);
            // 0x60D3BF: exactly 1200, not "at least".
            if (control.forwardTimer == kHoldToDisband && !control.groupStuffDisabled) {
                out.disbandOnForward = true;
            }
        } else {
            if (control.forwardTimer != 0 && control.forwardTimer < kHoldToDisband) {
                if (!targetPed || (in.targetPedType != kPedTypeGang2 && !in.recruitCheat)) {
                    out.forwardOrder = 1; // TellGroupToStartFollowingPlayer(1, 1, 0)
                } else if (!control.groupStuffDisabled) {
                    out.forwardRecruit = in.target;
                }
            }
            control.forwardTimer = 0;
        }
    }
    // 0x60D434: the wait key and the Grove peds' hate of the cops, unless the group is disabled.
    if (control.groupStuffDisabled) {
        return out;
    }
    if (!in.inVehicle) {
        if (!in.backDown) {
            if (control.backTimer != 0 && control.backTimer < kHoldToDisband) {
                if (!targetPed || in.targetPedType != kPedTypeGang2) {
                    out.backOrder = 0; // TellGroupToStartFollowingPlayer(0, 1, 0)
                } else {
                    out.backRecruit = in.target;
                }
            }
            control.backTimer = 0;
        } else {
            control.backTimer = AddStep(control.backTimer, in.timeStep);
            if (control.backTimer > kHoldToDisband - 1) {
                out.disbandOnBack = true;
            }
        }
    }
    // 0x60D4F6: (m_FrameCounter & 0x1F) == 6, every Grove ped in the pool.
    if ((in.frameCounter & 0x1F) == 6) {
        out.groveHateCops = in.wantedLevel < 1 ? 0 : 1;
    }
    return out;
}

JoinGroupResult MakeThisPedJoinOurGroup(const JoinGroupInputs& in)
{
    JoinGroupResult out;
    if (in.druggedUp) {
        out.outcome = JoinGroupOutcome::Drugged;
        return out;
    }
    if (in.killingOnFoot || !(in.pedType == kPedTypeGang2 || in.recruitCheat) || in.alreadyMember) {
        return out;
    }
    // 0x60C8D6: the script limit when it is not above the respect limit.
    std::int32_t limit = in.maxFromRespect;
    if (static_cast<std::int32_t>(in.scriptLimit) <= limit) {
        limit = in.scriptLimit;
    }
    // 0x60C8F5: GetStatValue(0xB5) == 1.0 (0x858624) or 2.0 (0x858CA0): nobody joins.
    if (in.cityUnlocked == 1.0f || in.cityUnlocked == 2.0f) {
        limit = 0;
    }
    out.limit = limit;
    // 0x60C92A: a cheat lets up to seven join whatever the limit.
    const bool cheatRoom = in.recruitCheat && in.followers <= 6;
    out.outcome = !cheatRoom && limit <= in.followers ? JoinGroupOutcome::Refused : JoinGroupOutcome::Joined;
    return out;
}

JoinWeapon GiveWeaponWhenJoiningGang(bool unarmed, bool hasDelayedWeapon, bool noOneCanStopUs, bool rocketMayhem)
{
    if (!unarmed || hasDelayedWeapon) {
        return {};
    }
    if (noOneCanStopUs) {
        return {30, 200};
    }
    if (rocketMayhem) {
        return {35, 200};
    }
    return {22, 200};
}

std::int16_t DisbandSpeech(std::int32_t followers)
{
    if (followers <= 0) {
        return 0;
    }
    return followers < 2 ? group_speech::kOrderDisbandOne : group_speech::kOrderDisbandMany;
}

FollowOrderResult TellGroupToStartFollowingPlayer(const PlayerGroupControl& control, const FollowOrderInputs& in)
{
    FollowOrderResult out;
    if (control.alwaysFollow && !in.follow) {
        return out;
    }
    if (control.neverFollow && in.follow) {
        return out;
    }
    if (!in.evenWithoutMembers && in.followers == 0) {
        return out;
    }
    out.applied = true;
    // The GATHER event goes to the group when the command's response task says it will respond
    // (CEventEditableResponse::WillRespond with the group's decision maker, not ported: taken as yes).
    out.gather = in.follow;
    if (!in.say || in.followers <= 0) {
        return out;
    }
    const float distance = in.furthestMember;
    if (!in.follow) {
        out.speech = in.followers < 2 ? group_speech::kOrderWaitOne : group_speech::kOrderWaitMany;
    } else if (in.followers < 2) {
        out.speech = distance < 3.0f    ? group_speech::kOrderFollowVNearOne
                     : distance >= 10.0f ? group_speech::kOrderFollowFarOne
                                         : group_speech::kOrderFollowNearOne;
    } else {
        out.speech = distance < 3.0f    ? group_speech::kOrderFollowVNearMany
                     : distance >= 10.0f ? group_speech::kOrderFollowFarMany
                                         : group_speech::kOrderFollowNearMany;
    }
    return out;
}

float FindDistanceToFurthestMember(const Vector3& leader, std::span<const Vector3> followers)
{
    float furthest = 0.0f;
    for (const Vector3& p : followers) {
        const float dx = p.x - leader.x, dy = p.y - leader.y, dz = p.z - leader.z;
        const float d = std::sqrt(dy * dy + dx * dx + dz * dz);
        if (furthest <= d) {
            furthest = d;
        }
    }
    return furthest;
}

const GangFormation& GangFollowerFormation()
{
    // 0x694850 with the spacing 1.0 it stores at +0x80 first; 0.25 (0x858C84) and -2.0 (0x858B18).
    static const GangFormation formation = [] {
        GangFormation f;
        const float s = f.spacing;
        const float back = -(s + 0.25f);
        const float far = (s + 0.25f) * -2.0f;
        f.standing = {{{-1.0f, 1.0f}, {1.0f, 1.0f}, {0.0f, s}, {-s, 0.0f}, {s, 0.0f}, {-s, -s}, {0.0f, -s}, {s, -s}}};
        f.moving = {{{-s, 0.0f}, {s, 0.0f}, {0.0f, back}, {back, back}, {s + 0.25f, back}, {0.0f, far}, {-s, far},
                     {s, far}}};
        return f;
    }();
    return formation;
}

GangFollowerState MakeGangFollower(std::uint8_t slot, const GangLeaderView& leader, bool membersFollow)
{
    GangFollowerState state;
    state.slot = slot;
    const auto& row = GangFollowerFormation().standing[slot & 7];
    state.offset = {row[0], row[1], 0.0f};
    state.leaderSnapshot = leader.position;
    state.offsetFromSnapshot = true;
    state.leaderIsPlayer = leader.isPlayer;
    state.followLeader = membersFollow;
    return state;
}

Vector3 CalculateOffsetPosition(GangFollowerState& state, const GangLeaderView& leader)
{
    const bool moving = leader.moveState == 4 || leader.moveState == 6 || leader.moveState == 7;
    const float dx = leader.position.x - state.leaderSnapshot.x;
    const float dy = leader.position.y - state.leaderSnapshot.y;
    const float dz = leader.position.z - state.leaderSnapshot.z;
    const GangFormation& f = GangFollowerFormation();
    if (moving) {
        const auto& row = f.moving[state.slot & 7];
        state.offset = Multiply3x3(leader.matrix, Vector3{row[0], row[1], 0.0f});
        state.offsetFromSnapshot = false;
        return state.offset;
    }
    // 0x65ED8C: (dz*dz + dy*dy) + dx*dx <= 9.
    const float squared = dz * dz + dy * dy + dx * dx;
    if (squared <= 9.0f && state.offsetFromSnapshot) {
        return state.offset;
    }
    state.leaderSnapshot = leader.position;
    const auto& row = f.standing[state.slot & 7];
    state.offset = {row[0], row[1], 0.0f};
    state.offsetFromSnapshot = true;
    return state.offset;
}

GangFollowerTask GangFollowerFirstTask(const GangFollowerState& state, bool hasLeader, const GangLeaderView& leader,
                                       const GangFollowerPed& ped)
{
    if (!hasLeader) {
        return GangFollowerTask::None;
    }
    if (ped.inVehicle && ped.vehicle != -1) {
        // 0x666199: the leader's m_pVehicle, whether or not it sits in it.
        return leader.vehicle == ped.vehicle ? GangFollowerTask::CarDrive : GangFollowerTask::LeaveCar;
    }
    // 0x6661F6: following and not stuck more than 30 frames (0x86C938).
    if (state.followLeader && ped.staticCounter <= 30) {
        return GangFollowerTask::SeekLeader;
    }
    return GangFollowerTask::StandStill;
}

GangFollowerTask GangFollowerNextTask(const GangFollowerState& state, bool hasLeader, const GangLeaderView& leader,
                                      const GangFollowerPed& ped, GangFollowerTask finished, std::int32_t random30,
                                      std::int16_t& say)
{
    say = 0;
    if (!hasLeader) {
        return GangFollowerTask::None;
    }
    // The wander off (+0x3D & 2 after TASK_COMPLEX_SIGNAL_AT_PED) never happens to the player's
    // followers: ControlSubTask sets the bit only without +0x3D & 8.
    const bool stuck = ped.staticCounter > 30;
    if (stuck || (finished == GangFollowerTask::SeekLeader && leader.moveState < 4)) {
        if (leader.isPlayer) {
            say = group_speech::kFollowerArrived;
        }
        return GangFollowerTask::StandStill;
    }
    if (finished == GangFollowerTask::StandStill) {
        // 0x665F78 (TASK_SIMPLE_STAND_STILL or TASK_COMPLEX_HANDSIGNAL_ANIM).
        return random30 == 20 ? GangFollowerTask::TurnToFaceMember : GangFollowerTask::Pause;
    }
    if (finished == GangFollowerTask::CarDrive) {
        return GangFollowerFirstTask(state, hasLeader, leader, ped); // the vtable's CreateFirstSubTask
    }
    if (state.followLeader) {
        return GangFollowerTask::SeekLeader;
    }
    return GangFollowerTask::StandStill;
}

GangFollowerSeek GangFollowerSeekStep(GangFollowerState& state, const GangLeaderView& leader,
                                      const Vector3& pedPosition, const GangFollowerPed& ped)
{
    GangFollowerSeek out;
    const Vector3 offset = CalculateOffsetPosition(state, leader);
    // 0x662D2B: leader + offset, the ped's own z kept out of the direction (0 at +8 of the copy).
    out.point = {leader.position.x + offset.x, leader.position.y + offset.y, leader.position.z + offset.z};
    // 0x662DA1: stuck more than 8 frames with the leader within 8 m (squared 64): stand still.
    const float lx = leader.position.x - pedPosition.x, ly = leader.position.y - pedPosition.y;
    out.standStill = ped.staticCounter > 8 && lx * lx + ly * ly < 64.0f;
    if (out.standStill) {
        state.offset = {lx, ly, 0.0f}; // 0x662DCB: the offset becomes leader - ped
    }
    // 0x668250 with radius 5 and, for a sprinting seek, 10.
    const float px = out.point.x - pedPosition.x, py = out.point.y - pedPosition.y;
    const float squared = px * px + py * py;
    out.moveState = squared < 5.0f * 5.0f ? 4 : squared < 10.0f * 10.0f ? 6 : 7;
    return out;
}

std::array<LeaderCarOrder, 7> ComputeResponseLeaderEnteredCar(const LeaderCarInputs& in)
{
    std::array<LeaderCarOrder, 7> out{};
    // 0x5F8957: mission peds first, then the others, each in slot order.
    std::array<const LeaderCarMember*, 7> order{};
    int count = 0;
    for (const LeaderCarMember& m : in.followers) {
        if (m.ped != -1 && m.createdByMission) {
            order[count++] = &m;
        }
    }
    for (const LeaderCarMember& m : in.followers) {
        if (m.ped != -1 && !m.createdByMission) {
            order[count++] = &m;
        }
    }
    int members = 0;
    for (const LeaderCarMember& m : in.followers) {
        members += m.ped != -1 ? 1 : 0;
    }
    int entered = 0;
    std::int32_t previous = in.leader;
    for (int i = 0; i < count; ++i) {
        LeaderCarOrder& o = out[i];
        o.ped = order[i]->ped;
        if (entered >= static_cast<int>(in.maxPassengers)) {
            continue; // the empty task
        }
        // 0x5F8A4A: a lone follower takes the front seat unless the car is a bike, and unless
        // the front passenger is someone it must not drag out (a member, the leader, or
        // bDontDragMeOutCar).
        bool front = false;
        if (members == 1 && in.vehicleSubClass != 9 && in.vehicleType != 2) {
            front = true;
            const std::int32_t sitter = in.frontPassenger;
            if (sitter != -1 && sitter != o.ped) {
                bool member = false;
                for (const LeaderCarMember& m : in.followers) {
                    member = member || m.ped == sitter;
                }
                if (member || sitter == in.leader || in.frontPassengerDontDrag) {
                    front = false;
                }
            }
        }
        o.enter = true;
        o.waitFor = previous;
        o.forceFrontSeat = front;
        previous = o.ped;
        ++entered;
    }
    return out;
}

bool LeaderEnteredCarAffectsGroup(bool membersEnterLeadersVehicle, std::span<const GangFollowerPed> members,
                                  std::int32_t vehicle, std::span<const bool> leaving)
{
    if (vehicle == -1 || !membersEnterLeadersVehicle) {
        return false;
    }
    for (std::size_t i = 0; i < members.size(); ++i) {
        const GangFollowerPed& m = members[i];
        if (!m.inVehicle || m.vehicle != vehicle) {
            return true;
        }
        if (i < leaving.size() && leaving[i]) {
            return true;
        }
    }
    return false;
}

std::int32_t FindPedToAttack(const Vector3& playerCoors, float cameraFrontX, float cameraFrontY,
                             std::span<const AttackCandidate> pool)
{
    // 0x60C61D: the line in 2D from the player 100 m along the camera's front.
    const Vector3 origin{playerCoors.x, playerCoors.y, 0.0f};
    const float frontX = cameraFrontX * 100.0f;
    const float frontY = cameraFrontY * 100.0f;
    const Vector3 end{frontX + origin.x, origin.y + frontY, 0.0f};
    std::int32_t found = -1;
    float closest = 99999.9f; // 0x47C34FF3
    for (std::size_t slot = pool.size(); slot-- > 0;) {
        const AttackCandidate& c = pool[slot];
        if (c.ped == -1 || c.isPlayer || !c.alive || c.member || c.pedType == kPedTypeGang2) {
            continue;
        }
        const Vector3 point{c.position.x, c.position.y, 0.0f};
        float distance = DistToLine(origin, end, point);
        const float dx = point.x - origin.x;
        const float dy = point.y - origin.y;
        const float away = std::sqrt(dy * dy + dx * dx);
        if (away > 20.0f) { // 0x60C743: unordered skips it too
            distance = distance + (away - 20.0f) * 0.2f;
        }
        if (c.pedType >= 7 && c.pedType <= 16) {
            distance = distance * 0.5f - 2.0f;
            if (!(distance > 0.0f)) {
                distance = 0.0f;
            }
        }
        if (distance < closest) {
            closest = distance;
            found = c.ped;
        }
    }
    return found;
}

std::int32_t PlayerWantsToAttack(const WantsToAttackInputs& in, std::int32_t foundPed)
{
    if (in.followers < 1 || !in.membersFollow) {
        return -1;
    }
    if (in.target != -1) {
        if (in.targetIsPed) {
            return in.target;
        }
        if (in.targetIsTagOrTargettableObject) {
            return -1;
        }
    }
    return foundPed;
}

std::int16_t AttackOrderSpeech(std::int32_t targetPedType)
{
    if (targetPedType == kPedTypeGang2) {
        return 0;
    }
    return targetPedType < 7 || targetPedType > 16 ? group_speech::kOrderAttackSingle : group_speech::kOrderAttackMany;
}

} // namespace sa
