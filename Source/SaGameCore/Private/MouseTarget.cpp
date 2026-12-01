#include "MouseTarget.h"

#include "FollowCameraMath.h"

#include <cmath>

// CPlayerPed::Compute3rdPersonMouseTarget (0x60B650) and DrawTriangleForMouseRecruitPed
// (0x60BA80) from the gta_sa.exe 1.0 US disassembly (x87 at precision control 24: every
// operation is a float one); gta-reversed served as the map of names.
namespace sa {

namespace {

using follow_camera::Bits;

constexpr std::int32_t kTaskReactToGunAimedAt = 0x259;

// _ftol (0x821B40): truncation towards zero; the caller keeps the low byte.
std::uint8_t FtolByte(float v) { return static_cast<std::uint8_t>(static_cast<std::int32_t>(v)); }

}

MouseTargetResult Compute3rdPersonMouseTarget(MouseTargetState& state, const MouseTargetInputs& in,
                                              MouseTargetWorld& world) {
    MouseTargetResult r;
    std::int32_t target = -1;
    if (in.useMouse3rdPerson) {
        const float range = in.targetRange;
        const Vector3 position = in.playerPosition;
        Vector3 source, aim;
        if (!in.weaponIsNotMelee) {
            // 0x60B70D: the camera's line, started at the ped's plane when the camera is
            // behind it, range long.
            source = in.cameraSource;
            const Vector3 f = in.cameraFront;
            const float dz = source.z - position.z, dy = source.y - position.y, dx = source.x - position.x;
            const float behind = (f.y * dy + f.z * dz) + dx * f.x;
            if (behind < 0.0f) {
                source = {source.x - behind * f.x, source.y - f.y * behind, source.z - f.z * behind};
            }
            aim = {source.x + f.x * range, f.y * range + source.y, f.z * range + source.z};
        } else {
            world.Find3rdPersonCamTargetVector(range, position, source, aim);
        }
        r.lineSource = source;
        r.lineTarget = aim;
        std::int32_t hit = -1;
        if (world.ProcessLineOfSight(source, aim, hit) && hit != -1 && hit != in.player && world.IsAlive(hit)) {
            target = hit;
        }
    }
    if (target != -1) {
        r.found = true;
        state.ped = target;
        state.keepUntil = in.timeInMilliseconds + 1000u;
        // 0x60B8C2: the rest only for a gun that aims.
        if (in.stdFireIsMelee || !in.canAim) {
            return r;
        }
        if (!world.IsInSeeingRange(target, in.playerPosition)) {
            return r;
        }
        if (world.FirstPrimaryTaskType(target) == kTaskReactToGunAimedAt) {
            return r;
        }
        r.say = in.weaponType != 0x17;
        if (!world.HasGroup(target)) {
            r.aimEventToPed = true;
        } else if (!world.InPlayersGroup(target)) {
            r.aimEventToGroup = true;
        }
        return r;
    }
    // 0x60BA5A: unsigned compare of the kept time.
    if (state.ped != -1 && state.keepUntil < in.timeInMilliseconds) {
        state.ped = -1;
        r.cleared = true;
    }
    return r;
}

MouseTargetTriangle MouseTargetTriangleFor(const MouseTargetTriangleInputs& in) {
    MouseTargetTriangle t;
    // 0x60BAF4: green with full health, red with none; black when dead.
    float ratio = in.health / in.maxHealth;
    std::uint8_t red = 0, green = 0, blue = 0;
    if (ratio > 1.0f || ratio > 0.0f) {
        if (ratio > 1.0f) {
            ratio = 1.0f;
        }
        const float inverse = 1.0f - ratio;
        const float ratioZero = ratio * 0.0f;
        red = FtolByte(inverse * 255.0f + ratioZero);
        const float inverseZero = inverse * 0.0f;
        green = FtolByte(ratio * 255.0f + inverseZero);
        blue = FtolByte(inverseZero + ratioZero);
    }
    // 0x60BB9A: 0.175 m at 10 m and nearer, growing to 1 m at 60 m.
    const Vector3 d{in.pedPosition.x - in.playerPosition.x, in.pedPosition.y - in.playerPosition.y,
                    in.pedPosition.z - in.playerPosition.z};
    float size = std::sqrt(d.z * d.z + d.y * d.y + d.x * d.x) - 10.0f;
    if (!(size > 0.0f)) {
        size = 0.0f;
    }
    size = size * Bits(0x3CA3D70A); // 0.02
    if (1.0f < size) {
        size = 1.0f;
    }
    size = size * Bits(0x3F533333) + Bits(0x3E333333); // 0.825, 0.175
    float sideX, sideY, sideZ;
    if (in.cameraHasMatrix) {
        sideX = in.cameraRight.x * size;
        sideY = in.cameraRight.y * size;
        sideZ = in.cameraRight.z * size;
    } else {
        // 0x60BC30: fcos and fsin of the heading, multiplied unrounded.
        sideX = follow_camera::ToFloat(std::cos(static_cast<double>(in.cameraHeading)) * static_cast<double>(size));
        sideY = follow_camera::ToFloat(std::sin(static_cast<double>(in.cameraHeading)) * static_cast<double>(size));
        sideZ = 0.0f * size;
    }
    const float flat = 0.0f * size;
    const Vector3 p = in.pedPosition;
    const float headZ = p.z + 1.0f;
    Vector3 a, b, c; // the opaque vertex, then the two transparent ones
    if (in.pedType == 7) {
        // 0x60BC82: a gang member to recruit: the point down at the head, the base above.
        a = {p.x, p.y, headZ};
        b = {(p.x - sideX) + flat, flat + (p.y - sideY), (headZ - sideZ) + size};
        c = {(p.x + sideX) + flat, flat + (p.y + sideY), (headZ + sideZ) + size};
    } else {
        // 0x60BD7D: the point up, the base at the head.
        a = {p.x + flat, flat + p.y, headZ + size};
        b = {p.x + sideX, sideY + p.y, headZ + sideZ};
        c = {p.x - sideX, p.y - sideY, headZ - sideZ};
    }
    // 0x60BE41: each vertex a metre towards the camera.
    const auto towards = [&](Vector3& v) {
        Vector3 dir{in.cameraPosition.x - v.x, in.cameraPosition.y - v.y, in.cameraPosition.z - v.z};
        follow_camera::Normalise(dir);
        v = {dir.x + v.x, dir.y + v.y, dir.z + v.z};
    };
    towards(a);
    towards(b);
    towards(c);
    t.vertices = {a, b, c};
    const std::uint32_t rgb = (static_cast<std::uint32_t>(red) << 16) | (static_cast<std::uint32_t>(green) << 8) | blue;
    t.argb = {0xFF000000u | rgb, rgb, rgb};
    return t;
}

}
