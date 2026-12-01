// The coronas, 2dfx lights and vehicle lights against the executable: the fixture of
// tools/prepare_coronas_oracle.py (CCoronas::RegisterCorona, UpdateCoronaCoors, Update, Render,
// DoSunAndMoon, CEntity::ProcessLightsForEntity, CVehicle::GetVehicleLightsStatus,
// DoVehicleLights and DoHeadLightBeam run in Unicorn), compared bit for bit. Without a fixture
// only the behaviour checks below run.
#include "Coronas.h"
#include "EntityLights.h"
#include "VehicleLights.h"
#include "ExeTablesForTests.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace sa::coronas;

int failures{};
int records{};

std::map<std::string, int> printed;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (printed[what.substr(0, what.find_first_of(":\n"))]++ < 3) {
            std::cerr << "FAILED (record " << records << "): " << what << '\n';
        }
        ++failures;
    }
}

std::string Hex(std::uint32_t v) {
    std::ostringstream s;
    s << std::hex << v;
    return s.str();
}

std::string Bits(float v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", std::bit_cast<std::uint32_t>(v));
    return buffer;
}

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& line) : in(line) {}
    std::string Word() {
        std::string w;
        if (!(in >> w)) {
            throw std::runtime_error("fixture line ends early");
        }
        return w;
    }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(Word(), nullptr, 16))); }
    std::uint32_t H() { return static_cast<std::uint32_t>(std::stoul(Word(), nullptr, 16)); }
    std::int64_t I() { return std::stoll(Word()); }
    sa::Vector3 V() {
        const float x = F();
        const float y = F();
        const float z = F();
        return {x, y, z};
    }
    sa::Matrix M() {
        sa::Matrix m;
        m.right = V();
        m.forward = V();
        m.up = V();
        m.position = V();
        return m;
    }
    void Expect(const char* token) {
        if (Word() != token) {
            throw std::runtime_error(std::string("malformed fixture, expected ") + token);
        }
    }
    std::string Rest() {
        std::string rest;
        std::getline(in, rest);
        const auto start = rest.find_first_not_of(' ');
        return start == std::string::npos ? std::string{} : rest.substr(start);
    }
};

// The array as the oracle dumps it.
std::string Dump(const Coronas& c) {
    std::ostringstream s;
    s << Bits(c.lightsMult) << ' ' << c.changeBrightnessImmediately << ' ' << c.lastCameraLook << ' ' << c.numCoronas;
    for (int i = 0; i < kMaxCoronas; ++i) {
        const Corona& k = c.coronas[static_cast<std::size_t>(i)];
        if (k.id == 0) {
            continue;
        }
        const int b34 = (k.checkObstacles ? 1 : 0) | (k.offScreen ? 2 : 0);
        const int b36 = (k.flashWhileFading ? 1 : 0) | (k.onlyFromBelow ? 2 : 0) | (k.hasValidHeightAboveGround ? 4 : 0) |
            (k.drawWithWhiteCore ? 8 : 0) | (k.attached ? 16 : 0);
        const int handle = k.attached && k.attachedTo >= 0 ? k.attachedTo + 1 : 0;
        s << " | " << i << ' ' << Hex(k.id) << ' ' << Bits(k.position.x) << ' ' << Bits(k.position.y) << ' '
          << Bits(k.position.z) << ' ' << k.texture << ' ' << Bits(k.size) << ' ' << Bits(k.angle) << ' '
          << Bits(k.farClip) << ' ' << Bits(k.nearClip) << ' ' << Bits(k.fadeSpeed) << ' ' << int(k.red) << ' '
          << int(k.green) << ' ' << int(k.blue) << ' ' << int(k.intensity) << ' ' << int(k.fadedIntensity) << ' '
          << int(k.registeredThisFrame) << ' ' << int(k.flareType) << ' ' << int(k.reflectionType) << ' ' << b34 << ' '
          << int(k.justCreated) << ' ' << b36 << ' ' << handle;
    }
    return s.str();
}

CoronaRequest ReadRequest(Reader& r) {
    CoronaRequest q;
    q.id = r.H();
    q.red = static_cast<std::uint8_t>(r.I());
    q.green = static_cast<std::uint8_t>(r.I());
    q.blue = static_cast<std::uint8_t>(r.I());
    q.intensity = static_cast<std::uint8_t>(r.I());
    q.position = r.V();
    q.size = r.F();
    q.range = r.F();
    q.texture = static_cast<std::int32_t>(r.I());
    q.flareType = static_cast<std::uint8_t>(r.I());
    q.reflectionType = static_cast<std::uint8_t>(r.I());
    q.checkLos = r.I() != 0;
    q.normalAngle = r.F();
    q.neonFade = r.I() != 0;
    q.pullTowardsCamera = r.F();
    q.fullBrightAtStart = r.I() != 0;
    q.fadeSpeed = r.F();
    q.onlyFromBelow = r.I() != 0;
    q.whiteCore = r.I() != 0;
    return q;
}

struct SequenceState {
    Coronas coronas;
    std::set<std::int32_t> dead;
};

