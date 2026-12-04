#include "Explosion.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// Explosions (Explosion.h) from the gta_sa.exe 1.0 US disassembly. With a fixture from
// tools/prepare_explosion_oracle.py the test replays the executable's cases bit for bit: the
// sixteen explosions, the entity TriggerExplosionSectorList acts on, the rand() calls used and
// every call into other systems with its arguments.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::uint32_t Bits(float v) { return std::bit_cast<std::uint32_t>(v); }
float Float(std::uint32_t v) { return std::bit_cast<float>(v); }
std::int32_t Id(std::uint32_t index) { return index == 0 ? -1 : static_cast<std::int32_t>(index); }
std::uint32_t Index(std::int32_t id) { return id == -1 ? 0u : static_cast<std::uint32_t>(id); }

enum Kind : int {
    Havoc, Fx, Audio, Crime, Interesting, StartFire, FireStat, Shadow, Trigger, CamShake, PadShake, Light, Creeping,
    PedsOnFire, CarsOnFire, WorldOnFire, ObjectExplode, SetNotStatic, Window, Hydrant, ObjectDamage, KnockOff,
    RealPhysics, Inflict, PlaneDamage, LocalDirection, PedDamage, PedCrime, ClumpFlag, KillPeds, LawEnforcer,
    ExplosionCall, Darkel, Ground, Water, Line
};

struct Event {
    int kind{};
    std::uint32_t a{}, b{}, c{};
    std::uint32_t f{}, g{};
    std::uint32_t v[3]{}, w[3]{};
    bool operator==(const Event&) const = default;
};

struct Log {
    std::vector<Event> events;
    void Add(int kind, std::uint32_t a = 0, std::uint32_t b = 0, std::uint32_t c = 0, float f = 0.0f, float g = 0.0f,
             const sa::Vector3& v = {}, const sa::Vector3& w = {}) {
        events.push_back({kind, a, b, c, Bits(f), Bits(g), {Bits(v.x), Bits(v.y), Bits(v.z)},
                          {Bits(w.x), Bits(w.y), Bits(w.z)}});
    }
};

struct Scene {
    std::vector<std::int32_t> rands;
    std::size_t randIndex{};
    sa::ExplosionEntity entities[3];
    bool waterPresent{};
    float waterLevel{};
    bool lineHit{};
    float lineZ{};
    bool glass{};
    std::int32_t direction{};
    bool blows{};
    std::pair<bool, float> grounds[8];
    std::size_t groundIndex{};
    bool fx[4]{true, true, true, true};
    std::size_t fxIndex{};
    std::uint32_t havoc{};
    float chase{};
};

