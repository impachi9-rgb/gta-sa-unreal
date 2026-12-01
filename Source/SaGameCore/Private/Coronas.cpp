#include "Coronas.h"

#include "ExeTablesInternal.h"

#include <bit>
#include <cmath>

namespace sa::coronas {
namespace {

// _ftol (0x821B40): truncation towards zero.
std::int32_t Ftol(float value) {
    return static_cast<std::int32_t>(value);
}

std::uint8_t FtolByte(float value) {
    return static_cast<std::uint8_t>(Ftol(value));
}

Corona* FindById(std::array<Corona, kMaxCoronas>& coronas, std::uint32_t id) {
    // 0x6FC2E0: the first slot with the id, in slot order.
    for (auto& corona : coronas) {
        if (corona.id == id) {
            return &corona;
        }
    }
    return nullptr;
}

struct FlareDefinition {
    float position;
    float size;
    std::int16_t red, green, blue;
    std::int16_t intensity;
    std::int16_t sprite; // 0 ends the list
};

// SunFlareDef (0x8D4B68) and HeadLightsFlareDef (0x8D4D88): 27 rows of 0x14 bytes each, the last
// one ending the list. Read from the player's executable (ExeTables.h); until then both lists are
// empty (sprite 0).
using FlareList = std::array<FlareDefinition, 27>;
FlareList gSunFlare{};        // per-process: read once from the player's executable
FlareList gHeadLightsFlare{}; // per-process: read once from the player's executable

bool ReadFlareList(ExeReader& reader, std::uint32_t address, FlareList& list) {
    for (std::uint32_t i = 0; i < list.size(); ++i) {
        const std::uint32_t row = address + 0x14 * i;
        FlareDefinition& flare = list[i];
        flare.position = reader.F32(row);
        flare.size = reader.F32(row + 4);
        flare.red = reader.I16(row + 8);
        flare.green = reader.I16(row + 10);
        flare.blue = reader.I16(row + 12);
        flare.intensity = reader.I16(row + 14);
        flare.sprite = reader.I16(row + 16);
        // Only the last row has no sprite.
        if ((flare.sprite == 0) != (i + 1 == list.size())) {
            return false;
        }
    }
    return reader.Ok();
}

} // namespace

void Coronas::RegisterCorona(const CoronaRequest& r, const Vector3& camera, const Matrix* attachedMatrix) {
    Vector3 world = r.position;
    if (r.attachTo >= 0 && attachedMatrix) {
        world = TransformPoint(*attachedMatrix, r.position);
    }
    const float dx = camera.x - world.x;
    const float dy = camera.y - world.y;
    if (r.range * r.range < dx * dx + dy * dy) {
        return;
    }
    std::uint8_t intensity = r.intensity;
    if (r.neonFade) {
        // 0x6FC25C: (dz^2 + dy^2) + dx^2 in the x87 stack order.
        const float dz = camera.z - world.z;
        const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
        if (distance < 35.0f) {
            return;
        }
        if (distance < 50.0f) {
            // 0x6FC2B3: (d - 35) * intensity * 0.06666667 (0x863E0C).
            intensity = FtolByte((distance - 35.0f) * static_cast<float>(intensity) * std::bit_cast<float>(0x3D888889u));
        }
    }
    Corona* corona = FindById(coronas, r.id);
    if (!corona) {
        if (intensity == 0) {
            return;
        }
        for (auto& slot : coronas) {
            if (slot.id == 0) {
                corona = &slot;
                break;
            }
        }
        if (!corona) {
            return;
        }
        corona->fadedIntensity = r.fullBrightAtStart ? 255 : 0;
        corona->offScreen = true;
        corona->hasValidHeightAboveGround = false;
        ++numCoronas;
        corona->justCreated = true;
        corona->id = r.id;
    } else if (corona->fadedIntensity == 0 && intensity == 0) {
        corona->id = 0;
        --numCoronas;
        return;
    }
    corona->red = r.red;
    corona->green = r.green;
    corona->blue = r.blue;
    corona->intensity = intensity;
    corona->position = r.position;
    corona->size = r.size;
    corona->angle = r.normalAngle;
    corona->farClip = r.range;
    corona->texture = r.texture;
    corona->flareType = r.flareType;
    corona->reflectionType = r.reflectionType;
    corona->registeredThisFrame = true;
    corona->checkObstacles = r.checkLos;
    corona->nearClip = r.pullTowardsCamera;
    corona->fadeSpeed = r.fadeSpeed;
    corona->flashWhileFading = r.neonFade;
    corona->onlyFromBelow = r.onlyFromBelow;
    corona->drawWithWhiteCore = r.whiteCore;
    corona->attached = r.attachTo >= 0;
    corona->attachedTo = r.attachTo;
}

void Coronas::UpdateCoronaCoors(std::uint32_t id, const Vector3& position, float range, float normalAngle,
    const Vector3& camera) {
    const float dx = camera.x - position.x;
    const float dy = camera.y - position.y;
    if (range * range < dx * dx + dy * dy) {
        return;
    }
    if (Corona* corona = FindById(coronas, id)) {
        corona->position = position;
        corona->angle = normalAngle;
    }
}

void Coronas::Update(const UpdateInputs& in, const std::function<bool(std::int32_t)>& entityExists,
    const std::function<bool(const Vector3&, const Vector3&)>& lineOfSightClear) {
    // 0x6FADF0: LightsMult recovers by 0.03 a frame up to 1.
    lightsMult = in.timeStep * 0.03f + lightsMult;
    if (1.0f < lightsMult) {
        lightsMult = 1.0f;
    }
    std::uint32_t look = in.lookingLeft ? 1u : 0u;
    if (in.lookingRight) {
        look |= 2;
    }
    if (in.lookingBehind) {
        look |= 4;
    }
    if (in.lookDirectionZero) {
        look |= 8;
    }
    if (look == lastCameraLook) {
        changeBrightnessImmediately = changeBrightnessImmediately - 1 < 0 ? 0 : changeBrightnessImmediately - 1;
    } else {
        changeBrightnessImmediately = 3;
    }
    lastCameraLook = look;
    for (auto& c : coronas) {
        if (c.id == 0) {
            continue;
        }
        // CRegisteredCorona::Update (0x6FABF0).
        if (!c.registeredThisFrame) {
            c.intensity = 0;
        }
        if (c.attached && (c.attachedTo < 0 || !entityExists(c.attachedTo))) {
            c.attachedTo = -1;
            c.id = 0;
            --numCoronas;
            continue;
        }
        const float step = in.timeStep * c.fadeSpeed;
        bool visible = false;
        if (!c.checkObstacles) {
            visible = true;
        } else if (!sunBlockedByClouds || c.id != 2) {
            visible = lineOfSightClear(c.position, in.cameraPosition);
        }
        if (visible && !c.offScreen && !(c.onlyFromBelow && c.position.z < in.cameraPosition.z)) {
            const std::uint8_t target = c.intensity;
            const std::uint8_t faded = c.fadedIntensity;
            if (target > faded) {
                // 0x6FACCC: min(target, step + faded).
                const float value = step + static_cast<float>(faded);
                c.fadedIntensity = FtolByte(static_cast<float>(target) < value ? static_cast<float>(target) : value);
                if (changeBrightnessImmediately != 0) {
                    c.fadedIntensity = target;
                }
            } else if (target < faded) {
                // 0x6FAD04: max(target, faded - step).
                const float value = static_cast<float>(faded) - step;
                c.fadedIntensity = FtolByte(static_cast<float>(target) > value ? static_cast<float>(target) : value);
                if (changeBrightnessImmediately != 0) {
                    c.fadedIntensity = target;
                }
            }
            if (c.id == 2) {
                // 0x6FAD55: the visible sun dims the lights of peds, cars and objects to 0.6.
                const float value = lightsMult - in.timeStep * 0.06f;
                lightsMult = 0.6f < value ? value : std::bit_cast<float>(0x3F19999Au);
            }
        } else {
            // 0x6FAD8C: max(0, faded - step).
            const float value = static_cast<float>(c.fadedIntensity) - step;
            c.fadedIntensity = FtolByte(0.0f < value ? value : 0.0f);
        }
        if (c.fadedIntensity == 0 && !c.justCreated) {
            c.id = 0;
            --numCoronas;
        }
        c.justCreated = false;
        c.registeredThisFrame = false;
    }
}

void Coronas::Render(const RenderInputs& in, const CalcScreenCoorsFn& calc,
    const std::function<Vector3(const Corona&)>& worldPosition, const std::function<std::int32_t()>& rand,
    const std::function<bool(const Vector3&, const Vector3&)>& flareBlocked, std::vector<CoronaSprite>& sprites,
    std::vector<FlareSprite>& flares) {
    // The depth test render state and the loop's copy of it (both on before the loop). The flares
    // turn the state off and on again without updating the copy (0x6FB314, 0x6FB47E).
    bool zTestState = true;
    bool zTestCopy = true;
    for (std::int32_t slot = 0; slot < kMaxCoronas; ++slot) {
        Corona& c = coronas[static_cast<std::size_t>(slot)];
        if (c.id == 0 || (c.fadedIntensity == 0 && c.intensity == 0)) {
            continue;
        }
        const Vector3 position = worldPosition(c);
        ScreenPoint screen = calc(position);
        if (!screen.ok) {
            c.offScreen = true;
            continue;
        }
        c.offScreen = screen.x < 0.0f || screen.y < 0.0f || in.rasterWidth < screen.x || in.rasterHeight < screen.y;
        if (c.fadedIntensity == 0 || !(screen.z < c.farClip)) {
            continue;
        }
        // 0x6FB085: full intensity up to half the far clip, then linearly down to 0.
        const float recipZ = 1.0f / screen.z;
        const float half = c.farClip * 0.5f;
        float fade = 1.0f;
        if (!(screen.z < half)) {
            fade = 1.0f - (screen.z - half) / half;
        }
        const auto intensity = static_cast<std::int16_t>(Ftol(static_cast<float>(c.fadedIntensity) * fade));
        // 0x6FB0D9: on for a corona without the obstacle check, off for one with it, set only
        // when the copy differs.
        if (!c.checkObstacles) {
            if (!zTestCopy) {
                zTestState = true;
                zTestCopy = true;
            }
        } else if (zTestCopy) {
            zTestState = false;
            zTestCopy = false;
        }
        if (c.texture != kTextureNone) {
            // 0x6FB178 forces the depth test on before the sprite. SilentPatch nops that call
            // (0x6FB17C, "PS2 sun"): the sprite keeps the state set above.
            if (!in.silentPatchCoronaZTest) {
                zTestState = true;
            }
            // 0x6FB122: fog stretches the corona vertically and dims it.
            const float depth = screen.z < 40.0f ? screen.z : 40.0f;
            const float scale = depth * in.foggyness * 0.025f + 1.0f;
            // 0x6FB1BE: the sprite sits nearClip metres closer to the camera.
            Vector3 toCamera{position.x - in.cameraPosition.x, position.y - in.cameraPosition.y,
                position.z - in.cameraPosition.z};
            const float length = std::sqrt(toCamera.x * toCamera.x + toCamera.y * toCamera.y + toCamera.z * toCamera.z);
            if (length > 0.0f) {
                // CVector::Normalise (0x59C910): 1 / length times each axis.
                const float recip = 1.0f / length;
                toCamera = {toCamera.x * recip, toCamera.y * recip, toCamera.z * recip};
            } else {
                toCamera = {1.0f, 0.0f, 0.0f};
            }
            const Vector3 pulled{position.x - toCamera.x * c.nearClip, position.y - toCamera.y * c.nearClip,
                position.z - toCamera.z * c.nearClip};
            // 0x6FB15D stores 0.95 of the far plane as the sun core's depth, but the second
            // CalcScreenCoors overwrites it: the sprite takes the pulled point's depth.
            const ScreenPoint p = calc(pulled);
            const float spriteZ = p.z;
            // 0x6FB24E: the pulled point's screen coordinates overwrite the corona's; the lens flare
            // below starts from them.
            screen.x = p.x;
            screen.y = p.y;
            screen.z = p.z;
            if (p.ok) {
                const float recipScale = 1.0f / scale;
                const std::uint8_t red = FtolByte(static_cast<float>(c.red) * recipScale);
                const std::uint8_t green = FtolByte(static_cast<float>(c.green) * recipScale);
                const std::uint8_t blue = FtolByte(static_cast<float>(c.blue) * recipScale);
                // CSprite::RenderOneXLUSprite_Rotate_Aspect (0x70D490): fades out between 2.3 and
                // 1.3 metres in front of the camera, then the vertex colour is colour * intensity / 256.
                std::int32_t r = red, g = green, b = blue, i = intensity;
                bool drawn = true;
                if (spriteZ < 2.3f) {
                    if (spriteZ < 1.3f) {
                        drawn = false;
                    } else {
                        const std::int32_t k = Ftol((spriteZ - 1.3f) * 255.0f);
                        r = (r * k) >> 8;
                        g = (g * k) >> 8;
                        b = (b * k) >> 8;
                        i = static_cast<std::int16_t>((i * k) >> 8);
                    }
                }
                // 0x70D5A0: nothing is drawn when all four corners lie off one side of the screen
                // (RsGlobal.maximumWidth/Height, the raster's size in the game).
                const float halfWidth = p.w * c.size;
                const float halfHeight = scale * c.size * p.h; // 0x6FB2BA: (scale * size) * h
                const float left = p.x - halfWidth, right = halfWidth + p.x;
                const float top = p.y - halfHeight, bottom = halfHeight + p.y;
                if (right < 0.0f || bottom < 0.0f || in.rasterWidth < left || in.rasterHeight < top) {
                    drawn = false;
                }
                if (drawn) {
                    CoronaSprite sprite;
                    sprite.slot = slot;
                    sprite.texture = c.texture;
                    sprite.point = pulled;
                    sprite.x = p.x;
                    sprite.y = p.y;
                    sprite.z = spriteZ;
                    sprite.halfWidth = halfWidth;
                    sprite.halfHeight = halfHeight;
                    sprite.recipZ = recipZ * 20.0f;
                    sprite.red = static_cast<std::uint8_t>(((r & 0xFF) * i) >> 8);
                    sprite.green = static_cast<std::uint8_t>(((g & 0xFF) * i) >> 8);
                    sprite.blue = static_cast<std::uint8_t>(((b & 0xFF) * i) >> 8);
                    sprite.alpha = 255;
                    sprite.zTest = zTestState;
                    sprites.push_back(sprite);
                }
            }
        }
        if (c.flareType == kFlareNone) {
            continue;
        }
        const FlareDefinition* def = (c.flareType == kFlareSun ? gSunFlare : gHeadLightsFlare).data();
        // 0x6FB314 off for the flares, 0x6FB47E on after them; the loop's copy keeps its value.
        zTestState = true;
        // 0x6FB319: rand in [0.7, 1) times the faded intensity over 65536 (the colour mults are
        // fixed point over 256).
        const float variation = (static_cast<float>(rand()) * std::bit_cast<float>(0x38000100u) * 0.3f + 0.7f) *
            static_cast<float>(c.fadedIntensity) * std::bit_cast<float>(0x37800000u);
        const float centreX = static_cast<float>(static_cast<std::int32_t>(in.rasterWidth) / 2);
        const float centreY = static_cast<float>(static_cast<std::int32_t>(in.rasterHeight) / 2);
        for (; def->sprite != 0; ++def) {
            const std::uint8_t red = FtolByte(static_cast<float>(c.red * def->red) * variation);
            const std::uint8_t green = FtolByte(static_cast<float>(c.green * def->green) * variation);
            const std::uint8_t blue = FtolByte(static_cast<float>(c.blue * def->blue) * variation);
            if (flareBlocked(position, in.cameraPosition)) {
                continue;
            }
            FlareSprite flare;
            flare.slot = slot;
            flare.x = (screen.x - centreX) * def->position + centreX;
            flare.y = (screen.y - centreY) * def->position + centreY;
            flare.halfSize = def->size * 4.0f;
            flare.red = red;
            flare.green = green;
            flare.blue = blue;
            flare.intensity = 255;
            flares.push_back(flare);
        }
        // 0x6FB483: the coloured headlight flare of CWeather::HeadLightsSpectrum is not ported
        // (the weather value is not kept); with a spectrum of 0 it draws nothing.
    }
}

void CoronasSink::RegisterCorona(const CoronaRequest& request) {
    const Matrix* matrix = request.attachTo >= 0 && matrixOf_ ? matrixOf_(request.attachTo) : nullptr;
    if (request.attachTo >= 0 && !matrix) {
        return; // the entity is gone
    }
    coronas_.RegisterCorona(request, camera_, matrix);
}

void CoronasSink::UpdateCoronaCoors(std::uint32_t id, const Vector3& position, float range, float normalAngle) {
    coronas_.UpdateCoronaCoors(id, position, range, normalAngle, camera_);
}

void DoSunAndMoon(Coronas& coronas, const SunInputs& in, const CalcScreenCoorsFn& calc) {
    // 0x6FC5A8 FLD CDraw::ms_fFarClipZ, 0x6FC5AE FMUL 0.95 (0x858EF0). SilentPatch 1.1.33.1's
    // SunSizeHack (on in its default ini; the release in the reference installs, bug 15) points
    // the FMUL at its own 0.665 and the FLD at min(ms_fFarClipZ, 1500): the sun at 997.5 m for a
    // far clip of 1500 instead of 1425 m, so it is larger on screen. (SilentPatch's later source,
    // min(far clip, 600) x 0.95, is not what the reference runs: docs/notes/dawn-colours.ru.md.)
    const float farClip = in.silentPatchSunSize ? std::min(in.farClip, 1500.0f) : in.farClip;
    const float distance = farClip * (in.silentPatchSunSize ? std::bit_cast<float>(0x3F2A3D71u) : 0.95f);
    const Vector3 position{in.vectorToSun.x * distance + in.cameraPosition.x,
        in.vectorToSun.y * distance + in.cameraPosition.y, in.vectorToSun.z * distance + in.cameraPosition.z};
    if (!in.canSeeOutside) {
        return;
    }
    if (-0.1f < in.vectorToSun.z) {
        CoronaRequest core;
        core.id = 1;
        core.red = static_cast<std::uint8_t>(in.sunCoreRed);
        core.green = static_cast<std::uint8_t>(in.sunCoreGreen);
        core.blue = static_cast<std::uint8_t>(in.sunCoreBlue);
        core.intensity = 255;
        core.position = position;
        // 2.7335 (0x872534) and 999999.88 (0x497423FE).
        core.size = in.sunSize * std::bit_cast<float>(0x402EF1AAu);
        core.range = std::bit_cast<float>(0x497423FEu);
        core.texture = kShinyStar;
        core.pullTowardsCamera = 1.5f;
        core.fadeSpeed = 15.0f;
        coronas.RegisterCorona(core, in.cameraPosition, nullptr);
        if (0.0f < in.vectorToSun.z && in.currArea == 0) {
            CoronaRequest corona = core;
            corona.id = 2;
            corona.red = static_cast<std::uint8_t>(in.sunCoronaRed);
            corona.green = static_cast<std::uint8_t>(in.sunCoronaGreen);
            corona.blue = static_cast<std::uint8_t>(in.sunCoronaBlue);
            corona.size = in.sunSize * 6.0f;
            corona.flareType = kFlareSun;
            corona.checkLos = true;
            coronas.RegisterCorona(corona, in.cameraPosition, nullptr);
        }
    }
    const ScreenPoint screen = calc(position);
    if (screen.ok) {
        coronas.sunScreenX = screen.x;
        coronas.sunScreenY = screen.y;
    } else {
        coronas.sunScreenX = 1000000.0f;
        coronas.sunScreenY = 1000000.0f;
    }
}

SunInputs SunInputsFromTimeCycle(const TimeCycle& cycle) {
    SunInputs in;
    const ColourSet& c = cycle.Current();
    in.vectorToSun = cycle.VectorToSun();
    in.sunCoreRed = c.sunCoreRed;
    in.sunCoreGreen = c.sunCoreGreen;
    in.sunCoreBlue = c.sunCoreBlue;
    in.sunCoronaRed = c.sunCoronaRed;
    in.sunCoronaGreen = c.sunCoronaGreen;
    in.sunCoronaBlue = c.sunCoronaBlue;
    in.sunSize = c.sunSize;
    return in;
}

ScreenPoint CalcScreenCoors(const SpriteCamera& cam, const Vector3& point) {
    const Vector3 d{point.x - cam.position.x, point.y - cam.position.y, point.z - cam.position.z};
    ScreenPoint out;
    // The view-space point is written before the clip tests, as 0x70CE60 does.
    out.x = d.x * cam.right.x + d.y * cam.right.y + d.z * cam.right.z;
    out.y = d.x * cam.up.x + d.y * cam.up.y + d.z * cam.up.z;
    out.z = d.x * cam.forward.x + d.y * cam.forward.y + d.z * cam.forward.z;
    if (!(cam.nearClip + 1.0f < out.z) || !(out.z < cam.farClip)) {
        return out;
    }
    const float recip = 1.0f / out.z;
    out.x = cam.rasterWidth * (0.5f + out.x * recip * 0.5f / cam.viewWindowX);
    out.y = cam.rasterHeight * (0.5f - out.y * recip * 0.5f / cam.viewWindowY);
    out.w = cam.rasterWidth * recip / cam.fovDegrees * 70.0f;
    out.h = cam.rasterHeight * recip / cam.fovDegrees * 70.0f;
    out.ok = true;
    return out;
}

}

namespace sa::exe_tables {

bool LoadCoronaFlares(ExeReader& reader) {
    coronas::FlareList sun{}, headLights{};
    if (!coronas::ReadFlareList(reader, 0x8D4B68, sun) || !coronas::ReadFlareList(reader, 0x8D4D88, headLights)) {
        return false;
    }
    coronas::gSunFlare = sun;
    coronas::gHeadLightsFlare = headLights;
    return true;
}

}
