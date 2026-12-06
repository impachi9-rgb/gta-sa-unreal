#include "SunLight.h"

#include "MapData.h"
#include "StencilShadows.h"

#include <algorithm>
#include <cmath>

// The "Modern" sun (SunLight.h). Not a port: a deviation behind an option, built from the
// timecycle values the executable's shadows use.
namespace sa::sunlight {

Light Compute(const Inputs& in) {
    Light light;
    // The executable's stencil shadow light (0x53C163): it already points down.
    light.travel = stencil::LightDirection(in.pedShadow.frontX, in.pedShadow.frontY);
    if (in.direction == Direction::Sky && in.vectorToSun.z >= kSkyMinimumZ) {
        const float length = std::sqrt(in.vectorToSun.x * in.vectorToSun.x + in.vectorToSun.y * in.vectorToSun.y +
                                       in.vectorToSun.z * in.vectorToSun.z);
        if (length > 0.0f) {
            light.travel = {-in.vectorToSun.x / length, -in.vectorToSun.y / length, -in.vectorToSun.z / length};
            light.fromSky = true;
        }
    }
    const float cosine = std::max(-light.travel.z, kMinimumCosine);
    light.intensity = 1.0f / cosine;
    const std::int16_t strength = std::clamp<std::int16_t>(in.shadowStrength, 0, 255);
    light.shadowAmount = static_cast<float>(strength) / 255.0f;
    light.share = std::clamp(in.share, 0.0f, 1.0f);
    return light;
}

ShadowSetup ChooseShadows(const ShadowRequest& request) {
    ShadowSetup setup;
    if (request.rayTraced && request.rayTracingAvailable) {
        setup.method = Shadows::RayTraced;
        setup.distanceMetres = std::clamp(request.rayTracedDistanceMetres, 10.0f, 2000.0f);
        setup.cascades = 0;
        return setup;
    }
    setup.method = Shadows::Cascades;
    setup.fellBack = request.rayTraced;
    setup.distanceMetres = std::clamp(request.cascadeDistanceMetres, 10.0f, 2000.0f);
    setup.cascades = std::clamp<std::int32_t>(request.cascades, 1, 10);
    return setup;
}

bool ModelTakesSun(std::uint32_t ideFlags, bool shadowsOnAll) {
    return shadowsOnAll || (ideFlags & (kIdeDontCastShadowsOn | kIdeTree | kIdePalm)) == 0;
}

}  // namespace sa::sunlight
