// The gun task (UseGun: CTaskSimpleUseGun, CPedIK::PointGunInDirection) from the gta_sa.exe 1.0 US
// disassembly. Without arguments: a rifle aimed and fired on made-up clips. With a fixture from
// tools/prepare_use_gun_oracle.py: every "ik" case and every call of every scene is replayed and
// the task, the ped's fields, the clump's associations and the calls into other systems are
// compared with the executable's, bit for bit.
#include "IkChain.h"
#include "UseGun.h"
#include "ExeTablesForTests.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

float F(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::string Hex(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

std::string Dword(std::uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", value);
    return text;
}

std::string HexVector(const sa::Vector3& v) { return Hex(v.x) + "," + Hex(v.y) + "," + Hex(v.z); }

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string word; in >> word;) {
        out.push_back(word);
    }
    return out;
}

sa::Vector3 V(const std::vector<std::string>& w, std::size_t at) { return {F(w[at]), F(w[at + 1]), F(w[at + 2])}; }

// A clip without motion: one root sequence of two identity keys, as the oracle builds them.
sa::AnimBlendHierarchy Clip(const std::string& name, float total) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    h.totalTime = total;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.nameKey = sa::UppercaseKey(root.name);
    root.boneId = 0;
    root.frames.resize(2);
    root.frames[1].deltaTime = total;
    h.sequences.push_back(root);
    return h;
}

void InitClump(sa::AnimBlendClump& clump) {
    std::vector<sa::AnimBlendFrame> frames;
    for (const sa::PedBone& bone : sa::PedBones()) {
        sa::AnimBlendFrame frame;
        frame.boneId = bone.boneId;
        frames.push_back(frame);
    }
    clump.InitFrames(std::move(frames));
}

struct Env {
    bool looking{}, arm[2]{}, facing{true}, duckTask{}, duckInUse{}, duckStop{};
    std::uint32_t fireState{1};
    sa::Vector3 hand{}, targetBone{};
};

// The other systems, answering from the scene and writing the oracle's call records.
class Host final : public sa::UseGunHost {
public:
    Env env;
    sa::UseGunPed* ped{};
    const sa::UseGunTask* task{};
    std::vector<std::string> calls;

    static const char* Who(sa::UseGunIkEntity entity) {
        return entity == sa::UseGunIkEntity::None ? "none" : entity == sa::UseGunIkEntity::Self ? "self" : "target";
    }
    static std::string Position(const sa::Vector3* position) { return position ? HexVector(*position) : "-"; }

    bool IkIsLooking() override { return env.looking; }
    bool IkIsArmPointing(std::int32_t arm) override { return env.arm[arm]; }
    bool IkIsFacingTarget(std::int32_t arm) override {
        calls.push_back("facing:" + std::to_string(arm));
        return env.facing;
    }
    void IkLookAt(sa::UseGunIkEntity entity, std::int32_t bone, const sa::Vector3* position) override {
        calls.push_back(std::string("lookat:") + Who(entity) + ":" + std::to_string(bone) + ":" + Position(position));
    }
    void IkPointArm(std::int32_t arm, sa::UseGunIkEntity entity, std::int32_t bone, const sa::Vector3* position,
                    float speed, std::int32_t blendMs) override {
        calls.push_back("pointarm:" + std::to_string(arm) + ":" + Who(entity) + ":" + std::to_string(bone) + ":" +
                        Position(position) + ":" + Hex(speed) + ":" + std::to_string(blendMs));
    }
    void IkAbortPointArm(std::int32_t arm, std::int32_t blendMs) override {
        calls.push_back("abortarm:" + std::to_string(arm) + ":" + std::to_string(blendMs));
    }
    void IkAbortLookAt(std::int32_t blendMs) override { calls.push_back("abortlook:" + std::to_string(blendMs)); }
    void RotateTorsoForArm(const sa::Vector3& target) override { calls.push_back("torsoarm:" + HexVector(target)); }
    void PointGunAtPosition(const sa::Vector3& target, float blend) override {
        calls.push_back("pointat:" + HexVector(target) + ":" + Hex(blend));
    }
    void PointGunInDirection(float heading, float pitch, bool flag, float blend) override {
        calls.push_back("pointdir:" + Hex(heading) + ":" + Hex(pitch) + ":" + std::to_string(flag ? 1 : 0) + ":" + Hex(blend));
    }
    void Say(std::int32_t context) override { calls.push_back("say:" + std::to_string(context)); }
    sa::Vector3 TargetBonePosition(std::int32_t bone) override {
        calls.push_back("bone:target:" + std::to_string(bone));
        return env.targetBone;
    }
    sa::Vector3 TargetTransformedBonePosition(const sa::Vector3& offset, std::int32_t bone) override {
        calls.push_back("tbone:target:" + std::to_string(bone));
        return {offset.x + env.targetBone.x, offset.y + env.targetBone.y, offset.z + env.targetBone.z};
    }
    sa::Vector3 BonePosition(std::int32_t bone) override {
        calls.push_back("bone:self:" + std::to_string(bone));
        return env.hand;
    }
    sa::Vector3 TransformedBonePosition(const sa::Vector3& offset, std::int32_t bone) override {
        calls.push_back("tbone:self:" + std::to_string(bone));
        return {offset.x + env.hand.x, offset.y + env.hand.y, offset.z + env.hand.z};
    }
    void FireWeapon(const sa::Vector3& origin, const sa::Vector3& barrel, const sa::Vector3* position) override {
        calls.push_back("fire:" + HexVector(origin) + ":" + HexVector(barrel) + ":" +
                        (task && task->hasTarget ? "target" : "none") + ":" + Position(position));
        ped->weapons.Active().state = static_cast<sa::WeaponState>(env.fireState);
        ++shots;
    }
    void GunFlash(std::int32_t milliseconds, bool leftHand) override {
        calls.push_back("flash:" + std::to_string(milliseconds) + ":" + std::to_string(leftHand ? 1 : 0));
    }
    bool HasDuckTask() override { return env.duckTask; }
    bool DuckInUseByOtherTasks() override { return env.duckInUse; }
    bool DuckStopFireGun() override { return env.duckStop; }
    void DuckForceStopMove() override { calls.push_back("duckstop"); }
    void PistolWhipHit(bool ducking) override { calls.push_back(std::string("whip:") + (ducking ? "1" : "0")); }

