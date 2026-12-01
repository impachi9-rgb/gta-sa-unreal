// Bloody footprints and shots at peds in vehicles against the executable
// (tools/prepare_bodies_oracle.py, docs/notes/blood.ru.md, docs/notes/vehicle-occupant-shot.ru.md):
// the ped's flags and count, every permanent shadow, the occupant hit and its colpoint, the step-out
// test and CTaskComplexDieInCar's decisions with the autopilot, bit for bit.
#include "Blood.h"
#include "PedJump.h"
#include "VehicleOccupantShot.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace sa;

constexpr std::int32_t kTexture = 0x00ABCDEF; // the oracle's gpBloodPoolTex

std::vector<std::string> Words(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string w;
    while (in >> w) {
        out.push_back(w);
    }
    return out;
}

std::vector<std::string> Split(const std::string& text, const std::string& by) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = text.find(by, start);
        std::string part = text.substr(start, at == std::string::npos ? std::string::npos : at - start);
        const auto a = part.find_first_not_of(' ');
        const auto b = part.find_last_not_of(' ');
        out.push_back(a == std::string::npos ? std::string() : part.substr(a, b - a + 1));
        if (at == std::string::npos) {
            return out;
        }
        start = at + by.size();
    }
}

float F(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }
std::uint32_t U(const std::string& text) { return static_cast<std::uint32_t>(std::stoul(text)); }
std::int32_t X(const std::string& hex) { return static_cast<std::int32_t>(std::stol(hex, nullptr, 16)); }
std::string H(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}
std::string Hx(std::int32_t v) {
    char text[16];
    std::snprintf(text, sizeof text, "%x", static_cast<unsigned>(v));
    return text;
}
Vector3 V(const std::vector<std::string>& w, std::size_t i) { return {F(w[i]), F(w[i + 1]), F(w[i + 2])}; }
std::string Hv(const Vector3& v) { return H(v.x) + " " + H(v.y) + " " + H(v.z); }

std::string Permanent(const PermanentShadows& list) {
    std::string out;
    for (std::size_t i = 0; i < list.shadows.size(); ++i) {
        const PermanentShadow& s = list.shadows[i];
        if (s.type == 0 && s.texture == 0) {
            continue;
        }
        if (!out.empty()) {
            out += " ; ";
        }
        out += std::to_string(i) + " " + Hv(s.position) + " " + H(s.frontX) + " " + H(s.frontY) + " " + H(s.sideX) + " " +
               H(s.sideY) + " " + H(s.zDistance) + " " + H(s.scale) + " " + std::to_string(s.creationTime) + " " +
               std::to_string(s.lifeTime) + " " +
               std::to_string(s.texture == shadow_texture::BloodPool ? kTexture : s.texture) + " " +
               std::to_string(s.intensity) + " " + std::to_string(s.type) + " " + std::to_string(s.red) + " " +
               std::to_string(s.green) + " " + std::to_string(s.blue);
    }
    return out;
}

PedPhysicsState Ped(std::uint32_t flags, std::uint32_t count, const Vector3& right, const Vector3& forward) {
    PedPhysicsState ped;
    ped.pedFlags[0] = flags;
    ped.deathTime = count;
    ped.matrix.right = right;
    ped.matrix.forward = forward;
    return ped;
}

std::string Foot(const std::vector<std::string>& w) {
    const std::uint32_t time = U(w[1]);
    const bool blood = w[2] == "1", left = w[3] == "1", prerender = w[4] == "1", offscreen = w[5] == "1";
    PedPhysicsState ped = Ped(U(w[6]), U(w[7]), V(w, 11), V(w, 14));
    PermanentShadows shadows;
    const bool gate = prerender && !offscreen;
    BloodyFootprint(ped, V(w, 8), gate, blood, shadows, time);
    return std::string(gate ? (left ? "43" : "53") : "-") + " " + std::to_string(ped.pedFlags[0]) + " " +
           std::to_string(ped.deathTime) + " | " + Permanent(shadows);
}

std::string Tick(const std::vector<std::string>& w) {
    PedPhysicsState ped = Ped(U(w[1]), U(w[2]), {}, {});
    TickBloodyFootprints(ped);
    return std::to_string(ped.pedFlags[0]) + " " + std::to_string(ped.deathTime);
}

std::string Jump(const std::vector<std::string>& w) {
    const std::uint32_t time = U(w[1]);
    const bool blood = w[2] == "1";
    PedPhysicsState ped = Ped(U(w[3]), U(w[4]), V(w, 11), V(w, 14));
    const bool runs = (ped.pedFlags[0] & PedFlag::kDoBloodyFootprints) != 0 && blood;
    PermanentShadows shadows;
    JumpBloodyFootprints(ped, V(w, 5), V(w, 8), blood, shadows, time);
    return std::string(runs ? "1 2" : "-") + " " + std::to_string(ped.pedFlags[0]) + " " + std::to_string(ped.deathTime) +
           " | " + Permanent(shadows);
}

