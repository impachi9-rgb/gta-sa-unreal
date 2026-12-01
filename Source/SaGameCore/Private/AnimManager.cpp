// CAnimManager's definitions, blocks and groups from gta_sa.exe 1.0 US: Initialise (0x5BF6B0),
// ReadAnimAssociationDefinitions (0x5BC910), AddAnimAssocDefinition (0x4D3BA0),
// AddAnimToAssocDefinition (0x4D3C80), RegisterAnimBlock (0x4D3E50), CreateAnimAssocGroups
// (0x4D3CC0) and CAnimBlendAssocGroup::CreateAssociations (0x4CE6E0).
#include "AnimManager.h"

#include <cstdlib>

namespace sa {
namespace {

constexpr std::size_t kGroupNameSize = 16;    // AnimAssocDefinition::GroupName, BlockName
constexpr std::size_t kAnimNameSize = 0x18;   // AddAnimAssocDefinition's name buffers (0x4D3C28)
constexpr std::size_t kLineSize = 0x200;      // CFileLoader::LoadLine's buffer (0x536F85)

char LowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// CRT _strcmpi (0x8229B6) in the "C" locale.
bool EqualNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (LowerAscii(a[i]) != LowerAscii(b[i])) {
            return false;
        }
    }
    return true;
}

// CFileMgr::ReadLine (0x5389B0, fgets into 0x200 bytes) and CFileLoader::LoadLine (0x536F80):
// control characters and commas become spaces, leading spaces and controls are skipped.
std::vector<std::string> LoadLines(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < text.size()) {
        std::string line;
        while (at < text.size() && line.size() < kLineSize - 1) {
            const char c = text[at++];
            line.push_back(c);
            if (c == '\n') {
                break;
            }
        }
        for (char& c : line) {
            if (static_cast<unsigned char>(c) < 0x20 || c == ',') {
                c = ' ';
            }
        }
        std::size_t first = 0;
        while (first < line.size() && static_cast<unsigned char>(line[first]) <= 0x20) {
            ++first;
        }
        lines.push_back(line.substr(first));
    }
    return lines;
}

// sscanf "%s": whitespace-separated words.
std::vector<std::string> Words(const std::string& line) {
    std::vector<std::string> words;
    std::size_t at = 0;
    while (at < line.size()) {
        while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) {
            ++at;
        }
        const std::size_t start = at;
        while (at < line.size() && line[at] != ' ' && line[at] != '\t') {
            ++at;
        }
        if (at > start) {
            words.emplace_back(line.substr(start, at - start));
        }
    }
    return words;
}

// sscanf "%d" on a whole word.
bool ParseCount(const std::string& word, int& out) {
    char* end = nullptr;
    const long value = std::strtol(word.c_str(), &end, 10);
    if (end == word.c_str() || value < 0 || value > 0x7FFF) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

bool Fail(std::string* error, std::string message) {
    if (error) {
        *error = std::move(message);
    }
    return false;
}

}

const AnimStaticAssociation* AnimAssocGroup::GetAnimation(std::int32_t animId) const {
    const std::int64_t index = static_cast<std::int64_t>(animId) - idOffset;
    if (index < 0 || index >= static_cast<std::int64_t>(associations.size())) {
        return nullptr;
    }
    return &associations[static_cast<std::size_t>(index)];
}

const AnimStaticAssociation* AnimAssocGroup::GetAnimation(std::string_view name) const {
    const std::uint32_t key = UppercaseKey(name);
    for (const AnimStaticAssociation& association : associations) {
        // CAnimBlendStaticAssociation::GetHashKey reads the hierarchy's key.
        if (association.hierarchy && UppercaseKey(association.hierarchy->name) == key) {
            return &association;
        }
    }
    return nullptr;
}

std::int32_t AnimAssocGroup::GetAnimationId(std::string_view name) const {
    const AnimStaticAssociation* association = GetAnimation(name);
    return association ? association->animId : -1;
}

