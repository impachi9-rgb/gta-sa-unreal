#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

struct PedStat {
    std::uint32_t id{};
    std::array<char, 24> name{};
    float fleeDistance{20.f}, headingChangeRate{15.f};
    std::uint8_t fear{50}, temper{50}, lawfulness{50}, sexiness{50};
    float attackStrength{1.f}, defendWeakness{1.f};
    std::uint16_t flags{};
    std::int8_t defaultDecisionMaker{};
    std::uint8_t padding{};
};

class SA_CORE_API PedStats {
public:
    bool Initialise(std::string_view bytes, std::string* error = nullptr);
    bool LoadPedStats(std::string_view bytes, std::string* error = nullptr);
    unsigned GetPedStatType(std::string_view name) const;
    const PedStat* GetPedStatInfo(std::string_view name) const;
    const PedStat* GetPedStatByArrayIndex(unsigned index) const;
    const std::array<PedStat, 43>& Stats() const { return stats_; }
    unsigned LoadedCount() const { return loadedCount_; }

private:
    std::array<PedStat, 43> stats_{};
    unsigned loadedCount_{};
};

enum class AcquaintanceKind : std::uint8_t { Respect, Like, Ignore, Dislike, Hate };

struct PedAcquaintances {
    std::array<std::uint32_t, 5> masks{};
};

class SA_CORE_API PedTypes {
public:
    bool Initialise(std::string_view bytes, std::string* error = nullptr);
    bool LoadPedData(std::string_view bytes, std::string* error = nullptr);
    static std::int32_t FindPedType(std::string_view name);
    static std::string_view GetPedTypeName(unsigned type);
    static std::uint32_t GetPedFlag(std::int32_t type);
    static bool PoliceDontCareAboutCrimesAgainstPedType(std::int32_t type);
    const PedAcquaintances* GetPedTypeAcquaintances(unsigned type) const;
    std::uint32_t GetPedTypeAcquaintances(AcquaintanceKind kind, unsigned type) const;
    bool SetAcquaintances(AcquaintanceKind kind, unsigned type, std::uint32_t mask);
    bool SetPedTypeAsAcquaintance(AcquaintanceKind kind, unsigned type, std::uint32_t mask);
    bool ClearPedTypeAcquaintances(AcquaintanceKind kind, unsigned type);
    bool ClearPedTypeAsAcquaintance(AcquaintanceKind kind, unsigned type, std::uint32_t mask);
    const std::array<PedAcquaintances, 32>& Types() const { return types_; }
    // CPedType::Save (0x5D3CD0) / Load (0x5D3D10), block 19: the five acquaintance masks of each
    // of the 32 types (GetAcquaintances / SetAcquaintances). Load returns the bytes used, or 0
    // for a short block.
    static constexpr std::size_t kSaveSize = 32 * 5 * 4;
    std::vector<std::uint8_t> Save() const;
    std::size_t Load(const std::uint8_t* data, std::size_t size);

private:
    std::array<PedAcquaintances, 32> types_{};
};

}
