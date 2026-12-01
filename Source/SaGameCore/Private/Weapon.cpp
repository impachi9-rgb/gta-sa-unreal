#include "Weapon.h"

#include <cstdint>

namespace sa {
namespace {

// The ammo refill compares the unsigned total with the clip size sign-extended from 16 bits.
std::uint32_t ClipFor(std::uint32_t total, std::uint16_t ammoClip) {
    const auto clip = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(ammoClip)));
    return total >= clip ? clip : total;
}

const WeaponInfo& Info(const WeaponInfoTable& table, std::int32_t type, std::int32_t skill) {
    static const WeaponInfo none{};
    const WeaponInfo* info = table.Get(type, skill);
    return info ? *info : none;
}

// CWeaponInfo::GetCrouchReloadAnimationID (0x685700) is the host's; the audio of the reload
// sounds (CWeaponInfo::GetAimingOffset RLoadA/B, 0x73A280 / 0x73A2B0) is computed here.
std::uint16_t ReloadSound(const WeaponInfoTable& table, const WeaponInfo& info, bool ducking, bool second) {
    const WeaponAimOffset& offset = table.AimOffset(info);
    if (second) { return ducking ? offset.crouchRLoadB : offset.rLoadB; }
    return ducking ? offset.crouchRLoadA : offset.rLoadA;
}

// The animless reload sound test: previous < start + delay <= now, all unsigned.
void TimedReloadSounds(const WeaponInfoTable& table, const WeaponInfo& info, const WeaponOwner& owner,
                       const WeaponClock& clock, std::uint32_t start, WeaponEvents& events) {
    for (int second = 0; second < 2; ++second) {
        const std::uint16_t delay = ReloadSound(table, info, owner.ducking, second != 0);
        if (delay == 0) { continue; }
        const std::uint32_t when = start + delay;
        if (clock.previousTimeInMilliseconds < when && clock.timeInMilliseconds >= when) {
            events.audio.push_back(second ? weapon_audio::ReloadB : weapon_audio::ReloadA);
        }
    }
}

}

std::int32_t PedWeaponSkill(const WeaponInfoTable& table, std::int32_t type, std::int32_t pedType, float skillStat,
                            std::int32_t pedWeaponSkill) {
    if (type < weapon::Pistol || type > weapon::Tec9) { return 1; }
    if (pedType == 0 || pedType == 1) {
        if (static_cast<float>(Info(table, type, 2).reqStatLevel) <= skillStat) { return 2; }
        return static_cast<float>(Info(table, type, 1).reqStatLevel) <= skillStat ? 1 : 0;
    }
    if (type == weapon::Pistol && pedType == 6) { return 3; }
    return static_cast<std::uint8_t>(pedWeaponSkill);
}

void Weapon::Initialise(const WeaponInfoTable& table, std::int32_t weaponType, std::int32_t ammo, const WeaponOwner& owner) {
    type = weaponType;
    state = WeaponState::Ready;
    totalAmmo = static_cast<std::uint32_t>(ammo > 99999 ? 99999 : ammo);
    ammoInClip = 0;
    if (totalAmmo != 0) {
        ammoInClip = ClipFor(totalAmmo, Info(table, type, owner.present ? owner.skill : 1).ammoClip);
    }
    timeForNextShot = 0;
    fxActive = false;
    dontPlaceInHand = false;
}

void Weapon::Reload(const WeaponInfoTable& table, const WeaponOwner& owner) {
    if (totalAmmo == 0) { return; }
    ammoInClip = ClipFor(totalAmmo, Info(table, type, owner.present ? owner.skill : 1).ammoClip);
}

void Weapon::StopWeaponEffect(WeaponEvents& events) {
    if (fxActive && type != weapon::Molotov) {
        fxActive = false;
        events.stopEffect = true;
    }
}