AnimManager::AnimManager() {
    for (const StockAnimAssocDefinition& stock : StockAnimAssocDefinitions()) {
        AnimAssocDefinition definition;
        definition.groupName = stock.groupName;
        definition.blockName = stock.blockName;
        definition.modelIndex = stock.modelIndex;
        definition.animNames.assign(stock.animNames.begin(), stock.animNames.end());
        definition.descriptors = stock.descriptors;
        definitions_.push_back(std::move(definition));
    }
    RegisterAnimBlock("ped");
}

bool AnimManager::ReadAnimAssociationDefinitions(std::string_view text, std::string* error) {
    AnimAssocDefinition* definition = nullptr;
    for (const std::string& line : LoadLines(text)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::vector<std::string> words = Words(line);
        if (definition) {
            if (words.empty()) {
                continue;
            }
            if (words[0] == "end") { // memcmp(name, "end", 4)
                definition = nullptr;
                continue;
            }
            // AddAnimToAssocDefinition: the first empty name, without a bound.
            std::string* slot = nullptr;
            for (std::string& name : definition->animNames) {
                if (name.empty()) {
                    slot = &name;
                    break;
                }
            }
            if (!slot) {
                return Fail(error, definition->groupName + ": more animations than its count");
            }
            if (words[0].size() >= kAnimNameSize) {
                return Fail(error, words[0] + ": animation name longer than 23 characters");
            }
            *slot = words[0];
            continue;
        }
        // "%s %s %s %d": group, block, type (unused), count. The exe does not check the result.
        int count = 0;
        if (words.size() < 4 || !ParseCount(words[3], count)) {
            return Fail(error, "malformed group line: " + line);
        }
        if (words[0].size() >= kGroupNameSize || words[1].size() >= kGroupNameSize) {
            return Fail(error, words[0] + ": group or block name longer than 15 characters");
        }
        if (count > static_cast<int>(StdAnimDescriptors().size())) {
            return Fail(error, words[0] + ": more animations than aStdAnimDescs holds");
        }
        // AddAnimAssocDefinition: the next free slot; the table holds 0x91 definitions.
        if (definitions_.size() >= kMaxDefinitions) {
            return Fail(error, words[0] + ": the definition table is full");
        }
        AnimAssocDefinition added;
        added.groupName = words[0];
        added.blockName = words[1];
        added.modelIndex = kMaleModel;
        added.animNames.resize(static_cast<std::size_t>(count));
        added.descriptors = StdAnimDescriptors();
        definitions_.push_back(std::move(added));
        definition = &definitions_.back();
    }
    return true;
}

int AnimManager::RegisterAnimBlock(std::string_view name) {
    for (std::size_t i = 0; i < blocks_.size(); ++i) {
        if (EqualNoCase(blocks_[i].name, name)) {
            return static_cast<int>(i);
        }
    }
    AnimBlock& block = blocks_.emplace_back();
    block.name = std::string(name.substr(0, kGroupNameSize - 1)); // strncpy into Name[16]
    return static_cast<int>(blocks_.size() - 1);
}

int AnimManager::LoadAnimBlock(std::string_view name, std::vector<AnimBlendHierarchy> animations) {
    const int index = RegisterAnimBlock(name);
    AnimBlock& block = blocks_[static_cast<std::size_t>(index)];
    if (block.loaded) {
        return -1;
    }
    block.animations = std::move(animations);
    block.keys.clear();
    for (AnimBlendHierarchy& hierarchy : block.animations) {
        hierarchy.animBlockId = index; // CAnimManager::LoadAnimFile
        block.keys.push_back(UppercaseKey(hierarchy.name)); // CAnimBlendHierarchy::SetName
    }
    block.loaded = true;
    return index;
}

