#include "PointLights.h"

#include <cmath>

namespace sa::pointlights {

void AddLight(PointLights& list, std::uint8_t type, const Vector3& position, const Vector3& direction, float range,
    float red, float green, float blue, std::uint8_t fogType, bool generateExtraShadows, std::int32_t affected,
    const Vector3& cameraPosition) {
    // 0x7000F5: the reach is range + 15 (0x858B48), tested on x, y, the list's room, then in 3D.
    const float dx = position.x - cameraPosition.x;
    const float reach = range + 15.0f;
    if (!(dx < reach) || !(-reach < dx)) {
        return;
    }
    const float dy = position.y - cameraPosition.y;
    if (!(dy < reach) || !(-reach < dy) || list.count >= kMaxPointLights) {
        return;
    }
    const float dz = position.z - cameraPosition.z;
    const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
    if (!(distance < reach)) {
        return;
    }
    PointLight& light = list.lights[static_cast<std::size_t>(list.count)];
    ++list.count;
    light.type = type;
    light.fogType = fogType;
    light.position = position;
    light.direction = direction;
    light.range = range;
    light.generateExtraShadows = generateExtraShadows;
    light.affected = affected;
    if (distance < reach * 0.75f) {
        light.red = red;
        light.green = green;
        light.blue = blue;
        return;
    }
    // 0x70027C: 1 - (distance / reach - 0.75 (0x858F34)) * 4 (0x858B90).
    const float fade = 1.0f - (distance / reach - 0.75f) * 4.0f;
    light.red = red * fade;
    light.green = green * fade;
    light.blue = fade * blue;
}

std::int32_t ExtraDirectionalSlots(bool interior, bool silentPatch, std::int32_t fxQuality) {
    if (silentPatch) {
        return interior || fxQuality >= 1 ? 6 : 4;
    }
    return interior ? 6 : 4;
}

void AddAnExtraDirectionalLight(ExtraDirectionalLights& extra, std::int32_t slots, const Vector3& towardsLight, float red,
    float green, float blue) {
    float brightest = red <= green ? green : red;
    if (brightest <= blue) {
        brightest = blue;
    }
    std::int32_t slot = -1;
    if (extra.count < slots) {
        slot = extra.count;
    } else {
        // 0x7358A0: the dimmest light dimmer than the new one, the first of equals.
        float dimmest = brightest;
        for (std::int32_t i = 0; i < slots; ++i) {
            if (extra.intensity[static_cast<std::size_t>(i)] < dimmest) {
                dimmest = extra.intensity[static_cast<std::size_t>(i)];
                slot = i;
            }
        }
    }
    if (slot < 0) {
        return;
    }
    ExtraDirectionalLight& light = extra.lights[static_cast<std::size_t>(slot)];
    light.red = red;
    light.green = green;
    light.blue = blue;
    light.at = {-towardsLight.x, -towardsLight.y, -towardsLight.z};
    light.on = true;
    extra.intensity[static_cast<std::size_t>(slot)] = brightest;
    ++extra.count;
    if (slots <= extra.count) {
        extra.count = slots;
    }
}

void RemoveExtraDirectionalLights(ExtraDirectionalLights& extra) {
    for (ExtraDirectionalLight& light : extra.lights) {
        light.on = false;
    }
    extra.count = 0;
}

float GenerateLightsAffectingObject(const PointLights& list, const Vector3& position, float* dynamicLighting,
    std::int32_t entity, ExtraDirectionalLights& extra, std::int32_t slots) {
    float multiplier = 1.0f;
    for (std::int32_t index = 0; index < list.count; ++index) {
        const PointLight& light = list.lights[static_cast<std::size_t>(index)];
        if (light.type == kOnlyFogEffectAlways || light.type == kOnlyFogEffect) {
            continue;
        }
        const float range = light.range;
        const float dx = light.position.x - position.x;
        if (!(-range < dx) || !(dx < range)) {
            continue;
        }
        const float dy = light.position.y - position.y;
        if (!(-range < dy) || !(dy < range)) {
            continue;
        }
        const float dz = light.position.z - position.z;
        if (!(-range < dz) || !(dz < range)) {
            continue;
        }
        const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
        if (!(distance < range)) {
            continue;
        }
        const float ratio = distance / range;
        if (light.type == kAntiLight) {
            multiplier = ratio * multiplier;
            continue;
        }
        if (dynamicLighting) {
            // 0x6FFCF2: (1 - ratio) * colour * 1/3 (0x859040), channel by channel.
            const float near = 1.0f - ratio;
            *dynamicLighting = near * light.red * (1.0f / 3.0f) + *dynamicLighting;
            *dynamicLighting = near * light.green * (1.0f / 3.0f) + *dynamicLighting;
            *dynamicLighting = near * light.blue * (1.0f / 3.0f) + *dynamicLighting;
        }
        float strength = 1.0f;
        if (!(ratio < 0.5f)) {
            strength = 1.0f - ((ratio - 0.5f) + (ratio - 0.5f));
        }
        if (distance == 0.0f) {
            continue;
        }
        const float inverse = 1.0f / distance;
        const Vector3 towards{dx * inverse, dy * inverse, inverse * dz};
        if (light.type == kDirectional && light.affected != entity) {
            // 0x6FFDAE: z, y, then x; FUN_00420800 is max(0, value) that keeps a NaN.
            float facing = -(towards.z * light.direction.z + towards.y * light.direction.y + towards.x * light.direction.x)
                - 0.5f;
            facing = facing + facing;
            const float kept = facing < 0.0f ? 0.0f : facing;
            strength = kept * strength;
        }
        if (0.0f < strength) {
            AddAnExtraDirectionalLight(extra, slots, towards, strength * light.red, strength * light.green,
                strength * light.blue);
        }
    }
    return multiplier;
}

void AssignD3dLightIndices(D3dLightIndices& indices, const ExtraDirectionalLights& extra, bool directionalOn) {
    for (std::int32_t slot = kMaxExtraDirectionals - 1; slot >= 0; --slot) {
        std::int32_t& index = indices.extra[static_cast<std::size_t>(slot)];
        if (extra.lights[static_cast<std::size_t>(slot)].on && index < 0) {
            index = indices.next++;
        }
    }
    if (directionalOn && indices.direct < 0) {
        indices.direct = indices.next++;
    }
}

std::int32_t ExtraLightAtD3dIndex1(const D3dLightIndices& indices) {
    for (std::int32_t slot = 0; slot < kMaxExtraDirectionals; ++slot) {
        if (indices.extra[static_cast<std::size_t>(slot)] == 1) {
            return slot;
        }
    }
    return -1;
}

}
