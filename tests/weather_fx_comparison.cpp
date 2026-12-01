// The weather effects against the executable: the fixture of tools/prepare_weather_fx_oracle.py
// (CWeather::RenderRainStreaks, AddRain, CClouds::MovingFogRender, CPostEffects::HeatHazeFX,
// CCoronas::RenderReflections run in Unicorn), compared bit for bit. Without a fixture only the
// behaviour checks below run.
#include "WeatherFx.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace sa;
using namespace sa::weatherfx;

int failures{};
int records{};
std::map<std::string, int> printed;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (printed[what.substr(0, what.find_first_of(":\n "))]++ < 4) {
            std::cerr << "FAILED (record " << records << "): " << what << '\n';
        }
        ++failures;
    }
}

std::string Bits(float v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", std::bit_cast<std::uint32_t>(v));
    return buffer;
}

bool Same(float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); }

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
    Vector3 V() {
        const float x = F();
        const float y = F();
        const float z = F();
        return {x, y, z};
    }
    std::optional<float> MaybeF() {
        const std::string w = Word();
        if (w == "-") {
            return std::nullopt;
        }
        return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(w, nullptr, 16)));
    }
    void Expect(const char* token) {
        const std::string w = Word();
        if (w != token) {
            throw std::runtime_error(std::string("malformed fixture, expected ") + token + " got " + w);
        }
    }
};

struct Common {
    Vector3 cam, right, fwd, up;
    float orientation, rain, wind;
    Vector3 windDir;
    float uw;
    std::int32_t area;
    float timeStep;
    bool camNoRain, playerNoRain;
};

Common ReadCommon(Reader& r) {
    Common c;
    c.cam = r.V();
    c.right = r.V();
    c.fwd = r.V();
    c.up = r.V();
    c.orientation = r.F();
    c.rain = r.F();
    c.wind = r.F();
    c.windDir = r.V();
    c.uw = r.F();
    c.area = static_cast<std::int32_t>(r.I());
    c.timeStep = r.F();
    c.camNoRain = r.I() != 0;
    c.playerNoRain = r.I() != 0;
    return c;
}

// The recorded calls after "|": count, then each event.
struct Event {
    std::string kind;
    std::vector<float> f;
    std::vector<std::int64_t> i;
    std::string name;
    std::optional<float> answer;
};

std::vector<Event> ReadEvents(Reader& r) {
    std::vector<Event> events(static_cast<std::size_t>(r.I()));
    for (Event& e : events) {
        e.kind = r.Word();
        if (e.kind == "v3") {
            for (int k = 0; k < 3; ++k) e.f.push_back(r.F());
            e.i.push_back(r.H());
            e.f.push_back(r.F());
            e.f.push_back(r.F());
        } else if (e.kind == "v2") {
            e.f.push_back(r.F());
            e.f.push_back(r.F());
            e.i.push_back(r.H());
            e.f.push_back(r.F());
            e.f.push_back(r.F());
        } else if (e.kind == "line") {
            for (int k = 0; k < 4; ++k) e.f.push_back(r.F());
            e.answer = r.MaybeF();
        } else if (e.kind == "prt") {
            e.name = r.Word();
            for (int k = 0; k < 17; ++k) e.f.push_back(r.F());
            e.i.push_back(r.I());
        } else if (e.kind == "screen") {
            for (int k = 0; k < 3; ++k) e.f.push_back(r.F());
        } else if (e.kind == "sprite") {
            for (int k = 0; k < 4; ++k) e.f.push_back(r.F());
            for (int k = 0; k < 4; ++k) e.i.push_back(r.I());
            e.f.push_back(r.F());
        } else {
            throw std::runtime_error("unknown event " + e.kind);
        }
    }
    return events;
}

// One state per case number, rebuilt when the number changes.
template <typename T>
struct CaseState {
    std::int64_t number{-1};
    std::unique_ptr<T> object;
    CrtRandom random;
    bool Begin(std::int64_t n, std::uint32_t seed) {
        if (n == number) {
            return false;
        }
        number = n;
        object = std::make_unique<T>();
        random.Seed(seed);
        return true;
    }
};

