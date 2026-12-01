// The sky against the executable: the fixture of tools/prepare_sky_oracle.py (CClouds::Update,
// Render, RenderBottomFromHeight, the volumetric clouds and CBirds run in Unicorn), compared bit
// for bit: each fixture line holds the inputs and, after '=', the executable's outputs in the
// words this test prints for the port. Without a fixture only the behaviour checks below run.
#include "ExeTablesForTests.h"
#include "Sky.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace sa;
using namespace sa::sky;

int failures{};
int records{};
std::map<std::string, int> printed;

void Check(bool condition, const std::string& kind, const std::string& what) {
    if (!condition) {
        if (printed[kind]++ < 3) {
            std::cerr << "FAILED " << kind << " (record " << records << "): " << what << '\n';
        }
        ++failures;
    }
}

std::string Bits(float v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", std::bit_cast<std::uint32_t>(v));
    return buffer;
}

std::string Hex(std::uint32_t v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", v);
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
};

struct CameraWords {
    SkyCamera camera;
    float orientation{}, timeStep{}, wind{};
};

CameraWords ReadCamera(Reader& r) {
    CameraWords c;
    c.camera.position = r.V();
    c.camera.right = r.V();
    c.camera.forward = r.V();
    c.camera.up = r.V();
    c.orientation = r.F();
    c.timeStep = r.F();
    c.wind = r.F();
    return c;
}

std::deque<ScreenPoint> ReadScreens(Reader& r) {
    std::deque<ScreenPoint> out;
    const auto n = r.I();
    for (std::int64_t i = 0; i < n; ++i) {
        ScreenPoint s;
        s.ok = r.I() != 0;
        s.x = r.F();
        s.y = r.F();
        s.z = r.F();
        s.w = r.F();
        s.h = r.F();
        out.push_back(s);
    }
    return out;
}

// The event words of the oracle: CalcScreenCoors calls, sprites and RwIm3D draws in order.
struct Events {
    std::vector<std::string> words;
    std::size_t count{};
    std::vector<SkySprite> sprites;
    std::vector<SkyMesh> meshes;
    std::size_t spritesDone{}, meshesDone{};
    std::deque<ScreenPoint> screens;
    std::size_t meshChunk{0};   // the executable's flush size (VolumetricCloudsRender: 0x7F2)

    void Flush() {
        for (; spritesDone < sprites.size(); ++spritesDone) {
            const SkySprite& s = sprites[spritesDone];
            const int call = s.call == SkySprite::Call::OneXlu ? 1 : s.call == SkySprite::Call::Buffered ? 2 : 3;
            words.insert(words.end(), {"S", std::to_string(call), Bits(s.x), Bits(s.y), Bits(s.z), Bits(s.halfWidth),
                                       Bits(s.halfHeight), std::to_string(s.red), std::to_string(s.green), std::to_string(s.blue),
                                       std::to_string(s.intensity), Bits(s.recipZ), Bits(s.rotation), std::to_string(s.alpha)});
            ++count;
        }
        for (; meshesDone < meshes.size(); ++meshesDone) {
            const SkyMesh& m = meshes[meshesDone];
            const std::size_t chunk = meshChunk ? meshChunk : m.vertices.size();
            for (std::size_t first = 0; first < m.vertices.size(); first += chunk) {
                const std::size_t n = std::min(chunk, m.vertices.size() - first);
                const bool line = m.primitive == SkyMesh::Primitive::LineList;
                words.insert(words.end(), {"M", line ? "2" : "3", std::to_string(n)});
                for (std::size_t k = first; k < first + n; ++k) {
                    const SkyVertex& v = m.vertices[k];
                    words.insert(words.end(), {Bits(v.position.x), Bits(v.position.y), Bits(v.position.z),
                                               Hex(static_cast<std::uint32_t>(v.alpha) << 24 | static_cast<std::uint32_t>(v.red) << 16 |
                                                   static_cast<std::uint32_t>(v.green) << 8 | v.blue),
                                               line ? "-" : Bits(v.u), line ? "-" : Bits(v.v)});
                }
                if (meshChunk) {
                    words.push_back(std::to_string(n));
                    for (std::size_t k = 0; k < n; ++k) {
                        words.push_back(std::to_string(k));
                    }
                } else {
                    words.push_back(std::to_string(m.indices.size()));
                    for (const std::uint16_t i : m.indices) {
                        words.push_back(std::to_string(i));
                    }
                }
                ++count;
            }
        }
    }
    coronas::CalcScreenCoorsFn Calc() {
        return [this](const Vector3& p) {
            Flush();
            words.insert(words.end(), {"C", Bits(p.x), Bits(p.y), Bits(p.z)});
            ++count;
            if (screens.empty()) {
                return ScreenPoint{};
            }
            const ScreenPoint s = screens.front();
            screens.pop_front();
            return s;
        };
    }
    std::string Text() {
        Flush();
        std::string out = std::to_string(count);
        for (const std::string& w : words) {
            out += ' ';
            out += w;
        }
        return out;
    }
};

