// The vehicles' particles and skidmarks (VehicleFx.h) against the executable
// (tools/prepare_vehicle_fx_oracle.py, docs/notes/vehicle-fx.ru.md): every particle with its
// arguments, the FX system calls, the rand calls, the wheels' bloody flags and all 32
// skidmarks, bit for bit. Without arguments: checks that need no data.
#include "SurfaceInfos.h"
#include "VehicleFx.h"
#include "VehiclePhysics.h"

#include <bit>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace sa;
using namespace sa::vehfx;

constexpr std::uint32_t kVehicle = 0x5100000; // the oracle's vehicle address: the skidmark ids

std::vector<std::string> Split(const std::string& text, const std::string& by) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = text.find(by, start);
        out.push_back(text.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos) {
            break;
        }
        start = at + by.size();
    }
    return out;
}

std::string Trim(const std::string& s) {
    const auto a = s.find_first_not_of(' ');
    const auto b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

std::string H(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

struct Tokens {
    std::istringstream in;
    explicit Tokens(const std::string& s) : in(s) {}
    std::string Next() {
        std::string w;
        in >> w;
        return w;
    }
    std::uint32_t U() { return static_cast<std::uint32_t>(std::stoul(Next())); }
    std::int32_t I() { return static_cast<std::int32_t>(std::stol(Next())); }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(Next(), nullptr, 16))); }
    Vector3 V() {
        Vector3 v;
        v.x = F();
        v.y = F();
        v.z = F();
        return v;
    }
    Matrix M() {
        Matrix m;
        m.right = V();
        m.forward = V();
        m.up = V();
        m.position = V();
        return m;
    }
};

std::string FormatMark(const Skidmark& m) {
    std::string s;
    for (const Vector3& p : m.position) {
        s += H(p.x) + " " + H(p.y) + " " + H(p.z) + " ";
    }
    for (float f : m.partDirX) {
        s += H(f) + " ";
    }
    for (float f : m.partDirY) {
        s += H(f) + " ";
    }
    s += std::to_string(m.id) + " " + std::to_string(m.lastUpdate) + " " + std::to_string(m.fadeBegin) + " " +
         std::to_string(m.disappearAt) + " " + std::to_string(m.type) + " " + std::to_string(m.numParts) + " " +
         std::to_string(m.state) + " " + std::to_string(m.active ? 1 : 0);
    return s;
}

void ReadMarks(const std::string& text, Skidmarks& marks) {
    const auto items = Split(text, ";");
    for (std::size_t i = 0; i < 32 && i < items.size(); ++i) {
        Tokens t(items[i]);
        Skidmark& m = marks.marks[i];
        for (Vector3& p : m.position) {
            p = t.V();
        }
        for (float& f : m.partDirX) {
            f = t.F();
        }
        for (float& f : m.partDirY) {
            f = t.F();
        }
        m.id = t.U();
        m.lastUpdate = t.U();
        m.fadeBegin = t.U();
        m.disappearAt = t.U();
        m.type = t.U();
        m.numParts = static_cast<std::int16_t>(t.I());
        m.state = static_cast<std::uint8_t>(t.U());
        m.active = t.U() != 0;
    }
}