CaseState<RainStreaks> streakCase;
CaseState<Rain> rainCase;
CaseState<MovingFog> fogCase;
CaseState<HeatHaze> heatCase;

void Streaks(Reader& r) {
    const std::int64_t n = r.I();
    const std::uint32_t seed = static_cast<std::uint32_t>(r.I());
    streakCase.Begin(n, seed);
    const Common c = ReadCommon(r);
    RainStreakInputs in;
    in.codePaused = r.I() != 0;
    in.fogReduction = static_cast<std::int32_t>(r.I());
    in.rain = c.rain;
    in.camNoRain = c.camNoRain;
    in.playerNoRain = c.playerNoRain;
    in.underWaterness = c.uw;
    in.currArea = c.area;
    in.cameraPosition = c.cam;
    in.cameraForward = c.fwd;
    in.wind = c.wind;
    in.windDir = c.windDir;
    r.Expect("=");
    std::vector<LineVertex> lines;
    RainStreaks& s = *streakCase.object;
    s.Render(in, streakCase.random, lines);
    Check(s.currentStrength == r.I(), "streaks: current strength");
    const bool allocated = r.I() != 0;
    Check(s.allocated == allocated, "streaks: allocated");
    if (allocated) {
        for (int i = 0; i < RainStreaks::kCount; ++i) {
            const auto x = r.I(), y = r.I(), z = r.I(), st = r.I();
            Check(s.x[i] == x && s.y[i] == y && s.z[i] == z && s.strength[i] == st,
                  "streaks: streak " + std::to_string(i) + " " + std::to_string(s.x[i]) + "," + std::to_string(s.y[i]) +
                      "," + std::to_string(s.z[i]) + "/" + std::to_string(s.strength[i]) + " exe " + std::to_string(x) +
                      "," + std::to_string(y) + "," + std::to_string(z) + "/" + std::to_string(st));
        }
    }
    r.Expect("|");
    const auto events = ReadEvents(r);
    Check(events.size() == lines.size(), "streaks: vertex count " + std::to_string(lines.size()) + " exe " +
                                             std::to_string(events.size()));
    for (std::size_t k = 0; k < std::min(events.size(), lines.size()); ++k) {
        const LineVertex& v = lines[k];
        const Event& e = events[k];
        const std::uint32_t colour = (static_cast<std::uint32_t>(v.alpha) << 24) | (v.red << 16) | (v.green << 8) | v.blue;
        Check(Same(v.position.x, e.f[0]) && Same(v.position.y, e.f[1]) && Same(v.position.z, e.f[2]),
              "streaks: vertex " + std::to_string(k) + " " + Bits(v.position.x) + " " + Bits(v.position.y) + " " +
                  Bits(v.position.z) + " exe " + Bits(e.f[0]) + " " + Bits(e.f[1]) + " " + Bits(e.f[2]));
        Check(colour == static_cast<std::uint32_t>(e.i[0]), "streaks: colour " + std::to_string(k));
    }
}

void CheckParticle(const vehfx::Particle& p, const Event& e, std::size_t k) {
    const char* name = p.system == vehfx::StaticSystem::Sand2 ? "Sand2" : p.system == vehfx::StaticSystem::Splash ? "Splash" : "?";
    Check(e.name == name, "rain: particle system " + std::to_string(k));
    const float got[17] = {p.position.x, p.position.y, p.position.z, p.velocity.x, p.velocity.y, p.velocity.z,
                           p.timeSince, p.mult.colour[0], p.mult.colour[1], p.mult.colour[2], p.mult.colour[3],
                           p.mult.size, p.mult.rotation, p.mult.life, p.rotZ, p.brightness, p.lightMult};
    for (int j = 0; j < 17; ++j) {
        Check(Same(got[j], e.f[j]), "rain: particle " + std::to_string(k) + " field " + std::to_string(j) + " " +
                                        Bits(got[j]) + " exe " + Bits(e.f[j]));
    }
    Check((p.local ? 1 : 0) == e.i[0], "rain: particle local");
}

