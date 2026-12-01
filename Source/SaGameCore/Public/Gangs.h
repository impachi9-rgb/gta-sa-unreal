// CGangs (Gang 0xC091F0, ten CGangInfo of 0x10 bytes) from the gta_sa.exe 1.0 US code: each gang's
// ped model override and its three weapons, which the scripts set and the saved game keeps
// (block 11). gta-reversed's Gangs.cpp is the map of names. docs/notes/savegame.ru.md.
#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sa {

// CGangInfo as it lies in memory; the constructor (0x5DE520) sets the override to -1 and the
// weapons to 0. The three bytes after the override are padding that Save and Load copy.
struct GangInfo {
    std::int8_t pedModelOverride{-1};
    std::array<std::uint8_t, 3> padding{};
    std::array<std::int32_t, 3> weapons{};
};

class SA_CORE_API Gangs {
public:
    static constexpr std::size_t kGangCount = 10;
    static constexpr std::size_t kSaveSize = kGangCount * 0x10;

    // 0x5DE680: the weapons of gangs 0, 1, 2, 4, 5, 6 and 7; gangs 3, 8 and 9 and every
    // override keep what they hold.
    void Initialise();
    // 0x5DE550: a negative weapon leaves that slot as it is.
    void SetGangWeapons(std::int16_t gang, std::int32_t weapon1, std::int32_t weapon2, std::int32_t weapon3);
    void SetGangPedModelOverride(std::int16_t gang, std::int8_t index) { gangs[gang].pedModelOverride = index; } // 0x5DE580

    // CGangs::Save (0x5D3A60) / Load (0x5D3A90): the ten entries as they lie in memory. Load
    // returns the bytes used, or 0 for a short block.
    std::vector<std::uint8_t> Save() const;
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    std::array<GangInfo, kGangCount> gangs{};
};

}
