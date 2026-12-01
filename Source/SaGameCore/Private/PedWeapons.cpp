#include "PedWeapons.h"

namespace sa {
namespace {

const WeaponInfo& Std(const WeaponInfoTable& table, std::int32_t type) {
    static const WeaponInfo none{};
    const WeaponInfo* info = table.Get(type, 1);
    return info ? *info : none;
}

// CWeapon::Shutdown (0x73A380) without the model reference counts.
void Shutdown(Weapon& weapon) {
    weapon.type = weapon::Unarmed;
    weapon.state = WeaponState::Ready;
    weapon.totalAmmo = 0;
    weapon.ammoInClip = 0;
    weapon.timeForNextShot = 0;
}

// CWeapon::CanBeUsedFor2Player (0x73B240).
bool CanBeUsedFor2Player(std::int32_t type) {
    return type != weapon::Chainsaw && type != weapon::SniperRifle && type != weapon::RLauncher &&
           type != weapon::Parachute;
}

}

std::int32_t PedWeapons::WeaponSlot(const WeaponInfoTable& table, std::int32_t type) {
    return Std(table, type).slot;
}

void PedWeapons::AddWeaponModel(std::int32_t model) {
    if (trace) { trace->push_back("addmodel:" + std::to_string(model)); }
    if (model == -1 || Active().dontPlaceInHand) { return; }
    weaponObject = false; // the RemoveWeaponModel(-1) of an object already in the hand
    weaponObject = true;
    weaponModel = model;
}

void PedWeapons::RemoveWeaponModel(std::int32_t model) {
    if (trace) { trace->push_back("removemodel:" + std::to_string(model)); }
    if (weaponObject && (model == -1 || model == weaponModel)) { weaponObject = false; }
    // m_nWeaponModelId is reset whether or not the object was the one named.
    weaponModel = -1;
}

std::int32_t PedWeapons::GiveWeapon(const WeaponInfoTable& table, std::int32_t type, std::uint32_t ammo,
                                    const WeaponOwner& owner, bool inVehicle) {
    const std::int32_t slot = Std(table, type).slot;
    Weapon& weapon = slots[slot];
    if (weapon.type == type) {
        if (slot == 10) { return slot; }
        const auto total = static_cast<std::int32_t>(weapon.totalAmmo + ammo);
        weapon.totalAmmo = static_cast<std::uint32_t>(total < 99999 ? total : 99999);
        weapon.Reload(table, owner);
        if (weapon.state == WeaponState::OutOfAmmo && static_cast<std::int32_t>(weapon.totalAmmo) > 0) {
            weapon.state = WeaponState::Ready;
        }
    } else {
        if (weapon.type != weapon::Unarmed) {
            if (slot == 3 || slot == 4 || slot == 5) { ammo += weapon.totalAmmo; }
            RemoveWeaponModel(Std(table, weapon.type).modelId1);
            if (slot == Std(table, weapon::Infrared).slot) { // RemoveGogglesModel
                goggles = false;
                if (trace) { trace->push_back("goggles"); }
            }
            Shutdown(weapon);
        }
        weapon.Initialise(table, type, static_cast<std::int32_t>(ammo), owner);
        if (slot == activeSlot && !inVehicle) { AddWeaponModel(Std(table, Active().type).modelId1); }
    }
    if (weapon.state != WeaponState::OutOfAmmo) { weapon.state = WeaponState::Ready; }
    return slot;
}

void PedWeapons::SetCurrentWeaponSlot(const WeaponInfoTable& table, std::int32_t slot) {
    if (slot == -1) { return; }
    if (Active().type != weapon::Unarmed) { RemoveWeaponModel(Std(table, Active().type).modelId1); }
    activeSlot = static_cast<std::int8_t>(slot);
    if (hasPlayerData) { chosenWeapon = static_cast<std::int8_t>(slot); }
    if (slots[slot].type != weapon::Unarmed) { AddWeaponModel(Std(table, Active().type).modelId1); }
}

void PedWeapons::SetCurrentWeapon(const WeaponInfoTable& table, std::int32_t type) {
    SetCurrentWeaponSlot(table, WeaponSlot(table, type));
}

// 0x47D307 (CRunningScript, command 0x01B2).
std::int32_t PedWeapons::ScriptGiveWeapon(const WeaponInfoTable& table, std::int32_t type, std::uint32_t ammo,
                                          const WeaponOwner& owner, bool player, bool seatedInVehicle) {
    // GiveWeapon(type, ammo, true): 0x5E6080 does not read its third argument; the model stays
    // out of the hand for bInVehicle, which it reads itself.
    const std::int32_t slot = GiveWeapon(table, type, ammo, owner, owner.inVehicle);
    if (player) {
        chosenWeapon = static_cast<std::int8_t>(slot); // m_pPlayerData->m_nChosenWeapon (0x47D34D)
        return slot;
    }
    SetCurrentWeaponSlot(table, slot);                 // 0x47D369
    if (seatedInVehicle) {
        // 0x47D36E..0x47D3AD: bInVehicle (+0x46C bit 8) and m_pVehicle (+0x58C), then
        // RemoveWeaponModel(GetWeaponInfo(active type, 1)->m_nModelId1).
        RemoveWeaponModel(Std(table, Active().type).modelId1);
    }
    return slot;
}

// 0x47D4A8 (CRunningScript, command 0x01B9).
void PedWeapons::ScriptSetCurrentWeapon(const WeaponInfoTable& table, std::int32_t type, bool player) {
    if (type == weapon::Unarmed) {
        if (player) { chosenWeapon = 0; } else { SetCurrentWeaponSlot(table, 0); }
        return;
    }
    for (std::int32_t slot = 0; slot < kSlotCount; ++slot) {
        if (slots[static_cast<std::size_t>(slot)].type != type) { continue; }
        if (player) { chosenWeapon = static_cast<std::int8_t>(slot); } else { SetCurrentWeaponSlot(table, slot); }
    }
}

// 0x5E6370. The checks compare the types in slots 4, 3 and 2 with fixed weapons; CWeaponInfo has
// no drive-by flag. A sawn-off in slot 3 selects slot 2's weapon, whatever it is (0x5E6418).
void PedWeapons::RemoveWeaponWhenEnteringVehicle(const WeaponInfoTable& table, std::int32_t mode, bool player,
                                                 bool canDoDriveBy) {
    if (hasPlayerData) { playerFlags |= kInVehicleDontAllowWeaponChange; }
    if (savedWeapon != weapon::Unidentified) { return; }
    std::int32_t keep = -1;
    if (player && trace) { trace->push_back("playerinfo"); } // GetPlayerInfoForThisPlayerPed
    if (player && canDoDriveBy) {
        const Weapon& smg = slots[4];
        const bool smgType = smg.type == weapon::MicroUzi || smg.type == weapon::Tec9 ||
                             (mode != 1 && smg.type == weapon::Mp5);
        if (smgType && static_cast<std::int32_t>(smg.totalAmmo) > 0) {
            keep = 4;
        } else if (mode == 1 &&
                   ((slots[3].type == weapon::Sawnoff && static_cast<std::int32_t>(slots[3].totalAmmo) > 0) ||
                    (slots[2].type == weapon::Pistol && static_cast<std::int32_t>(slots[2].totalAmmo) > 0))) {
            keep = 2;
        }
    }
    if (keep < 0) {
        RemoveWeaponModel(Std(table, Active().type).modelId1);
        return;
    }
    savedWeapon = Active().type;
    SetCurrentWeaponSlot(table, Std(table, slots[keep].type).slot);
}

// 0x5E6490.
void PedWeapons::ReplaceWeaponWhenExitingVehicle(const WeaponInfoTable& table, bool player) {
    if (hasPlayerData) { playerFlags &= ~kInVehicleDontAllowWeaponChange; }
    if (!player || savedWeapon == weapon::Unidentified) {
        AddWeaponModel(Std(table, Active().type).modelId1);
        return;
    }
    SetCurrentWeaponSlot(table, Std(table, savedWeapon).slot);
    savedWeapon = weapon::Unidentified;
}

void PedWeapons::ClearWeapon(const WeaponInfoTable& table, std::int32_t type) {
    const std::int32_t slot = WeaponSlot(table, type);
    if (slot == -1 || slots[slot].type != type) { return; }
    if (activeSlot == slot) { SetCurrentWeapon(table, weapon::Unarmed); }
    Shutdown(slots[slot]);
    if (type == weapon::NightVision || type == weapon::Infrared) {
        goggles = false;
        if (trace) { trace->push_back("goggles"); }
    }
}

void PedWeapons::ClearWeapons(const WeaponInfoTable& table) {
    RemoveWeaponModel(-1);
    goggles = false;
    if (trace) { trace->push_back("goggles"); }
    for (Weapon& weapon : slots) { Shutdown(weapon); }
    SetCurrentWeaponSlot(table, Std(table, weapon::Unarmed).slot);
}

void PedWeapons::MakeChangesForNewWeapon(const WeaponInfoTable& table, std::int32_t type, const SwitchInputs& in,
                                         const SkillOf& skillOf) {
    WeaponEvents events;
    Active().StopWeaponEffect(events);
    if (events.stopEffect && trace) { trace->push_back("fxkill"); }
    if (in.pedState == 12) {
        weaponModeCleared = true;
        if (trace) { trace->push_back("clearmode"); }
    }
    SetCurrentWeapon(table, type);
    chosenWeapon = activeSlot;
    attackButtonCounter = 0.0f;
    const WeaponInfo* info = table.Get(Active().type, skillOf(Active().type));
    const std::int32_t clip = info ? static_cast<std::int16_t>(info->ammoClip) : 0;
    const auto total = static_cast<std::int32_t>(Active().totalAmmo);
    Active().ammoInClip = static_cast<std::uint32_t>(total < clip ? total : clip);
    const std::uint32_t flags = info ? info->flags : 0;
    if (!(flags & weapon_flag::CanAim)) {
        aimTargetCleared = true;
        if (trace) { trace->push_back("cleartarget"); }
    }
    if (!(flags & weapon_flag::OnlyFreeAim)) { playerFlags &= ~0x8u; }
    weaponModeCleared = true;
    if (trace) { trace->push_back("clearmode"); }
}

bool PedWeapons::ProcessWeaponSwitch(const WeaponInfoTable& table, const SwitchInputs& in, const SkillOf& skillOf) {
    const auto usable = [&](int slot) {
        const Weapon& w = slots[slot];
        if (w.type == weapon::Unarmed || !w.HasWeaponAmmoToBeUsed()) { return false; }
        return !in.coopGame || CanBeUsedFor2Player(w.type);
    };
    const std::int16_t mode = in.playerWeaponMode;
    if (!in.blocked && !in.attached && !in.jetPack) {
        if (!in.targetedObject && !(playerFlags & 0x8) && in.playerData85 == 0 && !(playerFlags & 0x800)) {
            if (in.cycleRight) {
                if (mode != 0x22 && mode != 0x2A && mode != 7 && mode != 0x27 && mode != 8 && mode != 0x28 &&
                    mode != 0x33 && mode != 0x34 && mode != 0x2E) {
                    chosenWeapon = static_cast<std::int8_t>(activeSlot + 1);
                    while (chosenWeapon < kSlotCount && !usable(chosenWeapon)) { ++chosenWeapon; }
                    if (chosenWeapon >= kSlotCount) { chosenWeapon = 0; }
                }
            } else if (in.cycleLeft) {
                if (mode != 0x22 && mode != 7 && mode != 8 && mode != 0x33 && mode != 0x2E) {
                    chosenWeapon = static_cast<std::int8_t>(activeSlot - 1);
                    if (chosenWeapon < 0) { chosenWeapon = 12; }
                    while (chosenWeapon != 0 && !usable(chosenWeapon)) { --chosenWeapon; }
                }
            }
        }
        // Out of ammo: the next lower slot with ammo (0x60D9BE).
        const Weapon& active = Active();
        if (Std(table, active.type).fire != WeaponFire::Melee && !(in.firing && active.type == weapon::Minigun) &&
            static_cast<std::int32_t>(active.totalAmmo) <= 0) {
            if (mode == 0x22 || mode == 7 || mode == 8 || mode == 0x33) { return false; }
            if (active.type == weapon::Detonator && slots[8].type == weapon::SatchelCharge) {
                chosenWeapon = 8;
            } else {
                chosenWeapon = static_cast<std::int8_t>(activeSlot - 1);
            }
            while (chosenWeapon >= 0) {
                // The exe compares slot 5's type with 5 and the slot number with 16..18; neither
                // can match, so any lower slot with ammo is taken.
                if (chosenWeapon == 5 && slots[5].type == 5) { break; }
                if (static_cast<std::int32_t>(slots[chosenWeapon].totalAmmo) > 0 && chosenWeapon != 0x10 &&
                    chosenWeapon != 0x11 && chosenWeapon != 0x12) {
                    break;
                }
                --chosenWeapon;
            }
            if (chosenWeapon < 0) { chosenWeapon = 0; }
        }
    }
    if (chosenWeapon == activeSlot) { return false; }
    if (in.useGunTask && (in.useGunCommand == 2 || in.useGunCommand == 3 || (in.useGunCommand == 4 && in.useGunTarget))) {
        return false;
    }
    weaponAnimsRemoved = true;
    if (trace) { trace->push_back("removeanims"); }
    if (chosenWeapon == -1) { return false; }
    MakeChangesForNewWeapon(table, slots[chosenWeapon].type, in, skillOf);
    return true;
}

}
