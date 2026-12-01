#pragma once

#include "AnimBlendClump.h"

#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// CAnimManager and CAnimBlendAssocGroup as gta_sa.exe 1.0 US runs them: the association
// definitions (the stock table at 0x8AA5A8 and data/animgrp.dat), the groups built from
// loaded animation blocks, and the operations that put a group's clip on a clump. Addresses,
// divergences and the host interface are in docs/notes/anim-manager.ru.md.
namespace sa {

// eAnimationFlags the definition tables set besides AnimFlags (gta-reversed names).
enum AnimDefinitionFlags : std::uint16_t {
    kAnimWalk = 0x100,
    kAnimFront = 0x800,
    kAnimSecondaryTask = 0x1000,
    kAnimBlockReferenced = 0x4000, // set by the copy constructor (0x4CF080)
    kAnimFacial = 0x8000,
};

// AnimDescriptor (8 bytes): the flags a definition gives one animation id. The groups read
// the low 16 bits of the flags (0x4D3DC9).
struct AnimDescriptor {
    std::int32_t animId;
    std::uint16_t flags;
};

// One of the 118 entries the executable's definition table starts with.
struct StockAnimAssocDefinition {
    const char* groupName;
    const char* blockName;
    std::int32_t modelIndex; // 7 (MODEL_MALE01) or -1
    std::span<const char* const> animNames;
    // CreateAnimAssocGroups reads animNames.size() entries; bmx, mtb and choppa read three
    // past the 12 bike descriptors gta-reversed lists, so the arrays hold what the exe reads.
    std::span<const AnimDescriptor> descriptors;
};
SA_CORE_API std::span<const StockAnimAssocDefinition> StockAnimAssocDefinitions();
// aStdAnimDescs (0x8A7788): the descriptors of every group animgrp.dat adds.
SA_CORE_API std::span<const AnimDescriptor> StdAnimDescriptors();

// AnimAssocDefinition (0x30 bytes).
struct AnimAssocDefinition {
    std::string groupName; // GroupName[16]
    std::string blockName; // BlockName[16]
    std::int32_t modelIndex{};
    std::vector<std::string> animNames; // NumAnims entries; an empty one names no clip
    std::span<const AnimDescriptor> descriptors;
};

// CAnimBlock (0x20 bytes) with its animations: one anims/<name>.glb (an IFP of the original).
struct AnimBlock {
    std::string name;
    bool loaded{};
    std::vector<AnimBlendHierarchy> animations;
    std::vector<std::uint32_t> keys; // CAnimBlendHierarchy::m_hashKey: UppercaseKey of each name
};

// CAnimBlendStaticAssociation (0x14 bytes) without its node array: the port binds a copy's
// nodes to the clump it is added to (see the notes).
struct AnimStaticAssociation {
    const AnimBlendHierarchy* hierarchy{};
    std::int16_t animId{-1};
    std::int16_t groupId{-1};
    std::uint16_t flags{};
};

// CAnimBlendAssocGroup (0x14 bytes).
struct SA_CORE_API AnimAssocGroup {
    const AnimBlock* block{};
    std::vector<AnimStaticAssociation> associations;
    bool created{}; // m_Anims != nullptr
    std::int32_t idOffset{};
    std::int32_t groupId{-1};

    // 0x4CE090: associations[animId - idOffset]; nullptr outside the group (the exe does not check).
    const AnimStaticAssociation* GetAnimation(std::int32_t animId) const;
    const AnimStaticAssociation* GetAnimation(std::string_view name) const; // 0x4CE040
    std::int32_t GetAnimationId(std::string_view name) const;               // 0x4CE1B0
};

class SA_CORE_API AnimManager {
public:
    static constexpr std::size_t kMaxDefinitions = 0x91; // AddAnimAssocDefinition's bound (0x4D3C5D)
    static constexpr std::int32_t kMaleModel = 7;        // MODEL_MALE01, animgrp.dat groups (0x5BC990)

    // CAnimManager::Initialise (0x5BF6B0) without the file: the stock definitions and the
    // "ped" block registered first.
    AnimManager();