class World final : public sa::ExplosionWorld {
public:
    World(Scene& scene, Log& log) : s(scene), log(log) {}
    std::int32_t Rand() override { return s.randIndex < s.rands.size() ? s.rands[s.randIndex++] : 0; }
    sa::ExplosionEntity Entity(std::int32_t id) override { return id >= 1 && id <= 3 ? s.entities[id - 1] : sa::ExplosionEntity{}; }
    bool FindGroundZ(float x, float y, float z, float& ground) override {
        log.Add(Ground, 0, 0, 0, 0, 0, {x, y, z});
        const auto [hit, value] = s.grounds[s.groundIndex++ % 8];
        ground = value;
        return hit;
    }
    bool WaterLevel(float x, float y, float z, float& level) override {
        log.Add(Water, 0, 0, 0, 0, 0, {x, y, z});
        level = s.waterLevel;
        return s.waterPresent;
    }
    bool VerticalLine(const sa::Vector3& origin, float zEnd, float& z) override {
        log.Add(Line, 0, 0, 0, zEnd, 0, origin);
        z = s.lineZ;
        return s.lineHit;
    }
    void PlayerHavoc() override {
        s.havoc += 5;
        s.chase += 7.0f;
    }
    bool CreateFx(std::int32_t fx, const sa::Vector3& position, std::int32_t victim, bool relative) override {
        log.Add(Fx, static_cast<std::uint32_t>(fx), Index(victim), relative ? 1u : 0u, 0, 0, position);
        return s.fx[s.fxIndex++ % 4];
    }
    void Audio(const sa::Vector3& position, float volume) override { log.Add(::Audio, 0, 0, 0, volume, 0, position); }
    void ReportCrime(std::int32_t victim) override { log.Add(Crime, Index(victim)); }
    void InterestingEvent(std::int32_t victim) override { log.Add(Interesting, Index(victim)); }
    void StartFire(const sa::Vector3& position, float size, bool unused, std::int32_t creator, std::uint32_t time,
                   std::int8_t generations, bool makeNoise) override {
        log.Add(::StartFire, (unused ? 1u : 0u) | (makeNoise ? 2u : 0u) | (static_cast<std::uint8_t>(generations) << 8),
                time, Index(creator), size, 0, position);
    }
    void FiresStartedStat() override { log.Add(FireStat, 0xD8); }
    void PermanentShadow(const sa::Vector3& position) override { log.Add(Shadow, 0, 0, 0, 0, 0, position); }
    void TriggerExplosion(const sa::Vector3& point, float radius, float visibleDistance, std::int32_t victim,
                          std::int32_t creator, bool bomb, float damage) override {
        log.Add(Trigger, Index(victim), Index(creator), bomb ? 1u : 0u, radius, visibleDistance, point, {damage, 0, 0});
    }
    void CamShake(float strength, const sa::Vector3& position) override { log.Add(::CamShake, 0, 0, 0, strength, 0, position); }
    void PadShake(std::int32_t pad, const sa::Vector3& position) override {
        log.Add(::PadShake, static_cast<std::uint32_t>(pad), 300, 128, 0, 0, position);
    }
    void PointLight(const sa::Vector3& position, float radius, float r, float g, float b) override {
        log.Add(Light, 0, 0, 1, radius, 0, position, {r, g, b});
    }
    void CreepingFire(const sa::Vector3& position) override { log.Add(Creeping, 0, 1, 0, 10.0f, 0, position); }
    void SetPedsOnFire(const sa::Vector3& p, float radius, std::int32_t creator) override {
        log.Add(PedsOnFire, Index(creator), 0, 0, radius, 0, p);
    }
    void SetCarsOnFire(const sa::Vector3& p, float radius, std::int32_t creator) override {
        log.Add(CarsOnFire, Index(creator), 0, 0, radius, 0, p);
    }
    void SetWorldOnFire(const sa::Vector3& p, float radius, std::int32_t creator) override {
        log.Add(WorldOnFire, Index(creator), 0, 0, radius, 0, p);
    }

private:
    Scene& s;
    Log& log;
};

class Targets final : public sa::ExplosionTargets {
public:
    Targets(Scene& scene, Log& log) : s(scene), log(log) {}
    void SectorList(std::int32_t, std::int32_t, std::int32_t, std::vector<std::int32_t>&) override {}
    bool Read(std::int32_t, sa::ExplosionTarget&) override { return false; }
    void Write(const sa::ExplosionTarget&) override {}
    bool IsPed(std::int32_t id) override { return id >= 1 && id <= 3 && s.entities[id - 1].type == 3; }
    void ObjectExplode(sa::ExplosionTarget& e) override { log.Add(::ObjectExplode, Index(e.id)); }
    void SetNotStatic(sa::ExplosionTarget& e) override {
        sa::ExplosionTargets::SetNotStatic(e);
        log.Add(::SetNotStatic, Index(e.id));
    }
    void WindowRespondsToExplosion(sa::ExplosionTarget& e, const sa::Vector3& point) override {
        log.Add(Window, Index(e.id), 0, 0, 0, 0, point);
    }
    void WaterHydrant(sa::ExplosionTarget& e) override { log.Add(Hydrant, 0, 0, 0, 0, 0, e.matrix.position); }
    void ObjectDamage(sa::ExplosionTarget& e, float amount, std::int32_t creator) override {
        log.Add(::ObjectDamage, Index(e.id), Index(creator), 0x33, amount);
    }
    void KnockRiderOff(sa::ExplosionTarget& e, const sa::Vector3& direction, std::int32_t damage) override {
        log.Add(KnockOff, Index(e.id), 0x33, static_cast<std::uint32_t>(damage), 0, 0, direction);
        log.Add(::LocalDirection, 0, 0, 0, direction.x, direction.y);
    }
    void SwitchToRealPhysics(sa::ExplosionTarget& e) override { log.Add(RealPhysics, Index(e.id)); }
    void InflictDamage(sa::ExplosionTarget& e, std::int32_t creator, float amount) override {
        if (s.blows) {
            e.moveSpeed.z = e.moveSpeed.z + 0.13f;
            e.bombTimer = 0;
        }
        log.Add(Inflict, Index(creator), 0x33, 0, amount);
    }
    void PlaneDamage(sa::ExplosionTarget&, std::int32_t creator, const sa::Vector3& point,
                     const sa::Vector3& direction) override {
        log.Add(::PlaneDamage, Index(creator), 0x33, 0, 1000.0f, 0, point, direction);
    }
    std::int32_t LocalDirection(const sa::ExplosionTarget&, float x, float y) override {
        log.Add(::LocalDirection, 0, 0, 0, x, y);
        return s.direction;
    }
    void PedDamage(sa::ExplosionTarget&, std::int32_t creator, float damage, std::int32_t direction) override {
        log.Add(::PedDamage, Index(creator), static_cast<std::uint32_t>(direction), 0x333, damage);
    }
    void ReportCrime(std::int32_t crime, sa::ExplosionTarget& e, std::int32_t creator) override {
        log.Add(PedCrime, static_cast<std::uint32_t>(crime), Index(e.id), Index(creator));
    }

private:
    Scene& s;
    Log& log;
};

