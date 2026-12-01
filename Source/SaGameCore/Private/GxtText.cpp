#include "GxtText.h"

#include "AnimBlendHierarchy.h" // UppercaseKey (CKeyGen::GetUppercaseKey)

#include <cstring>

namespace sa::ui {

namespace {

std::uint32_t U32(std::span<const std::uint8_t> file, std::size_t at) {
    return static_cast<std::uint32_t>(file[at]) | static_cast<std::uint32_t>(file[at + 1]) << 8 |
           static_cast<std::uint32_t>(file[at + 2]) << 16 | static_cast<std::uint32_t>(file[at + 3]) << 24;
}

const GxtChar kEmpty[1] = {0};

}

bool GxtText::Load(std::span<const std::uint8_t> file, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (file.size() < 4) {
        return fail("GXT file too short");
    }
    const unsigned encoding = file[2] | file[3] << 8;
    if (encoding != 8) {
        return fail("GXT file is not 8-bit");
    }
    keys_.clear();
    data_.clear();
    bool haveKeys = false, haveData = false;
    std::size_t offset = 4;
    while (!haveKeys || !haveData) {
        if (offset + 8 > file.size()) {
            return fail("GXT file has no TKEY/TDAT");
        }
        const char* magic = reinterpret_cast<const char*>(file.data() + offset);
        const std::uint32_t size = U32(file, offset + 4);
        offset += 8;
        if (offset + size > file.size()) {
            return fail("GXT chunk past the end of the file");
        }
        if (std::memcmp(magic, "TKEY", 4) == 0) {
            keys_.resize(size / 8);
            for (std::size_t i = 0; i < keys_.size(); ++i) {
                keys_[i] = {U32(file, offset + 8 * i), U32(file, offset + 8 * i + 4)};
            }
            haveKeys = true;
        } else if (std::memcmp(magic, "TDAT", 4) == 0) {
            data_.assign(file.begin() + static_cast<std::ptrdiff_t>(offset),
                         file.begin() + static_cast<std::ptrdiff_t>(offset + size));
            haveData = true;
        }
        offset += size;
    }
    data_.push_back(0);
    return true;
}

const GxtChar* GxtText::Search(const std::vector<Key>& keys, const std::vector<GxtChar>& data, std::uint32_t hash) {
    // CKeyArray::BinarySearch (0x69F570).
    int first = 0, last = static_cast<int>(keys.size()) - 1;
    while (first <= last) {
        const int middle = (first + last) >> 1;
        const std::uint32_t entry = keys[middle].hash;
        if (hash == entry) {
            return keys[middle].offset < data.size() ? data.data() + keys[middle].offset : kEmpty;
        }
        if (hash > entry) {
            first = middle + 1;
        } else {
            last = middle - 1;
        }
    }
    return nullptr;
}

const GxtChar* GxtText::Get(const char* key) const {
    if (!key || !key[0] || key[0] == ' ') {
        return kEmpty;
    }
    const std::uint32_t hash = UppercaseKey(key);
    if (const GxtChar* text = Search(keys_, data_, hash)) {
        return text;
    }
    if (const GxtChar* text = Search(missionKeys_, missionData_, hash)) {
        return text;
    }
    return kEmpty;
}

bool GxtText::ReadKeys(std::span<const std::uint8_t> file, std::size_t offset, std::vector<Key>& keys,
                       std::vector<GxtChar>& data, std::string* error) {
    keys.clear();
    data.clear();
    bool haveKeys = false, haveData = false;
    while (!haveKeys || !haveData) {
        if (offset + 8 > file.size()) {
            if (error) {
                *error = "GXT table has no TKEY/TDAT";
            }
            return false;
        }
        const char* magic = reinterpret_cast<const char*>(file.data() + offset);
        const std::uint32_t size = U32(file, offset + 4);
        offset += 8;
        if (offset + size > file.size()) {
            if (error) {
                *error = "GXT chunk past the end of the file";
            }
            return false;
        }
        if (std::memcmp(magic, "TKEY", 4) == 0) {
            keys.resize(size / 8);
            for (std::size_t i = 0; i < keys.size(); ++i) {
                keys[i] = {U32(file, offset + 8 * i), U32(file, offset + 8 * i + 4)};
            }
            haveKeys = true;
        } else if (std::memcmp(magic, "TDAT", 4) == 0) {
            data.assign(file.begin() + static_cast<std::ptrdiff_t>(offset),
                        file.begin() + static_cast<std::ptrdiff_t>(offset + size));
            haveData = true;
        }
        offset += size;
    }
    data.push_back(0);
    return true;
}

bool GxtText::LoadMissionText(std::span<const std::uint8_t> file, const char* table, std::string* error) {
    missionKeys_.clear();
    missionData_.clear();
    if (file.size() < 12 || std::memcmp(file.data() + 4, "TABL", 4) != 0) {
        if (error) {
            *error = "GXT file has no TABL";
        }
        return false;
    }
    const std::uint32_t size = U32(file, 8);
    for (std::size_t at = 12; at + 12 <= 12 + size && at + 12 <= file.size(); at += 12) {
        char name[9]{};
        std::memcpy(name, file.data() + at, 8);
        if (std::strcmp(name, table) == 0) {
            // A mission table starts with its 8-byte name, then TKEY and TDAT.
            return ReadKeys(file, U32(file, at + 8) + 8, missionKeys_, missionData_, error);
        }
    }
    if (error) {
        *error = std::string("GXT file has no table ") + table;
    }
    return false;
}

}