void RainCase(Reader& r) {
    const std::int64_t n = r.I();
    const std::uint32_t seed = static_cast<std::uint32_t>(r.I());
    rainCase.Begin(n, seed);
    const Common c = ReadCommon(r);
    RainInputs in;
    in.playerExists = r.I() != 0;
    in.playerAreaCode = static_cast<std::int32_t>(r.I());
    const bool vehicle = r.I() != 0;
    in.lookingLRBFirstPerson = r.I() != 0;
    const bool roof = r.I() != 0;
    in.playerVehicleHasRoof = vehicle && roof;
    std::vector<std::optional<float>> answers;
    for (int k = 0; k < 12; ++k) answers.push_back(r.MaybeF());
    in.camNoRain = c.camNoRain;
    in.playerNoRain = c.playerNoRain;
    in.underWaterness = c.uw;
    in.currArea = c.area;
    in.cameraPosition = c.cam;
    in.cameraForward = c.fwd;
    in.cameraOrientation = c.orientation;
    in.rain = c.rain;
    in.wind = c.wind;
    in.windDir = c.windDir;
    std::vector<Vector3> origins;
    std::size_t next = 0;
    in.verticalLine = [&](const Vector3& origin, float zEnd, float& hitZ) {
        origins.push_back({origin.x, origin.y, origin.z});
        (void)zEnd;
        const auto a = next < answers.size() ? answers[next] : std::nullopt;
        ++next;
        if (a) {
            hitZ = *a;
            return true;
        }
        return false;
    };
    r.Expect("=");
    const auto rained = r.I(), timer = r.I();
    const float haze = r.F();
    r.Expect("|");
    const auto events = ReadEvents(r);
    std::vector<vehfx::Particle> particles;
    Rain& rain = *rainCase.object;
    rain.Add(in, rainCase.random, particles);
    Check(rain.rainedRecently == rained && rain.streamAfterRainTimer == timer, "rain: timers");
    Check(Same(rain.hazeAlpha, haze), "rain: haze alpha " + Bits(rain.hazeAlpha) + " exe " + Bits(haze));
    std::size_t lineIndex = 0, particleIndex = 0;
    for (const Event& e : events) {
        if (e.kind == "line") {
            Check(lineIndex < origins.size() && Same(origins[lineIndex].x, e.f[0]) && Same(origins[lineIndex].y, e.f[1]) &&
                      Same(origins[lineIndex].z, e.f[2]),
                  "rain: line origin " + std::to_string(lineIndex));
            ++lineIndex;
        } else if (e.kind == "prt") {
            if (particleIndex < particles.size()) {
                CheckParticle(particles[particleIndex], e, particleIndex);
            }
            ++particleIndex;
        }
    }
    Check(lineIndex == origins.size(), "rain: line count");
    Check(particleIndex == particles.size(), "rain: particle count " + std::to_string(particles.size()) + " exe " +
                                                 std::to_string(particleIndex));
}