bool RunCase(const std::string& line, const SurfaceInfos& surfaces, int number) {
    const auto halves = Split(line, " = ");
    const auto left = Split(halves[0], " | ");
    const auto right = Split(halves[1], " | ");
    Tokens t(left[0]);
    const std::string kind = t.Next();
    World world;
    world.surfaces = &surfaces;
    world.camera = t.V();
    world.timeInMilliseconds = t.U();
    world.frameCounter = t.U();
    world.timeStep = t.F();
    world.wetRoads = t.F();
    world.rain = t.F();
    world.area = t.I();
    world.fxQuality = t.I();
    world.playerVehicle = t.U() != 0;
    world.camNoRain = t.U() != 0;
    world.playerNoRain = t.U() != 0;
    const bool water = t.U() != 0;
    const float level = t.F();
    const std::uint32_t visible = t.U();
    const bool createOk = t.U() != 0;
    world.exhaustFactorSet = t.U() != 0;
    world.exhaustFactor = t.F();
    const float dnBalance = t.F();

    VehiclePhysicsState car;
    Model model;
    VehicleState state;
    state.id = kVehicle;
    car.modelId = t.I();
    model.subClass = t.I();
    car.status = static_cast<std::uint8_t>(t.U());
    state.offscreen = t.U() != 0;
    car.physicalFlags = t.U();
    car.vehicleFlags = t.U();
    car.vehicleLowerFlags = t.U();
    car.handling.modelFlags = t.U();
    car.handlingFlags = t.U();
    car.handling.transmission.engineType = static_cast<char>(t.I());
    state.extra0 = static_cast<std::uint8_t>(t.U());
    state.driverIsPlayer = t.U() != 0;
    state.hasClump = t.U() != 0;
    model.middleWheels = t.U() != 0;
    car.gasPedal = t.F();
    car.currentGear = static_cast<std::uint8_t>(t.U());
    car.health = t.F();
    car.contactSurfaceBrightness = t.F();
    car.matrix = t.M();
    car.moveSpeed = t.V();
    model.wheelSizeFront = t.F();
    model.wheelSizeRear = t.F();
    model.exhaust = t.V();
    model.exhaustSecondary = t.V();
    model.engine = t.V();
    const Matrix lean = t.M();
    state.overheatSystem = t.U() != 0 ? 1 : -1;
    car.collision.boxMin = t.V();
    car.collision.vertices.resize(t.U());
    for (ColVertex& v : car.collision.vertices) {
        v.x = static_cast<std::int16_t>(t.I());
        v.y = static_cast<std::int16_t>(t.I());
        v.z = static_cast<std::int16_t>(t.I());
    }
    car.collision.triangles.resize(t.U());
    for (ColTriangle& tri : car.collision.triangles) {
        tri.a = static_cast<std::uint16_t>(t.U());
        tri.b = static_cast<std::uint16_t>(t.U());
        tri.c = static_cast<std::uint16_t>(t.U());
    }
    for (std::size_t w = 0; w < 4; ++w) {
        car.wheelStates[w] = t.U();
        car.wheelStatus[w] = static_cast<std::uint8_t>(t.U());
        car.wheelsSuspensionCompressionPrev[w] = t.F();
        car.wheelSkidmarkType[w] = t.U();
        state.wheelBloody[w] = t.U() != 0;
        car.wheelSkidmarkMuddy[w] = static_cast<std::uint8_t>(t.U());
        car.wheelColPoint[w].point = t.V();
        car.wheelColPoint[w].surfaceB = static_cast<std::uint8_t>(t.U());
    }

    Skidmarks marks;
    ReadMarks(left[1], marks);
    world.skidmarks = &marks;

    std::vector<std::int32_t> rands;
    {
        Tokens r(right[0]);
        std::string w;
        while (r.in >> w) {
            rands.push_back(std::stoi(w));
        }
    }
    std::size_t randAt = 0;
    bool overrun = false;
    const auto next = [&]() -> std::int32_t {
        if (randAt >= rands.size()) {
            overrun = true;
            return 0;
        }
        return rands[randAt++];
    };
    std::vector<std::string> events;
    int visibleCalls = 0;
    world.rand = next;
    world.addParticle = [&](const Particle& p) {
        std::string e = "P " + std::to_string(static_cast<int>(p.system));
        for (float f : {p.position.x, p.position.y, p.position.z, p.velocity.x, p.velocity.y, p.velocity.z, p.timeSince,
                        p.mult.colour[0], p.mult.colour[1], p.mult.colour[2], p.mult.colour[3], p.mult.size,
                        p.mult.rotation, p.mult.life, p.rotZ, p.brightness, p.lightMult}) {
            e += " " + H(f);
        }
        e += p.local ? " 1" : " 0";
        events.push_back(e);
        next();
    };
    world.waterLevel = [&](const Vector3&, float& out) {
        if (water) {
            out = level;
        }
        return water;
    };
    world.sphereVisible = [&](const Vector3& c, float r) {
        const bool seen = ((visible >> (visibleCalls % 32)) & 1u) != 0;
        ++visibleCalls;
        events.push_back("S " + H(c.x) + " " + H(c.y) + " " + H(c.z) + " " + H(r) + (seen ? " 1" : " 0"));
        return seen;
    };
    world.createSystem = [&](std::string_view name, const Vector3& p) {
        events.push_back("C " + std::string(name) + " " + H(p.x) + " " + H(p.y) + " " + H(p.z) + " 0");
        return createOk ? 1 : -1;
    };
    world.play = [&](std::int32_t) { events.push_back("Y"); };
    world.kill = [&](std::int32_t) { events.push_back("K"); };
    world.setConstTime = [&](std::int32_t, bool on, float time) {
        events.push_back(std::string("T ") + (on ? "1 " : "0 ") + H(time));
    };
    world.setVelAdd = [&](std::int32_t, const Vector3& v) {
        events.push_back("V " + H(v.x) + " " + H(v.y) + " " + H(v.z));
    };

    Vehicle vehicle{car, model, state, model.subClass == 9 ? lean : car.matrix};
    if (kind == "register") {
        const std::uint32_t id = t.U();
        const Vector3 point = t.V();
        const float dx = t.F();
        const float dy = t.F();
        const std::uint32_t type = t.U();
        bool blood = t.U() != 0;
        const float length = t.F();
        marks.RegisterOne(id, point, dx, dy, type, blood, length, world.timeInMilliseconds, world.sphereVisible);
        events.push_back(std::string("B ") + (blood ? "1" : "0"));
    } else if (kind == "update") {
        marks.Update(world.timeInMilliseconds);
    } else if (kind == "render") {
        std::vector<SkidmarkVertex> strip;
        for (int i = 0; i < Skidmarks::kCount; ++i) {
            if (!marks.Strip(i, world.timeInMilliseconds, dnBalance, strip)) {
                continue;
            }
            std::string e = "M ";
            for (std::size_t k = 0; k < strip.size(); ++k) {
                const SkidmarkVertex& v = strip[k];
                e += (k ? " ; " : "") + H(v.position.x) + " " + H(v.position.y) + " " + H(v.position.z) + " " +
                     std::to_string(v.rgba[0]) + " " + std::to_string(v.rgba[1]) + " " + std::to_string(v.rgba[2]) +
                     " " + std::to_string(v.rgba[3]) + " " + H(v.u) + " " + H(v.v);
            }
            events.push_back(e);
        }
    } else if (kind == "wheel") {
        const std::uint32_t wheelState = t.U();
        const std::uint32_t status = t.U();
        const float suspension = t.F();
        const float speed = t.F();
        ColPoint colPoint;
        colPoint.point = t.V();
        colPoint.surfaceB = static_cast<std::uint8_t>(t.U());
        const Vector3 position = t.V();
        const std::int32_t index = t.I();
        const std::uint32_t type = t.U();
        bool blood = t.U() != 0;
        const std::uint32_t flags = t.U();
        AddSingleWheelParticles(vehicle, wheelState, status, suspension, speed, colPoint, position, index, type, blood,
                                flags, world);
        events.push_back(std::string("B ") + (blood ? "1" : "0"));
    } else if (kind == "exhaust") {
        AddExhaustParticles(vehicle, world);
    } else if (kind == "damaged") {
        AddDamagedVehicleParticles(vehicle, world);
    } else if (kind == "prerender") {
        AutomobilePreRenderParticles(vehicle, world);
    } else if (kind == "rain") {
        AddWaterSplashParticles(vehicle, world);
    } else if (kind == "bike" || kind == "bmx") {
        // CBike's fields over the automobile ones (the oracle's write_bike).
        car.bike.leanAngle = t.F();
        for (std::size_t i = 0; i < 4; ++i) {
            car.wheelsSuspensionCompression[i] = t.F();
            car.wheelColPoint[i] = ColPoint{};
            car.wheelColPoint[i].point = t.V();
            car.wheelColPoint[i].surfaceB = static_cast<std::uint8_t>(t.U());
        }
        for (std::size_t w = 0; w < 2; ++w) {
            car.wheelStates[w] = t.U();
            car.wheelStatus[w] = static_cast<std::uint8_t>(t.U());
            car.wheelSkidmarkType[w] = t.U();
            state.wheelBloody[w] = t.U() != 0;
            car.wheelSkidmarkMuddy[w] = static_cast<std::uint8_t>(t.U());
        }
        state.wheelBloody[2] = state.wheelBloody[3] = false;
        if (kind == "bmx") {
            BmxWheelParticles(vehicle, world);
        } else {
            BikeWheelParticles(vehicle, world);
        }
    }

    // The executable's audio report is an event there and an unported bit here.
    std::string expected;
    bool audio = false;
    for (const std::string& e : Split(right[1], " ; ")) {
        const std::string item = Trim(e);
        if (item == "A") {
            audio = true;
            continue;
        }
        if (!item.empty()) {
            expected += (expected.empty() ? "" : " ; ") + item;
        }
    }
    std::string got;
    for (const std::string& e : events) {
        got += (got.empty() ? "" : " ; ") + e;
    }
    std::string after;
    for (bool b : state.wheelBloody) {
        after += b ? "1 " : "0 ";
    }
    after += state.overheatSystem >= 0 ? "1" : "0";
    std::string marksAfter;
    for (int i = 0; i < Skidmarks::kCount; ++i) {
        marksAfter += (i ? " ; " : "") + FormatMark(marks.marks[static_cast<std::size_t>(i)]);
    }
    bool ok = true;
    const auto fail = [&](const char* what, const std::string& want, const std::string& have) {
        if (ok) {
            std::printf("case %d (%s): %s differs\n  exe:  %.900s\n  port: %.900s\n", number, kind.c_str(), what,
                        want.c_str(), have.c_str());
        }
        ok = false;
    };
    if (got != expected) {
        fail("events", expected, got);
    }
    if (randAt != rands.size() || overrun) {
        fail("rand count", std::to_string(rands.size()), std::to_string(randAt) + (overrun ? "+" : ""));
    }
    if (Trim(right[2]) != after) {
        fail("vehicle", Trim(right[2]), after);
    }
    if (Trim(right[3]) != marksAfter) {
        fail("skidmarks", Trim(right[3]), marksAfter);
    }
    if (audio != ((world.unported & Unported::kSparksAudio) != 0)) {
        fail("spark audio", audio ? "1" : "0", "?");
    }
    return ok;
}

