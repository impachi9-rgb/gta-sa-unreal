// The particle effects of the weapons that go through Fx_c: the gun smoke and flash of a shot
// (CWeapon::FireInstantHit's call of Fx_c::TriggerGunshot), the impact of a bullet
// (Fx_c::AddBulletImpact with Fx_c::AddSparks and Fx_c::AddWood) and the matrix an area-effect
// weapon's system is aimed with (Fx_c::CreateMatFromVec, CWeapon::DoWeaponEffect).
// docs/notes/weapon-fx.ru.md. gta_sa.exe 1.0 US is the reference; gta-reversed (pinned afbc26d7)
// only names things (it does not reverse these functions).
#pragma once

#include "AnimBlendClump.h"
#include "Collision.h"
#include "SaCoreExport.h"
#include "VehicleFx.h"

#include <cstdint>

namespace sa {

struct WeaponInfo;
class SurfaceInfos;

namespace weaponfx {

// Fx_c::CreateMatFromVec (0x49E950): a matrix at position whose RwMatrix up (+0x10) is the
// direction normalised by RwV3dNormalize; right = (dir.y, -dir.x, 0) as the executable computes
// it (not normalised) and at = right x up.
SA_CORE_API AnimRwMatrix CreateMatFromVec(const Vector3& position, const Vector3& direction);

// CWeapon::FireInstantHit 0x740C55..0x740CFC: with the muzzle argument set, the shot of these
// weapons adds a point light and calls TriggerGunshot. The pistols, shotguns, SMGs and the sniper
// rifle always; the AK-47, M4 and minigun when the fire loop of their info is at least 50 / 900 s
// long, else every second shot (the counter is the byte at 0xC8A80C). The country rifle and the
// other types never.
SA_CORE_API bool InstantHitTriggersGunshot(std::int32_t weaponType, const WeaponInfo& info, bool muzzle,
                                           std::uint8_t& rifleCounter);

// What Fx_c::TriggerGunshot (0x4A0DE0) creates. With a firing entity the systems take the
// entity's frame as their parent and the point in its space (CMatrix * transposed rotation,
// 0x59C810); without one they take CreateMatFromVec(point, direction) as a copied parent
// (CopyParentMatrix) and a zero point. Each system is CreateFxSystem(name, point, parent, false)
// then PlayAndKill.
struct Gunshot {
    bool inRange{};              // the camera within 25 m of the point
    bool gunflash{}, gunsmoke{}; // the systems asked for, in that order
    bool onEntity{};
    Vector3 point{};             // the point CreateFxSystem gets
    AnimRwMatrix matrix{};       // the copied parent when not on an entity
};
// entity is the firing entity's matrix (nullptr: none); hasRwObject is its m_pRwObject (an
// entity without one returns before creating anything).
SA_CORE_API Gunshot TriggerGunshot(const Vector3& camera, const Vector3& point, const Vector3& direction,
                                   const Matrix* entity, bool hasRwObject, bool doGunflash);

// Fx_c::AddBulletImpact (0x49F3D0): by the surface's bullet effect (SurfaceInfos_c::GetBulletFx)
// within 150 m of the camera: 1 sparks (AddSparks) and a puff of prt_smokeII_3_expand, 2 and 4
// dust of prt_sand (4 grey), 3 splinters (AddWood). The particles go to world.addParticle.
SA_CORE_API void AddBulletImpact(const Vector3& point, const Vector3& normal, std::uint32_t surface,
                                 std::int32_t amount, float brightness, const SurfaceInfos& surfaces,
                                 vehfx::World& world);
// Fx_c::AddWood (0x49EE10): splinters of prt_blood in brown within 25 m of the camera.
SA_CORE_API void AddWood(const Vector3& point, const Vector3& normal, std::int32_t amount, float brightness,
                         vehfx::World& world);

}
}