void Weapon::Update(const WeaponInfoTable& table, const WeaponOwner& owner, const WeaponClock& clock, WeaponEvents& events) {
    const WeaponInfo& info = Info(table, type, owner.present ? owner.skill : 1);
    const std::uint32_t now = clock.timeInMilliseconds;
    switch (state) {
    case WeaponState::Firing:
        // The shotguns' pump sounds after the shot (0x73DBA5).
        if (owner.present && (type == weapon::Spas12 || type == weapon::Shotgun)) {
            TimedReloadSounds(table, info, owner, clock, timeForNextShot, events);
        }
        if (now > timeForNextShot) {
            state = info.fire != WeaponFire::Melee && totalAmmo == 0 ? WeaponState::OutOfAmmo : WeaponState::Ready;
        }
        return;
    case WeaponState::Reloading:
        if (owner.present && type < weapon::LastWeapon) {
            bool animless = true;
            if (info.Has(weapon_flag::Reload) && !(owner.fastReload && owner.IsPlayer())) {
                if (owner.reloadAnim) {
                    animless = false;
                    // The sounds at RLoadA/B milliseconds into the reload clip (0x73DD0F).
                    for (int second = 0; second < 2; ++second) {
                        volatile float at = static_cast<float>(ReloadSound(table, info, owner.ducking, second != 0));
                        at = at * 0.001f;
                        if (!(at > owner.reloadAnimTime)) {
                            volatile float before = owner.reloadAnimTime - owner.reloadAnimStep;
                            if (before < at) {
                                events.audio.push_back(second ? weapon_audio::ReloadB : weapon_audio::ReloadA);
                            }
                        }
                    }
                    if (now > timeForNextShot) {
                        volatile float progress = owner.reloadAnimTime / owner.reloadAnimLength;
                        if (progress < 0.9f) { timeForNextShot = now; }
                    }
                } else if (owner.hasTaskUseGun) {
                    animless = false;
                    if (now > timeForNextShot) { timeForNextShot = now; }
                }
            }
            if (animless) {
                TimedReloadSounds(table, info, owner, clock, timeForNextShot - table.ReloadTime(info), events);
            }
        }
        if (now > timeForNextShot) {
            Reload(table, owner);
            state = WeaponState::Ready;
        }
        StopWeaponEffect(events);
        return;
    case WeaponState::MeleeMadeContact:
        state = WeaponState::Ready;
        StopWeaponEffect(events);
        return;
    default:
        StopWeaponEffect(events);
        return;
    }
}

