#include "Sky.h"

#include "CollisionTests.h"
#include "ExeTablesInternal.h"

#include <algorithm>
#include <bit>
#include <cmath>

// gta_sa.exe 1.0 US: CClouds (0x712FA0 .. 0x716B01) and CBirds (0x711EC0 .. 0x712E40), read in
// the executable's instructions (docs/notes/sky.ru.md). gta-reversed is a map of names only; where
// it differs from the executable the note lists it. The game runs the x87 at 24-bit precision:
// each float operation below is one rounded x87 operation, in the executable's order; FSIN, FCOS
// and FPATAN keep the extended result until the next arithmetic operation, here a double.

namespace sa::sky {

namespace {

constexpr float kRandUnit = 3.0518509447574615e-05f;     // 0x858C7C: 1 / 32767
constexpr float kRandIntUnit = 3.0517578125e-05f;        // 0x858B14: 1 / 32768

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90): rand() / 32767 * (b - a) + a.
float RandomFloat(CrtRandom& random, float a, float b) {
    return static_cast<float>(random.Next()) * kRandUnit * (b - a) + a;
}

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandomInt(CrtRandom& random, std::int32_t min, std::int32_t max) {
    const float r = static_cast<float>(random.Next() & 0xFFFF) * kRandIntUnit;
    return Ftol(r * static_cast<float>(max - min)) + min;
}

// CVector::Normalise (0x59C910).
void Normalise(Vector3& v) {
    const float lengthSquared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lengthSquared > 0.0f) {
        const float k = 1.0f / std::sqrt(lengthSquared);
        v.x = k * v.x;
        v.y = k * v.y;
        v.z = k * v.z;
    } else {
        v.x = 1.0f;
    }
}

// An x87 transcendental result times a float, rounded once.
float Mul(double extended, float value) { return static_cast<float>(extended * static_cast<double>(value)); }

ScreenPoint Calc(const coronas::CalcScreenCoorsFn& calcScreen, const Vector3& point) { return calcScreen(point); }

// The float and byte tables CClouds reads, from the player's executable (ExeTables.h): the
// pseudo-random heights of RenderBottomFromHeight (0x8D5658, 80), its puffs (x 0x8D5818, y
// 0x8D57A0, 30 each), the stars of Render (y 0x8D55EC, z 0x8D5610, size 0x8D5634, 9 each), the
// low clouds (x 0x8D5394, y 0x8D53C4, z 0x8D53F4, 12 each) and the rainbow bands (red 0x8D5370,
// green 0x8D5378, blue 0x8D5380, 6 bytes each).
struct CloudTables {
    std::array<float, 80> bottom{};
    std::array<float, 30> puffX{}, puffY{};
    std::array<float, 9> starY{}, starZ{}, starSize{};
    std::array<float, 12> lowX{}, lowY{}, lowZ{};
    std::array<std::uint8_t, 6> rainbowRed{}, rainbowGreen{}, rainbowBlue{};
};
CloudTables gClouds; // per-process: read once from the player's executable
const auto& kBottomTable = gClouds.bottom;
const auto& kPuffX = gClouds.puffX;
const auto& kPuffY = gClouds.puffY;
const auto& kStarY = gClouds.starY;
const auto& kStarZ = gClouds.starZ;
const auto& kStarSize = gClouds.starSize;
const auto& kLowX = gClouds.lowX;
const auto& kLowY = gClouds.lowY;
const auto& kLowZ = gClouds.lowZ;
const auto& kRainbowRed = gClouds.rainbowRed;
const auto& kRainbowGreen = gClouds.rainbowGreen;
const auto& kRainbowBlue = gClouds.rainbowBlue;

// The weathers the shooting star needs before and after (0x7143B6): 0, 2, 13, 6, 11, 17.
bool StreakWeather(std::int16_t w) { return w == 0 || w == 2 || w == 13 || w == 6 || w == 11 || w == 17; }

SkySprite Sprite(SkySprite::Call call, SkyTexture texture, SkyBlend blend, const ScreenPoint& s, const Vector3& point,
                 float widthFactor, float heightFactor) {
    SkySprite out;
    out.call = call;
    out.texture = texture;
    out.blend = blend;
    out.x = s.x;
    out.y = s.y;
    out.z = s.z;
    out.point = point;
    out.widthFactor = widthFactor;
    out.heightFactor = heightFactor;
    out.halfWidth = s.w * widthFactor;
    out.halfHeight = s.h * heightFactor;
    return out;
}

}  // namespace

// 0x7140E2 .. 0x71412D.
float CameraRoll(const SkyCamera& camera) {
    if (!camera.hasMatrix) {
        return 0.0f;
    }
    float length = std::sqrt(camera.right.x * camera.right.x + camera.right.y * camera.right.y);
    if (camera.up.z < 0.0f) {
        length = length * -1.0f;
    }
    return static_cast<float>(std::atan2(static_cast<double>(camera.right.z), static_cast<double>(length)));
}

// --- CClouds::Update -------------------------------------------------------------------------------

// 0x712FF0.
void Clouds::Update(float cameraOrientation, float wind, float timeStep) {
    const float angle = cameraOrientation - 0.85f;
    cloudRotation = Mul(std::sin(static_cast<double>(angle)), wind) * 0.001f + cloudRotation;
    // IndividualRotation is loaded as unsigned (FILD with the 2^32 fix-up) and stored through
    // _ftol's 64-bit FISTP: the low 32 bits.
    const float step = (timeStep * wind * 0.5f + 0.3f) * 60.0f;
    const float sum = static_cast<float>(static_cast<std::uint32_t>(individualRotation)) + step;
    individualRotation = static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(sum)));
}

// --- CClouds::Render -------------------------------------------------------------------------------