// Sequential reader of hex words.
struct Reader {
    const std::vector<std::uint32_t>& words;
    std::size_t at{};
    std::uint32_t U() { return at < words.size() ? words[at++] : 0; }
    float F() { return Float(U()); }
    sa::Vector3 V() {
        sa::Vector3 v;
        v.x = F(), v.y = F(), v.z = F();
        return v;
    }
    bool B() { return U() != 0; }
};

void SlotsIn(Reader& r, sa::Explosions& x) {
    for (sa::Explosion& e : x.slots) {
        e.type = static_cast<std::int32_t>(r.U());
        e.position = r.V();
        e.radius = r.F(), e.propagationRate = r.F();
        e.creator = Id(r.U()), e.victim = Id(r.U());
        e.expireTime = r.F(), e.damagePercentage = r.F();
        e.activeCounter = static_cast<std::uint8_t>(r.U()), e.triggered = static_cast<std::uint8_t>(r.U());
        e.makeSound = r.B();
        e.createdTime = r.F();
        e.particlesExpireTime = r.U();
        e.visibleDistance = r.F(), e.groundZ = r.F();
        e.fuelTimer = static_cast<std::int32_t>(r.U());
        for (auto& d : e.fuelDirection) d = r.V();
        for (auto& o : e.fuelOffsetDistance) o = r.F();
        for (auto& o : e.fuelSpeed) o = r.F();
    }
}

void SlotsOut(const sa::Explosions& x, std::vector<std::uint32_t>& out) {
    for (const sa::Explosion& e : x.slots) {
        out.insert(out.end(), {static_cast<std::uint32_t>(e.type), Bits(e.position.x), Bits(e.position.y),
                               Bits(e.position.z), Bits(e.radius), Bits(e.propagationRate), Index(e.creator),
                               Index(e.victim), Bits(e.expireTime), Bits(e.damagePercentage), e.activeCounter,
                               e.triggered, e.makeSound ? 1u : 0u, Bits(e.createdTime), e.particlesExpireTime,
                               Bits(e.visibleDistance), Bits(e.groundZ), static_cast<std::uint32_t>(e.fuelTimer)});
        for (const auto& d : e.fuelDirection) out.insert(out.end(), {Bits(d.x), Bits(d.y), Bits(d.z)});
        for (const float o : e.fuelOffsetDistance) out.push_back(Bits(o));
        for (const float o : e.fuelSpeed) out.push_back(Bits(o));
    }
}