void Compare(const std::string& kind, const std::string& port, const std::string& expected) {
    if (port == expected) {
        return;
    }
    std::size_t at = 0;
    while (at < port.size() && at < expected.size() && port[at] == expected[at]) {
        ++at;
    }
    const std::size_t from = at > 120 ? at - 120 : 0;
    Check(false, kind, "\n  port: ..." + port.substr(from, 260) + "\n  exe:  ..." + expected.substr(from, 260));
}

// The words, one space apart.
std::string Trim(const std::string& s) {
    std::istringstream in(s);
    std::string out, w;
    while (in >> w) {
        out += out.empty() ? w : ' ' + w;
    }
    return out;
}

struct CaseKey {
    std::string kind;
    std::int64_t number{-1};
};

void Replay(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("cannot open " + path);
    }
    CaseKey current;
    Clouds clouds;
    CloudBottoms bottoms;
    VolumetricClouds volumetric;
    Birds birds;
    CrtRandom random;
    std::map<std::string, int> counts;
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find(" = ");
        if (eq == std::string::npos) {
            throw std::runtime_error("fixture line without '='");
        }
        Reader r(line.substr(0, eq));
        const std::string expected = Trim(line.substr(eq + 3));
        const std::string kind = r.Word();
        const std::int64_t number = r.I();
        const auto seed = static_cast<std::uint32_t>(r.I());
        const bool fresh = kind != current.kind || number != current.number;
        if (fresh) {
            current = {kind, number};
            random.Seed(seed);
            clouds = Clouds{};
            bottoms = CloudBottoms{};
            volumetric = VolumetricClouds{};
            birds = Birds{};
            birds.Init();
        }
        ++records;
        ++counts[kind];
        const CameraWords cam = ReadCamera(r);
        Events ev;
        std::string port;
        if (kind == "clouds") {
            CloudsInputs in;
            in.camera = cam.camera;
            in.canSeeOutside = r.I() != 0;
            in.hours = static_cast<std::uint8_t>(r.I());
            in.minutes = static_cast<std::uint8_t>(r.I());
            in.seconds = static_cast<std::uint16_t>(r.I());
            in.days = static_cast<std::uint8_t>(r.I());
            in.timeInMilliseconds = static_cast<std::uint32_t>(r.I());
            in.cloudCoverage = r.F();
            in.foggyness = r.F();
            in.extraSunnyness = r.F();
            in.rainbow = r.F();
            in.oldWeatherType = static_cast<std::int16_t>(r.I());
            in.newWeatherType = static_cast<std::int16_t>(r.I());
            in.lowCloudsRed = static_cast<std::uint16_t>(r.I());
            in.lowCloudsGreen = static_cast<std::uint16_t>(r.I());
            in.lowCloudsBlue = static_cast<std::uint16_t>(r.I());
            in.moonSize = static_cast<std::int32_t>(r.I());
            in.farClipZ = r.F();
            ev.screens = ReadScreens(r);
            clouds.Update(cam.orientation, cam.wind, cam.timeStep);
            clouds.Render(in, ev.Calc(), random, ev.sprites, ev.meshes);
            port = Bits(clouds.cloudRotation) + ' ' + std::to_string(clouds.individualRotation) + ' ' + Bits(clouds.cameraRoll) +
                   ' ' + ev.Text();
        } else if (kind == "bottom") {
            BottomInputs in;
            in.cameraPosition = cam.camera.position;
            in.timeStep = cam.timeStep;
            in.wind = cam.wind;
            in.fluffyBottomRed = static_cast<std::uint16_t>(r.I());
            in.fluffyBottomGreen = static_cast<std::uint16_t>(r.I());
            in.fluffyBottomBlue = static_cast<std::uint16_t>(r.I());
            in.cloudAlpha = r.F();
            ev.screens = ReadScreens(r);
            bottoms.Render(in, ev.Calc(), ev.sprites, ev.meshes);
            port = Bits(bottoms.windShift) + ' ' + ev.Text();
        } else if (kind == "vol") {
            VolumetricInputs in;
            in.cameraPosition = cam.camera.position;
            in.cameraForward = cam.camera.forward;
            in.timeStep = cam.timeStep;
            in.farClipPlane = r.F();
            in.canSeeOutsideArea = r.I() == 0;
            in.playerInArea0 = r.I() == 0;
            in.fxQuality = static_cast<std::int32_t>(r.I());
            in.windDir = r.V();
            in.skyTopRed = static_cast<std::uint16_t>(r.I());
            in.skyTopGreen = static_cast<std::uint16_t>(r.I());
            in.skyTopBlue = static_cast<std::uint16_t>(r.I());
            in.skyBottomRed = static_cast<std::uint16_t>(r.I());
            in.skyBottomGreen = static_cast<std::uint16_t>(r.I());
            in.skyBottomBlue = static_cast<std::uint16_t>(r.I());
            in.playerInVehicle = r.I() != 0;
            in.vehicleForward = r.V();
            in.vehiclePosition = r.V();
            in.playerCoors = r.V();
            ev.meshChunk = 0x7F2;
            volumetric.Render(in, random, ev.meshes);
            std::string slots;
            int used = 0;
            for (int i = 0; i < VolumetricClouds::kMax; ++i) {
                const auto k = static_cast<std::size_t>(i);
                if (!volumetric.used[k]) {
                    continue;
                }
                ++used;
                const Vector3& p = volumetric.position[k];
                const Vector3& s = volumetric.size[k];
                slots += ' ' + std::to_string(i) + ' ' + std::to_string(volumetric.justCreated[k] ? 1 : 0) + ' ' + Bits(p.x) + ' ' +
                         Bits(p.y) + ' ' + Bits(p.z) + ' ' + Bits(s.x) + ' ' + Bits(s.y) + ' ' + Bits(s.z) + ' ' +
                         std::to_string(volumetric.alpha[k]);
            }
            port = std::to_string(volumetric.usedNum) + ' ' + Bits(volumetric.maxDistance) + ' ' + Bits(volumetric.fader) + ' ' +
                   std::to_string(used) + slots + ' ' + ev.Text();
        } else if (kind == "birds") {
            BirdsInputs in;
            in.cameraPosition = cam.camera.position;
            in.cameraForward = cam.camera.forward;
            in.timeStep = cam.timeStep;
            in.currArea = static_cast<std::int32_t>(r.I());
            in.hours = static_cast<std::uint8_t>(r.I());
            in.frameCounter = static_cast<std::uint32_t>(r.I());
            in.timeInMilliseconds = static_cast<std::uint32_t>(r.I());
            in.distanceToWater = r.F();
            in.weatherRegion = static_cast<WeatherRegion>(r.I());
            std::deque<std::optional<float>> water;
            for (int i = 0; i < 2; ++i) {
                water.push_back(r.MaybeF());
            }
            std::deque<bool> los;
            for (int i = 0; i < 8; ++i) {
                los.push_back(r.I() != 0);
            }
            ev.screens = ReadScreens(r);
            const bool shot = r.I() != 0;
            const Vector3 a = r.V();
            const Vector3 b = r.V();
            in.waterLevel = [&water](float, float, float, float& level) {
                const std::optional<float> w = water.empty() ? std::nullopt : water.front();
                if (!water.empty()) {
                    water.pop_front();
                }
                if (!w) {
                    return false;
                }
                level = *w;
                return true;
            };
            in.lineOfSightClear = [&los](const Vector3&, const Vector3&) {
                const bool clear = los.empty() ? true : los.front();
                if (!los.empty()) {
                    los.pop_front();
                }
                return clear;
            };
            birds.Update(in, random);
            birds.Render(in, ev.Calc(), ev.meshes);
            if (shot) {
                birds.HandleGunShot(a, b);
            }
            port = std::to_string(birds.numberOfBirds) + ' ' + std::to_string(birds.hasBirdBeenShot ? 1 : 0) + ' ' +
                   Bits(birds.birdShotAt.x) + ' ' + Bits(birds.birdShotAt.y) + ' ' + Bits(birds.birdShotAt.z);
            for (const Bird& bd : birds.birds) {
                for (const float f : {bd.position.x, bd.position.y, bd.position.z, bd.currentVelocity.x, bd.currentVelocity.y,
                                      bd.currentVelocity.z, bd.targetVelocity.x, bd.targetVelocity.y, bd.targetVelocity.z, bd.angle}) {
                    port += ' ' + Bits(f);
                }
                port += ' ' + std::to_string(bd.updateAfterMs) + ' ' + std::to_string(bd.wingStillness) + ' ' + Bits(bd.size) + ' ' +
                        Bits(bd.maxBirdDistance);
                for (const int v : {static_cast<int>(bd.mode), static_cast<int>(bd.bodyRed), static_cast<int>(bd.bodyGreen),
                                    static_cast<int>(bd.bodyBlue), static_cast<int>(bd.wingsRed), static_cast<int>(bd.wingsGreen),
                                    static_cast<int>(bd.wingsBlue), bd.created ? 1 : 0, bd.mustDoCurves ? 1 : 0}) {
                    port += ' ' + std::to_string(v);
                }
            }
            port += ' ' + ev.Text();
        } else {
            throw std::runtime_error("unknown fixture kind " + kind);
        }
        Compare(kind, Trim(port), expected);
    }
    for (const auto& [kind, n] : counts) {
        std::cout << kind << ' ' << n << '\n';
    }
}

