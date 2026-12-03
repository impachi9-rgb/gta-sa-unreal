// Ray-traced shadows of local lights (LocalLightShadows.h, ADR 0197): headless behaviour checks.
// Not a port of the executable, so there is no oracle: the input is CPointLights' list, which
// point_lights_executable_comparison checks against the executable.
#include "LocalLightShadows.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace sa;
using namespace sa::localshadows;

namespace {

int failures{};

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

bool Near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance; }

void Add(pointlights::PointLights& list, std::uint8_t type, Vector3 position, float range, float colour,
         Vector3 direction = {}, std::int32_t affected = -1) {
    pointlights::PointLight& light = list.lights[static_cast<std::size_t>(list.count++)];
    light.type = type;
    light.position = position;
    light.direction = direction;
    light.range = range;
    light.red = light.green = light.blue = colour;
    light.affected = affected;
}

void Choice() {
    Request request;
    Check(Choose(request).mode == Mode::Off && Choose(request).fallback == Fallback::None, "not asked: off, nothing to log");
    request.sunOn = true;
    request.rayTracingAvailable = true;
    Check(Choose(request).mode == Mode::Off, "the sun and RT alone ask nothing");
    request.asked = true;
    Check(Choose(request).mode == Mode::RayTraced && Choose(request).fallback == Fallback::None, "asked, sun, RT: traced");
    request.rayTracingAvailable = false;
    Check(Choose(request).mode == Mode::Off && Choose(request).fallback == Fallback::NoRayTracing, "no RT: off, said so");
    request.sunOn = false;
    Check(Choose(request).fallback == Fallback::NoSun, "no sun is reported first");
    Check(std::string(FallbackText(Fallback::NoSun)).find("Sun") != std::string::npos &&
              std::string(FallbackText(Fallback::NoRayTracing)).find("Direct3D 12") != std::string::npos,
          "the fallbacks say what is missing");
}

void Budgets() {
    const Budget defaults;
    Check(defaults.maxLights == kDefaultMaxLights && Near(defaults.radiusMetres, kDefaultRadiusMetres), "the default budget");
    Check(ClampBudget(100, 1000.0f).maxLights == kMaxLights && Near(ClampBudget(100, 1000.0f).radiusMetres, kMaxRadiusMetres),
          "a budget is bounded above");
    Check(ClampBudget(-3, -5.0f).maxLights == 0 && ClampBudget(-3, -5.0f).radiusMetres == 0.0f, "and below");
    Check(ClampBudget(4, std::nanf("")).radiusMetres == 0.0f, "a NaN radius is no radius");
}

void Types() {
    pointlights::PointLights list;
    Add(list, pointlights::kPointLight, {0, 0, 0}, 10.0f, 1.0f);
    Add(list, pointlights::kAntiLight, {1, 0, 0}, 10.0f, 1.0f);
    Add(list, pointlights::kOnlyFogEffect, {2, 0, 0}, 10.0f, 1.0f);
    Add(list, pointlights::kOnlyFogEffectAlways, {3, 0, 0}, 10.0f, 1.0f);
    Add(list, pointlights::kDirectional, {4, 0, 0}, 10.0f, 1.0f, {0, 2, 0}, 7);
    Add(list, pointlights::kDirectional, {5, 0, 0}, 10.0f, 1.0f);  // no direction
    Add(list, pointlights::kPointLight, {6, 0, 0}, 10.0f, 0.0f);    // faded out by AddLight
    Add(list, pointlights::kPointLight, {7, 0, 0}, 0.0f, 1.0f);     // no range
    const Selection selection = Select(list, {0, 0, 0}, Budget{});
    Check(selection.count == 2 && selection.candidates == 2, "only lit point and directional lights are drawn");
    bool spotSeen = false;
    for (std::int32_t i = 0; i < selection.count; ++i) {
        const LocalLight& light = selection.lights[static_cast<std::size_t>(i)];
        if (light.type == pointlights::kDirectional) {
            spotSeen = true;
            Check(light.spot && Near(light.direction.y, 1.0f) && Near(light.direction.x, 0.0f), "a directional light is a spot, unit axis");
            Check(light.affected == 7 && light.listIndex == 4, "it keeps its owner and list index");
            Check(Near(light.position.x, 4.0f) && Near(light.position.y, 0.0f), "a light with an owner stays where it is");
        } else {
            Check(!light.spot, "a point light is no spot");
        }
    }
    Check(spotSeen, "the headlight is drawn");
}

