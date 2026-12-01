// The player's gang (PlayerGroup.h): behaviour and edge cases, and with a fixture of
// tools/prepare_player_group_oracle.py the executable's CalculateOffsetPosition (0x65ED40),
// FindPedToAttack (0x60C5F0), ProcessGroupBehaviour (0x60D350) and MakeThisPedJoinOurGroup's
// decision (0x60C840), bit for bit. Headless.
#include "PlayerGroup.h"
#include "PedGroups.h"
#include "Population.h"
#include "Stats.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;

namespace {

int failures{};

void Check(bool ok, const std::string& what)
{
    if (!ok) {
        if (++failures < 30) {
            std::cerr << "FAIL: " << what << '\n';
        }
    }
}

float F(std::uint32_t bits)
{
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

std::uint32_t B(float f)
{
    std::uint32_t bits;
    std::memcpy(&bits, &f, 4);
    return bits;
}

GangLeaderView Leader(const Vector3& p, std::int32_t moveState)
{
    GangLeaderView l;
    l.position = p;
    l.matrix.position = p;
    l.moveState = moveState;
    l.isPlayer = true;
    return l;
}

void Behaviour()
{
    // The forward key: a tap without a target orders "follow"; with a Grove target it recruits.
    PlayerGroupControl c;
    GroupBehaviourInputs in;
    in.forwardDown = true;
    in.timeStep = 1.0f; // 20 ms a step
    ProcessGroupBehaviour(c, in);
    Check(c.forwardTimer == 20, "forward counter adds ftol(1.0 * 0.02 * 1000)");
    in.forwardDown = false;
    GroupBehaviourActions a = ProcessGroupBehaviour(c, in);
    Check(a.forwardOrder == 1 && c.forwardTimer == 0, "tap without a target: follow");
    in.forwardDown = true;
    ProcessGroupBehaviour(c, in);
    in.forwardDown = false;
    in.target = 7;
    in.targetIsPed = true;
    in.targetPedType = kPedTypeGang2;
    a = ProcessGroupBehaviour(c, in);
    Check(a.forwardRecruit == 7 && a.forwardOrder == -1, "tap at a Grove ped: recruit");
    // A Ballas target recruits only with a cheat.
    in.forwardDown = true;
    ProcessGroupBehaviour(c, in);
    in.forwardDown = false;
    in.targetPedType = 9;
    a = ProcessGroupBehaviour(c, in);
    Check(a.forwardOrder == 1 && a.forwardRecruit == -1, "Ballas target without a cheat: follow");
    in.forwardDown = true;
    ProcessGroupBehaviour(c, in);
    in.forwardDown = false;
    in.recruitCheat = true;
    a = ProcessGroupBehaviour(c, in);
    Check(a.forwardRecruit == 7, "Ballas target with WannaBeInMyGang: recruit");
    // Holding forward: the disband needs exactly 1200 ms.
    PlayerGroupControl h;
    GroupBehaviourInputs hold;
    hold.forwardDown = true;
    hold.timeStep = 1.5f; // 30 ms: 40 steps meet 1200
    int disbands = 0;
    for (int i = 0; i < 60; ++i) {
        disbands += ProcessGroupBehaviour(h, hold).disbandOnForward ? 1 : 0;
    }
    Check(disbands == 1, "forward held at 30 ms steps disbands once, on 1200");
    PlayerGroupControl q;
    hold.timeStep = 1.6667f; // 33 ms: 1188 then 1221, never 1200
    disbands = 0;
    for (int i = 0; i < 60; ++i) {
        disbands += ProcessGroupBehaviour(q, hold).disbandOnForward ? 1 : 0;
    }
    Check(disbands == 0, "forward held at 33 ms steps never disbands (the quirk)");
    // Releasing after a long hold does nothing.
    hold.forwardDown = false;
    a = ProcessGroupBehaviour(q, hold);
    Check(a.forwardOrder == -1 && q.forwardTimer == 0, "release after 1200 ms: nothing");
    // The wait key disbands from 1200 on, every step it stays down.
    PlayerGroupControl w;
    GroupBehaviourInputs back;
    back.backDown = true;
    back.timeStep = 1.6667f;
    disbands = 0;
    for (int i = 0; i < 40; ++i) {
        disbands += ProcessGroupBehaviour(w, back).disbandOnBack ? 1 : 0;
    }
    Check(disbands == 4, "wait held: disband from 1200 ms on each step (37..40)");
    back.backDown = false;
    PlayerGroupControl w2;
    back.backDown = true;
    ProcessGroupBehaviour(w2, back);
    back.backDown = false;
    a = ProcessGroupBehaviour(w2, back);
    Check(a.backOrder == 0, "wait tap: stay");
    // In a vehicle nothing counts and the counters stay.
    PlayerGroupControl v;
    v.forwardTimer = 100;
    GroupBehaviourInputs car;
    car.inVehicle = true;
    car.forwardDown = true;
    a = ProcessGroupBehaviour(v, car);
    Check(v.forwardTimer == 100 && a.forwardOrder == -1, "in a vehicle: no counting");
    // Disabled: no wait key, no recruiting through forward, no acquaintance update.
    PlayerGroupControl d;
    d.groupStuffDisabled = true;
    GroupBehaviourInputs dis;
    dis.frameCounter = 6;
    dis.forwardDown = true;
    ProcessGroupBehaviour(d, dis);
    dis.forwardDown = false;
    dis.target = 3;
    dis.targetIsPed = true;
    dis.targetPedType = kPedTypeGang2;
    a = ProcessGroupBehaviour(d, dis);
    Check(a.forwardRecruit == -1 && a.forwardOrder == -1 && a.groveHateCops == -1, "disabled group");
    // The Grove peds and the cops every 32nd frame.
    PlayerGroupControl r;
    GroupBehaviourInputs riot;
    riot.frameCounter = 32 + 6;
    riot.wantedLevel = 2;
    Check(ProcessGroupBehaviour(r, riot).groveHateCops == 1, "wanted: Grove hate cops");
    riot.wantedLevel = 0;
    Check(ProcessGroupBehaviour(r, riot).groveHateCops == 0, "not wanted: cleared");
    riot.frameCounter = 7;
    Check(ProcessGroupBehaviour(r, riot).groveHateCops == -1, "other frames: nothing");

    // Joining.
    JoinGroupInputs j;
    j.pedType = kPedTypeGang2;
    j.maxFromRespect = 2;
    j.scriptLimit = 99;
    j.followers = 1;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Joined, "room: joins");
    j.followers = 2;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Refused, "full: refused");
    j.recruitCheat = true;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Joined, "cheat: over the limit");
    j.followers = 7;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Refused, "cheat: not past seven");
    j = {};
    j.pedType = kPedTypeGang2;
    j.maxFromRespect = 7;
    j.scriptLimit = 3;
    j.followers = 3;
    Check(MakeThisPedJoinOurGroup(j).limit == 3 && MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Refused,
          "the script limit is the lower one");
    j.cityUnlocked = 1.0f;
    j.followers = 0;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Refused, "out of Los Santos nobody joins");
    j.cityUnlocked = 3.0f;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Joined, "stat 0xB5 = 3 allows");
    j.druggedUp = true;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::Drugged, "drugged first");
    j.druggedUp = false;
    j.pedType = 9;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::None, "Ballas without a cheat");
    j.pedType = kPedTypeGang2;
    j.alreadyMember = true;
    Check(MakeThisPedJoinOurGroup(j).outcome == JoinGroupOutcome::None, "a member already");
    Stats stats;
    stats.floats[sa::stat::Respect] = 160.0f;
    Check(stats.FindMaxNumberOfGroupMembers() == 4, "respect 160: four");

    const JoinWeapon w30 = GiveWeaponWhenJoiningGang(true, false, true, true);
    Check(w30.type == 30 && w30.ammo == 200, "NoOneCanStopUs: AK-47 first");
    Check(GiveWeaponWhenJoiningGang(true, false, false, true).type == 35, "RocketMayhem: rocket launcher");
    Check(GiveWeaponWhenJoiningGang(true, false, false, false).type == 22, "else a pistol");
    Check(GiveWeaponWhenJoiningGang(false, false, true, false).type == 0, "armed: nothing");
    Check(GiveWeaponWhenJoiningGang(true, true, true, false).type == 0, "a delayed weapon: nothing");

    Check(DisbandSpeech(0) == 0 && DisbandSpeech(1) == group_speech::kOrderDisbandOne &&
          DisbandSpeech(3) == group_speech::kOrderDisbandMany, "disband lines");

    PlayerGroupControl fc;
    FollowOrderInputs fo;
    fo.follow = true;
    fo.say = true;
    fo.followers = 1;
    fo.furthestMember = 2.99f;
    Check(TellGroupToStartFollowingPlayer(fc, fo).speech == group_speech::kOrderFollowVNearOne, "very near one");
    fo.furthestMember = 10.0f;
    Check(TellGroupToStartFollowingPlayer(fc, fo).speech == group_speech::kOrderFollowFarOne, "10 m: far");
    fo.followers = 3;
    fo.furthestMember = 5.0f;
    Check(TellGroupToStartFollowingPlayer(fc, fo).speech == group_speech::kOrderFollowNearMany, "near many");
    fo.follow = false;
    Check(TellGroupToStartFollowingPlayer(fc, fo).speech == group_speech::kOrderWaitMany, "wait many");
    fc.alwaysFollow = true;
    Check(!TellGroupToStartFollowingPlayer(fc, fo).applied, "always follow ignores wait");
    fc = {};
    fo.followers = 0;
    Check(!TellGroupToStartFollowingPlayer(fc, fo).applied, "no members: nothing");
    fo.evenWithoutMembers = true;
    const FollowOrderResult empty = TellGroupToStartFollowingPlayer(fc, fo);
    Check(empty.applied && empty.speech == 0, "arg2: applied, silent");

    const Vector3 members[] = {{3, 4, 0}, {0, 0, 12}};
    Check(FindDistanceToFurthestMember({}, members) == 12.0f, "furthest member");

    // The formation and the follower.
    const GangFormation& f = GangFollowerFormation();
    Check(f.standing[0][0] == -1.0f && f.standing[0][1] == 1.0f && f.moving[7][1] == -2.5f, "formation table");
    GangLeaderView standing = Leader({10, 10, 0}, 1);
    GangFollowerState s = MakeGangFollower(2, standing, true);
    Check(s.offset.y == 1.0f && s.followLeader && s.leaderIsPlayer, "follower made with the standing row");
    standing.position = {12, 10, 0};
    Vector3 off = CalculateOffsetPosition(s, standing);
    Check(off.y == 1.0f && s.leaderSnapshot.x == 10.0f, "within 3 m the snapshot stays");
    standing.position = {13.5f, 10, 0};
    CalculateOffsetPosition(s, standing);
    Check(s.leaderSnapshot.x == 13.5f, "past 3 m a new snapshot");
    GangLeaderView walking = Leader({0, 0, 0}, 4);
    walking.matrix.right = {0, 1, 0};
    walking.matrix.forward = {-1, 0, 0}; // facing -x
    GangFollowerState s5 = MakeGangFollower(5, walking, true);
    off = CalculateOffsetPosition(s5, walking);
    Check(off.x == 2.5f && off.y == 0.0f && !s5.offsetFromSnapshot, "moving: behind in the leader's axes");

    GangFollowerPed ped;
    Check(GangFollowerFirstTask(s, true, standing, ped) == GangFollowerTask::SeekLeader, "first: seek");
    ped.staticCounter = 31;
    Check(GangFollowerFirstTask(s, true, standing, ped) == GangFollowerTask::StandStill, "stuck: stand");
    ped = {};
    ped.inVehicle = true;
    ped.vehicle = 4;
    standing.vehicle = 4;
    Check(GangFollowerFirstTask(s, true, standing, ped) == GangFollowerTask::CarDrive, "in the leader's car");
    standing.vehicle = -1;
    Check(GangFollowerFirstTask(s, true, standing, ped) == GangFollowerTask::LeaveCar, "in another car");
    Check(GangFollowerFirstTask(s, false, standing, ped) == GangFollowerTask::None, "no leader");
    ped = {};
    std::int16_t say = 0;
    standing.moveState = 1;
    Check(GangFollowerNextTask(s, true, standing, ped, GangFollowerTask::SeekLeader, 0, say) ==
              GangFollowerTask::StandStill && say == group_speech::kFollowerArrived, "arrived by a standing leader");
    Check(GangFollowerNextTask(s, true, standing, ped, GangFollowerTask::StandStill, 20, say) ==
              GangFollowerTask::TurnToFaceMember, "20 of 0..30: turn");
    Check(GangFollowerNextTask(s, true, standing, ped, GangFollowerTask::StandStill, 3, say) ==
              GangFollowerTask::Pause, "else pause");
    Check(GangFollowerNextTask(s, true, standing, ped, GangFollowerTask::Pause, 3, say) ==
              GangFollowerTask::SeekLeader, "after the pause: seek");
    GangFollowerState wait = s;
    wait.followLeader = false;
    Check(GangFollowerNextTask(wait, true, standing, ped, GangFollowerTask::Pause, 3, say) ==
              GangFollowerTask::StandStill, "waiting: stand");
    GangFollowerSeek seek = GangFollowerSeekStep(s, Leader({0, 0, 0}, 6), {20, 0, 0}, ped);
    Check(seek.moveState == 7 && !seek.standStill, "20 m: sprint");
    seek = GangFollowerSeekStep(s, Leader({0, 0, 0}, 6), {6, 0, 0}, ped);
    Check(seek.moveState == 6, "6 m: run");
    ped.staticCounter = 9;
    seek = GangFollowerSeekStep(s, Leader({0, 0, 0}, 6), {3, 0, 0}, ped);
    Check(seek.standStill && s.offset.x == -3.0f, "stuck near the leader: stand, offset = leader - ped");

    // The leader drives off.
    LeaderCarInputs car2;
    car2.leader = 100;
    car2.maxPassengers = 2;
    car2.followers[0] = {11, false};
    car2.followers[3] = {12, true};
    car2.followers[5] = {13, false};
    const auto orders = ComputeResponseLeaderEnteredCar(car2);
    Check(orders[0].ped == 12 && orders[0].enter && orders[0].waitFor == 100, "the mission ped first");
    Check(orders[1].ped == 11 && orders[1].enter && orders[1].waitFor == 12, "then slot order, chained");
    Check(orders[2].ped == 13 && !orders[2].enter, "no seat left: the empty task");
    Check(!orders[0].forceFrontSeat, "three members: no front seat forced");
    LeaderCarInputs lone;
    lone.leader = 100;
    lone.maxPassengers = 3;
    lone.followers[2] = {21, false};
    Check(ComputeResponseLeaderEnteredCar(lone)[0].forceFrontSeat, "a lone follower takes the front seat");
    lone.vehicleSubClass = 9;
    Check(!ComputeResponseLeaderEnteredCar(lone)[0].forceFrontSeat, "not on a bike");
    lone.vehicleSubClass = 0;
    lone.frontPassenger = 55;
    lone.frontPassengerDontDrag = true;
    Check(!ComputeResponseLeaderEnteredCar(lone)[0].forceFrontSeat, "not over a passenger it must not drag");
    const GangFollowerPed seated[] = {{true, 4, 0}};
    const bool leaving[] = {false};
    Check(!LeaderEnteredCarAffectsGroup(true, seated, 4, leaving), "all in the car: no event");
    const bool leaving2[] = {true};
    Check(LeaderEnteredCarAffectsGroup(true, seated, 4, leaving2), "one leaving: the event");
    Check(!LeaderEnteredCarAffectsGroup(false, seated, 5, leaving), "not following: no event");

    // The attack.
    const AttackCandidate pool[] = {{1, {0, 10, 0}, 4}, {2, {0, 30, 0}, 9}, {3, {0, 5, 0}, kPedTypeGang2}};
    Check(FindPedToAttack({0, 0, 0}, 0.0f, 1.0f, pool) == 2, "a gang ped on the line wins (half less 2)");
    const AttackCandidate one[] = {{1, {3, 10, 0}, 4}, {2, {3, 10, 0}, 4}};
    Check(FindPedToAttack({0, 0, 0}, 0.0f, 1.0f, one) == 2, "ties: the last slot (walked down)");
    WantsToAttackInputs wa;
    wa.followers = 2;
    wa.membersFollow = true;
    Check(PlayerWantsToAttack(wa, 9) == 9, "no target: the found ped");
    wa.target = 4;
    wa.targetIsPed = true;
    Check(PlayerWantsToAttack(wa, 9) == 4, "a target ped");
    wa.targetIsPed = false;
    wa.targetIsTagOrTargettableObject = true;
    Check(PlayerWantsToAttack(wa, 9) == -1, "a tag: no attack");
    wa = {};
    Check(PlayerWantsToAttack(wa, 9) == -1, "no followers");
    Check(AttackOrderSpeech(kPedTypeGang2) == 0 && AttackOrderSpeech(10) == group_speech::kOrderAttackMany &&
          AttackOrderSpeech(4) == group_speech::kOrderAttackSingle, "attack lines");

    // CPed::CanBeDeleted: a follower of the player's group stays in the population.
    Population population;
    PopulationPed follower;
    follower.position = {5000, 0, 0};
    follower.playerGroupFollower = true;
    PopulationInputs pin;
    Check(population.ManagePed(follower, pin), "a follower is never removed");
    follower.playerGroupFollower = false;
    Check(!population.ManagePed(follower, pin), "a far ped is removed");
}

