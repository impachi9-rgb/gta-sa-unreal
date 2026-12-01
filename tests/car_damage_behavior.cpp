#include "CarDamage.h"

#include <bit>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Car damage (CarDamage.h) from the gta_sa.exe 1.0 US disassembly. With a fixture from
// tools/prepare_car_damage_oracle.py the test replays the executable's cases bit for bit: the
// whole vehicle state, the results, the rand() calls used and every call into other systems.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

constexpr std::int32_t kNodes[] = {5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24};
constexpr std::int32_t kThis = 9;

std::uint32_t Bits(float v) { return std::bit_cast<std::uint32_t>(v); }
float Float(std::uint32_t v) { return std::bit_cast<float>(v); }
std::int32_t Id(std::uint32_t index) { return index == 0 ? -1 : static_cast<std::int32_t>(index); }
std::uint32_t Index(std::int32_t id) { return id == -1 ? 0u : static_cast<std::uint32_t>(id); }

struct Scene {
    sa::VehiclePhysicsState car;
    sa::CarDamageState damage;
    std::uint32_t havoc{};
    float chase{};
    std::uint32_t timeCounter{};
};

// The state in the order of the oracle's Oracle.state.
class Words {
public:
    explicit Words(std::vector<std::uint32_t>* out) : out_(out) {}
    Words(const std::vector<std::uint32_t>& in, std::size_t at) : in_(&in), at_(at) {}
    void F(float& v) { out_ ? out_->push_back(Bits(v)) : void(v = Float(Next())); }
    void V(sa::Vector3& v) { F(v.x), F(v.y), F(v.z); }
    template <typename T> void U(T& v) {
        if (out_) {
            out_->push_back(static_cast<std::uint32_t>(v));
        } else {
            v = static_cast<T>(Next());
        }
    }
    void B(bool& v) { out_ ? out_->push_back(v ? 1u : 0u) : void(v = Next() != 0); }
    void E(std::int32_t& id) { out_ ? out_->push_back(Index(id)) : void(id = Id(Next())); }
    void M(sa::Matrix& m) { V(m.right), V(m.forward), V(m.up), V(m.position); }
    std::size_t At() const { return at_; }

private:
    std::uint32_t Next() { return (*in_)[at_++]; }
    std::vector<std::uint32_t>* out_{};
    const std::vector<std::uint32_t>* in_{};
    std::size_t at_{};
};

void Transfer(Words& w, Scene& s) {
    auto& car = s.car;
    auto& d = s.damage;
    w.M(car.matrix);
    w.V(car.moveSpeed), w.V(car.turnSpeed), w.V(car.frictionMoveSpeed), w.V(car.frictionTurnSpeed);
    w.F(car.mass), w.F(car.turnMass);
    w.V(car.centreOfMass);
    w.F(car.health);
    w.F(car.damageIntensity), w.E(car.damageEntity);
    w.V(car.lastCollisionImpactVelocity), w.V(car.lastCollisionPosn);
    w.U(car.pieceType), w.U(car.status), w.U(car.physicalFlags), w.U(car.vehicleFlags), w.U(car.vehicleLowerFlags);
    w.U(car.autoFlags);
    std::int16_t model = static_cast<std::int16_t>(car.modelId);
    w.U(model);
    car.modelId = model;
    w.U(car.numContactWheels);
    w.F(car.handling.collisionDamageMultiplier), w.U(car.handling.modelFlags);
    w.V(car.collision.boxMax);
    w.F(d.manager.wheelDamageEffect), w.U(d.manager.engineStatus);
    for (auto& wheel : d.manager.wheelStatus) {
        w.U(wheel);
    }
    for (auto& door : d.manager.doorStatus) {
        w.U(door);
    }
    w.U(d.manager.lights), w.U(d.manager.panels);
    for (auto& door : d.doors) {
        w.F(door.openAngle), w.F(door.closedAngle), w.U(door.dirn), w.U(door.axis), w.U(door.state);
        w.F(door.angle), w.F(door.prevAngle), w.F(door.angVel);
    }
    for (auto& panel : d.panels) {
        w.U(panel.frameId), w.U(panel.axis), w.F(panel.angleLimit), w.V(panel.rotation), w.V(panel.position);
    }
    for (const std::int32_t node : kNodes) {
        auto& n = d.nodes[static_cast<std::size_t>(node)];
        w.B(n.present), w.B(n.damageable), w.M(n.frame);
    }
    w.V(d.oldMoveSpeed), w.V(d.oldTurnSpeed);
    w.F(d.burnTimer), w.B(d.fireParticle), w.U(d.bombTimer);
    w.E(d.whoDetonatedMe), w.E(d.explosionVictim), w.E(d.lastDamageEntity);
    std::int8_t weapon = static_cast<std::int8_t>(d.lastWeaponDamageType);
    std::int32_t wide = weapon;
    w.U(wide);
    d.lastWeaponDamageType = static_cast<std::int8_t>(wide);
    w.U(d.timeWhenBlownUp), w.U(d.doorLock), w.U(d.bombAndLights), w.U(d.tempAction), w.U(d.tempActionTime);
    w.U(d.createdBy), w.B(d.hasDriver), w.U(d.vehicleType), w.U(d.subType);
    w.U(s.havoc), w.F(s.chase), w.U(s.timeCounter);
    w.U(car.entityFlags);
    for (auto& compression : car.wheelsSuspensionCompression) {
        w.F(compression);
    }
    w.U(d.carMission), w.U(d.fireParticleCounter), w.B(d.smokeEjector), w.B(d.planeSmoke), w.U(d.planeSmokeTimer);
    w.U(d.passengers);
}

