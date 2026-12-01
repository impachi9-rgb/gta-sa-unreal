#include "WeaponInfo.h"

#include "AnimManager.h"
#include "DataScan.h"
#include "SurfaceHandlingText.h"

#include <cmath>
#include <cstring>

namespace sa {
namespace {

// ms_aWeaponNames (0x8D6150), 49 entries.
constexpr const char* kWeaponNames[] = {"UNARMED", "BRASSKNUCKLE", "GOLFCLUB", "NIGHTSTICK", "KNIFE",
    "BASEBALLBAT", "SHOVEL", "POOLCUE", "KATANA", "CHAINSAW", "DILDO1", "DILDO2", "VIBE1", "VIBE2", "FLOWERS",
    "CANE", "GRENADE", "TEARGAS", "MOLOTOV", "ROCKET", "ROCKET_HS", "FREEFALL_BOMB", "PISTOL", "PISTOL_SILENCED",
    "DESERT_EAGLE", "SHOTGUN", "SAWNOFF", "SPAS12", "MICRO_UZI", "MP5", "AK47", "M4", "TEC9", "COUNTRYRIFLE",
    "SNIPERRIFLE", "RLAUNCHER", "RLAUNCHER_HS", "FTHROWER", "MINIGUN", "SATCHEL_CHARGE", "DETONATOR", "SPRAYCAN",
    "EXTINGUISHER", "CAMERA", "NIGHTVISION", "INFRARED", "PARACHUTE", "", "ARMOUR"};

bool EqualNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) { return false; }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
        if (lower(a[i]) != lower(b[i])) { return false; }
    }
    return true;
}

// The loop over CAnimManager::GetAnimGroupName (exact strcmp), -1 when no group has the name.
std::int32_t FindGroup(const AnimManager& anims, const std::string& name) {
    const auto& definitions = anims.Definitions();
    for (std::size_t i = 0; i < definitions.size(); ++i) {
        if (definitions[i].groupName == name) { return static_cast<std::int32_t>(i); }
    }
    return -1;
}

// strncmp(name, "null", 4) == 0.
bool IsNull(const std::string& name) { return name.compare(0, 4, "null") == 0; }

// The anim loop end (0x5BEBC0): start + floor((end - start) * 50 + 0.1) * 0.02 - 0.006, every
// step rounded to single precision (x87 precision control 24 bits) and floor taking a double.
float LoopEnd(float start, float end) {
    volatile float t = end - start;
    t = t * 50.0f;
    t = t + 0.1f;
    volatile float r = static_cast<float>(std::floor(static_cast<double>(t)));
    r = r * 0.02f;
    r = r - 0.006f;
    r = r + start;
    return r;
}

// fild then fmul 1/30 (the float 0x858F10).
float Frames(std::int32_t frames) {
    volatile float value = static_cast<float>(frames);
    value = value * (1.0f / 30.0f);
    return value;
}

void Problem(std::string* problems, const std::string& text) {
    if (problems) { *problems += text + "\n"; }
}

}

float WeaponInfo::TargetHeadRange() const {
    volatile float value = static_cast<float>(skillLevel + 2);
    value = value * weaponRange;
    value = value * 0.04f;
    return value;
}

WeaponInfoTable::WeaponInfoTable() = default;

std::int32_t WeaponInfoTable::FindWeaponType(std::string_view name) {
    for (std::int32_t i = 0; i < 49; ++i) {
        if (EqualNoCase(name, kWeaponNames[i])) { return i; }
    }
    return 0;
}

WeaponFire WeaponInfoTable::FindWeaponFireType(std::string_view name) {
    if (name == "MELEE") { return WeaponFire::Melee; }
    if (name == "INSTANT_HIT") { return WeaponFire::InstantHit; }
    if (name == "PROJECTILE") { return WeaponFire::Projectile; }
    if (name == "AREA_EFFECT") { return WeaponFire::AreaEffect; }
    if (name == "CAMERA") { return WeaponFire::Camera; }
    if (name == "USE") { return WeaponFire::Use; }
    return WeaponFire::InstantHit;
}

std::int32_t WeaponInfoTable::SkillStatIndex(std::int32_t type) {
    if (type < weapon::Pistol || type > weapon::Tec9) { return -1; }
    return type == weapon::Tec9 ? 0x4B : 0x45 + type - weapon::Pistol;
}

const char* WeaponInfoTable::WeaponName(std::int32_t type) {
    return type >= 0 && type < 49 ? kWeaponNames[type] : "";
}