void Sequence(SequenceState& state, const std::string& kind, Reader& r) {
    Coronas& c = state.coronas;
    if (kind == "reg") {
        const auto handle = static_cast<std::int32_t>(r.I());
        CoronaRequest q = ReadRequest(r);
        const sa::Vector3 camera = r.V();
        sa::Matrix m;
        if (handle) {
            m = r.M();
            q.attachTo = handle - 1;
        }
        c.RegisterCorona(q, camera, handle ? &m : nullptr);
    } else if (kind == "upd") {
        const std::uint32_t id = r.H();
        const sa::Vector3 p = r.V();
        const float range = r.F();
        const float angle = r.F();
        c.UpdateCoronaCoors(id, p, range, angle, r.V());
    } else if (kind == "off") {
        const std::uint64_t mask = std::stoull(r.Word(), nullptr, 16);
        for (int i = 0; i < kMaxCoronas; ++i) {
            c.coronas[static_cast<std::size_t>(i)].offScreen = (mask >> i & 1) != 0;
        }
    } else {
        UpdateInputs in;
        in.timeStep = r.F();
        in.cameraPosition = r.V();
        in.lookingLeft = r.I() != 0;
        in.lookingRight = r.I() != 0;
        in.lookingBehind = r.I() != 0;
        in.lookDirectionZero = r.I() != 0;
        c.sunBlockedByClouds = r.I() != 0;
        const auto gone = static_cast<std::int32_t>(r.I());
        if (gone) {
            state.dead.insert(gone - 1);
        }
        const auto used = static_cast<std::size_t>(r.I());
        std::vector<bool> queue;
        for (std::size_t i = 0; i < used; ++i) {
            queue.push_back(r.I() != 0);
        }
        std::vector<sa::Vector3> calls;
        for (std::size_t i = 0; i < used * 2; ++i) {
            calls.push_back(r.V());
        }
        std::size_t next = 0;
        bool callsMatch = true;
        c.Update(in, [&](std::int32_t entity) { return !state.dead.contains(entity); },
            [&](const sa::Vector3& from, const sa::Vector3& to) {
                if (next >= used) {
                    callsMatch = false;
                    return true;
                }
                const sa::Vector3& a = calls[next * 2];
                const sa::Vector3& b = calls[next * 2 + 1];
                callsMatch = callsMatch && Bits(a.x) == Bits(from.x) && Bits(a.y) == Bits(from.y) &&
                    Bits(a.z) == Bits(from.z) && Bits(b.x) == Bits(to.x) && Bits(b.y) == Bits(to.y) && Bits(b.z) == Bits(to.z);
                return static_cast<bool>(queue[next++]);
            });
        Check(callsMatch && next == used, "tick: line of sight calls (" + std::to_string(next) + " of " + std::to_string(used) + ")");
    }
    r.Expect("=");
    const std::string expected = r.Rest();
    const std::string actual = Dump(c);
    Check(expected == actual, kind + ":\n  exe  " + expected + "\n  port " + actual);
}

void Sun(Reader& r) {
    Coronas c;
    SunInputs in;
    in.silentPatchSunSize = r.I() != 0;
    in.cameraPosition = r.V();
    in.vectorToSun = r.V();
    in.farClip = r.F();
    in.sunCoreRed = static_cast<std::uint16_t>(r.I());
    in.sunCoreGreen = static_cast<std::uint16_t>(r.I());
    in.sunCoreBlue = static_cast<std::uint16_t>(r.I());
    in.sunCoronaRed = static_cast<std::uint16_t>(r.I());
    in.sunCoronaGreen = static_cast<std::uint16_t>(r.I());
    in.sunCoronaBlue = static_cast<std::uint16_t>(r.I());
    in.sunSize = r.F();
    in.currArea = static_cast<std::int32_t>(r.I());
    in.canSeeOutside = r.I() != 0;
    const auto used = r.I();
    const bool ok = r.I() != 0;
    sa::Vector3 point{};
    if (used) {
        point = r.V();
    }
    int calls = 0;
    DoSunAndMoon(c, in, [&](const sa::Vector3& p) {
        ++calls;
        Check(Bits(p.x) == Bits(point.x) && Bits(p.y) == Bits(point.y) && Bits(p.z) == Bits(point.z), "sun: screen point");
        ScreenPoint s;
        s.ok = ok;
        return s;
    });
    Check(calls == used, "sun: CalcScreenCoors calls");
    r.Expect("=");
    const std::uint32_t sx = r.H();
    const std::uint32_t sy = r.H();
    if (!ok || !used) {
        Check(sx == std::bit_cast<std::uint32_t>(c.sunScreenX) || !used, "sun: SunScreenX");
    }
    (void)sy;
    const std::string expected = r.Rest();
    Check(expected == Dump(c), "sun:\n  exe  " + expected + "\n  port " + Dump(c));
}

