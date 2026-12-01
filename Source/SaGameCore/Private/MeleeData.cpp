#include "WeaponInfo.h"

#include "AnimManager.h"
#include "DataScan.h"
#include "SurfaceHandlingText.h"

namespace sa {
namespace {

float Frames(float frames) {
    volatile float value = frames;
    value = value * (1.0f / 30.0f);
    return value;
}

bool StartsWith(const std::string& line, const char* prefix, std::size_t count) {
    return line.compare(0, count, prefix) == 0 && line.size() >= count;
}

}

// GetComboType (0x61DB30): full-string compares, UNARMED (the default as well) to FLOWERS.
std::uint8_t MeleeData::ComboType(std::string_view name) {
    if (name == "UNARMED") { return melee_combo::Unarmed1; }
    if (name == "BBALLBAT") { return melee_combo::BaseballBat; }
    if (name == "KNIFE") { return melee_combo::Knife; }
    if (name == "GOLFCLUB") { return melee_combo::GolfClub; }
    if (name == "SWORD") { return melee_combo::Sword; }
    if (name == "CHAINSAW") { return melee_combo::Chainsaw; }
    if (name == "DILDO") { return melee_combo::Dildo; }
    if (name == "FLOWERS") { return melee_combo::Flowers; }
    return melee_combo::Unarmed1;
}

// 0x5BD360: only the first character counts. The two-letter compares (0x484C "HL", 0x4C4C,
// 0x474C) test the zero-extended first byte and never match, so "HL" is H, "LL" L, "GL" G and
// every other letter level 7.
std::uint8_t MeleeData::HitLevel(std::string_view name) {
    const char c = name.empty() ? '\0' : name[0];
    switch (c) {
    case 'H': return 0;
    case 'L': return 1;
    case 'G': return 2;
    case 'B': return 3;
    default: return 7;
    }
}

// 0x5BD3B0: 1 -> 0x3D, 3..8 -> 0x3F..0x44, anything else (2 included) 0x3E.
std::int32_t MeleeData::HitAnimId(std::int32_t index) {
    switch (index) {
    case 1: return 0x3D;
    case 3: return 0x3F;
    case 4: return 0x40;
    case 5: return 0x41;
    case 6: return 0x42;
    case 7: return 0x43;
    case 8: return 0x44;
    default: return 0x3E;
    }
}

// CTaskSimpleFight::LoadMeleeData (0x5BEDC0). The combo lines are taken by position after
// START_COMBO, not by keyword; frame offsets are the exe's esp offsets in the line loop.
void MeleeData::Load(std::string_view bytes, const AnimManager& anims, std::string* problems) {
    *this = MeleeData{};
    datascan::Frame frame(0x100);
    // The level temporaries the initialisation leaves (0x5BEE38..0x5BEEE3): 0, 0.75, 0.
    frame.Set<float>(0x48, 0.75f);
    datafile::Lines lines(bytes, false);
    bool inCombo = false, inLevels = false;
    int lineIndex = 0;  // ebx
    int combo = 0;      // ebp / 0x88
    std::string line;
    while (lines.Next(line)) {
        if (line.empty() || line[0] == '#') { continue; }
        if (StartsWith(line, "END_MELEE_DATA", 14)) { break; }
        if (!inCombo && !inLevels) {
            if (StartsWith(line, "START_COMBO", 11)) { inCombo = true; }
            else if (StartsWith(line, "START_LEVELS", 12)) { inLevels = true; }
            continue;
        }
        if (StartsWith(line, "END_COMBO", 9)) {
            if (inCombo) { ++combo; }
            inCombo = inLevels = false;
            lineIndex = 0;
            continue;
        }
        if (inLevels) {
            frame.Scan(line, "%s %f %f %f", {0x50, 0x44, 0x48, 0x4C});
            if (lineIndex < static_cast<int>(levels.size())) {
                levels[lineIndex] = {frame.Get<float>(0x44), frame.Get<float>(0x48), frame.Get<float>(0x4C)};
            } else {
                if (problems) { *problems += "melee.dat: a LEVEL past the table\n"; }
            }
            ++lineIndex;
            continue;
        }
        ++lineIndex;
        if (combo >= melee_combo::kCount) {
            if (problems) { *problems += "melee.dat: a combo past the table\n"; }
            continue;
        }
        MeleeCombo& data = combos[combo];
        switch (lineIndex - 1) {
        case 0: { // ANIMGROUP
            frame.Scan(line, "%s %s", {0x50, 0x70});
            const std::string group = frame.String(0x70);
            const auto& definitions = anims.Definitions();
            for (std::size_t i = 0; i < definitions.size(); ++i) {
                if (definitions[i].groupName == group) {
                    data.animGroup = static_cast<std::int32_t>(i);
                    break;
                }
            }
            break;
        }
        case 1: // RANGES
            frame.Scan(line, "%s %f", {0x50, 0x28});
            data.range = frame.Get<float>(0x28);
            break;
        case 2: case 3: case 4: case 5: case 6: { // ATTACK1..3, AGROUND, AMOVING
            frame.Set<float>(0x1C, 0.0f); // 0x5BF171: groundLoop is zeroed before each attack line
            frame.Scan(line, "%s %f %f %f %s %d %d %d %f", {0x50, 0x20, 0x24, 0x2C, 0x70, 0x30, 0x34, 0x38, 0x1C});
            const int attack = lineIndex - 3;
            data.fireTime[attack] = Frames(frame.Get<float>(0x20));
            data.comboFollowOnTime[attack] = Frames(frame.Get<float>(0x24));
            data.radius[attack] = frame.Get<float>(0x2C);
            data.hitLevel[attack] = HitLevel(frame.String(0x70));
            data.damage[attack] = frame.Get<std::uint8_t>(0x30);
            data.hitAnim[attack] = static_cast<std::int16_t>(HitAnimId(frame.Get<std::int32_t>(0x34)));
            data.altHitAnim[attack] = static_cast<std::int16_t>(HitAnimId(frame.Get<std::int32_t>(0x38)));
            if (frame.Get<float>(0x1C) > 0.0f) { data.groundLoopStart = Frames(frame.Get<float>(0x1C)); }
            break;
        }
        case 7: // ABLOCK
            frame.Scan(line, "%s %f %f", {0x50, 0x20, 0x24});
            data.blockStart = Frames(frame.Get<float>(0x20));
            data.blockEnd = Frames(frame.Get<float>(0x24));
            break;
        case 8: // FLAGS
            frame.Scan(line, "%s %x", {0x50, 0x3C});
            data.flags = frame.Get<std::uint16_t>(0x3C);
            break;
        default:
            break;
        }
    }
}

}
