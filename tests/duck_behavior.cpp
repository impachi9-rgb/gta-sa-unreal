#include "Duck.h"
#include "ExeTablesForTests.h"
#include <bit>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
namespace {
float F(const std::string& s) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(s, nullptr, 16))); }
std::string H(float f) {
    char b[16];
    std::snprintf(b, sizeof b, "%08x", std::bit_cast<std::uint32_t>(f));
    return b;
}
std::string Join(const std::vector<std::string>& w, std::size_t from = 1) {
    std::string s;
    for (auto i = from; i < w.size(); ++i)
        s += (i == from ? "" : " ") + w[i];
    return s;
}
std::vector<std::string> Words(const std::string& t) {
    std::istringstream s(t);
    std::vector<std::string> w;
    for (std::string x; s >> x;)
        w.push_back(x);
    return w;
}
sa::AnimBlendHierarchy Clip(std::string name, float time) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    h.totalTime = time;
    sa::AnimBlendSequence s;
    s.name = "Root";
    s.nameKey = sa::UppercaseKey(s.name);
    s.boneId = 0;
    s.frames.resize(2);
    s.frames[1].deltaTime = time;
    h.sequences.push_back(s);
    return h;
}
std::string Hex(float f) { return H(f); }
std::string HexVector(const sa::Vector3& v) { return H(v.x) + "," + H(v.y) + "," + H(v.z); }
void Init(sa::AnimBlendClump& c) {
    std::vector<sa::AnimBlendFrame> f;
    for (auto b : sa::PedBones()) {
        sa::AnimBlendFrame x;
        x.boneId = b.boneId;
        f.push_back(x);
    }
    c.InitFrames(std::move(f));
}
struct Env {
    bool looking{}, arm[2]{}, facing{true}, duckTask{}, duckInUse{}, duckStop{};
    std::uint32_t fireState{1};
    sa::Vector3 hand{}, targetBone{};
};

// The other systems, answering from the scene and writing the oracle's call records.
class Host final : public sa::UseGunHost, public sa::DuckHost {
public:
    Env env;
    sa::UseGunPed* ped{};
    sa::UseGunTask* task{};
    sa::DuckTask* duck{};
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
        calls.push_back("pointdir:" + Hex(heading) + ":" + Hex(pitch) + ":" + std::to_string(flag ? 1 : 0) + ":" +
                        Hex(blend));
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
    bool HasDuckTask() override { return duck != nullptr; }
    bool DuckInUseByOtherTasks() override { return duck && duck->IsTaskInUseByOtherTasks(); }
    bool DuckStopFireGun() override { return duck && duck->StopFireGun(); }
    void DuckForceStopMove() override {
        if (duck)
            duck->ForceStopMove();
    }
    void PistolWhipHit(bool ducking) override { calls.push_back(std::string("whip:") + (ducking ? "1" : "0")); }

    void ClearGunAnimation() override {
        if (task)
            task->ClearAnim(*ped, *this);
    }
    std::uint32_t Random() override { return 0; }
    int shots{};
};