void Fog(Reader& r) {
    const std::int64_t n = r.I();
    const std::uint32_t seed = static_cast<std::uint32_t>(r.I());
    fogCase.Begin(n, seed);
    const Common c = ReadCommon(r);
    MovingFogInputs in;
    in.playerAreaCode = static_cast<std::int32_t>(r.I());
    in.foggynessSf = r.F();
    in.skyBottomRed = static_cast<std::uint16_t>(r.I());
    in.skyBottomGreen = static_cast<std::uint16_t>(r.I());
    in.skyBottomBlue = static_cast<std::uint16_t>(r.I());
    in.currArea = c.area;
    in.timeStep = c.timeStep;
    in.camNoRain = c.camNoRain;
    in.playerNoRain = c.playerNoRain;
    in.underWaterness = c.uw;
    in.cameraPosition = c.cam;
    in.cameraRight = c.right;
    in.cameraUp = c.up;
    r.Expect("=");
    MovingFog& fog = *fogCase.object;
    std::vector<FogQuad> quads;
    fog.Render(in, fogCase.random, quads);
    const float fx = r.F();
    Check(Same(fog.fxIntensity, fx), "fog: fx intensity");
    const auto count = r.I();
    int used = 0;
    for (bool u : fog.used) used += u ? 1 : 0;
    Check(used == count, "fog: used slots " + std::to_string(used) + " exe " + std::to_string(count));
    for (std::int64_t k = 0; k < count; ++k) {
        const auto slot = static_cast<std::size_t>(r.I());
        const Vector3 p = r.V();
        const float size = r.F(), inten = r.F(), mx = r.F(), sp = r.F();
        Check(fog.used[slot] && Same(fog.position[slot].x, p.x) && Same(fog.position[slot].y, p.y) &&
                  Same(fog.position[slot].z, p.z) && Same(fog.size[slot], size) && Same(fog.intensity[slot], inten) &&
                  Same(fog.maxIntensity[slot], mx) && Same(fog.speed[slot], sp),
              "fog: slot " + std::to_string(slot));
    }
    r.Expect("|");
    const auto events = ReadEvents(r);
    // MovingFogRender writes six vertices a quad, the corners of m_nPrimIndices 0, 1, 2, 0, 2, 3.
    Check(events.size() == quads.size() * 6, "fog: vertex count");
    static const int kCorner[6] = {0, 1, 2, 0, 2, 3};
    static const float kU[4] = {0, 1, 1, 0}, kV[4] = {0, 0, 1, 1};
    for (std::size_t k = 0; k < std::min(events.size(), quads.size() * 6); ++k) {
        const FogQuad& q = quads[k / 6];
        const int corner = kCorner[k % 6];
        const Vector3& v = q.corners[corner];
        const Event& e = events[k];
        const std::uint32_t colour = (static_cast<std::uint32_t>(q.alpha) << 24) | (q.red << 16) | (q.green << 8) | q.blue;
        Check(Same(v.x, e.f[0]) && Same(v.y, e.f[1]) && Same(v.z, e.f[2]), "fog: corner " + std::to_string(k));
        Check(colour == static_cast<std::uint32_t>(e.i[0]), "fog: colour " + std::to_string(k));
        Check(Same(kU[corner], e.f[3]) && Same(kV[corner], e.f[4]), "fog: uv " + std::to_string(k));
    }
}

void Heat(Reader& r) {
    const std::int64_t n = r.I();
    const std::uint32_t seed = static_cast<std::uint32_t>(r.I());
    const bool fresh = heatCase.Begin(n, seed);
    const auto type = static_cast<std::int32_t>(r.I());
    const auto width = static_cast<std::int32_t>(r.I());
    const auto height = static_cast<std::int32_t>(r.I());
    const float nearPlane = r.F();
    (void)nearPlane;
    const float intensity = r.F();
    const float timeStep = r.F();
    HeatHaze& haze = *heatCase.object;
    if (fresh) {
        haze.type = type;
    }
    HeatHazeFrame frame;
    haze.Render(intensity, width, height, timeStep, heatCase.random, frame);
    r.Expect("=");
    for (auto* arr : {&haze.hpX, &haze.hpY, &haze.hpS}) {
        for (int i = 0; i < HeatHaze::kParticles; ++i) {
            const auto v = r.I();
            Check((*arr)[i] == v, "heat: particle " + std::to_string(i) + " " + std::to_string((*arr)[i]) + " exe " +
                                      std::to_string(v));
        }
    }
    r.Expect("|");
    const auto events = ReadEvents(r);
    Check(events.size() == frame.quads.size() * 4, "heat: vertex count");
    for (std::size_t k = 0; k + 3 < events.size() && k / 4 < frame.quads.size(); k += 4) {
        const HeatHazeQuad& q = frame.quads[k / 4];
        const float xs[4] = {q.x0, q.x1, q.x0, q.x1}, ys[4] = {q.y0, q.y0, q.y1, q.y1};
        const float us[4] = {q.u0, q.u1, q.u0, q.u1}, vs[4] = {q.v0, q.v0, q.v1, q.v1};
        for (int j = 0; j < 4; ++j) {
            const Event& e = events[k + j];
            Check(Same(xs[j], e.f[0]) && Same(ys[j], e.f[1]), "heat: position " + std::to_string(k + j));
            Check(Same(us[j], e.f[2]) && Same(vs[j], e.f[3]), "heat: uv " + std::to_string(k + j) + " " + Bits(us[j]) +
                                                                   "," + Bits(vs[j]) + " exe " + Bits(e.f[2]) + "," + Bits(e.f[3]));
            Check(static_cast<std::uint32_t>(e.i[0]) == ((static_cast<std::uint32_t>(frame.alpha) << 24) | 0xFFFFFFu),
                  "heat: colour");
        }
    }
}

