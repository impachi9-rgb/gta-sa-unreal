// Behaviour of CTaskSimpleGangDriveBy (GangDriveBy: passengers, AI and script peds, the player
// with the Driveby cheat) from the gta_sa.exe 1.0 US disassembly. With weapon.dat and a fixture
// from tools/prepare_gang_drive_by_oracle.py every scene of SetupStaticAnimForNPC,
// SetupStaticAnimForPlayer, FireGun and ProcessAiming is replayed and compared bit for bit.
#include "AnimManager.h"
#include "GangDriveBy.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::string ReadFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) { parts.push_back(part); }
    return parts;
}

float Bits(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }

std::string Hex(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}
std::string Hex(const sa::Vector3& v) { return Hex(v.x) + "," + Hex(v.y) + "," + Hex(v.z); }

sa::Vector3 Vec(const std::string& text) {
    const auto f = Split(text, ',');
    return {Bits(f[0]), Bits(f[1]), Bits(f[2])};
}

std::string Join(const std::vector<std::string>& calls) {
    if (calls.empty()) { return "-"; }
    std::string out;
    for (const std::string& c : calls) { out += (out.empty() ? "" : "|") + c; }
    return out;
}

namespace gd = sa::gang_drive_by;

// The calls as the oracle records them, and the state the hooks change.
class Hooks : public sa::GangDriveByHooks {
public:
    bool AnimBlockLoaded(std::int32_t) override { return loaded; }
    void RequestAnimBlock(std::int32_t group) override { calls.push_back("request:" + std::to_string(group)); }
    void AddAnimBlockRef(std::int32_t group) override { calls.push_back("addref:" + std::to_string(group)); }
    void RemoveAnimBlockRef(std::int32_t group) override { calls.push_back("removeref:" + std::to_string(group)); }
    sa::AnimAssociationState* FindAssociation(std::int32_t id) override {
        return id >= 0 && present && id == assocId ? &assoc : nullptr;
    }
    sa::AnimAssociationState* BlendAnimation(std::int32_t group, std::int32_t id, float delta) override {
        calls.push_back("blend:" + std::to_string(group) + ":" + std::to_string(id) + ":" + Hex(delta));
        present = true;
        assocId = id;
        assoc = blended;
        return &assoc;
    }
    void SetCurrentTime(sa::AnimAssociationState& a, float time) override {
        a.currentTime = time;
        calls.push_back("time:" + Hex(time));
    }
    std::int32_t Rand() override { return rands.empty() ? 0 : rands[used++ % rands.size()]; }
    bool LineOfSightClear(const sa::Vector3& from, const sa::Vector3& to) override {
        calls.push_back("los:" + Hex(from) + ":" + Hex(to));
        return los;
    }
    void SetWindowOpenFlag(std::int32_t door) override { calls.push_back("window:" + std::to_string(door)); }
    void AddWeaponModel(std::int32_t model) override { calls.push_back("model:" + std::to_string(model)); }
    void SetPlayerWeaponCameraMode() override { calls.push_back("mode:55"); }
    void SetFreeAiming() override { pflags |= 8; }
    void SetCanDoDriveBy(bool value) override { canDriveBy = value; }
    void SetTestForShotInVehicle() override { calls.push_back("shotinvehicle"); }
    void SetBikeFixLeftHand() override { calls.push_back("lefthand"); }
    void UpdateWeapon() override { calls.push_back("update"); }
    void Say(std::int16_t context) override { calls.push_back("say:" + std::to_string(context)); }
    void PedIkFlags(std::uint32_t clear, std::uint32_t set) override { pik = (pik & ~clear) | set; }
    void PointGunInDirection(float heading, float pitch, bool flag, float blend) override {
        calls.push_back("point:" + Hex(heading) + ":" + Hex(pitch) + ":" + (flag ? "1" : "0") + ":" + Hex(blend));
    }
    sa::Vector3 BonePosition(std::int32_t bone) override {
        calls.push_back("bone:0:" + std::to_string(bone));
        return bonePoint;
    }
    sa::Vector3 TargetBonePosition(std::int32_t bone) override {
        calls.push_back("bone:1:" + std::to_string(bone));
        return spine;
    }
    sa::Vector3 RightHandPoint(const sa::Vector3& o) override {
        // RwV3dTransformPoints in single precision, as the oracle substitutes it.
        const sa::Matrix& m = hand;
        return {((o.x * m.right.x + o.y * m.forward.x) + o.z * m.up.x) + m.position.x,
                ((o.x * m.right.y + o.y * m.forward.y) + o.z * m.up.y) + m.position.y,
                ((o.x * m.right.z + o.y * m.forward.z) + o.z * m.up.z) + m.position.z};
    }
    void ResetAttackButtonCounter() override { counter = 0.f; }
    void Fire(const sa::Vector3& muzzle, const sa::Vector3& origin, std::int32_t target,
              const sa::Vector3* targetPos) override {
        calls.push_back("fire:" + Hex(muzzle) + ":" + Hex(muzzle) + ":" + (target >= 0 ? "1" : "0") + ":" +
                        (targetPos ? Hex(*targetPos) : std::string("-")) + ":" + Hex(origin));
    }
    void GunFlash(std::int32_t time) override { calls.push_back("flash:" + std::to_string(time)); }