std::vector<std::uint32_t> Serialize(Scene& s) {
    std::vector<std::uint32_t> out;
    Words w(&out);
    Transfer(w, s);
    return out;
}

void BehaviourChecks() {
    Scene s;
    auto& car = s.car;
    auto& d = s.damage;
    car.mass = 1600.0f;
    car.handling.collisionDamageMultiplier = 0.5f;
    car.collision.boxMax = {1.0f, 2.5f, 0.8f};
    car.modelId = 492;
    car.status = 0;
    sa::InitCarDamage(car, d);
    for (const std::int32_t node : kNodes) {
        d.nodes[static_cast<std::size_t>(node)].present = d.nodes[static_cast<std::size_t>(node)].damageable = true;
    }
    Check(d.doors[sa::CarDoorId::kBonnet].dirn == 0x21 && d.doors[sa::CarDoorId::kLeftFront].openAngle < 0.0f,
          "constructor doors");
    sa::CarDamageWorld world;
    world.playerVehicle = d.id;
    world.rand = [] { return 0; };
    world.entity = [](std::int32_t) {
        sa::CarDamager wall;
        wall.type = 1;
        return wall;
    };
    // A head-on hit into a wall at speed: the bumper and bonnet take damage, health drops.
    car.moveSpeed = {0.0f, 0.4f, 0.0f};
    car.damageIntensity = 900.0f;
    car.damageEntity = 5;
    car.pieceType = 3;
    car.lastCollisionImpactVelocity = {0.0f, -1.0f, 0.0f};
    car.lastCollisionPosn = {0.0f, 2.5f, 0.0f};
    sa::CarDamageEvents events;
    sa::VehicleCollisionDamage(car, d, world, events);
    Check(d.manager.GetPanelStatus(sa::CarPanelId::kFrontBumper) == 1, "front bumper bashed");
    Check(d.manager.GetDoorStatus(sa::CarDoorId::kBonnet) == 2, "bonnet bashed");
    // (900 - 1600 / 1500 * 25) * 0.5 * 0.6 / 2 for the player's own car.
    Check(car.health > 868.9f && car.health < 869.1f, "health lost: " + std::to_string(car.health));
    // The same hit from above (a building under the car) does nothing.
    const float before = car.health;
    car.lastCollisionImpactVelocity = {0.0f, 0.0f, 1.0f};
    sa::VehicleCollisionDamage(car, d, world, events);
    Check(car.health == before, "a hit along the car's up axis from a building is ignored");
    // Below 250 the engine burns, five seconds later the car blows up.
    car.health = 240.0f;
    car.lastCollisionImpactVelocity = {0.0f, -1.0f, 0.0f};
    car.damageIntensity = 5.0f; // a touch below the damage threshold still reaches the engine check
    events = {};
    sa::VehicleCollisionDamage(car, d, world, events);
    Check(d.manager.engineStatus == 225, "engine on fire below 250 health");
    world.timeStep = 50.0f / 30.0f;
    int frames = 0;
    while (car.status != 5 && frames < 400) {
        events = {};
        sa::ProcessCarOnFireAndExplode(car, d, world, events);
        ++frames;
    }
    Check(frames == 152, "burns for five seconds of 33 ms frames: " + std::to_string(frames));
    Check(car.status == 5 && car.health == 0.0f && (car.physicalFlags & 0x20000000u) != 0, "wrecked and scorched");
    Check(d.manager.engineStatus == 250 && d.manager.GetDoorStatus(sa::CarDoorId::kLeftFront) == 4, "wrecked parts");
    bool exploded = false;
    for (const auto& e : events.list) {
        exploded = exploded || e.kind == sa::CarDamageEvent::Kind::Explosion;
    }
    Check(exploded, "explosion requested");
}