// 0x713950.
void Clouds::Render(const CloudsInputs& in, const coronas::CalcScreenCoorsFn& calcScreen, CrtRandom& random,
                    std::vector<SkySprite>& sprites, std::vector<SkyMesh>& meshes) {
    if (!in.canSeeOutside) {
        return;
    }
    sunBlockedByClouds = false;
    const Vector3& cam = in.camera.position;
    const float balance = in.cloudCoverage > in.foggyness ? in.cloudCoverage : in.foggyness;

    // The moon, 0x7139B2: minutes of the day from 03:40, visible within 220 of them.
    {
        const float minutes = static_cast<float>(static_cast<std::int32_t>(in.hours) * 60 + in.minutes) +
                              static_cast<float>(in.seconds) * 0.01666666753590107f;
        float fromMidMoon = minutes - 220.0f;
        if (fromMidMoon < 0.0f) {
            fromMidMoon = -fromMidMoon;
        }
        const std::int32_t distance = Ftol(fromMidMoon);
        if (distance < 220) {
            const std::int32_t colour = Ftol((1.0f - balance) * static_cast<float>(220 - distance));
            if (colour > 0) {
                const Vector3 point{cam.x, cam.y - 100.0f, cam.z + 15.0f};
                const ScreenPoint s = Calc(calcScreen, point);
                if (s.ok) {
                    const float days = static_cast<float>(in.days) * 0.032258063554763794f;
                    // CCoronas::MoonSize, an int: FILD with the unsigned fix-up.
                    float size = static_cast<float>(static_cast<std::uint32_t>(in.moonSize));
                    size = size + size + 4.0f;
                    const float recip = 1.0f / in.farClipZ;
                    // Black, no texture: in the executable it sets the frame's alpha under the moon.
                    SkySprite first = Sprite(SkySprite::Call::OneXlu, SkyTexture::None, SkyBlend::SrcAlphaOne, s, point, size, size);
                    first.z = in.farClipZ;
                    first.intensity = 255;
                    first.recipZ = recip;
                    first.alpha = 255;
                    sprites.push_back(first);
                    // The phase mask: shifted by 0.7 of the moon's half height and by the day.
                    const float ws = s.w * size;
                    const float hs = s.h * size;
                    SkySprite mask = Sprite(SkySprite::Call::OneXlu, SkyTexture::MoonMask, SkyBlend::SrcAlphaOne, s, point,
                                            size * 1.7f, size * 1.7f);
                    mask.halfWidth = ws * 1.7f;
                    mask.halfHeight = 1.7f * hs;
                    mask.x = (days - 0.5f) * (ws * 5.4f) + s.x;
                    mask.y = hs * 0.7000000476837158f + s.y;   // 0x872838
                    mask.offsetXFactor = (days - 0.5f) * (size * 5.4f);
                    mask.offsetYFactor = size * 0.7000000476837158f;
                    mask.z = in.farClipZ;
                    mask.intensity = 0;
                    mask.recipZ = recip;
                    mask.alpha = 255;
                    sprites.push_back(mask);
                    SkySprite moon = Sprite(SkySprite::Call::OneXlu, SkyTexture::CoronaMoon, SkyBlend::DestAlphaOne, s, point, size, size);
                    moon.z = in.farClipZ;
                    moon.red = static_cast<std::uint8_t>(colour);
                    moon.green = static_cast<std::uint8_t>(colour);
                    moon.blue = static_cast<std::uint8_t>(Ftol(static_cast<float>(colour) * 0.85f));
                    moon.intensity = 255;
                    moon.recipZ = recip;
                    moon.alpha = 255;
                    sprites.push_back(moon);
                }
            }
        }
    }

    // The night stars, 0x713D2A: 23:00 .. 04:59 full, fading in over 22:xx and out over 05:xx.
    const std::uint8_t hours = in.hours;
    if (hours >= 22 || hours <= 5) {
        std::int32_t t = 255;
        bool draw = true;
        if (hours == 22 || hours == 5) {
            const std::int32_t m = hours == 22 ? in.minutes : 60 - static_cast<std::int32_t>(in.minutes);
            t = (m * 255) / 60;
            draw = t != 0;
        }
        if (draw) {
            const std::int32_t colour = Ftol((1.0f - balance) * static_cast<float>(t));
            for (int i = 0; i < 11; ++i) {
                const float offsetX = i < 9 ? 100.0f : -100.0f;
                const int k = i % 9;
                const Vector3 point{offsetX + cam.x, cam.y - kStarY[k] * 90.0f, kStarZ[k] * 80.0f + (cam.z + 10.0f)};
                const ScreenPoint s = Calc(calcScreen, point);
                if (!s.ok) {
                    continue;
                }
                const float recip = 1.0f / s.z;
                const std::int32_t twinkle = random.Next() & 0x1F;
                const auto c = static_cast<std::uint8_t>(Ftol((1.0f - static_cast<float>(twinkle) * 0.015f) * static_cast<float>(colour)));
                SkySprite star = Sprite(SkySprite::Call::Buffered, SkyTexture::CoronaStar, SkyBlend::OneOne, s, point,
                                        kStarSize[k] * 0.8f, kStarSize[k] * 0.8f);
                star.halfWidth = s.w * kStarSize[k] * 0.8f;
                star.halfHeight = s.h * kStarSize[k] * 0.8f;
                star.red = star.green = star.blue = c;
                star.intensity = 255;
                star.recipZ = recip;
                star.alpha = 255;
                sprites.push_back(star);
            }
            // The big star: its colour is taken before CalcScreenCoors.
            const Vector3 point{cam.x + 100.0f, cam.y - 90.0f, cam.z + 10.0f};
            const std::int32_t twinkle = random.Next() & 0x7F;
            const auto c = static_cast<std::uint8_t>(Ftol((static_cast<float>(twinkle) * 0.0015625000232830644f + 0.5f) *
                                                          static_cast<float>(colour)));
            const ScreenPoint s = Calc(calcScreen, point);
            if (s.ok) {
                SkySprite star = Sprite(SkySprite::Call::OneXlu, SkyTexture::CoronaStar, SkyBlend::OneOne, s, point, 5.0f, 5.0f);
                star.red = star.green = star.blue = c;
                star.intensity = 255;
                star.recipZ = 1.0f / s.z;
                star.alpha = 255;
                sprites.push_back(star);
            }
        }
    }

    // The low clouds, 0x71401E: faded by the larger of fog, cloud cover and extra sunnyness.
    {
        const float b2 = in.extraSunnyness > balance ? in.extraSunnyness : balance;
        const float keep = 1.0f - b2;
        const auto r = static_cast<std::uint8_t>(Ftol(static_cast<float>(in.lowCloudsRed) * keep));
        const auto g = static_cast<std::uint8_t>(Ftol(static_cast<float>(in.lowCloudsGreen) * keep));
        const auto b = static_cast<std::uint8_t>(Ftol(static_cast<float>(in.lowCloudsBlue) * keep));
        cameraRoll = CameraRoll(in.camera);
        for (int i = 0; i < 12; ++i) {
            // The height is absolute: 40 + 60 z, not over the camera.
            const Vector3 point{kLowX[i] * 800.0f + cam.x, kLowY[i] * 800.0f + cam.y, kLowZ[i] * 60.0f + 40.0f};
            const ScreenPoint s = Calc(calcScreen, point);
            if (!s.ok) {
                continue;
            }
            SkySprite cloud = Sprite(SkySprite::Call::BufferedRotateDimension, SkyTexture::Cloud1, SkyBlend::OneOne, s, point,
                                     320.0f, 40.0f);
            cloud.red = r;
            cloud.green = g;
            cloud.blue = b;
            cloud.intensity = 255;
            cloud.recipZ = 1.0f / s.z;
            cloud.rotation = cameraRoll;
            cloud.alpha = 255;
            sprites.push_back(cloud);
        }
    }

    // The rainbow, 0x71422F.
    if (in.rainbow != 0.0f) {
        for (int i = 0; i < 6; ++i) {
            const Vector3 point{static_cast<float>(i) * 1.5f + cam.x, cam.y + 100.0f, cam.z + 5.0f};
            const ScreenPoint s = Calc(calcScreen, point);
            if (!s.ok) {
                continue;
            }
            SkySprite line = Sprite(SkySprite::Call::Buffered, SkyTexture::CoronaStar, SkyBlend::OneOne, s, point, 2.0f, 50.0f);
            line.halfWidth = s.w + s.w;
            line.recipZ = 1.0f / s.z;
            line.blue = static_cast<std::uint8_t>(Ftol(static_cast<float>(kRainbowBlue[i]) * in.rainbow));
            line.green = static_cast<std::uint8_t>(Ftol(static_cast<float>(kRainbowGreen[i]) * in.rainbow));
            line.red = static_cast<std::uint8_t>(Ftol(static_cast<float>(kRainbowRed[i]) * in.rainbow));
            line.intensity = 255;
            line.alpha = 255;
            sprites.push_back(line);
        }
    }

    // The shooting star, 0x7143A6: before 05:00 in clear weather, 800 ms of every 8192.
    if (hours < 5 && StreakWeather(in.oldWeatherType) && StreakWeather(in.newWeatherType)) {
        const std::uint32_t time = in.timeInMilliseconds;
        const auto delta = static_cast<std::int32_t>(time & 0x1FFF);
        const auto repeat = static_cast<std::int32_t>((time >> 13) & 0x3F);
        if (delta < 800) {
            Vector3 size{static_cast<float>(repeat % 7 - 3) * 0.1f, static_cast<float>(repeat % 8 - 4) * 0.1f, 1.0f};
            Normalise(size);
            Vector3 dir{static_cast<float>(repeat % 9 - 5), static_cast<float>(repeat % 10 - 5), 0.1f};
            Normalise(dir);
            const Vector3 base{dir.x * 1000.0f + cam.x, dir.y * 1000.0f + cam.y, cam.z + dir.z * 1000.0f};
            const float scale = static_cast<float>(400 - delta) + static_cast<float>(400 - delta);
            const float scaleEnd = scale + 50.0f;
            SkyMesh line;
            line.primitive = SkyMesh::Primitive::LineList;
            line.texture = SkyTexture::None;
            line.blend = SkyBlend::SrcAlphaInvSrcAlpha;
            SkyVertex v0;
            v0.position = {size.x * scale + base.x, size.y * scale + base.y, size.z * scale + base.z};
            v0.red = v0.green = v0.blue = 255;
            v0.alpha = 225;
            SkyVertex v1;
            v1.position = {size.x * scaleEnd + base.x, size.y * scaleEnd + base.y, size.z * scaleEnd + base.z};
            v1.red = v1.green = v1.blue = 255;
            v1.alpha = 0;
            line.vertices = {v0, v1};
            line.indices = {0, 1};   // 0x8D579C
            meshes.push_back(std::move(line));
        }
    }
}