std::string Dead(const std::string& line) {
    const auto halves = Split(line, " = ");
    const auto head = Split(halves[0], " | ");
    const auto w = Words(head[0]);
    const std::uint32_t time = U(w[1]);
    const bool blood = w[2] == "1";
    DeadPedBlood task;
    task.deathTime = time - U(w[3]);
    task.drowned = (U(w[4]) & 2u) != 0;
    const Vector3 body = V(w, 5);
    std::vector<PedPhysicsState> peds;
    std::vector<bool> present;
    const auto slots = Split(head[1], " ; ");
    peds.reserve(slots.size());
    for (const std::string& s : slots) {
        const auto p = Words(s);
        present.push_back(p[0] != "-");
        PedPhysicsState ped;
        if (p[0] != "-") {
            ped.matrix.position = V(p, 0);
            ped.pedFlags[0] = U(p[3]);
            ped.deathTime = U(p[4]);
        }
        peds.push_back(ped);
    }
    std::vector<PedPhysicsState*> scanned;
    for (std::size_t i = 0; i < peds.size(); ++i) {
        scanned.push_back(present[i] ? &peds[i] : nullptr);
    }
    MarkBloodyFootprints(task, body, time, blood, scanned);
    std::string out;
    for (std::size_t i = 0; i < peds.size(); ++i) {
        if (i) {
            out += " ; ";
        }
        out += present[i] ? std::to_string(peds[i].pedFlags[0]) + " " + std::to_string(peds[i].deathTime) : "-";
    }
    return out;
}

ColPoint Point(const std::vector<std::string>& w, std::size_t i) {
    ColPoint p;
    p.point = V(w, i);
    p.normal = V(w, i + 3);
    p.surfaceA = static_cast<std::uint8_t>(U(w[i + 6]));
    p.pieceA = static_cast<std::uint8_t>(U(w[i + 7]));
    p.lightingA = static_cast<std::uint8_t>(U(w[i + 8]));
    p.surfaceB = static_cast<std::uint8_t>(U(w[i + 9]));
    p.pieceB = static_cast<std::uint8_t>(U(w[i + 10]));
    p.lightingB = static_cast<std::uint8_t>(U(w[i + 11]));
    p.depth = F(w[i + 12]);
    return p;
}

std::string PointText(const ColPoint& p) {
    return Hv(p.point) + " " + Hv(p.normal) + " " + std::to_string(p.surfaceA) + " " + std::to_string(p.pieceA) + " " +
           std::to_string(p.lightingA) + " " + std::to_string(p.surfaceB) + " " + std::to_string(p.pieceB) + " " +
           std::to_string(p.lightingB) + " " + H(p.depth);
}

std::string Occupant(const std::string& line) {
    const auto halves = Split(line, " = ");
    const auto head = Split(halves[0], " | ");
    const auto w = Words(head[0]);
    const LineSegment segment{V(w, 2), V(w, 5)};
    ColPoint point = Point(w, 8);
    std::array<ShotOccupant, 9> seats{};
    const auto parts = Split(head[1], " ; ");
    for (std::size_t i = 0; i < 9; ++i) {
        const auto p = Words(parts[i]);
        if (p[0] == "-") {
            continue;
        }
        seats[i].present = true;
        seats[i].canBeShotInVehicle = p[0] == "1";
        seats[i].head = V(p, 1);
    }
    std::int32_t hit = -1;
    if (w[1] == "2") { // the caller's check that the entity is a vehicle
        hit = CheckForShootingVehicleOccupant(segment, seats, point);
    }
    return std::to_string(hit) + " " + PointText(point);
}

StepOutVehicle StepOut(const std::vector<std::string>& w, std::size_t i) {
    StepOutVehicle v;
    v.upZ = F(w[i]);
    v.moveSpeed = V(w, i + 1);
    v.turnSpeed = V(w, i + 4);
    v.boat = U(w[i + 7]) == 5;
    return v;
}

std::string StepOutCase(const std::vector<std::string>& w) {
    return CanPedStepOutCar(StepOut(w, 1), w[9] == "1") ? "1" : "0";
}

AutoPilot Pilot(const std::vector<std::string>& w, std::size_t i) {
    AutoPilot p;
    p.mission = static_cast<std::uint8_t>(U(w[i]));
    p.tempAction = static_cast<std::uint8_t>(U(w[i + 1]));
    p.tempActionTime = U(w[i + 2]);
    p.cruiseSpeed = static_cast<std::uint8_t>(U(w[i + 3]));
    return p;
}

std::string PilotText(const AutoPilot& p) {
    return std::to_string(p.mission) + " " + std::to_string(p.tempAction) + " " + std::to_string(p.tempActionTime) + " " +
           std::to_string(p.cruiseSpeed);
}

