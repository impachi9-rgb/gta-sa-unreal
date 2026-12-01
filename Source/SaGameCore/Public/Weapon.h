#pragma once

#include "SaCoreExport.h"
#include "WeaponInfo.h"

#include <cstdint>
#include <vector>

// CWeapon (0x1C bytes) as gta_sa.exe 1.0 US runs it: Initialise (0x73B4A0), Reload (0x73AEB0),
// Update (0x73DB40), HasWeaponAmmoToBeUsed (0x73B2A0), IsTypeMelee / IsType2Handed /
// IsTypeProjectile (0x73B1C0 / 0x73B1E0 / 0x73B210), the ammo, state and timing part of Fire
// (0x742300) and CPed::GetWeaponSkill (0x5E3B60). The fire paths themselves (FireInstantHit,
// FireProjectile, ...) are behind WeaponFirePaths; docs/notes/weapons.ru.md has the details.
namespace sa {

// eWeaponState.
enum class WeaponState : std::uint32_t { Ready = 0, Firing = 1, Reloading = 2, OutOfAmmo = 3, MeleeMadeContact = 4 };

// eAudioEvents the weapon code adds to the owner's CAEPedWeaponAudioEntity.
namespace weapon_audio {
inline constexpr std::int32_t Fire = 0x91, ReloadA = 0x92, ReloadB = 0x93;
}

// CPed::GetWeaponSkill(type) (0x5E3B60). Players (ped type 0 or 1) compare the weapon's skill
// stat (CStats::GetStatValue(GetSkillStatIndex(type))) with the pro and std rows'
// reqStatLevel: pro when req <= stat, else std when req <= stat, else poor. Other peds: cop
// skill for a cop's pistol, else their own m_nWeaponSkill (+0x72C). Types without skill rows:
// std.
SA_CORE_API std::int32_t PedWeaponSkill(const WeaponInfoTable& table, std::int32_t type, std::int32_t pedType,
                                        float skillStat, std::int32_t pedWeaponSkill);

// What the weapon code reads from the owning ped (nullptr owner: present == false).
struct WeaponOwner {
    bool present{};
    std::int32_t skill{1};          // GetWeaponSkill(m_Type) of the owner
    std::int32_t pedType{};         // CPed::m_nPedType (+0x598); 0/1 are players (IsPlayer 0x5DF8F0)
    bool focusPlayer{};             // owner == FindPlayerPed()
    bool fastReload{};              // CPlayerInfo::m_bFastReload of the player in focus
    bool ducking{};                 // bIsDucking (m_nPedFlags bit 26)
    bool inVehicle{};               // bInVehicle (m_nPedFlags bit 8)
    std::int32_t activeTaskType{-1};// CTaskManager::GetActiveTask()->GetTaskType(), -1 for none
    bool hasTaskUseGun{};           // CPedIntelligence::GetTaskUseGun() != nullptr
    // The owner's reload association (ANIM_ID_RELOAD, else the crouch reload id): its
    // m_CurrentTime, m_TimeStep and its hierarchy's total length.
    bool reloadAnim{};
    float reloadAnimTime{}, reloadAnimStep{}, reloadAnimLength{1.0f};
    float statsProgress{};          // CStats::GetPercentageProgress()
    // m_aWeapons[GetWeaponSlot(SATCHEL_CHARGE)].m_TotalAmmo: Fire reads the satchel slot, not
    // the weapon it runs on, before it switches to the detonator.
    std::int32_t satchelSlotAmmo{};
    bool IsPlayer() const { return pedType == 0 || pedType == 1; }
};

// What Update and Fire read from the game besides the owner.
struct WeaponClock {
    std::uint32_t timeInMilliseconds{};          // CTimer::m_snTimeInMilliseconds
    std::uint32_t previousTimeInMilliseconds{};  // CTimer::m_snPreviousTimeInMilliseconds
};

// The fire paths Fire dispatches to, by weapon type. Each returns whether a shot happened.
class WeaponFirePaths {
public:
    virtual ~WeaponFirePaths() = default;
    // FireInstantHit (0x73FB10): pistols, SMGs, rifles, shotguns, minigun, sniper off scope.
    virtual bool InstantHit() = 0;
    // FireM16_1stPerson (0x741C00) in MODE_M16_1STPERSON / MODE_HELICANNON_1STPERSON, FireSniper
    // (0x73AAC0) in MODE_SNIPER: only for the player in focus.
    virtual bool FirstPerson() { return false; }
    virtual bool Sniper() { return false; }
    // FireProjectile (0x741360) with its force argument.
    virtual bool Projectile(float /*force*/) { return false; }
    virtual bool AreaEffect() { return false; }      // FireAreaEffect (0x73E800)
    virtual bool Photograph() { return false; }      // TakePhotograph (0x73C1F0)
    virtual void UseDetonator() {}                   // CWorld::UseDetonator
    // TheCamera.m_PlayerWeaponMode.m_nMode (0xB6F858) and the active camera's mode.
    virtual std::int16_t PlayerWeaponMode() const { return 0; }
    virtual std::int16_t ActiveCameraMode() const { return 0; }
};

// What Fire and Update did besides the weapon's own fields.
struct WeaponEvents {
    std::vector<std::int32_t> audio;   // AddAudioEvent ids, in order
    bool firingWeapon{};               // bFiringWeapon set on the ped
    std::int32_t said{-1};             // CPed::Say context (0xB6 CTX_GLOBAL_SHOOT, 200 ms)
    bool giveDetonator{};              // satchel thrown: GiveWeapon(DETONATOR, 1, true)
    bool switchToDetonator{};          // ... and its last one: detonator ready and current
    std::int32_t statIncrement{-1};    // CStats::IncrementStat(0x7E explosives / 0x7F bullets, 1)
    bool padCleared{};                 // CPad::Clear(false, true) for the empty camera
    bool stopEffect{};                 // StopWeaponEffect ran on a live FX system
};

// Fire's target arguments (targetEnt, targetPosn) and what the paths derive from them.
struct WeaponFireTarget {
    bool entity{};                 // targetEnt != nullptr
    bool entityIsPed{};            // ... of type ped (the player then says CTX_GLOBAL_SHOOT)
    bool position{};               // targetPosn != nullptr
    float entityDistance{};        // |firedBy - targetEnt| (rocket launchers)
    float positionDistance{};      // |firedBy - *targetPosn| (thrown weapons, rocket launchers)
    float attackButtonCounter{};   // CPlayerPedData::m_fAttackButtonCounter of the player in focus
    bool infiniteAmmoCheat{};      // CCheat CHEAT_INFINITE_AMMO (0x969178)
    // Melee, rockets and the free-fall bomb: Fire returns the low byte of the targetPosn
    // pointer (0x742794), an address the caller chooses; 0 without a target position.
    std::uint8_t positionPointerLowByte{};
};

struct SA_CORE_API Weapon {
    std::int32_t type{};                    // +0x00
    WeaponState state{WeaponState::Ready};  // +0x04
    std::uint32_t ammoInClip{};             // +0x08
    std::uint32_t totalAmmo{};              // +0x0C
    std::uint32_t timeForNextShot{};        // +0x10
    bool firstPerson{};                     // +0x14
    bool dontPlaceInHand{};                 // +0x15
    bool fxActive{};                        // +0x18 m_FxSystem != nullptr

    // Initialise (0x73B4A0) without the model reference counts.
    void Initialise(const WeaponInfoTable& table, std::int32_t weaponType, std::int32_t ammo, const WeaponOwner& owner);
    void Reload(const WeaponInfoTable& table, const WeaponOwner& owner); // 0x73AEB0
    // Update (0x73DB40): the state machine run every frame for each of a ped's weapons.
    void Update(const WeaponInfoTable& table, const WeaponOwner& owner, const WeaponClock& clock, WeaponEvents& events);
    // Fire (0x742300) for a ped owner: state and clip checks, the fire path, then ammo, state,
    // the next shot's time, audio and stats. Returns what the exe returns.
    bool Fire(const WeaponInfoTable& table, const WeaponOwner& owner, const WeaponClock& clock, WeaponFirePaths& paths,
              const WeaponFireTarget& target, WeaponEvents& events);

    bool HasWeaponAmmoToBeUsed() const;   // 0x73B2A0
    bool IsTypeMelee(const WeaponInfoTable& table) const;  // GetWeaponInfo(STD) fire == melee
    bool IsType2Handed() const;
    bool IsTypeProjectile() const;
    void StopWeaponEffect(WeaponEvents& events); // 0x73B360
};

}