    int shots{};
};

std::string Joined(const std::vector<std::string>& calls) {
    std::string out;
    for (const std::string& call : calls) {
        out += (out.empty() ? "" : "|") + call;
    }
    return out.empty() ? "-" : out;
}

// --- without a fixture ------------------------------------------------------------------------

void Behaviour() {
    float yaw = 0.0f, pitch = 0.0f;
    Check(sa::MoveLimb(yaw, pitch, 0.01f, 0.0f, sa::TorsoLimbInfo()) == 2 && yaw == 0.01f, "MoveLimb reaches a near yaw");
    Check(sa::MoveLimb(yaw, pitch, 3.0f, 0.0f, sa::TorsoLimbInfo()) == 1, "MoveLimb steps towards a far yaw");
    Check(sa::MoveLimbBlended(yaw, pitch, 3.0f, 0.0f, sa::TorsoLimbInfo(), 1.0f) == 0 &&
              yaw == sa::TorsoLimbInfo().maxYaw, "MoveLimb clamps the yaw");
    sa::Quaternion q{};
    sa::RtQuatRotatePostConcat(q, {1.0f, 0.0f, 0.0f}, 0.0f);
    Check(q.x == 0.0f && q.w == 1.0f, "a zero rotation keeps the quaternion");

    // The stock definitions' clips of the ped and rifle blocks, one second each.
    sa::AnimManager anims;
    for (const char* blockName : {"ped", "rifle"}) {
        std::vector<sa::AnimBlendHierarchy> clips;
        std::vector<std::uint32_t> keys;
        for (const sa::AnimAssocDefinition& definition : anims.Definitions()) {
            if (sa::UppercaseKey(definition.blockName) != sa::UppercaseKey(blockName)) {
                continue;
            }
            for (const std::string& name : definition.animNames) {
                const std::uint32_t key = sa::UppercaseKey(name);
                bool known = name.empty();
                for (const std::uint32_t k : keys) {
                    known = known || k == key;
                }
                if (!known) {
                    keys.push_back(key);
                    clips.push_back(Clip(name, 1.0f));
                }
            }
        }
        anims.LoadAnimBlock(blockName, std::move(clips));
    }
    anims.CreateAnimAssocGroups();
    sa::WeaponInfoTable table;
    sa::WeaponInfo& m4 = *table.Get(sa::weapon::M4);
    m4.fire = sa::WeaponFire::InstantHit;
    m4.flags = sa::weapon_flag::CanAim | sa::weapon_flag::MoveAim | sa::weapon_flag::CrouchFire | sa::weapon_flag::Reload;
    m4.animGroup = 25;
    m4.animLoopStart = 0.2f;
    m4.animLoopEnd = 0.4f;
    m4.animLoopFire = 0.25f;
    sa::PedPhysicsState physics;
    physics.pedFlags[2] = sa::gun_ped_flag::CalledPreRender;
    sa::PedWeapons weapons;
    weapons.hasPlayerData = true;
    weapons.slots[5].type = sa::weapon::M4;
    weapons.activeSlot = weapons.chosenWeapon = 5;
    sa::PedIk ik;
    sa::AnimBlendClump clump;
    InitClump(clump);
    sa::UseGunPed ped{physics, weapons, ik, clump};
    ped.animGroup = 54;
    sa::UseGunInputs in;
    in.timeStep = 50.0f / 30.0f;
    in.anims = &anims;
    in.weaponInfo = &table;
    in.camera.cam0Mode = in.camera.activeMode = 53;
    Host host;
    host.ped = &ped;
    std::unique_ptr<sa::UseGunTask> task;
    sa::PlayerGunInputs pad;
    pad.padTarget = true;
    sa::PlayerGunOutputs out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(task && out.createTask && out.createCommand == sa::gun_command::Aim && out.setAimWeaponMode,
          "the target button creates the task with the aim command and asks for the aim camera");
    Check((weapons.playerFlags & 8) != 0 && out.weaponAccuracy == 95, "free aiming is on, accuracy 95");
    host.task = task.get();
    Check(!task->ProcessPed(ped, in, host), "the first step keeps the task");
    Check(task->anim && task->anim->animId == sa::gun_anim::Fire && task->anim->groupId == 25 &&
              task->lastCommand == sa::gun_command::Aim && sa::IsUseGunCallback(*task->anim),
          "the rifle's fire clip blends in for the aim");
    Check(sa::RpAnimBlendClumpGetAssociation(clump, sa::gun_anim::GunStand) != nullptr, "the gun stance blends in");
    pad.padWeapon = true;
    int pointed = 0;
    for (int frame = 0; frame < 60 && task; ++frame) {
        clump.Update(in.timeStep * 0.02f, true);
        sa::ProcessPlayerGun(ped, task, pad, in, host);
        host.calls.clear();
        if (task->ProcessPed(ped, in, host)) {
            task.reset();
            break;
        }
        for (const std::string& call : host.calls) {
            pointed += call.rfind("pointdir:", 0) == 0;
        }
        task->SetPedPosition(ped, in, host);
        weapons.Active().state = sa::WeaponState::Ready;
    }
    Check(task != nullptr, "the task lives while the buttons are held");
    Check(host.shots >= 5, "the held fire button shoots once per loop (" + std::to_string(host.shots) + " shots)");
    Check(pointed > 30, "the torso points the gun every aiming step");
    Check((ik.flags & sa::ped_ik_flag::EverythingUsed) != 0 && (ik.flags & sa::ped_ik_flag::UseArm) == 0,
          "a two-handed gun aims with the torso");
    // Buttons released: the task ends at leisure.
    pad = {};
    bool ended = false;
    for (int frame = 0; frame < 90 && task; ++frame) {
        clump.Update(in.timeStep * 0.02f, true);
        sa::ProcessPlayerGun(ped, task, pad, in, host);
        if (task->ProcessPed(ped, in, host)) {
            task.reset();
            ended = true;
        }
    }
    Check(ended && (weapons.playerFlags & 8) == 0, "releasing the buttons ends the task and the free aim");
}