void Render(Reader& r) {
    Coronas c;
    RenderInputs in;
    in.silentPatchCoronaZTest = r.I() != 0;
    in.rasterWidth = static_cast<float>(r.I());
    in.rasterHeight = static_cast<float>(r.I());
    in.farClipPlane = r.F();
    in.foggyness = r.F();
    in.cameraPosition = r.V();
    const auto slots = r.I();
    std::vector<int> indices;
    for (std::int64_t i = 0; i < slots; ++i) {
        const auto index = static_cast<std::size_t>(r.I());
        indices.push_back(static_cast<int>(index));
        Corona& k = c.coronas[index];
        k.id = r.H();
        k.position = r.V();
        k.texture = static_cast<std::int32_t>(r.I());
        k.size = r.F();
        k.angle = r.F();
        k.farClip = r.F();
        k.nearClip = r.F();
        k.fadeSpeed = r.F();
        k.red = static_cast<std::uint8_t>(r.I());
        k.green = static_cast<std::uint8_t>(r.I());
        k.blue = static_cast<std::uint8_t>(r.I());
        k.intensity = static_cast<std::uint8_t>(r.I());
        k.fadedIntensity = static_cast<std::uint8_t>(r.I());
        k.flareType = static_cast<std::uint8_t>(r.I());
        k.reflectionType = static_cast<std::uint8_t>(r.I());
        const auto b34 = r.I();
        k.checkObstacles = (b34 & 1) != 0;
        k.offScreen = (b34 & 2) != 0;
        r.I();
        k.registeredThisFrame = true;
    }
    std::vector<ScreenPoint> screen(static_cast<std::size_t>(r.I()));
    for (auto& s : screen) {
        s.ok = r.I() != 0;
        s.x = r.F();
        s.y = r.F();
        s.z = r.F();
        s.w = r.F();
        s.h = r.F();
    }
    std::vector<std::int32_t> rands(static_cast<std::size_t>(r.I()));
    for (auto& v : rands) {
        v = static_cast<std::int32_t>(r.I());
    }
    std::vector<bool> los(static_cast<std::size_t>(r.I()));
    for (std::size_t i = 0; i < los.size(); ++i) {
        los[i] = r.I() != 0;
    }
    std::vector<sa::Vector3> points;
    std::size_t nextScreen = 0, nextRand = 0, nextLos = 0;
    std::vector<CoronaSprite> sprites;
    std::vector<FlareSprite> flares;
    bool overrun = false;
    c.Render(in,
        [&](const sa::Vector3& p) {
            points.push_back(p);
            if (nextScreen >= screen.size()) {
                overrun = true;
                return ScreenPoint{};
            }
            return screen[nextScreen++];
        },
        [](const Corona& k) { return k.position; },
        [&] {
            if (nextRand >= rands.size()) {
                overrun = true;
                return 0;
            }
            return rands[nextRand++];
        },
        [&](const sa::Vector3&, const sa::Vector3&) {
            if (nextLos >= los.size()) {
                overrun = true;
                return false;
            }
            return static_cast<bool>(los[nextLos++]);
        },
        sprites, flares);
    Check(!overrun && nextScreen == screen.size() && nextRand == rands.size() && nextLos == los.size(),
        "render: the number of CalcScreenCoors, rand or line of sight calls");
    r.Expect("=");
    const auto calls = static_cast<std::size_t>(r.I());
    Check(calls == points.size(), "render: screen calls " + std::to_string(points.size()) + " vs " + std::to_string(calls));
    for (std::size_t i = 0; i < calls; ++i) {
        const sa::Vector3 p = r.V();
        if (i < points.size()) {
            Check(Bits(p.x) == Bits(points[i].x) && Bits(p.y) == Bits(points[i].y) && Bits(p.z) == Bits(points[i].z),
                "render: screen point " + std::to_string(i) + " exe " + Bits(p.x) + ' ' + Bits(p.y) + ' ' + Bits(p.z) +
                    " port " + Bits(points[i].x) + ' ' + Bits(points[i].y) + ' ' + Bits(points[i].z));
        }
    }
    const auto vertices = static_cast<std::size_t>(r.I());
    Check(vertices == sprites.size(), "render: sprites " + std::to_string(sprites.size()) + " vs " + std::to_string(vertices));
    for (std::size_t i = 0; i < vertices; ++i) {
        const float x0 = r.F(), y0 = r.F(), x2 = r.F(), y2 = r.F();
        const std::uint32_t colour = r.H();
        const bool zTest = r.I() != 0;
        if (i < sprites.size()) {
            Check(zTest == sprites[i].zTest, std::string("render: sprite depth test exe ") + (zTest ? "on" : "off") +
                    (in.silentPatchCoronaZTest ? " (SilentPatch)" : ""));
            const CoronaSprite& s = sprites[i];
            const std::uint32_t mine = static_cast<std::uint32_t>(s.alpha) << 24 | static_cast<std::uint32_t>(s.red) << 16 |
                static_cast<std::uint32_t>(s.green) << 8 | s.blue;
            Check(Bits(x0) == Bits(s.x - s.halfWidth) && Bits(y0) == Bits(s.y - s.halfHeight) &&
                    Bits(x2) == Bits(s.x + s.halfWidth) && Bits(y2) == Bits(s.y + s.halfHeight),
                "render: sprite corners exe " + Bits(x0) + ' ' + Bits(y0) + ' ' + Bits(x2) + ' ' + Bits(y2) + " port " +
                    Bits(s.x - s.halfWidth) + ' ' + Bits(s.y - s.halfHeight) + ' ' + Bits(s.x + s.halfWidth) + ' ' +
                    Bits(s.y + s.halfHeight));
            Check(colour == mine, "render: sprite colour exe " + Hex(colour) + " port " + Hex(mine));
        }
    }
    const auto flareCount = static_cast<std::size_t>(r.I());
    Check(flareCount == flares.size(), "render: flares " + std::to_string(flares.size()) + " vs " + std::to_string(flareCount));
    for (std::size_t i = 0; i < flareCount; ++i) {
        const std::uint32_t x = r.H(), y = r.H(), w = r.H(), h = r.H();
        const auto red = r.H(), green = r.H(), blue = r.H(), alpha = r.H(), intensity = r.H(), alpha2 = r.H();
        if (i < flares.size()) {
            const FlareSprite& f = flares[i];
            Check(x == std::bit_cast<std::uint32_t>(f.x) && y == std::bit_cast<std::uint32_t>(f.y) &&
                    w == std::bit_cast<std::uint32_t>(f.halfSize) && h == w,
                "render: flare position exe " + Hex(x) + ' ' + Hex(y) + ' ' + Hex(w) + " port " + Bits(f.x) + ' ' +
                    Bits(f.y) + ' ' + Bits(f.halfSize));
            Check(red == f.red && green == f.green && blue == f.blue && alpha == 255 && intensity == 255 && alpha2 == 255,
                "render: flare colour exe " + std::to_string(red) + ' ' + std::to_string(green) + ' ' + std::to_string(blue) +
                    " port " + std::to_string(f.red) + ' ' + std::to_string(f.green) + ' ' + std::to_string(f.blue));
        }
    }
    for (const int index : indices) {
        Check((r.I() != 0) == c.coronas[static_cast<std::size_t>(index)].offScreen, "render: offScreen");
    }
}

