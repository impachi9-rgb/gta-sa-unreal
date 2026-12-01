// Behaviour of the CWeaponInfo (weapon.dat) and melee.dat loaders ported from the gta_sa.exe
// 1.0 US disassembly. With the directory tools/prepare_weapon_info_oracle.py writes, every case
// (the user's files and seeded mutations of them) is loaded by the port and compared byte for
// byte with the tables the executable's own loaders produced.
#include "AnimManager.h"
#include "WeaponInfo.h"
#include "ExeTablesForTests.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

template <typename T>
void Put(std::vector<std::uint8_t>& out, std::size_t offset, T value) {
    std::memcpy(out.data() + offset, &value, sizeof(T));
}

std::string Hex(const std::vector<std::uint8_t>& bytes) {
    static const char* digits = "0123456789abcdef";
    std::string text;
    for (std::uint8_t b : bytes) {
        text += digits[b >> 4];
        text += digits[b & 15];
    }
    return text;
}

std::vector<std::uint8_t> Bytes(const sa::WeaponInfo& i) {
    std::vector<std::uint8_t> b(0x70);
    Put(b, 0x00, static_cast<std::int32_t>(i.fire));
    Put(b, 0x04, i.targetRange);
    Put(b, 0x08, i.weaponRange);
    Put(b, 0x0C, i.modelId1);
    Put(b, 0x10, i.modelId2);
    Put(b, 0x14, i.slot);
    Put(b, 0x18, i.flags);
    Put(b, 0x1C, i.animGroup);
    Put(b, 0x20, i.ammoClip);
    Put(b, 0x22, i.damage);
    Put(b, 0x24, i.fireOffset.x);
    Put(b, 0x28, i.fireOffset.y);
    Put(b, 0x2C, i.fireOffset.z);
    Put(b, 0x30, i.skillLevel);
    Put(b, 0x34, i.reqStatLevel);
    Put(b, 0x38, i.accuracy);
    Put(b, 0x3C, i.moveSpeed);
    const float loops[] = {i.animLoopStart, i.animLoopEnd, i.animLoopFire, i.animLoop2Start, i.animLoop2End,
                           i.animLoop2Fire, i.breakoutTime, i.speed, i.radius, i.lifespan, i.spread};
    for (int k = 0; k < 11; ++k) { Put(b, 0x40 + 4 * k, loops[k]); }
    Put(b, 0x6C, i.aimOffsetIndex);
    Put(b, 0x6E, i.baseCombo);
    Put(b, 0x6F, i.numCombos);
    return b;
}

std::vector<std::uint8_t> Bytes(const sa::WeaponAimOffset& a) {
    std::vector<std::uint8_t> b(0x18);
    Put(b, 0x0, a.aimX);
    Put(b, 0x4, a.aimZ);
    Put(b, 0x8, a.duckX);
    Put(b, 0xC, a.duckZ);
    Put(b, 0x10, a.rLoadA);
    Put(b, 0x12, a.rLoadB);
    Put(b, 0x14, a.crouchRLoadA);
    Put(b, 0x16, a.crouchRLoadB);
    return b;
}

std::vector<std::uint8_t> Bytes(const sa::MeleeCombo& c) {
    std::vector<std::uint8_t> b(0x88);
    Put(b, 0x0, c.animGroup);
    Put(b, 0x4, c.range);
    for (int k = 0; k < 5; ++k) {
        Put(b, 0x08 + 4 * k, c.fireTime[k]);
        Put(b, 0x1C + 4 * k, c.comboFollowOnTime[k]);
        Put(b, 0x30 + 4 * k, c.radius[k]);
        Put(b, 0x50 + k, c.hitLevel[k]);
        Put(b, 0x55 + k, c.damage[k]);
        Put(b, 0x5C + 4 * k, c.hitAnim[k]);
        Put(b, 0x70 + 4 * k, c.altHitAnim[k]);
    }
    Put(b, 0x44, c.groundLoopStart);
    Put(b, 0x48, c.blockStart);
    Put(b, 0x4C, c.blockEnd);
    Put(b, 0x84, c.flags);
    return b;
}

std::vector<std::uint8_t> Bytes(const sa::MeleeLevel& l) {
    std::vector<std::uint8_t> b(12);
    Put(b, 0, l.x);
    Put(b, 4, l.y);
    Put(b, 8, l.z);
    return b;
}

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

