// CPointLights against the executable: the fixture of tools/prepare_point_lights_oracle.py
// (AddLight 0x7000E0, GenerateLightsAffectingObject 0x6FFBB0 with Light::AddAnExtraDirectionalLight
// 0x735840 run in Unicorn), compared bit for bit. Without a fixture only the behaviour checks run
// (the Direct3D light index bookkeeping, which the oracle does not run).
#include "PointLights.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace sa::pointlights;

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 20) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

std::uint32_t Bits(float value) { return std::bit_cast<std::uint32_t>(value); }

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& line) : in(line) {}
    std::string Word() {
        std::string w;
        in >> w;
        return w;
    }
    std::uint32_t H() { return static_cast<std::uint32_t>(std::stoul(Word(), nullptr, 16)); }
    std::int64_t I() { return std::stoll(Word()); }
    float F() { return std::bit_cast<float>(H()); }
    sa::Vector3 V() {
        sa::Vector3 v;
        v.x = F();
        v.y = F();
        v.z = F();
        return v;
    }
    void Expect(const char* token) {
        if (Word() != token) {
            throw std::runtime_error(std::string("malformed fixture, expected ") + token);
        }
    }
};

struct Call {
    std::uint8_t type{};
    sa::Vector3 position{}, direction{};
    float range{}, red{}, green{}, blue{};
    std::uint8_t fog{};
    bool shadows{};
    std::int32_t entity{};
};

Call ReadCall(Reader& r) {
    Call c;
    c.type = static_cast<std::uint8_t>(r.I());
    c.position = r.V();
    c.direction = r.V();
    c.range = r.F();
    c.red = r.F();
    c.green = r.F();
    c.blue = r.F();
    c.fog = static_cast<std::uint8_t>(r.I());
    c.shadows = r.I() != 0;
    c.entity = static_cast<std::int32_t>(r.I());
    return c;
}

void SameBits(float port, std::uint32_t exe, const std::string& what) {
    Check(Bits(port) == exe, what + ": port " + std::to_string(Bits(port)) + " exe " + std::to_string(exe));
}

void Add(Reader& r, int line) {
    const sa::Vector3 camera = r.V();
    PointLights list;
    list.count = static_cast<std::int32_t>(r.I());
    const auto start = list.count;
    const auto calls = r.I();
    for (std::int64_t i = 0; i < calls; ++i) {
        const Call c = ReadCall(r);
        AddLight(list, c.type, c.position, c.direction, c.range, c.red, c.green, c.blue, c.fog, c.shadows,
            c.entity, camera);
    }
    r.Expect("=");
    const auto count = static_cast<std::int32_t>(r.I());
    const std::string at = "add line " + std::to_string(line);
    Check(count == list.count, at + ": count " + std::to_string(list.count) + " vs " + std::to_string(count));
    for (std::int32_t i = start; i < count && i < list.count; ++i) {
        const PointLight& l = list.lights[static_cast<std::size_t>(i)];
        const std::string what = at + " light " + std::to_string(i);
        SameBits(l.position.x, r.H(), what + " x");
        SameBits(l.position.y, r.H(), what + " y");
        SameBits(l.position.z, r.H(), what + " z");
        SameBits(l.direction.x, r.H(), what + " dir x");
        SameBits(l.direction.y, r.H(), what + " dir y");
        SameBits(l.direction.z, r.H(), what + " dir z");
        SameBits(l.range, r.H(), what + " range");
        SameBits(l.red, r.H(), what + " red");
        SameBits(l.green, r.H(), what + " green");
        SameBits(l.blue, r.H(), what + " blue");
        Check(static_cast<std::uint32_t>(l.affected) == r.H(), what + " entity");
        Check(l.type == r.H(), what + " type");
        Check(l.fogType == r.H(), what + " fog");
        Check(static_cast<std::uint32_t>(l.generateExtraShadows) == r.H(), what + " shadows");
    }
}

