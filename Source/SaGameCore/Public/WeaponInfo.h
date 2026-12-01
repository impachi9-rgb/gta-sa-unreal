#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

// CWeaponInfo (data/weapon.dat) and CTaskSimpleFight's combo table (data/melee.dat) as the
// gta_sa.exe 1.0 US loaders fill them: CWeaponInfo::Initialise (0x5BF750), LoadWeaponData
// (0x5BE670), FindWeaponType (0x743D10), FindWeaponFireType (0x5BCF30), GetWeaponInfo
// (0x743C60), GetSkillStatIndex (0x743CD0), GetTargetHeadRange (0x743D50),
// GetWeaponReloadTime (0x743D70), CTaskSimpleFight::LoadMeleeData (0x5BEDC0) and
// CTaskSimpleFight::GetComboType (0x61DB30). gta-reversed afbc26d7 is the map of names;
// docs/notes/weapons.ru.md lists where the executable differs from it.
namespace sa {

class AnimManager;

// eWeaponType.
namespace weapon {
inline constexpr std::int32_t Unarmed = 0, BrassKnuckle = 1, GolfClub = 2, Nightstick = 3, Knife = 4,
    BaseballBat = 5, Shovel = 6, PoolCue = 7, Katana = 8, Chainsaw = 9, Dildo1 = 10, Dildo2 = 11, Vibe1 = 12,
    Vibe2 = 13, Flowers = 14, Cane = 15, Grenade = 16, Teargas = 17, Molotov = 18, Rocket = 19, RocketHs = 20,
    FreefallBomb = 21, Pistol = 22, PistolSilenced = 23, DesertEagle = 24, Shotgun = 25, Sawnoff = 26,
    Spas12 = 27, MicroUzi = 28, Mp5 = 29, Ak47 = 30, M4 = 31, Tec9 = 32, CountryRifle = 33, SniperRifle = 34,
    RLauncher = 35, RLauncherHs = 36, Flamethrower = 37, Minigun = 38, SatchelCharge = 39, Detonator = 40,
    Spraycan = 41, Extinguisher = 42, Camera = 43, NightVision = 44, Infrared = 45, Parachute = 46,
    LastWeapon = 47, Armour = 48, Unidentified = 55;
}

// eWeaponFire.
enum class WeaponFire : std::int32_t { Melee = 0, InstantHit = 1, Projectile = 2, AreaEffect = 3, Camera = 4, Use = 5 };

// eWeaponSkill: the table index of GetWeaponInfo.
enum class WeaponSkill : std::int32_t { Poor = 0, Std = 1, Pro = 2, Cop = 3 };

// CWeaponInfo::m_nFlags bits (gta-reversed names).
namespace weapon_flag {
inline constexpr std::uint32_t CanAim = 0x1, AimWithArm = 0x2, FirstPerson = 0x4, OnlyFreeAim = 0x8,
    MoveAim = 0x10, MoveFire = 0x20, Throw = 0x100, Heavy = 0x200, ContinuousFire = 0x400, TwinPistol = 0x800,
    Reload = 0x1000, CrouchFire = 0x2000, Reload2Start = 0x4000, LongReload = 0x8000, Slowdown = 0x10000,
    RandSpeed = 0x20000, Expands = 0x40000;
}

// CWeaponInfo (0x70 bytes); field comments give the offsets.
struct WeaponInfo {
    WeaponFire fire{WeaponFire::Melee}; // +0x00
    float targetRange{};                // +0x04
    float weaponRange{};                // +0x08
    std::int32_t modelId1{-1};          // +0x0C
    std::int32_t modelId2{-1};          // +0x10
    std::int32_t slot{-1};              // +0x14
    std::uint32_t flags{};              // +0x18
    std::int32_t animGroup{};           // +0x1C AssocGroupId
    std::uint16_t ammoClip{};           // +0x20
    std::uint16_t damage{};             // +0x22
    Vector3 fireOffset{};               // +0x24
    std::int32_t skillLevel{1};         // +0x30
    std::int32_t reqStatLevel{};        // +0x34
    float accuracy{1.0f};               // +0x38
    float moveSpeed{1.0f};              // +0x3C
    float animLoopStart{};              // +0x40
    float animLoopEnd{};                // +0x44
    float animLoopFire{};               // +0x48
    float animLoop2Start{};             // +0x4C
    float animLoop2End{};               // +0x50
    float animLoop2Fire{};              // +0x54
    float breakoutTime{};               // +0x58
    float speed{};                      // +0x5C
    float radius{};                     // +0x60
    float lifespan{};                   // +0x64
    float spread{};                     // +0x68
    std::int16_t aimOffsetIndex{};      // +0x6C
    std::uint8_t baseCombo{4};          // +0x6E eMeleeCombo
    std::uint8_t numCombos{1};          // +0x6F

    bool Has(std::uint32_t flag) const { return (flags & flag) != 0; }
    // GetTargetHeadRange (0x743D50): (skill + 2) * weaponRange * 0.04 in single precision.
    float TargetHeadRange() const;
};

// CWeaponInfo::ms_WeaponAimOffsets (0xC8A8A8, 0x18 bytes each, anim groups python..spraycan).
struct WeaponAimOffset {
    float aimX{}, aimZ{}, duckX{}, duckZ{};
    std::uint16_t rLoadA{}, rLoadB{}, crouchRLoadA{}, crouchRLoadB{};
};

class SA_CORE_API WeaponInfoTable {
public:
    static constexpr int kInfoCount = 80;        // 47 standard + 11 weapons x poor/pro/cop
    static constexpr int kAimOffsetCount = 21;   // ANIM_GROUP_PYTHON (11) .. ANIM_GROUP_SPRAYCAN (31)
    static constexpr std::int32_t kFirstAimGroup = 11;

