#include "EntityLights.h"

#include <bit>

namespace sa::coronas {
namespace {

// randomSeedRandomiser (0x8D5028).
constexpr std::uint16_t kSeedRandomiser[8] = {0, 27034, 43861, 52326, 64495, 38437, 21930, 39117};

std::int32_t Ftol(float value) {
    return static_cast<std::int32_t>(value);
}

// The point lights of one 2dfx light (0x6FD05A..0x6FD34C). timeFade is the corona's colour scale
// when the corona was registered (stored over the flash fade at 0x6FCF83), which is the case
// whenever applyLight is still set here.
void AddPointLights(std::vector<PointLightRequest>& out, const Light2dEffect& e, const Vector3& position,
    bool applyLight, float lightFade, float timeFade) {
    constexpr float kByte = 0.00390625f; // 1 / 256 (0x859AA0)
    if (e.pointLightRange != 0.0f && applyLight) {
        if (e.red != 0 || e.green != 0 || e.blue != 0) {
            // 0x6FD1B9: the colour times lightFade * timeFade / 256, the fog type from the flags.
            const float scale = lightFade * timeFade * kByte;
            out.push_back({pointlights::kPointLight, position, e.pointLightRange, static_cast<float>(e.red) * scale,
                static_cast<float>(e.green) * scale, static_cast<float>(e.blue) * scale,
                static_cast<std::uint8_t>((e.flags >> 1) & 3)});
            return;
        }
        // 0x6FD097: a black light darkens what is near it.
        out.push_back({pointlights::kAntiLight, position, e.pointLightRange, 0.0f, 0.0f, 0.0f, 0});
    }
    // 0x6FD10D: the fog-only lights (RenderFogEffect draws them).
    const float red = static_cast<float>(e.red) * kByte;
    const float green = static_cast<float>(e.green) * kByte;
    const float blue = static_cast<float>(e.blue) * kByte;
    if (e.flags & 4) {
        out.push_back({pointlights::kOnlyFogEffectAlways, position, 0.0f, red, green, blue, 2});
    } else if ((e.flags & 2) && applyLight && e.pointLightRange == 0.0f) {
        out.push_back({pointlights::kOnlyFogEffect, position, 0.0f, red, green, blue, 1});
    }
}

// The light pool on the ground (0x6FD34F..0x6FD484): CShadows::StoreStaticShadow, type 2
// (additive), the shadow square size by size turned so that its side points to -y, intensity 0x80,
// scale 1, draw distance 40. A light that is on gives its colour times the shadow colour
// multiplier times the corona's colour scale (timeFade) / 256; one whose off state was registered
// (applyOn) keeps the slot with intensity and colour zero.
void AddLightShadow(std::vector<StaticShadowStore>& out, const Light2dEffect& e, const Vector3& position,
    std::uint32_t id, bool applyLight, bool applyOn, float timeFade) {
    if (e.shadowSize == 0.0f) {
        return;
    }
    // 0x6FD368: 15 unless the effect gives its own.
    const float zDistance = e.shadowZDistance != 0 ? static_cast<float>(e.shadowZDistance) : 15.0f;
    StaticShadowStore s;
    s.id = id;
    s.type = shadow_type::Additive;
    s.texture = e.shadowTexture;
    s.position = position;
    s.frontX = e.shadowSize;
    s.frontY = 0.0f;
    s.sideX = 0.0f;
    s.sideY = -e.shadowSize;
    s.zDistance = zDistance;
    s.scale = 1.0f;
    s.drawDistance = 40.0f;
    s.temporary = false;
    s.upDistance = 0.0f;
    if (applyLight) {
        // 0x6FD39D: FILD multiplier, FILD colour, FMUL ST1, FMUL timeFade, FMUL 1/256 (0x859AA0),
        // _ftol; the int lands in a byte argument. The product of two bytes is exact.
        constexpr float kByte = 0.00390625f;
        const float multiplier = static_cast<float>(e.shadowColorMultiplier);
        const auto channel = [&](std::uint8_t c) {
            return static_cast<std::uint8_t>(Ftol(static_cast<float>(c) * multiplier * timeFade * kByte));
        };
        s.intensity = 0x80;
        s.blue = channel(e.blue);
        s.green = channel(e.green);
        s.red = channel(e.red);
    } else if (applyOn) {
        s.intensity = 0; // 0x6FD43E: everything zero
    } else {
        return;
    }
    out.push_back(s);
}

}

std::int32_t AnimFlashLit(std::uint8_t flash, std::uint32_t index, std::uint32_t timeMs) {
    switch (flash) {
    case kFlashAnimSpeed4x: return ((index * 0x80u + timeMs) & 0x200u) != 0 ? 1 : 0;
    case kFlashAnimSpeed2x: return ((index * 0x100u + timeMs) & 0x400u) != 0 ? 1 : 0;
    case kFlashAnimSpeed1x: return ((index * 0x200u + timeMs) & 0x800u) != 0 ? 1 : 0;
    default: return -1;
    }
}

void ProcessLightsForEntity(CoronaSink& coronas, const LightEntity& entity, std::span<const Light2dEffect> effects,
    const LightInputs& in, std::uint32_t idBase, const std::function<std::int32_t()>& rand, LightOutcome* outcomes,
    std::vector<PointLightRequest>* pointLights, std::vector<StaticShadowStore>* shadows) {
    const float balance = in.dayNightBalance;
    if (entity.renderDamaged || !entity.visible) {
        return;
    }
    if (entity.isVehicle) {
        if (entity.renderScorched) {
            return;
        }
    } else if (entity.hasMatrix && entity.matrix.up.z < std::bit_cast<float>(0x3F75C28Fu)) {
        return; // 0x6FC7E8: a knocked-over lamp keeps its lights off
    }
    const std::uint32_t time = in.timeInMs;
    for (std::size_t index = 0; index < effects.size(); ++index) {
        const Light2dEffect& e = effects[index];
        const auto c = static_cast<std::uint32_t>(index);
        const std::uint32_t seed = static_cast<std::uint32_t>(kSeedRandomiser[c & 7] ^ entity.randomSeed);
        float timeFade = 1.0f;
        const Vector3 position = TransformPoint(entity.matrix, e.position);
        bool applyLight = false;
        bool applyOn = false;
        bool updateCoors = false;
        bool applyOff = false;
        float lightFade = 1.0f;
        // 0x6FCAC4: the day and night flags against the day/night balance.
        if (e.flags & kLightAtDay) {
            if (e.flags & kLightAtNight) {
                applyOff = true;
            } else if (balance < 1.0f) {
                lightFade = 1.0f - balance;
                applyOff = true;
            }
        } else if ((e.flags & kLightAtNight) && 0.0f < balance) {
            lightFade = balance;
            applyOff = true;
        }
        if ((e.flash == kFlashRandomWhenWet && 0.5f < in.wetRoads) || applyOff) {
            switch (e.flash) {
            case kFlashUnknown:
                if ((seed & 0xFF) >= 0x11) {
                    applyLight = true;
                    break;
                }
                applyOn = (((seed & 0xFFFF) * 8 ^ time) & 0x60) == 0;
                applyLight = !applyOn;
                if (((time >> 11) ^ (seed & 0xFFFF)) & 3) {
                    applyLight = true;
                }
                break;
            case kFlashRandom:
            case kFlashRandomWhenWet:
                applyOn = (((seed & 0xFFFF) ^ time) & 0x60) == 0;
                applyLight = !applyOn;
                if (((time >> 11) ^ (seed & 0xFFFF)) & 3) {
                    applyLight = true;
                }
                break;
            case kFlashAnimSpeed4x:
            case kFlashAnimSpeed2x:
            case kFlashAnimSpeed1x:
                AnimFlashLit(e.flash, c, time) == 0 ? updateCoors = true : applyLight = true;
                break;
            case kFlashDefault:
                applyLight = true;
                break;
            case kFlashTrainCrossing:
                if (entity.isObject && entity.trainCrossingEnabled) {
                    applyLight = (time & 0x400) != 0;
                    if (c & 1) {
                        applyLight = !applyLight;
                    }
                }
                if (3 < static_cast<std::int32_t>(c)) {
                    applyLight = false;
                }
                break;
            case kFlashBridge:
                if (in.bridgeLightsFlashing && (time & 0x1FF) < 0x3C) {
                    applyLight = true;
                }
                break;
            case kFlashOnlyRain:
                if (std::bit_cast<float>(0x38D1B717u) < in.rain) {
                    timeFade = in.rain;
                    applyLight = true;
                }
                break;
            case kFlash5On5Off:
            case kFlash6On4Off:
            case kFlash4On6Off: {
                // 0x6FCCB8: a ten second cycle shifted by the light type and the entity position.
                applyLight = true;
                // FIADD adds the integer exactly and rounds the sum once (x87 at 24 bits).
                std::int32_t offset = static_cast<std::int32_t>(static_cast<std::uint32_t>(e.flash - 11) * 3333u + time);
                offset = Ftol(static_cast<float>(static_cast<double>(entity.matrix.position.x * 20.0f) + offset));
                offset = Ftol(static_cast<float>(static_cast<double>(entity.matrix.position.y * 10.0f) + offset));
                const std::int32_t m = offset % 10000;
                const std::int32_t mode = (m * 9) / 10000;
                const float fade = static_cast<float>(m - mode * 1111) * std::bit_cast<float>(0x3A6BF405u); // 1 / 1111 (0x872538)
                switch (static_cast<std::uint32_t>(mode)) {
                case 0:
                    timeFade = fade;
                    break;
                case 1:
                case 2:
                    timeFade = 1.0f;
                    break;
                case 3:
                    timeFade = 1.0f - fade;
                    break;
                default:
                    applyLight = false;
                    break;
                }
                break;
            }
            default: // kFlashTrafficLight: CTrafficLights draws those
                break;
            }
        }
        bool registered = false;
        if (in.laRiotsActiveHere && applyLight && !entity.isVehicle) {
            // 0x6FCD84: in the riots most lamps go out (registered black).
            const std::uint32_t low = seed & 3;
            const bool keep = low != 0 && (low != 1 || ((((seed & 0xFFFF) * 8) ^ time) & 0x60) == 0);
            if (!keep) {
                applyLight = false;
                applyOn = true;
            }
        }
        if (applyLight) {
            bool facing = true;
            if (e.flags & kLightCheckDirection) {
                const Vector3 offset{static_cast<float>(e.offsetX), static_cast<float>(e.offsetY),
                    static_cast<float>(e.offsetZ)};
                const Vector3 v = Multiply3x3(entity.matrix, offset);
                const Vector3& cam = in.cameraPosition;
                // 0x6FCE0E: x, then z, then y.
                facing = !((cam.x - position.x) * v.x + v.z * (cam.z - position.z) + v.y * (cam.y - position.y) < 0.0f);
            }
            if (!facing) {
                applyLight = false;
                updateCoors = true;
            } else {
                registered = true;
                float brightness = timeFade;
                if (e.flags & kLightBlinking1) {
                    brightness = (1.0f - static_cast<float>(rand() & 0x1F) * std::bit_cast<float>(0x3C449BA6u)) * timeFade;
                }
                if ((e.flags & kLightBlinking2) && ((seed + in.frameCounter) & 3) != 0) {
                    brightness = 0.0f;
                }
                if (e.flags & kLightBlinking3) {
                    const std::uint32_t phase = (in.frameCounter + seed) & 0x3F;
                    if (phase != 0) {
                        brightness = phase == 1 ? brightness * 0.5f : 0.0f;
                    }
                }
                float sizeMult = 1.0f;
                if (entity.modelIndex == 464) { // MODEL_RCBARON
                    brightness = brightness * std::bit_cast<float>(0x3FF33333u);
                    sizeMult = 2.0f;
                }
                timeFade = in.spriteBrightness * brightness * std::bit_cast<float>(0x3DCCCCCDu);
                CoronaRequest r;
                r.id = idBase + c;
                r.red = static_cast<std::uint8_t>(Ftol(static_cast<float>(e.red) * timeFade));
                r.green = static_cast<std::uint8_t>(Ftol(static_cast<float>(e.green) * timeFade));
                r.blue = static_cast<std::uint8_t>(Ftol(static_cast<float>(e.blue) * timeFade));
                r.intensity = static_cast<std::uint8_t>(Ftol(lightFade * 255.0f));
                r.position = position;
                r.size = sizeMult * e.coronaSize;
                r.range = e.coronaFarClip;
                r.texture = e.coronaTexture;
                r.flareType = e.flareType;
                r.reflectionType = e.reflection;
                r.checkLos = (e.flags & kLightCheckObstacles) != 0;
                r.neonFade = (e.flags & kLightOnlyLongDistance) != 0;
                r.pullTowardsCamera = std::bit_cast<float>(0x3F4CCCCDu);
                r.fadeSpeed = 15.0f;
                r.onlyFromBelow = (e.flags & kLightOnlyFromBelow) != 0;
                r.whiteCore = (e.flags & kLightUpdateHeightAboveGround) != 0;
                coronas.RegisterCorona(r);
            }
        }
        if (!registered) {
            if (applyOn) {
                // 0x6FCE71: the light's off state, a black corona in the same slot.
                CoronaRequest r;
                r.id = idBase + c;
                r.intensity = 255;
                r.position = position;
                r.size = e.coronaSize;
                r.range = e.coronaFarClip;
                r.texture = e.coronaTexture;
                r.flareType = e.flareType;
                r.reflectionType = e.reflection;
                r.checkLos = (e.flags & kLightCheckObstacles) != 0;
                r.neonFade = (e.flags & kLightOnlyLongDistance) != 0;
                r.pullTowardsCamera = 1.5f;
                r.fadeSpeed = 15.0f;
                coronas.RegisterCorona(r);
            } else if (updateCoors) {
                coronas.UpdateCoronaCoors(idBase + c, position, e.coronaFarClip, 0.0f);
            }
        }
        if (pointLights) {
            AddPointLights(*pointLights, e, position, applyLight, lightFade, timeFade);
        }
        if (shadows) {
            AddLightShadow(*shadows, e, position, idBase + c, applyLight, applyOn, timeFade);
        }
        if (outcomes) {
            outcomes[index] = {applyLight, applyOn, updateCoors};
        }
    }
}

}