void Reflections(Reader& r) {
    const std::int64_t caseNumber = r.I();
    const auto count = r.I();
    std::array<coronas::Corona, 64> list{};
    std::vector<int> slots;
    for (std::int64_t k = 0; k < count; ++k) {
        const auto slot = static_cast<std::size_t>(r.I());
        coronas::Corona& c = list[slot];
        c.position = r.V();
        c.id = static_cast<std::uint32_t>(r.I());
        c.size = r.F();
        c.farClip = r.F();
        c.heightAboveGround = r.F();
        c.red = static_cast<std::uint8_t>(r.I());
        c.green = static_cast<std::uint8_t>(r.I());
        c.blue = static_cast<std::uint8_t>(r.I());
        c.intensity = static_cast<std::uint8_t>(r.I());
        c.fadedIntensity = static_cast<std::uint8_t>(r.I());
        c.reflectionType = static_cast<std::uint8_t>(r.I());
        c.hasValidHeightAboveGround = r.I() != 0;
        slots.push_back(static_cast<int>(slot));
    }
    // Every line of a case starts from the case's corona array: the oracle keeps it between
    // calls, so the comparison carries the port's array over too.
    static std::array<coronas::Corona, 64> carried{};
    static std::int64_t lastCase = -1;
    if (caseNumber != lastCase) {
        carried = list;
        lastCase = caseNumber;
    }
    ReflectionInputs in;
    in.cameraPosition = r.V();
    in.wetRoads = r.F();
    in.frameCounter = static_cast<std::uint32_t>(r.I());
    in.nearClipPlane = r.F();
    std::vector<std::optional<float>> lines;
    for (int k = 0; k < 64; ++k) lines.push_back(r.MaybeF());
    std::vector<coronas::ScreenPoint> screens;
    for (int k = 0; k < 64; ++k) {
        coronas::ScreenPoint p;
        p.ok = r.I() != 0;
        p.x = r.F();
        p.y = r.F();
        p.z = r.F();
        p.w = r.F();
        p.h = r.F();
        screens.push_back(p);
    }
    std::size_t nextLine = 0, nextScreen = 0;
    std::vector<Vector3> lineOrigins, screenPoints;
    in.verticalLine = [&](const Vector3& origin, float, float& hitZ) {
        lineOrigins.push_back(origin);
        const auto a = nextLine < lines.size() ? lines[nextLine] : std::nullopt;
        ++nextLine;
        if (a) {
            hitZ = *a;
            return true;
        }
        return false;
    };
    in.calcScreen = [&](const Vector3& p) {
        screenPoints.push_back(p);
        return nextScreen < screens.size() ? screens[nextScreen++] : coronas::ScreenPoint{};
    };
    in.worldPosition = [](const coronas::Corona& c) { return c.position; };
    std::vector<ReflectionSprite> sprites;
    RenderReflections(carried, in, sprites);
    r.Expect("=");
    for (std::size_t k = 0; k < slots.size(); ++k) {
        const auto slot = static_cast<std::size_t>(r.I());
        const float height = r.F();
        const bool valid = r.I() != 0;
        Check(Same(carried[slot].heightAboveGround, height) && carried[slot].hasValidHeightAboveGround == valid,
              "refl: corona " + std::to_string(slot));
    }
    r.Expect("|");
    const auto events = ReadEvents(r);
    std::size_t li = 0, si = 0, sp = 0;
    for (const Event& e : events) {
        if (e.kind == "line") {
            Check(li < lineOrigins.size() && Same(lineOrigins[li].z, e.f[2]) && Same(lineOrigins[li].x, e.f[0]),
                  "refl: line " + std::to_string(li));
            ++li;
        } else if (e.kind == "screen") {
            Check(si < screenPoints.size() && Same(screenPoints[si].z, e.f[2]) && Same(screenPoints[si].x, e.f[0]),
                  "refl: screen point " + std::to_string(si));
            ++si;
        } else if (e.kind == "sprite") {
            if (sp < sprites.size()) {
                const ReflectionSprite& s = sprites[sp];
                Check(Same(s.x, e.f[0]) && Same(s.y, e.f[1]), "refl: sprite position");
                Check(Same(s.halfWidth, e.f[2]) && Same(s.halfHeight, e.f[3]), "refl: sprite size " + Bits(s.halfWidth) + " " +
                                                                                    Bits(s.halfHeight) + " exe " + Bits(e.f[2]) +
                                                                                    " " + Bits(e.f[3]));
                Check(s.red == e.i[0] && s.green == e.i[1] && s.blue == e.i[2], "refl: sprite colour " +
                                                                                     std::to_string(s.red) + " exe " +
                                                                                     std::to_string(e.i[0]));
                Check(s.intensity == e.i[3], "refl: sprite intensity");
                Check(Same(s.recipZ, e.f[4]), "refl: sprite recipZ");
            }
            ++sp;
        }
    }
    Check(li == lineOrigins.size() && si == screenPoints.size(), "refl: query counts");
    Check(sp == sprites.size(), "refl: sprite count " + std::to_string(sprites.size()) + " exe " + std::to_string(sp));
}

