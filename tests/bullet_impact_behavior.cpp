#include "BulletImpact.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// CWeapon::DoBulletImpact (0x73B550) from the gta_sa.exe 1.0 US disassembly. With a fixture from
// tools/prepare_bullet_impact_oracle.py the test replays the executable's calls in order.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::string Hex(float v) {
    std::ostringstream o;
    o << std::hex << std::setfill('0');
    o.width(8);
    o << std::bit_cast<std::uint32_t>(v);
    return o.str();
}

std::string Vec(const sa::Vector3& v) { return Hex(v.x) + " " + Hex(v.y) + " " + Hex(v.z); }

sa::BulletImpactWorld DefaultWorld() {
    sa::BulletImpactWorld w;
    w.sphereVisible = [](const sa::Vector3&) { return true; };
    w.currentLighting = [](std::uint8_t) { return 0.5f; };
    w.burstTyre = [](std::int32_t) { return true; };
    w.localDirection = [](float, float) { return 0; };
    w.damageEvent = [](std::int32_t, std::int32_t, std::int32_t) { return true; };
    return w;
}

void BehaviourChecks() {
    // The player's AK-47 bullet into a parked car: InflictDamage with weapon.dat's 30.
    sa::WeaponInfo info;
    info.damage = 30;
    sa::ImpactEntity player;
    player.id = 1;
    player.type = 3;
    player.isPlayer = true;
    player.hasPlayerData = true;
    sa::ImpactEntity car;
    car.id = 2;
    car.type = 2;
    car.status = 4;
    car.health = 1000.0f;
    car.mass = 1500.0f;
    sa::ColPoint hit;
    hit.point = {0.0f, 10.0f, 1.0f};
    hit.normal = {0.0f, -1.0f, 0.0f};
    auto world = DefaultWorld();
    std::vector<sa::ImpactCallRecord> calls;
    sa::DoBulletImpact(info, 30, player, &car, {0.0f, 0.0f, 1.0f}, {0.0f, 20.0f, 1.0f}, hit, 0, world, calls);
    bool inflicted = false, force = false;
    for (const auto& c : calls) {
        inflicted |= c.call == sa::ImpactCall::InflictDamage && c.f == 30.0f;
        force |= c.call == sa::ImpactCall::ApplyForce && c.u.y == 10.0f;
    }
    Check(inflicted, "the car takes the weapon's damage");
    Check(force, "a 1500 kg car is pushed by 10 along the bullet");
    Check(calls.back().call == sa::ImpactCall::Shake, "the player's pad shakes last");
}

class Reader {
public:
    explicit Reader(std::istringstream& s) : s_(s) {}
    std::string T() { std::string t; s_ >> t; return t; }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(T(), nullptr, 16))); }
    std::int64_t I() { return std::stoll(T()); }
    bool B() { return I() != 0; }
    sa::Vector3 V() { const float x = F(), y = F(), z = F(); return {x, y, z}; }

private:
    std::istringstream& s_;
};

bool ReadEntity(Reader& r, sa::ImpactEntity& e, std::int32_t id) {
    if (!r.B()) {
        return false;
    }
    e.id = id;
    e.type = static_cast<std::uint8_t>(r.I());
    e.status = static_cast<std::uint8_t>(r.I());
    e.position = r.V();
    e.modelId = static_cast<std::int16_t>(r.I());
    e.physicalFlags = static_cast<std::uint32_t>(r.I());
    e.pedType = static_cast<std::int32_t>(r.I());
    e.health = r.F();
    e.noCriticalHits = r.B();
    e.contactSurfaceBrightness = r.F();
    e.hasPlayerData = r.B();
    e.canBeDamaged = r.B();
    e.mass = r.F();
    e.hasDriver = r.B();
    e.maxPassengers = static_cast<std::uint8_t>(r.I());
    for (int i = 0; i < 3; ++i) e.passengers[static_cast<std::size_t>(i)] = r.B();
    e.colDamageEffect = static_cast<std::uint8_t>(r.I());
    e.gunBreakMode = static_cast<std::int32_t>(r.I());
    e.smashMultiplier = r.F();
    e.colDamageMultiplier = r.F();
    e.uprootLimit = r.F();
    e.isStatic = r.B();
    // The fixture's vehicle and object health share the field; the ped's too.
    e.isPlayer = e.type == 3 && (e.pedType == 0 || e.pedType == 1);
    if (e.type != 3) {
        e.hasPlayerData = false;
    }
    return true;
}