// CAutomobile::Fix (0x6A3440) and CBike::Fix (0x6B7050), as HESOYAM calls them (bug 171).
void FixChecks() {
    using Kind = sa::CarDamageEvent::Kind;
    sa::VehiclePhysicsState car;
    sa::CarDamageState d;
    sa::InitCarDamage(car, d);
    for (const std::int32_t node : kNodes) {
        d.nodes[static_cast<std::size_t>(node)].present = true;
    }
    d.nodes[sa::CarNode::kBonnet].frame.position = {0.0f, 1.5f, 0.4f};
    sa::SetFrameRotation(d.nodes[sa::CarNode::kBonnet].frame, 0.7f, 0.0f, 0.0f);
    sa::SetFrameRotation(d.nodes[sa::CarNode::kWheelLF].frame, 0.3f, 0.0f, 0.0f); // node 5: not reset
    const sa::Matrix wheelFrame = d.nodes[sa::CarNode::kWheelLF].frame;
    sa::CarDamageWorld world;
    world.rand = [] { return 0; };
    d.manager.WreckCompletely(false, world.rand);
    d.manager.SetEngineStatus(225);
    d.manager.SetLightStatus(0, 1);
    d.panels[0].frameId = sa::CarNode::kBumpFront;
    d.panels[2].frameId = sa::CarNode::kBumpRear;
    d.burnTimer = 3000.0f;
    d.doors[sa::CarDoorId::kBonnet].angle = 0.5f;
    car.vehicleFlags |= 0x10000u | 0x200000u;
    car.health = 1000.0f;
    sa::CarDamageEvents events;
    sa::FixCar(car, d, events);
    Check(d.manager.engineStatus == 0 && d.manager.panels == 0 && d.manager.lights == 0, "fix resets the manager");
    Check(d.manager.wheelStatus == std::array<std::uint8_t, 4>{}, "fix mends the burst and missing wheels");
    bool doors = true;
    for (std::int32_t door = 0; door < 6; ++door) {
        doors = doors && d.manager.GetDoorStatus(door) == 0;
    }
    Check(doors, "fix puts every door back");
    const sa::Matrix& bonnet = d.nodes[sa::CarNode::kBonnet].frame;
    Check(bonnet.right.x == 1.0f && bonnet.forward.y == 1.0f && bonnet.up.z == 1.0f && bonnet.forward.z == 0.0f &&
              bonnet.position.y == 1.5f && bonnet.position.z == 0.4f,
          "fix resets a node's rotation and keeps its position");
    Check(std::memcmp(&d.nodes[sa::CarNode::kWheelLF].frame, &wheelFrame, sizeof(wheelFrame)) == 0,
          "fix leaves the nodes below 8 alone");
    Check(d.panels[0].frameId == -1 && d.panels[1].frameId == -1 && d.panels[2].frameId == -1, "fix resets the panels");
    Check((car.vehicleFlags & 0x10000u) == 0 && (car.vehicleFlags & 0x200000u) != 0, "fix clears only bIsDamaged");
    Check(events.list.size() == 1 && events.list[0].kind == Kind::AllComponentsIntact, "fix shows the intact atomics");
    // Not touched by Fix: the burn timer (HealthCheat zeroes it first), the CDoor angles, the health.
    Check(d.burnTimer == 3000.0f && d.doors[sa::CarDoorId::kBonnet].angle == 0.5f, "fix leaves the timer and doors");
    // A model with the 0x100 model flag has no side doors after the fix.
    car.handling.modelFlags |= 0x100u;
    events = {};
    sa::FixCar(car, d, events);
    Check(d.manager.GetDoorStatus(sa::CarDoorId::kBonnet) == 0 && d.manager.GetDoorStatus(sa::CarDoorId::kBoot) == 0 &&
              d.manager.GetDoorStatus(sa::CarDoorId::kLeftFront) == 4 &&
              d.manager.GetDoorStatus(sa::CarDoorId::kRightRear) == 4,
          "fix of a model without doors");
    // CBike::Fix.
    sa::VehiclePhysicsState bike;
    bike.kind = sa::VehicleKind::Bike;
    bike.wheelStatus = {1, 1, 1, 1};
    bike.bike.flags = 0x50;
    bike.vehicleFlags |= 0x10000u;
    sa::FixBike(bike);
    Check(bike.wheelStatus == std::array<std::uint8_t, 4>{0, 0, 1, 1} && bike.bike.flags == 0x10 &&
              (bike.vehicleFlags & 0x10000u) == 0,
          "bike fix");
}

struct Reader {
    std::istringstream s;
    std::string T() {
        std::string t;
        s >> t;
        return t;
    }
    std::uint32_t H() { return static_cast<std::uint32_t>(std::stoul(T(), nullptr, 16)); }
    std::vector<std::uint32_t> Until(const std::string& stop) {
        std::vector<std::uint32_t> out;
        for (std::string t = T(); t != stop && !t.empty(); t = T()) {
            out.push_back(static_cast<std::uint32_t>(std::stoul(t, nullptr, 16)));
        }
        return out;
    }
};

sa::Vector3 Vec(const std::vector<std::uint32_t>& p, std::size_t at) {
    return {Float(p[at]), Float(p[at + 1]), Float(p[at + 2])};
}

std::string Hex(std::uint32_t v) {
    std::ostringstream o;
    o << std::hex << v;
    return o.str();
}

