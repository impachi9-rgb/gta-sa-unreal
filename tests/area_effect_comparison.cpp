// Compares the port of CShotInfo, CWeapon::FireAreaEffect, ExtinguishPointWithWater and the thrown
// CWeapon::FireProjectile with the executable's results (tools/prepare_area_effect_oracle.py).
// Without a fixture argument the test only checks that it runs.
#include "Fire.h"
#include "ShotInfo.h"
#include "ThrowProjectile.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

std::uint32_t H(const std::string& s) { return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16)); }
float F(const std::string& s) { return std::bit_cast<float>(H(s)); }
std::string X(std::uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}
std::string XF(float v) { return X(std::bit_cast<std::uint32_t>(v)); }

std::vector<std::string> Split(const std::string& line, char by = ' ') {
    std::vector<std::string> out;
    std::string item;
    std::istringstream in(line);
    while (std::getline(in, item, by)) {
        if (!item.empty()) {
            out.push_back(item);
        }
    }
    return out;
}

struct Cursor {
    const std::vector<std::string>& t;
    std::size_t i;
    const std::string& Next() { return t.at(i++); }
    sa::Vector3 V() {
        const float x = F(Next()), y = F(Next()), z = F(Next());
        return {x, y, z};
    }
};

int failures = 0;
int checked = 0;
void Fail(const std::string& what, const std::string& expected, const std::string& got) {
    if (++failures <= 20) {
        std::printf("MISMATCH %s\n  exe : %s\n  port: %s\n", what.c_str(), expected.c_str(), got.c_str());
    }
}

void Row(sa::WeaponInfoTable& table, Cursor& c) {
    const std::int32_t type = static_cast<std::int32_t>(H(c.Next()));
    sa::WeaponInfo& info = *table.Get(type);
    info.flags = H(c.Next());
    info.damage = static_cast<std::uint16_t>(H(c.Next()));
    info.speed = F(c.Next());
    info.radius = F(c.Next());
    info.lifespan = F(c.Next());
    info.spread = F(c.Next());
    info.weaponRange = F(c.Next());
}

std::string Id(std::int32_t id) { return id == -1 ? "n" : std::to_string(id); }

struct Ped {
    sa::ShotPed ped;
    bool valid{};
};

// The shot world: answers from the scene and the exe's records, and records the port's calls.
class World final : public sa::AreaShotWorld {
public:
    std::deque<std::int32_t> rands;
    std::vector<std::vector<std::string>> expected; // the exe's events of this operation
    std::vector<std::string> events;                // the port's, same format
    std::array<std::int32_t, 16> nearby{};
    std::map<std::int32_t, Ped> peds;
    sa::Vector3 centre{};
    bool creatorValid{true};
    bool randUnderflow{};