struct Recorder final : CoronaSink {
    std::vector<std::string> calls;
    bool withIds{true};
    void RegisterCorona(const CoronaRequest& q) override {
        std::ostringstream s;
        if (withIds) {
            s << "R " << Hex(q.id) << " 0 ";
        } else {
            s << (q.attachTo >= 0 ? 1 : 0) << ' ';
        }
        s << int(q.red) << ' ' << int(q.green) << ' ' << int(q.blue) << ' ' << int(q.intensity) << ' ' << Bits(q.position.x)
          << ' ' << Bits(q.position.y) << ' ' << Bits(q.position.z) << ' ' << Bits(q.size) << ' ' << Bits(q.range) << ' '
          << q.texture << ' ' << int(q.flareType) << ' ' << int(q.reflectionType) << ' ' << int(q.checkLos) << ' ';
        if (withIds) {
            s << "0 ";
        }
        s << Bits(q.normalAngle) << ' ' << int(q.neonFade) << ' ' << Bits(q.pullTowardsCamera) << ' ';
        if (withIds) {
            s << int(q.fullBrightAtStart) << ' ';
        }
        s << Bits(q.fadeSpeed);
        if (withIds) {
            s << ' ' << int(q.onlyFromBelow) << ' ' << int(q.whiteCore);
        }
        calls.push_back(s.str());
    }
    void UpdateCoronaCoors(std::uint32_t id, const sa::Vector3& p, float range, float angle) override {
        calls.push_back("U " + Hex(id) + ' ' + Bits(p.x) + ' ' + Bits(p.y) + ' ' + Bits(p.z) + ' ' + Bits(range) + ' ' + Bits(angle));
    }
};

void Lights(Reader& r) {
    const std::uint32_t base = r.H();
    LightInputs in;
    in.cameraPosition = r.V();
    LightEntity e;
    e.matrix = r.M();
    e.visible = r.I() != 0;
    e.renderDamaged = r.I() != 0;
    const auto kind = r.I();
    e.isVehicle = kind == 2;
    e.isObject = kind == 4;
    e.renderScorched = r.I() != 0;
    e.trainCrossingEnabled = r.I() != 0;
    e.modelIndex = static_cast<std::int32_t>(r.I());
    e.randomSeed = static_cast<std::uint16_t>(r.I());
    const auto hours = static_cast<std::uint8_t>(r.I());
    const auto minutes = static_cast<std::uint8_t>(r.I());
    const auto seconds = static_cast<std::uint16_t>(r.I());
    in.dayNightBalance = sa::DayNightBalance(sa::ClockMinutesToday(hours, minutes, seconds));
    in.timeInMs = static_cast<std::uint32_t>(r.I());
    in.frameCounter = static_cast<std::uint32_t>(r.I());
    in.wetRoads = r.F();
    in.rain = r.F();
    in.spriteBrightness = r.F();
    in.laRiotsActiveHere = r.I() != 0;
    in.bridgeLightsFlashing = r.I() != 0;
    std::vector<Light2dEffect> effects(static_cast<std::size_t>(r.I()));
    for (auto& x : effects) {
        x.position = r.V();
        x.red = static_cast<std::uint8_t>(r.I());
        x.green = static_cast<std::uint8_t>(r.I());
        x.blue = static_cast<std::uint8_t>(r.I());
        x.coronaFarClip = r.F();
        x.pointLightRange = r.F();
        x.coronaSize = r.F();
        x.flags = static_cast<std::uint16_t>(r.I());
        x.flash = static_cast<std::uint8_t>(r.I());
        x.reflection = static_cast<std::uint8_t>(r.I());
        x.flareType = static_cast<std::uint8_t>(r.I());
        x.offsetX = static_cast<std::int8_t>(r.I());
        x.offsetY = static_cast<std::int8_t>(r.I());
        x.offsetZ = static_cast<std::int8_t>(r.I());
        x.coronaTexture = static_cast<std::int32_t>(r.I());
        x.shadowSize = r.F();
        x.shadowColorMultiplier = static_cast<std::uint8_t>(r.I());
        x.shadowZDistance = static_cast<std::uint8_t>(r.I());
        x.shadowTexture = static_cast<std::int32_t>(r.I());
    }
    std::vector<std::int32_t> rands(static_cast<std::size_t>(r.I()));
    for (auto& v : rands) {
        v = static_cast<std::int32_t>(r.I());
    }
    std::size_t next = 0;
    Recorder recorder;
    std::vector<sa::coronas::PointLightRequest> pointLights;
    std::vector<sa::StaticShadowStore> shadows;
    ProcessLightsForEntity(recorder, e, effects, in, base, [&] { return next < rands.size() ? rands[next++] : 0; },
        nullptr, &pointLights, &shadows);
    Check(next == rands.size(), "lfe: rand calls");
    r.Expect("=");
    const auto count = static_cast<std::size_t>(r.I());
    Check(count == recorder.calls.size(), "lfe: calls " + std::to_string(recorder.calls.size()) + " vs " + std::to_string(count));
    for (std::size_t i = 0; i < count; ++i) {
        const std::string kind2 = r.Word();
        const std::size_t words = kind2 == "R" ? 23 : 6;
        std::string expected = kind2;
        for (std::size_t w = 0; w < words; ++w) {
            expected += ' ' + r.Word();
        }
        if (i < recorder.calls.size()) {
            Check(expected == recorder.calls[i], "lfe call " + std::to_string(i) + ":\n  exe  " + expected + "\n  port " + recorder.calls[i]);
        }
    }
    // The point lights: type, position, direction (zero), range, colour, fog type, extra shadows (1),
    // affected entity (none).
    r.Expect("|");
    const auto lights = static_cast<std::size_t>(r.I());
    Check(lights == pointLights.size(), "lfe: point lights " + std::to_string(pointLights.size()) + " vs " + std::to_string(lights));
    for (std::size_t i = 0; i < lights; ++i) {
        std::string expected = r.Word();
        for (std::size_t w = 0; w < 13; ++w) {
            expected += ' ' + r.Word();
        }
        if (i < pointLights.size()) {
            const auto& p = pointLights[i];
            char port[256];
            std::snprintf(port, sizeof port, "%u %08x %08x %08x 00000000 00000000 00000000 %08x %08x %08x %08x %u 1 0",
                static_cast<unsigned>(p.type), std::bit_cast<std::uint32_t>(p.position.x),
                std::bit_cast<std::uint32_t>(p.position.y), std::bit_cast<std::uint32_t>(p.position.z),
                std::bit_cast<std::uint32_t>(p.range), std::bit_cast<std::uint32_t>(p.red),
                std::bit_cast<std::uint32_t>(p.green), std::bit_cast<std::uint32_t>(p.blue),
                static_cast<unsigned>(p.fogType));
            Check(expected == port, "lfe point light " + std::to_string(i) + ":\n  exe  " + expected + "\n  port " + port);
        }
    }
    // The light pools: id - entity, type, texture, position, front, side, intensity, colour,
    // z distance, scale, draw distance, temporary, up distance.
    r.Expect("|");
    const auto stores = static_cast<std::size_t>(r.I());
    Check(stores == shadows.size(), "lfe: shadows " + std::to_string(shadows.size()) + " vs " + std::to_string(stores));
    for (std::size_t i = 0; i < stores; ++i) {
        std::string expected = r.Word();
        for (std::size_t w = 0; w < 18; ++w) {
            expected += ' ' + r.Word();
        }
        if (i < shadows.size()) {
            const auto& q = shadows[i];
            char port[384];
            std::snprintf(port, sizeof port,
                "%x %u %d %08x %08x %08x %08x %08x %08x %08x %u %u %u %u %08x %08x %08x %u %08x",
                static_cast<unsigned>(q.id - base), static_cast<unsigned>(q.type), static_cast<int>(q.texture),
                std::bit_cast<std::uint32_t>(q.position.x), std::bit_cast<std::uint32_t>(q.position.y),
                std::bit_cast<std::uint32_t>(q.position.z), std::bit_cast<std::uint32_t>(q.frontX),
                std::bit_cast<std::uint32_t>(q.frontY), std::bit_cast<std::uint32_t>(q.sideX),
                std::bit_cast<std::uint32_t>(q.sideY), static_cast<unsigned>(static_cast<std::uint16_t>(q.intensity)),
                static_cast<unsigned>(q.red), static_cast<unsigned>(q.green), static_cast<unsigned>(q.blue),
                std::bit_cast<std::uint32_t>(q.zDistance), std::bit_cast<std::uint32_t>(q.scale),
                std::bit_cast<std::uint32_t>(q.drawDistance), static_cast<unsigned>(q.temporary),
                std::bit_cast<std::uint32_t>(q.upDistance));
            Check(expected == port, "lfe shadow " + std::to_string(i) + ":\n  exe  " + expected + "\n  port " + port);
        }
    }
}