bool ReplayTable(Reader& r, const std::string& line) {
    const std::string what = r.T();
    bool ok = true;
    if (what == "panelnode" || what == "doornode") {
        const int in = std::stoi(r.T());
        const auto expected = static_cast<std::int32_t>(std::stoul(r.T()));
        const std::int32_t got = what == "panelnode" ? sa::DamageManager::GetCarNodeIndexFromPanel(in)
                                                     : sa::DamageManager::GetCarNodeIndexFromDoor(in);
        // The exe's door lookup leaves eax as it was for a door out of range; only real doors are compared.
        ok = got == expected || (what == "doornode" && (in < 0 || in > 5));
    } else if (what == "group") {
        const int component = std::stoi(r.T());
        const bool expectOk = std::stoi(r.T()) != 0;
        const auto expectGroup = static_cast<std::int32_t>(std::stoul(r.T()));
        const auto expectIndex = static_cast<std::uint8_t>(std::stoul(r.T()));
        std::int32_t group = 0xEE;
        std::uint8_t index = 0;
        const bool got = sa::DamageManager::GetComponentGroup(component, group, index);
        ok = got == expectOk && group == expectGroup && index == expectIndex;
    } else if (what == "engine") {
        const auto value = static_cast<std::uint32_t>(std::stoul(r.T()));
        const auto expected = static_cast<std::uint32_t>(std::stoul(r.T()));
        sa::DamageManager manager;
        manager.SetEngineStatus(value);
        ok = manager.engineStatus == expected;
    } else if (what == "doorstatus") {
        const int door = std::stoi(r.T());
        const auto expected = static_cast<std::uint32_t>(std::stoul(r.T()));
        sa::DamageManager manager;
        manager.doorStatus = {0, 1, 2, 3, 4, 1};
        manager.SetDoorStatus(door, 3);
        ok = manager.GetDoorStatus(door) == expected;
        for (auto status : manager.doorStatus) {
            ok = ok && status == std::stoul(r.T());
        }
    }
    if (!ok) {
        std::cerr << "table mismatch: " << line << '\n';
    }
    return ok;
}

