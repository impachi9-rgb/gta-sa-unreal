#include "CarEnvMap.h"

#include <algorithm>
#include <cmath>

namespace sa {
namespace {

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v) {
    const float lengthSquared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lengthSquared > 0.0f) {
        const float inverse = 1.0f / std::sqrt(lengthSquared);
        v.x = inverse * v.x;
        v.y = inverse * v.y;
        v.z = inverse * v.z;
    } else {
        v.x = 1.0f;
    }
}

// The wave's coordinate of a position along one axis (0x5D8617..0x5D868D): the fraction of
// the position within its tile of `scale` metres, mirrored in every even tile.
float WaveFraction(float position, float scale, float inverse) {
    const std::int32_t tile = CarEnvMapFtol(inverse * position);
    float fraction = std::fabs((static_cast<float>(tile) * scale - position) * inverse);
    if ((tile & 1) == 0) {
        fraction = 1.0f - fraction;
    }
    return fraction;
}

// The EnvCam translation (0x5D84C0): minus the position's remainder within a tile of
// transScale * 50 metres, as a fraction of the tile (the remainder keeps the position's sign).
float CamTranslation(float position, std::int8_t transScale) {
    const float scale = static_cast<float>(transScale) * 0.125f * 50.0f;
    const float inverse = 1.0f / scale;
    const std::int32_t tile = CarEnvMapFtol(position * inverse);
    return -((position - static_cast<float>(tile) * scale) * inverse);
}

// The EnvWave transform (0x5D8590, inlined into the callback's 0x5D9CB8 block).
void WaveTransform(CarEnvMapMaterialData& material, CarEnvMapAtomicData& atomic, const Matrix& ltm,
    std::uint16_t renderFrame, float& u, float& v) {
    const float scaleX = static_cast<float>(material.transScaleX) * 0.125f * 50.0f;
    const float scaleY = static_cast<float>(material.transScaleY) * 0.125f * 50.0f;
    float offset = atomic.offsetU;
    if (material.renderFrame != renderFrame) {
        material.renderFrame = renderFrame;
        const float inverseY = 1.0f / scaleY;
        const float inverseX = 1.0f / scaleX;
        const float currentX = WaveFraction(ltm.position.x, scaleX, inverseX);
        const float currentY = WaveFraction(ltm.position.y, scaleY, inverseY);
        const float current = currentY + currentX;
        const float previousX = WaveFraction(atomic.prevPosX, scaleX, inverseX);
        const float previousY = WaveFraction(atomic.prevPosY, scaleY, inverseY);
        const float previous = previousY + previousX;
        Vector3 moved{ltm.position.x - atomic.prevPosX, ltm.position.y - atomic.prevPosY, 0.0f};
        bool backwards = false;
        if (moved.x * moved.x + moved.y * moved.y > 0.0f) {
            // RenderWare's up vector is the vehicle's forward axis.
            Vector3 forward = ltm.forward;
            Normalise(moved);
            Normalise(forward);
            const float along = forward.z * moved.z + moved.x * forward.x + forward.y * moved.y;
            backwards = along < 0.0f;
        }
        const float step = std::fabs(previous - current);
        if (backwards) {
            offset = offset - step;
            if (offset < 0.0f) {
                offset = offset + 1.0f;
            }
        } else {
            offset = step + offset;
            if (!(offset < 1.0f)) {
                offset = offset - 1.0f;
            }
        }
        atomic.offsetU = offset;
        atomic.prevPosX = ltm.position.x;
        atomic.prevPosY = ltm.position.y;
    }
    // RenderWare's at vector is the vehicle's up axis.
    float tilt = ltm.up.y + ltm.up.x;
    if (tilt < 0.1f) {
        if (!(tilt > 0.0f)) {
            tilt = 0.0f;
        }
    } else {
        tilt = 0.1f;
    }
    if (ltm.up.z < 0.0f) {
        tilt = 1.0f - tilt;
    }
    u = -offset;
    v = tilt;
}

// min(255, _ftol(value)) as the callback takes it: the low byte when not above 255.
std::uint8_t FactorByte(float value) {
    const std::int32_t whole = CarEnvMapFtol(value);
    return whole > 0xFF ? std::uint8_t{0xFF} : static_cast<std::uint8_t>(whole);
}

}

std::int32_t CarEnvMapFtol(float value) {
    // fistp qword: the integer indefinite (0x8000000000000000, low half 0) for values that
    // do not fit; _ftol then corrects the rounded value towards zero.
    if (!(std::fabs(value) < 9223372036854775808.0f)) {
        return 0;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(value)));
}

