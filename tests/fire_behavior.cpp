#include "Fire.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// Fires (Fire.h) from the gta_sa.exe 1.0 US disassembly. With a fixture from
// tools/prepare_fire_oracle.py the test replays the executable's cases bit for bit: the sixty
// fires, the entities' fire pointers, the creeping fire grid, the rand() calls used and every
// call into other systems with its arguments.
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
// A fire slot as the fixture names it: 0 none, else the slot plus one.
std::int32_t Slot(std::uint32_t word) { return static_cast<std::int32_t>(word) - 1; }

enum Kind : int {
    FxCreate, FxKill, FxOffset, FxConstTime, Crime, VehicleDamage, PlayerOnFire, BurstTyre, ObjectFireDamage, Light,
    Water, Line, Sphere, FireDamageCall, Say, DamageEvent
};

struct Event {
    int kind{};
    std::uint32_t a{}, b{}, c{};
    std::uint32_t f{}, g{};
    std::uint32_t v[3]{}, w[3]{};
    bool operator==(const Event&) const = default;
};

struct Body {
    bool exists{};
    sa::FireEntity entity;
    float health{};
    float fireMultiplier{1.0f};
};

struct Scene {
    std::vector<std::int32_t> rands;
    std::size_t randIndex{};
    Body bodies[10];
    bool waterPresent{}, lineHit{}, sphere{};
    float waterLevel{}, lineZ{};
    bool fx[4]{true, true, true, true};
    std::size_t fxIndex{};
    std::int32_t tyre{};
    std::vector<Event> events;

    void Add(int kind, std::uint32_t a = 0, std::uint32_t b = 0, std::uint32_t c = 0, float f = 0.0f,
             const sa::Vector3& v = {}, const sa::Vector3& w = {}) {
        events.push_back({kind, a, b, c, Bits(f), 0, {Bits(v.x), Bits(v.y), Bits(v.z)}, {Bits(w.x), Bits(w.y), Bits(w.z)}});
    }
    Body* At(std::int32_t id) { return id >= 1 && id <= 10 && bodies[id - 1].exists ? &bodies[id - 1] : nullptr; }
};

