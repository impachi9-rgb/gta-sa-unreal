#include "TrafficLights.h"

#include "CarAI.h"
#include "CarAIInternal.h"
#include "PedWander.h"
#include "PointLights.h"

#include <bit>
#include <cctype>
#include <cmath>

// Ported from gta_sa.exe 1.0 US, read in the instructions (docs/notes/traffic-lights.ru.md);
// gta-reversed's TrafficLights.cpp, BrightLights.cpp and ShinyTexts.cpp gave the names. Every
// float operation keeps the executable's order; the x87 runs at 24-bit precision.

namespace sa::trafficlights {
namespace {

std::int32_t Ftol(float value) {
    return static_cast<std::int32_t>(value);
}

std::uint8_t FtolByte(float value) {
    return static_cast<std::uint8_t>(Ftol(value));
}

// aTrafficLightColoursR/G/B (0x8A6214, 0x8A6218, 0xA9AD94): green, amber, red. The blue table
// lies in .bss and nothing writes it.
constexpr std::uint8_t kColourR[3] = {0, 255, 255};
constexpr std::uint8_t kColourG[3] = {255, 128, 0};
constexpr std::uint8_t kColourB[3] = {0, 0, 0};

// fLightMult (0x8A621C).
constexpr float kLightMult = std::bit_cast<float>(0x3ACD9A67u);

// The pedestrian sign's corners in the model (0x49E018..0x49E1D9): c1 the upper corner of the
// walking half, c2 the lower corner of the stop half.
struct SignCorners {
    Vector3 c1, c2;
};

float Bits(std::uint32_t value) {
    return std::bit_cast<float>(value);
}

// The distance of (p - camera) as RegisterOne forms it: (dz*dz + dy*dy) + dx*dx.
float DistanceToCamera(const Vector3& p, const Vector3& camera) {
    const float dx = p.x - camera.x;
    const float dy = p.y - camera.y;
    const float dz = p.z - camera.z;
    return std::sqrt(dz * dz + dy * dy + dx * dx);
}

bool EqualsNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}

Model ModelFromName(std::string_view name) {
    struct Entry {
        const char* name;
        Model model;
    };
    // CModelInfo's ModelIndices table (the names gta-reversed's ModelIndices.cpp lists).
    static constexpr Entry kNames[] = {{"trafficlight1", Model::TrafficLights}, {"MTraffic4", Model::Vertical},
        {"MTraffic1", Model::Miami}, {"vgsstriptlights1", Model::Vegas}, {"MTraffic2", Model::TwoVertical},
        {"CJ_TRAFFIC_LIGHT3", Model::Lights3}, {"CJ_TRAFFIC_LIGHT4", Model::Lights4},
        {"CJ_TRAFFIC_LIGHT5", Model::Lights5}, {"GAY_TRAFFIC_LIGHT", Model::Gay}};
    for (const Entry& e : kNames) {
        if (EqualsNoCase(name, e.name)) {
            return e.model;
        }
    }
    return Model::None;
}

// 0x49D350: ((time >> 9) & 2) | 1 under the riots, then LightForCars1 (0x49D2D0).
std::uint8_t LightForCars1Visual(std::uint32_t timeInMs, bool laRiotsActiveHere, bool greenLights) {
    if (laRiotsActiveHere) {
        return static_cast<std::uint8_t>(((timeInMs >> 9) & 2) | 1);
    }
    return static_cast<std::uint8_t>(LightForCars1(timeInMs, greenLights));
}

// 0x49D3A0.
std::uint8_t LightForCars2Visual(std::uint32_t timeInMs, bool laRiotsActiveHere, bool greenLights) {
    if (laRiotsActiveHere) {
        return static_cast<std::uint8_t>(((timeInMs >> 9) & 2) | 1);
    }
    return static_cast<std::uint8_t>(LightForCars2(timeInMs, greenLights));
}

// 0x49D520.
float FindOrientationForTrafficLightType(const Matrix& matrix) {
    // CGeneral::GetATanOfXY (0x53CC70) leaves the angle on the x87 stack; the FMUL rounds once.
    return static_cast<float>(car_ai_detail::GetATanOfXYWide(matrix.forward.x, matrix.forward.y) *
                              static_cast<double>(57.2957763671875f)); // 0x859878
}

// 0x49D4D0.
std::int32_t FindTrafficLightTypeFromOrientation(float orientation) {
    if (orientation > 60.0f && orientation < 150.0f) {
        return 1;
    }
    if (orientation > 240.0f && orientation < 330.0f) {
        return 1;
    }
    return 2;
}

// 0x724770.
void BrightLights::RegisterOne(const Vector3& position, const Vector3& right, const Vector3& top, const Vector3& at,
    std::uint8_t color, const Vector3& cameraPosition, float lodDistMultiplier) {
    if (color == kBrightNone || lights.size() >= kMax) {
        return;
    }
    const float distance = DistanceToCamera(position, cameraPosition) / lodDistMultiplier;
    if (distance > 60.0f) { // 0x858B34
        return;
    }
    lights.push_back({position, right, top, at, distance, color});
}

// 0x7241C0.
void BrightLights::Render(const std::function<std::int32_t()>& rand, Im3dList& out) {
    // The big lamps' hexagon (0x8D5DA4 along right, 0x8D5D8C along top) and its triangles
    // (0x8D5DBC).
    static constexpr float kUp[6] = {0.162f, 0.162f, 0.0f, -0.162f, -0.162f, 0.0f};
    static constexpr float kSide[6] = {-0.09f, 0.09f, 0.162f, 0.09f, -0.09f, -0.162f};
    static constexpr std::uint16_t kIndices[12] = {0, 1, 5, 1, 2, 3, 1, 3, 4, 1, 4, 5};
    for (const BrightLight& light : lights) {
        // 0x724265: (rand() & 0xFF) * 0.2 (0x858CC4) before the colour is known.
        const float random = static_cast<float>(rand() & 0xFF) * 0.2f;
        std::uint8_t r = 0, g = 0, b = 0;
        switch (light.color) {
        case kBrightGreenBig:
        case kBrightGreenSmall:
            r = FtolByte(random);
            g = 255;
            b = r;
            break;
        case kBrightYellowBig:
        case kBrightYellowSmall:
            r = 255;
            g = 128;
            b = FtolByte(random);
            break;
        case kBrightRedBig:
        case kBrightRedSmall:
            r = 255;
            g = FtolByte(random);
            b = g;
            break;
        default:
            break;
        }
        // 0x7242D8: opaque nearer than 45 m (0x858CB4), fading over the last 15 (0x863E0C).
        std::uint8_t alpha = 255;
        if (light.distanceToCamera >= 45.0f) {
            alpha = FtolByte((1.0f - (light.distanceToCamera - 45.0f) * 0.0666666701f) * 255.0f);
        }
        const auto base = static_cast<std::uint16_t>(out.vertices.size());
        switch (light.color) {
        case kBrightGreenBig:
        case kBrightYellowBig:
        case kBrightRedBig: {
            // 0x724323: half the alpha (0x858B8C).
            const std::uint8_t a = FtolByte(static_cast<float>(alpha) * 0.5f);
            for (int i = 0; i < 6; ++i) {
                Im3dVertex v;
                v.position = {kUp[i] * light.right.x + kSide[i] * light.top.x + light.position.x,
                    kUp[i] * light.right.y + kSide[i] * light.top.y + light.position.y,
                    kUp[i] * light.right.z + kSide[i] * light.top.z + light.position.z};
                v.red = r;
                v.green = g;
                v.blue = b;
                v.alpha = a;
                out.vertices.push_back(v);
            }
            for (const std::uint16_t index : kIndices) {
                out.indices.push_back(static_cast<std::uint16_t>(base + index));
            }
            break;
        }
        case kBrightGreenSmall:
        case kBrightYellowSmall:
        case kBrightRedSmall:
            // 0x7244E0: eight vertices i * pi/4 (0x859AB0) round the centre, radius 0.1 (0x8D5E48),
            // the fan 0 i i+1 for i 1..6.
            for (int i = 0; i < 8; ++i) {
                const float angle = static_cast<float>(i) * 0.785398185f;
                const float s = static_cast<float>(std::sin(static_cast<double>(angle)) * static_cast<double>(0.1f));
                const float c = static_cast<float>(std::cos(static_cast<double>(angle)) * static_cast<double>(0.1f));
                Im3dVertex v;
                v.position = {s * light.top.x + c * light.right.x + light.position.x,
                    s * light.top.y + c * light.right.y + light.position.y,
                    s * light.top.z + c * light.right.z + light.position.z};
                v.red = r;
                v.green = g;
                v.blue = b;
                v.alpha = alpha;
                out.vertices.push_back(v);
            }
            for (std::uint16_t i = 1; i <= 6; ++i) {
                out.indices.push_back(base);
                out.indices.push_back(static_cast<std::uint16_t>(base + i));
                out.indices.push_back(static_cast<std::uint16_t>(base + i + 1));
            }
            break;
        default:
            break;
        }
    }
    lights.clear();
}

// 0x724B60.
void ShinyTexts::RegisterOne(const Vector3& aa, const Vector3& ab, const Vector3& ba, const Vector3& bb, float u1,
    float v1, float u2, float v2, float u3, float v3, float u4, float v4, bool alwaysTrue, std::uint8_t red,
    std::uint8_t green, std::uint8_t blue, float maxDistance, const Vector3& cameraPosition) {
    if (texts.size() >= kMax) {
        return;
    }
    const float distance = DistanceToCamera(aa, cameraPosition);
    if (distance > maxDistance) {
        return;
    }
    ShinyText t;
    t.corners[0] = aa;
    t.corners[1] = ab;
    t.corners[2] = ba;
    t.corners[3] = bb;
    t.u[0] = u1;
    t.v[0] = v1;
    t.u[1] = u2;
    t.v[1] = v2;
    t.u[2] = u3;
    t.v[2] = v3;
    t.u[3] = u4;
    t.v[3] = v4;
    t.distanceToCamera = distance;
    t.alwaysTrue = alwaysTrue;
    t.red = red;
    t.green = green;
    t.blue = blue;
    // 0x724BD7: beyond half the distance (0x858B8C) the colour falls to black.
    const float half = maxDistance * 0.5f;
    if (half < distance) {
        const float mult = 1.0f - (distance - half) / half;
        t.red = FtolByte(static_cast<float>(red) * mult);
        t.green = FtolByte(static_cast<float>(green) * mult);
        t.blue = FtolByte(static_cast<float>(blue) * mult);
    }
    texts.push_back(t);
}

// 0x724890.
void ShinyTexts::Render(Im3dList& out) {
    static constexpr std::uint16_t kIndices[6] = {0, 1, 2, 2, 1, 3};
    for (const ShinyText& t : texts) {
        if (!t.alwaysTrue) {
            continue;
        }
        const auto base = static_cast<std::uint16_t>(out.vertices.size());
        for (int i = 0; i < 4; ++i) {
            Im3dVertex v;
            v.position = t.corners[i];
            v.red = t.red;
            v.green = t.green;
            v.blue = t.blue;
            v.alpha = 255;
            v.u = t.u[i];
            v.v = t.v[i];
            out.vertices.push_back(v);
        }
        for (const std::uint16_t index : kIndices) {
            out.indices.push_back(static_cast<std::uint16_t>(base + index));
        }
    }
    texts.clear();
}

// 0x49DAB0.
void DisplayActualLight(coronas::CoronaSink& coronas, const LightEntity& entity, std::span<const Effect> effects,
    const DisplayInputs& in, std::uint32_t idBase, std::uint64_t shadowId, BrightLights& brightLights,
    ShinyTexts& shinyTexts, std::vector<coronas::PointLightRequest>* pointLights, std::vector<StaticShadowStore>* shadows) {
    const Matrix& m = entity.matrix;
    // 0x49DAE6: a light knocked over (up.z below 0.96, 0x85A5CC) or damaged shows nothing.
    if (m.up.z < 0.96f || entity.renderDamaged) {
        return;
    }
    // 0x49DB06: the small lamps.
    std::uint8_t colorBase = kBrightGreenBig;
    if (entity.model == Model::Lights3 || entity.model == Model::Lights4 || entity.model == Model::Lights5 ||
        entity.model == Model::Gay || entity.model == Model::Miami) {
        colorBase = kBrightGreenSmall;
    }
    const std::uint8_t state = FindTrafficLightTypeFromOrientation(FindOrientationForTrafficLightType(m)) == 1
                                   ? LightForCars1Visual(in.timeInMs, in.laRiotsActiveHere, in.greenLights)
                                   : LightForCars2Visual(in.timeInMs, in.laRiotsActiveHere, in.greenLights);
    // 0x49DBA2: the camera looks the way the light faces: (cy*fy + cz*fz) + cx*fx > 0.
    const bool sameDirection =
        in.cameraForward.y * m.forward.y + in.cameraForward.z * m.forward.z + in.cameraForward.x * m.forward.x > 0.0f;

    Vector3 centre{0.0f, 0.0f, 0.0f};
    for (std::size_t index = 0; index < effects.size(); ++index) {
        const Effect& effect = effects[index];
        if (effect.type != 0) {
            continue;
        }
        const Vector3 position = TransformPoint(m, effect.position);
        centre = {centre.x + position.x, position.y + centre.y, position.z + centre.z};
        // 0x49DC75: red above 200 is amber with green above 100, otherwise red; the rest green.
        std::uint8_t colour = kGreen;
        if (effect.red > 200) {
            colour = effect.green > 100 ? kYellow : kRed;
        }
        // 0x49DC8C: the lamps on the side away from the camera (model y > 0 when it looks along
        // the light's forward axis) that show the phase.
        if ((effect.position.y > 0.0f) == sameDirection || colour != state) {
            continue;
        }
        const float brightness = in.spriteBrightness * 0.07f; // 0x858CA8
        coronas::CoronaRequest corona;
        corona.id = idBase + static_cast<std::uint32_t>(index);
        corona.attachTo = -1;
        corona.red = FtolByte(static_cast<float>(kColourR[colour]) * brightness);
        corona.green = FtolByte(static_cast<float>(kColourG[colour]) * brightness);
        corona.blue = FtolByte(static_cast<float>(kColourB[colour]) * brightness);
        corona.intensity = 255;
        corona.position = position;
        corona.size = in.spriteSize * 0.175f; // 0x85A5C8
        corona.range = 50.0f;
        corona.texture = coronas::kShinyStar;
        corona.flareType = coronas::kFlareNone;
        corona.reflectionType = 1;
        corona.checkLos = false;
        corona.usesTrails = false;
        corona.normalAngle = 0.0f;
        corona.neonFade = false;
        corona.pullTowardsCamera = 1.5f;
        corona.fullBrightAtStart = false;
        corona.fadeSpeed = 15.0f;
        corona.onlyFromBelow = false;
        corona.whiteCore = false;
        coronas.RegisterCorona(corona);
        // 0x49DDA0: the lit lamp, along the entity's up and right axes.
        brightLights.RegisterOne(position, m.up, m.right, {0.0f, 0.0f, 0.0f},
            static_cast<std::uint8_t>(colorBase + state), in.cameraPosition, in.lodDistMultiplier);
    }

    if (!effects.empty()) {
        // 0x49DE32: the centre of the lamps over all the 2dfx effects.
        const float scale = 1.0f / static_cast<float>(static_cast<std::int32_t>(effects.size()));
        centre = {centre.x * scale, centre.y * scale, centre.z * scale};
        if (state < kOff) {
            // 0x49DE69: the light on the street (radius 14) once TrafficLightsBrightness passes 0.5,
            // each channel at least 50.
            if (in.trafficLightsBrightness > 0.5f && pointLights) {
                const auto atLeast50 = [](std::uint8_t c) { return static_cast<std::int32_t>(c < 50 ? 50 : c); };
                pointLights->push_back({pointlights::kPointLight, centre, 14.0f,
                    static_cast<float>(atLeast50(kColourR[state])) * kLightMult,
                    static_cast<float>(atLeast50(kColourG[state])) * kLightMult,
                    static_cast<float>(atLeast50(kColourB[state])) * kLightMult, 1});
            }
            // 0x49DF4F: the pool on the ground past 0.05 (0x858C28).
            if (in.trafficLightsBrightness > 0.05f && shadows) {
                const auto pool = [&](std::uint8_t c) {
                    return FtolByte(static_cast<float>(c) * in.lightsOnGroundBrightness * in.trafficLightsBrightness *
                                    0.0125f); // 0x85A5C4
                };
                StaticShadowStore s;
                s.id = shadowId;
                s.type = shadow_type::Additive;
                s.texture = kShadowExplosionTexture;
                s.position = centre;
                s.frontX = 8.0f;
                s.frontY = 0.0f;
                s.sideX = 0.0f;
                s.sideY = -8.0f;
                s.intensity = 0x80;
                s.red = pool(kColourR[state]);
                s.green = pool(kColourG[state]);
                s.blue = pool(kColourB[state]);
                s.zDistance = 12.0f;
                s.scale = 1.0f;
                s.drawDistance = 40.0f;
                s.temporary = false;
                s.upDistance = 0.0f;
                shadows->push_back(s);
            }
        }
    }

    // 0x49E018: the pedestrian signs of four models.
    SignCorners sign;
    switch (entity.model) {
    case Model::Lights4:
    case Model::Gay:
        sign = {{Bits(0x3E418937), Bits(0xBE20C49C), Bits(0x3FEC8B44)}, {Bits(0xBE10624E), Bits(0xBE20C49C), Bits(0x3FCDB22D)}};
        break;
    case Model::Lights5:
        sign = {{Bits(0x3E6353F8), Bits(0xBE85A1CB), Bits(0x3FEEF9DB)}, {Bits(0xBD343958), Bits(0xBE85A1CB), Bits(0x3FC7CED9)}};
        break;
    case Model::TrafficLights:
        sign = {{Bits(0x402B126F), Bits(0x3F36872B), Bits(0xBE020C4A)}, {Bits(0x402B126F), Bits(0x3FA18937), Bits(0xBF09FBE7)}};
        break;
    default:
        return;
    }
    const Vector3& c1 = sign.c1;
    const Vector3& c2 = sign.c2;
    const float midX = (c1.x + c2.x) * 0.5f;
    const float midY = (c1.y + c2.y) * 0.5f;
    // 0x49E1D9: LightForPeds inlined (neither the riots nor the cheat).
    const unsigned peds = LightForPeds(in.timeInMs);
    if (peds == kRed) {
        // The stop half of the texture (u 0..0.5), red.
        shinyTexts.RegisterOne(TransformPoint(m, {c2.x, c2.y, c1.z}), TransformPoint(m, {midX, midY, c1.z}),
            TransformPoint(m, c2), TransformPoint(m, {midX, midY, c2.z}), 0.5f, 0.0f, 0.0f, 0.0f, 0.5f, 1.0f, 0.0f,
            1.0f, true, 255, 0, 0, 60.0f, in.cameraPosition);
    } else if (peds == kGreen || (in.timeInMs & 0x100) != 0) {
        // The walking half (u 0.5..1), white; blinking every 256 ms while amber.
        shinyTexts.RegisterOne(TransformPoint(m, {midX, midY, c1.z}), TransformPoint(m, c1),
            TransformPoint(m, {midX, midY, c2.z}), TransformPoint(m, {c1.x, c1.y, c2.z}), 1.0f, 0.0f, 0.5f, 0.0f,
            1.0f, 1.0f, 0.5f, 1.0f, true, 255, 255, 255, 60.0f, in.cameraPosition);
    }
}

}
