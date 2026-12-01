// The traffic light display against the executable: the fixture of
// tools/prepare_traffic_lights_oracle.py (CTrafficLights' phase functions, FindOrientation /
// FindTrafficLightType, DisplayActualLight with CBrightLights and CShinyTexts rendering, run in
// Unicorn), compared bit for bit. Without a fixture only the behaviour checks below run.
#include "CarAI.h"
#include "PedWander.h"
#include "TrafficLights.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace sa::trafficlights;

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

std::string Hex8(std::uint32_t v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", v);
    return buffer;
}

std::string Bits(float v) {
    return Hex8(std::bit_cast<std::uint32_t>(v));
}

std::string Hex(std::uint32_t v) {
    std::ostringstream s;
    s << std::hex << v;
    return s.str();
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
    std::uint32_t U() { return static_cast<std::uint32_t>(std::stoul(Word())); }
    int I() { return std::stoi(Word()); }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(Word(), nullptr, 16))); }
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
    std::string Rest() {
        std::string rest;
        std::getline(in, rest);
        const auto start = rest.find_first_not_of(' ');
        return start == std::string::npos ? std::string() : rest.substr(start);
    }
};

std::string Join(const std::vector<std::string>& words) {
    std::string s;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (i) {
            s += ' ';
        }
        s += words[i];
    }
    return s;
}

void Phase(Reader& r) {
    const std::uint32_t time = r.U();
    const bool riots = r.I() != 0;
    const bool cheat = r.I() != 0;
    r.Word();
    const std::string expected = r.Rest();
    // LightForCars1/2 (0x49D2D0, 0x49D310) test the riots and the cheat alike.
    const std::string got = Join({std::to_string(sa::LightForCars1(time, riots || cheat)),
        std::to_string(sa::LightForCars2(time, riots || cheat)),
        std::to_string(LightForCars1Visual(time, riots, cheat)), std::to_string(LightForCars2Visual(time, riots, cheat)),
        std::to_string(sa::LightForPeds(time))});
    Check(got == expected, "ph: " + std::to_string(time) + " got " + got + " expected " + expected);
}

void Orientation(Reader& r) {
    const sa::Matrix m = r.M();
    r.Word();
    const std::string expected = r.Rest();
    const float orientation = FindOrientationForTrafficLightType(m);
    const std::string got = Join({Bits(orientation), std::to_string(FindTrafficLightTypeFromOrientation(orientation))});
    Check(got == expected, "or: got " + got + " expected " + expected);
}

class Recorder : public sa::coronas::CoronaSink {
public:
    std::vector<std::string> calls;
    void RegisterCorona(const sa::coronas::CoronaRequest& c) override {
        calls.push_back(Join({Hex(c.id), std::to_string(c.attachTo < 0 ? 0 : c.attachTo), std::to_string(c.red),
            std::to_string(c.green), std::to_string(c.blue), std::to_string(c.intensity), Bits(c.position.x),
            Bits(c.position.y), Bits(c.position.z), Bits(c.size), Bits(c.range), std::to_string(c.texture),
            std::to_string(c.flareType), std::to_string(c.reflectionType), std::to_string(c.checkLos ? 1 : 0),
            std::to_string(c.usesTrails ? 1 : 0), Bits(c.normalAngle), std::to_string(c.neonFade ? 1 : 0),
            Bits(c.pullTowardsCamera), std::to_string(c.fullBrightAtStart ? 1 : 0), Bits(c.fadeSpeed),
            std::to_string(c.onlyFromBelow ? 1 : 0), std::to_string(c.whiteCore ? 1 : 0)}));
    }
    void UpdateCoronaCoors(std::uint32_t, const sa::Vector3&, float, float) override {
        calls.push_back("unexpected UpdateCoronaCoors");
    }
};

void AppendIm3d(std::vector<std::string>& out, const Im3dList& list, bool uv) {
    out.push_back("|");
    out.push_back(std::to_string(list.vertices.size()));
    for (const Im3dVertex& v : list.vertices) {
        const std::uint32_t colour = static_cast<std::uint32_t>(v.alpha) << 24 | static_cast<std::uint32_t>(v.red) << 16 |
                                     static_cast<std::uint32_t>(v.green) << 8 | v.blue;
        out.push_back(Join({Bits(v.position.x), Bits(v.position.y), Bits(v.position.z), Hex8(colour),
            uv ? Bits(v.u) : std::string("UV"), uv ? Bits(v.v) : std::string("UV")}));
    }
    std::vector<std::string> indices;
    for (const std::uint16_t i : list.indices) {
        indices.push_back(std::to_string(i));
    }
    out.push_back(std::to_string(list.indices.size()));
    out.push_back(Join(indices));
}