// --- behaviour checks without the executable ---

void Behaviour() {
    // The rain grain steps one a frame towards Rain * 128 and is drawn at a quarter of it.
    RainGrain grain;
    RainGrainInputs in;
    in.rain = 1.0f;
    grain.Update(in.rain);
    std::int32_t alpha = -1;
    for (int i = 0; i < 200; ++i) {
        alpha = grain.Render(in);
    }
    Check(grain.counter == 128 && alpha == 32, "behaviour: rain grain reaches 32");
    in.rain = 0.0f;
    grain.Update(in.rain);
    Check(grain.Render(in) == 31, "behaviour: rain grain falls with the counter");
    for (int i = 0; i < 200; ++i) {
        grain.Render(in);
    }
    Check(grain.Render(in) == -1 && grain.counter == 0, "behaviour: rain grain stops at zero");

    // No rain under a roof or in an interior: no streaks.
    RainStreaks streaks;
    RainStreakInputs s;
    s.rain = 1.0f;
    s.currArea = 1;
    CrtRandom random;
    std::vector<LineVertex> lines;
    for (int i = 0; i < 10; ++i) streaks.Render(s, random, lines);
    Check(lines.empty() && streaks.currentStrength == 10, "behaviour: streak strength counts in interiors, nothing drawn");
    s.currArea = 0;
    streaks.Render(s, random, lines);
    Check(lines.size() == 64, "behaviour: 32 streaks drawn when it rains");

    // The heat haze dispatch of CPostEffects::Render.
    HeatHazeRenderInputs h;
    Check(!SelectHeatHaze(h).call, "behaviour: no heat haze by default");
    h.heatHaze = 1.0f;
    h.heatHazeFxControl = 0.25f;
    const HeatHazeCall call = SelectHeatHaze(h);
    Check(call.call && call.intensity == 0.25f && !call.alphaMaskMode, "behaviour: heat haze uses HeatHazeFXControl");
    h = {};
    h.underWaterness = 0.6f;
    Check(SelectHeatHaze(h).call && SelectHeatHaze(h).intensity == 1.0f, "behaviour: underwater heat haze at full");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::cerr << "cannot open " << argv[1] << '\n';
            return 2;
        }
        std::string line;
        std::map<std::string, int> counts;
        while (std::getline(file, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            ++records;
            Reader r(line);
            const std::string kind = r.Word();
            ++counts[kind];
            if (kind == "streaks") {
                Streaks(r);
            } else if (kind == "rain") {
                RainCase(r);
            } else if (kind == "fog") {
                Fog(r);
            } else if (kind == "heat") {
                Heat(r);
            } else if (kind == "refl") {
                Reflections(r);
            } else {
                throw std::runtime_error("unknown record " + kind);
            }
        }
        for (const auto& [kind, count] : counts) {
            std::cout << kind << ' ' << count << '\n';
        }
    }
    if (failures != 0) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "weather fx comparison: " << records << " records, all match\n";
    return 0;
}
