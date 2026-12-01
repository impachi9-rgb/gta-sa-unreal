// The garage port against gta_sa.exe's own functions (tools/prepare_garages_oracle.py,
// docs/notes/garages.ru.md), bit for bit: AddOne, the rectangle distance, the point and entity
// tests, the door slides, the type and door changes, the safehouse index, IsCarSprayable,
// CStoredCar::StoreCar, TriggerMessage, FindGarageForObject and the door object's pose
// (ProcessGarageDoorBehaviour with BuildRotatedDoorMatrix).
#include "GarageCamera.h"
#include "Garages.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa::garages;

namespace {

float F(const std::string& hex) {
    const std::uint32_t u = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

std::uint32_t B(float f) {
    std::uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

std::vector<std::uint8_t> Hex(const std::string& s) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(static_cast<std::uint8_t>(std::stoul(s.substr(i, 2), nullptr, 16)));
    return out;
}

std::string HexOf(const std::uint8_t* p, std::size_t n) {
    std::string s;
    char b[3];
    for (std::size_t i = 0; i < n; ++i) {
        std::snprintf(b, sizeof b, "%02x", p[i]);
        s += b;
    }
    return s;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: garages_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int cases = 0, failures = 0;
    Garages gs;
    gs.Init();
    auto fail = [&](const std::string& what) {
        if (++failures <= 20) std::printf("mismatch: %s\n", what.c_str());
    };
    while (std::getline(in, line)) {
        std::istringstream w(line);
        std::string tag;
        w >> tag;
        std::vector<std::string> left, right;
        std::string word;
        bool after = false;
        while (w >> word) {
            if (word == "|") {
                after = true;
                continue;
            }
            (after ? right : left).push_back(word);
        }
        ++cases;
        Garage& g = gs.garages[0];
        if (tag == "add") {
            gs.numGarages = 0;
            g = Garage{};
            gs.AddOne(F(left[0]), F(left[1]), F(left[2]), F(left[3]), F(left[4]), F(left[5]), F(left[6]), F(left[7]),
                      static_cast<std::uint8_t>(std::stoi(left[8])), left[10], static_cast<std::uint32_t>(std::stoul(left[9])));
            const float port[15] = {g.position.x, g.position.y, g.position.z, g.dirAx, g.dirAy, g.dirBx, g.dirBy, g.topZ,
                                    g.width, g.height, g.left, g.right, g.front, g.back, g.doorPosition};
            for (int i = 0; i < 15; ++i) {
                if (B(port[i]) != static_cast<std::uint32_t>(std::stoul(right[static_cast<std::size_t>(i)], nullptr, 16))) {
                    fail(line + " field " + std::to_string(i));
                }
            }
            if (g.type != std::stoi(right[15]) || g.doorState != std::stoi(right[16]) || g.flags != std::stoi(right[17]) ||
                g.originalType != std::stoi(right[18]) || HexOf(reinterpret_cast<const std::uint8_t*>(g.name.data()), 8) != right[19]) {
                fail(line + " bytes");
            }
        } else if (tag == "pt") {
            const sa::Vector3 p{F(left[0]), F(left[1]), F(left[2])};
            const std::uint32_t dist = B(CalcDistToGarageRectangleSquared(g, p.x, p.y));
            const int inside = IsPointInsideGarage(g, p), insideR = IsPointInsideGarage(g, p, F(left[3]));
            if (dist != std::stoul(right[0], nullptr, 16) || inside != std::stoi(right[1]) || insideR != std::stoi(right[2])) {
                fail(line);
            }
        } else if (tag == "ent") {
            EntityShape e;
            e.right = {F(left[0]), F(left[1]), F(left[2])};
            e.forward = {F(left[3]), F(left[4]), F(left[5])};
            e.up = {F(left[6]), F(left[7]), F(left[8])};
            e.position = {F(left[9]), F(left[10]), F(left[11])};
            e.boundRadius = F(left[12]);
            const float r = F(left[13]);
            const int n = std::stoi(left[14]);
            std::vector<sa::ColSphere> spheres;
            for (int i = 0; i < n; ++i) {
                const std::size_t k = 15 + static_cast<std::size_t>(i) * 4;
                spheres.push_back({{F(left[k]), F(left[k + 1]), F(left[k + 2])}, F(left[k + 3]), {}});
            }
            e.spheres = spheres;
            const int a = IsEntityEntirelyInside3D(g, e, r), b = IsEntityEntirelyOutside(g, e, r),
                      c = IsEntityTouching3D(g, e), d = EntityHasASphereWayOutsideGarage(g, e, r);
            if (a != std::stoi(right[0]) || b != std::stoi(right[1]) || c != std::stoi(right[2]) || d != std::stoi(right[3])) {
                fail(line + " port " + std::to_string(a) + std::to_string(b) + std::to_string(c) + std::to_string(d));
            }
        } else if (tag == "slide") {
            g.type = static_cast<std::uint8_t>(std::stoi(left[0]));
            g.doorPosition = F(left[1]);
            const bool done = std::stoi(left[3]) ? SlideDoorOpen(g, F(left[2])) : SlideDoorClosed(g, F(left[2]));
            if (static_cast<int>(done) != std::stoi(right[0]) || B(g.doorPosition) != std::stoul(right[1], nullptr, 16)) {
                fail(line);
            }
        } else if (tag == "door") {
            g.type = static_cast<std::uint8_t>(std::stoi(left[0]));
            g.doorState = static_cast<std::uint8_t>(std::stoi(left[1]));
            g.flags = static_cast<std::uint8_t>(std::stoi(left[2]));
            g.doorPosition = F(left[3]);
            g.timeToOpen = 12345;
            switch (std::stoi(left[4])) {
            case 0: gs.ChangeGarageType(0, static_cast<std::uint8_t>(std::stoi(left[5]))); break;
            case 1: gs.ActivateGarage(0); break;
            case 2: gs.OpenThisGarage(0); break;
            case 3: gs.CloseThisGarage(0); break;
            case 4: InitDoorsAtStart(g); break;
            default: PlayerArrestedOrDied(g); break;
            }
            if (g.type != std::stoi(right[0]) || g.doorState != std::stoi(right[1]) || g.flags != std::stoi(right[2]) ||
                B(g.doorPosition) != std::stoul(right[3], nullptr, 16) || g.timeToOpen != std::stoul(right[4])) {
                fail(line);
            }
        } else if (tag == "safe") {
            if (FindSafeHouseIndexForGarageType(static_cast<std::uint8_t>(std::stoi(left[0]))) != std::stoi(right[0])) fail(line);
        } else if (tag == "spray") {
            GarageVehicle v;
            v.model = static_cast<std::uint16_t>(std::stoi(left[0]));
            v.subclass = std::stoi(left[1]);
            v.lawEnforcement = IsLawEnforcementVehicle(v.model);
            if (static_cast<int>(IsCarSprayable(v)) != std::stoi(right[0])) fail(line);
        } else if (tag == "store") {
            VehicleSnapshot v;
            v.forward = {F(left[0]), F(left[1]), F(left[2])};
            v.position = {F(left[3]), F(left[4]), F(left[5])};
            v.model = static_cast<std::uint16_t>(std::stoul(left[6]));
            v.radioStation = static_cast<std::uint8_t>(std::stoul(left[7]));
            v.handlingFlags = static_cast<std::uint32_t>(std::stoul(left[8]));
            const std::uint32_t physical = static_cast<std::uint32_t>(std::stoul(left[9]));
            v.bulletProof = physical & 0x40000;
            v.fireProof = physical & 0x80000;
            v.explosionProof = physical & 0x800000;
            v.collisionProof = physical & 0x100000;
            v.meleeProof = physical & 0x200000;
            v.upgradedStereo = std::stoul(left[10]) & 0x10;
            const auto colours = Hex(left[11]);
            const auto extras = Hex(left[12]);
            for (int i = 0; i < 4; ++i) v.colours[static_cast<std::size_t>(i)] = colours[static_cast<std::size_t>(i)];
            v.extras = {extras[0], extras[1]};
            const int vehicleType = std::stoi(left[13]);
            v.automobileOrBike = vehicleType == 0 || vehicleType == 9;
            v.bombType = static_cast<std::uint8_t>(std::stoul(left[14]));
            const auto upgrades = Hex(left[15]);
            std::memcpy(v.upgrades.data(), upgrades.data(), 30);
            v.nitroBoosts = static_cast<std::uint8_t>(std::stoul(left[16]));
            v.remap = static_cast<std::int8_t>(std::stoi(left[17]));
            const auto before = Hex(left[18]);
            const StoredCar c = StoreCar(v, StoredCar::Read(before.data()));
            std::uint8_t raw[0x40];
            c.Write(raw);
            if (HexOf(raw, 0x40) != right[0]) fail(line.substr(0, 80) + " port " + HexOf(raw, 0x40));
        } else if (tag == "msg") {
            // now key a time b ; ... : key, a, b, start, end after each call.
            std::istringstream steps(line.substr(4));
            std::string step;
            gs.messageKey = {};
            gs.messageStart = gs.messageEnd = 0;
            while (std::getline(steps, step, ';')) {
                std::istringstream s(step);
                std::uint32_t now, time, start, end;
                std::string key, gotKey;
                int a, b, ga, gb;
                s >> now >> key >> a >> time >> b >> gotKey >> ga >> gb >> start >> end;
                gs.now = now;
                gs.TriggerMessage(key, static_cast<std::int16_t>(a), static_cast<std::uint16_t>(time), static_cast<std::int16_t>(b));
                const std::string portKey = gs.messageKey[0] ? std::string(gs.messageKey.data()) : "-";
                if (portKey != gotKey || gs.messageA != ga || gs.messageB != gb || gs.messageStart != start ||
                    gs.messageEnd != end) {
                    fail(line);
                    break;
                }
            }
        } else if (tag == "find") {
            // n garages (11 words each), then x y z index per point.
            const int n = std::stoi(left[0]);
            gs.numGarages = 0;
            for (int i = 0; i < n; ++i) {
                const std::size_t k = 1 + static_cast<std::size_t>(i) * 11;
                gs.garages[static_cast<std::size_t>(i)] = Garage{};
                gs.AddOne(F(left[k]), F(left[k + 1]), F(left[k + 2]), F(left[k + 3]), F(left[k + 4]), F(left[k + 5]),
                          F(left[k + 6]), F(left[k + 7]), static_cast<std::uint8_t>(std::stoi(left[k + 8])), left[k + 10],
                          static_cast<std::uint32_t>(std::stoul(left[k + 9])));
            }
            for (std::size_t k = 0; k + 3 < right.size(); k += 5) {
                const sa::Vector3 p{F(right[k]), F(right[k + 1]), F(right[k + 2])};
                const int got = FindGarageForObject(gs, p);
                if (got != std::stoi(right[k + 3])) {
                    fail(line.substr(0, 60) + " point " + std::to_string(k / 5) + " port " + std::to_string(got));
                }
            }
            gs.numGarages = 0;
        } else if (tag == "dpose") {
            gs.numGarages = 0;
            g = Garage{};
            gs.AddOne(F(left[0]), F(left[1]), F(left[2]), F(left[3]), F(left[4]), F(left[5]), F(left[6]), F(left[7]),
                      static_cast<std::uint8_t>(std::stoi(left[8])), left[10], static_cast<std::uint32_t>(std::stoul(left[9])));
            g.type = static_cast<std::uint8_t>(std::stoi(left[11]));
            g.flags = static_cast<std::uint8_t>(std::stoi(left[12]));
            g.doorPosition = F(left[13]);
            sa::Matrix m;
            m.right = {F(left[14]), F(left[15]), F(left[16])};
            m.forward = {F(left[17]), F(left[18]), F(left[19])};
            m.up = {F(left[20]), F(left[21]), F(left[22])};
            m.position = {F(left[23]), F(left[24]), F(left[25])};
            const sa::Vector3 dummy{F(left[26]), F(left[27]), F(left[28])};
            const GarageDoorPose pose = ProcessGarageDoorBehaviour(g, m, dummy, F(left[29]), F(left[30]));
            const sa::Matrix& r = pose.matrix;
            const float port[12] = {r.right.x, r.right.y, r.right.z, r.forward.x, r.forward.y, r.forward.z,
                                    r.up.x, r.up.y, r.up.z, r.position.x, r.position.y, r.position.z};
            bool same = static_cast<int>(pose.usesCollision) == std::stoi(right[12]);
            for (int i = 0; i < 12; ++i) {
                same = same && B(port[i]) == static_cast<std::uint32_t>(std::stoul(right[static_cast<std::size_t>(i)], nullptr, 16));
            }
            if (!same) {
                std::string got;
                for (float v : port) {
                    char b[10];
                    std::snprintf(b, sizeof b, " %08x", B(v));
                    got += b;
                }
                fail(line.substr(0, 60) + " port" + got + " " + std::to_string(pose.usesCollision));
            }
        } else if (tag == "doors") {
            // Garage 0, then n objects (free, garage index, x y z); the exe's two door slots.
            gs.numGarages = 0;
            g = Garage{};
            gs.AddOne(F(left[0]), F(left[1]), F(left[2]), F(left[3]), F(left[4]), F(left[5]), F(left[6]), F(left[7]),
                      static_cast<std::uint8_t>(std::stoi(left[8])), left[10], static_cast<std::uint32_t>(std::stoul(left[9])));
            const int n = std::stoi(left[11]);
            // The host passes the live objects of this garage in pool order (DoorsOf).
            std::vector<sa::Vector3> positions;
            std::vector<int> slots;
            for (int i = 0; i < n; ++i) {
                const std::size_t k = 12 + static_cast<std::size_t>(i) * 5;
                if (std::stoi(left[k]) == 0 && std::stoi(left[k + 1]) == 0) {
                    positions.push_back({F(left[k + 2]), F(left[k + 3]), F(left[k + 4])});
                    slots.push_back(i);
                }
            }
            const auto found = FindDoorsWithGarage(g, positions);
            const int first = found[0] < 0 ? -1 : slots[static_cast<std::size_t>(found[0])];
            const int second = found[1] < 0 ? -1 : slots[static_cast<std::size_t>(found[1])];
            if (first != std::stoi(right[0]) || second != std::stoi(right[1])) {
                fail(line.substr(0, 60) + " port " + std::to_string(first) + " " + std::to_string(second));
            }
            gs.numGarages = 0;
        } else {
            --cases;
        }
    }
    std::printf("%d cases, %d failures\n", cases, failures);
    return cases > 0 && failures == 0 ? 0 : 1;
}