// --- the executable's scenes ---------------------------------------------------------------------

struct Scene {
    sa::PedPhysicsState physics;
    sa::PedWeapons weapons;
    sa::PedIk ik;
    sa::AnimBlendClump clump;
    std::unique_ptr<sa::UseGunPed> ped;
    sa::UseGunInputs in;
    Host host;
    sa::UseGunEntity entity;
    std::unique_ptr<sa::UseGunTask> task;
    std::vector<const sa::WeaponInfo*> infos;
    std::int32_t skill{1};
    bool done{};
};

std::string TaskLine(const Scene& s, std::uint32_t result) {
    const sa::UseGunTask& t = *s.task;
    int ref = -1, index = 0;
    for (const sa::AnimBlendAssociation& a : s.clump.associations) {
        if (&a == t.anim) {
            ref = index;
        }
        ++index;
    }
    if (t.anim && ref < 0) {
        ref = -2;
    }
    int info = t.weaponInfo ? -2 : -1;
    for (std::size_t i = 0; i < s.infos.size(); ++i) {
        if (t.weaponInfo == s.infos[i]) {
            info = static_cast<int>(i);
        }
    }
    std::ostringstream out;
    out << "st " << t.finished << ' ' << t.inControl << ' ' << t.hasMoveControl << ' ' << t.hasFiredGun << ' '
        << t.losBlocked << ' ' << int{t.firing} << ' ' << t.skipAim << ' ' << int{t.nextCommand} << ' '
        << int{t.lastCommand} << ' ' << Hex(t.moveX) << ' ' << Hex(t.moveY) << ' ' << (t.hasTarget ? "target" : "none")
        << ' ' << HexVector(t.targetPosition) << ' ' << ref << ' ' << info << ' ' << t.burstLength << ' ' << t.burstShots
        << ' ' << int{t.countDown} << ' ' << t.armIk << ' ' << t.lookIk << ' ' << t.aimImmediate << ' ' << result;
    return out.str();
}