// The port's tables in the oracle's text form.
std::vector<std::string> Dump(const std::string& weapon, const std::string& melee) {
    sa::AnimManager anims;
    sa::WeaponInfoTable table;
    table.LoadWeaponData(weapon, anims);
    sa::MeleeData data;
    data.Load(melee, anims);
    std::vector<std::string> lines;
    for (int i = 0; i < sa::WeaponInfoTable::kInfoCount; ++i) {
        lines.push_back("info " + std::to_string(i) + " " + Hex(Bytes(table.At(i))));
    }
    for (int i = 0; i < sa::WeaponInfoTable::kAimOffsetCount; ++i) {
        lines.push_back("aim " + std::to_string(i) + " " + Hex(Bytes(table.AimOffset(i))));
    }
    for (int id = 0; id < 20000; ++id) {
        if (auto it = table.ModelWeapons().find(id); it != table.ModelWeapons().end()) {
            lines.push_back("model " + std::to_string(id) + " " + std::to_string(it->second));
        }
    }
    for (int i = 0; i < sa::melee_combo::kCount; ++i) {
        lines.push_back("combo " + std::to_string(i) + " " + Hex(Bytes(data.combos[i])));
    }
    for (int i = 0; i < 7; ++i) {
        lines.push_back("level " + std::to_string(i) + " " + Hex(Bytes(data.levels[i])));
    }
    return lines;
}

