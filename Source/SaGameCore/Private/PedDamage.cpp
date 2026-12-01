// CEventDamage::AffectsPed and CPedDamageResponseCalculator::ComputeDamageResponse from the
// gta_sa.exe 1.0 US disassembly. Every product and difference is a float, as the x87 unit at
// precision control 24 rounds them.
#include "PedDamage.h"

#include <bit>
#include <cmath>
#include <cstdint>

namespace sa {
namespace {

constexpr std::uint32_t kMeleeProof = 0x200000;      // physicalFlags bMeleeProof
constexpr std::uint32_t kBulletProof = 0x40000;      // bBulletProof
constexpr std::uint32_t kFireProof = 0x80000;        // bFireProof
constexpr std::uint32_t kExplosionProof = 0x800000;  // bExplosionProof
constexpr std::uint32_t kCollisionProof = 0x100000;  // bCollisionProof
constexpr std::uint32_t kInvulnerable = 0x400000;    // bInvulnerable
constexpr std::uint32_t kNoCriticalHits = 0x1000;    // m_nSecondPedFlags bNoCriticalHits
constexpr std::uint32_t kDrownsInWater = 0x100000;   // m_nSecondPedFlags bDrownsInWater
constexpr std::uint32_t kBulletProofVest = 0x1;      // m_nFourthPedFlags bHasBulletProofVest
constexpr std::int32_t kPedStateDie = 0x36, kPedStateDead = 0x37;

bool IsPlayer(const PedPhysicsState& ped) {
    return ped.pedType == 0 || ped.pedType == 1; // CPed::IsPlayer (0x5DF8F0)
}

// CPhysical::CanPhysicalBeDamaged (0x5448B0): the jump table at 0x544954 by weapon type.
bool CanPhysicalBeDamaged(std::uint32_t flags, std::int32_t weapon) {
    if (weapon < 0 || weapon > 0x36) {
        return true;
    }
    static constexpr std::uint8_t kCase[0x37] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 6, 2, 1, 1, 1, 3, 3, 3, 3, 3, 3,
        3, 3, 3, 3, 3, 3, 3, 1, 1, 4, 3, 1, 1, 6, 6, 6, 6, 6, 6, 6, 6, 5, 5, 1, 3, 6, 5};
    switch (kCase[weapon]) {
    case 0: return (flags & kMeleeProof) == 0;
    case 1: return (flags & kExplosionProof) == 0;
    case 2: return (flags & (kExplosionProof | kFireProof)) == 0;
    case 3: return (flags & kBulletProof) == 0;
    case 4: return (flags & kFireProof) == 0;
    case 5: return (flags & kCollisionProof) == 0;
    default: return true;
    }
}

// FindPlayerPed() == the source entity: neither a building nor an object is the player, a missing
// source equals a missing player ped, and the ped itself is the player when it is in focus.
bool SourceIsPlayerPed(const PedDamageEvent& e, const PedDamageWorld& w) {
    if (e.sourceType == DamageSource::Self) {
        return w.playerPed == PedDamageWorld::PlayerPed::Self;
    }
    if (e.sourceType == DamageSource::Ped) {
        return w.attacker.isFocusPlayer;
    }
    return e.sourceType == DamageSource::None && w.playerPed == PedDamageWorld::PlayerPed::None;
}

bool SourceIsPed(const PedDamageEvent& e) {
    return e.sourceType == DamageSource::Self || e.sourceType == DamageSource::Ped;
}

// CPed::IsPlayer of a ped source.
bool SourceIsPlayer(const PedPhysicsState& ped, const PedDamageEvent& e, const PedDamageWorld& w) {
    return e.sourceType == DamageSource::Self ? IsPlayer(ped) : w.attacker.isPlayer;
}

// ComputeWillForceDeath (0x4AD610): the jump table at 0x4AD7B4 by weapon type - 8.
bool ComputeWillForceDeath(const PedPhysicsState& ped, const PedDamageEvent& e, float damage, PedDamageWorld& w) {
    if (ped.pedFlags[1] & kNoCriticalHits) {
        return false;
    }
    const bool player = IsPlayer(ped);
    const std::int32_t weapon = e.weapon;
    const PedDamageAttacker& a = w.attacker;
    const bool playerSource = SourceIsPed(e) && SourceIsPlayer(ped, e, w);
    if (weapon == 8) {
        // The katana's finishing blow: a ground hit kills one time in two, else one in eight.
        if (!(playerSource && a.fighting && a.fightMove == 11)) {
            return false;
        }
        if (a.fightHit == 2 && (w.rand() & 1)) {
            return true;
        }
        return (w.rand() & 7) == 0;
    }
    if ((weapon >= 22 && weapon <= 34) || weapon == 38 || weapon == 52) {
        // A head shot kills: always from the player's aimed shot or a sniper, else one in eight.
        std::int32_t roll = 1;
        if (!player) {
            roll = weapon == 0x22 || weapon == 0x21 ? 0 : (w.rand() & 7);
        }
        bool check = false;
        if (w.inVehicle && !player) {
            check = true;
        } else if (!player && playerSource && (a.targetBone == 5 || a.freeAiming)) {
            check = true;
        } else {
            check = roll == 0;
        }
        return check && e.piece == 9;
    }
    if (weapon == 16 || weapon == 35 || weapon == 36 || weapon == 39 || weapon == 51) {
        return w.knockDownPeds && !player && !w.inVehicle && damage + 1.0f > ped.health;
    }
    return false;
}

}