std::string ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

int SelfChecks() {
    // A mark's first part starts at once; a second within 100 ms only moves the end point.
    Skidmarks marks;
    bool blood = false;
    marks.RegisterOne(7, {0, 0, 0}, 0, 1, 0, blood, 0.25f, 5000, {});
    marks.RegisterOne(7, {0, 1, 0}, 0, 1, 0, blood, 0.25f, 5000, {});
    const Skidmark& m = marks.marks[0];
    if (m.state != 1 || m.numParts != 1 || m.lastUpdate != 5000) {
        std::printf("self check: a new mark does not take its first part\n");
        return 1;
    }
    marks.Update(5100); // registered this frame: stays
    marks.Update(5200); // not registered: fades
    if (marks.marks[0].state != 2 || marks.marks[0].fadeBegin != 7700) {
        std::printf("self check: a short mark does not fade after 2.5 s\n");
        return 1;
    }
    std::printf("vehicle fx self checks passed\n");
    return 0;
}

}

int main(int argc, char** argv) {
    if (argc < 3) {
        return SelfChecks();
    }
    SurfaceInfos surfaces;
    const std::string data = argv[2];
    std::string error;
    if (!surfaces.LoadAdhesiveLimits(ReadFile(data + "/surface.dat"), &error) ||
        !surfaces.LoadSurfaceInfos(ReadFile(data + "/surfinfo.dat"), &error)) {
        std::printf("cannot load the surfaces: %s\n", error.c_str());
        return 1;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int number = 0;
    int failed = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        ++number;
        if (!RunCase(line, surfaces, number) && ++failed >= 10) {
            break;
        }
    }
    std::printf("vehicle fx comparison: %d cases, %d differ\n", number, failed);
    return failed == 0 && number > 0 ? 0 : 1;
}