    // CWeaponInfo::Initialise without the file. CWeaponInfo::Shutdown (0x743C50) is a bare RET.
    WeaponInfoTable();

    // CWeaponInfo::LoadWeaponData on data/weapon.dat (opened "rb"). Anim group names resolve
    // against the definitions as CAnimManager::GetAnimGroupName lists them. Rows the exe would
    // read with an uninitialised or out-of-table index are reported in problems and skipped.
    void LoadWeaponData(std::string_view bytes, const AnimManager& anims, std::string* problems = nullptr);

    // GetWeaponInfo(type, skill) (0x743C60): the table index (int16)(type + 0x19 / + 0 / + 0x24
    // / + 0x2F) for poor / std / pro / cop, any other skill std. nullptr outside the table (the
    // exe returns a pointer past it).
    const WeaponInfo* Get(std::int32_t type, std::int32_t skill = 1) const;
    WeaponInfo* Get(std::int32_t type, std::int32_t skill = 1);
    const WeaponInfo& At(int index) const { return infos_[index]; }
    const WeaponAimOffset& AimOffset(int index) const { return aimOffsets_[index]; }
    const WeaponAimOffset& AimOffset(const WeaponInfo& info) const { return aimOffsets_[info.aimOffsetIndex]; }
    // GetWeaponReloadTime (0x743D70) in milliseconds.
    std::uint32_t ReloadTime(const WeaponInfo& info) const;
    // CWeaponModelInfo::m_weaponInfo (+0x24) of the weapon models the loader sets.
    const std::unordered_map<std::int32_t, std::int32_t>& ModelWeapons() const { return modelWeapons_; }

    static std::int32_t FindWeaponType(std::string_view name);     // 0x743D10, 0 when unknown
    static WeaponFire FindWeaponFireType(std::string_view name);   // 0x5BCF30, instant hit when unknown
    static std::int32_t SkillStatIndex(std::int32_t type);         // 0x743CD0, -1 without skills
    static const char* WeaponName(std::int32_t type);              // ms_aWeaponNames (0x8D6150)

private:
    std::array<WeaponInfo, kInfoCount> infos_{};
    std::array<WeaponAimOffset, kAimOffsetCount> aimOffsets_{};
    std::unordered_map<std::int32_t, std::int32_t> modelWeapons_;
};

// eMeleeCombo: the combos of melee.dat in file order, UNARMED_1 (4) .. FLOWERS (16).
namespace melee_combo {
inline constexpr std::uint8_t Unarmed1 = 4, Unarmed2 = 5, Unarmed3 = 6, Unarmed4 = 7, BaseballBat = 8,
    Knife = 9, GolfClub = 10, Sword = 11, Chainsaw = 12, Dildo = 13, Flowers = 14;
inline constexpr int kFirst = 4, kCount = 13;
}

// The attack lines of a combo (ATTACK1..3, AGROUND, AMOVING).
namespace melee_attack {
inline constexpr int Attack1 = 0, Attack2 = 1, Attack3 = 2, Ground = 3, Moving = 4, Count = 5;
}

// CTaskSimpleFight::m_aComboData entry (0x88 bytes at 0xC170D0); offsets relative to it.
struct MeleeCombo {
    std::int32_t animGroup{0x21};                     // +0x00 (ANIMGROUP)
    float range{1.5f};                                // +0x04 (RANGES)
    std::array<float, 5> fireTime{100, 100, 100, 100, 100};      // +0x08 hit / 30
    std::array<float, 5> comboFollowOnTime{100, 100, 100, 100, 100}; // +0x1C chain / 30
    std::array<float, 5> radius{1, 1, 1, 1, 1};       // +0x30
    float groundLoopStart{};                          // +0x44 groundLoop / 30
    float blockStart{100.0f}, blockEnd{100.0f};       // +0x48, +0x4C (ABLOCK) / 30
    std::array<std::uint8_t, 5> hitLevel{7, 7, 7, 7, 7}; // +0x50 (CTaskSimpleFight::GetHitLevel 0x5BD360)
    std::array<std::uint8_t, 5> damage{};             // +0x55
    std::array<std::int32_t, 5> hitAnim{};            // +0x5C hit (GetHitAnimId 0x5BD3B0)
    std::array<std::int32_t, 5> altHitAnim{};         // +0x70 altHit
    std::uint16_t flags{};                            // +0x84 (FLAGS, low 16 bits)
};

// CTaskSimpleFight::m_aHitOffset (0xC177D0, 12 bytes each): the LEVEL lines.
struct MeleeLevel {
    float x{}, y{0.75f}, z{};
};

struct SA_CORE_API MeleeData {
    std::array<MeleeCombo, melee_combo::kCount> combos{};
    std::array<MeleeLevel, 7> levels{};

    // CTaskSimpleFight::LoadMeleeData on data/melee.dat (opened "rb"). A LEVEL or combo past
    // the tables (the exe writes past them) is reported in problems and skipped.
    void Load(std::string_view bytes, const AnimManager& anims, std::string* problems = nullptr);
    const MeleeCombo& Combo(std::uint8_t combo) const { return combos[combo - melee_combo::kFirst]; }

    static std::uint8_t ComboType(std::string_view name);      // GetComboType 0x61DB30
    static std::uint8_t HitLevel(std::string_view name);       // 0x5BD360
    static std::int32_t HitAnimId(std::int32_t index);         // 0x5BD3B0
};

}