sa::ExplosionTarget TargetIn(Reader& r) {
    sa::ExplosionTarget t;
    t.id = 4;
    t.type = static_cast<std::uint8_t>(r.U()), t.status = static_cast<std::uint8_t>(r.U());
    t.matrix.right = r.V(), t.matrix.forward = r.V(), t.matrix.up = r.V(), t.matrix.position = r.V();
    t.pedType = static_cast<std::int32_t>(r.U());
    const std::uint32_t model = r.U();
    t.fence = model == 1412 || model == 1413;
    t.fireHydrant = model == 1211;
    t.boundRadius = r.F();
    t.entityFlags = r.U(), t.physicalFlags = r.U();
    t.moveSpeed = r.V(), t.turnSpeed = r.V(), t.frictionMoveSpeed = r.V(), t.frictionTurnSpeed = r.V();
    t.mass = r.F(), t.turnMass = r.F();
    t.centreOfMass = r.V();
    t.subType = static_cast<std::int32_t>(r.U());
    t.hasDriver = r.B();
    t.bombTimer = static_cast<std::uint16_t>(r.U());
    t.boxMin = r.V(), t.boxMax = r.V();
    t.pedFlags = r.U();
    t.attached = r.B(), t.attachedToWreck = r.B();
    t.objectFlags = r.U();
    t.uprootLimit = r.F();
    t.causesExplosion = r.B();
    return t;
}

void TargetOut(const sa::ExplosionTarget& t, std::vector<std::uint32_t>& out) {
    out.insert(out.end(), {t.entityFlags, t.physicalFlags});
    for (const sa::Vector3* v : {&t.moveSpeed, &t.turnSpeed, &t.frictionMoveSpeed, &t.frictionTurnSpeed}) {
        out.insert(out.end(), {Bits(v->x), Bits(v->y), Bits(v->z)});
    }
    out.push_back(t.type == 2 ? t.bombTimer : 0u);
    out.push_back(t.type == 3 ? t.pedFlags : 0u);
    out.push_back(t.type == 4 ? t.objectFlags : 0u);
}

std::string Describe(const Event& e) {
    std::ostringstream s;
    s << std::hex << "kind " << std::dec << e.kind << std::hex << " a " << e.a << " b " << e.b << " c " << e.c << " f "
      << e.f << " g " << e.g << " v " << e.v[0] << ' ' << e.v[1] << ' ' << e.v[2] << " w " << e.w[0] << ' ' << e.w[1]
      << ' ' << e.w[2];
    return s.str();
}