struct VehicleRecord {
    VehicleLightsState v;
    VehicleLightsInputs in;
};

VehicleRecord ReadVehicle(Reader& r) {
    VehicleRecord x;
    VehicleLightsState& v = x.v;
    v.matrix = r.M();
    v.randomSeed = static_cast<std::uint16_t>(r.I());
    v.modelIndex = static_cast<std::int32_t>(r.I());
    v.status = static_cast<std::uint8_t>(r.I());
    v.contactSurfaceBrightness = r.F();
    v.engineOn = r.I() != 0;
    v.handbrakeOn = r.I() != 0;
    v.lightsOn = r.I() != 0;
    v.alarmState = static_cast<std::uint16_t>(r.I());
    v.brakePedal = r.F();
    v.overrideLights = static_cast<std::uint8_t>(r.I());
    v.halogenLights = r.I() != 0;
    v.hasDriver = r.I() != 0;
    v.driverRandomSeed = static_cast<std::uint16_t>(r.I());
    v.driverPedType = static_cast<std::uint32_t>(r.I());
    v.isAutomobile = r.I() != 0;
    v.isTrain = r.I() != 0;
    for (auto& s : v.lightStatus) {
        s = static_cast<std::uint32_t>(r.I());
    }
    v.rearBumperDamaged = (r.I() & 0xF) != 0;
    v.renderLights = static_cast<std::uint8_t>(r.I());
    v.popUpRotation = r.F();
    for (auto& d : v.dummies) {
        d = r.V();
    }
    VehicleLightsInputs& in = x.in;
    in.clockHours = static_cast<std::uint8_t>(r.I());
    in.clockMinutes = static_cast<std::uint8_t>(r.I());
    in.foggyness = r.F();
    in.wetRoads = r.F();
    in.camNoRain = r.I() != 0;
    in.currentZoneIsGangArea = r.I() != 0;
    in.lodDistMultiplier = r.F();
    in.firstPersonCamera = r.I() == 16;
    in.timeStep = r.F();
    in.timeInMs = static_cast<std::uint32_t>(r.I());
    in.forceLightsOff = r.I() != 0;
    in.cameraPosition = r.V();
    in.isPlayerVehicle = r.I() != 0;
    return x;
}

