#include "DamageAnim.h"

#include <cmath>

// CEventDamage::ComputeDeathAnim (0x4B3A60 .. 0x4B3EF3) and ComputeDamageAnim (0x4B3FC0 ..
// 0x4B4826) from the gta_sa.exe 1.0 US disassembly; gta-reversed served as the map of names.
// Products and sums are floats, as the x87 unit at precision control 24 rounds them.
namespace sa {

namespace {

constexpr std::int32_t kNoAnimation = 0xBF;
constexpr std::int32_t kTaskFall = 0xCF, kTaskGetUp = 0xCD;
constexpr float kRandScale = 3.05175781e-05f; // 0x858B14, 1/32768

// CVector2D::Normalise (0x44E480): x becomes 1 when the length is not positive.
void Normalise2D(float& x, float& y) {
    const float squared = x * x + y * y;
    if (squared > 0.0f) {
        const float reciprocal = 1.0f / std::sqrt(squared);
        x = reciprocal * x;
        y = reciprocal * y;
    } else {
        x = 1.0f;
    }
}

// CGeneral::GetRandomNumberInRange(min, max) (0x407180).
std::int32_t RandomInRange(std::int32_t min, std::int32_t max, const DamageAnimWorld& w) {
    const float scaled = static_cast<float>(w.rand() & 0xFFFF) * kRandScale;
    return static_cast<std::int32_t>(scaled * static_cast<float>(max - min)) + min;
}

// The player's hit animation delay: m_nTimeInMilliseconds + delay as a float, truncated (_ftol).
std::uint32_t DelayedTime(std::uint32_t now, float delay) {
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(static_cast<float>(static_cast<double>(now) + delay)));
}

// The horizontal direction from the ped to the source (the exe reads the position of a null
// source from the zero page: the origin).
void TowardsSource(const DamageAnimPed& ped, const DamageAnimSource& source, float& x, float& y) {
    const Vector3 from = source.present ? source.position : Vector3{};
    x = from.x - ped.position.x;
    y = from.y - ped.position.y;
    Normalise2D(x, y);
}

}

DamageAnimResult ComputeDeathAnim(DamageAnimEvent& e, const DamageAnimPed& ped, const DamageAnimSource& source,
                                  bool makeAbortable, const DamageAnimWorld& w) {
    DamageAnimResult result;
    e.animGroup = 0;
    e.animId = 0xF;
    e.animBlend = 4.0f;
    e.animSpeed = 1.0f;
    float force = 0.0f;
    if (ped.inVehicle || (makeAbortable && ped.hasActiveTask && !ped.activeTaskAbortable)) {
        e.animId = kNoAnimation;
        return result;
    }
    if (e.weapon == 0x35 || (ped.submergedInWater && !ped.isStanding)) {
        e.animId = 0x8C; // drown
        return result;
    }
    const bool fight = source.present && source.isPed && source.fighting;
    // 0x4B3B5C: a ped already down on the floor gets the floor hit.
    if (ped.position.z - 0.2f > ped.headZ && (ped.simplestTaskType == kTaskFall || ped.simplestTaskType == kTaskGetUp)) {
        e.fallDown = true;
        e.animId = ped.frontAnim ? 0x27 : 0x24;
        return result;
    }
    const std::uint8_t dir = e.direction;
    if (dir == 0 && fight && source.comboSetFlag && source.comboSet >= 4 && source.currentMove <= 2) {
        e.animGroup = source.comboAnimGroup;
        e.animId = source.currentMove + 0xDB;
        e.animBlend = 16.0f;
        force = 1.0f;
    } else {
        const std::int32_t weapon = e.weapon;
        const auto knockOut = [&](std::uint8_t d) {
            switch (d) {
            case 0: e.animId = 0x18; break;
            case 1: e.animId = 0x19; break;
            case 2: e.animId = 0x1A; break;
            case 3: e.animId = 0x1B; break;
            default: break;
            }
        };
        bool melee = false;
        bool shot = false;
        switch (weapon) {
        case 0: case 1: case 3: case 9: case 46: force = 0.5f; melee = true; break;
        case 2: case 5: case 6: case 7: case 8: case 10: force = 1.5f; melee = true; break;
        case 4: case 11: case 12: case 13: case 14: case 15: melee = true; break;
        case 24: force = 1.0f; shot = true; break;
        case 25: case 26: case 27: case 38: force = 2.0f; shot = true; break;
        case 30: case 31: force = 0.5f; shot = true; break;
        case 22: case 23: case 28: case 29: case 32: case 33: case 34: case 52: shot = true; break;
        case 17: case 18: case 37: case 41: case 42: e.animId = 0xF; break;
        case 16: case 35: case 36: case 39: case 51: knockOut(dir); break;
        case 54: e.animId = 0x11; break;
        case 49: case 50:
            // Run over or rammed: the arm hit decides the side the ped goes down on.
            if (dir == 0) {
                e.animId = e.piece == 5 ? 0x16 : e.piece == 6 ? 0x17 : 0x1A;
            } else if (dir == 1) {
                e.animId = 0x19;
            } else if (dir == 2) {
                e.animId = e.piece == 5 ? 0x16 : e.piece == 6 ? 0x17 : 0x18;
            } else if (dir == 3) {
                e.animId = 0x1B;
            }
            break;
        case 53: e.animId = 0x8C; break;
        default: break;
        }
        if (melee) {
            if (e.forceDeath) {
                e.animId = 0x13;
                force = 0.0f;
            } else {
                knockOut(dir);
            }
            if (source.present && source.isPed && source.hasPlayerData) {
                force = source.adrenaline ? force * 5.0f : w.fatAndMuscleModifier * force;
            }
        }
        if (shot) {
            if (e.forceDeath) {
                e.animId = 0xF;
                force = 0.0f;
            } else if (force > 0.0f) {
                knockOut(dir);
            } else {
                e.animId = 0xF;
            }
        }
    }
    if (w.megaPunchCheat && (e.weapon == 0 || e.weapon == 1 || e.weapon == 0x2E)) {
        force = force * 20.0f;
    }
    if (force > 0.0f && source.present) {
        const float scale = force * -5.0f;
        float x, y;
        TowardsSource(ped, source, x, y);
        result.forceApplied = true;
        result.force = {x * scale, scale * y, 5.0f};
    }
    return result;
}