void Generate(Reader& r, int line) {
    const sa::Vector3 position = r.V();
    const auto entity = static_cast<std::int32_t>(r.I());
    const std::string dynamicWord = r.Word();
    float dynamic = dynamicWord == "-" ? 0.0f : std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(dynamicWord, nullptr, 16)));
    const bool interior = r.I() != 0;
    ExtraDirectionalLights extra;
    extra.count = static_cast<std::int32_t>(r.I());
    for (std::size_t slot = 0; slot < 6; ++slot) {
        ExtraDirectionalLight& l = extra.lights[slot];
        l.on = r.I() != 0;
        l.red = r.F();
        l.green = r.F();
        l.blue = r.F();
        l.at = r.V();
        extra.intensity[slot] = r.F();
    }
    PointLights list;
    list.count = static_cast<std::int32_t>(r.I());
    for (std::int32_t i = 0; i < list.count; ++i) {
        const Call c = ReadCall(r);
        PointLight& l = list.lights[static_cast<std::size_t>(i)];
        l.type = c.type;
        l.position = c.position;
        l.direction = c.direction;
        l.range = c.range;
        l.red = c.red;
        l.green = c.green;
        l.blue = c.blue;
        l.fogType = c.fog;
        l.generateExtraShadows = c.shadows;
        l.affected = c.entity;
    }
    const float result = GenerateLightsAffectingObject(list, position, dynamicWord == "-" ? nullptr : &dynamic, entity,
        extra, ExtraDirectionalSlots(interior));
    r.Expect("=");
    const std::string at = "gen line " + std::to_string(line);
    SameBits(result, r.H(), at + " multiplier");
    SameBits(dynamic, r.H(), at + " dynamic lighting");
    Check(static_cast<std::uint32_t>(extra.count) == r.H(), at + " extra count");
    for (std::size_t slot = 0; slot < 6; ++slot) {
        const ExtraDirectionalLight& l = extra.lights[slot];
        const std::string what = at + " slot " + std::to_string(slot);
        Check(static_cast<std::uint32_t>(l.on) == r.H(), what + " on");
        SameBits(l.red, r.H(), what + " red");
        SameBits(l.green, r.H(), what + " green");
        SameBits(l.blue, r.H(), what + " blue");
        SameBits(l.at.x, r.H(), what + " at x");
        SameBits(l.at.y, r.H(), what + " at y");
        SameBits(l.at.z, r.H(), what + " at z");
        SameBits(extra.intensity[slot], r.H(), what + " intensity");
    }
}