bool ReplayCase(Reader& r, std::size_t number, std::map<std::string, int>& counts) {
    const std::string kind = r.T();
    r.T(); // the parameter count
    const auto p = r.Until("w");
    const auto w = r.Until("ent");
    const auto e = r.Until("r");
    std::vector<std::int32_t> rands;
    for (std::string t = r.T(); t != "in"; t = r.T()) {
        rands.push_back(std::stoi(t));
    }
    const auto in = r.Until("out");
    const auto resultCount = static_cast<std::size_t>(std::stoul(r.T()));
    std::vector<std::uint32_t> expected;
    for (std::size_t i = 0; i < resultCount; ++i) {
        expected.push_back(r.H());
    }
    const auto after = r.Until("used");
    const auto expectedUsed = static_cast<std::size_t>(std::stoul(r.T()));
    r.T(); // ev
    const auto eventCount = static_cast<std::size_t>(std::stoul(r.T()));
    std::vector<std::vector<std::uint32_t>> expectedEvents(eventCount);
    for (auto& event : expectedEvents) {
        event.push_back(static_cast<std::uint32_t>(std::stoul(r.T())));
        for (int i = 0; i < 9; ++i) {
            event.push_back(r.H());
        }
    }

    Scene s;
    Words reader(in, 0);
    Transfer(reader, s);
    s.damage.id = kThis;
    sa::CarDamageWorld world;
    world.timeStep = Float(w[0]);
    world.timeInMilliseconds = w[1];
    world.playerPed = Id(w[2]);
    world.playerVehicle = Id(w[3]);
    world.percentageProgress = Float(w[4]);
    world.currArea = static_cast<std::int32_t>(w[5]);
    world.smashNBoom = w[6] != 0;
    world.hasPassenger = w[7] != 0;
    world.audioVehicleType = static_cast<std::int32_t>(w[8]);
    world.wideScreen = w[9] != 0;
    // Where SpawnFlyingComponent is a stub it returns an object or null: a frame with an atomic
    // or none. The spawn cases run it: the count of temporary objects, the atomic, the
    // vehicle's visibility, the overlap with the vehicle, the camera and the component's LTM.
    const bool spawnCase = kind == "spawn";
    std::uint16_t tempObjects = spawnCase ? static_cast<std::uint16_t>(w[13]) : 0;
    world.tempObjects = &tempObjects;
    const bool spawns = spawnCase ? w[14] != 0 : w[10] != 0;
    sa::Matrix ltm;
    if (spawnCase) {
        ltm.right = Vec(w, 20);
        ltm.forward = Vec(w, 23);
        ltm.up = Vec(w, 26);
        ltm.position = Vec(w, 29);
        world.vehicleVisible = w[15] != 0;
        const bool overlap = w[16] != 0;
        world.overlapsVehicle = [overlap](const sa::FlyingComponent&) { return overlap; };
        world.cameraPosition = Vec(w, 17);
    }
    world.componentFrame = [spawns, ltm](std::int32_t, sa::Matrix& out) {
        out = ltm;
        return spawns;
    };
    world.frameCounter = w.size() > 12 ? w[12] : 0;
    const bool canBeDamaged = w[11] != 0;
    world.canBeDamaged = [canBeDamaged](std::int32_t, std::int32_t) { return canBeDamaged; };
    world.havocCaused = &s.havoc;
    world.currentChaseValue = &s.chase;
    world.vehicleTimeCounter = &s.timeCounter;
    std::size_t used = 0;
    world.rand = [&] { return used < rands.size() ? rands[used++] : (++used, 0); };
    world.entity = [&](std::int32_t id) {
        sa::CarDamager d;
        if (id < 1 || id > 3) {
            d.type = 2;
            return d;
        }
        const std::size_t at = static_cast<std::size_t>(id - 1) * 14;
        d.type = static_cast<std::uint8_t>(e[at]);
        d.status = static_cast<std::uint8_t>(e[at + 1]);
        d.modelId = static_cast<std::int16_t>(e[at + 2]);
        d.hasDriver = e[at + 3] != 0;
        d.createdBy = static_cast<std::uint8_t>(e[at + 4]);
        d.moveSpeed = Vec(e, at + 5);
        d.standing = e[at + 8] != 0;
        d.forward = Vec(e, at + 9);
        d.animMovingShiftY = Float(e[at + 12]);
        d.mass = Float(e[at + 13]);
        return d;
    };
    sa::CarDamageEvents events;
    std::vector<std::uint32_t> result{0};
    auto& car = s.car;
    auto& d = s.damage;
    if (kind == "apply") {
        result[0] = sa::ApplyComponentDamage(car, d, static_cast<std::int32_t>(p[0]), Float(p[1]), world, events);
    } else if (kind == "vd") {
        if (p.size() == 1) {
            sa::VehicleCollisionDamage(car, d, world, events);
        } else {
            sa::VehicleCollisionDamage(car, d, Float(p[0]), static_cast<std::int32_t>(p[1]), Id(p[2]), Vec(p, 3),
                                       Vec(p, 6), static_cast<std::int32_t>(p[9]), world, events);
        }
    } else if (kind == "door") {
        result[0] = sa::ProcessDoor(d.doors[p[0]], car, d, Vec(p, 1), Vec(p, 4), Vec(p, 7), world);
    } else if (kind == "impact") {
        result[0] = sa::ProcessDoorImpact(d.doors[p[0]], car, Vec(p, 1), Vec(p, 4), Vec(p, 7), world);
    } else if (kind == "open") {
        auto& door = d.doors[p[0]];
        door.Open(Float(p[1]));
        result = {Bits(door.GetAngleOpenRatio()), door.IsClosed() ? 1u : 0u, door.IsFullyOpen() ? 1u : 0u};
    } else if (kind == "swing") {
        sa::ProcessSwingingDoor(car, d, static_cast<std::int32_t>(p[0]), static_cast<std::int32_t>(p[1]), world, events);
    } else if (kind == "fire") {
        sa::ProcessCarOnFireAndExplode(car, d, world, events);
    } else if (kind == "blow") {
        sa::BlowUpCar(car, d, Id(p[0]), p[1] != 0, world, events);
    } else if (kind == "hblow") {
        sa::BlowUpHeli(car, d, Id(p[0]), world, events);
    } else if (kind == "pblow") {
        sa::BlowUpPlane(car, d, Id(p[0]), world, events);
    } else if (kind == "hfix") {
        sa::FixHeli(car, d);
    } else if (kind == "pfix") {
        sa::FixPlane(car, d);
    } else if (kind == "pvd") {
        if (p.size() == 1) {
            sa::PlaneVehicleDamage(car, d, world, events);
        } else {
            sa::PlaneVehicleDamage(car, d, Float(p[0]), static_cast<std::int32_t>(p[1]), Id(p[2]), Vec(p, 3), Vec(p, 6),
                                   static_cast<std::int32_t>(p[9]), world, events);
        }
    } else if (kind == "afire") {
        sa::ProcessCarOnFireAndExplode(car, d, world, events);
    } else if (kind == "bonnet") {
        result[0] = sa::RemoveBonnetInPedCollision(car, d, world, events) != -2;
    } else if (kind == "setdoor") {
        sa::SetDoorDamage(car, d, static_cast<std::int32_t>(p[0]), p[1] != 0, world, events);
    } else if (kind == "setpanel") {
        sa::SetPanelDamage(car, d, static_cast<std::int32_t>(p[0]), p[1] != 0, world, events);
    } else if (kind == "setbumper") {
        sa::SetBumperDamage(car, d, static_cast<std::int32_t>(p[0]), p[1] != 0, world, events);
    } else if (kind == "wreck") {
        d.manager.WreckCompletely(p[0] != 0, world.rand);
    } else if (kind == "panel") {
        auto& panel = d.panels[p[0]];
        sa::ProcessBouncingPanel(panel, car, d.nodes[static_cast<std::size_t>(panel.frameId)].frame, d.oldMoveSpeed,
                                 d.oldTurnSpeed, Float(p[1]), Float(p[2]), world);
    } else if (kind == "spawn") {
        const std::int32_t index =
            sa::SpawnFlyingComponent(car, d, static_cast<std::int32_t>(p[0]), p[1], world, events);
        if (index < 0) {
            result = {0, tempObjects};
        } else {
            const sa::FlyingComponent& f = events.flying[static_cast<std::size_t>(index)];
            const sa::PedPhysicsObject& o = f.object;
            result = {1, static_cast<std::uint32_t>(o.modelId)};
            for (const sa::Vector3& v : {f.matrix.right, f.matrix.forward, f.matrix.up, f.matrix.position,
                                         o.centreOfMass}) {
                result.insert(result.end(), {Bits(v.x), Bits(v.y), Bits(v.z)});
            }
            result.push_back(o.entityFlags | 4u);
            result.insert(result.end(), {Bits(o.mass), Bits(o.turnMass), Bits(o.airResistance), Bits(o.elasticity),
                                         Bits(o.buoyancy), o.objectType, o.objectFlags, f.removalTime});
            for (const sa::Vector3& v : {o.moveSpeed, o.turnSpeed}) {
                result.insert(result.end(), {Bits(v.x), Bits(v.y), Bits(v.z)});
            }
            result.insert(result.end(), {f.ignoresVehicle ? 1u : 0u, o.physicalFlags, tempObjects,
                                         (o.entityFlags & 4u) != 0 ? 1u : 0u});
        }
    } else if (kind == "rotate") {
        sa::Matrix m;
        m.position = {};
        sa::SetFrameRotation(m, Float(p[0]), Float(p[1]), Float(p[2]));
        result.clear();
        for (const sa::Vector3& v : {m.right, m.forward, m.up, m.position}) {
            result.insert(result.end(), {Bits(v.x), Bits(v.y), Bits(v.z)});
        }
    } else {
        std::cerr << "unknown case kind " << kind << '\n';
        return false;
    }
    ++counts[kind];
    std::ostringstream why;
    if (result != expected) {
        why << " result";
        for (auto v : result) {
            why << ' ' << Hex(v);
        }
        why << " expected";
        for (auto v : expected) {
            why << ' ' << Hex(v);
        }
    }
    const auto got = Serialize(s);
    for (std::size_t i = 0; i < got.size() && i < after.size(); ++i) {
        if (got[i] != after[i]) {
            why << " word" << i << ' ' << Hex(got[i]) << " expected " << Hex(after[i]) << " (was " << Hex(in[i]) << ')';
        }
    }
    if (got.size() != after.size()) {
        why << " state size " << got.size() << " expected " << after.size();
    }
    if (used != expectedUsed) {
        why << " rands " << used << " expected " << expectedUsed;
    }
    if (events.list.size() != expectedEvents.size()) {
        why << " events " << events.list.size() << " expected " << expectedEvents.size();
    }
    for (std::size_t i = 0; i < events.list.size() && i < expectedEvents.size(); ++i) {
        const auto& ev = events.list[i];
        using K = sa::CarDamageEvent::Kind;
        const bool culprit = ev.kind == K::StartFire || ev.kind == K::Explosion;
        const std::vector<std::uint32_t> mine{static_cast<std::uint32_t>(ev.kind),
                                              culprit ? Index(ev.a) : static_cast<std::uint32_t>(ev.a),
                                              static_cast<std::uint32_t>(ev.b), Bits(ev.f), Bits(ev.v.x), Bits(ev.v.y),
                                              Bits(ev.v.z), Bits(ev.w.x), Bits(ev.w.y), Bits(ev.w.z)};
        if (mine != expectedEvents[i]) {
            why << " event" << i << ':';
            for (auto v : mine) {
                why << ' ' << Hex(v);
            }
            why << " expected";
            for (auto v : expectedEvents[i]) {
                why << ' ' << Hex(v);
            }
        }
    }
    if (!why.str().empty()) {
        std::cerr << "case " << number << " (" << kind << "):" << why.str() << '\n';
        return false;
    }
    return true;
}

