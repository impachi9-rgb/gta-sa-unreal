#pragma once

#include "Clothes.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// CClothesBuilder of gta_sa.exe 1.0 US: CJ's body built from clothing items and body stats.
// The host reads the items from content/clothes (docs/notes/clothes.ru.md) into the explicit
// forms below; the builder returns one skinned mesh bound to the player's skeleton and the
// textures of the player's dictionary.
namespace sa {

// One RpGeometry with its RpSkin, GTA axes, as the engine holds it. A clothing item has three
// (normal, fat, ripped) in vanilla vertex order; the built body is one more.
struct SA_CORE_API ClothesMesh {
    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 3>> normals;
    std::vector<std::array<float, 2>> uvs; // texture coordinate set 0
    // Skin bone indices: an item's HAnim node indices, or for the built body the player's.
    std::vector<std::array<std::uint8_t, 4>> boneIndices;
    std::vector<std::array<float, 4>> weights;
    std::vector<std::array<std::uint16_t, 3>> triangles; // the RpGeometry triangle list

    std::size_t VertexCount() const { return positions.size(); }
};

// A player.img clothing model (clothes/models/<item>.glb): its three body shapes and the
// node IDs (boneId) of its HAnim hierarchy in node order.
struct SA_CORE_API ClothesItemModel {
    enum Shape : std::size_t { Normal = 0, Fat = 1, Ripped = 2 };
    std::array<ClothesMesh, 3> shapes;
    std::vector<std::int32_t> nodeBoneIds;
};

// A 32-bit RwRaster without mipmaps, in the byte order Direct3D 9 stores it (B, G, R, A),
// rows packed (stride = 4 * width), and its RwTexture name and filterAddressing.
struct SA_CORE_API ClothesImage {
    std::string name;
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::uint8_t> bgra;
    // RwTexture::filterAddressing: the loader's player.img value is 0x1101 (nearest, wrap);
    // CClothesBuilder::CopyTexture sets the filter byte to 2 (rwFILTERLINEAR).
    std::uint32_t filterAddressing{0x1101};
};

// An RwTexDictionary. textures holds the iteration order (RwTexDictionaryForAllTextures
// from the list head): GetFirstTexture is textures.front(), AddTexture puts a texture first.
struct SA_CORE_API ClothesTextureDictionary {
    std::vector<ClothesImage> textures;

    // RwTexDictionaryFindNamedTexture (0x7F39F0): the first texture whose name matches,
    // ASCII letters compared without case.
    const ClothesImage* FindNamedTexture(std::string_view name) const;
    ClothesImage* FindNamedTexture(std::string_view name);
    void AddTexture(ClothesImage texture) { textures.insert(textures.begin(), std::move(texture)); } // 0x7F3980
};

// What player.img holds, by CKeyGen::GetUppercaseKey of the model or dictionary name.
struct SA_CORE_API ClothesLibrary {
    std::unordered_map<std::uint32_t, ClothesItemModel> models;
    std::unordered_map<std::uint32_t, ClothesTextureDictionary> dictionaries;