std::string PedLine(const Scene& s) {
    std::ostringstream out;
    out << "pd " << Dword(s.physics.pedFlags[0] & 0x4000000) << ' ' << Dword(s.physics.pedFlags[2] & 0x78400) << ' '
        << Dword(s.ik.flags) << ' ' << s.physics.moveState << ' ' << s.ped->swimmingMoveState << ' '
        << Hex(s.physics.currentRotation) << ' ' << Hex(s.physics.aimingRotation) << ' ' << Hex(s.ped->moveBlendRatio)
        << ' ' << Hex(s.weapons.attackButtonCounter) << ' ' << static_cast<std::uint32_t>(s.weapons.Active().state);
    return out.str();
}

std::vector<std::string> AssociationLines(const Scene& s) {
    std::vector<std::string> lines;
    int index = 0;
    for (const sa::AnimBlendAssociation& a : s.clump.associations) {
        std::ostringstream out;
        out << "as " << index++ << ' ' << a.animId << ' ' << a.groupId << ' ' << a.flags << ' ' << Hex(a.blendAmount) << ' '
            << Hex(a.blendDelta) << ' ' << Hex(a.currentTime) << ' ' << Hex(a.speed) << ' ' << Hex(a.timeStep) << ' '
            << static_cast<int>(a.callbackType) << ' ' << (sa::IsUseGunCallback(a) ? "gun" : a.callback ? "other" : "none");
        lines.push_back(out.str());
    }
    return lines;
}

