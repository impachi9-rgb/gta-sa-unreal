#include "Fight.h"
#include "FightAudio.h"
#include "ExeTablesForTests.h"
#include <bit>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {
float F(const std::string& s) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(s, nullptr, 16))); }
std::string H(float f) {
    char b[16];
    std::snprintf(b, sizeof b, "%08x", std::bit_cast<std::uint32_t>(f));
    return b;
}
std::string Join(const std::vector<std::string>& w, std::size_t start = 1) {
    std::string s;
    for (auto i = start; i < w.size(); ++i)
        s += (i == start ? "" : " ") + w[i];
    return s;
}
std::vector<std::string> Words(const std::string& s) {
    std::istringstream in(s);
    std::vector<std::string> r;
    for (std::string w; in >> w;)
        r.push_back(w);
    return r;
}
struct Host : sa::FightHost {
    std::string calls;
    void Add(std::string s) { calls += (calls.empty() ? "" : "|") + s; }
    bool AnimGroupLoaded(int) override { return true; }
    void AnimBlockReference(int, bool) override {}
    void RequestAnimGroup(int g) override { Add("request:" + std::to_string(g)); }
    void Audio(int e, float v, float speed, int id, int surface, int x) override {
        Add("audio:" + std::to_string(e) + ":" + H(v) + ":" + H(speed) + ":" + std::to_string(x) + ":" +
            std::to_string(id) + ":" + std::to_string(surface));
    }
    void Say(int s) override { Add("say:" + std::to_string(s)); }
    bool DamagePed(sa::FightEntity&, int w, int d, std::int16_t p, std::uint8_t dir) override {
        Add("damage:" + std::to_string(w) + ":" + std::to_string(d) + ":" + std::to_string(p) + ":" +
            std::to_string(dir));
        return true;
    }
    void DamageVehicle(sa::FightEntity&, int w, float d, std::int16_t p, const sa::Vector3&,
                       const sa::Vector3&) override {
        Add("car:" + std::to_string(w) + ":" + H(d) + ":" + std::to_string(p));
    }
    void DamageObject(sa::FightEntity&, int weapon, float damage, const sa::Vector3&, const sa::Vector3&) override {
        Add("object:" + std::to_string(weapon) + ":" + H(damage));
    }
    void ApplyForce(sa::FightEntity&, const sa::Vector3& f, const sa::Vector3& p, bool) override {
        const auto v = [](const sa::Vector3& x) { return H(x.x) + "," + H(x.y) + "," + H(x.z); };
        Add("force:" + v(f) + ":" + v(p));
    }
    void Rumble(int, int) override {}
    std::uint32_t Random() override { return 0; }
    void ExternalEvent(int address, int, const sa::Vector3&) override { Add("external:" + std::to_string(address)); }
};
void Init(sa::AnimBlendClump& c) {
    std::vector<sa::AnimBlendFrame> frames;
    for (auto& b : sa::PedBones()) {
        sa::AnimBlendFrame f;
        f.boneId = b.boneId;
        frames.push_back(f);
    }
    c.InitFrames(std::move(frames));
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
    sa::MeleeData data;
    sa::WeaponInfoTable weapons;
    sa::PedWeapons slots;
    sa::PedPhysicsState physics;
    sa::AnimBlendClump clump;
    Init(clump);
    sa::FightPed ped{physics, slots, clump};
    std::unordered_map<int, sa::Matrix> bones;
    sa::ColModel boneModel;
    sa::FightInputs in;
    in.anims = &anims;
    in.weapons = &weapons;
    in.melee = &data;
    in.mouse3rdPerson = false;
    Host host;
    sa::FightEntity victim;
    sa::ColModel hitModel;
    std::unique_ptr<sa::FightTask> task;
    int result = 0, line = 0, failures = 0, operations = 0, scenes = 0;
    std::size_t expectedAssociations = 0;
    bool complete = false;
    std::string operation;
    const auto check = [&](std::string a, std::string b) {
        if (a != b) {
            if (failures++ < 15)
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
                auto at = w[i].find(':');
                clips.push_back(Clip(w[i].substr(0, at), F(w[i].substr(at + 1))));
            }
            anims.LoadAnimBlock(w[2], std::move(clips));
        } else if (tag == "bone") {
            sa::Matrix m;
            const auto v = [&](int i) { return sa::Vector3{F(w[i]), F(w[i + 1]), F(w[i + 2])}; };
            m.right = v(2);
            m.forward = v(5);
            m.up = v(8);
            m.position = v(11);
            bones[std::stoi(w[1])] = m;
        } else if (tag == "bound") {
            boneModel = sa::MakeFightPedHitModel([&](int bone) { return bones.at(bone); });
            const auto& m = boneModel;
            std::vector<float> values = {m.boxMin.x,       m.boxMin.y,    m.boxMin.z,       m.boxMax.x,
                                         m.boxMax.y,       m.boxMax.z,    m.sphereCentre.x, m.sphereCentre.y,
                                         m.sphereCentre.z, m.sphereRadius};
            std::string actual;
            for (auto f : values)
                actual += (actual.empty() ? "" : " ") + H(f);
            check(actual, Join(w));
        } else if (tag == "sphere") {
            const auto& s = boneModel.spheres[std::stoi(w[1])];
            std::string actual = H(s.centre.x) + " " + H(s.centre.y) + " " + H(s.centre.z) + " " + H(s.radius) + " " +
                                 std::to_string(s.surface.material) + " " + std::to_string(s.surface.flag) + " " +
                                 std::to_string(s.surface.brightness) + " " + std::to_string(s.surface.light);
            check(actual, Join(w, 2));
        } else if (tag == "stats")
            check(H(sa::FightSpeedModifier(F(w[1]), F(w[2]))) + " " + H(sa::FightDamageModifier(F(w[1]), F(w[2]))),
                  w[3] + " " + w[4]);
        else if (tag == "soundplan") {
            int randomCalls = 0;
            const int event = std::stoi(w[2]), selector = std::stoi(w[3]);
            const auto sounds =
                sa::FightSounds(std::stoi(w[1]), event, selector != 0, selector, 0, 0, [&](int a, int b) {
                    ++randomCalls;
                    return w[4] == "1" ? b : a;
                });
            check(std::to_string(sounds.size()) + " " + std::to_string(randomCalls), w[5] + " " + w[6]);
            for (std::size_t i = 0; i < sounds.size() && i + 7 < w.size(); ++i) {
                const auto& s = sounds[i];
                check(std::to_string(s.bankSlot) + "," + std::to_string(s.soundId) + "," + H(s.volume) + "," +
                          H(s.speed) + "," + H(s.speedVariance),
                      w[i + 7]);
            }
        } else if (tag == "combo") {
            static_assert(sizeof(sa::MeleeCombo) == 136);
            unsigned char bytes[136];
            for (int i = 0; i < 136; ++i)
                bytes[i] = static_cast<unsigned char>(std::stoul(w[i + 2], nullptr, 16));
            std::memcpy(&data.combos[std::stoi(w[1])], bytes, 136);
        } else if (tag == "scene") {
            ++scenes;
            task.reset();
            clump.associations.clear();
            Init(clump);
            anims.CreateAnimAssocGroups();
            physics = sa::PedPhysicsState{};
            physics.pedType = 0;
            physics.moveState = 1;
            ped.swimmingMoveState = 1;
            ped.moveX = ped.moveY = ped.moveBlendRatio = 0;
            ped.fightingStyle = static_cast<std::uint8_t>(std::stoi(w[2]));
            slots = sa::PedWeapons{};
            slots.Active().type = std::stoi(w[3]);
            weapons.Get(slots.Active().type)->baseCombo = ped.fightingStyle;
            // The command the task starts with (12: the enter button while targeting, bug 256)
            // and whether a ped stands in reach; older fixtures name neither.
            const int first = w.size() > 4 ? std::stoi(w[4]) : 11;
            const bool hasTarget = w.size() > 5 ? std::stoi(w[5]) != 0 : std::stoi(w[1]) != 0;
            task = std::make_unique<sa::FightTask>(nullptr, first, 2000);
            data.levels[0] = {0, .75f, 0};
            hitModel = {};
            hitModel.sphereRadius = 1.5f;
            hitModel.boxMin = {-2, -2, -2};
            hitModel.boxMax = {2, 2, 2};
            hitModel.spheres.push_back({{0, .75f, 0}, .2f, {62, 3, 0, 255}});
            victim = {};
            victim.id = 1;
            victim.matrix.position = {0, .75f, 0};
            victim.collision = &hitModel;
            victim.collisionSpheresInWorldSpace = true;
            in.nearbyPeds = hasTarget ? std::span<sa::FightEntity>(&victim, 1) : std::span<sa::FightEntity>{};
        } else if (tag == "op") {
            expectedAssociations = 0;
            operation = text;
            ++operations;
            host.calls.clear();
            result = 0;
            if (w[1] == "process")
                result = task->ProcessPed(ped, in, host);
            else if (w[1] == "control")
                result = task->ControlFight(nullptr, static_cast<std::uint8_t>(std::stoi(w[2])));
            else if (w[1] == "update")
                clump.Update(.02f, true);
            else if (w[1] == "strikecar") {
                sa::FightEntity car;
                car.id = 1;
                car.type = 2;
                car.mass = 2000;
                car.collision = &hitModel;
                auto old = in.nearbyPeds;
                in.nearbyPeds = {};
                in.nearbyVehicles = std::span<sa::FightEntity>(&car, 1);
                task->FightStrike(ped, in, host, {0, .75f, 0});
                in.nearbyPeds = old;
                in.nearbyVehicles = {};
            } else if (w[1] == "object") {
                sa::FightEntity object;
                object.id = 1;
                object.type = 4;
                object.staticObject = true;
                object.disableCollisionForce = std::stoi(w[2]) != 0;
                task->FightHitObj(ped, in, host, object, {0, .75f, 0}, {0, 0, 1}, 3, 62);
            } else if (w[1] == "car") {
                sa::FightEntity car;
                car.id = 1;
                car.type = 2;
                car.mass = 2000;
                task->FightHitCar(ped, in, host, car, {0, .75f, 0}, {0, 0, 1}, 3, 60);
            } else if (w[1] == "strike")
                task->FightStrike(ped, in, host, {0, .75f, 0});
            else if (w[1] == "hitfront") {
                sa::FightEntity target;
                target.id = 1;
                target.matrix.position = {0, .75f, 0};
                target.currentRotation = 3.1415927410125732f;
                task->comboSet = static_cast<std::int8_t>(std::stoi(w[3]));
                task->currentMove = static_cast<std::int8_t>(std::stoi(w[2]));
                result = task->FightHitPed(ped, in, host, target, {0, .75f, 0}, {0, 0, 1}, 3);
            } else if (w[1] == "hit") {
                sa::FightEntity victim;
                victim.id = 1;
                victim.matrix.position = {0, .75f, 0};
                result = task->FightHitPed(ped, in, host, victim, {0, .75f, 0}, {0, 0, 1}, 3);
            } else if (w[1] == "start") {
                task->nextCommand = static_cast<std::int8_t>(std::stoi(w[2]));
                task->StartAnim(ped, in, host, std::stoi(w[3]));
            } else if (w[1] == "abort")
                result = task->MakeAbortable(ped, in, host, std::stoi(w[2]));
        } else if (tag == "state") {
            const auto ref = [&](sa::AnimBlendAssociation* a) {
                int i = 0;
                for (auto& x : clump.associations) {
                    if (&x == a)
                        return i;
                    ++i;
                }
                return -1;
            };
            std::ostringstream s;
            s << task->finished << ' ' << task->inControl << ' ' << task->animsReferenced << ' '
              << task->requiredAnimGroup << ' ' << task->idlePeriod << ' ' << task->idleCounter << ' '
              << int(task->continueStrike) << ' ' << int(task->chainCounter) << ' ' << int(task->comboSet) << ' '
              << int(task->currentMove) << ' ' << int(task->nextCommand) << ' ' << int(task->lastCommand) << ' '
              << ref(task->anim) << ' ' << ref(task->idleAnim) << ' ' << result;
            check(s.str(), Join(w));
        } else if (tag == "ped") {
            std::ostringstream s;
            s << physics.moveState << ' ' << ped.swimmingMoveState << ' ' << H(ped.moveX) << ' ' << H(ped.moveY) << ' '
              << H(ped.moveBlendRatio);
            check(s.str(), Join(w));
        } else if (tag == "as") {
            ++expectedAssociations;
            int i = std::stoi(w[1]);
            auto a = clump.associations.begin();
            while (i-- && a != clump.associations.end())
                ++a;
            if (a == clump.associations.end()) {
                check("missing", text);
                continue;
            }
            std::ostringstream s;
            s << w[1] << ' ' << a->animId << ' ' << a->groupId << ' ' << a->flags << ' ' << H(a->blendAmount) << ' '
              << H(a->blendDelta) << ' ' << H(a->currentTime) << ' ' << H(a->speed) << ' ' << H(a->timeStep) << ' '
              << int(a->callbackType) << ' ' << (a->callback ? "fight" : "none");
            check(s.str(), Join(w));
        } else if (tag == "end") {
            check(std::to_string(clump.associations.size()), std::to_string(expectedAssociations));
        } else if (tag == "complete")
            complete = std::stoi(w[1]) == scenes;
        else if (tag == "calls")
            check(host.calls.empty() ? "-" : host.calls, Join(w));
    }
    if (!complete || scenes < 7) {
        std::cerr << "incomplete fixture\n";
        ++failures;
    }
    std::cout << operations << " fight operations, " << failures << " differences\n";
    return failures ? 1 : 0;
}