void AnimManager::CreateAnimAssocGroups(std::vector<std::string>* problems) {
    if (groups_.size() < definitions_.size()) {
        groups_.resize(definitions_.size()); // new CAnimBlendAssocGroup[ms_numAnimAssocDefinitions]
    }
    for (std::size_t i = 0; i < definitions_.size(); ++i) {
        const AnimAssocDefinition& definition = definitions_[i];
        AnimAssocGroup& group = groups_[i];
        const AnimBlock* block = GetAnimationBlock(definition.blockName);
        if (!block || !block->loaded || group.created) {
            continue;
        }
        // The exe binds the static associations to an instance of definition.modelIndex.
        group.groupId = static_cast<std::int32_t>(i);
        group.idOffset = definition.descriptors.empty() ? 0 : definition.descriptors[0].animId;
        group.block = block;
        group.associations.assign(definition.animNames.size(), AnimStaticAssociation{});
        group.created = true;
        for (std::size_t k = 0; k < definition.animNames.size(); ++k) {
            AnimStaticAssociation& association = group.associations[k];
            const std::string& name = definition.animNames[k];
            if (!name.empty()) {
                association.hierarchy = GetAnimation(name, *block);
                association.animId = static_cast<std::int16_t>(group.idOffset + static_cast<std::int32_t>(k));
                if (!association.hierarchy && problems) {
                    problems->push_back(definition.groupName + ": no clip " + name + " in block " + block->name);
                }
            }
            association.groupId = static_cast<std::int16_t>(i);
        }
        for (std::size_t j = 0; j < definition.animNames.size(); ++j) {
            const AnimDescriptor descriptor = j < definition.descriptors.size() ? definition.descriptors[j]
                                                                                : AnimDescriptor{-1, 0};
            const std::int64_t target = static_cast<std::int64_t>(descriptor.animId) - group.idOffset;
            if (j >= definition.descriptors.size() || target < 0
                || target >= static_cast<std::int64_t>(group.associations.size())) {
                if (problems) {
                    problems->push_back(definition.groupName + ": descriptor " + std::to_string(j)
                        + " outside the group");
                }
                continue;
            }
            group.associations[static_cast<std::size_t>(target)].flags |= descriptor.flags;
        }
    }
}

const AnimAssocGroup& AnimManager::Group(std::int32_t groupId) const {
    static const AnimAssocGroup kEmpty;
    if (groupId < 0 || static_cast<std::size_t>(groupId) >= groups_.size()) {
        return kEmpty;
    }
    return groups_[static_cast<std::size_t>(groupId)];
}

AnimBlock* AnimManager::GetAnimationBlock(std::string_view name) {
    for (AnimBlock& block : blocks_) {
        if (EqualNoCase(block.name, name)) {
            return &block;
        }
    }
    return nullptr;
}

const AnimBlock* AnimManager::GetAnimationBlock(std::string_view name) const {
    return const_cast<AnimManager*>(this)->GetAnimationBlock(name);
}

const AnimBlendHierarchy* AnimManager::GetAnimation(std::string_view name, const AnimBlock& block) const {
    const std::uint32_t key = UppercaseKey(name);
    for (std::size_t i = 0; i < block.keys.size(); ++i) {
        if (block.keys[i] == key) {
            return &block.animations[i];
        }
    }
    return nullptr;
}

const AnimStaticAssociation* AnimManager::GetAnimAssociation(std::int32_t groupId, std::int32_t animId) const {
    return Group(groupId).GetAnimation(animId);
}

const char* AnimManager::GetAnimGroupName(std::int32_t groupId) const {
    if (groupId < 0 || static_cast<std::size_t>(groupId) >= definitions_.size()) {
        return nullptr;
    }
    return definitions_[static_cast<std::size_t>(groupId)].groupName.c_str();
}

std::int32_t AnimManager::FindPedAnimGroup(std::string_view name) const {
    for (std::size_t i = 0; i < definitions_.size(); ++i) {
        if (definitions_[i].groupName == name) { // inlined strcmp (0x5B7520)
            return static_cast<std::int32_t>(i);
        }
    }
    return static_cast<std::int32_t>(definitions_.size());
}

}