// --- CClouds::RenderBottomFromHeight -----------------------------------------------------------------

// 0x7154B0.
void CloudBottoms::Render(const BottomInputs& in, const coronas::CalcScreenCoorsFn& calcScreen,
                          std::vector<SkySprite>& sprites, std::vector<SkyMesh>& meshes) {
    const std::uint16_t rawR = in.fluffyBottomRed, rawG = in.fluffyBottomGreen, rawB = in.fluffyBottomBlue;
    float topR = static_cast<float>(rawR) + static_cast<float>(rawR) + 20.0f;
    if (255.0f < topR) {
        topR = 255.0f;
    }
    float topG = static_cast<float>(rawG) * 1.5f;
    if (255.0f < topG) {
        topG = 255.0f;
    }
    float topB = static_cast<float>(rawB) * 1.5f;
    if (255.0f < topB) {
        topB = 255.0f;
    }
    const auto r1 = static_cast<std::uint8_t>(Ftol(topR));
    const auto g1 = static_cast<std::uint8_t>(Ftol(topG));
    const auto b1 = static_cast<std::uint8_t>(Ftol(topB));
    const Vector3& cam = in.cameraPosition;
    if (cam.z < -90.0f) {
        return;
    }
    float low = 160.0f, high = 190.0f;
    const float over = ((cam.z - 190.0f) - 10.0f) * 0.3f;
    if (over > 0.0f) {
        low = 160.0f + over;
        high = over + 190.0f;
    }
    windShift = in.timeStep * in.wind * 0.25f + windShift;
    const std::int32_t alpha0 = Ftol(in.cloudAlpha);
    if (alpha0 == 0) {
        return;
    }
    const float range = high - low;

    // The layer: 28 quads on a 512 m grid around the camera.
    SkyMesh layer;
    layer.primitive = SkyMesh::Primitive::TriList;
    layer.texture = SkyTexture::CloudMasked;
    layer.blend = SkyBlend::SrcAlphaInvSrcAlpha;
    layer.zTest = true;
    for (int i = 1; i <= 28; ++i) {
        const float shift = (kBottomTable[(i + 5) % 80] * 0.5f + 1.0f) * windShift;
        const float x = kBottomTable[(i - 1) % 80] * 512.0f + shift - cam.x;
        const float y = kBottomTable[i % 80] * 512.0f + shift - cam.y;
        const float dx = x - static_cast<float>((Ftol(x) & static_cast<std::int32_t>(0xFFFFFE00)) + 0x100);
        const float dy = y - static_cast<float>((Ftol(y) & static_cast<std::int32_t>(0xFFFFFE00)) + 0x100);
        const float px = dx + cam.x;
        const float py = dy + cam.y;
        const float pz = range * kBottomTable[(i + 1) % 80] + low;
        std::int32_t alpha = alpha0;
        const float above = pz - cam.z;
        if (above > 0.0f) {
            alpha = Ftol((1.0f - above * 0.004f) * static_cast<float>(alpha0));
        }
        if (alpha <= 0) {
            continue;
        }
        const float ax = std::fabs(cam.x - px);
        const float ay = std::fabs(cam.y - py);
        const float far = (ax <= ay ? ay : ax) * 0.00390625f;
        if (far > 0.75f) {
            alpha = Ftol((1.0f - (far - 0.75f) * 4.0f) * static_cast<float>(alpha));
        }
        if (alpha <= 0) {
            continue;
        }
        const float hx = kBottomTable[(i + 2) % 80] * 100.0f + 60.0f;
        const float hy = kBottomTable[(i + 3) % 80] * 100.0f + 60.0f;
        const auto a = static_cast<std::uint8_t>(alpha);
        const auto first = static_cast<std::uint16_t>(layer.vertices.size());
        const auto R = static_cast<std::uint8_t>(rawR), G = static_cast<std::uint8_t>(rawG), B = static_cast<std::uint8_t>(rawB);
        layer.vertices.push_back({{px - hx, hy + py, pz}, r1, g1, b1, a, 0.0f, 0.0f});
        layer.vertices.push_back({{hx + px, hy + py, pz}, R, G, B, a, 0.0f, 1.0f});
        layer.vertices.push_back({{px - hx, py - hy, pz}, R, G, B, a, 1.0f, 0.0f});
        layer.vertices.push_back({{hx + px, py - hy, pz}, R, G, B, a, 1.0f, 1.0f});
        for (const int k : {2, 1, 0, 2, 3, 1}) {
            layer.indices.push_back(static_cast<std::uint16_t>(first + k));
        }
    }
    if (!layer.indices.empty()) {
        meshes.push_back(std::move(layer));
    }

    // The puffs: 30 sprites on a 256 m grid.
    const float falpha0 = static_cast<float>(alpha0);
    for (int j = 0; j < 30; ++j) {
        const float shift = windShift * 0.5f;
        float x = shift + kPuffX[static_cast<std::size_t>(j)] - cam.x;
        const float y0 = shift + kPuffY[static_cast<std::size_t>(j)] - cam.y;
        x = x - static_cast<float>((Ftol(x) & static_cast<std::int32_t>(0xFFFFFF00)) + 0x80);
        const float y = y0 - static_cast<float>((Ftol(y0) & static_cast<std::int32_t>(0xFFFFFF00)) + 0x80);
        const Vector3 point{x + cam.x, y + cam.y, range * kBottomTable[j % 80] + low};
        std::int32_t alpha = Ftol((1.0f - std::fabs(cam.z - point.z) * 0.004f) * falpha0);
        if (alpha <= 0) {
            continue;
        }
        const float size = (kBottomTable[(j + 1) % 80] + 1.0f) * 12.0f;
        const float ax = std::fabs(cam.x - point.x);
        const float ay = std::fabs(cam.y - point.y);
        float far = (ax <= ay ? ay : ax) * 0.0078125f;
        if (!(far < 1.0f)) {
            far = 1.0f;
            alpha = Ftol((1.0f - (far - 0.75f) * 4.0f) * static_cast<float>(alpha));
        } else if (far > 0.75f) {
            alpha = Ftol((1.0f - (far - 0.75f) * 4.0f) * static_cast<float>(alpha));
        }
        if (far <= 0.05f) {
            continue;
        }
        if (far < 0.1f) {
            alpha = Ftol((far - 0.05f) * static_cast<float>(alpha) * 20.0f);
        }
        const ScreenPoint s = Calc(calcScreen, point);
        if (!s.ok) {
            continue;
        }
        SkySprite puff = Sprite(SkySprite::Call::Buffered, SkyTexture::CloudMasked, SkyBlend::SrcAlphaInvSrcAlpha, s, point,
                                size, size);
        puff.red = static_cast<std::uint8_t>(rawR);
        puff.green = static_cast<std::uint8_t>(rawG);
        puff.blue = static_cast<std::uint8_t>(rawB);
        puff.intensity = 0x100;
        puff.recipZ = 1.0f / s.z;
        puff.alpha = static_cast<std::uint8_t>(alpha);
        sprites.push_back(puff);
    }
}