class World final : public sa::FireWorld {
public:
    explicit World(Scene& scene) : s(scene) {}
    std::int32_t Rand() override { return s.randIndex < s.rands.size() ? s.rands[s.randIndex++] : 0; }
    bool Read(std::int32_t id, sa::FireEntity& entity) override {
        const Body* body = s.At(id);
        if (body == nullptr) {
            return false;
        }
        entity = body->entity;
        return true;
    }
    void SetEntityFire(std::int32_t id, std::int32_t fire) override {
        if (Body* body = s.At(id)) body->entity.fire = fire;
    }
    void Pool(std::int32_t first, std::int32_t last, std::vector<std::int32_t>& ids) {
        for (std::int32_t id = last; id >= first; --id) {
            if (s.At(id) != nullptr) ids.push_back(id);
        }
    }
    void Vehicles(std::vector<std::int32_t>& ids) override { Pool(4, 7, ids); }
    void Objects(std::vector<std::int32_t>& ids) override { Pool(8, 10, ids); }
    void Peds(std::vector<std::int32_t>& ids) override { Pool(1, 3, ids); }
    bool WaterLevel(float x, float y, float z, float& level) override {
        s.Add(Water, 0, 0, 0, 0, {x, y, z});
        level = s.waterLevel;
        return s.waterPresent;
    }
    bool VerticalLine(const sa::Vector3& origin, float zEnd, float& z) override {
        s.Add(Line, 0, 0, 0, zEnd, origin);
        z = s.lineZ;
        return s.lineHit;
    }
    bool TestSphereAgainstWorld(const sa::Vector3& position, float radius) override {
        s.Add(Sphere, 0, 0, 0, radius, position);
        return s.sphere;
    }
    bool CreateFx(std::int32_t, std::int32_t fx, const sa::Vector3& position) override {
        s.Add(FxCreate, static_cast<std::uint32_t>(fx), 1, 0, 0, position);
        return s.fx[s.fxIndex++ % 4];
    }
    void KillFx(std::int32_t) override { s.Add(FxKill); }
    void FxOffset(std::int32_t, const sa::Vector3& position) override { s.Add(::FxOffset, 0, 0, 0, 0, position); }
    void FxConstTime(std::int32_t, float time) override { s.Add(::FxConstTime, 1, 0, 0, time); }
    void ReportCrime(std::int32_t crime, std::int32_t victim, std::int32_t creator) override {
        s.Add(Crime, static_cast<std::uint32_t>(crime), Index(victim), Index(creator));
    }
    void VehicleFireDamage(std::int32_t vehicle, std::int32_t startedBy, float amount) override {
        s.Add(VehicleDamage, Index(vehicle), Index(startedBy), 0x25, amount);
    }
    void SetVehicleHealth(std::int32_t vehicle, float health) override {
        if (Body* body = s.At(vehicle)) body->health = health;
    }
    void SetScorched(std::int32_t ped) override {
        if (Body* body = s.At(ped)) body->entity.physicalFlags |= 0x20000000;
    }
    void PlayerGoesOnFire() override { s.Add(PlayerOnFire, Index(playerPed)); }
    void BurstTyre(std::int32_t vehicle, const sa::Vector3& position) override {
        s.Add(::BurstTyre, Index(vehicle), static_cast<std::uint32_t>(s.tyre + 13), 0, 0, {position.x, position.y, 0.0f});
    }
    void ObjectFireDamage(std::int32_t object, float amount, std::int32_t startedBy) override {
        s.Add(::ObjectFireDamage, Index(object), Index(startedBy), 0, amount);
    }
    void PointLight(const sa::Vector3& position, float radius, float colour) override {
        s.Add(Light, 0, 0, 0, radius, position, {colour, colour, 0.0f});
    }

private:
    Scene& s;
};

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

void StateOut(const sa::FireManager& manager, const Scene& scene, std::vector<std::uint32_t>& out) {
    for (const sa::Fire& f : manager.fires) {
        out.insert(out.end(), {f.flags, static_cast<std::uint32_t>(static_cast<std::int32_t>(f.scriptReferenceIndex)),
                               Bits(f.position.x), Bits(f.position.y), Bits(f.position.z), Index(f.entityOnFire),
                               Index(f.entityStartedFire), f.timeToBurn, Bits(f.strength),
                               static_cast<std::uint32_t>(static_cast<std::int32_t>(f.numGenerationsAllowed)),
                               f.removalDistance, f.fx ? 1u : 0u});
    }
    for (const Body& body : scene.bodies) out.push_back(static_cast<std::uint32_t>(body.entity.fire + 1));
    for (int i = 3; i < 7; ++i) out.push_back(Bits(scene.bodies[i].health));
    for (int i = 0; i < 3; ++i) out.push_back(scene.bodies[i].entity.physicalFlags);
    std::uint32_t count = 0;
    for (const std::uint8_t cell : manager.creepingStatus) count += cell != 0 ? 1u : 0u;
    out.push_back(count);
    for (std::uint32_t i = 0; i < manager.creepingStatus.size(); ++i) {
        if (manager.creepingStatus[i] != 0) out.insert(out.end(), {i, manager.creepingStatus[i]});
    }
}

