#include "WeatherFx.h"

#include <bit>
#include <cmath>

// Ported from gta_sa.exe 1.0 US (docs/notes/weather-fx.ru.md). gta-reversed (pinned
// _refs/gta-reversed-pinned) served as a name map; where it reads differently the
// executable's instructions were followed and the note lists the differences.

namespace sa::weatherfx {

namespace {

float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

// 1 / 32767 as the executable stores it (0x858C7C), the factor of rand() * k.
const float kRandUnit = B(0x38000100u);
// 1 / 32768 (0x858B14), the factor of CGeneral::GetRandomNumberInRange(int, int).
const float kRandIntUnit = B(0x38000000u);

float RandUnit(CrtRandom& random) { return static_cast<float>(random.Next()) * kRandUnit; }

// CVector::Magnitude (0x4082C0): sqrt((x * x + y * y) + z * z).
float Magnitude(float x, float y, float z) { return std::sqrt(x * x + y * y + z * z); }

}

std::int32_t RandomInt(CrtRandom& random, std::int32_t min, std::int32_t max) {
    const float r = static_cast<float>(random.Next() & 0xFFFF) * kRandIntUnit;
    return Ftol(r * static_cast<float>(max - min)) + min;
}

// --- RenderRainStreaks --------------------------------------------------------------------------

// 0x72AF70.
void RainStreaks::Render(const RainStreakInputs& in, CrtRandom& random, std::vector<LineVertex>& out) {
    if (in.codePaused) {
        return;
    }
    // 0x72AF80: ftol((64 - fogReduction) * ftol(rain * 110) / 64) (the executable truncates the
    // rain term before the multiplication).
    const float rainTerm = static_cast<float>(Ftol(in.rain * 110.0f));
    const std::int32_t target = Ftol((64.0f - static_cast<float>(in.fogReduction)) * rainTerm * 0.015625f);
    std::int32_t current = static_cast<std::int32_t>(currentStrength);
    if (current < target) {
        ++current;
    }
    if (current > target) {
        --current;
    }
    if (current < 0) {
        current = 0;
    }
    currentStrength = static_cast<std::uint32_t>(current);
    if (current == 0 || in.camNoRain || in.playerNoRain || in.underWaterness > 0.0f || in.currArea != 0 ||
        !(in.cameraPosition.z <= 900.0f)) {
        return;
    }

    if (!allocated) {
        // 0x72B056: four new arrays, positions zero, strength 0.6 of the current.
        allocated = true;
        for (int i = 0; i < kCount; ++i) {
            x[i] = 0;
            y[i] = 0;
            z[i] = 0;
            strength[i] = static_cast<std::uint8_t>(Ftol(static_cast<float>(current) * 0.6f));
        }
    }

    const Vector3& cam = in.cameraPosition;
    for (int i = 0; i < kCount; ++i) {
        // 0x72B110: a streak with no strength, under z = 0 or more than 8 m away starts again.
        const float dx = static_cast<float>(x[i]) - cam.x;
        const float dy = static_cast<float>(y[i]) - cam.y;
        const float fz = static_cast<float>(z[i]);
        const float dz = fz - cam.z;
        bool reset = strength[i] == 0 || !(fz > 0.0f);
        if (!reset) {
            reset = !(Magnitude(dx, dy, dz) <= 8.0f);
        }
        if (reset) {
            x[i] = Ftol(RandUnit(random) * 5.0f + in.cameraForward.x * 6.0f + cam.x - 2.5f);
            y[i] = Ftol(RandUnit(random) * 5.0f + in.cameraForward.y * 6.0f + cam.y - 2.5f);
            z[i] = Ftol(RandUnit(random) * 5.0f + in.cameraForward.z * 6.0f + cam.z - 2.5f);
            strength[i] = static_cast<std::uint8_t>(Ftol(static_cast<float>(currentStrength) * 0.6f));
        }

        // 0x72B29D: the far end moves against the wind; the even streaks also scale with the rain.
        float windX, windY, windZ;
        if ((i & 1) != 0) {
            windX = in.windDir.x * in.wind * 0.1f;
            windY = in.windDir.y * in.wind * 0.1f;
            windZ = in.windDir.z * in.wind * 0.1f;
        } else {
            windX = in.windDir.x * in.wind * in.rain * 0.1f;
            windY = in.windDir.y * in.wind * in.rain * 0.1f;
            windZ = in.windDir.z * in.wind * in.rain * 0.1f;
        }
        const float tailX = static_cast<float>(x[i]) - windX;
        const float tailY = static_cast<float>(y[i]) - windY;
        const float tailZ = static_cast<float>(z[i]) - windZ;

        const float drop = RandUnit(random);
        const float ox = RandUnit(random) * 0.4f - 0.2f;
        const float oy = RandUnit(random) * 0.4f - 0.2f;
        const float oz = RandUnit(random) * 0.2f - 0.1f;

        LineVertex head;
        head.position = {static_cast<float>(x[i]) + ox, static_cast<float>(y[i]) + oy, static_cast<float>(z[i]) + oz};
        head.red = 210;
        head.green = 210;
        head.blue = 230;
        head.alpha = strength[i];
        LineVertex tail = head;
        tail.position = {ox + tailX, oy + tailY, drop * 0.4f + 0.1f + oz + tailZ};
        // 0x72B455: strength << 23 | 0xD2D2E6 gives the second vertex half the alpha.
        tail.alpha = static_cast<std::uint8_t>(strength[i] >> 1);
        out.push_back(head);
        out.push_back(tail);

        // 0x72B4BA: the streak falls and fades.
        z[i] = Ftol(static_cast<float>(z[i]) - (RandUnit(random) * 0.09f + 0.01f));
        const std::int32_t fade = RandomInt(random, 2, 5);
        strength[i] = static_cast<std::int32_t>(strength[i]) > fade ? static_cast<std::uint8_t>(strength[i] - fade) : 0;
    }
}

// --- AddRain, AddSandStormParticles -------------------------------------------------------------

namespace {

fx::ParticleMult Mult(float r, float g, float b, float a, float size, float rotation, float life) {
    fx::ParticleMult m;
    m.colour = {r, g, b, a};
    m.size = size;
    m.rotation = rotation;
    m.life = life;
    return m;
}

vehfx::Particle Sand2(const Vector3& position, const Vector3& velocity, const fx::ParticleMult& mult) {
    vehfx::Particle p;
    p.system = vehfx::StaticSystem::Sand2;
    p.position = position;
    p.velocity = velocity;
    p.mult = mult;
    p.rotZ = -1.0f;
    p.brightness = B(0x3F99999Au); // 1.2
    p.lightMult = B(0x3F19999Au);  // 0.6
    return p;
}

// The particle position of AddSandStormParticles and the rain haze: ten metres ahead of the
// camera (the camera matrix forward) and a random box -20..20, -20..20, -2..5.
Vector3 AheadOfCamera(const RainInputs& in, CrtRandom& random) {
    Vector3 p;
    p.x = in.cameraForward.x * 10.0f + in.cameraPosition.x;
    p.y = in.cameraForward.y * 10.0f + in.cameraPosition.y;
    p.z = in.cameraPosition.z;
    p.x = RandUnit(random) * 40.0f + p.x - 20.0f;
    p.y = RandUnit(random) * 40.0f + p.y - 20.0f;
    p.z = RandUnit(random) * 7.0f + p.z - 2.0f;
    return p;
}

}

// 0x72A820.
void Rain::AddSandStormParticles(const RainInputs& in, CrtRandom& random, std::vector<vehfx::Particle>& out) {
    const fx::ParticleMult mult = Mult(B(0x3F2B851Fu), B(0x3F266666u), B(0x3F0CCCCDu), 0.25f, 1.0f, 0.0f, B(0x3E4CCCCDu));
    const Vector3 position = AheadOfCamera(in, random);
    out.push_back(Sand2(position, {in.windDir.x * 25.0f, in.windDir.y * 25.0f, in.windDir.z * 25.0f}, mult));
}

// 0x72A9A0.
void Rain::Add(const RainInputs& in, CrtRandom& random, std::vector<vehfx::Particle>& out) {
    if (in.camNoRain || in.playerNoRain || in.underWaterness > 0.0f || in.currArea != 0) {
        return;
    }
    if (in.playerExists && in.playerAreaCode != 0) {
        return;
    }
    if (!(in.cameraPosition.z <= 900.0f)) {
        return;
    }
    if (in.lookingLRBFirstPerson && in.playerVehicleHasRoof) {
        return;
    }

    // 0x72AA5B: StreamAfterRainTimer counts frames after the rain stops.
    if (in.rain > 0.0f) {
        rainedRecently = 1;
        streamAfterRainTimer = 800;
    } else if (rainedRecently != 0) {
        if (streamAfterRainTimer > 0) {
            --streamAfterRainTimer;
        } else {
            rainedRecently = 0;
            streamAfterRainTimer = 800;
        }
    }

    // 0x72AAA8.
    if (in.wind > B(0x3F8147AEu) && !in.camNoRain && !in.playerNoRain && in.underWaterness <= 0.0f) {
        AddSandStormParticles(in, random, out);
    }

    if (!(in.rain > 0.1f) && hazeAlpha == 0.0f) {
        return;
    }

    // 0x72AB0F.
    const std::int32_t spots = Ftol(in.rain * 5.0f);
    float radius = in.rain * 10.0f;
    if (40.0f > radius) {
        radius = 40.0f;
    }
    const std::int32_t splashes = 15 - Ftol(in.rain * -2.0f);
    if (spots > 0) {
        radius = radius * 0.5f;
        for (std::int32_t s = 0; s < spots; ++s) {
            const fx::ParticleMult mult = Mult(1.0f, 1.0f, 1.0f, 0.25f, B(0x3CA3D70Au), 0.0f, B(0x3CF5C28Fu));
            // CGeneral::GetRandomNumberInRange(0.0f, radius) (0x41BD90).
            const float distance = RandUnit(random) * (radius - 0.0f) + 0.0f;
            const int rnd = random.Next();
            float angle;
            if ((rnd & 1) != 0) {
                angle = static_cast<float>(random.Next() & 0xFF) * B(0x3CC8F5C3u);
            } else {
                angle = static_cast<float>((rnd & 0xFF) - 0x80) * B(0x3BCCCCCDu) + in.cameraOrientation;
            }
            // fsin / fcos of the x87 register, then a single precision product.
            const float spotX = static_cast<float>(std::sin(static_cast<double>(angle)) * distance) + in.cameraPosition.x;
            const float spotY = static_cast<float>(std::cos(static_cast<double>(angle)) * distance) + in.cameraPosition.y;
            // 0x72AC5B: the line runs from z = 40 down to z = -40 in world space.
            float hitZ = 0.0f;
            if (!in.verticalLine || !in.verticalLine({spotX, spotY, 40.0f}, -40.0f, hitZ)) {
                continue;
            }
            const float z = hitZ + 0.1f;
            for (std::int32_t k = 0; k < splashes; ++k) {
                Vector3 p{spotX, spotY, z};
                p.x = RandUnit(random) * 30.0f + p.x - 15.0f;
                p.y = RandUnit(random) * 30.0f + p.y - 15.0f;
                random.Next(); // the z of CVector::Random(0, 0), tested and dropped (0x72AD26)
                vehfx::Particle splash;
                splash.system = vehfx::StaticSystem::Splash;
                splash.position = p;
                splash.mult = mult;
                splash.rotZ = -1.0f;
                splash.brightness = B(0x3F99999Au);
                splash.lightMult = B(0x3F19999Au);
                out.push_back(splash);
            }
        }
    }

    // 0x72AD6E: the haze alpha moves 0.0025 a frame towards Rain * 0.2 (up, then back down when
    // it overshoots), clamped to 0..1.
    float alpha = hazeAlpha;
    const float target = in.rain * 0.2f;
    if (alpha < target) {
        alpha = alpha + B(0x3B23D70Au);
    }
    if (alpha > target) {
        alpha = alpha - B(0x3B23D70Au);
    }
    if (0.0f > alpha) {
        alpha = 0.0f;
    }
    alpha = alpha * 1.0f; // RAIN_HAZE_ALPHA_MULT (0x8D5FF0)
    hazeAlpha = 1.0f < alpha ? 1.0f : alpha;

    const fx::ParticleMult mult = Mult(B(0x3F666666u), B(0x3F666666u), 1.0f, hazeAlpha, 1.0f, 0.0f, B(0x3E4CCCCDu));
    const Vector3 position = AheadOfCamera(in, random);
    out.push_back(Sand2(position, {in.windDir.x * 15.0f, in.windDir.y * 15.0f, in.windDir.z * 15.0f}, mult));
}

// --- Rain grain ----------------------------------------------------------------------------------

// 0x704FBB.
std::int32_t RainGrain::Render(const RainGrainInputs& in) {
    if (!rainEnable && counter == 0) {
        return -1;
    }
    const float target = in.rain * 128.0f;
    if (static_cast<float>(counter) < target) {
        ++counter;
    }
    if (target < static_cast<float>(counter)) {
        --counter;
    }
    if (counter < 0) {
        counter = 0;
    }
    if (in.camNoRain || in.playerNoRain || !(in.underWaterness <= 0.0f) || in.currArea != 0 ||
        !(in.cameraZ <= 900.0f)) {
        return -1;
    }
    // (counter + (counter >> 31 & 3)) >> 2: the signed division by 4.
    return counter / 4;
}

// --- Heat haze -----------------------------------------------------------------------------------

// 0x7050A0.
HeatHazeCall SelectHeatHaze(const HeatHazeRenderInputs& in) {
    HeatHazeCall call;
    if (in.scriptHeatHaze) {
        call = {true, 1.0f, false};
    } else if (in.heatHaze <= 0.0f && !in.fxHeatHaze) {
        if (!(in.underWaterness < in.waterFxStartUnderWaterness)) {
            call = {true, 1.0f, false};
        }
    } else if (!(in.underWaterness < in.waterFxStartUnderWaterness)) {
        call = {true, 1.0f, false};
    } else if (in.heatHaze <= 0.0f) {
        call = {true, 1.0f, true};
    } else {
        call = {true, in.heatHazeFxControl, false};
    }
    return call;
}

// 0x701450.
void HeatHaze::Init(std::int32_t width, std::int32_t height, CrtRandom& random) {
    if (type == typeLast) {
        return;
    }
    // SCREEN_WIDTH / 640 and SCREEN_HEIGHT / 448 (0x859520, 0x859524).
    const float unitX = static_cast<float>(width) * B(0x3ACCCCCDu);
    const float unitY = static_cast<float>(height) * B(0x3B124925u);
    switch (type) {
    case 0:
        intensity = 0x50;
        randomShift = 0;
        speedMin = 12;
        speedMax = 18;
        scanSizeX = Ftol(47.0f * unitX);
        scanSizeY = Ftol(unitY * 47.0f);
        renderSizeX = Ftol(unitX * 50.0f);
        renderSizeY = Ftol(unitY * 50.0f);
        break;
    case 1:
        intensity = 0x20;
        randomShift = 0;
        speedMin = 6;
        speedMax = 10;
        scanSizeX = Ftol(unitX * 100.0f);
        scanSizeY = Ftol(52.0f * unitY);
        renderSizeX = scanSizeX;
        renderSizeY = Ftol(unitY * 60.0f);
        break;
    case 2:
        intensity = 0x20;
        randomShift = 0;
        speedMin = 4;
        speedMax = 8;
        scanSizeX = Ftol(70.0f * unitX);
        scanSizeY = Ftol(unitY * 70.0f);
        renderSizeX = Ftol(unitX * 80.0f);
        renderSizeY = Ftol(unitY * 80.0f);
        break;
    case 3:
    case 4:
        randomShift = type == 4 ? 1 : 0;
        intensity = 0x96;
        speedMin = 5;
        speedMax = 8;
        scanSizeX = Ftol(60.0f * unitX);
        scanSizeY = Ftol(unitY * 24.0f);
        renderSizeX = Ftol(unitX * 62.0f);
        renderSizeY = scanSizeY;
        break;
    default:
        break;
    }
    typeLast = type;
    // 0x7016A0: the particles start anywhere on the frame copy.
    for (int i = 0; i < kParticles; ++i) {
        hpX[i] = RandomInt(random, 0, width - scanSizeX);
        hpY[i] = RandomInt(random, 0, height - scanSizeY);
        hpS[i] = RandomInt(random, speedMin, speedMax);
    }
}

// 0x701780.
void HeatHaze::Render(float fxIntensity, std::int32_t width, std::int32_t height, float timeStep, CrtRandom& random,
                      HeatHazeFrame& out) {
    out.quads.clear();
    // 0x7018B1: the intensity clamped to 0..1.
    if (fxIntensity < 0.0f) {
        fxIntensity = 0.0f;
    } else if (!(fxIntensity <= 1.0f)) {
        fxIntensity = 1.0f;
    }
    Init(width, height, random);
    out.alpha = static_cast<std::uint8_t>(Ftol(static_cast<float>(intensity) * fxIntensity));

    const std::int32_t halfX = (renderSizeX - scanSizeX) / 2;
    const std::int32_t halfY = (renderSizeY - scanSizeY) / 2;
    const float fw = static_cast<float>(width);
    const float fh = static_cast<float>(height);
    for (int i = 0; i < kParticles; ++i) {
        std::int32_t sx = hpX[i];
        std::int32_t sy = hpY[i];
        std::int32_t dx = sx - halfX;
        std::int32_t dy = sy - halfY;
        if (randomShift > 0) {
            dx += RandomInt(random, -randomShift, randomShift);
            dy += RandomInt(random, -randomShift, randomShift);
        }
        if (dx < 0) {
            sx += halfX;
            dx = 0;
        }
        if (dx > width - renderSizeX) {
            dx = width - renderSizeX;
            sx -= halfX;
        }
        if (dy < 0) {
            sy += halfY;
            dy = 0;
        }
        if (dy > height - renderSizeY) {
            dy = height - renderSizeY;
            sy -= halfY;
        }
        HeatHazeQuad q;
        q.x0 = static_cast<float>(dx);
        q.y0 = static_cast<float>(dy);
        q.x1 = static_cast<float>(dx + renderSizeX);
        q.y1 = static_cast<float>(dy + renderSizeY);
        q.u0 = static_cast<float>(sx) / fw;
        q.v0 = static_cast<float>(sy) / fh;
        q.u1 = static_cast<float>(sx + scanSizeX) / fw;
        q.v1 = static_cast<float>(sy + scanSizeY) / fh;
        out.quads.push_back(q);

        // 0x701D61: the particle rises by timeStep / 2 * speed pixels.
        hpY[i] -= Ftol(timeStep * 0.5f * static_cast<float>(hpS[i]));
        if (hpY[i] < 0) {
            hpX[i] = RandomInt(random, 0, width - scanSizeX);
            hpY[i] = height - scanSizeY;
            hpS[i] = RandomInt(random, speedMin, speedMax);
        }
    }
}

// --- Moving fog ----------------------------------------------------------------------------------

// 0x713660.
void MovingFog::Init() {
    used.fill(false);
    wind = {B(0x3D75C28Fu), B(0x3D75C28Fu), 0.0f};
}

// 0x713760.
void MovingFog::Create(const Vector3& at, CrtRandom& random) {
    int slot = 0;
    while (used[slot]) {
        if (++slot >= kSlots) {
            return;
        }
    }
    float px = RandUnit(random) * 116.0f - 58.0f;
    float py = RandUnit(random) * 116.0f - 58.0f;
    float pz = RandUnit(random) * 10.0f - 5.0f;
    position[slot] = {at.x + px, at.y + py, at.z + pz};
    size[slot] = RandUnit(random) * 6.0f + 4.0f;
    intensity[slot] = 1.0f;
    maxIntensity[slot] = RandUnit(random) * 12.0f + 8.0f;
    speed[slot] = RandUnit(random) * B(0x3F333334u) + 0.5f;
    used[slot] = true;
}

// 0x716B10.
void MovingFog::Update(const MovingFogInputs& in, CrtRandom& random) {
    if (in.foggynessSf == 0.0f) {
        return;
    }
    const Vector3 cam = in.cameraPosition;
    const Vector3 w = wind;
    for (int i = 0; i < kSlots; ++i) {
        const float dx = position[i].x - cam.x;
        const float dy = position[i].y - cam.y;
        const float dz = position[i].z - cam.z;
        if (!used[i]) {
            Create(cam, random);
            continue;
        }
        position[i].x = w.x * speed[i] + position[i].x;
        position[i].y = w.y * speed[i] + position[i].y;
        if (std::sqrt(dz * dz + dy * dy + dx * dx) <= 60.0f) {
            intensity[i] = intensity[i] + in.timeStep;
            if (maxIntensity[i] < intensity[i]) {
                intensity[i] = maxIntensity[i];
            }
        } else {
            intensity[i] = intensity[i] - in.timeStep;
            if (intensity[i] <= 0.0f) {
                used[i] = false;
            }
        }
    }
}

// 0x716C90.
void MovingFog::Render(const MovingFogInputs& in, CrtRandom& random, std::vector<FogQuad>& out) {
    if (in.foggynessSf == 0.0f || in.currArea != 0 || in.playerAreaCode != 0) {
        return;
    }
    const float step = in.timeStep * B(0x3B5A740Eu); // 1 / 300
    if (in.camNoRain && in.playerNoRain) {
        fxIntensity = fxIntensity - step;
        if (fxIntensity < 0.0f) {
            fxIntensity = 0.0f;
        }
    } else {
        fxIntensity = fxIntensity + step;
        if (!(fxIntensity <= 1.0f)) {
            fxIntensity = 1.0f;
        }
    }
    if (!(in.underWaterness < in.waterFxStartUnderWaterness)) {
        fxIntensity = 0.0f;
        return;
    }
    if (fxIntensity == 0.0f) {
        return;
    }

    const std::uint32_t red = std::min<std::uint32_t>(in.skyBottomRed + 0x84u, 0xFFu);
    const std::uint32_t green = std::min<std::uint32_t>(in.skyBottomGreen + 0x84u, 0xFFu);
    const std::uint32_t blue = std::min<std::uint32_t>(in.skyBottomBlue + 0x84u, 0xFFu);
    for (int i = 0; i < kSlots; ++i) {
        if (!used[i]) {
            continue;
        }
        const float half = size[i] * 0.5f;
        const Vector3 u{in.cameraUp.x * half, in.cameraUp.y * half, in.cameraUp.z * half};
        const Vector3 r{in.cameraRight.x * half, in.cameraRight.y * half, in.cameraRight.z * half};
        const Vector3& p = position[i];
        FogQuad q;
        q.corners[0] = {r.x + u.x + p.x, r.y + u.y + p.y, r.z + u.z + p.z};
        q.corners[1] = {r.x + p.x - u.x, r.y + p.y - u.y, r.z + p.z - u.z};
        q.corners[2] = {p.x - r.x - u.x, p.y - r.y - u.y, p.z - r.z - u.z};
        q.corners[3] = {p.x - r.x + u.x, p.y - r.y + u.y, p.z - r.z + u.z};
        q.red = static_cast<std::uint8_t>(red);
        q.green = static_cast<std::uint8_t>(green);
        q.blue = static_cast<std::uint8_t>(blue);
        q.alpha = static_cast<std::uint8_t>(Ftol(in.foggynessSf * intensity[i] * fxIntensity));
        out.push_back(q);
    }
    Update(in, random);
}

// --- Corona reflections --------------------------------------------------------------------------

// 0x6FB630.
void RenderReflections(std::array<coronas::Corona, 64>& list, const ReflectionInputs& in,
                       std::vector<ReflectionSprite>& out) {
    if (in.wetRoads <= 0.0f) {
        for (coronas::Corona& c : list) {
            c.hasValidHeightAboveGround = false;
        }
        return;
    }
    for (std::uint32_t slot = 0; slot < list.size(); ++slot) {
        coronas::Corona& c = list[slot];
        if (c.id == 0 || (c.fadedIntensity == 0 && c.intensity == 0) || c.reflectionType == 0) {
            continue;
        }
        const Vector3 position = in.worldPosition ? in.worldPosition(c) : c.position;
        float hitZ = 0.0f;
        if (!c.hasValidHeightAboveGround) {
            if (in.verticalLine && in.verticalLine(position, -1000.0f, hitZ)) {
                c.hasValidHeightAboveGround = true;
                c.heightAboveGround = position.z - hitZ;
            }
        } else if (((in.frameCounter + slot) & 0xF) == 0 && in.verticalLine &&
                   in.verticalLine(position, -1000.0f, hitZ)) {
            c.heightAboveGround = position.z - hitZ;
        }
        if (!c.hasValidHeightAboveGround) {
            continue;
        }
        const float height = c.heightAboveGround;
        if (!(height < 20.0f) || !(position.z - height <= in.cameraPosition.z)) {
            continue;
        }
        const coronas::ScreenPoint screen =
            in.calcScreen ? in.calcScreen({position.x, position.y, position.z - (height + height)}) : coronas::ScreenPoint{};
        if (!screen.ok) {
            continue;
        }
        float distance = c.farClip * 0.75f;
        if (55.0f < distance) {
            distance = 55.0f;
        }
        if (!(screen.z < distance)) {
            continue;
        }
        const float half = distance * 0.5f;
        float factor;
        if (screen.z < half) {
            factor = 1.0f;
        } else {
            factor = 1.0f - (screen.z - half) / half;
            if (1.0f < factor) {
                factor = 1.0f;
            } else if (!(0.0f <= factor)) {
                factor = 0.0f;
            }
        }
        const std::int16_t brightness = static_cast<std::int16_t>(
            Ftol(in.wetRoads * factor * (20.0f - height) * 230.0f * B(0x3D4CCCCDu)));
        ReflectionSprite s;
        s.slot = static_cast<std::int32_t>(slot);
        s.x = screen.x;
        s.y = screen.y;
        s.z = screen.z;
        s.halfWidth = screen.w * c.size * 0.75f;
        const float h = screen.h * c.size;
        s.halfHeight = h + h;
        s.red = static_cast<std::uint8_t>((static_cast<std::int32_t>(c.red) * brightness) >> 8);
        s.green = static_cast<std::uint8_t>((static_cast<std::int32_t>(c.green) * brightness) >> 8);
        s.blue = static_cast<std::uint8_t>((static_cast<std::int32_t>(c.blue) * brightness) >> 8);
        s.intensity = 0x80;
        s.recipZ = 1.0f / in.nearClipPlane;
        out.push_back(s);
    }
}

}