// --- The volumetric clouds ----------------------------------------------------------------------------

// 0x7131C0.
void VolumetricClouds::Init() {
    quadNormal = {Vector3{0.f, 1.f, 0.f}, Vector3{0.f, 0.f, 1.f}, Vector3{1.f, 0.f, 0.f}};
    modelX = {-0.5f, 0.5f, -0.5f, 0.5f, 0.5f, -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    modelY = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.5f, 0.5f, -0.5f, 0.5f, -0.5f, -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f, -0.5f};
    modelZ = {0.5f, 0.5f, -0.5f, 0.5f, -0.5f, -0.5f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.5f, 0.5f, -0.5f, 0.5f, -0.5f, -0.5f};
    modelU = {0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f};
    modelV = {0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 0.f, 1.f, 1.f};
    used.fill(false);
    justCreated.fill(false);
}

// 0x715F40.
void VolumetricClouds::Create(const Vector3* posn, const Vector3& cameraPosition, CrtRandom& random) {
    const float scale = static_cast<float>(random.Next()) * kRandUnit * 4.0f + 1.0f;
    const float minSize = 20.0f * scale;
    const float maxSizeXy = scale * 100.0f;
    const float maxSizeZ = 40.0f * scale;
    const auto addSlot = [&](int slot) {
        used[static_cast<std::size_t>(slot)] = true;
        justCreated[static_cast<std::size_t>(slot)] = true;
        // GetRandomNumberInRange(36, 128), inlined: ftol((rand & 0xFFFF) / 32768 * -92), 36 - it.
        const float r = static_cast<float>(random.Next() & 0xFFFF) * kRandIntUnit;
        alpha[static_cast<std::size_t>(slot)] = 0x24 - Ftol(r * -92.0f);
        Vector3& s = size[static_cast<std::size_t>(slot)];
        s.x = static_cast<float>(random.Next()) * kRandUnit * (maxSizeXy - minSize) + minSize;
        s.y = static_cast<float>(random.Next()) * kRandUnit * (maxSizeXy - minSize) + minSize;
        s.z = static_cast<float>(random.Next()) * kRandUnit * (maxSizeZ - minSize) + minSize;
    };
    if (posn) {
        Vector3 local = *posn;
        const std::int32_t spread = Ftol(scale * 3.0f);
        for (int created = 0; created < 5;) {
            int slot = 0;
            while (slot < usedNum && used[static_cast<std::size_t>(slot)]) {
                ++slot;
            }
            if (slot >= usedNum) {
                return;
            }
            addSlot(slot);
            // GetRandomNumberInRange(-spread, spread), inlined: integer offsets.
            const auto offset = [&] {
                const float r = static_cast<float>(random.Next() & 0xFFFF) * kRandIntUnit;
                return Ftol(r * static_cast<float>(spread - (-spread))) + (-spread);
            };
            Vector3& p = position[static_cast<std::size_t>(slot)];
            p.x = static_cast<float>(offset()) + local.x;
            p.y = static_cast<float>(offset()) + local.y;
            p.z = static_cast<float>(offset()) + local.z;
            local = p;
            ++created;
        }
        return;
    }
    const float d = maxDistance;
    const float quarter = maxDistance * 0.25f;
    const float spanXy = d - -d;
    const float spanZ = quarter - -quarter;
    for (int slot = 0; slot < kMax; ++slot) {
        addSlot(slot);
        Vector3& p = position[static_cast<std::size_t>(slot)];
        p.x = static_cast<float>(random.Next()) * kRandUnit * spanXy + -d + cameraPosition.x;
        p.y = static_cast<float>(random.Next()) * kRandUnit * spanXy + -d + cameraPosition.y;
        p.z = static_cast<float>(random.Next()) * kRandUnit * spanZ + -quarter + cameraPosition.z;
    }
}

