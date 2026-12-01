// A rider thrown off a bike (KnockOffBike.h): CBike::VehicleDamage with DamageKnockOffRider,
// CEventKnockOffBike::CalcForcesAndAnims and SetPedSafePosition, CPed::GetLocalDirection, compared
// bit for bit with tools/prepare_knock_off_bike_oracle.py. Without a fixture only the headless
// behaviour checks run.
#include "KnockOffBike.h"
#include "PedJump.h"
#include "PedPhysics.h"
#include "Weather.h"

#include <bit>
#include <cmath>
#include <deque>
#include <fstream>
#include <iostream>
#include <map>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {
unsigned failures{}, checks{};
std::string where;
std::map<std::string, unsigned> byText;
void Check(bool condition, const char* text) {
    ++checks;
    if (!condition) ++byText[text];
    if (!condition && failures++ < 40) std::cerr << where << ": " << text << '\n';
}
float F(std::istream& in) {
    std::uint32_t bits{};
    in >> bits;
    return std::bit_cast<float>(bits);
}
std::uint32_t U(std::istream& in) { std::uint32_t u{}; in >> u; return u; }
int I(std::istream& in) { int i{}; in >> i; return i; }
std::uint32_t B(float f) { return std::bit_cast<std::uint32_t>(f); }
sa::Vector3 V(std::istream& in) { const float x = F(in), y = F(in), z = F(in); return {x, y, z}; }
sa::Matrix M(std::istream& in, int count) {
    float v[16]{};
    for (int i = 0; i < count; ++i) v[i] = F(in);
    sa::Matrix m;
    m.right = {v[0], v[1], v[2]};
    m.forward = {v[4], v[5], v[6]};
    m.up = {v[8], v[9], v[10]};
    m.position = {v[12], v[13], v[14]};
    return m;
}
void CheckVector(std::istream& in, const sa::Vector3& v, const char* text) {
    const std::uint32_t x = U(in), y = U(in), z = U(in);
    Check(x == B(v.x) && y == B(v.y) && z == B(v.z), text);
}

sa::BikeRiderForKnockOff Rider(std::istream& in) {
    sa::BikeRiderForKnockOff r;
    r.present = I(in) != 0;
    r.driving = I(in) != 0;
    r.ridingSkill = F(in);
    r.cantBeKnockedOff = static_cast<std::uint8_t>(I(in));
    r.beHitTask = I(in) != 0;
    r.cop = I(in) != 0;
    r.player = I(in) != 0;
    r.currentRotation = F(in);
    return r;
}

void VehicleDamage(std::istringstream& in, std::istream& file) {
    sa::VehiclePhysicsState bike;
    bike.modelId = I(in);
    const int subtype = I(in);
    bike.kind = subtype == 10 ? sa::VehicleKind::Bmx : sa::VehicleKind::Bike;
    bike.subTypeOverride = subtype == 2 ? 2 : 0;
    bike.status = static_cast<std::uint8_t>(I(in));
    bike.mass = F(in);
    bike.damageIntensity = F(in);
    bike.lastCollisionImpactVelocity = V(in);
    bike.moveSpeed = V(in);
    bike.health = F(in);
    bike.handling.collisionDamageMultiplier = F(in);
    bike.bike.flags = static_cast<std::uint8_t>(I(in));
    bike.vehicleFlags = U(in);
    bike.physicalFlags = U(in);
    bike.bike.blowUpTimer = 7.0f;
    sa::BikeDamager damager;
    damager.type = static_cast<std::uint8_t>(I(in));
    damager.playerVehicle = I(in) != 0;
    damager.createdByMission = I(in) != 0;
    damager.hasDriver = I(in) != 0;
    sa::BikeDamageWorld world;
    world.playerVehicle = I(in) != 0;
    world.playerHasVehicle = I(in) != 0;
    world.playerVehicleMoveSpeed = V(in);
    if (world.playerVehicle) world.playerVehicleMoveSpeed = bike.moveSpeed;
    world.progressComplete = I(in) != 0;
    world.playerOnStairs = I(in) != 0;
    bike.matrix = M(in, 16);
    const sa::BikeRiderForKnockOff driver = Rider(in), passenger = Rider(in);
    const sa::BikeDamageResult r = sa::BikeVehicleDamage(bike, damager, driver, passenger, world);
    std::string line;
    std::getline(file, line);
    std::istringstream out(line);
    std::string tag;
    out >> tag;
    Check(U(out) == B(bike.health), "health");
    Check(U(out) == bike.bike.flags, "bike flags");
    Check(U(out) == B(bike.bike.blowUpTimer), "burning timer");
    Check(U(out) == (r.recordedDamager ? 0x31u : 0u), "last weapon damage type");
    Check(U(out) == (r.wantedLevelNoDrop ? 1u : 0u), "wanted level");
    Check(U(out) == (r.driverSays ? 1u : 0u), "say");
    const unsigned events = U(out);
    Check(events == unsigned(r.driverEvent) + unsigned(r.passengerEvent), "event count");
    std::vector<sa::KnockOffBikeEvent> mine;
    if (r.driverEvent) mine.push_back(r.driver);
    if (r.passengerEvent) mine.push_back(r.passenger);
    for (unsigned n = 0; n < events; ++n) {
        std::getline(file, line);
        if (n >= mine.size()) continue;
        std::istringstream e(line);
        e >> tag;
        const sa::KnockOffBikeEvent& k = mine[n];
        CheckVector(e, k.moveSpeed, "event speed");
        CheckVector(e, k.collisionImpactVelocity, "event impact");
        Check(U(e) == B(k.damageIntensity), "event intensity");
        Check(U(e) == B(k.damage), "event damage");
        Check(U(e) == k.type, "event type");
        Check(U(e) == k.direction, "event direction");
        Check(U(e) == std::uint32_t(k.time), "event time");
        Check(U(e) == 0u, "event ped");
        Check(U(e) == unsigned(k.victimDriver), "event victim driver");
        Check(U(e) == unsigned(k.forceKnockOff), "event force");
        Check(U(e) == 1u, "event vehicle");
    }
}