void Vehicle(const std::string& kind, Reader& r) {
    VehicleRecord x = ReadVehicle(r);
    if (kind == "vls") {
        r.Expect("=");
        Check((r.I() != 0) == GetVehicleLightsStatus(x.v, x.in), "vls: GetVehicleLightsStatus");
        return;
    }
    if (kind == "beam") {
        r.Expect("=");
        const std::pair<int, bool> lights[] = {{0, true}, {0, false}, {1, true}, {1, false}};
        for (const auto& [light, right] : lights) {
            const HeadLightBeam beam = DoHeadLightBeam(x.v, x.in.cameraPosition, light, right);
            const bool drawn = r.I() != 0;
            Check(drawn == beam.drawn, "beam: drawn");
            if (!drawn) {
                continue;
            }
            std::string expected, actual;
            for (int i = 0; i < 5; ++i) {
                const sa::Vector3 p = r.V();
                expected += Bits(p.x) + ' ' + Bits(p.y) + ' ' + Bits(p.z) + ' ';
                actual += Bits(beam.vertices[i].x) + ' ' + Bits(beam.vertices[i].y) + ' ' + Bits(beam.vertices[i].z) + ' ';
            }
            for (int i = 0; i < 5; ++i) {
                expected += std::to_string(r.I()) + ' ';
                actual += std::to_string(beam.alpha[i]) + ' ';
            }
            Check(expected == actual, "beam " + std::to_string(light) + (right ? "R" : "L") + ":\n  exe  " + expected + "\n  port " + actual);
        }
        return;
    }
    const auto flags = static_cast<std::uint32_t>(r.I());
    x.v.moveSpeed = r.V();
    Recorder recorder;
    recorder.withIds = false;
    VehicleLightsEffects effects;
    DoVehicleLights(recorder, x.v, x.in, flags, 7, 0x1000, &effects);
    r.Expect("=");
    Check((r.I() != 0) == x.v.lightsOn, "vdl: bLightsOn");
    Check(r.I() == x.v.renderLights, "vdl: m_renderLights " + std::to_string(x.v.renderLights));
    Check(r.H() == std::bit_cast<std::uint32_t>(x.v.popUpRotation), "vdl: pop-up rotation");
    const auto count = static_cast<std::size_t>(r.I());
    Check(count == recorder.calls.size(), "vdl: calls " + std::to_string(recorder.calls.size()) + " vs " + std::to_string(count));
    for (std::size_t i = 0; i < count; ++i) {
        std::string expected = r.Word();
        for (int w = 0; w < 17; ++w) {
            expected += ' ' + r.Word();
        }
        if (i < recorder.calls.size()) {
            Check(expected == recorder.calls[i], "vdl call " + std::to_string(i) + ":\n  exe  " + expected + "\n  port " + recorder.calls[i]);
        }
    }
    // DoHeadLightReflection's call (flags, left, right) and CPointLights::AddLight.
    r.Expect("|");
    const auto reflections = r.I();
    Check(reflections == (effects.reflection ? 1 : 0), "vdl: DoHeadLightReflection calls");
    for (std::int64_t i = 0; i < reflections; ++i) {
        const auto f = static_cast<std::uint32_t>(r.I());
        const bool left = r.I() != 0, right = r.I() != 0;
        Check(f == flags && left == effects.reflectionLeft && right == effects.reflectionRight,
              "vdl: DoHeadLightReflection left/right");
    }
    r.Expect("|");
    const auto lights = static_cast<std::size_t>(r.I());
    Check(lights == effects.pointLights.size(), "vdl: AddLight calls " + std::to_string(effects.pointLights.size()) +
                                                    " vs " + std::to_string(lights));
    for (std::size_t i = 0; i < lights; ++i) {
        std::string expected = r.Word();
        for (int w = 0; w < 13; ++w) {
            expected += ' ' + r.Word();
        }
        if (i < effects.pointLights.size()) {
            const VehiclePointLight& l = effects.pointLights[i];
            const std::string actual = "1 " + Bits(l.position.x) + ' ' + Bits(l.position.y) + ' ' + Bits(l.position.z) +
                ' ' + Bits(l.direction.x) + ' ' + Bits(l.direction.y) + ' ' + Bits(l.direction.z) + ' ' +
                Bits(l.radius) + ' ' + Bits(l.red) + ' ' + Bits(l.green) + ' ' + Bits(l.blue) + ' ' +
                std::to_string(l.fogType) + " 0 " + (l.attached ? "1" : "0");
            Check(expected == actual, "vdl AddLight " + std::to_string(i) + ":\n  exe  " + expected + "\n  port " + actual);
        }
    }
}

std::string ShadowText(const CarLightShadow& s) {
    return Bits(s.position.x) + ' ' + Bits(s.position.y) + ' ' + Bits(s.position.z) + ' ' + Bits(s.frontX) + ' ' +
           Bits(s.frontY) + ' ' + Bits(s.sideX) + ' ' + Bits(s.sideY);
}