// 0x716380.
void VolumetricClouds::Render(const VolumetricInputs& in, CrtRandom& random, std::vector<SkyMesh>& meshes) {
    if (!in.canSeeOutsideArea || !in.playerInArea0) {
        return;
    }
    density = 1.0f;
    if (in.fxQuality == 1) {
        density = std::bit_cast<float>(0x3F28F5C3u);   // 0.66
    } else if (in.fxQuality == 0) {
        density = 0.5f;
    }
    usedNum = Ftol(density * 180.0f);
    if (usedNum <= 0) {
        return;
    }
    if (usedNum > kMax) {
        usedNum = kMax;
    }
    // VolumetricCloudsGetMaxDistance (0x713630).
    maxDistance = std::min(in.farClipPlane, 600.0f);
    const Vector3 cam = in.cameraPosition;
    if (heightSwitch) {
        const float delta = in.timeStep * 4.0f;
        if (cam.z < 220.0f) {
            fader = delta + fader;
            if (!(fader < 255.0f)) {
                fader = 255.0f;
                return;
            }
        } else {
            fader = fader - delta;
            if (fader < 0.0f) {
                fader = 0.0f;
            }
        }
    } else {
        fader = 0.0f;
    }

    const bool cameraMoved = cam.x != cameraCoors.x || cam.y != cameraCoors.y || cam.z != cameraCoors.z;
    const bool playerMoved = in.playerCoors.x != playerCoors.x || in.playerCoors.y != playerCoors.y ||
                             in.playerCoors.z != playerCoors.z;
    cameraCoors = cam;
    playerCoors = in.playerCoors;
    if (cameraMoved || playerMoved) {
        const float ahead = maxDistance + 200.0f;
        Vector3 p;
        if (in.playerInVehicle) {
            p = {in.vehicleForward.x * ahead, in.vehicleForward.y * ahead, in.vehicleForward.z * ahead};
            p = {p.x + in.vehiclePosition.x, p.y + in.vehiclePosition.y, p.z + in.vehiclePosition.z};
        } else {
            p = {in.cameraForward.x * ahead, in.cameraForward.y * ahead, in.cameraForward.z * ahead};
            p = {cam.x + p.x, cam.y + p.y, cam.z + p.z};
        }
        p.x = RandomFloat(random, -200.0f, 200.0f) + p.x;
        p.y = RandomFloat(random, -200.0f, 200.0f) + p.y;
        p.z = RandomFloat(random, -50.0f, 50.0f) + p.z;
        Create(&p, cam, random);
    }

    std::uint32_t grey = (static_cast<std::uint32_t>(in.skyTopRed) + in.skyTopGreen + in.skyTopBlue + in.skyBottomRed +
                          in.skyBottomGreen + in.skyBottomBlue) / 6u + 0x40u;
    if (grey > 0xFF) {
        grey = 0xFF;
    }
    const auto c = static_cast<std::uint8_t>(grey);

    SkyMesh mesh;
    mesh.primitive = SkyMesh::Primitive::TriList;
    mesh.texture = SkyTexture::CloudHigh;
    mesh.blend = SkyBlend::SrcAlphaInvSrcAlpha;
    mesh.zTest = true;
    const float fadeStart = maxDistance - 100.0f;
    for (int i = 0; i < usedNum; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (!used[k]) {
            continue;
        }
        Vector3& p = position[k];
        const float dx0 = p.x - cam.x, dy0 = p.y - cam.y, dz0 = p.z - cam.z;
        const float dist = std::sqrt(dz0 * dz0 + dy0 * dy0 + dx0 * dx0);
        p.x = windMoveFactor * in.windDir.x + p.x;
        p.y = in.windDir.y * windMoveFactor + p.y;
        if (!justCreated[k] && !(dist <= maxDistance)) {
            // VolumetricClouds_Delete (0x7135F0).
            used[k] = false;
            justCreated[k] = false;
            continue;
        }
        if (dist < maxDistance || maxDistance + 200.0f < dist) {
            justCreated[k] = false;
        }
        std::int32_t a = alpha[k] - Ftol(fader);
        if (a < 0) {
            a = 0;
        }
        if (!(dist <= fadeStart)) {
            if (a == 0 || !(dist <= maxDistance)) {
                continue;
            }
            const float span = maxDistance - fadeStart;
            std::int32_t byDistance = Ftol((span - (dist - fadeStart)) * static_cast<float>(a) / span);
            if (byDistance < 0) {
                byDistance = 0;
            }
            if (byDistance > a) {
                byDistance = a;
            }
            a = byDistance;
            if (a == 0) {
                continue;
            }
        }
        Vector3 toCloud{p.x - cam.x, p.y - cam.y, p.z - cam.z};
        if (toCloud.x != 0.0f || toCloud.y != 0.0f || toCloud.z != 0.0f) {
            Normalise(toCloud);
        }
        const float fa = static_cast<float>(a);
        std::array<std::uint8_t, 3> quadAlpha{};
        for (int q = 0; q < 3; ++q) {
            const Vector3& n = quadNormal[static_cast<std::size_t>(q)];
            const float dot = n.z * toCloud.z + n.y * toCloud.y + n.x * toCloud.x;
            quadAlpha[static_cast<std::size_t>(q)] = static_cast<std::uint8_t>(Ftol(std::fabs(dot) * fa));
        }
        const Vector3& s = size[k];
        for (int v = 0; v < 18; ++v) {
            const auto m = static_cast<std::size_t>(v);
            SkyVertex vertex;
            vertex.position = {s.x * modelX[m] + p.x, s.y * modelY[m] + p.y, s.z * modelZ[m] + p.z};
            vertex.red = vertex.green = vertex.blue = c;
            vertex.alpha = quadAlpha[static_cast<std::size_t>(v / 6)];
            vertex.u = modelU[m];
            vertex.v = modelV[m];
            mesh.indices.push_back(static_cast<std::uint16_t>(mesh.vertices.size()));
            mesh.vertices.push_back(vertex);
        }
    }
    if (!mesh.vertices.empty()) {
        meshes.push_back(std::move(mesh));
    }
}

// --- CWaterLevel::FindNearestWaterAndItsFlow -------------------------------------------------------------