    std::vector<std::string> calls;
    bool loaded{true};
    bool present{};
    std::int32_t assocId{-1};
    sa::AnimAssociationState assoc{}, blended{};
    std::vector<std::int32_t> rands;
    std::size_t used{};
    bool los{true};
    std::uint32_t pik{}, pflags{};
    bool canDriveBy{true};
    float counter{};
    sa::Vector3 bonePoint{}, spine{};
    sa::Matrix hand{};
};

// The replay of one oracle scene; returns its outputs as the fixture writes them.
std::vector<std::string> RunScene(const sa::WeaponInfoTable& table, const std::map<std::string, std::string>& s) {
    const auto I = [&](const char* key) { return std::stoi(s.at(key)); };
    const auto F = [&](const char* key) { return Bits(s.at(key)); };
    const auto V = [&](const char* key) { return Vec(s.at(key)); };
    const std::string op = s.at("op");
    const std::int32_t anim = I("anim");
    sa::GangDriveByTask task;
    task.seatRhs = I("seatRhs") != 0;
    task.reachedAbortRange = I("reached") != 0;
    task.nextCommand = 1;
    task.style = static_cast<sa::DriveByStyle>(static_cast<std::int8_t>(I("style")));
    task.fakeShootDirn = static_cast<std::int8_t>(I("fake"));
    task.losCheckTime = static_cast<std::uint32_t>(std::stoul(s.at("losTime")));
    task.losBlocked = I("losBlocked") != 0;
    task.abortRange = F("abort");
    task.requiredAnimId = anim;
    task.requiredAnimGroup = gd::GroupDriveBys;
    task.target = I("target") ? 1 : -1;
    task.coords = V("coords");
    Hooks hooks;
    if (I("assoc")) {
        task.assocAnimId = anim != gd::NoAnim ? anim : gd::LhsFwd;
        hooks.present = true;
        hooks.assocId = task.assocAnimId;
    }
    hooks.rands = {I("rand")};
    hooks.los = I("los") != 0;
    hooks.pik = static_cast<std::uint32_t>(I("pikFlags"));
    hooks.counter = F("counter");
    hooks.bonePoint = V("bone");
    hooks.spine = V("targetSpine");
    {
        const auto h = Split(s.at("hand"), ',');
        const auto row = [&](int i) { return sa::Vector3{Bits(h[3 * i]), Bits(h[3 * i + 1]), Bits(h[3 * i + 2])}; };
        hooks.hand = {row(0), row(1), row(2), row(3)};
    }
    sa::GangDriveByPed ped;
    ped.player = I("player") != 0;
    ped.weaponType = I("weapon");
    ped.inVehicle = ped.hasVehicle = true;
    ped.position = V("pos");
    ped.vehicleType = I("bike") ? 9 : 0;
    ped.bikeLeanAngle = F("lean");
    ped.vehicleHasMatrix = I("vmatrix") != 0;
    ped.vehicleMatrix = {V("vright"), V("vforward"), V("vup"), V("vpos")};
    ped.vehicleHeading = F("vheading");
    ped.boundMin = V("bmin");
    ped.boundMax = V("bmax");
    ped.timeInMilliseconds = static_cast<std::uint32_t>(std::stoul(s.at("now")));
    ped.camera.activeMode = static_cast<std::int16_t>(I("camMode"));
    ped.camera.activeFront = V("front");
    ped.camera.activeUp = V("camUp");
    ped.camera.activeSource = V("camSource");
    ped.camera.activeFov = F("fov");
    ped.camera.aspectRatio = F("aspect");
    ped.camera.crosshairMultX = F("multX");
    ped.camera.crosshairMultY = F("multY");
    ped.coopGame = I("coop") != 0;
    ped.target.present = task.target >= 0;
    ped.target.kind = I("targetKind") == 3 ? sa::ShotEntityKind::Ped : sa::ShotEntityKind::Vehicle;
    ped.target.health = F("targetHealth");
    ped.target.matrix = {V("tright"), V("tforward"), V("tup"), V("tpos")};
    const sa::WeaponInfo* info = table.Get(ped.weaponType, 1);
    bool touched = true;
    if (op == "npc") {
        sa::SetupStaticAnimForNPC(task, ped, *info, hooks);
    } else if (op == "player") {
        sa::SetupStaticAnimForPlayer(task, ped, hooks);
    } else if (op == "fire") {
        sa::GangDriveByFireGun(task, ped, *info, hooks);
        touched = false;
    } else {
        sa::GangDriveByProcessAiming(task, ped, hooks);
        touched = false;
    }
    char text[160];
    std::snprintf(text, sizeof text, "task=%d,%d,%d,%d,%x,%u,%d", touched ? task.inRangeToShoot : 90,
                  touched ? task.inWeaponRange : 90, task.reachedAbortRange, task.nextCommand,
                  static_cast<unsigned>(task.requiredAnimId), task.losCheckTime, task.losBlocked);
    char pik[32], pflags[32];
    std::snprintf(pik, sizeof pik, "pik=%x", hooks.pik);
    std::snprintf(pflags, sizeof pflags, "pflags=%x", hooks.pflags);
    return {text, pik, pflags, std::string("canDriveBy=") + (hooks.canDriveBy ? "1" : "0"),
            "counter=" + Hex(hooks.counter), "calls=" + Join(hooks.calls)};
}