std::string Joined(const std::vector<std::string>& calls) {
    std::string out;
    for (const std::string& call : calls) {
        out += (out.empty() ? "" : "|") + call;
    }
    return out.empty() ? "-" : out;
}

} // namespace
int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc != 2)
        return 2;
    std::ifstream file(argv[1]);
    if (!file)
        return 2;
    sa::AnimManager anims;
    sa::WeaponInfoTable weapons;
    sa::PedPhysicsState physics;
    sa::PedWeapons slots;
    sa::PedIk ik;
    sa::AnimBlendClump clump;
    sa::UseGunPed ped{physics, slots, ik, clump};
    sa::DuckInputs in;
    in.anims = &anims;
    in.weapons = &weapons;
    in.timeMs = 1000;
    Host host;
    std::unique_ptr<sa::DuckTask> task;
    std::unique_ptr<sa::UseGunTask> gun;
    sa::UseGunInputs gi;
    gi.anims = &anims;
    gi.weaponInfo = &weapons;
    gi.timeStep = 1.f;
    gi.hasPad = true;
    sa::PadInput pad;
    sa::PlayerControlInputs control;
    bool combined = false;
    std::vector<std::uint32_t> shots;
    int result = 0, line = 0, failures = 0, operations = 0, scenes = 0;
    std::size_t associations = 0;
    bool complete = false;
    std::string operation;
    const auto check = [&](const std::string& a, const std::string& b) {
        if (a != b) {
            if (failures++ < 18)
                std::cerr << "line " << line << " " << operation << "\n" << a << "\n" << b << "\n";
        }
    };
    for (std::string text; std::getline(file, text);) {
        ++line;
        auto w = Words(text);
        if (w.empty())
            continue;
        const auto& tag = w[0];
        if (tag == "block") {
            std::vector<sa::AnimBlendHierarchy> clips;
            for (std::size_t i = 4; i < w.size(); ++i) {
                auto pos = w[i].find(':');
                clips.push_back(Clip(w[i].substr(0, pos), F(w[i].substr(pos + 1))));
            }
            anims.LoadAnimBlock(w[2], std::move(clips));
        } else if (tag == "geometry") {
            const auto m = sa::PedPhysicsWorld::MakePedColModel();
            std::ostringstream s;
            for (float v : {m.boxMin.x, m.boxMin.y, m.boxMin.z, m.boxMax.x, m.boxMax.y, m.boxMax.z, m.sphereCentre.x,
                            m.sphereCentre.y, m.sphereCentre.z, m.sphereRadius})
                s << H(v) << ' ';
            for (const auto& sphere : m.spheres)
                s << H(sphere.centre.x) << ' ' << H(sphere.centre.y) << ' ' << H(sphere.centre.z) << ' '
                  << H(sphere.radius) << ' ';
            auto text = s.str();
            text.pop_back();
            check(text, Join(w, 2));
            ++operations;
        } else if (tag == "gunscene") {
            ++scenes;
            host.task = nullptr;
            task.reset();
            gun.reset();
            clump.associations.clear();
            Init(clump);
            anims.CreateAnimAssocGroups();
            physics = {};
            physics.moveState = 1;
            physics.pedFlags[2] = 0x400;
            slots = {};
            slots.hasPlayerData = true;
            slots.slots[0].type = 24;
            slots.playerFlags = 8;
            ik = {};
            ped.animGroup = 54;
            anims.AddAnimation(clump, 54, 3);
            ped.weaponSkill = 0;
            ped.swimmingMoveState = 1;
            ped.lookPitch = ped.lookDirection = ped.moveBlendRatio = 0.f;
            ped.targetBone = 0;
            ped.targetBoneOffset = {};
            pad = {};
            control = {};
            in.timeStep = gi.timeStep = control.timeStep = F(w[15]);
            in.timeMs = 1000;
            in.secondaryDuck = nullptr;
            combined = true;
            shots.clear();
            auto* info = weapons.Get(24, 0);
            *info = {};
            info->fire = sa::WeaponFire::InstantHit;
            info->flags = static_cast<std::uint32_t>(std::stoul(w[2]));
            info->animGroup = std::stoi(w[3]);
            info->fireOffset = {F(w[4]), F(w[5]), F(w[6])};
            info->moveSpeed = F(w[7]);
            info->animLoopStart = F(w[8]);
            info->animLoopEnd = F(w[9]);
            info->animLoopFire = F(w[10]);
            info->animLoop2Start = F(w[11]);
            info->animLoop2End = F(w[12]);
            info->animLoop2Fire = F(w[13]);
            info->breakoutTime = F(w[14]);
            *weapons.Get(24, 1) = *info;
            gun = std::make_unique<sa::UseGunTask>(nullptr, sa::Vector3{}, w[16] == "1" ? 2 : 1, 1, false);
            host.task = gun.get();
            host.ped = &ped;
            host.duck = nullptr;
            host.env.hand = {0.f, 0.f, 1.f};
            host.env.targetBone = {0.f, 10.f, 1.f};
            gi.camera.cam0Mode = gi.camera.activeMode = 4;
        } else if (tag == "frame") {
            ++operations;
            associations = 0;
            operation = text;
            result = 0;
            host.calls.clear();
            in.timeMs = static_cast<std::uint32_t>(std::stoul(w[1]));
            clump.Update(in.timeStep * .02f, true);
            sa::ControllerState current;
            current.leftStickX = static_cast<std::int16_t>(std::stoi(w[3]));
            current.leftStickY = static_cast<std::int16_t>(std::stoi(w[4]));
            current.rightShoulder1 = w[5] == "1" ? 255 : 0;
            gi.padWalkLeftRight = current.leftStickX;
            gi.padWalkUpDown = current.leftStickY;
            current.shockButtonL = w[2] == "1" ? 255 : 0;
            pad.Update(current);
            physics.moveState = 1;
            host.duck = task.get();
            if (ped.Ducking())
                sa::PlayerControlDucked(ped, task, gun.get(), pad, control, in, host);
            else if (pad.DuckJustDown())
                sa::SetSecondaryDuck(ped, task, in, host);
            host.duck = task.get();
            in.secondaryDuck = task.get();
            if (w[6] == "1")
                gun->ControlGun(ped, host, nullptr, 2);
            gun->ControlGun(ped, host, nullptr, 1);
            gun->ProcessPed(ped, gi, host);
            if (task && task->ProcessPed(ped, in, host))
                task.reset();
            host.duck = task.get();
            in.secondaryDuck = task.get();
            const int previous = host.shots;
            gun->SetPedPosition(ped, gi, host);
            if (previous != host.shots)
                shots.push_back(in.timeMs);
        } else if (tag == "padquery") {
            sa::PadInput p;
            p.mode = static_cast<std::int16_t>(std::stoi(w[1]));
            p.disablePlayerControls = static_cast<std::int16_t>(std::stoi(w[2]));
            p.disablePlayerDuck = w[3] == "1";
            p.newState.shockButtonL = static_cast<std::int16_t>(std::stoi(w[4]));
            p.oldState.shockButtonL = static_cast<std::int16_t>(std::stoi(w[5]));
            check(std::to_string(p.GetDuck()) + " " + std::to_string(p.DuckJustDown()), Join(w, 6));
            ++operations;
        } else if (tag == "canquery") {
            physics.pedType = std::stoi(w[1]);
            physics.moveState = std::stoi(w[2]);
            sa::WeaponInfo info;
            info.fire = static_cast<sa::WeaponFire>(std::stoi(w[3]));
            info.flags = static_cast<std::uint32_t>(std::stoul(w[4]));
            slots.Active().type = std::stoi(w[5]);
            check(std::to_string(sa::DuckTask::CanPedDuck(ped, info)), w[6]);
            ++operations;
        } else if (tag == "noduck")
            check(task ? "task" : "none", "none");
        else if (tag == "shots") {
            std::ostringstream s;
            for (auto t : shots)
                s << (s.tellp() > 0 ? " " : "") << t;
            check(s.str(), Join(w));
        } else if (tag == "st") {
            const auto& t = *gun;
            int ref = -1, i = 0;
            for (auto& a : clump.associations) {
                if (&a == t.anim)
                    ref = i;
                ++i;
            }
            std::ostringstream s;
            s << t.finished << ' ' << t.inControl << ' ' << t.hasMoveControl << ' ' << t.hasFiredGun << ' '
              << t.losBlocked << ' ' << int(t.firing) << ' ' << t.skipAim << ' ' << int(t.nextCommand) << ' '
              << int(t.lastCommand) << ' ' << H(t.moveX) << ' ' << H(t.moveY) << " none " << HexVector(t.targetPosition)
              << ' ' << ref << ' ' << (t.weaponInfo ? 0 : -1) << ' ' << t.burstLength << ' ' << t.burstShots << ' '
              << int(t.countDown) << ' ' << t.armIk << ' ' << t.lookIk << ' ' << t.aimImmediate << ' ' << result;
            check(s.str(), Join(w));
        } else if (tag == "gp") {
            const auto dh = [](std::uint32_t x) { return H(std::bit_cast<float>(x)); };
            std::ostringstream s;
            s << dh(physics.pedFlags[0] & 0x4000000) << ' ' << dh(physics.pedFlags[2] & 0x78400) << ' ' << dh(ik.flags)
              << ' ' << physics.moveState << ' ' << ped.swimmingMoveState << ' ' << H(physics.currentRotation) << ' '
              << H(physics.aimingRotation) << ' ' << H(ped.moveBlendRatio) << ' ' << H(slots.attackButtonCounter) << ' '
              << static_cast<std::uint32_t>(slots.Active().state);
            check(s.str(), Join(w));
        } else if (tag == "scene") {
            ++scenes;
            host.task = nullptr;
            combined = false;
            task.reset();
            clump.associations.clear();
            Init(clump);
            anims.CreateAnimAssocGroups();
            physics = {};
            physics.moveState = 1;
            ped.swimmingMoveState = 1;
            in.timeMs = 1000;
            task = std::make_unique<sa::DuckTask>(static_cast<std::uint8_t>(std::stoi(w[2])),
                                                  static_cast<std::uint16_t>(std::stoi(w[3])),
                                                  static_cast<std::int16_t>(std::stoi(w[4])), in.timeMs);
            in.secondaryDuck = task.get();
        } else if (tag == "op") {
            ++operations;
            associations = 0;
            operation = text;
            result = 0;
            if (w[1] == "process")
                result = task->ProcessPed(ped, in, host);
            else if (w[1] == "update")
                clump.Update(.02f, true);
            else if (w[1] == "clock")
                in.timeMs = static_cast<std::uint32_t>(std::stoul(w[2]));
            else if (w[1] == "move")
                task->ControlDuckMove(std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(w[2]))),
                                      std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(w[3]))), in.timeStep);
            else if (w[1] == "stop")
                task->ForceStopMove();
            else if (w[1] == "abort")
                result = task->MakeAbortable(ped, in, host, std::stoi(w[2]));
            else if (w[1] == "event") {
                const sa::DuckAbortEvent event{std::stoi(w[2]), std::stoi(w[3]), w[4] == "1"};
                result = task->MakeAbortable(ped, in, host, 1, &event);
            } else if (w[1] == "field") {
                const float value = std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(w[3])));
                if (w[2] == "x")
                    task->moveX = value;
                else if (w[2] == "y")
                    task->moveY = value;
                else if (w[2] == "health")
                    physics.health = value;
                else if (w[2] == "blend")
                    task->duckAnim->blendAmount = value;
            } else if (w[1] == "setmove")
                task->SetMoveAnim(ped, in);
            else if (w[1] == "restart")
                task->RestartTask(ped, in.timeMs, host);
            else if (w[1] == "timer")
                task->SetDuckTimer(static_cast<std::uint16_t>(std::stoi(w[2])), in.timeMs);
            else if (w[1] == "count")
                task->StartCountDown(static_cast<std::uint8_t>(std::stoi(w[2])), w[3] == "1");
            else if (w[1] == "type")
                result = task->SetControlType(static_cast<std::uint8_t>(std::stoi(w[2])), in.timeMs);
            else
                check("known operation", w[1]);
        } else if (tag == "ds") {
            const auto ref = [&](auto* a) {
                int i = 0;
                for (auto& x : clump.associations) {
                    if (&x == a)
                        return i;
                    ++i;
                }
                return -1;
            };
            std::ostringstream s;
            s << task->startTime << ' ' << task->length << ' ' << task->shotWhizzing << ' ' << task->finished << ' '
              << task->aborting << ' ' << task->needDuckFlag << ' ' << task->inControl << ' ' << H(task->moveX) << ' '
              << H(task->moveY) << ' ' << int(task->controlType) << ' ' << int(task->countDown) << ' '
              << ref(task->duckAnim) << ' ' << ref(task->moveAnim) << ' ' << result;
            check(s.str(), Join(w));
        } else if (tag == "pd") {
            std::ostringstream s;
            s << physics.pedFlags[0] << ' ' << physics.moveState << ' ' << ped.swimmingMoveState;
            check(s.str(), Join(w));
        } else if (tag == "queries")
            check(std::to_string(int(task->IsTaskInUseByOtherTasks())) + " " + std::to_string(int(task->StopFireGun())),
                  Join(w));
        else if (tag == "as") {
            ++associations;
            auto a = clump.associations.begin();
            int count = std::stoi(w[1]);
            while (count-- && a != clump.associations.end())
                ++a;
            if (a == clump.associations.end()) {
                check("missing", text);
                continue;
            }
            std::ostringstream s;
            s << w[1] << ' ' << a->animId << ' ' << a->groupId << ' ' << a->flags << ' ' << H(a->blendAmount) << ' '
              << H(a->blendDelta) << ' ' << H(a->currentTime) << ' ' << H(a->speed) << ' ' << H(a->timeStep) << ' '
              << int(a->callbackType) << ' '
              << (sa::IsUseGunCallback(*a) ? "gun"
                  : a->callback            ? "duck"
                                           : "none");
            check(s.str(), Join(w));
        } else if (tag == "end")
            check(std::to_string(clump.associations.size()), std::to_string(associations));
        else if (tag == "calls")
            check(combined ? Joined(host.calls) : "-", Join(w));
        else if (tag == "complete")
            complete = std::stoi(w[1]) == scenes;
        else
            check("known fixture tag", tag);
    }
    if (!complete) {
        ++failures;
        std::cerr << "incomplete fixture\n";
    }
    std::cout << operations << " duck operations, " << failures << " differences\n";
    return failures ? 1 : 0;
}
