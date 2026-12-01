// CObject::ObjectDamage and the lamp post test of CObject::Init from the gta_sa.exe 1.0 US
// disassembly (x87 at single precision: each product rounds to float as written).
#include "ObjectDamage.h"

#include "VehicleDamage.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace sa {
namespace {

constexpr std::int32_t kWeaponUnidentified = 0x37;
constexpr std::int32_t kWeaponRammedByCar = 0x32;
constexpr std::int32_t kModelSwatVan = 0x259;   // 601
constexpr std::int32_t kModelForklift = 0x212;  // 530

// CObject::ObjectDamage's switch (0x5A0F07): COL_DAMAGE_EFFECT_* of object.dat column I.
constexpr std::uint8_t kChangeModel = 1;
constexpr std::uint8_t kSmashCompletely = 20;
constexpr std::uint8_t kChangeThenSmash = 21;
constexpr std::uint8_t kBreakable = 200;
constexpr std::uint8_t kBreakableRemoved = 202;

// CEntity::GetIsStatic as the SecuROM body at 0x15619F0 reads it (0x4633E0): bIsStatic or
// bIsStaticWaitingForCollision.
bool IsStatic(const PedPhysicsObject& o) {
    return (o.entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) != 0;
}

// The common tail of the smash cases (0x5A0F7B, 0x5A1003, 0x5A1063): no collision, invisible,
// out of the moving list, static, explosion proof, no speed, DeleteRwObject.
void Smash(PedPhysicsObject& o, ObjectDamageResult& r) {
    o.entityFlags &= ~(PedEntityFlag::kUsesCollision | PedEntityFlag::kIsVisible);
    if (!IsStatic(o)) {
        r.removeFromMovingList = true;
    }
    o.entityFlags |= PedEntityFlag::kIsStatic;
    o.physicalFlags |= PedPhysicalFlag::kExplosionProof;
    o.moveSpeed = {};
    o.turnSpeed = {};
}

}

// 0x5A0D96.
ObjectDamageResult ObjectDamage(PedPhysicsObject& o, float damage, bool hasFxOrigin, const ObjectDamager& damager,
                                std::int32_t weapon, std::uint16_t imyShashWallModel) {
    ObjectDamageResult r;
    if ((o.entityFlags & PedEntityFlag::kUsesCollision) == 0) {
        return r;
    }
    // 0x5A0DC0: an unidentified weapon of a vehicle is its ramming.
    if (weapon == kWeaponUnidentified && damager.kind == ObjectDamager::Kind::Vehicle) {
        weapon = kWeaponRammedByCar;
    }
    bool flagged = false;
    if (!CanPhysicalBeDamaged(o.physicalFlags, weapon, flagged)) {
        return r;
    }
    // 0x5A0DFD: fld damage, fmul multiplier, fsubr health; below zero becomes 0.
    const float scaled = damage * o.info.colDamageMultiplier;
    o.health = o.health - scaled;
    if (o.health < 0.0f) {
        o.health = 0.0f;
    }
    if (o.colDamageEffect == 0) {
        return r;
    }
    if ((o.physicalFlags & physical_flag::Invulnerable) != 0 && !damager.isPlayerPed && !damager.isPlayerVehicle) {
        return r;
    }
    // 0x5A0E5E: Big Smoke's crack palace wall only falls to the SWAT van (movsx model against
    // the movzx ModelIndex).
    if (o.modelId == static_cast<std::int32_t>(imyShashWallModel)) {
        std::int32_t vehicleModel = -1;
        if (damager.kind == ObjectDamager::Kind::Ped) {
            if (!damager.pedInVehicle || damager.pedVehicleModel < 0) {
                return r;
            }
            vehicleModel = damager.pedVehicleModel;
        } else if (damager.kind == ObjectDamager::Kind::Vehicle) {
            vehicleModel = damager.modelId;
        } else {
            return r;
        }
        if (vehicleModel != kModelSwatVan) {
            return r;
        }
    }
    if (damager.kind != ObjectDamager::Kind::None && damager.modelId == kModelForklift) {
        return r;
    }
    o.lastWeaponDamage = static_cast<std::uint8_t>(weapon);
    bool destroyed = false;
    // 0x5A0ED1: the same product again against 150, or no health left.
    if (scaled > 150.0f || o.health == 0.0f) {
        switch (o.colDamageEffect) {
        case kChangeModel:
            if ((o.entityFlags & PedEntityFlag::kRenderDamaged) == 0) {
                destroyed = true;
                r.deleteRwObject = true;
            }
            o.entityFlags |= PedEntityFlag::kRenderDamaged;
            break;
        case kSmashCompletely:
            Smash(o, r);
            r.deleteRwObject = true;
            destroyed = true;
            break;
        case kChangeThenSmash:
            if ((o.entityFlags & PedEntityFlag::kRenderDamaged) != 0) {
                Smash(o, r);
                destroyed = true;
            } else {
                o.entityFlags |= PedEntityFlag::kRenderDamaged;
            }
            r.deleteRwObject = true;
            break;
        case kBreakable:
        case kBreakableRemoved:
            // 0x5A0F44: fld smash, fmul 150, fcompp, test ah,5, jp: just the faces once the
            // damage is above it (equal and unordered push 0).
            r.breakObject = true;
            r.breakJustFaces = o.info.smashMultiplier * 150.0f < scaled;
            r.breakVelocity = o.info.breakVelocity;
            r.breakVelocityRand = o.info.breakVelocityRand;
            Smash(o, r);
            o.objectFlags |= PedObjectFlag::kIsBroken;
            r.deleteRwObject = true;
            destroyed = true;
            break;
        default:
            break;
        }
        if ((o.entityFlags & (PedEntityFlag::kUsesCollision | PedEntityFlag::kIsVisible)) == 0) {
            o.health = 0.0f;
        }
    }
    if (destroyed) {
        r.destroyed = true;
        // CObject::TryToExplode (0x59F2D0).
        if (o.info.causesExplosion != 0 && (o.objectFlags & PedObjectFlag::kIsExploded) == 0) {
            o.objectFlags |= PedObjectFlag::kIsExploded;
            r.explode = true;
            return r;
        }
    }
    // 0x5A10EA: the object's effect.
    const std::uint8_t fx = o.info.fxType;
    if (fx == 0) {
        return r;
    }
    if (fx != 3) {
        const bool play = destroyed ? fx == 2 : fx == 1 && damage > 30.0f;
        if (!play) {
            return r;
        }
    }
    if (!(o.info.fxOffset.x < -500.0f)) {
        r.fx = ObjectDamageResult::Fx::AtOffset;
    } else if (hasFxOrigin) {
        r.fx = ObjectDamageResult::Fx::AtOrigin;
    }
    return r;
}

