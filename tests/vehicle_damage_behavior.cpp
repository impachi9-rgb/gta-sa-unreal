#include "VehicleDamage.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// CVehicle::InflictDamage (0x6D7C90) from the gta_sa.exe 1.0 US disassembly. With a fixture from
// tools/prepare_vehicle_damage_oracle.py the test replays the executable's cases bit for bit.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

sa::VehicleDamageWorld World(std::vector<std::int32_t> rands = {}) {
    sa::VehicleDamageWorld w;
    auto shared = std::make_shared<std::vector<std::int32_t>>(std::move(rands));
    auto index = std::make_shared<std::size_t>(0);
    w.rand = [shared, index]() { return *index < shared->size() ? (*shared)[(*index)++] : 0; };
    w.nearestTyre = [](float, float) { return 0; };
    return w;
}

void BehaviourChecks() {
    // The player's AK-47 bullet (46 damage) into a parked car.
    sa::DamageVehicle car;
    car.status = 4;
    sa::VehicleDamager player;
    player.id = 1;
    player.isPed = player.isPlayer = player.isFocusPlayerPed = true;
    sa::VehicleDamageEvents events;
    auto world = World({7});
    sa::InflictVehicleDamage(car, player, 30, 46.0f, {}, world, events);
    Check(car.health == 954.0f, "AK-47 takes 46 health");
    Check(events.havoc && events.costValue == 12.0f, "havoc and property cost 7 % 20 + 5");
    Check(car.lastWeaponDamageType == 30 && car.lastDamageEntity == 1, "last damage recorded");
    // Crossing 250 sets the engine on fire; reaching 0 blows the car up.
    car.health = 260.0f;
    events = {};
    sa::InflictVehicleDamage(car, player, 30, 46.0f, {}, World({0}), events);
    Check(events.engineStatusSet && car.engineStatus == 225, "engine burns below 250");
    events = {};
    sa::InflictVehicleDamage(car, player, 30, 500.0f, {}, World({0}), events);
    Check(car.health == 0.0f && events.blownUp, "destroyed");
    Check(events.crimes.size() == 1 && events.crimes[0] == 0x14, "CRIME_DESTROY_VEHICLE");
    // Bullet-proof.
    sa::DamageVehicle armoured;
    armoured.physicalFlags = sa::physical_flag::BulletProof;
    events = {};
    sa::InflictVehicleDamage(armoured, player, 30, 46.0f, {}, World(), events);
    Check(armoured.health == 1000.0f, "bullet-proof");
}

class Reader {
public:
    explicit Reader(std::istringstream& s) : s_(s) {}
    std::string T() { std::string t; s_ >> t; return t; }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(T(), nullptr, 16))); }
    std::int64_t I() { return std::stoll(T()); }
    bool B() { return I() != 0; }
    sa::Vector3 V() { const float x = F(), y = F(), z = F(); return {x, y, z}; }
    bool Ok() const { return !s_.fail(); }

private:
    std::istringstream& s_;
};

std::string Hex(float v) {
    std::ostringstream o;
    o << std::hex << std::bit_cast<std::uint32_t>(v);
    return o.str();
}

int CompareFixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open fixture " << path << '\n';
        return 1;
    }
    std::string text;
    int line = 0, cases = 0, mismatches = 0;
    const auto report = [&](const char* what, const std::string& got, const std::string& want) {
        if (++mismatches <= 40) {
            std::cerr << "line " << line << ": " << what << " got " << got << " want " << want << '\n';
        }
    };
    while (std::getline(file, text)) {
        ++line;
        if (text.empty() || text[0] == '#') continue;
        std::istringstream stream(text);
        Reader r(stream);
        if (r.T() != "damage") continue;
        sa::DamageVehicle v;
        v.matrix.right = r.V();
        v.matrix.forward = r.V();
        v.matrix.up = r.V();
        v.matrix.position = r.V();
        v.modelId = static_cast<std::int16_t>(r.I());
        v.status = static_cast<std::uint8_t>(r.I());
        v.physicalFlags = static_cast<std::uint32_t>(r.I());
        v.lawEnforcer = r.B();
        v.canBeDamaged = r.B();
        v.tyresDontBurst = r.B();
        v.rcVehicle = r.B();
        v.petrolTankIsWeakPoint = r.B();
        v.vehicleType = static_cast<std::int32_t>(r.I());
        v.subType = static_cast<std::int32_t>(r.I());
        v.health = r.F();
        v.engineStatus = static_cast<std::uint8_t>(r.I());
        v.hasDriver = r.B();
        v.driverPedType = static_cast<std::int32_t>(r.I());
        v.maxPassengers = static_cast<std::uint8_t>(r.I());
        for (int i = 0; i < 3; ++i) v.passengers[static_cast<std::size_t>(i)] = r.B();
        v.gasCap = r.V();
        const sa::Vector3 coords = r.V();
        v.appearance = static_cast<std::uint8_t>(r.I());
        const auto tyre = static_cast<std::int32_t>(r.I());
        const float progress = r.F();
        const auto weapon = static_cast<std::int32_t>(r.I());
        const float intensity = r.F();
        sa::VehicleDamager d;
        d.id = static_cast<std::int32_t>(r.I());
        d.isPed = r.B();
        d.isPlayer = r.B();
        d.isFocusPlayerPed = r.B();
        d.isFocusPlayerVehicle = r.B();
        d.inBike = r.B();
        std::vector<std::int32_t> rands;
        const bool playerExists = r.B(), vehicleExists = r.B(), attached = r.B();
        for (int i = 0; i < 4; ++i) rands.push_back(static_cast<std::int32_t>(r.I()));
        auto w = World(rands);
        w.focusPlayerExists = playerExists;
        w.focusPlayerVehicleExists = vehicleExists;
        w.focusPlayerAttachedToVehicle = attached;
        w.percentageProgress = progress;
        std::vector<std::string> nearest;
        w.nearestTyre = [&](float x, float y) {
            nearest.push_back("nearest " + Hex(x) + " " + Hex(y));
            return tyre;
        };
        int used = 0;
        auto base = w.rand;
        w.rand = [&]() { ++used; return base(); };
        if (r.T() != "=") throw std::runtime_error("expected =");
        const float wantHealth = r.F();
        const auto wantLast = r.I();
        const bool wantLastDamager = r.B();
        const auto wantBomb = r.I();
        const bool wantDetonator = r.B(), wantVictim = r.B();
        const auto wantEngine = r.I();
        const auto wantHavoc = r.I();
        const float wantChase = r.F();
        const auto wantRands = r.I();
        const auto eventCount = r.I();
        std::vector<std::string> want;
        for (std::int64_t i = 0; i < eventCount; ++i) {
            std::string kind = r.T();
            if (kind == "stat") { const auto a = r.T(); const auto b = r.T(); kind += " " + a + " " + b; }
            else if (kind == "nearest") { const auto a = r.T(); const auto b = r.T(); kind += " " + a + " " + b; }
            else if (kind == "burst") { const auto a = r.T(); const auto b = r.T(); kind += " " + a + " " + b; }
            else if (kind != "blowup") { kind += " " + r.T(); }
            want.push_back(kind);
        }
        if (!r.Ok()) {
            std::cerr << "line " << line << ": malformed\n";
            return 1;
        }
        sa::VehicleDamageEvents e;
        sa::InflictVehicleDamage(v, d, weapon, intensity, coords, w, e);
        std::vector<std::string> got;
        if (e.costStat) {
            std::ostringstream o;
            o << "stat 125 " << Hex(e.costValue);
            got.push_back(o.str());
        }
        for (std::size_t i = 0; i < e.tyreBursts.size(); ++i) {
            if (i < nearest.size()) got.push_back(nearest[i]);
            got.push_back("burst " + std::to_string(e.tyreBursts[i].first) + " " + std::to_string(e.tyreBursts[i].second ? 1 : 0));
        }
        for (const auto seat : e.damageEvents) got.push_back("event " + std::to_string(seat));
        for (const auto crime : e.crimes) got.push_back("crime " + std::to_string(crime));
        if (e.blownUp) got.push_back("blowup");
        if (e.wantedLevel) got.push_back("wanted 1");
        if (std::bit_cast<std::uint32_t>(v.health) != std::bit_cast<std::uint32_t>(wantHealth)) report("health", Hex(v.health), Hex(wantHealth));
        if (v.lastWeaponDamageType != wantLast) report("lastWeapon", std::to_string(v.lastWeaponDamageType), std::to_string(wantLast));
        if ((v.lastDamageEntity >= 0) != wantLastDamager) report("lastDamager", "", "");
        if (v.bombTimer != wantBomb) report("bombTimer", std::to_string(v.bombTimer), std::to_string(wantBomb));
        if ((v.whoDetonatedMe >= 0) != wantDetonator) report("detonator", "", "");
        if ((v.explosionVictim >= 0) != wantVictim) report("explosionVictim", "", "");
        if (v.engineStatus != wantEngine) report("engine", std::to_string(v.engineStatus), std::to_string(wantEngine));
        if ((e.havoc ? 2 : 0) != wantHavoc) report("havoc", std::to_string(e.havoc), std::to_string(wantHavoc));
        if ((e.havoc ? 1.0f : 0.0f) != wantChase) report("chase", "", Hex(wantChase));
        if (used != wantRands) report("rands", std::to_string(used), std::to_string(wantRands));
        // The exe's order: stat, tyre, events, crime, blow-up / timer, wanted. Compare as lists.
        std::string g, wl;
        for (const auto& s : got) g += s + "; ";
        for (const auto& s : want) wl += s + "; ";
        if (g != wl) report("events", g, wl);
        ++cases;
    }
    if (mismatches) {
        std::cerr << mismatches << " mismatches in " << cases << " cases\n";
        return 1;
    }
    std::cout << "Vehicle damage matches the executable on " << cases << " cases.\n";
    return cases > 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    BehaviourChecks();
    if (failures) {
        return 1;
    }
    std::cout << "Vehicle damage behaviour checks passed.\n";
    if (argc > 1) {
        try {
            return CompareFixture(argv[1]);
        } catch (const std::exception& e) {
            std::cerr << "fixture: " << e.what() << '\n';
            return 1;
        }
    }
    return 0;
}