const WeaponInfo* WeaponInfoTable::Get(std::int32_t type, std::int32_t skill) const {
    std::int32_t index = type;
    switch (skill) {
    case 0: index = type + 0x19; break;
    case 2: index = type + 0x24; break;
    case 3: index = type + 0x2F; break;
    default: break;
    }
    index = static_cast<std::int16_t>(index);
    return index >= 0 && index < kInfoCount ? &infos_[index] : nullptr;
}

WeaponInfo* WeaponInfoTable::Get(std::int32_t type, std::int32_t skill) {
    return const_cast<WeaponInfo*>(static_cast<const WeaponInfoTable&>(*this).Get(type, skill));
}

std::uint32_t WeaponInfoTable::ReloadTime(const WeaponInfo& info) const {
    if (info.Has(weapon_flag::Reload)) { return info.Has(weapon_flag::TwinPistol) ? 2000u : 1000u; }
    if (info.Has(weapon_flag::LongReload)) { return 1000u; }
    const WeaponAimOffset& offset = aimOffsets_[info.aimOffsetIndex];
    for (const std::uint32_t load : {offset.rLoadA, offset.crouchRLoadA, offset.rLoadB, offset.crouchRLoadB}) {
        if (load + 100u > 400u) { return load + 100u; }
    }
    return 400u;
}