// --- behaviour checks without the executable ---

coronas::CalcScreenCoorsFn Always(float w = 10.0f, float h = 10.0f) {
    return [w, h](const Vector3&) { return ScreenPoint{true, 320.0f, 240.0f, 100.0f, w, h}; };
}

void Behaviour() {
    CrtRandom random(1);
    {
        // The moon: visible 00:00 .. 07:19, three sprites; none at noon.
        Clouds c;
        CloudsInputs in;
        in.hours = 3;
        in.minutes = 40;
        std::vector<SkySprite> sprites;
        std::vector<SkyMesh> meshes;
        c.Render(in, Always(), random, sprites, meshes);
        int moon = 0;
        for (const SkySprite& s : sprites) {
            moon += s.texture == SkyTexture::CoronaMoon ? 1 : 0;
        }
        Check(moon == 1, "behaviour", "moon at 03:40");
        sprites.clear();
        in.hours = 12;
        in.minutes = 0;
        c.Render(in, Always(), random, sprites, meshes);
        moon = 0;
        int stars = 0;
        for (const SkySprite& s : sprites) {
            moon += s.texture == SkyTexture::CoronaMoon ? 1 : 0;
            stars += s.texture == SkyTexture::CoronaStar ? 1 : 0;
        }
        Check(moon == 0 && stars == 0, "behaviour", "no moon or stars at noon");
        // Indoors: nothing.
        sprites.clear();
        in.canSeeOutside = false;
        c.Render(in, Always(), random, sprites, meshes);
        Check(sprites.empty(), "behaviour", "no sky indoors");
    }
    {
        // The distance to water: the nearest quad with waves; a flat quad nearer is skipped.
        WaterLevel water;
        const auto corner = [](std::int32_t x, std::int32_t y, float big) {
            WaterVertexInput v;
            v.x = x;
            v.y = y;
            v.parameters.z = 1.5f;
            v.parameters.bigWaves = big;
            return v;
        };
        water.AddWaterLevelQuad({corner(0, 0, 1.f), corner(100, 0, 1.f), corner(0, 100, 1.f), corner(100, 100, 1.f)}, 0);
        water.AddWaterLevelQuad({corner(200, 0, 0.f), corner(300, 0, 0.f), corner(200, 100, 0.f), corner(300, 100, 0.f)}, 0);
        const NearestWater near = FindNearestWater(water, 190.f, 50.f);
        Check(near.distance == 90.f && near.level == 1.5f, "behaviour", "nearest water with waves");
        Check(FindNearestWater(water, 50.f, 50.f).distance == 0.f, "behaviour", "over the water");
        Check(FindNearestWater(water, 3001.f, 50.f).distance == 0.f, "behaviour", "outside the map");
    }
    {
        // Birds: a flock of seagulls by the water at 12:00 on frame 6, then they fly on.
        Birds b;
        b.Init();
        BirdsInputs in;
        in.cameraPosition = {0.f, 0.f, 10.f};
        in.frameCounter = 6;
        in.distanceToWater = 0.f;
        in.lineOfSightClear = [](const Vector3&, const Vector3&) { return true; };
        b.Update(in, random);
        Check(b.numberOfBirds > 0, "behaviour", "seagulls created");
        const Vector3 before = b.birds[0].position;
        in.frameCounter = 7;
        in.timeInMilliseconds = 1000;
        b.Update(in, random);
        Check(b.birds[0].position.x != before.x || b.birds[0].position.y != before.y, "behaviour", "birds move");
        std::vector<SkyMesh> meshes;
        b.Render(in, Always(), meshes);
        Check(meshes.size() == 1 && meshes[0].vertices.size() == 16u * b.numberOfBirds, "behaviour", "16 vertices a bird");
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    try {
        Behaviour();
        if (argc > 1) {
            Replay(argv[1]);
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 2;
    }
    std::cout << records << " records, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