void Forces(std::istringstream& in, std::istream& file) {
    sa::KnockOffBikeEvent e;
    e.type = static_cast<std::uint8_t>(I(in));
    e.direction = static_cast<std::uint8_t>(I(in));
    const int kind = I(in), subtype = I(in), wheels = I(in);
    sa::PedPhysicsState ped;
    ped.physicalFlags = U(in);
    sa::CrtRandom random(U(in));
    sa::VehiclePhysicsState bike;
    bike.kind = subtype == 10 ? sa::VehicleKind::Bmx : sa::VehicleKind::Bike;
    bike.matrix = M(in, 12);
    bike.moveSpeed = V(in);
    e.moveSpeed = V(in);
    e.collisionImpactVelocity = V(in);
    ped.moveSpeed = V(in);
    e.damageIntensity = F(in);
    bike.mass = F(in);
    ped.mass = F(in);
    ped.pedFlags = {};
    const std::uint8_t contacts = (kind == 9 || kind == 0) ? static_cast<std::uint8_t>(wheels) : 0;
    const std::int32_t anim = sa::KnockOffBikeForcesAndAnims(e, bike, contacts, ped, random);
    std::string line;
    std::getline(file, line);
    std::istringstream out(line);
    std::string tag;
    out >> tag;
    Check(I(out) == anim, "anim");
    CheckVector(out, ped.moveSpeed, "ped speed");
    Check(U(out) == ped.pedFlags[1], "ped flags");
    Check(I(out) == random.Next(), "random state");
}

struct World final : sa::KnockOffBikeWorld {
    std::deque<int> answers;
    bool ok{};
    sa::Vector3 where{};
    std::vector<std::pair<char, std::array<std::uint32_t, 3>>> asked;
    bool PedCollides(const sa::PedPhysicsState& ped) override {
        const auto& p = ped.matrix.position;
        asked.push_back({'C', {B(p.x), B(p.y), B(p.z)}});
        const int a = answers.empty() ? 0 : answers.front();
        if (!answers.empty()) answers.pop_front();
        return a != 0;
    }
    bool LineOfSightClear(const sa::Vector3&, const sa::Vector3& to) override {
        asked.push_back({'L', {B(to.x), B(to.y), B(to.z)}});
        const int a = answers.empty() ? 1 : answers.front();
        if (!answers.empty()) answers.pop_front();
        return a != 0;
    }
    bool PositionPedOutOfCollision(sa::PedPhysicsState& ped, std::int32_t door, bool closest) override {
        asked.push_back({'P', {std::uint32_t(door), std::uint32_t(closest), 0}});
        if (ok) ped.matrix.position = where;
        return ok;
    }
};