void Behaviour() {
    // Two lights at 3 and 9 m of a 12 m lamp: full within half the range, half at 3/4 of it.
    PointLights list;
    const sa::Vector3 camera{0.0f, 0.0f, 0.0f};
    AddLight(list, kPointLight, {3.0f, 0.0f, 0.0f}, {}, 12.0f, 0.3f, 0.2f, 0.1f, 0, true, -1, camera);
    AddLight(list, kPointLight, {0.0f, 9.0f, 0.0f}, {}, 12.0f, 1.0f, 1.0f, 1.0f, 0, true, -1, camera);
    AddLight(list, kAntiLight, {0.0f, 0.0f, 6.0f}, {}, 12.0f, 0.0f, 0.0f, 0.0f, 0, true, -1, camera);
    AddLight(list, kPointLight, {200.0f, 0.0f, 0.0f}, {}, 12.0f, 1.0f, 1.0f, 1.0f, 0, true, -1, camera);
    Check(list.count == 3, "a light beyond range + 15 of the camera is not added");
    ExtraDirectionalLights extra;
    float dynamic = 0.0f;
    const float multiplier = GenerateLightsAffectingObject(list, camera, &dynamic, 7, extra, ExtraDirectionalSlots(false));
    Check(multiplier == 0.5f, "an anti-light at half its range halves the multiplier");
    Check(extra.count == 2 && extra.lights[0].on && extra.lights[1].on && !extra.lights[2].on, "two extra lights");
    Check(extra.lights[0].red == 0.3f && extra.lights[0].at.x == -1.0f, "the near lamp at full colour, at towards the object");
    Check(extra.lights[1].red == 0.5f, "the lamp at 3/4 of its range at half colour");
    // Outdoors four slots: a fifth dimmer light is dropped, a brighter one replaces the dimmest.
    RemoveExtraDirectionalLights(extra);
    Check(extra.count == 0 && !extra.lights[0].on, "removed");
    for (int i = 0; i < 4; ++i) {
        AddAnExtraDirectionalLight(extra, ExtraDirectionalSlots(false), {0.0f, 0.0f, 1.0f}, 0.2f + 0.1f * static_cast<float>(i), 0.0f, 0.0f);
    }
    AddAnExtraDirectionalLight(extra, ExtraDirectionalSlots(false), {0.0f, 0.0f, 1.0f}, 0.1f, 0.0f, 0.0f);
    Check(extra.count == 4 && extra.lights[0].red == 0.2f, "a dimmer fifth light is dropped");
    AddAnExtraDirectionalLight(extra, ExtraDirectionalSlots(false), {0.0f, 0.0f, 1.0f}, 0.0f, 0.9f, 0.0f);
    Check(extra.count == 4 && extra.lights[0].green == 0.9f, "a brighter fifth light takes the dimmest slot");
    AddAnExtraDirectionalLight(extra, ExtraDirectionalSlots(true), {0.0f, 0.0f, 1.0f}, 0.0f, 0.0f, 0.1f);
    Check(extra.count == 5 && extra.lights[4].on, "an interior has six slots");
    // A headlight lights what is ahead of it, not what is behind, and not its own car's direction test.
    PointLights head;
    AddLight(head, kDirectional, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 20.0f, 1.0f, 1.0f, 1.0f, 0, false, 3, camera);
    ExtraDirectionalLights ahead, behind, own;
    GenerateLightsAffectingObject(head, {0.0f, 5.0f, 0.0f}, nullptr, 9, ahead, 4);
    GenerateLightsAffectingObject(head, {0.0f, -5.0f, 0.0f}, nullptr, 9, behind, 4);
    GenerateLightsAffectingObject(head, {0.0f, -5.0f, 0.0f}, nullptr, 3, own, 4);
    Check(ahead.count == 1 && ahead.lights[0].red == 1.0f, "ahead of a headlight");
    Check(behind.count == 0, "behind a headlight");
    Check(own.count == 1, "the light's own entity skips the direction test");
    Check(ExtraDirectionalSlots(false, true, 1) == 6 && ExtraDirectionalSlots(false, true, 0) == 4 &&
        ExtraDirectionalSlots(true, true, 0) == 6 && ExtraDirectionalSlots(false, false, 3) == 4, "slots: exe and SilentPatch");
    // RenderWare's Direct3D light indices: pDirect first, then the extra lights as they are first lit,
    // the highest slot first within one pass.
    D3dLightIndices indices;
    ExtraDirectionalLights none;
    AssignD3dLightIndices(indices, none);
    Check(indices.direct == 0 && ExtraLightAtD3dIndex1(indices) == -1, "pDirect takes index 0");
    ExtraDirectionalLights two;
    two.lights[0].on = two.lights[1].on = true;
    AssignD3dLightIndices(indices, two);
    Check(indices.extra[1] == 1 && indices.extra[0] == 2 && ExtraLightAtD3dIndex1(indices) == 1,
        "two extra lights first lit together: slot 1 is met first");
    D3dLightIndices single;
    AssignD3dLightIndices(single, none);
    ExtraDirectionalLights one;
    one.lights[0].on = true;
    AssignD3dLightIndices(single, one);
    AssignD3dLightIndices(single, two);
    Check(single.extra[0] == 1 && single.extra[1] == 2 && ExtraLightAtD3dIndex1(single) == 0, "one at a time");
}

}

int main(int argc, char** argv) {
    try {
        Behaviour();
        if (argc > 1) {
            std::ifstream file(argv[1]);
            if (!file) {
                std::cerr << "cannot open " << argv[1] << '\n';
                return 1;
            }
            std::string line;
            int number = 0, adds = 0, gens = 0;
            while (std::getline(file, line)) {
                ++number;
                Reader r(line);
                const std::string kind = r.Word();
                if (kind == "add") {
                    Add(r, number);
                    ++adds;
                } else if (kind == "gen") {
                    Generate(r, number);
                    ++gens;
                }
            }
            std::cout << adds << " add, " << gens << " gen records\n";
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "point lights: all checks passed\n";
    return 0;
}