// 0x6E9D70: the quads' corners are 0 (min x, min y), 1 (max x) and 2 (max y).
NearestWater FindNearestWater(const WaterLevel& water, float x, float y) {
    NearestWater out;
    if (!(-3000.0f <= x && x < 3000.0f && -3000.0f <= y && y < 3000.0f)) {
        return out;
    }
    const auto vertices = water.Vertices();
    float best = 1e+07f;
    float level = 0.0f;
    for (const WaterQuad& quad : water.Quads()) {
        const WaterVertex& v0 = vertices[quad.vertices[0]];
        const WaterVertex& v1 = vertices[quad.vertices[1]];
        const WaterVertex& v2 = vertices[quad.vertices[2]];
        const WaterVertex& v3 = vertices[quad.vertices[3]];
        const auto x0 = static_cast<float>(v0.x), y0 = static_cast<float>(v0.y);
        float dx = 0.0f;
        if (x0 <= x) {
            const auto x1 = static_cast<float>(v1.x);
            dx = x <= x1 ? 0.0f : x - x1;
        } else {
            dx = x0 - x;
        }
        float dy = 0.0f;
        if (y0 <= y) {
            const auto y2 = static_cast<float>(v2.y);
            dy = y <= y2 ? 0.0f : y - y2;
        } else {
            dy = y0 - y;
        }
        const float distance = std::sqrt(dx * dx + dy * dy);
        const auto waves = [](const WaterVertex& v) { return v.parameters.bigWaves != 0.0f || v.parameters.smallWaves != 0.0f; };
        if (distance < best && (waves(v0) || waves(v1) || waves(v2) || waves(v3))) {
            best = distance;
            level = v0.parameters.z;
        }
    }
    out.distance = best;
    out.level = level;
    return out;
}

// --- CBirds --------------------------------------------------------------------------------------------

namespace {

constexpr std::array<float, 6> kCreationX = {0.0f, -1.0f, 2.0f, -3.0f, 1.0f, -2.0f};   // 0x8D5250
constexpr std::array<float, 6> kCreationY = {0.0f, -1.0f, -2.0f, 1.0f, 1.0f, -2.0f};   // 0x8D5268
constexpr std::array<float, 6> kCreationZ = {0.0f, 0.5f, 1.0f, 0.7f, 2.0f, 1.2f};      // 0x8D5280
constexpr std::array<float, 8> kRenderV = {0.5f, 0.5f, 0.75f, 0.75f, 1.0f, 1.0f, 1.0f, 0.5f};   // 0x8D5298
constexpr std::array<float, 8> kRenderU = {0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.5f};     // 0x8D52B8
constexpr std::array<float, 8> kRenderY = {0.25f, -0.25f, 0.25f, -0.25f, 0.0f, -0.25f, -0.35f, -0.35f}; // 0x8D52D8
constexpr std::array<std::uint16_t, 30> kRenderIndices = {0, 3, 1, 0, 2, 3, 2, 4, 5, 2, 5, 3, 0, 1, 3,
                                                          0, 3, 2, 2, 5, 4, 2, 3, 5, 0, 6, 7, 0, 7, 6};  // 0x8D52F8

float BiomeDistance(std::int32_t biome) { return biome == 0 ? 45.0f : biome == 1 ? 80.0f : 40.0f; }

}  // namespace

// 0x711EC0.
void Birds::Init() {
    for (Bird& b : birds) {
        b.created = false;
    }
    numberOfBirds = 0;
    hasBirdBeenShot = false;
}

// 0x711EF0.
void Birds::CreateNumberOfBirds(Vector3 start, Vector3 target, std::int32_t count, std::int32_t biome, bool checkObstacles,
                                const BirdsInputs& in, CrtRandom& random) {
    const float maxDistance = BiomeDistance(biome);
    for (std::int32_t i = 0; i < count; ++i) {
        int slot = 0;
        while (slot < kMax && birds[static_cast<std::size_t>(slot)].created) {
            ++slot;
        }
        if (slot >= kMax) {
            continue;
        }
        Bird& bird = birds[static_cast<std::size_t>(slot)];
        bird.position = start;
        Vector3 dir{target.x - bird.position.x, target.y - bird.position.y, target.z - bird.position.z};
        Normalise(dir);
        // The target is overwritten with the obstacle test's end point.
        const float zReach = dir.z * maxDistance;
        target.x = dir.x * maxDistance * 2.4000000953674316f + bird.position.x;
        target.y = dir.y * maxDistance * 2.4000000953674316f + bird.position.y;
        target.z = zReach * 2.4000000953674316f + bird.position.z;
        if (checkObstacles && in.lineOfSightClear && !in.lineOfSightClear(bird.position, target)) {
            continue;
        }
        const std::int32_t r = random.Next() % 31;
        const auto angle = static_cast<float>(std::atan2(static_cast<double>(dir.x), static_cast<double>(dir.y)));
        bird.maxBirdDistance = maxDistance;
        bird.created = true;
        bird.mode = 1;
        bird.updateAfterMs = 0;
        bird.mustDoCurves = false;
        const std::uint32_t still = static_cast<std::uint32_t>(r * -12 + 1000);
        bird.wingStillness = still;
        bird.angle = angle;
        bird.position.x = kCreationX[static_cast<std::size_t>(i)] + bird.position.x;
        bird.position.y = kCreationY[static_cast<std::size_t>(i)] + bird.position.y;
        bird.position.z = kCreationZ[static_cast<std::size_t>(i)] + bird.position.z;
        float speed = 0.0f;
        if (biome == 0) {
            speed = static_cast<float>(r) * 0.019999999552965164f + 4.0f;
            const auto body = static_cast<std::uint8_t>((random.Next() & 0x3F) + 0x50);
            bird.bodyRed = bird.bodyGreen = bird.bodyBlue = body;
            const auto wings = static_cast<std::uint8_t>((random.Next() & 0x3F) + 0xB4);
            bird.wingsRed = bird.wingsGreen = bird.wingsBlue = wings;
            bird.size = static_cast<float>(random.Next()) * kRandUnit * 0.40000003576278687f + 0.8f;
        } else if (biome == 1) {
            bird.bodyRed = 30;
            bird.bodyGreen = 15;
            bird.bodyBlue = 10;
            bird.wingsRed = 80;
            bird.wingsGreen = 15;
            bird.wingsBlue = 10;
            speed = static_cast<float>(r) * 0.019999999552965164f + 3.0f;
            bird.size = static_cast<float>(random.Next()) * kRandUnit * 0.5f + 2.0f;
            bird.wingStillness = static_cast<std::uint32_t>((0x7D - r) * 12);
            if (random.Next() & 4) {
                bird.wingStillness = 1000000;
            }
            if (random.Next() & 8) {
                bird.mustDoCurves = true;
            }
        } else if (biome == 2) {
            speed = static_cast<float>(r) * 0.019999999552965164f + 5.0f;
            const auto body = static_cast<std::uint8_t>((random.Next() & 0x7F) + 0x80);
            bird.bodyRed = bird.bodyGreen = bird.bodyBlue = body;
            const auto wings = static_cast<std::uint8_t>((random.Next() & 0x7F) + 0x80);
            bird.wingsRed = bird.wingsGreen = bird.wingsBlue = wings;
            bird.wingStillness = static_cast<std::uint32_t>(r * -6 + 500);
            bird.size = static_cast<float>(random.Next()) * kRandUnit * 0.10000002384185791f + 0.5f;
        }
        if (biome == 0 || biome == 1 || biome == 2) {
            bird.targetVelocity = {dir.x * speed, dir.y * speed, dir.z * speed};
            bird.currentVelocity = bird.targetVelocity;
        }
        ++numberOfBirds;
    }
}