std::string Format(const sa::ImpactCallRecord& c) {
    using K = sa::ImpactCall;
    switch (c.call) {
    case K::Crime: return "crime " + std::to_string(c.a);
    case K::Trace: return "trace " + Vec(c.u) + " " + Vec(c.v);
    case K::StatIncrement: return "stat " + std::to_string(c.a) + " " + Hex(c.f);
    case K::BurstTyre: return "burst " + std::to_string(c.entity) + " " + std::to_string(c.a) + " " + std::to_string(c.b);
    case K::WeaponHitStat: return "weaponhit " + std::to_string(c.a);
    case K::BulletHitAudio: return "audio " + std::to_string(c.a) + " " + Hex(c.f);
    case K::DamageEvent: return "damage " + std::to_string(c.a) + " " + std::to_string(c.b) + " " +
        std::to_string(static_cast<std::int32_t>(c.f));
    case K::Blood: return "blood " + std::to_string(c.a) + " " + Hex(c.f);
    case K::Glass: return "glass";
    case K::ImpactFx: return "impactfx " + std::to_string(c.a) + " " + std::to_string(c.b) + " " + Hex(c.f);
    case K::TyreBurstFx: return "tyrefx";
    case K::VehicleEvent: return "vehicleevent " + std::to_string(c.a);
    case K::InflictDamage: return "inflict " + Hex(c.f);
    case K::ApplyForce: return "force " + Vec(c.u) + " " + Vec(c.v);
    case K::LastBuildingShot: return "lastbuilding " + std::to_string(c.a);
    case K::ObjectDamage: return "objectdamage " + Hex(c.f);
    case K::SetNotStatic: return "notstatic";
    case K::Shake: return "shake " + std::to_string(c.a) + " " + Vec(c.u);
    }
    return "?";
}

int CompareFixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open fixture " << path << '\n';
        return 1;
    }
    std::string text;
    int line = 0, cases = 0, mismatches = 0;
    while (std::getline(file, text)) {
        ++line;
        if (text.rfind("impact ", 0) != 0) continue;
        const auto split = text.find(" = ");
        std::istringstream stream(text.substr(0, split));
        const std::string want = split == std::string::npos ? "" : text.substr(split + 3);
        Reader r(stream);
        r.T();
        const auto weapon = static_cast<std::int32_t>(r.I());
        r.I(); // the firer's skill picks the info row; the oracle's GetWeaponInfo returns one row
        sa::WeaponInfo info;
        info.damage = static_cast<std::uint16_t>(static_cast<std::int16_t>(r.I()));
        sa::ImpactEntity firer, victim, targeted;
        ReadEntity(r, firer, 1);
        const bool hasVictim = ReadEntity(r, victim, 2);
        if (ReadEntity(r, targeted, 3)) firer.targeted = &targeted;
        const sa::Vector3 start = r.V(), end = r.V();
        sa::ColPoint hit;
        hit.point = r.V();
        hit.normal = r.V();
        hit.surfaceB = static_cast<std::uint8_t>(r.I());
        hit.pieceB = static_cast<std::uint8_t>(r.I());
        hit.lightingB = static_cast<std::uint8_t>(r.I());
        const auto incremental = static_cast<std::int32_t>(r.I());
        sa::BulletImpactWorld w = DefaultWorld();
        w.activeCameraMode = static_cast<std::int16_t>(r.I());
        w.processingLevel = static_cast<std::int32_t>(r.I());
        w.focusPlayerPosition = r.V();
        w.statBulletsFired = r.F();
        w.statBulletsThatHit = r.F();
        const bool sameGroup = r.B();
        w.blood = r.B();
        const bool visible = r.B();
        const auto direction = static_cast<std::int32_t>(r.I());
        const bool eventResult = r.B(), burstResult = r.B();
        victim.sameGroupAsFirer = targeted.sameGroupAsFirer = sameGroup;
        w.sphereVisible = [visible](const sa::Vector3&) { return visible; };
        w.currentLighting = [](std::uint8_t x) { return static_cast<float>(0.25 + 0.01 * x); };
        w.burstTyre = [burstResult](std::int32_t) { return burstResult; };
        std::vector<std::string> extra;
        w.localDirection = [&](float x, float y) {
            extra.push_back("localdir " + Hex(x) + " " + Hex(y));
            return direction;
        };
        w.damageEvent = [eventResult](std::int32_t, std::int32_t, std::int32_t) { return eventResult; };
        std::vector<sa::ImpactCallRecord> calls;
        sa::DoBulletImpact(info, weapon, firer, hasVictim ? &victim : nullptr, start, end, hit, incremental, w, calls);
        std::string got;
        std::size_t local = 0;
        for (const auto& c : calls) {
            // The local direction is asked just before the damage event.
            if (c.call == sa::ImpactCall::DamageEvent && local < extra.size()) {
                got += (got.empty() ? "" : "; ") + extra[local++];
            }
            if (c.call == sa::ImpactCall::LastBuildingShot) continue;
            got += (got.empty() ? "" : "; ") + Format(c);
        }
        for (const auto& c : calls) {
            // The oracle sees the model in CPlayerPedData after the call; -1 looks unchanged.
            if (c.call == sa::ImpactCall::LastBuildingShot && c.a != -1) got += (got.empty() ? "" : "; ") + Format(c);
        }
        if (got != want && ++mismatches <= 20) {
            std::cerr << "line " << line << ":\n  got  " << got << "\n  want " << want << '\n';
        }
        ++cases;
    }
    if (mismatches) {
        std::cerr << mismatches << " mismatches in " << cases << " cases\n";
        return 1;
    }
    std::cout << "Bullet impacts match the executable on " << cases << " cases.\n";
    return cases > 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    BehaviourChecks();
    if (failures) {
        return 1;
    }
    std::cout << "Bullet impact behaviour checks passed.\n";
    return argc > 1 ? CompareFixture(argv[1]) : 0;
}
