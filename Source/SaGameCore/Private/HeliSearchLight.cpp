#include "HeliSearchLight.h"

#include <bit>
#include <cmath>

// CHeli::ProcessControl (0x6C7050) 0x6C705E..0x6C77EC and CHeli::PreRender (0x6C5420)
// 0x6C5459..0x6C54F7, ported from the gta_sa.exe 1.0 US instructions (gta-reversed has both
// unreversed). Floats are the x87's at PC=24: every operation rounds to a float.
namespace sa {
namespace {

constexpr float Bits(std::uint32_t value) { return std::bit_cast<float>(value); }

// CMatrix * CVector (0x59C890): the sums in the executable's order.
Vector3 Transform(const Matrix& m, const Vector3& v) {
    return {m.up.x * v.z + m.forward.x * v.y + m.right.x * v.x + m.position.x,
            m.up.y * v.z + m.right.y * v.x + m.forward.y * v.y + m.position.y,
            m.up.z * v.z + m.right.z * v.x + m.forward.z * v.y + m.position.z};
}

// CVector::Normalise (0x59C910).
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared <= 0.f)) {
        const float reciprocal = 1.f / std::sqrt(squared);
        v = {reciprocal * v.x, reciprocal * v.y, reciprocal * v.z};
    } else {
        v.x = 1.f;
    }
}

}

