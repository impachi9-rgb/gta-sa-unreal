// The "Modern" sun (SunLight.h): headless behaviour checks. Not a port of the executable, so there
// is no oracle; the direction comes from sa::stencil::LightDirection, which
// stencil_shadows_executable_comparison checks against the executable.
#include "PedShadows.h"
#include "StencilShadows.h"
#include "SunLight.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace sa;
using namespace sa::sunlight;

namespace {

int failures{};

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

bool Near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance; }

float Length(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

Vector3 Sun(float x, float y, float z) {
    const float l = std::sqrt(x * x + y * y + z * z);
    return {x / l, y / l, z / l};
}

Inputs At(const Vector3& sun, std::int16_t strength = 200) {
    Inputs in;
    in.vectorToSun = sun;
    in.pedShadow = shadows::CalcPedShadowValues(sun);
    in.shadowStrength = strength;
    return in;
}

void StencilDirection() {
    // The default follows the executable's stencil shadows exactly, day and night.
    for (const Vector3 sun : {Sun(0.3f, 0.2f, 0.9f), Sun(-0.9f, 0.1f, 0.2f), Sun(0.5f, -0.5f, -0.7f), Sun(0.0f, 1.0f, 0.05f)}) {
        const Inputs in = At(sun);
        const Light light = Compute(in);
        const Vector3 expected = stencil::LightDirection(in.pedShadow.frontX, in.pedShadow.frontY);
        Check(light.travel.x == expected.x && light.travel.y == expected.y && light.travel.z == expected.z,
              "stencil direction is sa::stencil::LightDirection");
        Check(Near(Length(light.travel), 1.0f), "unit direction");
        Check(light.travel.z < 0.0f, "the light goes down");
        Check(!light.fromSky, "default is not the sky");
        // Away from the sun on the ground: the shadow falls opposite the sun's azimuth.
        Check(light.travel.x * sun.x + light.travel.y * sun.y <= 0.0f, "shadows fall away from the sun");
        // Its angle from the vertical stays between about 34 and 53 degrees: cos 0.6 .. 0.83.
        Check(-light.travel.z >= 0.59f && -light.travel.z <= 0.84f, "stencil elevation bounded");
        Check(Near(light.intensity, 1.0f / -light.travel.z), "intensity normalises a level surface");
    }
}

void SkyDirection() {
    Inputs high = At(Sun(0.2f, 0.1f, 0.95f));
    high.direction = Direction::Sky;
    const Light noon = Compute(high);
    Check(noon.fromSky, "sky: the sun is up");
    Check(Near(noon.travel.x, -high.vectorToSun.x) && Near(noon.travel.y, -high.vectorToSun.y) &&
              Near(noon.travel.z, -high.vectorToSun.z),
          "sky: travels from the sun");
    Check(Near(noon.intensity, 1.0f / high.vectorToSun.z, 1e-4f), "sky: intensity 1 / cos");

    Inputs low = At(Sun(0.98f, 0.0f, 0.1f));
    low.direction = Direction::Sky;
    const Light dusk = Compute(low);
    Check(!dusk.fromSky, "sky: below 10 degrees the stencil direction takes over");
    const Light stencil = Compute(At(low.vectorToSun));
    Check(dusk.travel.x == stencil.travel.x && dusk.travel.z == stencil.travel.z, "sky fallback equals the default");

    Inputs night = At(Sun(0.3f, 0.3f, -0.9f));
    night.direction = Direction::Sky;
    Check(!Compute(night).fromSky, "sky: night uses the stencil direction");
}

void StrengthAndShare() {
    Check(Near(Compute(At(Sun(0, 0, 1), 255)).shadowAmount, 1.0f), "strength 255 -> 1");
    Check(Near(Compute(At(Sun(0, 0, 1), 0)).shadowAmount, 0.0f), "strength 0 -> 0");
    Check(Near(Compute(At(Sun(0, 0, 1), 236)).shadowAmount, 236.0f / 255.0f), "strength 236");
    Check(Near(Compute(At(Sun(0, 0, 1), 400)).shadowAmount, 1.0f), "strength clamped high");
    Check(Near(Compute(At(Sun(0, 0, 1), -3)).shadowAmount, 0.0f), "strength clamped low");
    Inputs in = At(Sun(0, 0, 1));
    Check(Near(Compute(in).share, Inputs::kDefaultShare), "default share");
    in.share = 1.7f;
    Check(Near(Compute(in).share, 1.0f), "share clamped high");
    in.share = -0.2f;
    Check(Near(Compute(in).share, 0.0f), "share clamped low");
}

void SplitKeepsTheExecutableColour() {
    // Emissive C (1 - k) plus BaseColor C k times the light on a level surface in full light
    // (N . L = cos, times the intensity 1 / cos) gives C back.
    for (const Vector3 sun : {Sun(0.3f, 0.2f, 0.9f), Sun(-0.9f, 0.1f, 0.2f), Sun(0.5f, -0.5f, -0.7f)}) {
        const Light light = Compute(At(sun));
        const float c = 0.73f;
        const float lit = c * (1.0f - light.share) + c * light.share * (-light.travel.z) * light.intensity;
        Check(Near(lit, c), "level surface in full light keeps the colour");
        const float shadowed = c * (1.0f - light.share) + c * light.share * (1.0f - light.shadowAmount);
        Check(shadowed < c, "shadow is darker");
    }
}

void ShadowMethod() {
    // Default: the cascades of ADR 0155, as before.
    ShadowRequest request;
    ShadowSetup setup = ChooseShadows(request);
    Check(setup.method == Shadows::Cascades && setup.cascades == 3 && Near(setup.distanceMetres, 120.0f) && !setup.fellBack,
          "default: 3 cascades to 120 m");
    // Ray tracing available but not asked for: still the cascades.
    request.rayTracingAvailable = true;
    setup = ChooseShadows(request);
    Check(setup.method == Shadows::Cascades && !setup.fellBack, "available but not asked: cascades");
    // Asked and available: no shadow maps, the light's shadow reaches the ray tracing culling radius.
    request.rayTraced = true;
    setup = ChooseShadows(request);
    Check(setup.method == Shadows::RayTraced && setup.cascades == 0 && Near(setup.distanceMetres, 300.0f) && !setup.fellBack,
          "ray traced: no cascades, 300 m");
    // Asked on a card or RHI without ray tracing: the cascades, marked as a fallback.
    request.rayTracingAvailable = false;
    setup = ChooseShadows(request);
    Check(setup.method == Shadows::Cascades && setup.cascades == 3 && setup.fellBack, "no ray tracing: falls back to cascades");
    // Clamps.
    request.cascades = 0;
    request.cascadeDistanceMetres = 1.0f;
    setup = ChooseShadows(request);
    Check(setup.cascades == 1 && Near(setup.distanceMetres, 10.0f), "cascades and distance clamped");
    request.rayTracingAvailable = true;
    request.rayTracedDistanceMetres = 1.0e6f;
    setup = ChooseShadows(request);
    Check(Near(setup.distanceMetres, 2000.0f), "ray traced distance clamped");
}

// Bug 350: models the executable casts no shadow onto keep their unlit materials.
void DontCastShadowsOnFlag() {
    Check(ModelTakesSun(0, false), "plain model takes the sun");
    Check(ModelTakesSun(0x4 | 0x200000, false), "draw-last two-sided model without 0x80 takes the sun");
    Check(!ModelTakesSun(0x80, false), "0x80 model keeps unlit");
    Check(!ModelTakesSun(0x4 | 0x80 | 0x8000 | 0x200000, false), "veg_tree3 flags keep unlit");
    Check(ModelTakesSun(0x80, true), "-SaSunShadowsOnAll lights it");
    Check(!ModelTakesSun(0x4 | 0x2000 | 0x8000 | 0x200000, false), "sm_fir_tallgroup flags (tree, no 0x80) keep unlit");
    Check(!ModelTakesSun(0x4 | 0x4000, false), "palm without 0x80 keeps unlit");
    Check(ModelTakesSun(0x1000 | 0x8000 | 0x400000, false), "damageable, flyer and cover bits do not count");
    Check(ModelTakesSun(0x6000, true), "-SaSunShadowsOnAll lights trees too");
}

}  // namespace

int main() {
    ShadowMethod();
    StencilDirection();
    SkyDirection();
    StrengthAndShare();
    SplitKeepsTheExecutableColour();
    DontCastShadowsOnFlag();
    if (failures != 0) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "sun light: ok\n";
    return 0;
}
