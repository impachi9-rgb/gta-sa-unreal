#pragma once

#include "Collision.h"
#include "SaCoreExport.h"
#include "WeaponFire.h"

#include <array>
#include <cstdint>

// The ped the player aims at with the mouse and the triangle drawn above it, as gta_sa.exe 1.0
// US does it: CPlayerPed::Compute3rdPersonMouseTarget (0x60B650), Clear3rdPersonMouseTarget
// (0x609ED0) and DrawTriangleForMouseRecruitPed (0x60BA80, called from Game::RenderEffects
// 0x53E20E). docs/notes/mouse-target.ru.md has the details.
namespace sa {

// CPlayerPed::m_pPlayerTargettedPed (+0x79C) and the time it is kept until (+0x7A0).
struct MouseTargetState {
    std::int32_t ped{-1};            // the host's id (peds' ids may be negative); -1 none
    std::uint32_t keepUntil{};
};

// The world Compute3rdPersonMouseTarget tests and asks.
class MouseTargetWorld {
public:
    virtual ~MouseTargetWorld() = default;
    // CWorld::ProcessLineOfSight(source, target, .., peds only) with pIgnoreEntity = the player
    // and bIncludeBikers; entity: the host's id of the ped hit.
    virtual bool ProcessLineOfSight(const Vector3& source, const Vector3& target, std::int32_t& entity) = 0;
    virtual bool IsAlive(std::int32_t ped) = 0;                              // CPed::IsAlive
    // CPedIntelligence::IsInSeeingRange(player position) of the ped.
    virtual bool IsInSeeingRange(std::int32_t ped, const Vector3& position) = 0;
    // The type of the first of the ped's primary tasks 0, 1, 2 (task manager +4, +8, +0xC)
    // that exists; -1 when none does.
    virtual std::int32_t FirstPrimaryTaskType(std::int32_t ped) = 0;
    virtual bool HasGroup(std::int32_t ped) = 0;                              // CPedGroups::GetPedsGroup != null
    virtual bool InPlayersGroup(std::int32_t ped) = 0;                        // CPedGroups::AreInSameGroup(ped, player)
    // TheCamera.Find3rdPersonCamTargetVector(range, position, &source, &target) (0x514970,
    // sa::Find3rdPersonCamTargetVector in the port).
    virtual void Find3rdPersonCamTargetVector(float range, const Vector3& position, Vector3& source, Vector3& target) = 0;
};

struct MouseTargetInputs {
    std::int32_t player{-1};         // the player's own id: a line that meets him finds nobody
    bool useMouse3rdPerson{true};    // CCamera::m_bUseMouse3rdPerson (0xB6EC2E)
    bool weaponIsNotMelee{true};     // the argument: the std row's m_nWeaponFire != melee
    std::int32_t weaponType{};       // the active slot's type
    float targetRange{};             // GetWeaponInfo(type, skill)->m_fTargetRange (+4)
    bool stdFireIsMelee{};           // GetWeaponInfo(type, 1)->m_nWeaponFire == WEAPON_FIRE_MELEE
    bool canAim{};                   // GetWeaponInfo(type, skill)->m_nFlags & CANAIM
    Vector3 playerPosition{};
    Vector3 cameraSource{}, cameraFront{0.f, 1.f, 0.f}; // the active camera's (the melee line)
    std::uint32_t timeInMilliseconds{};
};

struct MouseTargetResult {
    bool found{};                    // a live ped under the line: the target and its time are set
    bool say{};                      // the player's CPed::Say(176) (not with the silenced pistol)
    bool aimEventToPed{};            // CEventGunAimedAt(player) into the ped's own event group
    bool aimEventToGroup{};          // ... or as a CEventGroupEvent to its group's intelligence
    bool cleared{};                  // the old target's time ran out
    Vector3 lineSource{}, lineTarget{};
};

// CPlayerPed::Compute3rdPersonMouseTarget (0x60B650).
SA_CORE_API MouseTargetResult Compute3rdPersonMouseTarget(MouseTargetState& state, const MouseTargetInputs& in,
                                                          MouseTargetWorld& world);

// The triangle DrawTriangleForMouseRecruitPed hands to RwIm3DTransform (0x7EF450): no z
// write, z test on, source alpha over inverse source alpha, no texture, both sides.
struct MouseTargetTriangle {
    std::array<Vector3, 3> vertices{};
    std::array<std::uint32_t, 3> argb{};  // RwIm3DVertex colours: the first opaque, the others alpha 0
};

struct MouseTargetTriangleInputs {
    float health{}, maxHealth{100.0f};   // the target's m_fHealth (+0x540), m_fMaxHealth (+0x544)
    std::int32_t pedType{};              // +0x598: 7 (PED_TYPE_GANG1) points the triangle down
    Vector3 pedPosition{};
    Vector3 playerPosition{};
    bool cameraHasMatrix{true};          // TheCamera's CPlaceable::m_matrix (0xB6F03C)
    Vector3 cameraRight{1.f, 0.f, 0.f};  // its right row, or
    float cameraHeading{};               // the placement's heading (0xB6F038) without a matrix
    Vector3 cameraPosition{};            // the matrix's position, else the placement's (0xB6F02C)
};

SA_CORE_API MouseTargetTriangle MouseTargetTriangleFor(const MouseTargetTriangleInputs& in);

}