// CBrightLights::Render leaves the temporary buffer's texture coordinates as they were: the
// fixture's u and v of its vertices are not compared.
std::string MaskBrightUv(const std::string& expected) {
    std::vector<std::string> words;
    std::istringstream in(expected);
    for (std::string w; in >> w;) {
        words.push_back(w);
    }
    // The bright section follows the third '|' and holds count, then 6 words a vertex.
    int bars = 0;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] == "|" && ++bars == 3) {
            const int count = std::stoi(words[i + 1]);
            for (int v = 0; v < count; ++v) {
                words[i + 2 + v * 6 + 4] = "UV";
                words[i + 2 + v * 6 + 5] = "UV";
            }
            break;
        }
    }
    return Join(words);
}

void Display(Reader& r) {
    const int modelIndex = r.I();
    LightEntity entity;
    entity.matrix = r.M();
    entity.renderDamaged = r.I() != 0;
    entity.model = modelIndex < 9 ? static_cast<Model>(modelIndex + 1) : Model::None;
    DisplayInputs in;
    in.cameraPosition = r.V();
    in.cameraForward = r.V();
    in.lodDistMultiplier = r.F();
    in.timeInMs = r.U();
    in.laRiotsActiveHere = r.I() != 0;
    in.greenLights = r.I() != 0;
    in.spriteSize = r.F();
    in.spriteBrightness = r.F();
    in.lightsOnGroundBrightness = r.F();
    in.trafficLightsBrightness = r.F();
    std::vector<Effect> effects(static_cast<std::size_t>(r.I()));
    for (Effect& e : effects) {
        e.position = r.V();
        e.type = static_cast<std::uint8_t>(r.I());
        e.red = static_cast<std::uint8_t>(r.I());
        e.green = static_cast<std::uint8_t>(r.I());
    }
    std::vector<std::int32_t> rands(static_cast<std::size_t>(r.I()));
    for (std::int32_t& v : rands) {
        v = r.I();
    }
    r.Word();
    const std::string expected = MaskBrightUv(r.Rest());

    Recorder sink;
    BrightLights bright;
    ShinyTexts shiny;
    std::vector<sa::coronas::PointLightRequest> lights;
    std::vector<sa::StaticShadowStore> shadows;
    DisplayActualLight(sink, entity, effects, in, 0, 0, bright, shiny, &lights, &shadows);
    std::size_t used = 0;
    Im3dList brightList, shinyList;
    bright.Render([&] { return used < rands.size() ? rands[used++] : -1; }, brightList);
    shiny.Render(shinyList);
    Check(used == rands.size(), "rand: used " + std::to_string(used) + " of " + std::to_string(rands.size()));

    std::vector<std::string> got{std::to_string(sink.calls.size())};
    got.insert(got.end(), sink.calls.begin(), sink.calls.end());
    got.push_back("|");
    got.push_back(std::to_string(lights.size()));
    for (const auto& l : lights) {
        got.push_back(Join({std::to_string(l.type), Bits(l.position.x), Bits(l.position.y), Bits(l.position.z), Hex8(0),
            Hex8(0), Hex8(0), Bits(l.range), Bits(l.red), Bits(l.green), Bits(l.blue), std::to_string(l.fogType), "1",
            "0"}));
    }
    got.push_back("|");
    got.push_back(std::to_string(shadows.size()));
    for (const auto& s : shadows) {
        got.push_back(Join({Hex(static_cast<std::uint32_t>(s.id)), std::to_string(s.type),
            s.texture == kShadowExplosionTexture ? std::string("ee01") : std::string("?"), Bits(s.position.x),
            Bits(s.position.y), Bits(s.position.z), Bits(s.frontX), Bits(s.frontY), Bits(s.sideX), Bits(s.sideY),
            std::to_string(static_cast<std::uint16_t>(s.intensity)), std::to_string(s.red), std::to_string(s.green),
            std::to_string(s.blue), Bits(s.zDistance), Bits(s.scale), Bits(s.drawDistance),
            std::to_string(s.temporary ? 1 : 0), Bits(s.upDistance)}));
    }
    AppendIm3d(got, brightList, false);
    AppendIm3d(got, shinyList, true);
    const std::string actual = Join(got);
    // Normalise the expected side's spacing the same way (empty index lists).
    std::vector<std::string> words;
    std::istringstream e(expected);
    for (std::string w; e >> w;) {
        words.push_back(w);
    }
    std::vector<std::string> mine;
    std::istringstream a(actual);
    for (std::string w; a >> w;) {
        mine.push_back(w);
    }
    if (mine != words) {
        std::size_t i = 0;
        while (i < mine.size() && i < words.size() && mine[i] == words[i]) {
            ++i;
        }
        std::string context;
        for (std::size_t k = i >= 3 ? i - 3 : 0; k < i + 4 && k < words.size(); ++k) {
            context += words[k] + ' ';
        }
        Check(false, "dal: model " + std::to_string(modelIndex) + " differs at word " + std::to_string(i) + " got '" +
                         (i < mine.size() ? mine[i] : std::string("<end>")) + "' expected '" +
                         (i < words.size() ? words[i] : std::string("<end>")) + "' near: " + context);
    }
}