int Compare(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot read " << path << '\n';
        return 1;
    }
    sa::AnimManager anims;
    sa::WeaponInfoTable table;
    bool groups = false;
    std::unique_ptr<Scene> scene;
    struct Pending {
        int slot, type, skill;
        sa::WeaponInfo info;
    };
    std::vector<Pending> pending;
    std::vector<std::string> expected, got;
    int line = 0, ikCases = 0, scenes = 0, steps = 0, sceneNumber = -1, armCases = 0, armSteps = 0;
    // The arm's IK chain cases.
    struct Arm {
        sa::AnimBlendClump clump;
        std::unique_ptr<sa::IkPointArmTask> task;
        sa::AnimRwMatrix pivot;
        sa::IkChainTarget target;
        std::string kind;
        std::int32_t bone{-1};
        std::uint32_t now{};
        float step{};
        bool failed{};
    };
    std::unique_ptr<Arm> arm;
    static constexpr std::int32_t kArmBones[] = {21, 22, 23, 24, 31, 32, 33, 34};
    const auto frameOf = [](const sa::AnimBlendClump& clump, std::int32_t bone) {
        for (std::size_t i = 0; i < clump.frames.size(); ++i) {
            if (clump.frames[i].boneId == bone) {
                return i;
            }
        }
        return std::size_t{0};
    };
    bool sceneFailed = false;
    std::string opText;
    std::uint32_t result = 0;
    for (std::string text; std::getline(file, text);) {
        ++line;
        const std::vector<std::string> w = Split(text);
        if (w.empty()) {
            continue;
        }
        const std::string& tag = w[0];
        if (tag == "block") {
            std::vector<sa::AnimBlendHierarchy> clips;
            for (std::size_t i = 4; i < w.size(); ++i) {
                const std::size_t colon = w[i].rfind(':');
                clips.push_back(Clip(w[i].substr(0, colon), F(w[i].substr(colon + 1))));
            }
            Check(anims.LoadAnimBlock(w[2], std::move(clips)) >= 0, "load block " + w[2]);
        } else if (tag == "ik") {
            ++ikCases;
            sa::PedIk ik{F(w[1]), F(w[2]), static_cast<std::uint32_t>(std::stoul(w[3]))};
            sa::Quaternion q{F(w[12]), F(w[13]), F(w[14]), F(w[15])};
            const bool reached = sa::PointGunInDirection(ik, q, F(w[4]), V(w, 9), F(w[5]), F(w[6]), w[7] == "1", F(w[8]));
            const std::string mine = std::to_string(reached ? 1 : 0) + " " + Hex(ik.torsoYaw) + " " + Hex(ik.torsoPitch) + " " +
                                     std::to_string(ik.flags) + " " + Hex(q.x) + " " + Hex(q.y) + " " + Hex(q.z) + " " + Hex(q.w);
            const std::string theirs = w[16] + " " + w[17] + " " + w[18] + " " + w[19] + " " + w[21] + " " + w[22] + " " +
                                       w[23] + " " + w[24];
            Check(mine == theirs, "ik line " + std::to_string(line) + ": " + mine + " != " + theirs);
        } else if (tag == "torsoarm") {
            ++ikCases;
            sa::Quaternion neck{F(w[8]), F(w[9]), F(w[10]), F(w[11])};
            sa::Quaternion torso{F(w[12]), F(w[13]), F(w[14]), F(w[15])};
            sa::RotateTorsoForArm(neck, torso, F(w[1]), V(w, 2), V(w, 5));
            const std::string mine = Hex(neck.x) + " " + Hex(neck.y) + " " + Hex(neck.z) + " " + Hex(neck.w) + " " +
                                     Hex(torso.x) + " " + Hex(torso.y) + " " + Hex(torso.z) + " " + Hex(torso.w);
            std::string theirs;
            for (std::size_t i = 16; i < 24; ++i) {
                theirs += (i > 16 ? " " : "") + w[i];
            }
            Check(mine == theirs, "torsoarm line " + std::to_string(line) + ": " + mine + " != " + theirs);
        } else if (tag == "euler") {
            ++ikCases;
            sa::Vector3 angles;
            sa::IkQuatToEuler({F(w[1]), F(w[2]), F(w[3]), F(w[4])}, angles);
            sa::Quaternion q;
            sa::IkEulerToQuat(V(w, 8), q);
            const std::string mine = Hex(angles.x) + " " + Hex(angles.y) + " " + Hex(angles.z) + " | " + Hex(q.x) + " " +
                                     Hex(q.y) + " " + Hex(q.z) + " " + Hex(q.w);
            const std::string theirs = w[5] + " " + w[6] + " " + w[7] + " | " + w[11] + " " + w[12] + " " + w[13] + " " + w[14];
            Check(mine == theirs, "euler line " + std::to_string(line) + ": " + mine + " != " + theirs);
        } else if (tag == "limit") {
            ++ikCases;
            sa::IkBoneNode node;
            node.tag = std::stoi(w[1]);
            node.orientation = {F(w[2]), F(w[3]), F(w[4]), F(w[5])};
            node.limitMin = V(w, 6);
            node.limitMax = V(w, 9);
            node.Limit();
            const sa::Quaternion& q = node.orientation;
            const std::string mine = Hex(q.x) + " " + Hex(q.y) + " " + Hex(q.z) + " " + Hex(q.w);
            const std::string theirs = w[12] + " " + w[13] + " " + w[14] + " " + w[15];
            Check(mine == theirs, "limit line " + std::to_string(line) + ": " + mine + " != " + theirs);
        } else if (tag == "slerp") {
            ++ikCases;
            const sa::Quaternion q = sa::IkBlendKeyframe({F(w[1]), F(w[2]), F(w[3]), F(w[4])},
                                                         {F(w[5]), F(w[6]), F(w[7]), F(w[8])}, F(w[9]));
            const std::string mine = Hex(q.x) + " " + Hex(q.y) + " " + Hex(q.z) + " " + Hex(q.w);
            const std::string theirs = w[10] + " " + w[11] + " " + w[12] + " " + w[13];
            Check(mine == theirs, "slerp line " + std::to_string(line) + ": " + mine + " != " + theirs);
        } else if (tag == "arm") {
            ++armCases;
            arm = std::make_unique<Arm>();
            Arm& a = *arm;
            InitClump(a.clump);
            a.kind = w[3];
            a.bone = std::stoi(w[4]);
            a.pivot.right = V(w, 10);
            a.pivot.up = V(w, 13);
            a.pivot.at = V(w, 16);
            a.pivot.pos = V(w, 19);
            a.target.entity = a.kind != "world";
            a.target.hasMatrix = a.kind == "entity" || a.kind == "bonematrix";
            a.target.matrix.right = V(w, 22);
            a.target.matrix.up = V(w, 25);
            a.target.matrix.at = V(w, 28);
            a.target.matrix.pos = V(w, 31);
            a.target.bonePosition = V(w, 34);
            a.task = std::make_unique<sa::IkPointArmTask>(std::stoi(w[2]), a.target.entity, a.bone, V(w, 5), F(w[8]),
                                                          std::stoi(w[9]));
        } else if (tag == "armframes") {
            Arm& a = *arm;
            for (std::size_t i = 0; i < a.clump.frames.size(); ++i) {
                a.clump.frames[i].rotation = {F(w[1 + 7 * i]), F(w[2 + 7 * i]), F(w[3 + 7 * i]), F(w[4 + 7 * i])};
                a.clump.frames[i].translation = V(w, 5 + 7 * i);
            }
            a.clump.frames[0].flags = 0x88;
        } else if (tag == "armstep") {
            Arm& a = *arm;
            ++armSteps;
            a.now = static_cast<std::uint32_t>(std::stoul(w[1]));
            a.step = F(w[2]);
            if (w[3] == "info") {
                a.task->UpdatePointArmInfo(a.target.entity, a.bone, V(w, 4), F(w[7]), std::stoi(w[8]), a.now);
            } else if (w[3] == "out") {
                a.task->BlendOut(std::stoi(w[4]), a.now);
            }
        } else if (tag == "armkeys") {
            Arm& a = *arm;
            for (std::size_t k = 0; k < 8; ++k) {
                a.clump.frames[frameOf(a.clump, kArmBones[k])].rotation = {F(w[1 + 4 * k]), F(w[2 + 4 * k]), F(w[3 + 4 * k]),
                                                                           F(w[4 + 4 * k])};
            }
        } else if (tag == "armout") {
            Arm& a = *arm;
            sa::IkPointArmTask& t = *a.task;
            const bool done = t.ProcessPed(a.clump, true, true, a.now, a.step);
            std::ostringstream out;
            out << "armout " << done << ' ' << (t.chain ? 1 : 0) << ' ' << t.duration << ' ' << t.blendDuration << ' '
                << Hex(t.blend) << ' ' << t.endTime << ' ' << Hex(t.targetBlend) << ' ' << t.targetTime << ' ' << t.blendingOut;
            if (t.chain && !done) {
                t.chain->Update(a.clump, a.pivot, a.target);
                out << ' ' << t.chain->IsFacingTarget() << ' ' << t.chain->bones.size() << ' ' << Hex(t.chain->offsetWorld.x)
                    << ' ' << Hex(t.chain->offsetWorld.y) << ' ' << Hex(t.chain->offsetWorld.z);
                for (const sa::IkBoneNode& bone : t.chain->bones) {
                    const sa::Quaternion& key = a.clump.frames[static_cast<std::size_t>(bone.frame)].rotation;
                    out << ' ' << bone.tag << ' ' << Hex(bone.orientation.x) << ' ' << Hex(bone.orientation.y) << ' '
                        << Hex(bone.orientation.z) << ' ' << Hex(bone.orientation.w) << ' ' << Hex(bone.world.pos.x) << ' '
                        << Hex(bone.world.pos.y) << ' ' << Hex(bone.world.pos.z) << ' ' << Hex(key.x) << ' ' << Hex(key.y)
                        << ' ' << Hex(key.z) << ' ' << Hex(key.w);
                }
            }
            if (!a.failed && out.str() != text) {
                a.failed = true;
                Check(false, "arm line " + std::to_string(line) + " (" + a.kind + ")\n  exe:  " + text + "\n  port: " + out.str());
            }
        } else if (tag == "armdrop") {
            arm->failed = true; // the exe's frame could not be run (see the oracle)
        } else if (tag == "armend") {
            arm.reset();
        } else if (tag == "winfo") {
            if (!groups) {
                std::vector<std::string> problems;
                anims.CreateAnimAssocGroups(&problems);
                groups = true;
            }
            Pending p{std::stoi(w[1]), std::stoi(w[2]), std::stoi(w[3]), {}};
            p.info.fire = static_cast<sa::WeaponFire>(std::stoi(w[4]));
            p.info.flags = static_cast<std::uint32_t>(std::stoul(w[5]));
            p.info.animGroup = std::stoi(w[6]);
            p.info.fireOffset = V(w, 7);
            p.info.moveSpeed = F(w[10]);
            p.info.animLoopStart = F(w[11]);
            p.info.animLoopEnd = F(w[12]);
            p.info.animLoopFire = F(w[13]);
            p.info.animLoop2Start = F(w[14]);
            p.info.animLoop2End = F(w[15]);
            p.info.animLoop2Fire = F(w[16]);
            p.info.breakoutTime = F(w[17]);
            pending.push_back(p);
        } else if (tag == "scene") {
            scene = std::make_unique<Scene>();
            Scene& s = *scene;
            sceneNumber = std::stoi(w[1]);
            sceneFailed = false;
            ++scenes;
            InitClump(s.clump);
            for (const Pending& p : pending) {
                sa::WeaponInfo* row = table.Get(p.type, p.skill);
                *row = p.info;
                s.infos.push_back(row);
                s.weapons.slots[p.slot].type = p.type;
                s.skill = p.skill;
            }
            pending.clear();
            s.physics.pedType = std::stoi(w[2]);
            s.weapons.hasPlayerData = w[3] == "1";
            s.physics.pedFlags = {};
            s.physics.moveState = 1;
            s.physics.matrix.right = V(w, 9);
            s.physics.matrix.forward = V(w, 12);
            s.physics.matrix.up = V(w, 15);
            s.physics.matrix.position = V(w, 18);
            s.physics.aimingRotation = 0.0f;
            s.ped = std::make_unique<sa::UseGunPed>(sa::UseGunPed{s.physics, s.weapons, s.ik, s.clump});
            s.ped->animGroup = std::stoi(w[4]);
            s.ped->weaponSkill = s.skill;
            s.ped->lookDirection = F(w[5]);
            s.ped->lookPitch = F(w[6]);
            s.ped->moveBlendRatio = F(w[7]);
            s.weapons.attackButtonCounter = F(w[8]);
            s.in.anims = &anims;
            s.in.weaponInfo = &table;
            s.in.pistolWhipAnimGroup = 45;
            s.host.ped = s.ped.get();
        } else if (tag == "target") {
            Scene& s = *scene;
            s.entity.id = std::stoi(w[1]) != 0 ? 1 : -1;
            s.entity.isPed = w[1] == "1";
            s.entity.health = F(w[2]);
            s.entity.position = V(w, 3);
            s.ped->targetBone = std::stoi(w[6]);
            s.ped->targetBoneOffset = V(w, 7);
            s.host.env.targetBone = V(w, 10);
            s.host.env.hand = V(w, 13);
        } else if (tag == "camera") {
            Scene& s = *scene;
            sa::ShotCamera& c = s.in.camera;
            c.activeFov = F(w[1]);
            c.aspectRatio = F(w[2]);
            c.activeFront = c.cam0Front = V(w, 3);
            c.activeUp = c.cam0Up = V(w, 6);
            c.activeSource = V(w, 9);
            s.in.pistolWhipTime = {F(w[12]), F(w[13])};
        } else if (tag == "task") {
            Scene& s = *scene;
            s.task = std::make_unique<sa::UseGunTask>(s.entity.id >= 0 ? &s.entity : nullptr, V(w, 1),
                static_cast<std::int8_t>(std::stoi(w[4])), static_cast<std::uint16_t>(std::stoi(w[5])), w[6] == "1");
            s.host.task = s.task.get();
        } else if (tag == "env") {
            Scene& s = *scene;
            s.physics.pedFlags[0] = (s.physics.pedFlags[0] & ~0x4000000u) | (w[1] == "1" ? 0x4000000u : 0u);
            s.physics.pedFlags[2] = (s.physics.pedFlags[2] & ~0x70400u) | static_cast<std::uint32_t>(std::stoul(w[2]));
            s.weapons.activeSlot = static_cast<std::int8_t>(std::stoi(w[3]));
            s.weapons.Active().state = static_cast<sa::WeaponState>(std::stoul(w[4]));
            s.physics.currentRotation = F(w[5]);
            s.weapons.chosenWeapon = static_cast<std::int8_t>(std::stoi(w[6]));
            s.weapons.playerFlags = (s.weapons.playerFlags & ~8u) | (w[7] == "1" ? 8u : 0u);
            s.in.camera.cam0Mode = s.in.camera.activeMode = static_cast<std::int16_t>(std::stoi(w[8]));
            s.in.timeStep = F(w[9]);
            Env& e = s.host.env;
            e.looking = w[10] == "1";
            e.arm[0] = w[11] == "1";
            e.arm[1] = w[12] == "1";
            e.facing = w[13] == "1";
            e.duckTask = w[14] == "1";
            e.duckInUse = w[15] == "1";
            e.duckStop = w[16] == "1";
            s.in.hasPad = w[17] == "1";
            s.in.padWalkUpDown = static_cast<std::int16_t>(std::stoi(w[18]));
            s.in.padWalkLeftRight = static_cast<std::int16_t>(std::stoi(w[19]));
            e.fireState = static_cast<std::uint32_t>(std::stoul(w[20]));
        } else if (tag == "fixnext") {
            scene->task->nextCommand = static_cast<std::int8_t>(std::stoi(w[1]));
        } else if (tag == "op") {
            Scene& s = *scene;
            ++steps;
            opText = text;
            s.host.calls.clear();
            result = 0;
            const std::string& op = w[1];
            if (op == "update") {
                s.clump.Update(s.in.timeStep * 0.02f, true);
            } else if (op == "process") {
                result = s.task->ProcessPed(*s.ped, s.in, s.host) ? 1 : 0;
            } else if (op == "setpos") {
                s.task->SetPedPosition(*s.ped, s.in, s.host);
            } else if (op == "control") {
                s.task->ControlGun(*s.ped, s.host, w[3] == "1" ? &s.entity : nullptr, static_cast<std::int8_t>(std::stoi(w[2])));
            } else if (op == "move") {
                s.task->ControlGunMove(F(w[2]), F(w[3]), s.in.timeStep);
            } else if (op == "passive") {
                result = s.task->PlayerPassiveControlGun() ? 1 : 0;
            } else if (op == "abort") {
                result = s.task->MakeAbortable(*s.ped, s.in, s.host, std::stoi(w[2])) ? 1 : 0;
            } else if (op == "clear") {
                s.task->ClearAnim(*s.ped, s.host);
            } else if (op == "countdown") {
                s.task->StartCountDown(static_cast<std::uint8_t>(std::stoi(w[2])), w[3] == "1");
            }
            expected.clear();
            got.clear();
            got.push_back(TaskLine(s, result));
            got.push_back(PedLine(s));
            for (const std::string& a : AssociationLines(s)) {
                got.push_back(a);
            }
            got.push_back("calls " + Joined(s.host.calls));
        } else if (tag == "st" || tag == "pd" || tag == "as" || tag == "calls") {
            expected.push_back(text);
        } else if (tag == "end") {
            if (!sceneFailed && expected != got) {
                sceneFailed = true;
                std::string report = "scene " + std::to_string(sceneNumber) + " line " + std::to_string(line) + " after '" + opText + "'";
                for (std::size_t i = 0; i < expected.size() || i < got.size(); ++i) {
                    const std::string e = i < expected.size() ? expected[i] : "(none)";
                    const std::string g = i < got.size() ? got[i] : "(none)";
                    if (e != g) {
                        report += "\n  exe:  " + e + "\n  port: " + g;
                    }
                }
                Check(false, report);
            }
        } else if (tag == "endscene") {
            scene.reset();
        }
    }
    std::cout << "use gun comparison: " << ikCases << " ik cases, " << armCases << " arm chains (" << armSteps << " frames), "
              << scenes << " scenes, " << steps << " calls, " << failures
              << " mismatches\n";
    return failures == 0 ? 0 : 1;
}

}

