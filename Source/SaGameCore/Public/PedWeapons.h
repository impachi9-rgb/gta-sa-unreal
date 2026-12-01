#pragma once

#include "SaCoreExport.h"
#include "Weapon.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// A ped's weapon slots as gta_sa.exe 1.0 US manages them: CPed::GiveWeapon (0x5E6080),
// SetCurrentWeapon by slot / type (0x5E61F0 / 0x5E6280), GetWeaponSlot (0x5DF200),
// ClearWeapon (0x5E62B0), ClearWeapons (0x5E6320), AddWeaponModel / RemoveWeaponModel
// (0x5E5ED0 / 0x5E3990, here only the model id the host shows), and for the player
// CPlayerPed::ProcessWeaponSwitch (0x60D850) and MakeChangesForNewWeapon (0x60B460), and the
// weapon a ped keeps in a vehicle: RemoveWeaponWhenEnteringVehicle / ReplaceWeaponWhenExitingVehicle
// (0x5E6370 / 0x5E6490).
// One instance per ped (no globals); docs/notes/weapons.ru.md has the details.
namespace sa {

struct SA_CORE_API PedWeapons {
    static constexpr int kSlotCount = 13;

    std::array<Weapon, kSlotCount> slots{};   // CPed::m_aWeapons (+0x5A0)
    std::int8_t activeSlot{};                 // CPed::m_nActiveWeaponSlot (+0x718)
    std::int32_t weaponModel{-1};             // CPed::m_nWeaponModelId: the model in the hand
    bool weaponObject{};                      // CPed::m_pWeaponObject != nullptr
    bool goggles{};                           // CPed::m_pGogglesObject (put on by the host)
    std::int32_t savedWeapon{weapon::Unidentified}; // CPed::m_nSavedWeapon (+0x70C)
    // CPlayerPedData fields (players only).
    bool hasPlayerData{};
    std::int8_t chosenWeapon{};               // m_nChosenWeapon (+0x20)
    float attackButtonCounter{};              // m_fAttackButtonCounter (+0x2C)
    std::uint32_t playerFlags{};              // m_nPlayerFlags (+0x34); bit 3 cleared for no free aim
    bool aimTargetCleared{};                  // ClearWeaponTarget (0x609C80) ran
    bool weaponModeCleared{};                 // TheCamera.ClearPlayerWeaponMode ran
    bool weaponAnimsRemoved{};                // RemoveWeaponAnims(slot, -1000) ran
    // When set, the calls the exe makes outside the slots, in order ("addmodel:<id>",
    // "removemodel:<id>", "goggles", "removeanims", "clearmode", "cleartarget", "fxkill").
    std::vector<std::string>* trace{};

    Weapon& Active() { return slots[activeSlot]; }
    const Weapon& Active() const { return slots[activeSlot]; }

    static std::int32_t WeaponSlot(const WeaponInfoTable& table, std::int32_t type); // 0x5DF200

    // GiveWeapon(type, ammo, ...): returns the slot. owner describes this ped for Initialise
    // and Reload; inVehicle keeps the model out of the hand.
    std::int32_t GiveWeapon(const WeaponInfoTable& table, std::int32_t type, std::uint32_t ammo, const WeaponOwner& owner,
                            bool inVehicle);
    void SetCurrentWeaponSlot(const WeaponInfoTable& table, std::int32_t slot);
    void SetCurrentWeapon(const WeaponInfoTable& table, std::int32_t type);
    void ClearWeapon(const WeaponInfoTable& table, std::int32_t type);
    void ClearWeapons(const WeaponInfoTable& table);
    void AddWeaponModel(std::int32_t model);
    void RemoveWeaponModel(std::int32_t model);

    // The script's GIVE_WEAPON_TO_CHAR (0x01B2, case 0x47D307): GiveWeapon(type, ammo, true); a
    // player's m_nChosenWeapon becomes the slot (ProcessWeaponSwitch makes the change), any other
    // ped's SetCurrentWeapon(slot), and a ped seated in a vehicle (bInVehicle and m_pVehicle)
    // then loses the active weapon's model. Returns the slot.
    std::int32_t ScriptGiveWeapon(const WeaponInfoTable& table, std::int32_t type, std::uint32_t ammo,
                                  const WeaponOwner& owner, bool player, bool seatedInVehicle);
    // SET_CURRENT_CHAR_WEAPON (0x01B9, case 0x47D4A8): type 0 picks slot 0; otherwise every slot
    // holding that type in turn (the last one wins). A player's choice goes to m_nChosenWeapon.
    void ScriptSetCurrentWeapon(const WeaponInfoTable& table, std::int32_t type, bool player);