void CompareFixture(const sa::WeaponInfoTable& table, const std::string& path) {
    std::ifstream file(path);
    std::string line;
    int scenes = 0, differ = 0;
    while (std::getline(file, line)) {
        if (line.empty()) { continue; }
        std::map<std::string, std::string> s;
        for (const std::string& field : Split(line, ' ')) {
            const auto eq = field.find('=');
            s[field.substr(0, eq)] = field.substr(eq + 1);
        }
        const std::vector<std::string> out = RunScene(table, s);
        for (const std::string& o : out) {
            const auto eq = o.find('=');
            const std::string key = o.substr(0, eq), value = o.substr(eq + 1);
            if (s[key] != value) {
                if (differ < 20) {
                    std::cerr << "scene " << scenes << " (" << s["op"] << ") " << key << ": exe " << s[key] << " port "
                              << value << '\n';
                }
                ++differ;
            }
        }
        ++scenes;
    }
    std::cout << "gang drive-by oracle: " << scenes << " scenes, " << differ << " differences\n";
    Check(scenes > 0, "the fixture has scenes");
    Check(differ == 0, "the port matches the executable on every scene");
}

// ProcessPed's state machine on a script ped in the front passenger seat of a car.
void TestNpcBurst(const sa::WeaponInfoTable& table) {
    const sa::Vector3 point{-10.f, 0.f, 0.f};
    sa::GangDriveByTask task = sa::MakeGangDriveBy(-1, &point, 100.f, 100, sa::DriveByStyle::AiAllDirn, false);
    Check(task.nextCommand == 1 && task.attackTimer == -1 && task.requiredAnimId == gd::NoAnim &&
              task.losBlocked && task.burstShots == -1 && task.fakeShootDirn == -1,
          "the constructor's fields");
    Hooks hooks;
    hooks.rands = {16384};
    sa::GangDriveByPed ped;
    ped.weaponType = 29; // MP5
    ped.inVehicle = ped.hasVehicle = true;
    ped.seat = gd::Seat::FrontPassenger;
    ped.timeInMilliseconds = 10000;
    task.losCheckTime = 1; // the line of sight is due (0 would be set to a random time ahead)
    // Not loaded: the block is requested and nothing is blended.
    hooks.loaded = false;
    Check(!sa::GangDriveByProcessPed(task, ped, table, hooks), "the task goes on while the block streams");
    Check(task.requiredAnimGroup == gd::GroupDriveBys && task.seatRhs, "front passenger: DRIVEBYS, right-hand seat");
    Check(task.requiredAnimId == gd::RhsBwd || task.requiredAnimId == gd::TopRhs || task.requiredAnimId == gd::RhsFwd ||
              task.requiredAnimId == gd::Rhs,
          "a right-hand seat anim is required");
    bool windowOpened = false, shotFlag = false, model = false;
    for (const std::string& c : hooks.calls) {
        windowOpened |= c == "window:8";
        shotFlag |= c == "shotinvehicle";
        model |= c.rfind("model:", 0) == 0;
    }
    Check(windowOpened && shotFlag && model, "window 8 opened, bTestForShotInVehicle, the weapon model added");
    // The target is at the ped's left: x -10 with the car facing +y.
    Check(task.requiredAnimId == gd::TopRhs, "a target on the left from the right-hand seat: over the roof");
    // Loaded: the anim blends in at delta 4.
    hooks.loaded = true;
    hooks.calls.clear();
    task.attackTimer = 0;
    hooks.blended.blendAmount = 0.f;
    hooks.blended.blendDelta = 4.f;
    hooks.blended.totalTime = 1.f;
    sa::GangDriveByProcessPed(task, ped, table, hooks);
    Check(hooks.present && hooks.assocId == gd::TopRhs, "the required anim was blended");
    Check(task.lastCommand == gd::CmdAim && task.nextCommand == gd::CmdBurst,
          "aiming, then a burst as the target is in range");
    // Blended in: the burst starts.
    hooks.assoc.blendAmount = 1.f;
    hooks.assoc.blendDelta = 0.f;
    task.attackTimer = 0;
    sa::GangDriveByProcessPed(task, ped, table, hooks);
    Check((hooks.assoc.flags & gd::AnimPlaying) != 0 && task.lastCommand == gd::CmdBurst && task.burstShots >= 1,
          "the burst plays");
    // The shot frame: FireGun runs once as the anim passes 0.3.
    hooks.calls.clear();
    hooks.assoc.currentTime = 0.31f;
    hooks.assoc.timeStep = 0.02f;
    sa::GangDriveByProcessPed(task, ped, table, hooks);
    int fires = 0;
    for (const std::string& c : hooks.calls) { fires += c.rfind("fire:", 0) == 0; }
    Check(fires == 1, "one shot at the anim's fire frame");
    // An urgent abort puts the gun away and ends the task.
    Check(sa::GangDriveByMakeAbortable(task, ped, *table.Get(29), 1, false, hooks) && task.isFinished,
          "an urgent abort finishes the task");
    Check(sa::GangDriveByProcessPed(task, ped, table, hooks), "a finished task reports done");
    // A non-urgent abort only asks.
    sa::GangDriveByTask other = sa::MakeGangDriveBy(-1, &point, 100.f, 100, sa::DriveByStyle::AiAllDirn, false);
    Check(!sa::GangDriveByMakeAbortable(other, ped, *table.Get(29), 0, false, hooks) &&
              other.nextCommand == gd::CmdAbort,
          "a non-urgent abort sets command 6");
}

