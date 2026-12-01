// CAnimManager's stock association definitions (ms_aAnimAssocDefinitions, 0x8AA5A8, 118 entries of
// 0x30 bytes), the clip names and the descriptor arrays they point at, and aStdAnimDescs (0x8A7788),
// read from the player's gta_sa.exe 1.0 US (docs/adr/0134-exe-tables-at-runtime.ru.md).
// gta-reversed afbc26d7 lists the same data (Animation/AnimAssocDefinitions.cpp,
// AnimAssocDescriptions.h) except the three entries after the bike descriptors that bmx, mtb and
// choppa read.
#include "AnimManager.h"

#include "ExeTablesInternal.h"

#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace sa {
namespace {

struct StockTables {
    std::deque<std::string> strings; // stable addresses for the char pointers below
    std::vector<std::vector<const char*>> names;
    std::vector<std::vector<AnimDescriptor>> descriptors;
    std::vector<StockAnimAssocDefinition> definitions;
    std::vector<AnimDescriptor> standard;
};
std::unique_ptr<const StockTables> gStock; // per-process: read once by exe_tables::LoadAnimManager

constexpr std::uint32_t kDefinitions = 0x8AA5A8;
constexpr std::uint32_t kDefinitionCount = 118;
constexpr std::uint32_t kStdDescriptors = 0x8A7788;
// aStdAnimDescs: the descriptors of the "default" group, which holds as many clips as any.
constexpr std::uint32_t kStdDescriptorCount = 191;

// AnimDescriptor in the exe: an int32 animation id and an int32 whose low word is the flags.
AnimDescriptor ReadDescriptor(ExeReader& reader, std::uint32_t at) {
    AnimDescriptor d{reader.I32(at), reader.U16(at + 4)};
    if (reader.U16(at + 6) != 0) {
        reader.Fail("descriptor flags above 16 bits");
    }
    return d;
}

}

std::span<const StockAnimAssocDefinition> StockAnimAssocDefinitions() {
    return gStock ? std::span<const StockAnimAssocDefinition>(gStock->definitions) : std::span<const StockAnimAssocDefinition>();
}

std::span<const AnimDescriptor> StdAnimDescriptors() {
    return gStock ? std::span<const AnimDescriptor>(gStock->standard) : std::span<const AnimDescriptor>();
}

namespace exe_tables {

bool LoadAnimManager(ExeReader& reader) {
    auto t = std::make_unique<StockTables>();
    struct Raw {
        const std::string* group;
        const std::string* block;
        std::int32_t modelIndex;
    };
    std::vector<Raw> raw;
    for (std::uint32_t i = 0; i < kDefinitionCount; ++i) {
        // GroupName[16], BlockName[16], modelIndex, animsCount, animNames, animDescs.
        const std::uint32_t at = kDefinitions + 0x30 * i;
        const std::string* group = &t->strings.emplace_back(reader.String(at, 16));
        const std::string* block = &t->strings.emplace_back(reader.String(at + 16, 16));
        const std::int32_t modelIndex = reader.I32(at + 32);
        const std::int32_t count = reader.I32(at + 36);
        const std::uint32_t names = reader.U32(at + 40);
        const std::uint32_t descriptors = reader.U32(at + 44);
        if (count < 0 || count > static_cast<std::int32_t>(kStdDescriptorCount)) {
            reader.Fail("group " + *group + " has " + std::to_string(count) + " animations");
        }
        if (!reader.Ok()) {
            return false;
        }
        std::vector<const char*>& groupNames = t->names.emplace_back();
        std::vector<AnimDescriptor>& groupDescriptors = t->descriptors.emplace_back();
        for (std::int32_t j = 0; j < count; ++j) {
            groupNames.push_back(t->strings.emplace_back(reader.String(reader.U32(names + 4 * j), 24)).c_str());
            groupDescriptors.push_back(ReadDescriptor(reader, descriptors + 8 * j));
        }
        raw.push_back({group, block, modelIndex});
    }
    for (std::uint32_t i = 0; i < kStdDescriptorCount; ++i) {
        t->standard.push_back(ReadDescriptor(reader, kStdDescriptors + 8 * i));
    }
    if (!reader.Ok()) {
        return false;
    }
    for (std::size_t i = 0; i < raw.size(); ++i) {
        t->definitions.push_back({raw[i].group->c_str(), raw[i].block->c_str(), raw[i].modelIndex, t->names[i],
                                  t->descriptors[i]});
    }
    gStock = std::move(t);
    return true;
}

}

}