// 0x712330.
void Birds::Update(const BirdsInputs& in, CrtRandom& random) {
    const Vector3 cam = in.cameraPosition;
    if (in.currArea == 0 && static_cast<std::int32_t>(numberOfBirds) < 6 && in.hours < 22 && in.hours > 5 &&
        (in.frameCounter & 0x1FF) == 6) {
        std::int32_t count = RandomInt(random, 1, 7 - static_cast<std::int32_t>(numberOfBirds));
        std::int32_t biome = 0;
        if (30.0f <= in.distanceToWater) {
            if (in.weatherRegion == WeatherRegion::Desert) {
                biome = 1;
                const std::int32_t left = 3 - static_cast<std::int32_t>(numberOfBirds);
                if (left <= count) {
                    count = left;
                }
            } else {
                biome = 2;
            }
        }
        if (count > 0) {
            random.Next();
            random.Next();
            float height = 0.0f;
            float distance = 0.0f;
            if (biome == 0) {
                height = RandomFloat(random, 4.0f, 13.0f);
                distance = 45.0f;
            } else if (biome == 1) {
                height = RandomFloat(random, 15.0f, 25.0f);
                distance = 80.0f;
            } else {
                height = RandomFloat(random, 2.0f, 10.0f);
                distance = 40.0f;
            }
            const float z = height + cam.z;
            if (5.0f < z) {
                double angle = 0.0;
                if ((random.Next() & 1) == 0) {
                    Vector3 f{in.cameraForward.x, in.cameraForward.y, 0.0f};
                    if (f.x == 0.0f) {
                        f.x = 0.01f;
                    }
                    Normalise(f);
                    const std::int32_t r = random.Next();
                    const double heading = std::atan2(static_cast<double>(f.x), static_cast<double>(f.y));
                    const float spread = static_cast<float>(static_cast<std::int32_t>((r & 0xFF) - 0x80)) * 0.00390625f;
                    angle = static_cast<double>(static_cast<float>(heading + static_cast<double>(spread)));
                } else {
                    angle = static_cast<double>(static_cast<float>(random.Next() & 0xFF) * 0.024531250819563866f);
                }
                const float x = Mul(std::sin(angle), distance) + cam.x;
                const float y = Mul(std::cos(angle), distance) + cam.y;
                float level = 0.0f;
                const bool water = in.waterLevel && in.waterLevel(x, y, z, level);
                if (!water || level + 4.0f < z) {
                    Vector3 f{in.cameraForward.x, in.cameraForward.y, 0.0f};
                    Normalise(f);
                    const Vector3 target{f.x * 8.0f + cam.x, cam.y + f.y * 8.0f, z};
                    CreateNumberOfBirds({x, y, z}, target, count, biome, true, in, random);
                }
            }
        }
    }

    Bird& checked = birds[in.frameCounter % 6u];
    if (checked.created) {
        const float dx = checked.position.x - cam.x, dy = checked.position.y - cam.y;
        if (checked.maxBirdDistance * checked.maxBirdDistance < dy * dy + dx * dx) {
            --numberOfBirds;
            checked.created = false;
        }
    }

    for (Bird& b : birds) {
        if (!b.created || b.mode != 1 || !(b.updateAfterMs < in.timeInMilliseconds)) {
            continue;
        }
        if (b.mustDoCurves) {
            const float x = b.targetVelocity.x;
            const double a = static_cast<double>(in.timeStep * 0.0020000000949949026f);
            const double s = std::sin(a), c = std::cos(a);
            b.targetVelocity.x = Mul(s, b.targetVelocity.y) + Mul(c, x);
            b.targetVelocity.y = Mul(c, b.targetVelocity.y) - Mul(s, x);
        }
        const float t = in.timeStep * 0.019999999552965164f;
        float f = 0.5f * t;
        if (1.0f < 0.5f * t) {
            f = 1.0f;
        }
        const float keep = 1.0f - f;
        b.currentVelocity.x = keep * b.currentVelocity.x + b.targetVelocity.x * f;
        b.currentVelocity.y = keep * b.currentVelocity.y + b.targetVelocity.y * f;
        b.currentVelocity.z = keep * b.currentVelocity.z + b.targetVelocity.z * f;
        b.position.x = t * b.currentVelocity.x + b.position.x;
        b.position.y = t * b.currentVelocity.y + b.position.y;
        b.position.z = t * b.currentVelocity.z + b.position.z;
        b.angle = static_cast<float>(std::atan2(static_cast<double>(b.targetVelocity.x), static_cast<double>(b.targetVelocity.y)));
    }
}