    std::int32_t Rand() override {
        if (rands.empty()) {
            randUnderflow = true;
            return 0;
        }
        const std::int32_t v = rands.front();
        rands.pop_front();
        return v;
    }
    bool IsPed(std::int32_t e) override { return e == 1 || e >= 10; }
    bool IsValidPed(std::int32_t e) override { return e == 1 ? creatorValid : peds.count(e) && peds[e].valid; }
    std::array<std::int32_t, 16> NearbyPeds(std::int32_t) override { return nearby; }
    bool ReadPed(std::int32_t p, sa::ShotPed& out) override {
        auto it = peds.find(p);
        if (it == peds.end() || !it->second.valid) {
            return false;
        }
        out = it->second.ped;
        return true;
    }
    sa::Vector3 Position(std::int32_t) override { return centre; }
    const std::vector<std::string>* Expect(const char* kind) {
        for (const auto& e : expected) {
            if (e[0] == kind && used.insert(&e).second) {
                return &e;
            }
        }
        return nullptr;
    }
    std::int32_t LocalDirection(std::int32_t ped, float x, float y) override {
        const auto* e = Expect("dir");
        const std::int32_t value = e ? static_cast<std::int32_t>(H((*e)[4])) : 0;
        events.push_back("dir," + Id(ped) + "," + XF(x) + "," + XF(y) + "," + X(static_cast<std::uint32_t>(value)));
        return value;
    }
    void GenerateDamageEvent(std::int32_t victim, std::int32_t creator, std::int32_t weapon, std::int32_t damage,
                             std::int32_t piece, std::int32_t direction) override {
        events.push_back("dmg," + Id(victim) + "," + Id(creator) + "," + X(static_cast<std::uint32_t>(weapon)) + "," +
                         X(static_cast<std::uint32_t>(damage)) + "," + X(static_cast<std::uint32_t>(piece)) + "," +
                         X(static_cast<std::uint32_t>(direction)));
    }
    void StartFireOnPed(std::int32_t ped, std::int32_t creator) override {
        events.push_back("fire," + Id(ped) + "," + Id(creator) + ",3f4ccccd,1,1b58,64");
    }
    std::int32_t SprayPaintWorld(const sa::Vector3& p, sa::Vector3& normal, float radius) override {
        const auto* e = Expect("spray");
        std::int32_t value = 0;
        std::string tail = ",0,0,0,0";
        if (e) {
            value = static_cast<std::int32_t>(H((*e)[6]));
            normal = {F((*e)[7]), F((*e)[8]), F((*e)[9])};
            tail = "," + (*e)[6] + "," + (*e)[7] + "," + (*e)[8] + "," + (*e)[9];
        }
        events.push_back("spray," + XF(p.x) + "," + XF(p.y) + "," + XF(p.z) + "," + XF(radius) + ",1" + tail);
        return value;
    }
    bool ExtinguishPointWithWater(const sa::Vector3& p, float radius, float strength) override {
        const auto* e = Expect("ext");
        const bool value = e && H((*e)[6]) != 0;
        events.push_back("ext," + XF(p.x) + "," + XF(p.y) + "," + XF(p.z) + "," + XF(radius) + "," + XF(strength) + "," +
                         (value ? "1" : "0"));
        return value;
    }
    void SetCarsOnFire(const sa::Vector3& p, float r, std::int32_t creator) override {
        events.push_back("cars," + XF(p.x) + "," + XF(p.y) + "," + XF(p.z) + "," + XF(r) + "," + Id(creator));
    }
    void SetWorldOnFire(const sa::Vector3& p, float r, std::int32_t creator) override {
        events.push_back("world," + XF(p.x) + "," + XF(p.y) + "," + XF(p.z) + "," + XF(r) + "," + Id(creator));
    }
    void FrontendAudio(std::int32_t event) override { events.push_back("audio," + X(static_cast<std::uint32_t>(event)) + ",0,3f800000"); }
    bool TryToStartCreepingFire(const sa::Vector3&) override { return creepOk; }
    bool creepOk{};
    std::set<const std::vector<std::string>*> used;
};

std::string Pool(const sa::ShotInfos& shots) {
    std::string out;
    int count = 0;
    for (std::size_t i = 0; i < shots.shots.size(); ++i) {
        const sa::ShotInfo& s = shots.shots[i];
        if (!s.exist && s.weaponType == 22) {
            continue;
        }
        ++count;
        out += " " + std::to_string(i) + ":" + X(static_cast<std::uint32_t>(s.weaponType)) + ":" + XF(s.startPosition.x) +
               ":" + XF(s.startPosition.y) + ":" + XF(s.startPosition.z) + ":" + XF(s.areaAffected.x) + ":" +
               XF(s.areaAffected.y) + ":" + XF(s.areaAffected.z) + ":" + XF(s.radius) + ":" + Id(s.creator) + ":" +
               XF(s.destroyTime) + ":" + X(static_cast<std::uint32_t>(s.exist) | (static_cast<std::uint32_t>(s.executed) << 8));
    }
    return std::to_string(count) + out;
}

struct ShotRun {
    sa::WeaponInfoTable table;
    sa::ShotInfos shots;
    World world;
};

void Scene(ShotRun& run, const std::vector<std::string>& t) {
    run = ShotRun{};
    Cursor c{t, 2};
    const int rows = std::stoi(c.Next());
    for (int r = 0; r < rows; ++r) {
        Row(run.table, c);
    }
    run.world.centre = c.V();
    run.world.creatorValid = c.Next() == "1";
    for (int slot = 0; slot < 16; ++slot) {
        const std::string& entry = c.Next();
        if (entry == "-") {
            run.world.nearby[static_cast<std::size_t>(slot)] = -1;
            continue;
        }
        const auto f = Split(entry, ',');
        const std::int32_t id = std::stoi(f[0]);
        Ped p;
        p.ped.position = {F(f[1]), F(f[2]), F(f[3])};
        p.ped.inVehicle = f[4] == "1";
        p.ped.physicalFlags = f[5] == "1" ? 0x80000u : 0u;
        p.valid = f[6] == "1";
        p.ped.inControl = f[7] == "1";
        run.world.peds[id] = p;
        run.world.nearby[static_cast<std::size_t>(slot)] = id;
    }
    run.world.playerPed = c.Next() == "1" ? 1 : -1;
}