DamageAnimResult ComputeDamageAnim(DamageAnimEvent& e, const DamageAnimPed& ped, const DamageAnimSource& source,
                                   bool makeAbortable, const DamageAnimWorld& w) {
    DamageAnimResult result;
    const std::int32_t weapon = e.weapon;
    if (ped.inVehicle && ped.hasVehicle) {
        // 0x4B3FE2: a melee blow other than a fist, or anything over 50 damage, knocks the ped
        // out of its seat.
        const bool fist = weapon == 0 || weapon == 1 || weapon == 0x2E;
        if ((w.weaponFire == 0 && !fist) || w.weaponDamage > 50) {
            e.fallDown = true;
        }
        e.animId = kNoAnimation;
        return result;
    }
    bool heavy = weapon == 0x1B || weapon == 0x19 || weapon == 0x1A || weapon == 0x18 || weapon == 0x21;
    if (ped.upperBodyDamageAnimsOnly) {
        heavy = false;
    }
    float strength = 1.0f;
    float threshold = 15.0f;
    float force = 0.0f;
    const bool sourcePed = source.present && source.isPed;
    const bool fight = sourcePed && source.fighting;
    const bool gun = sourcePed && !source.fighting && source.usingGun;
    if (sourcePed && source.hasPlayerData) {
        if (source.adrenaline) {
            strength = 2.0f;
        } else {
            strength = (w.fatAndMuscleModifier + 1.0f) * 0.5f;
            threshold = 10.0f * 0.5f + 10.0f;
        }
    }
    const bool pistolWhip = gun && source.gunCommand == 5;
    if (ped.headZ < ped.position.z && !ped.isPlayer &&
        (ped.simplestTaskType == kTaskFall || ped.simplestTaskType == kTaskGetUp)) {
        e.fallDown = true;
        e.animId = ped.frontAnim ? 0x27 : 0x24;
    } else if (e.piece == 3) {
        bool push = false;
        if (pistolWhip) {
            push = e.direction != 0 && !ped.isPlayer;
        } else {
            push = heavy && !ped.isPlayer;
        }
        if (!ped.upperBodyDamageAnimsOnly && !ped.isDucking && !ped.attached && push && source.present) {
            e.fallDown = true;
            force = 5.0f;
        } else if (weapon < 9 && ped.health < threshold) {
            force = strength * 5.0f;
            e.fallDown = true;
        } else if (weapon == 0x36 && source.present && source.isObject) {
            e.fallDown = true;
        } else if (fight && source.currentMove == 4 && !ped.isPlayer && ped.moveState > 4) {
            e.fallDown = true;
        }
    }

    bool knockedDown = false;
    bool hitAnim = true;
    if (e.fallDown && (e.direction != 0 || !fight || (!source.comboSetFlag && !source.hitComboSetFlag))) {
        knockedDown = true;
        hitAnim = false;
    } else {
        e.fallDown = false;
        if (e.direction == 0) {
            if (fight && source.comboSet >= 4 && source.currentMove <= 2) {
                e.animGroup = source.comboAnimGroup;
                e.animId = source.currentMove + 0xDB;
                e.animBlend = 16.0f;
                if (source.comboSetFlag) {
                    e.fallDown = true;
                }
                hitAnim = false;
            } else if (pistolWhip) {
                e.animGroup = w.firstComboAnimGroup;
                e.animId = 0xDC;
                e.animBlend = 16.0f;
                hitAnim = false;
            }
        }
    }

    if (hitAnim) {
        const auto delay = [&](float ms) {
            result.hitAnimTimerSet = true;
            result.hitAnimDelayTimer = DelayedTime(w.timeInMilliseconds, ms);
        };
        const bool partialShot = weapon >= 0x16 && weapon <= 0x21 && !(heavy && !ped.isPlayer) &&
            ((ped.isPlayer && !heavy) || ped.moveState > 1 || ped.isDucking || ped.upperBodyDamageAnimsOnly);
        if (partialShot) {
            // 0x4B43C1: the upper body flinches, a player once per 1.5 s (2.5 s for the M4).
            e.animGroup = 0;
            e.animBlend = 8.0f;
            e.animId = e.direction + 0x1C;
            if (ped.isPlayer) {
                if (w.timeInMilliseconds > ped.hitAnimDelayTimer && ped.pedState != 0x32) {
                    delay(weapon == 0x1F ? 2500.0f : 1500.0f);
                } else {
                    e.animId = kNoAnimation;
                }
            }
        } else {
            bool body = true;
            if (ped.isPlayer && weapon >= 0x16) {
                if (w.timeInMilliseconds > ped.hitAnimDelayTimer && ped.pedState != 0x32) {
                    delay(2500.0f);
                } else {
                    e.animId = kNoAnimation;
                    body = false;
                }
            }
            if (body) {
                if (weapon >= 0x16 && weapon <= 0x2F) {
                    const std::int32_t current = ped.currentDamageEventAnim;
                    const std::uint8_t d = e.direction;
                    switch (e.piece) {
                    case 5:
                        e.animId = d == 2 ? 0xAB : d == 1 ? 0xAD : 0xAC;
                        while (e.animId == current) {
                            const float roll = static_cast<float>(w.rand() & 0xFFFF) * kRandScale * -3.0f;
                            e.animId = 0xAB - static_cast<std::int32_t>(roll);
                        }
                        break;
                    case 6:
                        e.animId = d == 2 ? 0xAE : d == 3 ? 0xB0 : 0xAF;
                        while (e.animId == current) e.animId = RandomInRange(0, 3, w) + 0xAE;
                        break;
                    case 7:
                        e.animId = d == 2 ? 0xB1 : d == 1 ? 0xB3 : 0xB2;
                        while (e.animId == current) e.animId = RandomInRange(0, 3, w) + 0xB1;
                        break;
                    case 8:
                        e.animId = d == 2 ? 0xB4 : d == 3 ? 0xB6 : 0xB5;
                        while (e.animId == current) e.animId = RandomInRange(0, 3, w) + 0xB4;
                        break;
                    case 3:
                    case 4:
                        if (d == 0) e.animId = 0xB8;
                        else if (d == 1) e.animId = 0xB9;
                        else if (d == 2) e.animId = 0xB7;
                        else if (d == 3) e.animId = 0xBA;
                        while (e.animId == current) e.animId = RandomInRange(0, 4, w) + 0xB7;
                        break;
                    default:
                        e.animId = d + 0x20;
                        break;
                    }
                } else {
                    e.animId = e.direction + 0x20;
                    if (e.direction == 0) {
                        if (e.damageArmour + e.damageHealth > 20.0f) {
                            e.animId = 0x25;
                        }
                    } else if (e.direction == 2 && weapon <= 0xF) {
                        e.animId = 0x28;
                    }
                }
            }
        }
    }
    if (makeAbortable && ped.hasActiveTask && !ped.activeTaskAbortable) {
        e.animGroup = 0;
        e.animId = 0xC0;
        e.fallDown = false;
    }
    if (e.fallDown && knockedDown) {
        e.animId = e.direction + 0x18;
        if (force > 0.0f) {
            float x, y;
            TowardsSource(ped, source, x, y);
            result.forceApplied = true;
            result.force = {-(x * force), -(y * force), 5.0f};
        }
    }
    return result;
}

}