std::string Describe(const Event& e) {
    std::ostringstream s;
    s << "kind " << e.kind << std::hex << " a " << e.a << " b " << e.b << " c " << e.c << " f " << e.f << " v " << e.v[0]
      << ' ' << e.v[1] << ' ' << e.v[2] << " w " << e.w[0] << ' ' << e.w[1] << ' ' << e.w[2];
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
        std::vector<std::uint32_t> params, input, output;
        std::vector<Event> expected;
        Scene scene;
        std::size_t used = 0;
        std::vector<std::uint32_t>* current = nullptr;
        bool readingRands = false;
        while (text >> token) {
            if (token == "p") { current = &params; readingRands = false; }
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
                scene.rands.push_back(std::stoi(token));
            } else if (current != nullptr) {
                current->push_back(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
            }
        }
        Reader w{input};
        World world(scene);
        sa::FireManager manager;
        manager.Init();
        world.timeStep = w.F();
        world.timeInMilliseconds = w.U();
        const std::uint32_t frame = w.U();
        manager.maxGenerationsAllowed = static_cast<std::int32_t>(w.U());
        world.playerPed = Id(w.U());
        world.playerVehicle = Id(w.U());
        const std::int32_t focusPed = Id(w.U());
        const bool playerFireProof = w.B();
        world.cameraPosition = w.V();
        scene.waterPresent = w.B(), scene.waterLevel = w.F();
        scene.lineHit = w.B(), scene.lineZ = w.F();
        scene.sphere = w.B();
        for (bool& f : scene.fx) f = w.B();
        scene.tyre = static_cast<std::int32_t>(w.U());
        const bool swimming = w.B(), healthZero = w.B();
        for (int i = 0; i < 10; ++i) {
            Body& body = scene.bodies[i];
            sa::FireEntity& e = body.entity;
            body.exists = w.B();
            e.type = i < 3 ? 3 : i < 7 ? 2 : 4;
            e.matrix.right = w.V(), e.matrix.forward = w.V(), e.matrix.up = w.V(), e.matrix.position = w.V();
            e.status = static_cast<std::uint8_t>(w.U());
            e.physicalFlags = w.U();
            e.moveSpeed = w.V();
            e.fire = Slot(w.U());
            e.pedState = static_cast<std::int32_t>(w.U()), e.pedType = static_cast<std::int32_t>(w.U());
            e.inVehicle = w.B();
            e.vehicle = Id(w.U());
            e.inControl = w.B(), e.attached = w.B();
            body.fireMultiplier = w.F();
            e.modelId = static_cast<std::int32_t>(w.U());
            e.vehicleType = static_cast<std::int32_t>(w.U()), e.subType = static_cast<std::int32_t>(w.U());
            e.engineStatus = w.U();
            body.health = w.F();
            e.firstDummy = w.V();
        }
        for (sa::Fire& f : manager.fires) {
            f.flags = static_cast<std::uint8_t>(w.U());
            f.scriptReferenceIndex = static_cast<std::int16_t>(w.U());
            f.position = w.V();
            f.entityOnFire = Id(w.U()), f.entityStartedFire = Id(w.U());
            f.timeToBurn = w.U();
            f.strength = w.F();
            f.numGenerationsAllowed = static_cast<std::int8_t>(w.U());
            f.removalDistance = static_cast<std::uint8_t>(w.U());
            f.fx = w.B();
        }
        for (std::uint32_t n = w.U(); n > 0; --n) {
            const std::uint32_t index = w.U();
            manager.creepingStatus[index] = static_cast<std::uint8_t>(w.U());
        }

        Reader p{params};
        std::vector<std::uint32_t> actual;
        if (kind == "startpos") {
            const sa::Vector3 position = p.V();
            const bool unused = p.B();
            const std::int32_t creator = Id(p.U());
            const std::uint32_t time = p.U();
            const auto generations = static_cast<std::int8_t>(p.U());
            const bool noise = p.B();
            actual.push_back(static_cast<std::uint32_t>(
                manager.StartFire(position, 0.8f, unused, creator, time, generations, noise, world) + 1));
        } else if (kind == "startent") {
            const std::int32_t target = Id(p.U()), creator = Id(p.U());
            const bool unused = p.B();
            const std::uint32_t time = p.U();
            const auto generations = static_cast<std::int8_t>(p.U());
            actual.push_back(static_cast<std::uint32_t>(
                manager.StartFire(target, creator, 0.8f, unused, time, generations, world) + 1));
        } else if (kind == "extinguish") {
            manager.Extinguish(Slot(p.U()), world);
            actual.push_back(0);
        } else if (kind == "process") {
            manager.ProcessFire(Slot(p.U()), world);
            actual.push_back(0);
        } else if (kind == "range") {
            const sa::Vector3 position = p.V();
            actual.push_back(manager.GetNumFiresInRange(position, p.F()));
        } else if (kind == "creepupdate") {
            manager.UpdateCreepingFire(frame);
            actual.push_back(0);
        } else if (kind == "creeptry") {
            const sa::Vector3 position = p.V();
            const auto generations = static_cast<std::int8_t>(p.U());
            const bool unused = p.B(), script = p.B();
            const float zDistance = p.F();
            actual.push_back(manager.TryToStartFireAtCoors(position, generations, unused, script, zDistance, world) ? 1 : 0);
        } else if (kind == "peds" || kind == "cars" || kind == "world") {
            const sa::Vector3 position = p.V();
            const float radius = p.F();
            const std::int32_t creator = Id(p.U());
            if (kind == "peds") manager.SetPedsOnFire(position.x, position.y, position.z, radius, creator, world);
            if (kind == "cars") manager.SetCarsOnFire(position, radius, creator, world);
            if (kind == "world") manager.SetWorldOnFire(position, radius, creator, world);
            actual.push_back(0);
        } else if (kind == "damage" || kind == "task") {
            const std::int32_t ped = Id(p.U());
            Body& body = scene.bodies[ped - 1];
            // CTaskComplexOnFire::ComputeFireDamage as the host runs it.
            const auto computeDamage = [&]() {
                if ((body.entity.physicalFlags & 0x80000) != 0) {
                    return false;
                }
                const std::int32_t starter = body.entity.fire != -1
                    ? manager.fires[static_cast<std::size_t>(body.entity.fire)].entityStartedFire : -1;
                scene.Add(FireDamageCall, Index(starter), 0x25 | (3 << 8), 0, sa::FireDamage(world.timeStep, body.fireMultiplier));
                return healthZero;
            };
            if (kind == "damage") {
                computeDamage();
                actual.push_back(0);
            } else {
                sa::PlayerOnFireTask task;
                task.timerStart = p.U(), task.timerInterval = p.U();
                task.timerStarted = p.B(), task.timerStopped = p.B(), task.addedDamageEvent = p.B();
                bool done = false;
                switch (sa::PlayerOnFire(task, body.entity.fire != -1, swimming, ped == focusPed, playerFireProof,
                                         world.timeInMilliseconds)) {
                case sa::PlayerOnFireStep::Finished:
                    done = true;
                    break;
                case sa::PlayerOnFireStep::Extinguish:
                    manager.Extinguish(body.entity.fire, world);
                    done = true;
                    break;
                case sa::PlayerOnFireStep::FireProof:
                    break;
                case sa::PlayerOnFireStep::Burn: {
                    const bool dead = computeDamage();
                    bool say{}, add{};
                    done = sa::PlayerOnFireBurnt(task, dead, say, add);
                    if (say) scene.Add(Say, 0x15A);
                    if (add) scene.Add(DamageEvent);
                    break;
                }
                }
                actual.insert(actual.end(), {done ? 1u : 0u, task.timerStart, task.timerInterval, task.timerStarted ? 1u : 0u,
                                             task.timerStopped ? 1u : 0u, task.addedDamageEvent ? 1u : 0u});
            }
        }
        StateOut(manager, scene, actual);
        ++cases;
        const bool ok = actual == output && scene.events == expected && scene.randIndex == used;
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
            if (scene.events != expected) {
                what << ": events " << scene.events.size() << " against " << expected.size();
                for (std::size_t i = 0; i < scene.events.size() || i < expected.size(); ++i) {
                    if (i >= scene.events.size() || i >= expected.size() || !(scene.events[i] == expected[i])) {
                        what << "; event " << i << " is [" << (i < scene.events.size() ? Describe(scene.events[i]) : "none")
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
    std::cout << "fire oracle: " << cases << " cases, " << bad << " differences\n";
}

// A ped set on fire burns for its time and takes damage every frame, without data.
void Behaviour() {
    Scene scene;
    scene.rands.assign(4096, 12345);   // no rand() of ProcessFire hits its rare branches
    World world(scene);
    world.timeInMilliseconds = 50000;
    world.timeStep = 1.6666666f;
    world.cameraPosition = {5.0f, 0.0f, 2.0f};
    scene.bodies[0].exists = true;      // the player, far away
    scene.bodies[0].entity.type = 3;
    scene.bodies[0].entity.matrix.position = {100.0f, 0.0f, 0.0f};
    scene.bodies[1].exists = true;      // the ped
    scene.bodies[1].entity.type = 3, scene.bodies[1].entity.pedType = 4;
    world.playerPed = 1;
    sa::FireManager manager;
    manager.Init();
    const std::int32_t fire = manager.StartFire(2, 1, 0.8f, true, 7000, 100, world);
    Check(fire == 0 && scene.bodies[1].entity.fire == 0, "the ped takes the first fire");
    const sa::Fire& f = manager.fires[0];
    Check(f.Active() && f.timeToBurn >= 57000 && f.timeToBurn < 58000, "it burns 7000 to 8000 ms");
    Check(manager.StartFire(2, 1, 0.8f, true, 7000, 100, world) == -1, "a burning ped takes no second fire");
    int frames = 0;
    while (manager.fires[0].Active() && frames < 2000) {
        world.timeInMilliseconds += 33;
        manager.Update(world);
        ++frames;
    }
    // 7000 + 377 ms of the first level, then the strength above 1 buys 7000 ms more.
    Check(frames > 420 && frames < 450, "the fire dies after about 14.4 s: " + std::to_string(frames) + " frames");
    Check(scene.bodies[1].entity.fire == -1, "the ped's fire pointer is cleared");
    Check(sa::FireDamage(1.6666666f, 1.0f) > 0.83f && sa::FireDamage(1.6666666f, 1.0f) < 0.84f,
          "a burning ped loses 0.83 a frame at 30 fps (25 a second)");

    // The player's task puts the fire out after five seconds.
    sa::PlayerOnFireTask task;
    Check(sa::PlayerOnFire(task, true, false, true, false, 1000) == sa::PlayerOnFireStep::Burn, "the player burns");
    Check(sa::PlayerOnFire(task, true, false, true, false, 5999) == sa::PlayerOnFireStep::Burn, "... for 5 s");
    Check(sa::PlayerOnFire(task, true, false, true, false, 6000) == sa::PlayerOnFireStep::Extinguish, "then the fire goes out");

    // A burning automobile is hurt by 1.2 a step unit and the fire sits at its first dummy.
    scene.events.clear();
    scene.bodies[4].exists = true;
    scene.bodies[4].entity.type = 2, scene.bodies[4].entity.modelId = 400;
    scene.bodies[4].entity.matrix.position = {0.0f, 30.0f, 0.0f};
    scene.bodies[4].entity.firstDummy = {0.0f, 2.0f, 0.1f};
    const std::int32_t carFire = manager.StartFire(5, -1, 0.8f, true, 7000, 100, world);
    Check(carFire != -1, "a car catches fire");
    world.timeInMilliseconds += 33;
    manager.ProcessFire(carFire, world);
    bool hurt = false;
    for (const Event& e : scene.events) hurt = hurt || (e.kind == VehicleDamage && Float(e.f) > 1.99f && Float(e.f) < 2.01f);
    Check(hurt, "the burning car takes 2 a frame at 30 fps");
    Check(manager.fires[static_cast<std::size_t>(carFire)].position.y == 32.0f, "the fire is at the car's nose");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        RunFixture(argv[1]);
    }
    if (failures == 0) {
        std::cout << "fire_behavior: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