void ShotOp(ShotRun& run, const std::vector<std::string>& t, int lineNo) {
    Cursor c{t, 1};
    World& w = run.world;
    w.timeInMilliseconds = H(c.Next());
    w.frameCounter = H(c.Next());
    w.timeStep = F(c.Next());
    std::string okExe, okPort;
    sa::Vector3 start{}, end{};
    std::int32_t creator = -1, type = 0;
    if (t[0] == "A") {
        const std::string& who = c.Next();
        creator = who == "n" ? -1 : std::stoi(who);
        type = static_cast<std::int32_t>(H(c.Next()));
        start = c.V();
        end = c.V();
        okExe = c.Next();
    }
    if (c.Next() != "R") {
        throw std::runtime_error("bad line");
    }
    const int nr = std::stoi(c.Next());
    w.rands.clear();
    w.randUnderflow = false;
    for (int i = 0; i < nr; ++i) {
        w.rands.push_back(static_cast<std::int32_t>(H(c.Next())));
    }
    c.Next(); // E
    const int ne = std::stoi(c.Next());
    w.expected.clear();
    w.used.clear();
    std::vector<std::string> expectedEvents;
    for (int i = 0; i < ne; ++i) {
        expectedEvents.push_back(c.Next());
        w.expected.push_back(Split(expectedEvents.back(), ','));
    }
    c.Next(); // P
    std::string expectedPool = c.Next();
    while (c.i < t.size()) {
        expectedPool += " " + c.Next();
    }
    w.events.clear();
    if (t[0] == "A") {
        const bool ok = run.shots.AddShot(creator, type, *run.table.Get(type), start, end, w);
        okPort = ok ? "1" : "0";
    } else {
        run.shots.Update(run.table, w);
    }
    const std::string where = "line " + std::to_string(lineNo) + " " + t[0];
    ++checked;
    if (okExe != okPort) {
        Fail(where + " result", okExe, okPort);
    }
    if (!w.rands.empty() || w.randUnderflow) {
        Fail(where + " rand count", std::to_string(nr), w.randUnderflow ? "more" : "fewer");
    }
    std::string a, b;
    for (const auto& e : expectedEvents) a += e + " ";
    for (const auto& e : w.events) b += e + " ";
    if (a != b) {
        Fail(where + " events", a, b);
    }
    const std::string pool = Pool(run.shots);
    if (pool != expectedPool) {
        Fail(where + " pool", expectedPool, pool);
    }
}