    // CAnimManager::ReadAnimAssociationDefinitions (0x5BC910) on the text of data/animgrp.dat.
    // Fails, leaving the definitions read so far, where the exe would overflow a buffer.
    bool ReadAnimAssociationDefinitions(std::string_view text, std::string* error = nullptr);
    int RegisterAnimBlock(std::string_view name); // 0x4D3E50
    // CAnimManager::LoadAnimFile (0x4D47F0): the block's clips, already built with
    // BuildAnimBlendHierarchy. Returns the block index, -1 when the block is loaded already.
    int LoadAnimBlock(std::string_view name, std::vector<AnimBlendHierarchy> animations);
    // CAnimManager::CreateAnimAssocGroups (0x4D3CC0): a group for each definition whose block
    // is loaded. problems receives clips missing from their block (the exe would crash) and
    // descriptors outside their group (the exe would write past the group).
    void CreateAnimAssocGroups(std::vector<std::string>* problems = nullptr);

    const std::vector<AnimAssocDefinition>& Definitions() const { return definitions_; }
    const std::deque<AnimBlock>& Blocks() const { return blocks_; }
    // The group of a definition index; an empty group before CreateAnimAssocGroups.
    const AnimAssocGroup& Group(std::int32_t groupId) const;

    AnimBlock* GetAnimationBlock(std::string_view name);                    // 0x4D3940
    const AnimBlock* GetAnimationBlock(std::string_view name) const;
    const AnimBlendHierarchy* GetAnimation(std::string_view name, const AnimBlock& block) const; // 0x4D42F0
    const AnimStaticAssociation* GetAnimAssociation(std::int32_t groupId, std::int32_t animId) const; // 0x4D3A60
    const char* GetAnimGroupName(std::int32_t groupId) const;               // 0x4D3A20
    // CFileLoader::LoadPedObject (0x5B7507): the first definition with this exact group name,
    // the definition count when there is none.
    std::int32_t FindPedAnimGroup(std::string_view name) const;

    // CAnimBlendAssocGroup::CopyAnimation (0x4CE130) put first on the clump, unstarted;
    // nullptr for an id outside the group or without a clip (the exe would crash).
    AnimBlendAssociation* CreateAnimAssociation(AnimBlendClump& clump, std::int32_t groupId,
        std::int32_t animId) const;
    AnimBlendAssociation* AddAnimation(AnimBlendClump& clump, std::int32_t groupId, std::int32_t animId) const; // 0x4D3AA0
    AnimBlendAssociation* AddAnimationAndSync(AnimBlendClump& clump, const AnimBlendAssociation* syncWith,
        std::int32_t groupId, std::int32_t animId) const;                  // 0x4D3B30
    AnimBlendAssociation* BlendAnimation(AnimBlendClump& clump, std::int32_t groupId, std::int32_t animId,
        float blendDelta) const;                                            // 0x4D4610
    // CAnimManager::BlendAnimation(clump, hierarchy, flags, delta) (0x4D4410): a clip of any
    // loaded block by its hierarchy, with the caller's flags.
    AnimBlendAssociation* BlendAnimation(AnimBlendClump& clump, const AnimBlendHierarchy& hierarchy,
        std::uint16_t flags, float blendDelta) const;

private:
    std::vector<AnimAssocDefinition> definitions_;
    std::deque<AnimBlock> blocks_;
    std::vector<AnimAssocGroup> groups_;
};

// RpAnimBlendClumpGetAssociation(clump, animId) (0x4D68B0): the first association with the id.
SA_CORE_API AnimBlendAssociation* RpAnimBlendClumpGetAssociation(AnimBlendClump& clump, std::int32_t animId);
// delete association (0x4CEFA0 -> 0x4CECF0): unlinks it. The destructor runs no callback; only
// UpdateBlend calls a delete callback, when BLEND_AUTO_REMOVE removes the association.
SA_CORE_API void DeleteAnimAssociation(AnimBlendClump& clump, AnimBlendAssociation& association);

// m_vecAnimMovingShift as CPed::CalculateNewVelocity builds it before dividing by the time step
// (0x5E4F3D..0x5E4F91 and 0x5E51A5..0x5E526E): the clump's movement (CPed+0x4D8, x right,
// y forward) turned into world x, y with the ped matrix's right and forward rows, each scaled
// by the cosine of its slope against the ground normal (CPed+0x578).
struct PedAnimShift {
    float x{}, y{};
};
SA_CORE_API PedAnimShift PedAnimShiftToWorld(float localX, float localY, const Vector3& right, const Vector3& forward,
    const Vector3& groundNormal);

}