// DoHeadLightReflection: the StoreCarLightShadow call it makes (its id is the vehicle + 0x16).
void Reflection(Reader& r) {
    VehicleLightsState v;
    const sa::Matrix m = r.M();
    v.matrix = m;
    v.modelIndex = static_cast<std::int32_t>(r.I());
    v.dummies[0] = r.V();
    v.isBike = r.I() != 0;
    const auto flags = static_cast<std::uint32_t>(r.I());
    const bool left = r.I() != 0, right = r.I() != 0;
    r.Expect("=");
    CarLightShadow s;
    const bool stored = DoHeadLightReflection(v, m, flags, left, right, s);
    const auto count = r.I();
    Check(count == (stored ? 1 : 0), "refl: stores");
    if (count != 1 || !stored) {
        return;
    }
    Check(r.I() == 0x16, "refl: id offset");
    Check((r.I() == 0) == s.twin, "refl: texture");
    std::string expected = r.Word();
    for (int w = 0; w < 6; ++w) {
        expected += ' ' + r.Word();
    }
    Check(expected == ShadowText(s), "refl:\n  exe  " + expected + "\n  port " + ShadowText(s));
    Check(r.I() == s.red && r.I() == s.green && r.I() == s.blue, "refl: colour");
    Check(r.H() == std::bit_cast<std::uint32_t>(s.behind), "refl: distance behind");
}

// StoreCarLightShadow: which store, with what.
void CarLightShadowStore(Reader& r) {
    CarLightShadowInputs in;
    in.cameraPosition = r.V();
    in.cameraFrontX = r.F();
    in.cameraFrontY = r.F();
    const auto mode = r.I();
    const bool flag = r.I() != 0;
    in.cameraOverride = mode == 1 || mode == 0x25 || flag;
    CarLightShadow s;
    s.position = r.V();
    s.frontX = r.F();
    s.frontY = r.F();
    s.sideX = r.F();
    s.sideY = r.F();
    s.red = static_cast<std::uint8_t>(r.I());
    s.green = static_cast<std::uint8_t>(r.I());
    s.blue = static_cast<std::uint8_t>(r.I());
    s.behind = r.F();
    in.moveSpeed = r.V();
    in.timeStep = r.F();
    in.isPlayerVehicle = r.I() != 0;
    const auto texture = r.I();
    r.Expect("=");
    const CarLightShadowKind kind = StoreCarLightShadow(s, in);
    const auto count = r.I();
    Check(count == (kind == CarLightShadowKind::None ? 0 : 1), "clsh: stores");
    if (count != 1 || kind == CarLightShadowKind::None) {
        return;
    }
    const std::string what = r.Word();
    Check(what == (kind == CarLightShadowKind::Static ? "static" : "stored"), "clsh: static or stored");
    Check(r.I() == 2 && r.I() == texture, "clsh: type and texture");
    std::string expected = r.Word();
    for (int w = 0; w < 6; ++w) {
        expected += ' ' + r.Word();
    }
    Check(expected == ShadowText(s), "clsh:\n  exe  " + expected + "\n  port " + ShadowText(s));
    Check(r.I() == 0x80, "clsh: intensity");
    const int red = static_cast<int>(r.I()), green = static_cast<int>(r.I()), blue = static_cast<int>(r.I());
    Check(red == s.red && green == s.green && blue == s.blue,
          "clsh: colour exe " + std::to_string(red) + " port " + std::to_string(s.red));
    Check(r.H() == 0x40C00000u, "clsh: z distance");
    if (what == "static") {
        Check(r.H() == 0x3F800000u && r.H() == 0 && r.I() == 0 && r.H() == 0x3ECCCCCDu, "clsh: static parameters");
    } else {
        Check(r.I() == 0 && r.H() == 0x3F800000u && r.I() == 0 && (r.I() != 0) == in.isPlayerVehicle,
              "clsh: stored parameters");
    }
}

