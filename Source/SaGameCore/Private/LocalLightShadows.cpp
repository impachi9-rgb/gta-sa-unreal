#include "LocalLightShadows.h"

#include <algorithm>
#include <cmath>

// Ray-traced shadows of local lights (LocalLightShadows.h, ADR 0197). Not a port: a deviation
// behind an option; the inputs are CPointLights' list of the step.
namespace sa::localshadows {

Setup Choose(const Request& request) {
    Setup setup;
    if (!request.asked) {
        return setup;
    }
    if (!request.sunOn) {
        setup.fallback = Fallback::NoSun;
        return setup;
    }
    if (!request.rayTracingAvailable) {
        setup.fallback = Fallback::NoRayTracing;
        return setup;
    }
    setup.mode = Mode::RayTraced;
    return setup;
}

const char* FallbackText(Fallback fallback) {
    switch (fallback) {
    case Fallback::None:
        return "none";
    case Fallback::NoSun:
        return "the sun option is off (local lights need Sun or Sun RT: only its lit materials take a light)";
    case Fallback::NoRayTracing:
        return "this run cannot trace rays (a DXR card on Direct3D 12, a package with r.RayTracing=1 and "
               "r.RayTracing.Enable not held at 0)";
    }
    return "unknown";
}

Budget ClampBudget(std::int32_t maxLights, float radiusMetres) {
    Budget budget;
    budget.maxLights = std::clamp(maxLights, 0, kMaxLights);
    // A NaN radius is no radius.
    budget.radiusMetres = radiusMetres > 0.0f ? std::min(radiusMetres, kMaxRadiusMetres) : 0.0f;
    return budget;
}

namespace {

float Brightest(const LocalLight& light) {
    return std::max(light.red, std::max(light.green, light.blue));
}

float Distance(const Vector3& a, const Vector3& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct Ranked {
    LocalLight light;
    float key{};
};

}  // namespace

Selection Select(const pointlights::PointLights& list, const Vector3& camera, const Budget& budget) {
    Selection selection;
    std::array<Ranked, pointlights::kMaxPointLights> ranked{};
    std::int32_t count = 0;
    const std::int32_t listCount = std::clamp(list.count, 0, pointlights::kMaxPointLights);
    for (std::int32_t index = 0; index < listCount; ++index) {
        const pointlights::PointLight& source = list.lights[static_cast<std::size_t>(index)];
        if (source.type != pointlights::kPointLight && source.type != pointlights::kDirectional) {
            continue;  // anti-lights and fog-only entries light nothing
        }
        if (!(source.range > 0.0f) || !(source.red > 0.0f || source.green > 0.0f || source.blue > 0.0f)) {
            continue;  // faded out by AddLight, or a black light
        }
        LocalLight light;
        light.position = source.position;
        light.radiusMetres = source.range;
        light.red = std::max(source.red, 0.0f);
        light.green = std::max(source.green, 0.0f);
        light.blue = std::max(source.blue, 0.0f);
        light.affected = source.affected;
        light.type = source.type;
        light.listIndex = index;
        if (source.type == pointlights::kDirectional) {
            const float length = std::sqrt(source.direction.x * source.direction.x + source.direction.y * source.direction.y +
                                           source.direction.z * source.direction.z);
            if (!(length > 0.0f)) {
                continue;  // a directional light without a direction lights nothing in front
            }
            light.spot = true;
            light.direction = {source.direction.x / length, source.direction.y / length, source.direction.z / length};
            if (source.affected < 0) {
                const float offset = budget.headlightOffsetMetres;
                light.position = {light.position.x + light.direction.x * offset, light.position.y + light.direction.y * offset,
                                  light.position.z + light.direction.z * offset};
            }
        }
        ++selection.candidates;
        const float key = std::max(0.0f, Distance(camera, light.position) - light.radiusMetres);
        if (!(key <= budget.radiusMetres)) {
            ++selection.outOfRadius;
            continue;
        }
        ranked[static_cast<std::size_t>(count)] = Ranked{light, key};
        ++count;
    }
    std::stable_sort(ranked.begin(), ranked.begin() + count, [](const Ranked& a, const Ranked& b) {
        if (a.key != b.key) {
            return a.key < b.key;
        }
        return Brightest(a.light) > Brightest(b.light);
    });
    selection.count = std::min(count, budget.maxLights);
    for (std::int32_t index = 0; index < selection.count; ++index) {
        selection.lights[static_cast<std::size_t>(index)] = ranked[static_cast<std::size_t>(index)].light;
    }
    return selection;
}

std::int32_t Match(const Selection& previous, const LocalLight& light) {
    std::int32_t best = -1;
    float bestDistance = kMatchMetres;
    for (std::int32_t index = 0; index < previous.count; ++index) {
        const LocalLight& candidate = previous.lights[static_cast<std::size_t>(index)];
        if (candidate.type != light.type || candidate.affected != light.affected) {
            continue;
        }
        const float distance = Distance(candidate.position, light.position);
        if (distance <= bestDistance) {
            if (distance < bestDistance || best < 0) {
                best = index;
            }
            bestDistance = distance;
        }
    }
    return best;
}

float EntityMatchScale(float ambientRed, float ambientGreen, float ambientBlue, float share) {
    if (!(share > 0.0f)) {
        return 0.0f;
    }
    const float level = (ambientRed + ambientGreen + ambientBlue) / 3.0f;
    return kEntityMatch / (share * std::max(kMinimumAmbientLevel, level));  // the floor also for a NaN level
}

pointlights::PointLights WithoutDrawn(const pointlights::PointLights& list, const Selection& selection) {
    std::array<bool, pointlights::kMaxPointLights> drawn{};
    const std::int32_t selected = std::clamp(selection.count, 0, kMaxLights);
    for (std::int32_t index = 0; index < selected; ++index) {
        const std::int32_t at = selection.lights[static_cast<std::size_t>(index)].listIndex;
        if (at >= 0 && at < pointlights::kMaxPointLights) {
            drawn[static_cast<std::size_t>(at)] = true;
        }
    }
    pointlights::PointLights kept;
    const std::int32_t listCount = std::clamp(list.count, 0, pointlights::kMaxPointLights);
    for (std::int32_t index = 0; index < listCount; ++index) {
        if (!drawn[static_cast<std::size_t>(index)]) {
            kept.lights[static_cast<std::size_t>(kept.count++)] = list.lights[static_cast<std::size_t>(index)];
        }
    }
    return kept;
}

}  // namespace sa::localshadows