void SafePosition(std::istringstream& in, std::istream& file) {
    sa::KnockOffBikeSafePosition s;
    s.vehicleType = I(in);
    sa::KnockOffBikeEvent e;
    e.victimDriver = I(in) != 0;
    e.forcedPed = I(in) != 0;
    e.type = static_cast<std::uint8_t>(I(in));
    sa::PedPhysicsState ped;
    ped.health = F(in);
    World world;
    for (int i = 0; i < 8; ++i) world.answers.push_back(I(in));
    world.ok = I(in) != 0;
    world.where = V(in);
    ped.matrix.position = V(in);
    ped.pedFlags = {0x103u, 0u, 0u, 0u};
    sa::VehiclePhysicsState bike;
    bike.matrix = M(in, 16);
    s.seated = M(in, 16);
    const bool placed = sa::SetKnockOffPedSafePosition(e, bike, s, ped, world);
    std::string line;
    std::getline(file, line);
    std::istringstream out(line);
    std::string tag;
    out >> tag;
    Check(I(out) == int(placed), "placed");
    const sa::Matrix& m = ped.matrix;
    const float values[16]{m.right.x, m.right.y, m.right.z, 0, m.forward.x, m.forward.y, m.forward.z, 0,
                           m.up.x, m.up.y, m.up.z, 0, m.position.x, m.position.y, m.position.z, 0};
    for (int i = 0; i < 16; ++i) {
        const std::uint32_t expected = U(out);
        if (i % 4 != 3) Check(expected == B(values[i]), "ped matrix");
    }
    Check(U(out) == B(ped.currentRotation), "current rotation");
    Check(U(out) == B(ped.aimingRotation), "aiming rotation");
    Check(U(out) == ped.pedFlags[0], "ped flags 0");
    Check(U(out) == ped.pedFlags[1], "ped flags 1");
    const unsigned asked = U(out);
    Check(asked == world.asked.size(), "world questions");
    for (unsigned n = 0; n < asked; ++n) {
        std::getline(file, line);
        if (n >= world.asked.size()) continue;
        std::istringstream a(line);
        std::string kind;
        a >> tag >> kind;
        Check(kind[0] == world.asked[n].first, "question kind");
        for (int i = 0; i < 3; ++i) {
            const std::uint32_t expected = U(a);
            if (expected != world.asked[n].second[i] && failures < 12)
                std::cerr << "  " << kind << " " << n << "/" << i << " exe " << std::bit_cast<float>(expected)
                          << " port " << std::bit_cast<float>(world.asked[n].second[i]) << '\n';
            Check(expected == world.asked[n].second[i], "question value");
        }
    }
}

void Behaviour() {
    where = "behaviour";
    sa::VehiclePhysicsState bike;
    bike.moveSpeed = {0.1f, 0.2f, 0.0f};
    const sa::KnockOffBikeEvent e = sa::RiderAnimsKnockOffEvent(bike, true);
    Check(e.type == sa::knock_off_type::SkidBackFallR && e.direction == 2 && e.victimDriver, "rider anims event");
    Check(e.collisionImpactVelocity.z == 1.0f && e.damage == 0.0f, "rider anims impact");
    // ComputeKnockOffBikeResponse: alive - fall and get up with the event's time; dead - die.
    auto r = sa::ComputeKnockOffBikeResponseTask(e, 0x6A, 100.0f);
    Check(r.kind == sa::KnockOffBikeResponse::Kind::FallAndGetUp && r.animId == 0x6A && r.animGroup == 0, "fall");
    r = sa::ComputeKnockOffBikeResponseTask(e, 0xBF, 0.0f);
    Check(r.kind == sa::KnockOffBikeResponse::Kind::Die && r.animId == 0x19, "die by direction");
    sa::KnockOffBikeEvent none = e;
    none.type = sa::knock_off_type::None;
    Check(sa::ComputeKnockOffBikeResponseTask(none, 0xBF, 50.0f).kind == sa::KnockOffBikeResponse::Kind::None, "none");
    sa::KnockOffBikeEvent fall = e;
    fall.type = sa::knock_off_type::Fall;
    Check(sa::ComputeKnockOffBikeResponseTask(fall, 0x78, 50.0f).kind == sa::KnockOffBikeResponse::Kind::InAirAndLand,
          "fall type");
    Check(!sa::KnockOffBikeAffectsPed(e, true, true, 12, 0), "ghost bike");
    Check(!sa::KnockOffBikeAffectsPed(e, true, true, 0, sa::cant_be_knocked_off::Never), "never");
    Check(sa::KnockOffBikeAffectsPed(e, true, true, 0, sa::cant_be_knocked_off::AlwaysHard), "hard");
    Check(!sa::KnockOffBikeAffectsPed(e, false, true, 0, 0), "dead");
}
}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::cerr << "no fixture " << argv[1] << '\n';
            return 1;
        }
        std::string line;
        std::size_t counts[4]{};
        std::size_t n{};
        while (std::getline(file, line)) {
            std::istringstream in(line);
            std::string tag;
            in >> tag;
            where = "line " + std::to_string(++n) + " " + tag;
            if (tag == "V") { VehicleDamage(in, file); ++counts[0]; }
            else if (tag == "F") { Forces(in, file); ++counts[1]; }
            else if (tag == "S") { SafePosition(in, file); ++counts[2]; }
            else if (tag == "D") {
                const float x = F(in), y = F(in), rotation = F(in);
                Check(I(in) == sa::PedLocalDirection(x, y, rotation), "local direction");
                ++counts[3];
            }
        }
        std::cout << "vehicle damage " << counts[0] << ", forces " << counts[1] << ", safe position " << counts[2]
                  << ", local direction " << counts[3] << '\n';
    }
    for (const auto& [text, count] : byText) std::cerr << text << ": " << count << '\n';
    std::cout << checks - failures << '/' << checks << " checks\n";
    return failures == 0 ? 0 : 1;
}