void LineCase(const std::vector<std::string>& t, int lineNo) {
    Cursor c{t, 2};
    sa::WeaponInfoTable table;
    const std::int32_t type = static_cast<std::int32_t>(H(t[2]));
    Row(table, c);
    sa::AreaEffectFirer firer;
    firer.id = 1;
    firer.isPed = c.Next() == "1";
    firer.hasMatrix = c.Next() == "1";
    firer.forward = c.V();
    firer.position = c.V();
    firer.placementHeading = F(c.Next());
    firer.hasPlayerData = c.Next() == "1";
    firer.lookPitch = F(c.Next());
    firer.isPlayerPed = c.Next() == "1";
    firer.using3rdPersonMouseCam = c.Next() == "1";
    firer.cameraSource = c.V();
    firer.cameraTarget = c.V();
    const std::string kind = c.Next();
    const sa::Vector3 tpos = c.V();
    const sa::Vector3 bone = c.V();
    const sa::Vector3 muzzle = c.V();
    World w;
    w.creepOk = c.Next() == "1";
    firer.hasTargetPosition = kind == "pos";
    firer.targetPosition = tpos;
    firer.hasTargetEntity = kind == "ped" || kind == "obj";
    firer.targetEntityPoint = kind == "ped" ? bone : tpos;
    c.Next(); // R
    const int nr = std::stoi(c.Next());
    for (int i = 0; i < nr; ++i) {
        w.rands.push_back(static_cast<std::int32_t>(H(c.Next())));
    }
    c.Next(); // O
    std::string exe;
    for (int i = 0; i < 13; ++i) exe += c.Next() + " ";
    sa::AreaEffectResult r;
    sa::AreaEffectLine(*table.Get(type), firer, muzzle, r.end, r.direction);
    r.start = muzzle;
    sa::AreaEffectCreepingFire(type, muzzle, r, w);
    std::string port = X(static_cast<std::uint32_t>(type)) + " " + XF(muzzle.x) + " " + XF(muzzle.y) + " " + XF(muzzle.z) +
                       " " + XF(r.end.x) + " " + XF(r.end.y) + " " + XF(r.end.z) + " " + XF(muzzle.x) + " " + XF(muzzle.y) +
                       " " + XF(muzzle.z) + " " + XF(r.direction.x) + " " + XF(r.direction.y) + " " + XF(r.direction.z) + " ";
    std::string creepExe = c.Next();
    if (creepExe == "C") {
        creepExe.clear();
        for (int i = 0; i < 7; ++i) creepExe += c.Next() + " ";
    }
    std::string creepPort = "-";
    if (r.creepingFireTried) {
        creepPort = XF(r.creepingFirePosition.x) + " " + XF(r.creepingFirePosition.y) + " " +
                    XF(r.creepingFirePosition.z) + " 0 1 0 40133333 ";
    }
    std::string statExe = c.Next();
    if (statExe == "T") {
        statExe = c.Next();
        statExe += " " + c.Next();
    }
    const std::string statPort = r.creepingFireStarted ? "d8 3f800000" : "-";
    ++checked;
    const std::string where = "line " + std::to_string(lineNo) + " L";
    if (exe != port) Fail(where + " shot/effect", exe, port);
    if (creepExe != creepPort) Fail(where + " creeping fire", creepExe, creepPort);
    if (statExe != statPort) Fail(where + " stat", statExe, statPort);
    if (!w.rands.empty() || w.randUnderflow) Fail(where + " rand count", std::to_string(nr), "different");
}

class ExtWorld final : public sa::FireWorld {
public:
    std::deque<std::int32_t> rands;
    std::vector<std::string> fx;
    std::int32_t Rand() override {
        if (rands.empty()) return 0;
        const std::int32_t v = rands.front();
        rands.pop_front();
        return v;
    }
    bool Read(std::int32_t, sa::FireEntity&) override { return false; }
    void SetEntityFire(std::int32_t, std::int32_t) override {}
    bool CreateFx(std::int32_t fire, std::int32_t, const sa::Vector3&) override {
        fx.push_back("fx," + std::to_string(fire));
        return false;
    }
};

void ExtCase(const std::vector<std::string>& t, int lineNo) {
    Cursor c{t, 2};
    ExtWorld w;
    w.timeStep = F(c.Next());
    const sa::Vector3 point = c.V();
    const float radius = F(c.Next());
    const float power = F(c.Next());
    sa::FireManager fm;
    fm.Init();
    for (int i = 0; i < 60; ++i) {
        const auto f = Split(c.Next(), ':');
        sa::Fire& fire = fm.fires[static_cast<std::size_t>(i)];
        fire.flags = static_cast<std::uint8_t>(H(f[0]));
        fire.position = {F(f[1]), F(f[2]), F(f[3])};
        fire.strength = F(f[4]);
        fire.timeToBurn = H(f[5]);
        fire.fx = false;
        fire.entityOnFire = -1;
    }
    c.Next(); // R
    const int nr = std::stoi(c.Next());
    for (int i = 0; i < nr; ++i) w.rands.push_back(static_cast<std::int32_t>(H(c.Next())));
    c.Next(); // E
    const int ne = std::stoi(c.Next());
    std::string particlesExe, fxExe;
    for (int i = 0; i < ne; ++i) {
        const std::string& e = c.Next();
        (e[0] == 'p' ? particlesExe : fxExe) += e + " ";
    }
    const std::string resultExe = c.Next();
    std::string afterExe;
    for (int i = 0; i < 60; ++i) afterExe += c.Next() + " ";
    std::vector<sa::Vector3> steam;
    const bool result = fm.ExtinguishPointWithWater(point, radius, power, w, &steam);
    std::string particlesPort, fxPort, afterPort;
    for (const sa::Vector3& p : steam) {
        const std::string one = "p," + XF(p.x) + "," + XF(p.y) + "," + XF(p.z) + " ";
        particlesPort += one + one;
    }
    for (const auto& e : w.fx) fxPort += e + " ";
    for (const sa::Fire& f : fm.fires) afterPort += X(f.flags) + ":" + X(f.timeToBurn) + ":" + XF(f.strength) + " ";
    ++checked;
    const std::string where = "line " + std::to_string(lineNo) + " X";
    if (resultExe != (result ? "1" : "0")) Fail(where + " result", resultExe, result ? "1" : "0");
    if (particlesExe != particlesPort) Fail(where + " steam", particlesExe, particlesPort);
    if (fxExe != fxPort) Fail(where + " fx", fxExe, fxPort);
    if (afterExe != afterPort) Fail(where + " fires", afterExe, afterPort);
    if (!w.rands.empty()) Fail(where + " rand count", std::to_string(nr), "fewer");
}