// 0x712810.
void Birds::Render(const BirdsInputs& in, const coronas::CalcScreenCoorsFn& calcScreen, std::vector<SkyMesh>& meshes,
                   std::vector<std::int32_t>* birdOf) const {
    if (numberOfBirds == 0) {
        return;
    }
    SkyMesh mesh;
    mesh.primitive = SkyMesh::Primitive::TriList;
    mesh.texture = SkyTexture::CloudMasked;
    mesh.blend = SkyBlend::SrcAlphaInvSrcAlpha;
    mesh.zTest = true;
    std::uint32_t offset = 0;
    for (int index = 0; index < kMax; ++index, offset += 100) {
        const Bird& b = birds[static_cast<std::size_t>(index)];
        if (!b.created) {
            continue;
        }
        Vector3 at = b.position;
        const bool drawn = b.mode == 1 || b.mode == 2;
        const std::uint32_t still = b.wingStillness;
        const float stillF = static_cast<float>(still);
        if (drawn) {
            const std::uint32_t frac = (in.timeInMilliseconds + offset) % still;
            const float phase = 6.28000020980835f / stillF * static_cast<float>(frac);
            at.z = Mul(std::sin(static_cast<double>(phase)), 0.1f) + at.z;
        }
        const ScreenPoint s = calcScreen(at);
        if (!s.ok || !drawn) {
            continue;
        }
        const double c = std::cos(static_cast<double>(b.angle));
        const double sn = std::sin(static_cast<double>(b.angle));
        const Vector3 right{Mul(c, b.size), -Mul(sn, b.size), 0.0f};
        const Vector3 forward{Mul(sn, b.size), Mul(c, b.size), 0.0f};
        const Vector3 up{0.0f, 0.0f, b.size};
        const auto base = static_cast<std::uint16_t>(mesh.vertices.size());
        for (const std::uint16_t k : kRenderIndices) {
            mesh.indices.push_back(static_cast<std::uint16_t>(base + k));
        }
        for (const std::uint16_t k : kRenderIndices) {
            mesh.indices.push_back(static_cast<std::uint16_t>(base + k + 8));
        }
        const float k6 = 6.28000020980835f / stillF;
        const std::uint32_t frac1 = (still / 6u + offset + in.timeInMilliseconds) % still;
        const std::uint32_t frac2 = (offset + in.timeInMilliseconds) % still;
        const double s1 = std::sin(static_cast<double>(static_cast<float>(frac1) * k6));
        const double s2 = std::sin(static_cast<double>(static_cast<float>(frac2) * k6));
        const float bigger = 1.0f <= b.size ? b.size : 1.0f;
        // The first sine is stored as a float before the division (0x712A16), the second is not.
        const float q1 = static_cast<float>(-s1) / bigger;
        const float q2 = static_cast<float>(-s2 / static_cast<double>(bigger));
        const float x1 = Mul(std::cos(static_cast<double>(q1)), 0.5f);
        const float z1 = Mul(std::sin(static_cast<double>(q1)), 0.5f);
        const float x2 = Mul(std::cos(static_cast<double>(q2)), 0.5f);
        const float z2 = Mul(std::sin(static_cast<double>(q2)), 0.5f);
        std::uint8_t alpha = 255;
        {
            const float dz = b.position.z - in.cameraPosition.z;
            const float dy = b.position.y - in.cameraPosition.y;
            const float dx = b.position.x - in.cameraPosition.x;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float near = b.maxBirdDistance * 0.7f;
            if (near < dist) {
                float t = 1.0f - (dist - near) / (b.maxBirdDistance * 0.3f);
                if (!(0.0f < t)) {
                    t = 0.0f;
                }
                alpha = static_cast<std::uint8_t>(Ftol(t * 255.0f));
            }
        }
        std::array<SkyVertex, 16> v{};
        for (int k = 0; k < 8; ++k) {
            float px = 0.0f, pz = 0.0f;
            std::uint8_t r = b.bodyRed, g = b.bodyGreen, bl = b.bodyBlue;
            switch (k) {
            case 2:
            case 3:
                px = x1;
                pz = z1;
                break;
            case 4:
            case 5:
                px = x2 + x1;
                pz = z2 + z1;
                r = b.wingsRed;
                g = b.wingsGreen;
                bl = b.wingsBlue;
                break;
            case 6:
                px = 0.1f;
                break;
            default:
                break;
            }
            const float py = kRenderY[static_cast<std::size_t>(k)];
            // CMatrix * CVector (0x59C890), in its order of additions.
            const auto transform = [&](float lx) {
                return Vector3{up.x * pz + forward.x * py + right.x * lx + at.x, up.y * pz + right.y * lx + forward.y * py + at.y,
                               up.z * pz + right.z * lx + forward.z * py + at.z};
            };
            SkyVertex& a = v[static_cast<std::size_t>(k)];
            a.position = transform(px);
            a.red = r;
            a.green = g;
            a.blue = bl;
            a.alpha = alpha;
            a.u = kRenderU[static_cast<std::size_t>(k)];
            a.v = kRenderV[static_cast<std::size_t>(k)];
            SkyVertex& m = v[static_cast<std::size_t>(k + 8)];
            m.position = transform(-px);
            m.red = static_cast<std::uint8_t>(Ftol(static_cast<float>(r) * 0.8f));
            m.green = static_cast<std::uint8_t>(Ftol(static_cast<float>(g) * 0.8f));
            m.blue = static_cast<std::uint8_t>(Ftol(static_cast<float>(bl) * 0.8f));
            m.alpha = alpha;
            m.u = a.u;
            m.v = a.v;
        }
        for (const SkyVertex& x : v) {
            mesh.vertices.push_back(x);
            if (birdOf) {
                birdOf->push_back(index);
            }
        }
    }
    if (!mesh.vertices.empty()) {
        meshes.push_back(std::move(mesh));
    }
}

// 0x712E40.
void Birds::HandleGunShot(const Vector3& a, const Vector3& b) {
    for (Bird& bird : birds) {
        if (!bird.created) {
            continue;
        }
        ColSphere sphere;
        sphere.centre = bird.position;
        sphere.radius = 0.5f;
        if (TestLineSphere(LineSegment{a, b}, sphere)) {
            birdShotAt = bird.position;
            --numberOfBirds;
            hasBirdBeenShot = true;
            bird.created = false;
        }
    }
}

}

namespace sa::exe_tables {

bool LoadCloudTables(ExeReader& reader) {
    using sky::CloudTables;
    CloudTables tables;
    const auto floats = [&](auto& out, std::uint32_t address) {
        for (std::uint32_t i = 0; i < out.size(); ++i) out[i] = reader.F32(address + 4 * i);
    };
    const auto bytes = [&](auto& out, std::uint32_t address) {
        for (std::uint32_t i = 0; i < out.size(); ++i) out[i] = reader.U8(address + i);
    };
    floats(tables.bottom, 0x8D5658);
    floats(tables.puffX, 0x8D5818);
    floats(tables.puffY, 0x8D57A0);
    floats(tables.starY, 0x8D55EC);
    floats(tables.starZ, 0x8D5610);
    floats(tables.starSize, 0x8D5634);
    floats(tables.lowX, 0x8D5394);
    floats(tables.lowY, 0x8D53C4);
    floats(tables.lowZ, 0x8D53F4);
    bytes(tables.rainbowRed, 0x8D5370);
    bytes(tables.rainbowGreen, 0x8D5378);
    bytes(tables.rainbowBlue, 0x8D5380);
    // The heights are fractions and the puffs offsets inside a 256-unit tile.
    for (float value : tables.bottom) {
        if (!(value >= 0.0f && value < 1.0f)) return false;
    }
    for (std::size_t i = 0; i < tables.puffX.size(); ++i) {
        if (!(tables.puffX[i] >= 0.0f && tables.puffX[i] < 256.0f && tables.puffY[i] >= 0.0f && tables.puffY[i] < 256.0f)) {
            return false;
        }
    }
    if (!reader.Ok()) return false;
    sky::gClouds = tables;
    return true;
}

}