    // Bit 11 of m_nPlayerFlags: CPlayerPedData::m_bInVehicleDontAllowWeaponChange.
    static constexpr std::uint32_t kInVehicleDontAllowWeaponChange = 0x800;

    // CPed::RemoveWeaponWhenEnteringVehicle(mode): every caller that seats a ped (CTaskSimpleCarGetIn,
    // CTaskSimpleCarSetPedInAsDriver / AsPassenger, script 0x0362's warp) passes 0, the jetpack 1.
    // player is m_nPedType 0 or 1, canDoDriveBy CPlayerInfo::m_bCanDoDriveBy (+0x153, true by
    // default, script 0x0501). A player who can do drive-bys keeps a Micro SMG or Tec-9 with ammo
    // in slot 4 (mode 0 also an MP5; mode 1 instead slot 2's weapon when a sawn-off with ammo or,
    // only then, a pistol with ammo is held), saving the active weapon in savedWeapon; otherwise
    // only the model leaves the hand and the active slot stays.
    void RemoveWeaponWhenEnteringVehicle(const WeaponInfoTable& table, std::int32_t mode, bool player,
                                         bool canDoDriveBy);
    // CPed::ReplaceWeaponWhenExitingVehicle: the saved weapon back, or the active one's model.
    void ReplaceWeaponWhenExitingVehicle(const WeaponInfoTable& table, bool player);

    // The pad, camera and ped state ProcessWeaponSwitch reads.
    struct SwitchInputs {
        bool blocked{};                 // 0x43D1F0 (the first check; a game state that freezes weapons)
        bool attached{};                // CPed::m_pAttachedTo
        bool jetPack{};                 // CPedIntelligence::GetTaskJetPack()
        bool targetedObject{};          // CPlayerPed::m_pTargetedObject (+0x71C)
        std::uint8_t playerData85{};    // CPlayerPedData +0x85
        bool cycleRight{}, cycleLeft{}; // CPad::CycleWeaponRightJustDown / LeftJustDown
        // CPad::GetWeapon(ped) (0x540180, the fire button): a Minigun being fired with no ammo
        // left is not switched away (0x60D9E7). Not GetTarget.
        bool firing{};
        std::int16_t playerWeaponMode{};// TheCamera.m_PlayerWeaponMode.m_nMode (0xB6F858)
        bool coopGame{};                // CGameLogic::IsCoopGameGoingOn (0x441390)
        // CTaskSimpleUseGun of the ped: present, its command byte (+0x10) and +0x2C.
        bool useGunTask{};
        std::uint8_t useGunCommand{};
        bool useGunTarget{};
        std::int32_t pedState{1};       // m_nPedState (+0x530): 12 (sniper mode) clears the camera mode
        bool reloadAnimBlending{};      // the 0xE0 association exists (MakeChangesForNewWeapon sets flags 9)
    };
    // ProcessWeaponSwitch then, when the chosen slot changed, RemoveWeaponAnims and
    // MakeChangesForNewWeapon. Returns whether the weapon changed.
    // skillOf(type) is CPed::GetWeaponSkill(type) of this ped.
    using SkillOf = std::function<std::int32_t(std::int32_t)>;
    // CPlayerPed::ProcessControl (0x60F2B0..0x60F2DB) calls ProcessWeaponSwitch only when
    // CPed::IsPedShootable (0x5DEFD0: m_nPedState < 47) and the state is not ANSWER_MOBILE (36)
    // and the player has no remote vehicle. No task is checked: CTaskComplexEnterCar's approach,
    // align, door opening and get-in keep the on-foot state, so the wheel switches until
    // CTaskSimpleCarSetPedInAsDriver makes the state DRIVING (50) (bug 210).
    static bool PlayerMaySwitchWeapon(std::int32_t pedState, bool remoteVehicle) {
        return pedState < 47 && pedState != 36 && !remoteVehicle;
    }
    bool ProcessWeaponSwitch(const WeaponInfoTable& table, const SwitchInputs& in, const SkillOf& skillOf);
    // CPlayerPed::MakeChangesForNewWeapon(type).
    void MakeChangesForNewWeapon(const WeaponInfoTable& table, std::int32_t type, const SwitchInputs& in,
                                 const SkillOf& skillOf);
};

}