// Bug 264: the target button with a melee weapon that can aim (the fist, the brass knuckles):
// ProcessPlayerWeapon sets m_bFreeAiming on the first frame and computes the mouse target from
// the next; releasing the button clears both. No gun task and no aim camera.
void MeleeMouseTarget() {
    sa::WeaponInfoTable table;
    sa::WeaponInfo& fist = *table.Get(sa::weapon::BrassKnuckle);
    fist.fire = sa::WeaponFire::Melee;
    fist.flags = sa::weapon_flag::CanAim;
    sa::PedPhysicsState physics;
    sa::PedWeapons weapons;
    weapons.hasPlayerData = true;
    weapons.slots[0].type = sa::weapon::BrassKnuckle;
    weapons.activeSlot = weapons.chosenWeapon = 0;
    sa::PedIk ik;
    sa::AnimBlendClump clump;
    InitClump(clump);
    sa::UseGunPed ped{physics, weapons, ik, clump};
    sa::AnimManager anims;
    sa::UseGunInputs in;
    in.anims = &anims;
    in.weaponInfo = &table;
    Host host;
    host.ped = &ped;
    std::unique_ptr<sa::UseGunTask> task;
    sa::PlayerGunInputs pad;
    pad.padTarget = true;
    sa::PlayerGunOutputs out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(!out.computeMouseTarget && (weapons.playerFlags & 8) != 0 && !task && !out.setAimWeaponMode,
          "melee: the first frame of the target button sets free aiming only");
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(out.computeMouseTarget && !task && !out.setAimWeaponMode, "melee: the next frame computes the mouse target");
    weapons.chosenWeapon = 1;
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(out.clear3rdPersonMouseTarget && (weapons.playerFlags & 8) == 0, "melee: another chosen slot clears the target");
    weapons.chosenWeapon = 0;
    sa::ProcessPlayerGun(ped, task, pad, in, host);
    pad.padTarget = false;
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(out.clear3rdPersonMouseTarget && !out.computeMouseTarget && (weapons.playerFlags & 8) == 0,
          "melee: releasing the button clears the mouse target and free aiming");
    fist.flags = 0;
    pad.padTarget = true;
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(!out.computeMouseTarget && (weapons.playerFlags & 8) == 0, "melee without CANAIM: no free aiming");
    fist.flags = sa::weapon_flag::OnlyFreeAim;
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(!out.computeMouseTarget && (weapons.playerFlags & 8) != 0, "melee ONLYFREEAIM: free aiming is set first");
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(out.computeMouseTarget, "melee ONLYFREEAIM: then the mouse target");
}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc > 1) {
        return Compare(argv[1]);
    }
    Behaviour();
    MeleeMouseTarget();
    if (failures == 0) {
        std::cout << "use_gun_behavior: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