void Behaviour() {
    // The car phases: 0..5000 green, then amber, then red (the half-time masked to 14 bits).
    Check(LightForCars1Visual(9998, false, false) == kGreen, "visual1 green");
    Check(LightForCars1Visual(10000, false, false) == kYellow, "visual1 amber");
    Check(LightForCars1Visual(12000, false, false) == kRed, "visual1 red");
    Check(LightForCars2Visual(12000, false, false) == kGreen, "visual2 green");
    // The riots: amber and off every 1024 ms, the cheat makes them green.
    Check(LightForCars1Visual(0, true, false) == kYellow && LightForCars1Visual(1024, true, false) == kOff, "riots");
    Check(LightForCars2Visual(30000, false, true) == kGreen, "cheat");
    Check(FindTrafficLightTypeFromOrientation(90.0f) == 1 && FindTrafficLightTypeFromOrientation(60.0f) == 2 &&
              FindTrafficLightTypeFromOrientation(300.0f) == 1 && FindTrafficLightTypeFromOrientation(0.0f) == 2,
        "type from orientation");
    Check(ModelFromName("TRAFFICLIGHT1") == Model::TrafficLights && ModelFromName("MTraffic3") == Model::None, "names");

    // A trafficlight1 facing +y (heading 90: LightForCars1) at t = 20000: red for cars, the red
    // pedestrian sign. The camera looks along -y, so the lamps with model y > 0 are lit.
    LightEntity entity;
    entity.model = Model::TrafficLights;
    entity.matrix.position = {10.0f, 0.0f, 0.0f};
    DisplayInputs in;
    in.timeInMs = 20000; // LightForCars1 (heading 90) red, the pedestrians red
    in.cameraForward = {0.0f, -1.0f, 0.0f};
    in.spriteBrightness = 10.0f;
    in.spriteSize = 5.0f;
    in.trafficLightsBrightness = 1.0f;
    in.lightsOnGroundBrightness = 10.0f;
    const Effect effects[] = {{{0.0f, 1.0f, 2.0f}, 0, 255, 0}, {{0.0f, -1.0f, 2.0f}, 0, 255, 0},
        {{0.0f, 1.0f, 1.5f}, 0, 0, 255}};
    Recorder sink;
    BrightLights bright;
    ShinyTexts shiny;
    std::vector<sa::coronas::PointLightRequest> lights;
    std::vector<sa::StaticShadowStore> shadows;
    DisplayActualLight(sink, entity, effects, in, 100, 7, bright, shiny, &lights, &shadows);
    Check(sink.calls.size() == 1 && sink.calls[0].rfind("64 ", 0) == 0, "one red corona, effect 0");
    Check(bright.lights.size() == 1 && bright.lights[0].color == kBrightRedBig, "big red lamp");
    Check(lights.size() == 1 && shadows.size() == 1 && shadows[0].id == 7, "point light and pool");
    Check(shiny.texts.size() == 1 && shiny.texts[0].red == 255 && shiny.texts[0].green == 0, "red pedestrian sign");
    // Knocked over: nothing.
    entity.matrix.up = {0.0f, 0.3f, 0.95f};
    Recorder none;
    DisplayActualLight(none, entity, effects, in, 100, 7, bright, shiny, &lights, &shadows);
    Check(none.calls.empty(), "knocked over");
}

}

int main(int argc, char** argv) {
    try {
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
                if (line.empty()) {
                    continue;
                }
                ++records;
                Reader r(line);
                const std::string kind = r.Word();
                ++counts[kind];
                if (kind == "ph") {
                    Phase(r);
                } else if (kind == "or") {
                    Orientation(r);
                } else if (kind == "dal") {
                    Display(r);
                } else {
                    Check(false, "unknown record " + kind);
                }
            }
            for (const auto& [kind, n] : counts) {
                std::cout << kind << ": " << n << '\n';
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 2;
    }
    std::cout << (failures ? "FAILED " : "ok ") << failures << " failure(s), " << records << " record(s)\n";
    return failures ? 1 : 0;
}