std::string Prepare(const std::vector<std::string>& w) {
    AutoPilot p = Pilot(w, 3);
    const bool rails = PreparePedVehicleForPedDeath(p, U(w[2]) == 2, U(w[1]));
    return std::string(rails ? "switch" : "-") + " " + PilotText(p);
}

// The 19 words of the oracle's die-in-car setup from index i.
struct Setup {
    DieInCarPed who;
    DieInCarVehicle vehicle;
    AutoPilot pilot;
    std::int32_t weapon{};
};
Setup ReadSetup(const std::vector<std::string>& w, std::size_t i) {
    Setup s;
    s.vehicle.stepOut = StepOut(w, i);
    const std::uint32_t subclass = U(w[i + 8]);
    s.vehicle.planeOrHeli = subclass == 3 || subclass == 4;
    s.vehicle.onRails = U(w[i + 9]) == 2;
    s.pilot = Pilot(w, i + 10);
    s.who.isDriver = w[i + 14] == "1";
    s.who.forceDieInCar = w[i + 15] == "1";
    s.who.createdByMission = U(w[i + 16]) == 2;
    s.who.inVehicle = w[i + 17] == "1";
    s.weapon = static_cast<std::int32_t>(U(w[i + 18]));
    return s;
}

std::string First(const std::vector<std::string>& w) {
    const std::uint32_t time = U(w[1]);
    Setup s = ReadSetup(w, 3);
    s.vehicle.automobileAppearance = U(w[2]) == 1;
    DieInCarTask task;
    task.weapon = s.weapon;
    PedPhysicsState ped;
    bool prepared = false, rails = false;
    const std::int32_t sub = DieInCarFirstSubTask(task, ped, s.who, s.vehicle, s.pilot, time, &prepared, &rails);
    std::string calls = "state" + std::to_string(ped.pedState);
    if (rails) {
        calls += " switch";
    }
    calls += " sub" + Hx(sub);
    return Hx(sub) + " " + calls + " " + PilotText(s.pilot) + " " + std::to_string(task.time) + " " +
           std::to_string(task.offset) + " " + std::to_string(task.preparedForDeath) + " " +
           std::to_string(task.updateTime);
}

std::string Control(const std::vector<std::string>& w) {
    const std::uint32_t time = U(w[1]);
    Setup s = ReadSetup(w, 7);
    DieInCarTask task;
    task.subTask = X(w[2]);
    task.time = U(w[3]);
    task.offset = U(w[4]);
    task.preparedForDeath = w[5] == "1";
    task.updateTime = w[6] == "1";
    const std::int32_t before = task.subTask;
    const std::int32_t sub = DieInCarControlSubTask(task, s.who, s.vehicle, time);
    const bool same = sub == before && task.subTask == before;
    return (same ? std::string("same -") : Hx(sub) + " sub" + Hx(sub)) + " " + std::to_string(task.time) + " " +
           std::to_string(task.preparedForDeath) + " " + std::to_string(task.updateTime);
}

std::string Next(const std::vector<std::string>& w) {
    Setup s = ReadSetup(w, 2);
    s.who.inVehicle = s.who.inVehicle && w[21] == "vehicle";
    DieInCarTask task;
    task.subTask = X(w[1]);
    const std::int32_t sub = DieInCarNextSubTask(task, s.who);
    return sub == die_in_car_task::None ? std::string("0 -") : Hx(sub) + " sub" + Hx(sub);
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: bodies_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    std::string line;
    int cases = 0, mismatches = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto halves = Split(line, " = ");
        const auto w = Words(halves[0]);
        const std::string& kind = w[0];
        std::string got;
        if (kind == "foot") got = Foot(w);
        else if (kind == "tick") got = Tick(w);
        else if (kind == "jump") got = Jump(w);
        else if (kind == "dead") got = Dead(line);
        else if (kind == "occupant") got = Occupant(line);
        else if (kind == "stepout") got = StepOutCase(w);
        else if (kind == "prepare") got = Prepare(w);
        else if (kind == "first") got = First(w);
        else if (kind == "control") got = Control(w);
        else if (kind == "next") got = Next(w);
        else {
            std::fprintf(stderr, "unknown case %s\n", kind.c_str());
            return 2;
        }
        // Compare word by word: the fixture's empty shadow list leaves a trailing "| ".
        if (Words(got) != Words(halves[1])) {
            if (++mismatches <= 20) {
                std::fprintf(stderr, "mismatch: %s\n  want: %s\n  got:  %s\n", halves[0].substr(0, 160).c_str(),
                             halves[1].c_str(), got.c_str());
            }
        }
        ++cases;
    }
    std::printf("bodies comparison: %d cases, %d mismatches\n", cases, mismatches);
    return mismatches == 0 && cases > 0 ? 0 : 1;
}
