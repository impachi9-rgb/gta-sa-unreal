#include "PedStats.h"

#include "SaveBytes.h"
#include "SurfaceHandlingText.h"

#include <utility>

namespace sa {
namespace {

constexpr std::array<std::string_view, 32> kNames{
    "PLAYER1",  "PLAYER2",  "PLAYER_NETWORK", "PLAYER_UNUSED", "CIVMALE",    "CIVFEMALE",
    "COP",      "GANG1",    "GANG2",          "GANG3",         "GANG4",      "GANG5",
    "GANG6",    "GANG7",    "GANG8",          "GANG9",         "GANG10",     "DEALER",
    "MEDIC",    "FIREMAN",  "CRIMINAL",       "BUM",           "PROSTITUTE", "SPECIAL",
    "MISSION1", "MISSION2", "MISSION3",       "MISSION4",      "MISSION5",   "MISSION6",
    "MISSION7", "MISSION8"};

}

// CPedType::FindPedType, 0x608790. Exact, case-sensitive C strings; 32 is not a ped.
std::int32_t PedTypes::FindPedType(std::string_view name) {
    name = name.substr(0, name.find('\0'));
    for (unsigned i = 0; i < kNames.size(); ++i) {
        if (kNames[i] == name) { return static_cast<int>(i); }
    }
    return 32;
}
std::string_view PedTypes::GetPedTypeName(unsigned type) {
    return type < 32 ? kNames[type] : std::string_view{};
}
// CPedType::GetPedFlag, 0x608830.
std::uint32_t PedTypes::GetPedFlag(std::int32_t type) {
    // The signed native comparison lets negative IDs reach x86's masked shift.
    return type < 32 ? 1u << (static_cast<std::uint32_t>(type) & 31) : 0;
}
bool PedTypes::PoliceDontCareAboutCrimesAgainstPedType(std::int32_t type) {
    return (type >= 7 && type <= 16) || type == 20 || type == 17;
}

// CPedType::GetPedTypeAcquaintances, 0x6089B0 (row), 0x6089D0 (mask).
const PedAcquaintances* PedTypes::GetPedTypeAcquaintances(unsigned type) const {
    return type < 32 ? &types_[type] : nullptr;
}
std::uint32_t PedTypes::GetPedTypeAcquaintances(AcquaintanceKind kind, unsigned type) const {
    const auto id = static_cast<unsigned>(kind);
    return type < 32 && id < 5 ? types_[type].masks[id] : 0;
}
bool PedTypes::SetAcquaintances(AcquaintanceKind kind, unsigned type, std::uint32_t mask) {
    const auto id = static_cast<unsigned>(kind);
    if (type >= 32 || id >= 5) { return false; }
    types_[type].masks[id] = mask;
    return true;
}
// CPedType::SetPedTypeAsAcquaintance, 0x608E20 -> CAcquaintance::SetAsAcquaintance 0x608DA0.
bool PedTypes::SetPedTypeAsAcquaintance(AcquaintanceKind kind, unsigned type, std::uint32_t mask) {
    const auto id = static_cast<unsigned>(kind);
    if (type >= 32 || id >= 5) { return false; }
    auto& row = types_[type].masks;
    if (row[id] & mask) { return true; }
    row[id] |= mask;
    for (unsigned i = 0; i < 5; ++i) {
        if (i != id) { row[i] &= ~mask; }
    }
    return true;
}
// CPedType::ClearPedTypeAcquaintances, 0x608A20.
bool PedTypes::ClearPedTypeAcquaintances(AcquaintanceKind kind, unsigned type) {
    return SetAcquaintances(kind, type, 0);
}
// CPedType::ClearPedTypeAsAcquaintance, 0x6089F0.
bool PedTypes::ClearPedTypeAsAcquaintance(AcquaintanceKind kind, unsigned type,
                                          std::uint32_t mask) {
    const auto id = static_cast<unsigned>(kind);
    if (type >= 32 || id >= 5) { return false; }
    types_[type].masks[id] &= ~mask;
    return true;
}

// CPedType::Initialise, 0x608E40: zero all 32 rows before loading.
bool PedTypes::Initialise(std::string_view bytes, std::string* error) {
    PedTypes pending;
    if (!pending.LoadPedData(bytes, error)) { return false; }
    *this = std::move(pending);
    return true;
}

// CPedType::LoadPedData, 0x608B30: replace only the categories present in the file.
bool PedTypes::LoadPedData(std::string_view bytes, std::string* error) {
    if (error) { error->clear(); }
    auto pending = types_;
    datafile::Lines lines(bytes, true);
    std::string line;
    unsigned type = 32;
    while (lines.Next(line)) {
        if (line.empty() || line.starts_with('#')) { continue; }
        const auto t = datafile::Tokens(line);
        const auto first = t.front();
        const int category = first == "Respect"   ? 0
                             : first == "Like"    ? 1
                             : first == "Dislike" ? 3
                             : first == "Hate"    ? 4
                                                  : -1;
        if (category < 0) {
            type = static_cast<unsigned>(FindPedType(first));
            continue;
        }
        if (type >= 32) {
            if (error) { *error = "Ped relationship has no valid source type"; }
            return false;
        }
        std::uint32_t mask{};
        for (unsigned i = 1; i < t.size(); ++i) {
            mask |= GetPedFlag(FindPedType(t[i]));
        }
        pending[type].masks[category] = mask;
    }
    types_ = pending;
    return true;
}

std::vector<std::uint8_t> PedTypes::Save() const {
    savebytes::Out out;
    for (const PedAcquaintances& type : types_) {
        for (const std::uint32_t mask : type.masks) out.Put(mask);
    }
    return std::move(out.bytes);
}

std::size_t PedTypes::Load(const std::uint8_t* data, std::size_t size) {
    if (size < kSaveSize) {
        return 0;
    }
    savebytes::In in{data, size};
    for (PedAcquaintances& type : types_) {
        for (std::uint32_t& mask : type.masks) mask = in.Get<std::uint32_t>();
    }
    return in.at;
}

}