// The player with the Driveby cheat: camera mode 55, the fire button, m_bCanDoDriveBy.
void TestPlayer(const sa::WeaponInfoTable& table) {
    sa::GangDriveByTask task = sa::MakeGangDriveBy(-1, nullptr, 100.f, 100, sa::DriveByStyle::AiAllDirn, false);
    Hooks hooks;
    sa::GangDriveByPed ped;
    ped.player = true;
    ped.weaponType = 29;
    ped.inVehicle = ped.hasVehicle = true;
    ped.camera.activeMode = 0x37;
    ped.camera.activeFront = {1.f, 0.f, 0.f}; // looking right of a car facing +y
    ped.padWeapon = true;
    sa::GangDriveByProcessPed(task, ped, table, hooks);
    Check(task.requiredAnimId == gd::TopLhs, "looking right from the driver's seat: over the roof (DRIVEBYTOP_LHS)");
    Check(!hooks.canDriveBy && (hooks.pflags & 8) != 0, "m_bCanDoDriveBy cleared, free aiming set");
    Check(task.nextCommand == gd::CmdFire && task.attackTimer == 0, "the fire button asks for a shot");
    bool mode = false, update = false;
    for (const std::string& c : hooks.calls) {
        mode |= c == "mode:55";
        update |= c == "update";
    }
    Check(mode && update, "camera mode 55 asked, CWeapon::Update ran");
    // Out of the vehicle: urgent abort, m_bCanDoDriveBy back.
    ped.inVehicle = false;
    Check(sa::GangDriveByProcessPed(task, ped, table, hooks) && task.isFinished && hooks.canDriveBy,
          "leaving the car ends the task and gives the driver's drive-by back");
    // Other weapons: the task ends at once.
    sa::GangDriveByTask rifle = sa::MakeGangDriveBy(-1, nullptr, 100.f, 100, sa::DriveByStyle::AiAllDirn, false);
    ped.inVehicle = true;
    ped.weaponType = 35; // rocket launcher, a projectile
    Check(sa::GangDriveByProcessPed(rifle, ped, table, hooks), "a projectile weapon ends the task");
}

void TestHelpers() {
    Check(sa::CanPedLeanOut(13, 0, true) && !sa::CanPedLeanOut(13, 0, false), "anim group 13: only the front seats");
    Check(!sa::CanPedLeanOut(15, 0, true), "anim groups 14..18: nobody");
    Check(!sa::CanPedLeanOut(0, 3, true) && !sa::CanPedLeanOut(0, 5, true) && sa::CanPedLeanOut(0, 9, true),
          "helis and boats never, bikes yes");
    Check(sa::GangDriveByStepMs(1.6666666f) == 33 && sa::GangDriveByStepMs(1.0f) == 20, "the step in milliseconds");
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: gang_drive_by_behavior <weapon.dat> [fixture]\n";
        return 2;
    }
    sa::WeaponInfoTable table;
    sa::AnimManager anims;
    table.LoadWeaponData(ReadFile(argv[1]), anims);
    TestHelpers();
    TestNpcBurst(table);
    TestPlayer(table);
    if (argc > 2) {
        CompareFixture(table, argv[2]);
    }
    if (failures) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "gang drive-by: all checks passed\n";
    return 0;
}