bool Weapon::Fire(const WeaponInfoTable& table, const WeaponOwner& owner, const WeaponClock& clock, WeaponFirePaths& paths,
                  const WeaponFireTarget& target, WeaponEvents& events) {
    const WeaponInfo& info = Info(table, type, owner.skill);
    if (state != WeaponState::Ready && state != WeaponState::Firing) { return false; }
    // Signed tests (0x742429): a clip or total read as negative counts as empty.
    if (static_cast<std::int32_t>(ammoInClip) <= 0) {
        if (static_cast<std::int32_t>(totalAmmo) <= 0) { return false; }
        // The refill reads the standard row, not the owner's skill (0x74243C).
        ammoInClip = ClipFor(totalAmmo, Info(table, type, 1).ammoClip);
    }
    bool fired = false;
    bool delayNextShot = true;
    bool detonator = false;
    switch (type) {
    case weapon::Grenade: case weapon::Teargas: case weapon::Molotov: case weapon::SatchelCharge: {
        float force = 0.3f;
        if (target.position) {
            volatile float v = target.positionDistance - 10.0f;
            v = v * 0.1f;
            force = v < 0.2f ? 0.2f : (v > 1.0f ? 1.0f : v);
        } else if (owner.focusPlayer) {
            volatile float v = target.attackButtonCounter * 0.0375f;
            force = v;
        }
        fired = paths.Projectile(force);
        break;
    }
    case weapon::Pistol: case weapon::PistolSilenced: case weapon::DesertEagle: case weapon::MicroUzi: case weapon::Mp5:
    case weapon::Ak47: case weapon::M4: case weapon::Tec9: case weapon::CountryRifle: case weapon::Minigun:
        if (owner.pedType == 0 && (paths.PlayerWeaponMode() == 0x22 || paths.PlayerWeaponMode() == 0x2D)) {
            fired = paths.FirstPerson();
            break;
        }
        fired = paths.InstantHit();
        // No delay on foot, nor for a drive-by task in a vehicle (0x74255B).
        if (!owner.inVehicle || owner.activeTaskType == 0x3FE) { delayNextShot = false; }
        break;
    case weapon::Shotgun: case weapon::Sawnoff: case weapon::Spas12:
        fired = paths.InstantHit();
        break;
    case weapon::SniperRifle:
        fired = owner.pedType == 0 && paths.PlayerWeaponMode() == 7 ? paths.Sniper() : paths.InstantHit();
        break;
    case weapon::RLauncher: case weapon::RLauncherHs: {
        // Only peds other than players need the target farther than 8 m (0x7425AC).
        const bool hasDistance = target.entity || target.position;
        const float distance = target.entity ? target.entityDistance : target.positionDistance;
        if (hasDistance && !(distance > 8.0f) && !owner.IsPlayer()) {
            return type == weapon::Unarmed || type == weapon::BaseballBat;
        }
        fired = paths.Projectile(0.0f);
        break;
    }
    case weapon::Flamethrower: case weapon::Spraycan: case weapon::Extinguisher:
        fired = paths.AreaEffect();
        delayNextShot = false;
        break;
    case weapon::Detonator:
        paths.UseDetonator();
        totalAmmo = ammoInClip = 1;
        fired = detonator = true;
        break;
    case weapon::Camera:
        fired = paths.Photograph();
        break;
    default:
        // Melee, rockets and the free-fall bomb: the low byte of the targetPosn pointer (0x742794).
        fired = target.positionPointerLowByte != 0;
        break;
    }
    if (fired) {
        bool playerFiring = false;
        if (type != weapon::Camera) {
            events.firingWeapon = true;
            playerFiring = owner.IsPlayer();
        }
        events.audio.push_back(weapon_audio::Fire);
        if (playerFiring && target.entity && target.entityIsPed && type != weapon::PistolSilenced) {
            events.said = 0xB6;
        }
        if (!detonator && type == weapon::SatchelCharge) {
            events.giveDetonator = true;
            if (owner.satchelSlotAmmo <= 1) { events.switchToDetonator = true; }
        }
        if (playerFiring && type >= 0x10 && type <= 0x28) {
            static constexpr std::int8_t kStat[] = {0x7F, -1, 0x7F, 0x7F, -1, -1, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E,
                0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7F, 0x7F, -1, 0x7E, 0x7F, 0x7F};
            events.statIncrement = kStat[type - 0x10];
        }
        if (!target.infiniteAmmoCheat) {
            if (static_cast<std::int32_t>(ammoInClip) > 0) { --ammoInClip; }
            if (static_cast<std::int32_t>(totalAmmo) > 0) {
                const bool below = static_cast<std::int32_t>(totalAmmo) < 25000;
                if (playerFiring ? (owner.statsProgress < 100.0f || type == weapon::Detonator) : below) {
                    --totalAmmo;
                }
            }
        }
        state = WeaponState::Firing;
        if (ammoInClip == 0) {
            if (totalAmmo != 0) {
                state = WeaponState::Reloading;
                timeForNextShot = clock.timeInMilliseconds + table.ReloadTime(info);
                if (owner.focusPlayer && owner.fastReload) {
                    timeForNextShot = clock.timeInMilliseconds +
                        static_cast<std::uint32_t>(static_cast<std::int32_t>(table.ReloadTime(info)) / 4);
                }
            } else if (paths.ActiveCameraMode() == 0x2E) {
                events.padCleared = true;
            }
            return true;
        }
        if (!delayNextShot) {
            timeForNextShot = clock.timeInMilliseconds;
        } else if (type == weapon::Camera) {
            timeForNextShot = clock.timeInMilliseconds + 1100;
        } else {
            volatile float loop = info.animLoopEnd - info.animLoopStart;
            loop = loop * -900.0f;
            timeForNextShot = clock.timeInMilliseconds - static_cast<std::uint32_t>(static_cast<std::int32_t>(loop));
        }
    }
    if (type == weapon::Unarmed || type == weapon::BaseballBat) { return true; }
    return fired;
}

bool Weapon::HasWeaponAmmoToBeUsed() const {
    switch (type) {
    case weapon::Unarmed: case weapon::BrassKnuckle: case weapon::GolfClub: case weapon::Nightstick: case weapon::Knife:
    case weapon::BaseballBat: case weapon::Katana: case weapon::Chainsaw: case weapon::Dildo1: case weapon::Dildo2:
    case weapon::Vibe1: case weapon::Vibe2: case weapon::Flowers: case weapon::Parachute:
        return true;
    default:
        return totalAmmo != 0;
    }
}

bool Weapon::IsTypeMelee(const WeaponInfoTable& table) const {
    return Info(table, type, 1).fire == WeaponFire::Melee;
}

bool Weapon::IsType2Handed() const {
    switch (type) {
    case weapon::M4: case weapon::Ak47: case weapon::Spas12: case weapon::Shotgun: case weapon::SniperRifle:
    case weapon::Flamethrower: case weapon::CountryRifle:
        return true;
    default:
        return false;
    }
}

bool Weapon::IsTypeProjectile() const {
    switch (type) {
    case weapon::Grenade: case weapon::SatchelCharge: case weapon::Teargas: case weapon::Molotov: case weapon::FreefallBomb:
        return true;
    default:
        return false;
    }
}

}