std::vector<std::string> Split(const std::string& line)
{
    std::istringstream s(line);
    std::vector<std::string> out;
    std::string w;
    while (s >> w) {
        out.push_back(w);
    }
    return out;
}

void Fixture(const char* path)
{
    std::ifstream in(path);
    if (!in) {
        Check(false, std::string("fixture ") + path);
        return;
    }
    std::string line;
    int offsets = 0, attacks = 0, steps = 0, joins = 0;
    PlayerGroupControl control;
    while (std::getline(in, line)) {
        const auto w = Split(line);
        if (w.empty()) {
            continue;
        }
        auto U = [&](std::size_t i) { return static_cast<std::uint32_t>(std::stoul(w[i])); };
        auto I = [&](std::size_t i) { return static_cast<std::int32_t>(std::stol(w[i])); };
        if (w[0] == "table") {
            const GangFormation& f = GangFollowerFormation();
            for (int i = 0; i < 8; ++i) {
                Check(B(f.standing[i][0]) == U(1 + 2 * i) && B(f.standing[i][1]) == U(2 + 2 * i), "standing row");
                Check(B(f.moving[i][0]) == U(17 + 2 * i) && B(f.moving[i][1]) == U(18 + 2 * i), "moving row");
            }
            Check(B(f.spacing) == U(33), "spacing");
        } else if (w[0] == "offset") {
            ++offsets;
            GangFollowerState s;
            s.slot = static_cast<std::uint8_t>(U(1));
            const std::uint32_t flags = U(3);
            s.followLeader = (flags & 4) != 0;
            s.leaderIsPlayer = (flags & 8) != 0;
            s.offsetFromSnapshot = (flags & 0x10) != 0;
            s.leaderSnapshot = {F(U(4)), F(U(5)), F(U(6))};
            GangLeaderView l;
            l.position = {F(U(7)), F(U(8)), F(U(9))};
            s.offset = {F(U(10)), F(U(11)), F(U(12))};
            l.matrix.right = {F(U(13)), F(U(14)), F(U(15))};
            l.matrix.forward = {F(U(16)), F(U(17)), F(U(18))};
            l.matrix.up = {F(U(19)), F(U(20)), F(U(21))};
            l.matrix.position = l.position;
            l.moveState = I(2);
            const Vector3 r = CalculateOffsetPosition(s, l);
            const std::uint32_t portFlags = (flags & ~0x10u) | (s.offsetFromSnapshot ? 0x10u : 0u);
            const bool ok = B(r.x) == U(22) && B(r.y) == U(23) && B(r.z) == U(24) && B(s.leaderSnapshot.x) == U(25) &&
                            B(s.leaderSnapshot.y) == U(26) && B(s.leaderSnapshot.z) == U(27) &&
                            B(s.offset.x) == U(28) && B(s.offset.y) == U(29) && B(s.offset.z) == U(30) &&
                            portFlags == U(31);
            Check(ok, "offset case " + std::to_string(offsets));
        } else if (w[0] == "attack") {
            ++attacks;
            const int count = I(1);
            const Vector3 coors{F(U(2)), F(U(3)), F(U(4))};
            const float fx = F(U(5)), fy = F(U(6));
            std::vector<AttackCandidate> pool;
            std::size_t k = 7;
            for (int i = 0; i < count; ++i, k += 8) {
                AttackCandidate c;
                c.ped = U(k) ? -1 : i;
                c.pedType = I(k + 1);
                c.position = {F(U(k + 2)), F(U(k + 3)), F(U(k + 4))};
                c.isPlayer = U(k + 5) != 0;
                c.alive = U(k + 6) != 0;
                c.member = U(k + 7) != 0;
                pool.push_back(c);
            }
            const std::int32_t found = FindPedToAttack(coors, fx, fy, pool);
            Check(found == I(k), "attack case " + std::to_string(attacks) + ": port " + std::to_string(found) +
                                     ", exe " + w[k]);
        } else if (w[0] == "sequence") {
            control = {};
            control.groupStuffDisabled = (U(2) & 0x100) != 0;
        } else if (w[0] == "step") {
            ++steps;
            GroupBehaviourInputs g;
            g.inVehicle = U(1) != 0;
            g.forwardDown = U(2) != 0;
            g.backDown = U(3) != 0;
            g.timeStep = F(U(4));
            const bool mouse = U(5) != 0;
            const std::uint32_t kind = U(6);
            const bool targeted = kind == 1 || kind == 3, mouseTarget = kind == 2 || kind == 3;
            g.target = targeted || (mouse && mouseTarget) ? 1 : -1;
            g.targetPedType = I(7);
            g.targetIsPed = U(8) == 3;
            g.recruitCheat = U(9) || U(10) || U(11);
            g.frameCounter = 1;
            const GroupBehaviourActions a = ProcessGroupBehaviour(control, g);
            std::string calls;
            auto add = [&](const char* c) {
                if (!calls.empty()) {
                    calls += ',';
                }
                calls += c;
            };
            if (a.disbandOnForward) add("d");
            if (a.forwardOrder == 1) add("t110");
            if (a.forwardRecruit != -1) add("j");
            if (a.disbandOnBack) add("d");
            if (a.backOrder == 0) add("t010");
            if (a.backRecruit != -1) add("j");
            if (calls.empty()) calls = "-";
            Check(control.forwardTimer == U(12) && control.backTimer == U(13) && calls == w[14],
                  "step " + std::to_string(steps) + ": port " + std::to_string(control.forwardTimer) + " " +
                      std::to_string(control.backTimer) + " " + calls + ", exe " + w[12] + " " + w[13] + " " + w[14]);
        } else if (w[0] == "join") {
            ++joins;
            JoinGroupInputs j;
            j.druggedUp = U(1) != 0;
            j.killingOnFoot = U(2) != 0;
            j.pedType = I(3);
            j.recruitCheat = U(4) || U(5) || U(6);
            j.alreadyMember = U(7) != 0;
            Stats stats;
            stats.floats[sa::stat::Respect] = F(U(8));
            j.maxFromRespect = stats.FindMaxNumberOfGroupMembers();
            j.scriptLimit = static_cast<std::uint8_t>(U(9));
            j.cityUnlocked = static_cast<float>(I(10));
            j.followers = I(11);
            const JoinGroupResult r = MakeThisPedJoinOurGroup(j);
            const char* outcome = r.outcome == JoinGroupOutcome::Joined    ? "joined"
                                  : r.outcome == JoinGroupOutcome::Refused ? "refused"
                                                                           : "none";
            const char* says = r.outcome == JoinGroupOutcome::Drugged   ? "p52"
                               : r.outcome == JoinGroupOutcome::Refused ? "p7f,q7d"
                               : r.outcome == JoinGroupOutcome::Joined  ? "p7f"
                                                                        : "-";
            Check(w[12] == outcome && w[13] == says, "join case " + std::to_string(joins) + ": port " + outcome +
                                                         " " + says + ", exe " + w[12] + " " + w[13]);
        }
    }
    std::cout << "player group fixture: " << offsets << " offsets, " << attacks << " attacks, " << steps
              << " steps, " << joins << " joins\n";
    Check(offsets > 0 && attacks > 0 && steps > 0 && joins > 0, "fixture sections");
}

} // namespace

int main(int argc, char** argv)
{
    // --oracle-only (tools/player_group_mutations.json): the fixture alone, to count what it catches.
    if (!(argc > 2 && std::string(argv[2]) == "--oracle-only")) {
        Behaviour();
    }
    if (argc > 1) {
        Fixture(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "player group: ok\n";
    return 0;
}