void RunFixture(const std::string& path) {
    std::ifstream in(path);
    Check(static_cast<bool>(in), "fixture opens: " + path);
    std::string line;
    int cases = 0, bad = 0, lineNumber = 0;
    while (std::getline(in, line)) {
        ++lineNumber;
        if (line.rfind("case ", 0) != 0) {
            continue;
        }
        std::istringstream text(line);
        std::string token, kind;
        text >> token >> kind;
        std::vector<std::uint32_t> params, worldWords, entityWords, input, output;
        std::vector<std::int32_t> rands;
        std::vector<Event> expected;
        std::size_t used = 0;
        std::vector<std::uint32_t>* current = nullptr;
        bool readingRands = false;
        while (text >> token) {
            if (token == "p") { current = &params; readingRands = false; }
            else if (token == "w") { current = &worldWords; }
            else if (token == "ent") { current = &entityWords; }
            else if (token == "r") { current = nullptr; readingRands = true; }
            else if (token == "in") { current = &input; readingRands = false; }
            else if (token == "out") { current = &output; }
            else if (token == "used") { text >> used; current = nullptr; }
            else if (token == "ev") {
                std::size_t count{};
                text >> count;
                for (std::size_t i = 0; i < count; ++i) {
                    Event e;
                    text >> std::dec >> e.kind >> std::hex >> e.a >> e.b >> e.c >> e.f >> e.g >> e.v[0] >> e.v[1] >>
                        e.v[2] >> e.w[0] >> e.w[1] >> e.w[2] >> std::dec;
                    expected.push_back(e);
                }
            } else if (readingRands) {
                rands.push_back(std::stoi(token));
            } else if (current != nullptr) {
                current->push_back(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
            }
        }
        Scene scene;
        scene.rands = rands;
        Reader w{worldWords};
        const float timeStep = w.F();
        const std::uint32_t timeMs = w.U(), frame = w.U();
        const std::int32_t playerPed = Id(w.U());
        const bool coop = w.B();
        scene.waterPresent = w.B(), scene.waterLevel = w.F();
        scene.lineHit = w.B(), scene.lineZ = w.F();
        scene.glass = w.B();
        scene.direction = static_cast<std::int32_t>(w.U());
        scene.blows = w.B();
        for (auto& g : scene.grounds) {
            g.first = w.B();
            g.second = w.F();
        }
        for (bool& f : scene.fx) f = w.B();
        Reader ent{entityWords};
        for (sa::ExplosionEntity& e : scene.entities) {
            e.type = static_cast<std::uint8_t>(ent.U());
            e.position = ent.V();
            e.hasRwObject = ent.B();
            e.pedType = static_cast<std::int32_t>(ent.U());
            e.engineDummy = ent.V();
        }
        Log log;
        World world(scene, log);
        world.timeStep = timeStep, world.timeInMilliseconds = timeMs, world.frameCounter = frame;
        world.playerPed = playerPed, world.coopGame = coop;
        Targets targets(scene, log);
        targets.timeStep = timeStep, targets.playerPed = playerPed;
        std::vector<std::uint32_t> actual;
        Reader p{params}, state{input};
        if (kind == "add" || kind == "update") {
            sa::Explosions explosions;
            SlotsIn(state, explosions);
            std::uint32_t result = 0;
            if (kind == "add") {
                const std::int32_t victim = Id(p.U()), creator = Id(p.U());
                const auto type = static_cast<std::int32_t>(p.U());
                const sa::Vector3 position = p.V();
                const std::uint32_t lifetime = p.U();
                const bool sound = p.B();
                const float shake = p.F();
                const bool invisible = p.B();
                result = explosions.Add(victim, creator, type, position, lifetime, sound, shake, invisible, world) ? 1 : 0;
            } else {
                explosions.Update(world);
            }
            actual.push_back(result);
            SlotsOut(explosions, actual);
            if (scene.havoc != 0) {
                Event havoc;
                havoc.kind = Havoc, havoc.a = scene.havoc, havoc.b = Bits(scene.chase);
                log.events.insert(log.events.begin(), havoc);
            }
        } else if (kind == "sector") {
            sa::ExplosionTarget target = TargetIn(state);
            target.glass = scene.glass;
            const sa::Vector3 point = p.V();
            const float radius = p.F(), visible = p.F();
            const std::int32_t victim = Id(p.U()), creator = Id(p.U());
            const bool bomb = p.B();
            const float damage = p.F();
            sa::ExplodeTarget(target, point, radius, visible, victim, creator, bomb, damage, targets);
            TargetOut(target, actual);
        } else if (kind == "bike") {
            sa::BikeBlowUp bike;
            bike.moveSpeed = state.V();
            bike.status = static_cast<std::uint8_t>(state.U());
            bike.physicalFlags = state.U(), bike.vehicleFlags = state.U();
            bike.bombAndLights = static_cast<std::uint8_t>(state.U());
            bike.health = state.F();
            bike.bombTimer = static_cast<std::uint16_t>(state.U());
            const bool blown = sa::BlowUpBike(bike);
            actual = {Bits(bike.moveSpeed.x), Bits(bike.moveSpeed.y), Bits(bike.moveSpeed.z), bike.status,
                      bike.physicalFlags, bike.vehicleFlags, bike.bombAndLights, Bits(bike.health), bike.bombTimer};
            if (blown != !expected.empty()) {
                Check(false, "line " + std::to_string(lineNumber) + ": the bike's calls");
            }
            expected.clear();
            log.events.clear();
            used = scene.randIndex;
        }
        ++cases;
        bool ok = actual == output && log.events == expected && scene.randIndex == used;
        if (!ok && ++bad <= 12) {
            std::ostringstream what;
            what << "line " << lineNumber << " (" << kind << ")";
            if (actual != output) {
                for (std::size_t i = 0; i < actual.size() && i < output.size(); ++i) {
                    if (actual[i] != output[i]) {
                        what << ": word " << i << " is " << std::hex << actual[i] << ", the exe has " << output[i] << std::dec;
                        break;
                    }
                }
                if (actual.size() != output.size()) what << ": " << actual.size() << " words against " << output.size();
            }
            if (scene.randIndex != used) what << ": rand " << scene.randIndex << " against " << used;
            if (log.events != expected) {
                what << ": events " << log.events.size() << " against " << expected.size();
                for (std::size_t i = 0; i < log.events.size() || i < expected.size(); ++i) {
                    if (i >= log.events.size() || i >= expected.size() || !(log.events[i] == expected[i])) {
                        what << "; event " << i << " is [" << (i < log.events.size() ? Describe(log.events[i]) : "none")
                             << "], the exe has [" << (i < expected.size() ? Describe(expected[i]) : "none") << "]";
                        break;
                    }
                }
            }
            Check(false, what.str());
        }
    }
    Check(cases > 0, "the fixture has cases");
    Check(bad == 0, std::to_string(bad) + " of " + std::to_string(cases) + " cases differ from the executable");
    std::cout << "explosion oracle: " << cases << " cases, " << bad << " differences\n";
}

void QueryFixture(const std::string& path) {
    std::ifstream in(path);
    Check(static_cast<bool>(in), "query fixture opens");
    std::string line;
    int cases = 0, bad = 0;
    while (std::getline(in, line)) {
        std::vector<std::uint32_t> parts[3];
        std::istringstream text(line);
        std::string token;
        int part = 0;
        while (text >> token) {
            if (token == "|") { ++part; if (part > 2) { break; } }
            else { parts[part].push_back(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16))); }
        }
        if (part != 2 || parts[0].size() != 15 || parts[1].size() != 16*33) {
            Check(false, "malformed explosion query fixture"); return;
        }
        Reader p{parts[0]}, state{parts[1]};
        const auto index = static_cast<std::uint8_t>(p.U());
        const auto kind = static_cast<std::int32_t>(p.U());
        const auto minimum = p.V(), maximum = p.V(), centre = p.V();
        const float radius = p.F();
        const auto replacement = p.V();
        sa::Explosions explosions;
        SlotsIn(state, explosions);
        std::vector<std::uint32_t> actual{explosions.GetExplosionActiveCounter(index),
            explosions.DoesExplosionMakeSound(index), static_cast<std::uint32_t>(explosions.GetExplosionType(index))};
        auto& position = explosions.GetExplosionPosition(index);
        Check(&position == &explosions.slots[index].position, "position aliases its live slot");
        position = replacement;
        actual.insert(actual.end(), {Bits(position.x), Bits(position.y), Bits(position.z)});
        explosions.ResetExplosionActiveCounter(index);
        SlotsOut(explosions, actual);
        actual.push_back(explosions.TestForExplosionInArea(kind, minimum, maximum));
        explosions.RemoveAllExplosionsInArea(centre, radius);
        SlotsOut(explosions, actual);
        explosions.Shutdown();
        SlotsOut(explosions, actual);
        explosions.Initialise();
        SlotsOut(explosions, actual);
        if (actual != parts[2]) {
            if (bad++ < 10) {
                std::cerr << "query case " << cases << " size " << actual.size() << "/" << parts[2].size();
                for (std::size_t i = 0; i < actual.size() && i < parts[2].size(); ++i) {
                    if (actual[i] != parts[2][i]) { std::cerr << " field " << i << " core=" << std::hex << actual[i] << " exe=" << parts[2][i] << std::dec; break; }
                }
                std::cerr << '\n';
            }
        }
        ++cases;
    }
    Check(cases == 512, "complete explosion query fixture");
    Check(bad == 0, "explosion query states match");
    std::cout << "explosion queries: " << cases << " scenarios, " << bad << " differences\n";
}