bool DamageAffectsPed(const PedPhysicsState& ped, const PedDamageEvent& e, const PedDamageWorld& w) {
    if (e.response.damageCalculated && !e.response.checkIfAffectsPed) {
        return true;
    }
    if (ped.pedState == kPedStateDie || ped.pedState == kPedStateDead) { // CPed::IsAlive (0x5E0170)
        return false;
    }
    const bool focus = w.playerPed == PedDamageWorld::PlayerPed::Self;
    if (focus && !w.canBeDamaged) {
        return false;
    }
    if (e.weapon == weapon_type::Drowning && (ped.pedFlags[1] & kDrownsInWater) == 0) {
        return false;
    }
    // 0x4B3611: the focus player hurt by a GANG2 ped (type 8) with a grenade or worse needs that
    // ped's kill task to target it.
    if (focus && SourceIsPed(e) && (e.sourceType == DamageSource::Self ? ped.pedType : w.attacker.pedType) == 8 &&
        e.weapon >= 0x10 && !(e.sourceType == DamageSource::Ped && w.attacker.killTaskTargetsVictim)) {
        return false;
    }
    if (focus && w.fireProof && (e.weapon == 0x12 || e.weapon == 0x25)) { // molotov, flamethrower
        return false;
    }
    if ((ped.physicalFlags & kInvulnerable) != 0 && !SourceIsPlayerPed(e, w) && e.weapon != weapon_type::Drowning &&
        e.weapon != weapon_type::Explosion && ped.health > 0.0f) {
        return false;
    }
    if ((ped.pedFlags[3] & kBulletProofVest) != 0 && w.instantHitWeapon && (e.piece == 3 || e.piece == 4)) {
        return false;
    }
    // m_bAddToEventGroup is set: the silenced pistol and stealth kill branches do not apply.
    // 0x4B383D: a ped source that is not a player and shares the ped's group does no damage.
    if (SourceIsPed(e) && !SourceIsPlayer(ped, e, w) && w.sourceInSameGroup && e.weapon != weapon_type::Explosion) {
        return false;
    }
    bool affects = CanPhysicalBeDamaged(ped.physicalFlags, e.weapon);
    if (e.weapon == weapon_type::Fall &&
        ((ped.physicalFlags & kCollisionProof) != 0 || w.attached || (ped.health > 0.0f && w.hasJetPack))) {
        affects = false;
    }
    return affects;
}