// Checks of the port's own behaviour that need no fixture.
void Behaviour() {
    // The anim flashes (bug 182): Ten Green Bottles' anim4x lights, 512 ms on and off, 128 ms apart.
    Check(sa::coronas::AnimFlashLit(sa::coronas::kFlashAnimSpeed4x, 0, 511) == 0, "anim4x light 0 off before 512 ms");
    Check(sa::coronas::AnimFlashLit(sa::coronas::kFlashAnimSpeed4x, 0, 512) == 1, "anim4x light 0 on at 512 ms");
    Check(sa::coronas::AnimFlashLit(sa::coronas::kFlashAnimSpeed4x, 1, 384) == 1, "anim4x light 1 on 128 ms earlier");
    Check(sa::coronas::AnimFlashLit(sa::coronas::kFlashAnimSpeed4x, 0, 1024) == 0, "anim4x period 1024 ms");
    Check(sa::coronas::AnimFlashLit(sa::coronas::kFlashAnimSpeed2x, 0, 1024) == 1, "anim2x on at 1024 ms");
    Check(sa::coronas::AnimFlashLit(sa::coronas::kFlashAnimSpeed1x, 1, 1536) == 1, "anim1x light 1 on 512 ms earlier");
    Check(sa::coronas::AnimFlashLit(sa::coronas::kFlashDefault, 0, 0) == -1, "not an anim flash");
    Coronas c;
    CoronaRequest q;
    q.id = 7;
    q.intensity = 255;
    q.range = 100.0f;
    q.size = 1.0f;
    q.texture = kShinyStar;
    q.fadeSpeed = 15.0f;
    c.RegisterCorona(q, {0, 0, 0}, nullptr);
    Check(c.numCoronas == 1 && c.coronas[0].id == 7 && c.coronas[0].fadedIntensity == 0, "a new corona starts faded out");
    q.position = {200.0f, 0.0f, 0.0f};
    q.id = 8;
    c.RegisterCorona(q, {0, 0, 0}, nullptr);
    Check(c.numCoronas == 1, "a corona beyond its range is not registered");
    for (int i = 0; i < 40; ++i) {
        c.coronas[0].offScreen = false;
        c.RegisterCorona({.id = 7, .intensity = 255, .range = 100.0f, .texture = kShinyStar, .fadeSpeed = 15.0f}, {0, 0, 0}, nullptr);
        c.Update({.timeStep = 1.0f}, [](std::int32_t) { return true; }, [](const sa::Vector3&, const sa::Vector3&) { return true; });
    }
    Check(c.coronas[0].fadedIntensity == 255, "a registered corona on screen fades in to its intensity");
    for (int i = 0; i < 40; ++i) {
        c.Update({.timeStep = 1.0f}, [](std::int32_t) { return true; }, [](const sa::Vector3&, const sa::Vector3&) { return true; });
    }
    Check(c.numCoronas == 0 && c.coronas[0].id == 0, "a corona no longer registered fades out and frees its slot");

    VehicleLightsState v;
    VehicleLightsInputs in;
    v.randomSeed = 0;
    v.contactSurfaceBrightness = 1.0f;
    in.clockHours = 12;
    Check(!GetVehicleLightsStatus(v, in), "lights off at noon");
    in.clockHours = 22;
    Check(GetVehicleLightsStatus(v, in), "lights on at 22:00");
    in.clockHours = 12;
    v.contactSurfaceBrightness = 0.0f;
    in.camNoRain = true;
    Check(GetVehicleLightsStatus(v, in), "lights on in a tunnel");

    // SilentPatch 1.1.33.1's SunSizeHack (bugs 230, 15): the sun at min(far clip, 1500) × 0.665;
    // the reference install's sun at 06:00 stands 997.5 m from the camera (FrameCapture.asi).
    for (const bool hack : {false, true}) {
        Coronas s;
        SunInputs sun;
        sun.vectorToSun = {0.0f, 1.0f, 0.0f};
        sun.farClip = 1500.0f;
        sun.sunSize = 1.0f;
        sun.silentPatchSunSize = hack;
        DoSunAndMoon(s, sun, [](const sa::Vector3&) { return ScreenPoint{}; });
        Check(s.coronas[0].id == 1 && s.coronas[0].position.y == (hack ? 1500.0f * 0.665f : 1500.0f * 0.95f),
            "sun distance with and without SunSizeHack");
        Check(!hack || std::fabs(s.coronas[0].position.y - 997.5f) < 0.01f, "SunSizeHack puts the sun at 997.5 m");
        sun.farClip = 3000.0f;
        DoSunAndMoon(s, sun, [](const sa::Vector3&) { return ScreenPoint{}; });
        Check(s.coronas[0].position.y == (hack ? 1500.0f * 0.665f : 3000.0f * 0.95f), "SunSizeHack caps the far clip at 1500");
        sun.farClip = 400.0f;
        DoSunAndMoon(s, sun, [](const sa::Vector3&) { return ScreenPoint{}; });
        Check(s.coronas[0].position.y == 400.0f * (hack ? 0.665f : 0.95f), "SunSizeHack scales a near far clip too");
    }
    // SilentPatch's "PS2 sun" (bug 230): an obstacle-checked corona is drawn without the depth
    // test; one without the check, and every corona in the executable, with it.
    for (const bool patch : {false, true}) {
        Coronas r;
        for (int slot = 0; slot < 2; ++slot) {
            Corona& k = r.coronas[static_cast<std::size_t>(slot)];
            k.id = static_cast<std::uint32_t>(slot + 1);
            k.texture = kShinyStar;
            k.size = 1.0f;
            k.farClip = 1000.0f;
            k.nearClip = 1.5f;
            k.red = k.green = k.blue = k.intensity = k.fadedIntensity = 255;
            k.checkObstacles = slot == 1;
        }
        RenderInputs ri;
        ri.silentPatchCoronaZTest = patch;
        std::vector<CoronaSprite> sprites;
        std::vector<FlareSprite> flares;
        r.Render(ri, [](const sa::Vector3&) { return ScreenPoint{true, 320.0f, 224.0f, 100.0f, 6.4f, 4.48f}; },
            [](const Corona& k) { return k.position; }, [] { return 0; },
            [](const sa::Vector3&, const sa::Vector3&) { return false; }, sprites, flares);
        Check(sprites.size() == 2 && sprites[0].zTest && sprites[1].zTest == !patch,
            "corona depth test with and without SilentPatch");
    }
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    try {
        Behaviour();
        if (argc > 1) {
            std::ifstream file(argv[1]);
            if (!file) {
                std::cerr << "cannot open " << argv[1] << '\n';
                return 2;
            }
            std::string line;
            SequenceState state;
            std::map<std::string, int> counts;
            while (std::getline(file, line)) {
                if (line.empty()) {
                    continue;
                }
                ++records;
                Reader r(line);
                const std::string kind = r.Word();
                ++counts[kind];
                if (kind == "seq") {
                    state = SequenceState{};
                } else if (kind == "reg" || kind == "upd" || kind == "off" || kind == "tick") {
                    Sequence(state, kind, r);
                } else if (kind == "sun") {
                    Sun(r);
                } else if (kind == "ren") {
                    Render(r);
                } else if (kind == "lfe") {
                    Lights(r);
                } else if (kind == "vls" || kind == "vdl" || kind == "beam") {
                    Vehicle(kind, r);
                } else if (kind == "refl") {
                    Reflection(r);
                } else if (kind == "clsh") {
                    CarLightShadowStore(r);
                } else {
                    throw std::runtime_error("unknown record " + kind);
                }
            }
            for (const auto& [kind, n] : counts) {
                std::cout << kind << ' ' << n << '\n';
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "error at record " << records << ": " << e.what() << '\n';
        return 2;
    }
    if (failures) {
        std::cerr << failures << " mismatches\n";
        return 1;
    }
    std::cout << "coronas comparison passed\n";
    return 0;
}