CarEnvMapMaterialData PackCarEnvMapMaterial(float scaleX, float scaleY, float transScaleX, float transScaleY,
    float shininess) {
    CarEnvMapMaterialData data;
    data.scaleX = static_cast<std::int8_t>(CarEnvMapFtol(scaleX * 8.0f));
    data.scaleY = static_cast<std::int8_t>(CarEnvMapFtol(scaleY * 8.0f));
    data.transScaleX = static_cast<std::int8_t>(CarEnvMapFtol(transScaleX * 8.0f));
    data.transScaleY = static_cast<std::int8_t>(CarEnvMapFtol(transScaleY * 8.0f));
    data.shininess = static_cast<std::uint8_t>(CarEnvMapFtol(shininess * 255.0f));
    return data;
}

std::uint32_t CarEnvMapMaterialFlags(const CarEnvMapMaterialData& material, bool envTexture,
    bool envTextureNameStartsWithX, float specularity, bool specularTexture) {
    std::uint32_t flags = 0;
    if (static_cast<float>(material.shininess) * (1.0f / 255.0f) != 0.0f && envTexture) {
        flags = envTextureNameStartsWithX ? kCarMaterialShineWave : kCarMaterialShineCam;
    }
    if (specularity != 0.0f && specularTexture) {
        flags |= kCarMaterialSpecularity;
    }
    return flags;
}

CarEnvMapPass CarEnvMapRenderMesh(std::uint32_t materialFlags, CarEnvMapMaterialData& material, float specularity,
    CarEnvMapAtomicData& atomic, const Matrix& ltm, std::uint16_t renderFrame, std::uint32_t atomicFlags,
    std::uint32_t geometryFlags, bool lightingEnabled, int fxQuality, float specIntensity) {
    CarEnvMapPass pass;
    const float intensity = specIntensity * 1.85f; // 0x5D9903
    const bool noReflections = (atomicFlags & kCarAtomicNoReflections) != 0;
    pass.envCam = (materialFlags & kCarMaterialShineCam) != 0 && !noReflections;
    pass.envWave = (materialFlags & kCarMaterialShineWave) != 0 && !noReflections &&
        (geometryFlags & kCarGeometryTextured2) != 0;
    // 0x5D9A49: from the high FX quality on, the atomics without reflections keep the highlight.
    const bool specularMaterial = (materialFlags & kCarMaterialSpecularity) != 0 &&
        (fxQuality >= 2 || !noReflections);
    if (specularMaterial && lightingEnabled) {
        pass.specular = true;
        float spec = intensity * specularity;
        spec = spec + spec;
        if (spec > 1.0f) {
            spec = 1.0f;
        }
        pass.spec = spec;
        pass.power = specularity * 100.0f;
    }
    if (pass.envCam) {
        pass.camScaleX = static_cast<float>(material.scaleX) * 0.125f;
        pass.camScaleY = static_cast<float>(material.scaleY) * 0.125f;
        pass.camU = CamTranslation(ltm.position.x, material.transScaleX);
        pass.camV = CamTranslation(ltm.position.y, material.transScaleY);
        pass.camFactor = FactorByte(static_cast<float>(material.shininess) * (1.0f / 255.0f) * intensity * 254.0f);
    }
    if (pass.envWave) {
        WaveTransform(material, atomic, ltm, renderFrame, pass.waveU, pass.waveV);
        pass.waveAlpha = FactorByte(intensity * 24.0f);
    }
    return pass;
}

CarSpecularLight CarEnvMapPreRenderUpdate(const Vector3& directionalAt) {
    CarSpecularLight light;
    light.direction = directionalAt;
    Normalise(light.direction);
    return light;
}

bool IsCarEditableMaterialColour(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
    switch (red | green << 8 | blue << 16) {
    case 0xAF00FF: case 0x00FF3C: case 0x003CFF: case 0x00AFFF:
    case 0x00FFB9: case 0xC8FF00: case 0xFF00FF: case 0xFFFF00:
        return true;
    default:
        return false;
    }
}

CarD3dMaterial CarEnvMapSetMaterial(float surfaceAmbient, float surfaceDiffuse, std::uint8_t red, std::uint8_t green,
    std::uint8_t blue, std::uint8_t alpha, std::uint32_t geometryFlags, const EntityLights& lights, float spec,
    float power) {
    CarD3dMaterial material;
    material.specular = spec;
    material.power = power;
    const bool white = red == 0xFF && green == 0xFF && blue == 0xFF && alpha == 0xFF;
    if ((geometryFlags & kCarGeometryModulate) != 0 && !white) {
        // 0x5DA7D1..0x5DA9AD.
        const float diffuse = surfaceDiffuse * (1.0f / 255.0f);
        material.diffuseRed = static_cast<float>(red) * diffuse;
        material.diffuseGreen = static_cast<float>(green) * diffuse;
        material.diffuseBlue = static_cast<float>(blue) * diffuse;
        material.diffuseAlpha = static_cast<float>(alpha) * (1.0f / 255.0f);
        const float ambient = surfaceAmbient * (1.0f / 255.0f);
        material.ambientRed = static_cast<float>(red) * lights.ambientRed * ambient;
        material.ambientGreen = static_cast<float>(green) * lights.ambientGreen * ambient;
        material.ambientBlue = static_cast<float>(blue) * lights.ambientBlue * ambient;
    } else {
        // 0x5DA9B2..0x5DAA9F.
        material.diffuseRed = material.diffuseGreen = material.diffuseBlue = surfaceDiffuse;
        material.ambientRed = lights.ambientRed * surfaceAmbient;
        material.ambientGreen = lights.ambientGreen * surfaceAmbient;
        material.ambientBlue = lights.ambientBlue * surfaceAmbient;
    }
    return material;
}