void Headlights() {
    // CVehicle::DoVehicleLights puts the headlights' light at the car's centre: the Unreal light
    // moves ahead along the axis, past the front; brake lights (owned by the car) stay.
    pointlights::PointLights list;
    Add(list, pointlights::kDirectional, {10, 0, 1}, 20.0f, 1.0f, {0, 1, 0});
    Add(list, pointlights::kDirectional, {10, -4, 1}, 10.0f, 0.1f, {0, -1, 0}, 9);
    const Selection selection = Select(list, {0, 0, 0}, Budget{});
    Check(selection.count == 2, "both drawn");
    for (std::int32_t i = 0; i < selection.count; ++i) {
        const LocalLight& light = selection.lights[static_cast<std::size_t>(i)];
        if (light.affected < 0) {
            Check(Near(light.position.y, kDefaultHeadlightOffsetMetres) && Near(light.position.x, 10.0f) && Near(light.position.z, 1.0f),
                  "the headlight moves its offset ahead");
        } else {
            Check(Near(light.position.y, -4.0f), "the brake light stays 4 m behind");
        }
    }
    Budget none;
    none.headlightOffsetMetres = 0.0f;
    Check(Near(Select(list, {0, 0, 0}, none).lights[0].position.y, 0.0f) ||
              Near(Select(list, {0, 0, 0}, none).lights[1].position.y, 0.0f),
          "offset 0 keeps the executable's place");
}

void Budget_() {
    pointlights::PointLights list;
    // A lamp 100 m away with a 50 m range lights within 50 m of the camera; one 100 m away with
    // a 10 m range does not, under the default 60 m.
    Add(list, pointlights::kPointLight, {100, 0, 0}, 50.0f, 1.0f);
    Add(list, pointlights::kPointLight, {0, 100, 0}, 10.0f, 1.0f);
    for (int i = 0; i < 12; ++i) {
        Add(list, pointlights::kPointLight, {static_cast<float>(i * 3), 0, 0}, 5.0f, 0.5f);
    }
    const Selection selection = Select(list, {0, 0, 0}, Budget{});
    Check(selection.candidates == 14 && selection.outOfRadius == 1, "the lamp beyond the radius is counted out");
    Check(selection.count == kDefaultMaxLights, "the budget's count is the most drawn");
    // The nearest lit spheres first: the lights at 0, 3 (inside their range: key 0) before the
    // far lamp (key 50).
    for (std::int32_t i = 0; i < selection.count; ++i) {
        Check(selection.lights[static_cast<std::size_t>(i)].radiusMetres == 5.0f, "the near small lights win over the far lamp");
    }
    Check(Select(list, {0, 0, 0}, ClampBudget(0, 60.0f)).count == 0, "a budget of 0 draws none");
    Check(Select(list, {0, 0, 0}, ClampBudget(16, 0.0f)).count == 2, "radius 0: only spheres around the camera (the lights 0 and 3 m away)");
    const Selection all = Select(list, {0, 0, 0}, ClampBudget(16, 200.0f));
    Check(all.count == 14 && all.outOfRadius == 0, "a wide budget takes them all");
    Check(all.lights[12].radiusMetres == 50.0f && all.lights[13].radiusMetres == 10.0f,
          "the far lamps come last, by the distance to their spheres (50, then 90)");
}

void Order() {
    pointlights::PointLights list;
    Add(list, pointlights::kPointLight, {1, 0, 0}, 5.0f, 0.3f);
    Add(list, pointlights::kPointLight, {2, 0, 0}, 5.0f, 0.9f);
    Add(list, pointlights::kPointLight, {3, 0, 0}, 5.0f, 0.9f);
    const Selection selection = Select(list, {0, 0, 0}, ClampBudget(2, 60.0f));
    Check(selection.count == 2 && selection.lights[0].listIndex == 1 && selection.lights[1].listIndex == 2,
          "equal distance: the brightest, then the list order");
    pointlights::PointLights broken;
    broken.count = 99;
    Check(Select(broken, {0, 0, 0}, Budget{}).count == 0, "a count past the array reads only the array");
}

void Matching() {
    pointlights::PointLights before;
    Add(before, pointlights::kDirectional, {0, 0.75f, 0}, 20.0f, 1.0f, {1, 0, 0}, 3);   // left headlight
    Add(before, pointlights::kDirectional, {0, -0.75f, 0}, 20.0f, 1.0f, {1, 0, 0}, 3);  // right headlight
    Add(before, pointlights::kPointLight, {0, 0, 5}, 20.0f, 1.0f);
    const Selection previous = Select(before, {0, 0, 0}, Budget{});
    // The car moved 1.2 m forward: each headlight continues itself, never the other one.
    LocalLight left;
    left.type = pointlights::kDirectional;
    left.affected = 3;
    left.position = {1.2f, 0.75f, 0};
    const std::int32_t l = Match(previous, left);
    Check(l >= 0 && Near(previous.lights[static_cast<std::size_t>(l)].position.y, 0.75f), "the left headlight continues the left one");
    LocalLight other = left;
    other.affected = 4;
    Check(Match(previous, other) < 0, "another car's light continues nothing");
    LocalLight far = left;
    far.position = {10.0f, 0.75f, 0};
    Check(Match(previous, far) < 0, "beyond kMatchMetres a light is new");
    LocalLight lamp;
    lamp.type = pointlights::kPointLight;
    lamp.position = {0, 0, 5};
    Check(Match(previous, lamp) >= 0 && previous.lights[static_cast<std::size_t>(Match(previous, lamp))].type == pointlights::kPointLight,
          "a lamp continues the lamp");
}