// A car explosion beside a standing ped and a parked car, without data.
void Behaviour() {
    Scene scene;
    scene.rands.assign(64, 1000);
    Log log;
    World world(scene, log);
    world.timeInMilliseconds = 10000;
    scene.entities[0].type = 2;
    scene.entities[0].position = {10.0f, 20.0f, 5.0f};
    sa::Explosions explosions;
    Check(explosions.Add(1, -1, sa::explosion_type::Car, {10.0f, 20.0f, 5.0f}, 0, true, -1.0f, false, world), "a slot is free");
    const sa::Explosion& e = explosions.slots[0];
    Check(e.radius == 9.0f && e.visibleDistance == 300.0f && e.expireTime == 14250.0f && e.activeCounter == 1,
          "a car explosion: radius 9, force 300, 4250 ms");
    bool triggered = false, shaken = false;
    for (const Event& event : log.events) {
        triggered = triggered || (event.kind == Trigger && Float(event.f) == 9.0f && Float(event.g) == 300.0f);
        shaken = shaken || (event.kind == CamShake && Float(event.f) == 0.6f);
    }
    Check(triggered, "the blast is triggered at once");
    Check(shaken, "the camera shakes with 0.6");

    // The ped 3 m away: thrown up and away, hurt by 250 * min(1, 2 * (9 - 3) / 9).
    log.events.clear();
    Targets targets(scene, log);
    sa::ExplosionTarget ped;
    ped.id = 4, ped.type = 3, ped.mass = 70.0f, ped.entityFlags = 1, ped.pedFlags = 1;
    ped.matrix.position = {13.0f, 20.0f, 5.0f};
    sa::ExplodeTarget(ped, {10.0f, 20.0f, 5.0f}, 9.0f, 300.0f, 1, -1, false, 1.0f, targets);
    float damage = 0.0f;
    for (const Event& event : log.events) {
        if (event.kind == PedDamage) damage = Float(event.f);
    }
    Check(damage == 250.0f, "the ped takes 250");
    Check(ped.moveSpeed.x > 0.2f && ped.moveSpeed.z > 0.05f && (ped.pedFlags & 1) == 0, "the ped is thrown off its feet");

    // Out of the radius nothing happens.
    log.events.clear();
    sa::ExplosionTarget far = ped;
    far.moveSpeed = {};
    far.matrix.position = {19.5f, 20.0f, 5.0f};
    sa::ExplodeTarget(far, {10.0f, 20.0f, 5.0f}, 9.0f, 300.0f, 1, -1, false, 1.0f, targets);
    Check(log.events.empty() && far.moveSpeed.x == 0.0f, "a ped outside the radius is left alone");

    // A car 5 m away takes 1100 * 2 * (9 - 5) / 9 and is pushed away.
    log.events.clear();
    sa::ExplosionTarget car;
    car.id = 4, car.type = 2, car.mass = 1600.0f, car.turnMass = 4000.0f, car.entityFlags = 1, car.status = 4;
    car.matrix.position = {10.0f, 25.0f, 5.0f};
    car.boxMin = {-1.0f, -2.4f, -0.7f}, car.boxMax = {1.0f, 2.4f, 0.8f};
    sa::ExplodeTarget(car, {10.0f, 20.0f, 5.0f}, 9.0f, 300.0f, 1, -1, false, 1.0f, targets);
    float inflicted = 0.0f;
    for (const Event& event : log.events) {
        if (event.kind == Inflict) inflicted = Float(event.f);
    }
    Check(inflicted > 977.0f && inflicted < 978.5f, "the car takes about 977.8");
    Check(car.moveSpeed.y > 0.01f, "the car is pushed away");

    // The explosion lasts until its time is up.
    world.timeStep = 1.6666666f;
    int frames = 0;
    while (explosions.slots[0].activeCounter != 0 && frames < 1000) {
        world.timeInMilliseconds += 33;
        ++world.frameCounter;
        explosions.Update(world);
        ++frames;
    }
    Check(frames == 129, "4250 ms at 33 ms a frame: " + std::to_string(frames) + " updates");

    sa::BikeBlowUp bike;
    bike.vehicleFlags = 0x2000D0, bike.health = 300.0f;
    Check(sa::BlowUpBike(bike) && bike.status == 5 && bike.health == 0.0f && (bike.vehicleFlags & 0xD0) == 0x80 &&
              (bike.physicalFlags & 0x20000000) != 0, "a bike blows up");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc == 3 && std::string(argv[1]) == "--queries") { QueryFixture(argv[2]); }
    else if (argc > 1) { RunFixture(argv[1]); }
    if (failures == 0) {
        std::cout << "explosion_behavior: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
