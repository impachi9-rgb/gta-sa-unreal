#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// CPedClothesDesc and CClothes of gta_sa.exe 1.0 US: the player's clothes, the clothes.dat
// rules and the motion group chosen by fat and muscle. Names follow gta-reversed; the code
// follows the executable. Addresses and divergences: docs/notes/clothes.ru.md.
namespace sa {

class AnimManager;

// eClothesModelPart: the ten model slots of CPedClothesDesc.
enum ClothesModelPart : std::int32_t {
    ClothesModelTorso = 0,
    ClothesModelHead = 1,
    ClothesModelHands = 2,
    ClothesModelLegs = 3,
    ClothesModelShoes = 4, // "feet"
    ClothesModelNecklace = 5,
    ClothesModelBracelet = 6, // "watch"
    ClothesModelGlasses = 7,
    ClothesModelHats = 8,
    ClothesModelSpecial = 9, // "extra1"
    ClothesModelUnavailable = 10,
};
inline constexpr std::size_t kClothesModelCount = 10;

// eClothesTexturePart: the eighteen texture slots. 4..12 are the tattoo slots.
enum ClothesTexturePart : std::int32_t {
    ClothesTextureTorso = 0,
    ClothesTextureHead = 1,
    ClothesTextureLegs = 2,
    ClothesTextureShoes = 3,
    ClothesTextureLowerLeftArm = 4,
    ClothesTextureUpperLeftArm = 5,
    ClothesTextureUpperRightArm = 6,
    ClothesTextureLowerRightArm = 7,
    ClothesTextureBackTop = 8,
    ClothesTextureLeftChest = 9,
    ClothesTextureRightChest = 10,
    ClothesTextureStomach = 11,
    ClothesTextureLowerBack = 12,
    ClothesTextureNecklace = 13,
    ClothesTextureBracelet = 14,
    ClothesTextureGlasses = 15,
    ClothesTextureHats = 16,
    ClothesTextureSpecial = 17,
    ClothesTextureUnavailable = 18,
};
inline constexpr std::size_t kClothesTextureCount = 18;

// The animation groups of GetPlayerMotionGroupToLoad (AssocGroupId).
inline constexpr std::int32_t kAnimGroupPlayer = 0x36, kAnimGroupFat = 0x37, kAnimGroupMuscular = 0x38;

SA_CORE_API std::int32_t GetTextureDependency(std::int32_t texturePart); // 0x5A7EA0: model slot or 10
SA_CORE_API std::int32_t GetDependentTexture(std::int32_t modelPart);    // 0x5A7F30: texture slot or 18

// CPedClothesDesc (0x78 bytes): CKeyGen::GetUppercaseKey of each model and texture name,
// 0 for none, and the fat and muscle stats it was built with.
struct SA_CORE_API PedClothesDesc {
    std::array<std::uint32_t, kClothesModelCount> modelKeys{};
    std::array<std::uint32_t, kClothesTextureCount> textureKeys{};
    float fatStat{};
    float muscleStat{};

    void Initialise();                                          // 0x5A78F0 (and the constructor 0x5A8020)
    void SetModel(std::uint32_t modelKey, std::int32_t part);   // 0x5A7910
    void SetModel(const char* modelName, std::int32_t part);    // 0x5A7920; nullptr clears the slot
    // 0x5A8050: the texture slot, and the slot GetTextureDependency names. Texture slot 18 is
    // the word after the array in the original, fatStat, which receives the key's bits.
    void SetTextureAndModel(std::uint32_t textureKey, std::uint32_t modelKey, std::int32_t texturePart);
    void SetTextureAndModel(const char* textureName, const char* modelName, std::int32_t texturePart); // 0x5A8080
    // 0x5A7950: the special model slot holds "balaclava" (the string at 0x86718C; the exe pushes
    // it through a protected stub at 0x403887).
    bool GetIsWearingBalaclava() const;

    bool operator==(const PedClothesDesc&) const = default;
};

// The player's clothes at a new game: main.scm (MAIN, offset 0xE9D3) runs SET_PLAYER_CLOTHES
// (087B) for VEST/VEST (torso), JEANSDENIM/JEANS (legs), SNEAKERBINCBLK/SNEAKER (feet) and
// PLAYER_FACE/HEAD (head) on the descriptor CPlayerPedData::AllocateData initialised, then
// BUILD_PLAYER_MODEL (070D, CClothes::RebuildPlayer).
SA_CORE_API void SetNewGameClothes(PedClothesDesc& desc);

// CClothes::ms_clothesRules (0xBC1300, 600 words) and ms_numRuleTags (0xBC12FC):
// CClothes::LoadClothesFile (0x5A7B30) on the text of data/clothes.dat.
class SA_CORE_API ClothesRules {
public:
    static constexpr std::size_t kMaxWords = 600;
    enum Tag : std::uint32_t { Cuts = 0, Setc = 1, Tex = 2, Hide = 3, EndIgnore = 4, Ignore = 5,
                               EndExclusive = 6, Exclusive = 7 };

    // Replaces the rules. Fails where the original would write past its 600 words or read
    // a missing token (a null pointer in the original); the words read so far stay.
    bool LoadClothesFile(std::string_view text, std::string* error = nullptr);
    const std::vector<std::uint32_t>& Words() const { return words_; }
    void SetWords(std::vector<std::uint32_t> words) { words_ = std::move(words); }

private:
    std::vector<std::uint32_t> words_;
};

// CClothesBuilder::PreprocessClothesDesc (0x5A44C0): applies the rules to a copy of the
// descriptor before the body is built.
SA_CORE_API void PreprocessClothesDesc(PedClothesDesc& desc, const ClothesRules& rules, bool cutscenePlayer);

// The weights of the normal, fat and muscular body (0x5A42B0, inlined in the gta-reversed
// CreateSkinnedClump). fat comes from the descriptor, muscle from CStats (STAT_MUSCLE).
struct ClothesBlendRatios {
    float normal{1.f};
    float fat{};
    float muscle{};
};
SA_CORE_API ClothesBlendRatios CalculateBlendRatios(float descFatStat, float statMuscle);

// CClothes::GetPlayerMotionGroupToLoad (0x5A7FB0) on CStats STAT_FAT (21) and STAT_MUSCLE (23).
SA_CORE_API std::int32_t GetPlayerMotionGroupToLoad(float statFat, float statMuscle);
// CClothes::GetDefaultPlayerMotionGroup (0x5A81B0): the group to load when its block is
// loaded, otherwise kAnimGroupPlayer. The result is PlayerControlInputs::defaultPlayerMotionGroup.
SA_CORE_API std::int32_t GetDefaultPlayerMotionGroup(float statFat, float statMuscle, const AnimManager& anims);

} // namespace sa