void ComputeDamageResponse(PedPhysicsState& ped, PedDamageEvent& e, float damage, bool calculatorSpeak, bool speak,
                           PedDamageWorld& w) {
    PedDamageResponse& r = e.response;
    if (r.damageCalculated) {
        return;
    }
    r = {};
    r.damageCalculated = true;
    r.checkIfAffectsPed = true;
    const bool focus = w.playerPed == PedDamageWorld::PlayerPed::Self;
    const bool player = IsPlayer(ped);

    // AccountForPedDamageStats (0x4AD430): the stats factor; friendly fire cuts it to a tenth,
    // at most 12.5: a player hitting its own group, a player hit by a ped of the player's group,
    // a mission ped hit by its own group.
    const bool stealth = damage == 5555.55f;
    damage = player ? damage * 0.33f : w.defendWeakness * damage;
    if (SourceIsPed(e)) {
        bool tenth = false;
        if (SourceIsPlayer(ped, e, w)) {
            tenth = w.sourceInSameGroup && e.weapon != weapon_type::Explosion && e.weapon != 0x25 && !stealth;
        } else if (player && w.attacker.victimInAttackersPlayerGroup) {
            tenth = true;
        } else {
            tenth = w.createdByMission && w.sourceInSameGroup && e.weapon != weapon_type::Explosion && e.weapon != 0x25;
        }
        if (tenth) {
            const float scaled = damage * 0.1f;
            damage = 12.5f < scaled ? 12.5f : scaled; // 0x404330 keeps the first unless it is greater
        }
    }

    // AccountForPedArmour (0x4AD550).
    if (ped.armour != 0.0f && e.weapon != weapon_type::Drowning && e.weapon != weapon_type::Fall) {
        if (focus) {
            w.lastTimeArmourLost = w.timeInMilliseconds;
        }
        if (damage > ped.armour) {
            damage = damage - ped.armour;
            r.damageArmour = ped.armour;
            ped.armour = 0.0f;
        } else {
            r.damageArmour = damage;
            ped.armour = ped.armour - damage;
            damage = 0.0f;
        }
    }

    // ComputeWillKillPed (0x4B3210). The infinite health cheat covers weapons only, not falls.
    if (!(player && w.infiniteHealthCheat && e.weapon < weapon_type::LastWeapon)) {
        const float before = ped.health;
        r.forceDeath = ComputeWillForceDeath(ped, e, damage, w);
        if (w.megaPunchCheat && (e.weapon == weapon_type::Unarmed || e.weapon == weapon_type::BrassKnuckle ||
                                 e.weapon == weapon_type::Parachute)) {
            damage = ped.health;
        }
        if (r.forceDeath) {
            r.healthZero = true;
            r.damageHealth = ped.health;
            ped.health = 0.0f;
        } else if (e.weapon == weapon_type::Fall && calculatorSpeak) {
            r.healthZero = false;
            float left = ped.health - damage;
            if (5.0f > left) {
                left = 5.0f;
            }
            ped.health = left;
            r.damageHealth = before - left;
            if (speak) {
                w.said = 0x159;
            }
        } else if (!(ped.health - damage >= 1.0f)) { // C0 is set below 1 and for NaN
            r.healthZero = true;
            r.damageHealth = ped.health;
            ped.health = 0.0f;
        } else {
            r.healthZero = false;
            r.damageHealth = damage;
            ped.health = ped.health - damage;
            if (speak) {
                if (e.weapon == weapon_type::Drowning) {
                    w.said = 0x165;
                } else if (damage < 5.0f && ped.health > 10.0f) {
                    w.said = 0x159;
                } else {
                    w.said = 0x158;
                }
            }
        }
    }

    // 0x4B5B2C: the player's hits worth more than 3 count as havoc.
    if (((e.sourceType == DamageSource::Ped && (w.attacker.isFocusPlayer || w.attacker.isFocusPlayerVehicle)) ||
         (e.sourceType == DamageSource::Vehicle && w.attacker.isFocusPlayerVehicle)) &&
        r.TotalDamage() > 3.0f) {
        w.havocCaused = w.havocCaused + 1;
    }
    if (focus) {
        w.annoyed = true; // CPlayerPed::AnnoyPlayerPed(false) (0x60A040)
    }
    if (player && SourceIsPed(e)) {
        w.groupResponds = true; // the player's group reacts to the player taking damage
    }
    if (!(r.TotalDamage() > 0.0f)) {
        return;
    }
    if (!player && (e.weapon == 4 || e.weapon == 8 || e.weapon == 9)) { // knife, katana, chainsaw
        ped.bleedingTimer = 200;
    }
    if (focus) {
        w.lastTimeEnergyLost = w.timeInMilliseconds;
    }
    ped.lastWeaponDamage = static_cast<std::uint8_t>(e.weapon);
    if (e.sourceType != DamageSource::None) {
        ped.lastDamageEntity = e.source;
        ped.lastDamageTime = w.timeInMilliseconds;
        if (SourceIsPed(e) && SourceIsPlayer(ped, e, w)) {
            w.playerGroupReport = true;
        }
    }
}

}