int Replay(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open " << path << '\n';
        return 1;
    }
    std::string line;
    std::size_t number = 0, cases = 0, tables = 0;
    int mismatches = 0;
    std::map<std::string, int> counts;
    while (std::getline(file, line)) {
        ++number;
        if (line.empty() || line[0] == '#') {
            continue;
        }
        Reader r{std::istringstream(line)};
        const std::string head = r.T();
        bool ok = true;
        if (head == "table") {
            ++tables;
            ok = ReplayTable(r, line);
        } else if (head == "case") {
            ++cases;
            ok = ReplayCase(r, number, counts);
        }
        if (!ok && ++mismatches >= 25) {
            std::cerr << "stopping after 25 mismatches\n";
            break;
        }
    }
    std::cout << "car damage comparison: " << cases << " cases, " << tables << " table rows, " << mismatches
              << " mismatches;";
    for (const auto& [kind, count] : counts) {
        std::cout << ' ' << kind << ' ' << count;
    }
    std::cout << '\n';
    return cases == 0 || mismatches != 0 ? 1 : 0;
}

}

// CPlayerInfo::Process's upside-down count (0x570C10): the player's car on its roof takes
// health 249 after four checks of 32 frames (2 a check under up.z -0.5), the monster truck too.
void PlayerUpsideDownChecks() {
    sa::VehiclePhysicsState car;
    sa::CarDamageState d;
    car.vehicleFlags |= 0x200000u;
    car.health = 1000.0f;
    car.matrix.up = {0.0f, 0.0f, -1.0f};
    car.moveSpeed = {0.01f, 0.0f, 0.0f};
    d.vehicleType = 0;
    d.subType = 1; // the monster truck counts as an automobile
    d.explosionVictim = 7;
    sa::PlayerUpsideDownState p;
    sa::ProcessPlayerUpsideDown(p, 33, &car, &d);
    Check(p.timesUpsideDownInARow == 0, "only every 32nd frame counts");
    for (std::uint32_t f = 32; f <= 96; f += 32) {
        sa::ProcessPlayerUpsideDown(p, f, &car, &d);
    }
    Check(p.timesUpsideDownInARow == 6 && car.health == 1000.0f, "three checks on the roof are not yet enough");
    sa::ProcessPlayerUpsideDown(p, 128, &car, &d);
    Check(p.timesUpsideDownInARow == 8 && car.health == 249.0f, "the fourth check takes health 249");
    Check(d.manager.engineStatus == 225 && d.explosionVictim == -1, "engine 225 and no explosion victim");
    car.health = 100.0f;
    sa::ProcessPlayerUpsideDown(p, 160, &car, &d);
    Check(car.health == 100.0f, "a lower health is kept");
    car.matrix.up = {0.0f, 0.8f, -0.4f};
    p = {};
    sa::ProcessPlayerUpsideDown(p, 0, &car, &d);
    Check(p.timesUpsideDownInARow == 1, "on its side past 90 degrees adds 1");
    car.moveSpeed = {0.05f, 0.0f, 0.0f};
    sa::ProcessPlayerUpsideDown(p, 0, &car, &d);
    Check(p.timesUpsideDownInARow == 0, "moving at 0.05 resets");
    car.moveSpeed = {};
    car.physicalFlags |= sa::VehiclePhysicalFlag::kSubmergedInWater;
    sa::ProcessPlayerUpsideDown(p, 0, &car, &d);
    Check(p.timesUpsideDownInARow == 0, "submerged resets");
    car.physicalFlags = 0;
    d.vehicleType = 9;
    sa::ProcessPlayerUpsideDown(p, 0, &car, &d);
    Check(p.timesUpsideDownInARow == 0, "a bike does not count");
    p.timesUpsideDownInARow = 6;
    sa::ProcessPlayerUpsideDown(p, 0, nullptr, nullptr);
    Check(p.timesUpsideDownInARow == 0, "on foot resets");
    sa::CarDamageState boat;
    boat.vehicleType = 5;
    car.health = 1000.0f;
    p.timesUpsideDownInARow = 6;
    sa::ProcessPlayerUpsideDown(p, 0, &car, &boat);
    Check(car.health == 249.0f && boat.manager.engineStatus == 0, "a boat takes the health only");
}

