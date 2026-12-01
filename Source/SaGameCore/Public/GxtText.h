#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sa::ui {

using GxtChar = std::uint8_t; // the PC game's 8-bit GXT encoding

// CText (0x6A01A0 Load, 0x6A0050 Get) for the main table of an SA GXT file (version 4,
// 8 bits per character): the TABL chunk is skipped, TKEY entries are (offset into TDAT,
// CKeyGen::GetUppercaseKey of the key) sorted by key, TDAT holds the strings.
class SA_CORE_API GxtText {
public:
    bool Load(std::span<const std::uint8_t> file, std::string* error = nullptr);
    // CText::LoadMissionText (0x69F9A0): the named table of the file's TABL list (INTRO1,
    // SWEET1, ...) as the mission keys, which Get searches after the main table.
    bool LoadMissionText(std::span<const std::uint8_t> file, const char* table, std::string* error = nullptr);
    // A missing or empty key gives the empty string, as CText::Get returns GxtErrorString.
    const GxtChar* Get(const char* key) const;
    std::size_t Size() const { return keys_.size(); }

private:
    struct Key {
        std::uint32_t offset{};
        std::uint32_t hash{};
    };
    static bool ReadKeys(std::span<const std::uint8_t> file, std::size_t offset, std::vector<Key>& keys,
                         std::vector<GxtChar>& data, std::string* error);
    static const GxtChar* Search(const std::vector<Key>& keys, const std::vector<GxtChar>& data, std::uint32_t hash);
    std::vector<Key> keys_;
    std::vector<GxtChar> data_;
    std::vector<Key> missionKeys_;
    std::vector<GxtChar> missionData_;
};

// AsciiToGxtChar (0x718600) for the 8-bit encoding: a byte copy.
inline std::vector<GxtChar> AsciiToGxt(const std::string& text) {
    std::vector<GxtChar> out(text.begin(), text.end());
    out.push_back(0);
    return out;
}

}