void Mapping() {
    // The falloff fit: Unreal's (1 - x^2)^e against min(1, 2 (1 - x)) over the range.
    float worst = 0.0f;
    for (int i = 1; i < 100; ++i) {
        const float x = static_cast<float>(i) / 100.0f;
        const float exe = std::fmin(1.0f, 2.0f * (1.0f - x));
        const float unreal = std::pow(1.0f - x * x, kFalloffExponent);
        worst = std::fmax(worst, std::fabs(exe - unreal));
    }
    Check(worst < 0.25f, "the fitted falloff stays within 0.25 of the executable's");
    Check(Near(std::cos(kSpotOuterDegrees * 3.14159265f / 180.0f), 0.5f, 1e-4f), "the cone ends where the facing does (cos 0.5)");
}

void VertexLightsOfDrawn() {
    // The drawn lights leave the entities' list; the rest keep their order.
    pointlights::PointLights list;
    Add(list, pointlights::kPointLight, {0, 0, 0}, 10.0f, 1.0f);    // 0: near, drawn
    Add(list, pointlights::kAntiLight, {1, 0, 0}, 10.0f, 0.0f);     // 1: anti-light, never drawn
    Add(list, pointlights::kPointLight, {500, 0, 0}, 10.0f, 1.0f);  // 2: beyond the radius
    Add(list, pointlights::kDirectional, {2, 0, 0}, 20.0f, 1.0f, {1, 0, 0}, 7);  // 3: a car's brake light, drawn
    Add(list, pointlights::kOnlyFogEffect, {3, 0, 0}, 10.0f, 1.0f); // 4: fog only
    const Selection selection = Select(list, {0, 0, 0}, Budget{});
    Check(selection.count == 2, "two of the list are drawn");
    const pointlights::PointLights kept = WithoutDrawn(list, selection);
    Check(kept.count == 3, "three lights stay for the per-vertex lighting");
    Check(kept.lights[0].type == pointlights::kAntiLight && kept.lights[1].position.x == 500.0f &&
              kept.lights[2].type == pointlights::kOnlyFogEffect,
          "the anti-light, the far lamp and the fog entry stay, in their order");
    Check(WithoutDrawn(list, Selection{}).count == list.count, "nothing drawn: the list unchanged");
    Budget one;
    one.maxLights = 1;
    const pointlights::PointLights fewer = WithoutDrawn(list, Select(list, {0, 0, 0}, one));
    Check(fewer.count == 4 && fewer.lights[2].type == pointlights::kDirectional,
          "a light the budget leaves out keeps its per-vertex light");
}

void MatchScale() {
    // share x A x s = kEntityMatch: the Unreal light adds back what the executable's vertex light adds.
    Check(Near(EntityMatchScale(0.2f, 0.2f, 0.2f, 0.4f), kEntityMatch * 12.5f, 1e-4f), "ambient 0.2, share 0.4");
    Check(Near(EntityMatchScale(0.1f, 0.2f, 0.3f, 0.4f), kEntityMatch * 12.5f, 1e-4f), "the channels' mean");
    Check(Near(EntityMatchScale(0.0f, 0.0f, 0.0f, 0.4f), kEntityMatch / (0.4f * kMinimumAmbientLevel), 1e-3f), "a black ambient: the floor");
    Check(EntityMatchScale(0.2f, 0.2f, 0.2f, 0.0f) == 0.0f, "the sun off: no light");
    // The measured scene: Grove Street 23:00, CJ's ambient 0.162/0.154/0.113, share 0.40 -> x6.7.
    Check(Near(EntityMatchScale(0.162f, 0.154f, 0.113f, 0.4f), 6.73f, 0.05f), "the calibration scene's x6.7");
}

}  // namespace

int main() {
    MatchScale();
    VertexLightsOfDrawn();
    Choice();
    Budgets();
    Types();
    Headlights();
    Budget_();
    Order();
    Matching();
    Mapping();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "local light shadows: all checks passed\n";
    return 0;
}