// Bug 288: a loose bonnet (status 3) on a car driving straight ahead at a steady speed, a 30 FPS
// time step (1.67). The wind under it (ProcessSwingingDoor, once a frame) lifts it against its low
// gravity (times the step): a closed one above about 0.55 forward speed, one already ajar at 0.3;
// at its open end above 0.4 it is torn off as a flying component (type 2, model 374) that keeps
// 0.4 of the car's speed, half of up and a turn about the car's right. The bumper bounces.
void LooseBonnetChecks() {
    using Kind = sa::CarDamageEvent::Kind;
    auto drive = [](float speed, float ajar, int frames, sa::CarDamageEvents& events, sa::CarDamageState& d,
                    int& tornAt) {
        sa::VehiclePhysicsState car;
        sa::InitCarDamage(car, d);
        for (const std::int32_t node : kNodes) {
            d.nodes[static_cast<std::size_t>(node)].present = true;
        }
        d.nodes[sa::CarNode::kBonnet].frame.position = {0.0f, 1.4f, 0.3f};
        d.manager.SetDoorStatus(sa::CarDoorId::kBonnet, 3);
        d.doors[sa::CarDoorId::kBonnet].angle = ajar;
        car.status = 0;
        car.matrix.position = {10.0f, 20.0f, 5.0f};
        car.moveSpeed = {0.0f, speed, 0.0f};
        d.oldMoveSpeed = car.moveSpeed;
        sa::CarDamageWorld world;
        world.timeStep = 50.0f / 30.0f;
        world.rand = [] { return 1; };
        static std::uint16_t temp = 0;
        temp = 0;
        world.tempObjects = &temp;
        world.componentFrame = [&car, &d](std::int32_t node, sa::Matrix& ltm) {
            ltm = sa::Multiply(car.matrix, d.nodes[static_cast<std::size_t>(node)].frame);
            return true;
        };
        tornAt = -1;
        for (int f = 0; f < frames && tornAt < 0; ++f) {
            sa::PreRenderCarDamage(car, d, world, events);
            if (d.manager.GetDoorStatus(sa::CarDoorId::kBonnet) == 4) {
                tornAt = f;
            }
        }
    };
    sa::CarDamageEvents slow, fast;
    sa::CarDamageState d;
    int tornAt = 0;
    drive(0.4f, 0.0f, 300, slow, d, tornAt);
    Check(tornAt < 0 && d.doors[sa::CarDoorId::kBonnet].angle < 0.05f, "at 0.4 a closed loose bonnet stays down");
    drive(0.36f, 0.3f, 300, slow, d, tornAt);
    Check(tornAt < 0 && d.doors[sa::CarDoorId::kBonnet].angle > 0.9f, "at 0.36 an ajar bonnet flaps open but stays on");
    drive(0.6f, 0.0f, 300, fast, d, tornAt);
    Check(tornAt >= 0 && tornAt < 60, "at 0.6 a closed loose bonnet is torn off within two seconds");
    Check(fast.flying.size() == 1, "one flying component");
    if (!fast.flying.empty()) {
        const sa::FlyingComponent& f = fast.flying[0];
        Check(f.object.modelId == 0x176 && f.type == 2 && f.object.objectType == 3, "a temporary door-type object");
        Check(f.object.moveSpeed.y > 0.23f && f.object.moveSpeed.y < 0.25f && f.object.moveSpeed.z > 0.49f,
              "it keeps 0.4 of the speed and flies up (rand & 1)");
        Check(f.object.turnSpeed.x != 0.0f, "it tumbles about the car's right");
        Check(f.removalTime == 20000u, "20 s to live for the first temporary object");
        bool event = false;
        for (const auto& e : fast.list) {
            event = event || (e.kind == Kind::FlyingComponent && e.object == 0);
        }
        Check(event, "the event names the object");
    }
    // A dented front bumper: ProcessPanel turns its frame as the car brakes.
    sa::VehiclePhysicsState car;
    sa::CarDamageState b;
    sa::InitCarDamage(car, b);
    b.nodes[sa::CarNode::kBumpFront].present = true;
    b.nodes[sa::CarNode::kBumpFront].frame.position = {0.0f, 2.2f, -0.2f};
    b.panels[0] = {static_cast<std::int16_t>(sa::CarNode::kBumpFront), 0, -0.3f, {}, {}};
    sa::CarDamageWorld world;
    world.timeStep = 1.0f;
    b.oldMoveSpeed = {0.0f, 0.3f, 0.0f};
    car.moveSpeed = {0.0f, 0.2f, 0.0f};
    car.turnSpeed = {0.02f, 0.0f, 0.0f};
    sa::ProcessBouncingPanel(b.panels[0], car, b.nodes[sa::CarNode::kBumpFront].frame, b.oldMoveSpeed, b.oldTurnSpeed,
                             -1.0f, -1.0f, world);
    const sa::Matrix& m = b.nodes[sa::CarNode::kBumpFront].frame;
    Check(b.panels[0].rotation.y != 0.0f && m.right.z == b.panels[0].rotation.y && m.right.y == b.panels[0].rotation.z,
          "the bumper's frame takes the panel's rotation");
    Check(sa::TempColModel(0x179).spheres.size() == 4 && sa::TempColModel(0x17B).spheres.size() == 2 &&
              !sa::TempColModel(400).hasCollisionVolumes,
          "the temporary collision models");
    Check(sa::TemporaryObjectExpired({60.0f, 0.0f, 0.0f}, {}, true, 99999u, 0u) &&
              sa::TemporaryObjectExpired({30.0f, 0.0f, 0.0f}, {}, false, 99999u, 0u) &&
              !sa::TemporaryObjectExpired({30.0f, 0.0f, 0.0f}, {}, true, 99999u, 0u) &&
              sa::TemporaryObjectExpired({1.0f, 0.0f, 0.0f}, {}, true, 100u, 101u),
          "ManageObject removes a temporary object far, off screen far or late");
}

int main(int argc, char** argv) {
    if (argc > 1) {
        return Replay(argv[1]);
    }
    BehaviourChecks();
    FixChecks();
    PlayerUpsideDownChecks();
    LooseBonnetChecks();
    if (failures != 0) {
        return 1;
    }
    std::cout << "car damage behaviour checks passed\n";
    return 0;
}