HeliSearchLightOutputs ProcessHeliSearchLight(HeliSearchLightState& s, const HeliSearchLightInputs& in) {
    HeliSearchLightOutputs out;
    const std::uint32_t now = in.timeInMilliseconds;
    // 0x6C70AA: the driver's horn switches the light.
    if (in.hornJustDown) {
        s.enabled = !s.enabled;
    }
    // 0x6C70C4: no light under a roof (flag 0x20000000) or where it never rains.
    if ((in.physicalFlags & 0x20000000u) != 0 || in.playerNoRain) {
        s.intensity = 0.f;
        return out;
    }
    bool on = false, gunner = false;
    // 0 the light looks ahead of the helicopter, 1 at the player's entity, 2 at the follow entity.
    int aim = 0;
    if (in.heliType == 0x28 && in.playerVehicleSubType != 3 && in.playerVehicleSubType != 4) {
        on = gunner = true; // 0x6C7129: a police helicopter after a player who does not fly
        aim = 1;
    } else if (in.heliType == 0x27 && in.hasFollowEntity && in.followFlag) {
        on = true;
        aim = 2;
    } else if (in.status == 0 && in.modelId == 0x1F1 && s.enabled) {
        on = true; // 0x6C7184: the player's police maverick with the light switched on
    }
    if ((in.physicalFlags & 0x100u) != 0) {
        on = gunner = false;
    }
    s.enabled = on;
    if (!on) {
        return out;
    }

    // 0x6C71B1: the point the light follows and its speed.
    Vector3 point, speed;
    if (aim == 1) {
        point = in.playerEntityPosition;
        speed = in.playerEntitySpeed;
    } else if (aim == 2) {
        point = in.followPosition;
        speed = in.followSpeed;
    } else {
        // 0x6C71DC: 10 m ahead and 30 m below.
        const Matrix& m = in.matrix;
        const float upX = m.up.x * Bits(0xC1F00000), upY = m.up.y * Bits(0xC1F00000), upZ = m.up.z * Bits(0xC1F00000);
        const float aheadX = m.forward.x * Bits(0x41200000);
        const float aheadY = m.forward.y * Bits(0x41200000);
        const float aheadZ = m.forward.z * Bits(0x41200000);
        point = {aheadX + m.position.x + upX, aheadY + m.position.y + upY, aheadZ + m.position.z + upZ};
        speed = in.moveSpeed;
    }

    // 0x6C72A4: one history point a second, 100 steps of speed ahead of the target.
    std::int32_t elapsed = static_cast<std::int32_t>(now - s.historyTime);
    if (elapsed > 1000) {
        const float leadX = speed.x * Bits(0x42C80000);
        const float leadY = speed.y * Bits(0x42C80000);
        std::uint32_t count = (static_cast<std::uint32_t>(elapsed) - 1001u) / 1000u + 1u;
        elapsed = elapsed + static_cast<std::int32_t>(count) * -1000;
        do {
            for (int i = 5; i > 0; --i) {
                s.historyX[i] = s.historyX[i - 1];
                s.historyY[i] = s.historyY[i - 1];
            }
            s.historyTime = s.historyTime + 1000u;
            s.historyX[0] = leadX + point.x;
            s.historyY[0] = point.y + leadY;
        } while (--count != 0);
    }
    // 0x6C7352: between the second and third points by the time since the newest.
    const float newer = static_cast<float>(static_cast<double>(elapsed) * Bits(0x3A83126F)); // FILD, FMUL
    const float older = 1.f - newer;
    const float lightX = older * s.historyX[2] + newer * s.historyX[1];
    const float lightY = older * s.historyY[2] + newer * s.historyY[1];
    s.target = {lightX, lightY, point.z};

    // 0x6C73BD: full light within 40 m (2D) of the helicopter, none beyond 60.
    const Vector3& p = in.matrix.position;
    const float dy = lightY - p.y, dx = lightX - p.x;
    const float distance = std::sqrt(dy * dy + dx * dx);
    if (distance > Bits(0x42700000)) {
        s.intensity = 0.f;
    } else if (distance < Bits(0x42200000)) {
        s.intensity = 1.f;
    } else {
        s.intensity = 1.f - (distance - Bits(0x42200000)) * Bits(0x3D4CCCCD);
    }
    // 0x6C743B: the gunner keeps the target while the light is strong and within 7 m of it.
    const float offX = point.x - lightX;
    const float offY = point.y - lightY;
    if (s.intensity < Bits(0x3F666666) || offY * offY + offX * offX > Bits(0x42440000)) {
        s.lastSightTime = now;
        s.nextShotTime = now;
    } else if (now > s.closeTime) {
        s.closeTime = static_cast<std::uint32_t>(in.random() & 0xFFF) + now + 0x1194u;
    }
    if (!gunner) {
        return out;
    }

    // 0x6C74C3: the wait before the first shot by the wanted level.
    std::int32_t wait;
    switch (in.wantedLevel) {
    case 0: case 1: case 2: wait = 999999; break;
    case 3: wait = 10000; break;
    case 4: wait = 5000; break;
    case 5: wait = 3500; break;
    case 6: wait = 2000; break;
    default:
        // 0x6C750F: the executable reuses the stack slot of the x offset as an integer.
        wait = std::bit_cast<std::int32_t>(offX);
        break;
    }
    if (in.wantedLevel != 0) {
        out.sayPedless = true;
    }
    if (in.noPolice) {
        wait = wait / 2;
    }
    if (in.playerVehicleSubType != -1) {
        wait = 5000; // 0x6C756F: the target (FindPlayerEntity) is a vehicle, not the player ped
    }
    if ((in.wantedFlags & 7u) != 0) {
        s.lastSightTime = now;
        s.nextShotTime = now;
        return out;
    }
    // 0x6C758E: the gun under the nose.
    const Vector3 gun = Transform(in.matrix, Vector3{0.f, Bits(0x40600000), Bits(0xBF800000)});
    const std::uint32_t ready = s.lastSightTime + static_cast<std::uint32_t>(wait);
    if (now > ready && !(in.previousTimeInMilliseconds > ready)) {
        // 0x6C75D7: on the first step past the wait the gunner needs a clear line.
        if (!in.lineOfSightClear(gun, point)) {
            s.lastSightTime = now;
            s.nextShotTime = now;
        }
    }
    if (now > s.lastSightTime + static_cast<std::uint32_t>(wait) && now > s.nextShotTime) {
        // 0x6C7630: a round at the target scattered by up to 2.56 m.
        Vector3 end = point;
        end.x = static_cast<float>((in.random() & 0xFF) - 0x80) * Bits(0x3CA3D70A) + end.x;
        end.y = static_cast<float>((in.random() & 0xFF) - 0x80) * Bits(0x3CA3D70A) + end.y;
        Vector3 direction{point.x - gun.x, point.y - gun.y, point.z - gun.z};
        Normalise(direction);
        const float stepX = direction.x * Bits(0x40400000);
        const float stepY = direction.y * Bits(0x40400000);
        const float stepZ = direction.z * Bits(0x40400000);
        end = {stepX + end.x, stepY + end.y, end.z + stepZ};
        out.fired = true;
        out.shotStart = {stepX + gun.x, gun.y + stepY, gun.z + stepZ};
        out.shotEnd = end;
        // 0x6C778D: the next shot in 400 ms, or 150 ms with 85 % chance.
        s.nextShotTime = in.randomUnit() < Bits(0x3E19999A) ? now + 0x190u : now + 0x96u;
    }
    return out;
}

HeliSearchLightSource HeliSearchLightPreRender(const HeliSearchLightState& state, const Matrix& matrix,
                                               bool clockInNightRange) {
    HeliSearchLightSource light;
    if (state.enabled && 0.f < state.intensity && clockInNightRange) {
        light.shining = true;
        light.source = Transform(matrix, Vector3{0.f, Bits(0x40600000), Bits(0xBE99999A)});
        light.target = state.target;
        light.intensity = state.intensity;
    }
    return light;
}

}