void Behaviour() {
    sa::AnimManager anims;
    const std::int32_t colt45 = anims.FindPedAnimGroup("colt45");
    // A gun row with skill rows; the optional projectile fields are absent.
    {
        sa::WeaponInfoTable t;
        t.LoadWeaponData("$ GRENADE PROJECTILE 30.0 40.0 342 -1 8 grenade 1 75 0 0 0 1 0 1.0 1.0 0 99 6 0 99 8 99 100 0.25 -1.0 800.0 1.0\n"
                         "$ PISTOL INSTANT_HIT 25.0 30.0 346 -1 2 colt45 17 25 0.25 0.05 0.09 0 0 0.75 1.0 6 17 6 6 16 6 99 3033\n"
                         "$ PISTOL INSTANT_HIT 30.0 35.0 346 -1 2 colt45 17 25 0.25 0.05 0.09 1 40 1.0 1.0 6 15 6 6 15 6 99 3033\n"
                         "% colt45 0.2 0.6 0.1 0.1 254 633 254 633\nENDWEAPONDATA\n$ M4 INSTANT_HIT 1 1 356 -1 5 rifle 50 30 0 0 0 1 0 1 1 0 0 0 0 0 0 0 0\n",
                         anims);
        const sa::WeaponInfo* poor = t.Get(sa::weapon::Pistol, 0);
        const sa::WeaponInfo* std = t.Get(sa::weapon::Pistol, 1);
        Check(poor && poor->accuracy == 0.75f && poor->skillLevel == 0, "pistol poor row");
        Check(std && std->accuracy == 1.0f && std->reqStatLevel == 40 && std->ammoClip == 17 && std->damage == 25,
              "pistol std row");
        Check(std->speed == 0.0f && std->spread == 0.0f, "absent projectile fields are zeroed");
        Check(std->animGroup == colt45 && std->aimOffsetIndex == colt45 - 11, "anim group and aim offset");
        Check(std->flags == 0x3033 && std->Has(sa::weapon_flag::Reload) && t.ReloadTime(*std) == 1000, "flags, reload");
        Check(std->animLoopStart == 6.0f * (1.0f / 30.0f), "loop start is frames x 1/30");
        Check(t.AimOffset(*std).rLoadA == 254 && t.AimOffset(*std).aimX == 0.2f, "aim offset row");
        Check(t.Get(sa::weapon::M4)->modelId1 == -1, "rows after ENDWEAPONDATA are not read");
        Check(t.ModelWeapons().at(346) == sa::weapon::Pistol && t.ModelWeapons().at(342) == sa::weapon::Grenade,
              "weapon model info");
        Check(t.Get(sa::weapon::Grenade)->lifespan == 800.0f && t.Get(sa::weapon::Grenade)->speed == 0.25f,
              "projectile fields");
    }
    // GetWeaponInfo has no range check: the poor skill of a weapon without skills is another row.
    {
        sa::WeaponInfoTable t;
        Check(t.Get(sa::weapon::Unarmed, 0) == t.Get(sa::weapon::Shotgun, 1), "unarmed poor is the shotgun row (index 25)");
        Check(t.Get(sa::weapon::Tec9, 3) == &t.At(79) && t.Get(sa::weapon::Tec9, 4) == t.Get(sa::weapon::Tec9), "cop/other");
        Check(sa::WeaponInfoTable::SkillStatIndex(sa::weapon::Tec9) == 75 &&
              sa::WeaponInfoTable::SkillStatIndex(sa::weapon::M4) == 78 &&
              sa::WeaponInfoTable::SkillStatIndex(sa::weapon::SniperRifle) == -1, "skill stats");
        Check(sa::WeaponInfoTable::FindWeaponType("pistol") == sa::weapon::Pistol &&
              sa::WeaponInfoTable::FindWeaponType("nope") == 0, "names ignore case, unknown is unarmed");
    }
    // Melee: lines by position, hit level from the first letter.
    {
        sa::MeleeData m;
        m.Load("START_LEVELS\nLEVEL_H 0.0 0.7 0.5\nEND_COMBO\nSTART_COMBO X\nANIMGROUP melee_1\nRANGES 1.6\n"
               "ATTACK1 5.0 10.0 0.4 HL 6 5 6\nATTACK2 8 17 0.4 N 9 2 9\nATTACK3 10 20 0.4 G 15 1 2\n"
               "AGROUND 10.5 20.0 0.4 G 25 4 4 8.5\nAMOVING 7 10 0.4 L 5 5 6\nABLOCK 6 11\nFLAGS 0x1060f\nEND_COMBO\n", anims);
        const sa::MeleeCombo& c = m.combos[0];
        Check(c.animGroup == anims.FindPedAnimGroup("melee_1") && c.range == 1.6f, "group and range");
        Check(c.hitLevel[0] == 0 && c.hitLevel[1] == 7 && c.hitLevel[2] == 2 && c.hitLevel[4] == 1, "hit levels");
        Check(c.hitAnim[0] == 0x41 && c.hitAnim[1] == 0x3E && c.altHitAnim[1] == 0x3E && c.hitAnim[2] == 0x3D, "hit anims");
        Check(c.groundLoopStart == 8.5f * (1.0f / 30.0f) && c.flags == 0x060F && c.damage[3] == 25, "ground loop, flags");
        Check(m.levels[0].z == 0.5f && m.levels[1].y == 0.75f, "levels");
        Check(m.combos[1].range == 1.5f && m.combos[1].animGroup == 0x21, "untouched combo keeps defaults");
    }
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behaviour();
    if (argc > 1) {
        const std::filesystem::path dir = argv[1];
        std::ifstream cases(dir / "cases.txt");
        int count = 0, mismatched = 0;
        for (std::string name; std::getline(cases, name);) {
            if (!name.empty() && name.back() == '\r') { name.pop_back(); }
            if (name.empty()) { continue; }
            const auto port = Dump(ReadFile(dir / (name + ".weapon.dat")), ReadFile(dir / (name + ".melee.dat")));
            std::istringstream expected(ReadFile(dir / (name + ".expected")));
            std::vector<std::string> lines;
            for (std::string line; std::getline(expected, line);) {
                if (!line.empty() && line.back() == '\r') { line.pop_back(); }
                if (!line.empty()) { lines.push_back(line); }
            }
            ++count;
            if (lines != port) {
                ++mismatched;
                if (mismatched <= 5) {
                    for (std::size_t i = 0; i < std::max(lines.size(), port.size()); ++i) {
                        const std::string a = i < lines.size() ? lines[i] : "", b = i < port.size() ? port[i] : "";
                        if (a != b) { std::cerr << name << "\n  exe  " << a << "\n  port " << b << '\n'; break; }
                    }
                }
            }
        }
        Check(count > 0, "oracle cases present");
        Check(mismatched == 0, std::to_string(mismatched) + " of " + std::to_string(count) + " cases differ");
        std::cout << count << " cases compared, " << mismatched << " differ\n";
    }
    if (failures) { std::cerr << failures << " failures\n"; return 1; }
    std::cout << "weapon_info_behavior: ok\n";
    return 0;
}