CarVertexLight LightCarVertex(const CarD3dMaterial& material, const EntityLights& lights,
    const CarSpecularLight* gameLight, const Vector3& normal, const Vector3& cameraForward, bool extraIndex1Off) {
    CarVertexLight out;
    Vector3 n = normal;
    const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (length > 0.0f) {
        n = {n.x / length, n.y / length, n.z / length};
    }
    const Vector3& at = lights.directionalAt;
    const float facing = std::max(-(n.x * at.x + n.y * at.y + n.z * at.z), 0.0f);
    float ambient = 1.0f; // D3DRS_AMBIENT
    float red = lights.directionalRed * facing;
    float green = lights.directionalGreen * facing;
    float blue = lights.directionalBlue * facing;
    for (std::int32_t slot = 0; slot < pointlights::kMaxExtraDirectionals; ++slot) {
        const pointlights::ExtraDirectionalLight& extra = lights.extra.lights[static_cast<std::size_t>(slot)];
        if (!extra.on || (slot == lights.extraAtD3dIndex1 && (gameLight || extraIndex1Off))) {
            continue;
        }
        const float f = std::max(-(n.x * extra.at.x + n.y * extra.at.y + n.z * extra.at.z), 0.0f);
        red += extra.red * f;
        green += extra.green * f;
        blue += extra.blue * f;
    }
    if (gameLight) {
        const Vector3 toLight{-gameLight->direction.x, -gameLight->direction.y, -gameLight->direction.z};
        const float towards = n.x * toLight.x + n.y * toLight.y + n.z * toLight.z;
        ambient += gameLight->ambient;
        const float lit = std::max(towards, 0.0f) * gameLight->diffuse;
        red += lit;
        green += lit;
        blue += lit;
        Vector3 half{toLight.x - cameraForward.x, toLight.y - cameraForward.y, toLight.z - cameraForward.z};
        const float halfLength = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);
        if (towards > 0.0f && halfLength > 0.0f) {
            const float shine = (n.x * half.x + n.y * half.y + n.z * half.z) / halfLength;
            if (shine > 0.0f) {
                out.specular = std::clamp(material.specular * gameLight->specular * std::pow(shine, material.power),
                    0.0f, 1.0f);
            }
        }
    }
    out.diffuse.red = std::clamp(material.ambientRed * ambient + material.diffuseRed * red, 0.0f, 1.0f);
    out.diffuse.green = std::clamp(material.ambientGreen * ambient + material.diffuseGreen * green, 0.0f, 1.0f);
    out.diffuse.blue = std::clamp(material.ambientBlue * ambient + material.diffuseBlue * blue, 0.0f, 1.0f);
    return out;
}

VertexColour CarEnvMapPixel(const CarEnvMapPass& pass, const VertexColour& texel, const VertexColour& diffuse,
    const VertexColour& envTexel, float specular) {
    const auto channel = [&](float texture, float light, float env) {
        float colour = texture * light; // stage 0: D3DTOP_MODULATE
        if (pass.envWave) {
            // D3DTOP_BLENDFACTORALPHA: TEXTURE * alpha + CURRENT * (1 - alpha). A material with
            // both flags ends with the wave's stage: its block runs second.
            const float alpha = static_cast<float>(pass.waveAlpha) / 255.0f;
            colour = env * alpha + colour * (1.0f - alpha);
        } else if (pass.envCam) {
            // D3DTOP_MULTIPLYADD: CURRENT + TEXTURE * TFACTOR, saturated by the stage.
            colour = std::min(colour + env * (static_cast<float>(pass.camFactor) / 255.0f), 1.0f);
        }
        return std::clamp(colour + specular, 0.0f, 1.0f);
    };
    return {channel(texel.red, diffuse.red, envTexel.red), channel(texel.green, diffuse.green, envTexel.green),
            channel(texel.blue, diffuse.blue, envTexel.blue)};
}

}