std::uint16_t AtomicSpecialTypeBits(std::uint32_t ideFlags) {
    // 0x5B3B20 in its order; the masks are the instructions' own.
    std::uint16_t bits = 0;
    if ((ideFlags & 0x200) != 0) bits = static_cast<std::uint16_t>((bits & 0xA7FF) | 0x2000);
    if ((ideFlags & 0x400) != 0) bits = static_cast<std::uint16_t>((bits & 0xAFFF) | 0x2800);
    if ((ideFlags & 0x800) != 0) bits = static_cast<std::uint16_t>((bits & 0xBFFF) | 0x3800);
    if ((ideFlags & 0x2000) != 0) bits = static_cast<std::uint16_t>((bits & 0x8FFF) | 0x800);
    if ((ideFlags & 0x4000) != 0) bits = static_cast<std::uint16_t>((bits & 0x97FF) | 0x1000);
    if ((ideFlags & 0x100000) != 0) bits = static_cast<std::uint16_t>((bits & 0xB7FF) | 0x3000);
    if ((ideFlags & 0x400000) != 0) bits = static_cast<std::uint16_t>((bits & 0xDFFF) | 0x5800);
    if ((ideFlags & 0x80000) != 0) bits = static_cast<std::uint16_t>((bits & 0xD7FF) | 0x5000);
    return static_cast<std::uint16_t>(bits & 0x7800);
}

bool IdeSwaysInWind(std::uint32_t ideFlags) {
    const std::uint16_t type = AtomicSpecialTypeBits(ideFlags);
    return type == 0x800 || type == 0x1000;
}

bool IsLampPostModelName(std::string_view name) {
    // 0x59F9D0..0x59FA30: MI_TRAFFICLIGHTS_MIAMI, MI_MLAMPPOST, MI_SINGLESTREETLIGHTS1..3,
    // MI_DOUBLESTREETLIGHTS, MI_TRAFFICLIGHTS_TWOVERTICAL, MI_TRAFFICLIGHTS_VEGAS; their names
    // from CModelInfo's ModelIndices table (MatchModelString is case-blind).
    static constexpr std::array<std::string_view, 8> kNames{
        "mtraffic1", "mlamppost", "lamppost1", "lamppost2", "lamppost3", "doublestreetlght1", "mtraffic2",
        "vgsstriptlights1"};
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::find(kNames.begin(), kNames.end(), lower) != kNames.end();
}

bool IsLampPostModel(std::string_view name, bool atomicModel, std::uint32_t ideFlags) {
    return IsLampPostModelName(name) || (atomicModel && IdeSwaysInWind(ideFlags));
}

ObjectDamageResult ApplyObjectDamage(PedPhysicsWorld& physics, const PedObjectDamage& damage,
                                     const ObjectDamager& damager, std::uint16_t imyShashWallModel) {
    PedPhysicsObject& o = physics.Object(damage.entity);
    const ObjectDamageResult r = ObjectDamage(o, damage.intensity, true, damager, damage.weapon, imyShashWallModel);
    if (r.removeFromMovingList) {
        physics.RemoveFromMovingList(damage.entity);
    }
    physics.World().SetUsesCollision(damage.entity, (o.entityFlags & PedEntityFlag::kUsesCollision) != 0);
    return r;
}

void ReportObjectDamage(PedPhysicsWorld& physics, PedObjectDamage damage) {
    if (physics.objectDamager) {
        damage.result = ApplyObjectDamage(physics, damage, physics.objectDamager(damage.damager), physics.imyShashWallModel);
        damage.applied = true;
    }
    physics.objectDamage.push_back(damage);
}

}