// CWeaponInfo::LoadWeaponData (0x5BE670). The frame offsets are the exe's esp offsets at the
// top of the line loop.
void WeaponInfoTable::LoadWeaponData(std::string_view bytes, const AnimManager& anims, std::string* problems) {
    datascan::Frame frame(0x140);
    datafile::Lines lines(bytes, false);
    const auto groups = static_cast<std::int32_t>(anims.Definitions().size());
    std::string line;
    while (lines.Next(line)) {
        if (line.empty() || line[0] == '#') { continue; }
        for (std::size_t offset : {0xC0u, 0xE0u, 0x100u, 0xA0u}) { frame.ClearString(offset); }
        const auto first = static_cast<unsigned char>(line[0]);
        if (first == 0xA3) {
            // Melee row: "%s %s %s %f %f %d %d %d %s %d %x %s".
            frame.Scan(line, "%s %s %s %f %f %d %d %d %s %d %x %s",
                       {0x98, 0xC0, 0xE0, 0x10, 0x14, 0x1C, 0x24, 0x28, 0x100, 0x64, 0x20, 0xA0});
            const std::int32_t type = FindWeaponType(frame.String(0xC0));
            WeaponInfo& info = infos_[type];
            info.fire = FindWeaponFireType(frame.String(0xE0));
            info.targetRange = frame.Get<float>(0x10);
            info.weaponRange = frame.Get<float>(0x14);
            info.modelId1 = frame.Get<std::int32_t>(0x1C);
            info.modelId2 = frame.Get<std::int32_t>(0x24);
            info.slot = frame.Get<std::int32_t>(0x28);
            info.numCombos = frame.Get<std::uint8_t>(0x64);
            info.baseCombo = MeleeData::ComboType(frame.String(0x100));
            info.flags = frame.Get<std::uint32_t>(0x20);
            const std::string group = frame.String(0xA0);
            if (!IsNull(group)) {
                if (const std::int32_t id = FindGroup(anims, group); id >= 0) { info.animGroup = id; }
            }
            if (info.modelId1 > 0) { modelWeapons_[info.modelId1] = type; }
        } else if (first == '$') {
            frame.Set<float>(0x3C, 0.0f);
            frame.Set<float>(0x40, 0.0f);
            frame.Set<float>(0x44, 0.0f);
            frame.Set<float>(0x48, 0.0f);
            frame.Scan(line, "%s %s %s %f %f %d %d %d %s %d %d %f %f %f %d %d %f %f %d %d %d %d %d %d %d %x %f %f %f %f",
                       {0x98, 0xC0, 0xE0, 0x10, 0x14, 0x1C, 0x24, 0x28, 0xA0, 0x90, 0x54, 0x30, 0x34, 0x38, 0x2C, 0x8C,
                        0x5C, 0x94, 0x4C, 0x88, 0x6C, 0x80, 0x74, 0x84, 0x7C, 0x20, 0x3C, 0x48, 0x44, 0x40});
            const std::int32_t type = FindWeaponType(frame.String(0xC0));
            frame.Set<std::int32_t>(0x70, type);
            std::int32_t skill = frame.Get<std::int32_t>(0x2C);
            if (type >= weapon::Pistol && type <= weapon::Tec9) {
                switch (skill) {
                case 0: frame.Set<std::int32_t>(0x18, type + 0x19); break;
                case 1: frame.Set<std::int32_t>(0x18, type); break;
                case 2: frame.Set<std::int32_t>(0x18, type + 0x24); break;
                case 3: frame.Set<std::int32_t>(0x18, type + 0x2F); break;
                default: break; // the index of an earlier row (uninitialised before the first)
                }
            } else {
                skill = 1;
                frame.Set<std::int32_t>(0x2C, 1);
                frame.Set<std::int32_t>(0x18, type);
            }
            const std::int32_t index = frame.Get<std::int16_t>(0x18);
            if (index < 0 || index >= kInfoCount) {
                Problem(problems, "weapon.dat: " + frame.String(0xC0) + " writes outside the table");
                continue;
            }
            WeaponInfo& info = infos_[index];
            info.fire = FindWeaponFireType(frame.String(0xE0));
            info.targetRange = frame.Get<float>(0x10);
            info.weaponRange = frame.Get<float>(0x14);
            info.modelId1 = frame.Get<std::int32_t>(0x1C);
            info.modelId2 = frame.Get<std::int32_t>(0x24);
            info.slot = frame.Get<std::int32_t>(0x28);
            info.flags = frame.Get<std::uint32_t>(0x20);
            info.ammoClip = frame.Get<std::uint16_t>(0x90);
            info.damage = frame.Get<std::uint16_t>(0x54);
            info.fireOffset = {frame.Get<float>(0x30), frame.Get<float>(0x34), frame.Get<float>(0x38)};
            info.skillLevel = skill;
            info.reqStatLevel = frame.Get<std::int32_t>(0x8C);
            info.accuracy = frame.Get<float>(0x5C);
            info.moveSpeed = frame.Get<float>(0x94);
            info.animLoopStart = Frames(frame.Get<std::int32_t>(0x4C));
            info.animLoopEnd = Frames(frame.Get<std::int32_t>(0x88));
            info.animLoopFire = Frames(frame.Get<std::int32_t>(0x6C));
            info.animLoop2Start = Frames(frame.Get<std::int32_t>(0x80));
            info.animLoop2End = Frames(frame.Get<std::int32_t>(0x74));
            info.animLoop2Fire = Frames(frame.Get<std::int32_t>(0x84));
            info.breakoutTime = Frames(frame.Get<std::int32_t>(0x7C));
            info.speed = frame.Get<float>(0x3C);
            info.radius = frame.Get<float>(0x48);
            info.lifespan = frame.Get<float>(0x44);
            info.spread = frame.Get<float>(0x40);
            const std::string group = frame.String(0xA0);
            if (!IsNull(group)) {
                if (const std::int32_t id = FindGroup(anims, group); id >= 0) { info.animGroup = id; }
            }
            if (info.animGroup >= kFirstAimGroup && info.animGroup <= kFirstAimGroup + kAimOffsetCount - 1) {
                info.aimOffsetIndex = static_cast<std::int16_t>(info.animGroup - kFirstAimGroup);
            }
            info.animLoopEnd = LoopEnd(info.animLoopStart, info.animLoopEnd);
            info.animLoop2End = LoopEnd(info.animLoop2Start, info.animLoop2End);
            if (skill == 1 && type != weapon::Detonator && info.modelId1 > 0) {
                modelWeapons_[info.modelId1] = type;
            }
        } else if (first == '%') {
            frame.Scan(line, "%s %s %f %f %f %f %d %d %d %d",
                       {0x98, 0xA0, 0x30, 0x38, 0x10, 0x14, 0x50, 0x58, 0x60, 0x68});
            std::int32_t group = FindGroup(anims, frame.String(0xA0));
            if (group < 0) { group = groups; }
            const std::int32_t index = group - kFirstAimGroup;
            if (index < 0 || index >= kAimOffsetCount) {
                Problem(problems, "weapon.dat: aim offsets of " + frame.String(0xA0) + " fall outside the table");
                continue;
            }
            WeaponAimOffset& offset = aimOffsets_[index];
            offset.aimX = frame.Get<float>(0x30);
            offset.aimZ = frame.Get<float>(0x38);
            offset.duckX = frame.Get<float>(0x10);
            offset.duckZ = frame.Get<float>(0x14);
            offset.rLoadA = frame.Get<std::uint16_t>(0x50);
            offset.rLoadB = frame.Get<std::uint16_t>(0x58);
            offset.crouchRLoadA = frame.Get<std::uint16_t>(0x60);
            offset.crouchRLoadB = frame.Get<std::uint16_t>(0x68);
        } else {
            frame.Scan(line, "%s", {0xC0});
            if (frame.String(0xC0).compare(0, 13, "ENDWEAPONDATA") == 0) { break; }
        }
    }
}

}