class ThrowWorld final : public sa::ThrownFireWorld {
public:
    bool clear{}, hit{};
    std::string sphere = "-";
    bool LineOfSightClear(const sa::Vector3&, const sa::Vector3&) override { return clear; }
    bool SphereHitsPed(const sa::Vector3& p, float r) override {
        sphere = "S " + XF(p.x) + " " + XF(p.y) + " " + XF(p.z) + " " + XF(r);
        return hit;
    }
};

void ThrowCase(const std::vector<std::string>& t, int lineNo) {
    Cursor c{t, 2};
    const std::int32_t type = static_cast<std::int32_t>(H(c.Next()));
    const sa::Vector3 forward = c.V();
    const sa::Vector3 position = c.V();
    sa::Vector3 origin = c.V();
    const float force = F(c.Next());
    ThrowWorld w;
    w.clear = c.Next() == "1";
    w.hit = c.Next() == "1";
    std::string exe;
    while (c.i < t.size()) exe += c.Next() + " ";
    const sa::ThrownFireResult r = sa::FireThrownProjectile(type, position, forward, origin, force, w);
    std::string port = XF(origin.x) + " " + XF(origin.y) + " " + XF(origin.z) + " " + XF(r.lineFrom.x) + " " +
                       XF(r.lineFrom.y) + " " + XF(r.lineFrom.z) + " " + XF(r.lineTo.x) + " " + XF(r.lineTo.y) + " " +
                       XF(r.lineTo.z) + " " + w.sphere + " ";
    if (r.kind == sa::ThrownFireResult::Kind::Added) {
        port += "A " + X(static_cast<std::uint32_t>(type)) + " " + XF(r.position.x) + " " + XF(r.position.y) + " " +
                XF(r.position.z) + " " + XF(r.force) + " ";
    } else if (r.kind == sa::ThrownFireResult::Kind::RemoveNotAdd) {
        port += "N " + X(static_cast<std::uint32_t>(type)) + " " + XF(r.position.x) + " " + XF(r.position.y) + " " +
                XF(r.position.z) + " ";
    } else {
        port += "- ";
    }
    ++checked;
    if (exe != port) Fail("line " + std::to_string(lineNo) + " T", exe, port);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("area_effect_comparison: no fixture, nothing compared\n");
        return 0;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::printf("cannot open %s\n", argv[1]);
        return 1;
    }
    std::string line;
    int lineNo = 0;
    ShotRun run;
    std::map<char, int> counts;
    while (std::getline(in, line)) {
        ++lineNo;
        const auto t = Split(line);
        if (t.empty()) continue;
        ++counts[t[0][0]];
        switch (t[0][0]) {
        case 'S': Scene(run, t); break;
        case 'A': case 'U': ShotOp(run, t, lineNo); break;
        case 'L': LineCase(t, lineNo); break;
        case 'X': ExtCase(t, lineNo); break;
        case 'T': ThrowCase(t, lineNo); break;
        default: break;
        }
    }
    std::printf("area_effect_comparison: %d checks (%d sequences, %d AddShot, %d Update, %d FireAreaEffect, %d "
                "ExtinguishPointWithWater, %d FireProjectile), %d mismatches\n",
                checked, counts['S'], counts['A'], counts['U'], counts['L'], counts['X'], counts['T'], failures);
    return failures == 0 ? 0 : 1;
}