    void AddModel(std::string_view name, ClothesItemModel model);
    void AddDictionary(std::string_view name, ClothesTextureDictionary dictionary);
    const ClothesItemModel* FindModel(std::uint32_t key) const;
    const ClothesTextureDictionary* FindDictionary(std::uint32_t key) const;
};

// The player's skeleton the body is skinned with: the node IDs of the clump's HAnim
// hierarchy in node order (peds/player.glb: the 32 stock bones of format.md 8.1).
SA_CORE_API std::span<const std::int32_t> StockPedBoneIds();

// One RpMaterial of the built body (0x5A6B2C): white, with the dictionary texture named for
// the model slot it was made for (torso, head, torso for hands, legs, feet, necklace, watch,
// glasses, hat, extra1).
struct ClothesMaterial {
    std::int32_t modelPart{};
    std::string texture;
};

// The atomic CreateSkinnedClump puts into the new clump. mesh.boneIndices index the player's
// hierarchy and skin (whose bone count and skin-to-bone matrices the new skin takes);
// triangleMaterials index materials (the geometry's material list, in first-use order) or
// are -1 where the slot's texture is missing (material index 0xFFFF in the original).
struct ClothesBody {
    ClothesMesh mesh;
    std::vector<std::int32_t> triangleMaterials;
    std::vector<ClothesMaterial> materials;
    ClothesBlendRatios ratios;
    bool texturesRebuilt{};
};

struct ClothesBuildInputs {
    const ClothesLibrary* library{};
    const ClothesRules* rules{};
    std::span<const std::int32_t> playerBoneIds = StockPedBoneIds();
    float statMuscle{}; // CStats::GetStatValue(STAT_MUSCLE)
};

// CClothesBuilder::BlendGeometry (0x5A4940): the normal shape with every vertex blended
// between the shapes by the ratios; normals renormalised with RwV3dNormalize; the first
// four bone weights kept, renormalised when a fifth one existed.
SA_CORE_API ClothesMesh BlendGeometry(const ClothesItemModel& model, const ClothesBlendRatios& ratios);
// CClothesBuilder::AddWeightToBoneVertex (0x5A4840) on its eight-entry arrays.
SA_CORE_API void AddWeightToBoneVertex(std::array<float, 9>& weights, std::array<std::uint8_t, 8>& bones,
                                       float weight, std::uint8_t bone);
// RwV3dNormalize (0x7ED9B0) with RenderWare's sqrt and inverse sqrt tables; returns the length.
SA_CORE_API float RwV3dNormalize(std::array<float, 3>& out, const std::array<float, 3>& in);
// RwSqrt (0x7EDB30): the same sqrt table on one float's bits; 0 for a zero pattern.
SA_CORE_API float RwSqrt(float value);
// rwInvSqrt (0x7EDB90): the inverse square root table on one float's bits; 0 for a zero pattern.
SA_CORE_API float RwInvSqrt(float value);

// The texture operations; the images must match in size (the original indexes without checks).
SA_CORE_API ClothesImage CopyTexture(const ClothesImage& source);                              // 0x5A5730
SA_CORE_API void PlaceTextureOnTopOfTexture(ClothesImage& target, const ClothesImage& source); // 0x5A57B0
SA_CORE_API void BlendTextures(ClothesImage& target, const ClothesImage& source, float targetRatio,
                               float sourceRatio);                                             // 0x5A5820
SA_CORE_API void BlendTextures(ClothesImage& target, const ClothesImage& fat, const ClothesImage& muscle,
                               float targetRatio, float fatRatio, float muscleRatio);          // 0x5A59C0
SA_CORE_API void BlendTextures(ClothesImage& target, const ClothesImage& fat, const ClothesImage& muscle,
                               float targetRatio, float fatRatio, float muscleRatio,
                               const ClothesImage& tattoos);                                   // 0x5A5BC0

// CClothesBuilder::ConstructTextures (0x5A6040): the player's dictionary rebuilt from the
// body textures, tattoos and clothes textures of the descriptor.
SA_CORE_API void ConstructTextures(ClothesTextureDictionary& dictionary,
                                   const std::array<std::uint32_t, kClothesTextureCount>& textureKeys,
                                   const ClothesBlendRatios& ratios, const ClothesLibrary& library,
                                   std::vector<std::string>* problems = nullptr);

// The change flags of CreateSkinnedClump (0x8D0AA4..0x8D0AA6).
struct ClothesChanges {
    bool stats{};    // 0x8D0AA4: fat or muscle of the descriptor
    bool models{};   // 0x8D0AA5: stats or a model key
    bool textures{}; // 0x8D0AA6: a texture key
};

// CClothesBuilder::CreateSkinnedClump (0x5A69D0). Fills empty torso/head/hands/legs/feet
// slots of newDesc with the stock models first (as the original does to the player's own
// descriptor), then returns nothing when oldDesc equals it in stats and keys. Otherwise
// builds the body; the dictionary is rebuilt when stats or textures changed (not for a
// cutscene player). Missing models and dictionaries, which the original would stream as
// garbage, are skipped and named in problems.
SA_CORE_API std::optional<ClothesBody> CreateSkinnedClump(ClothesTextureDictionary& dictionary,
                                                          PedClothesDesc& newDesc,
                                                          const PedClothesDesc* oldDesc, bool cutscenePlayer,
                                                          const ClothesBuildInputs& inputs,
                                                          std::vector<std::string>* problems = nullptr,
                                                          ClothesChanges* changes = nullptr);

// CClothes: the rules (CClothes::Init loads clothes.dat) and PlayerClothes (0xBC1C78), the
// descriptor the player was last built from.
class SA_CORE_API ClothesState {
public:
    // CClothes::Init (0x5A80D0): every texture key of PlayerClothes and every model key with a
    // texture dependency set to 0xFFFFFFFF (the hands key stays 0), then LoadClothesFile.
    bool Init(std::string_view clothesDat, std::string* error = nullptr);

    // CClothes::RebuildPlayer (0x5A82C0), the clothes part: the descriptor takes CStats fat
    // and muscle unless ignoreFatAndMuscle, the body is built against PlayerClothes
    // (ConstructPedModel 0x5A81E0), and PlayerClothes becomes the descriptor.
    std::optional<ClothesBody> RebuildPlayer(PedClothesDesc& playerDesc, ClothesTextureDictionary& dictionary,
                                             float statFat, float statMuscle, bool ignoreFatAndMuscle,
                                             const ClothesLibrary& library,
                                             std::span<const std::int32_t> playerBoneIds = StockPedBoneIds(),
                                             std::vector<std::string>* problems = nullptr);
    // CClothes::RebuildPlayerIfNeeded (0x5A8390): RebuildPlayer when CStats fat or muscle
    // differs from the descriptor's.
    std::optional<ClothesBody> RebuildPlayerIfNeeded(PedClothesDesc& playerDesc,
                                                     ClothesTextureDictionary& dictionary, float statFat,
                                                     float statMuscle, const ClothesLibrary& library,
                                                     std::span<const std::int32_t> playerBoneIds = StockPedBoneIds(),
                                                     std::vector<std::string>* problems = nullptr);
    // CClothes::RebuildCutscenePlayer (0x5A8270): the cutscene model's body without old
    // descriptor and without rebuilding textures.
    std::optional<ClothesBody> RebuildCutscenePlayer(PedClothesDesc& playerDesc,
                                                     ClothesTextureDictionary& cutsceneDictionary, float statFat,
                                                     float statMuscle, const ClothesLibrary& library,
                                                     std::span<const std::int32_t> playerBoneIds = StockPedBoneIds(),
                                                     std::vector<std::string>* problems = nullptr);

    const ClothesRules& Rules() const { return rules_; }
    const PedClothesDesc& PlayerClothes() const { return playerClothes_; }

private:
    ClothesRules rules_;
    PedClothesDesc playerClothes_;
};

} // namespace sa
