#include "ClothesBuilder.h"

#include "AnimBlendHierarchy.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr std::size_t kBoneRow = 64; // gBoneIndices (0xBBC8C8): 10 rows of 64 int16

// The 4096-entry tables of the RenderWare vector module: square roots and inverse square roots
// of 1..4 by the top 11 mantissa bits, minus the exponent bias part RwV3dNormalize adds. The
// module's plugin constructor 0x7EDE90 (registered by RwEngineInit 0x7F3170) runs in
// RwEngineStart (0x7F2E70) after rwDEVICESYSTEMSTART has created the Direct3D device without
// D3DCREATE_FPU_PRESERVE (behaviour flags at 0x7F6741), so the x87 is at 24-bit precision:
// FSQRT and FDIVR by the double 1.0 (0x7EE012..0x7EE01A) both round to float.
struct SqrtTables {
    std::array<std::uint32_t, 4096> sqrt{};
    std::array<std::uint32_t, 4096> inverse{};
    SqrtTables() {
        std::uint32_t bits = 0x3F800000u; // 1.0
        for (std::size_t i = 0; i < 0x800; ++i, bits += 0x1000) {
            const float x = std::bit_cast<float>(bits);
            sqrt[0x800 + i] = std::bit_cast<std::uint32_t>(std::sqrt(x)) - 0x1FC00000u;
            inverse[0x800 + i] = std::bit_cast<std::uint32_t>(1.0f / std::sqrt(x)) - 0x20000000u;
        }
        for (std::size_t i = 0; i < 0x800; ++i, bits += 0x1000) { // 2.0 ..
            const float x = std::bit_cast<float>(bits);
            sqrt[i] = std::bit_cast<std::uint32_t>(std::sqrt(x)) - 0x20000000u;
            inverse[i] = std::bit_cast<std::uint32_t>(1.0f / std::sqrt(x)) - 0x1FC00000u;
        }
    }
};

const SqrtTables& Tables() {
    static const SqrtTables tables;
    return tables;
}

bool EqualNoCase(std::string_view a, std::string_view b) { // the loop of 0x7F39F0
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto upper = [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 0x20) : c; };
        if (upper(a[i]) != upper(b[i])) {
            return false;
        }
    }
    return true;
}

void Problem(std::vector<std::string>* problems, std::string text) {
    if (problems) {
        problems->push_back(std::move(text));
    }
}

std::string KeyText(std::uint32_t key) {
    constexpr char kDigits[] = "0123456789abcdef";
    std::string text = "key 0x";
    for (int shift = 28; shift >= 0; shift -= 4) {
        text.push_back(kDigits[(key >> shift) & 0xF]);
    }
    return text;
}

// RpHAnimIDGetIndex (0x7C51A0).
std::int32_t HAnimIDGetIndex(std::span<const std::int32_t> nodeIds, std::int32_t id) {
    for (std::size_t i = 0; i < nodeIds.size(); ++i) {
        if (nodeIds[i] == id) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

bool ShapesMatch(const ClothesItemModel& model) {
    const std::size_t count = model.shapes[0].VertexCount();
    for (const ClothesMesh& shape : model.shapes) {
        if (shape.positions.size() != count || shape.normals.size() != count || shape.uvs.size() != count ||
            shape.boneIndices.size() != count || shape.weights.size() != count) {
            return false;
        }
    }
    return true;
}

// The geometry of one model slot and its row of gBoneIndices (StoreBoneArray 0x5A48B0).
struct SlotGeometry {
    bool present{};
    ClothesMesh mesh;
    std::array<std::int16_t, kBoneRow> boneRow{};
};

} // namespace

const ClothesImage* ClothesTextureDictionary::FindNamedTexture(std::string_view name) const {
    for (const ClothesImage& texture : textures) {
        if (EqualNoCase(texture.name, name)) {
            return &texture;
        }
    }
    return nullptr;
}

ClothesImage* ClothesTextureDictionary::FindNamedTexture(std::string_view name) {
    return const_cast<ClothesImage*>(static_cast<const ClothesTextureDictionary*>(this)->FindNamedTexture(name));
}

void ClothesLibrary::AddModel(std::string_view name, ClothesItemModel model) {
    models[UppercaseKey(name)] = std::move(model);
}

void ClothesLibrary::AddDictionary(std::string_view name, ClothesTextureDictionary dictionary) {
    dictionaries[UppercaseKey(name)] = std::move(dictionary);
}

const ClothesItemModel* ClothesLibrary::FindModel(std::uint32_t key) const {
    const auto found = models.find(key);
    return found != models.end() ? &found->second : nullptr;
}

const ClothesTextureDictionary* ClothesLibrary::FindDictionary(std::uint32_t key) const {
    const auto found = dictionaries.find(key);
    return found != dictionaries.end() ? &found->second : nullptr;
}

std::span<const std::int32_t> StockPedBoneIds() {
    static constexpr std::int32_t kIds[] = {0,  1,  2,  3,  4,  5,  8,  6,   7,   31,  32, 33, 34, 35, 36, 21,
                                            22, 23, 24, 25, 26, 302, 301, 201, 41, 42, 43, 44, 51, 52, 53, 54};
    return kIds;
}

float RwV3dNormalize(std::array<float, 3>& out, const std::array<float, 3>& in) {
    const SqrtTables& tables = Tables();
    const float xx = in[0] * in[0];
    const float yy = in[1] * in[1];
    const float sum = xx + yy;
    const float zz = in[2] * in[2];
    const float lengthSquared = sum + zz;
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(lengthSquared);
    std::uint32_t lengthBits = bits;
    std::uint32_t recipBits = bits;
    if (bits != 0) {
        const std::uint32_t rounded = bits + 0x800u;
        const std::uint32_t index = (rounded >> 12) & 0xFFFu;
        lengthBits = tables.sqrt[index] + ((rounded >> 1) & 0x3FC00000u);
        recipBits = tables.inverse[index] + ((~rounded >> 1) & 0x3FC00000u);
    }
    const float recip = std::bit_cast<float>(recipBits);
    const std::array<float, 3> source = in;
    out[0] = recip * source[0];
    out[1] = source[1] * recip;
    out[2] = source[2] * recip;
    return std::bit_cast<float>(lengthBits);
}

float RwSqrt(float value) {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    if (bits == 0) {
        return value;
    }
    const std::uint32_t rounded = bits + 0x800u;
    return std::bit_cast<float>(Tables().sqrt[(rounded >> 12) & 0xFFFu] + ((rounded >> 1) & 0x3FC00000u));
}

float RwInvSqrt(float value) {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    if (bits == 0) {
        return value;
    }
    const std::uint32_t rounded = bits + 0x800u;
    return std::bit_cast<float>(Tables().inverse[(rounded >> 12) & 0xFFFu] + ((~rounded >> 1) & 0x3FC00000u));
}

void AddWeightToBoneVertex(std::array<float, 9>& weights, std::array<std::uint8_t, 8>& bones, float weight,
                           std::uint8_t bone) {
    if (weight == 0.f) {
        return;
    }
    std::size_t i = 0;
    for (; i < 8; ++i) {
        if (weights[i] == 0.f) {
            bones[i] = bone;
            weights[i + 1] = 0.f;
            break;
        }
        if (bones[i] == bone) {
            break;
        }
    }
    weights[i] = weight + weights[i]; // with eight bones held, the word after the array
}

ClothesMesh BlendGeometry(const ClothesItemModel& model, const ClothesBlendRatios& ratios) {
    const ClothesMesh& normal = model.shapes[ClothesItemModel::Normal];
    const ClothesMesh& fat = model.shapes[ClothesItemModel::Fat];
    const ClothesMesh& ripped = model.shapes[ClothesItemModel::Ripped];
    const float r0 = ratios.normal, r1 = ratios.fat, r2 = ratios.muscle;
    ClothesMesh out = normal;
    for (std::size_t i = 0; i < out.VertexCount(); ++i) {
        const auto& v0 = normal.positions[i];
        const auto& v1 = fat.positions[i];
        const auto& v2 = ripped.positions[i];
        auto& v = out.positions[i];
        float a = r1 * v1[0], b = r0 * v0[0], s = a + b, c = r2 * v2[0];
        v[0] = s + c;
        a = r1 * v1[1], b = r2 * v2[1], s = a + b, c = r0 * v0[1];
        v[1] = s + c;
        a = r1 * v1[2], b = r2 * v2[2], s = a + b, c = r0 * v0[2];
        v[2] = s + c;

        const auto& n0 = normal.normals[i];
        const auto& n1 = fat.normals[i];
        const auto& n2 = ripped.normals[i];
        auto& n = out.normals[i];
        a = r2 * n2[0], b = r1 * n1[0], s = a + b, c = r0 * n0[0];
        n[0] = s + c;
        a = r1 * n1[1], b = r2 * n2[1], s = a + b, c = r0 * n0[1];
        n[1] = s + c;
        a = r1 * n1[2], b = r2 * n2[2], s = a + b, c = r0 * n0[2];
        n[2] = s + c;
        RwV3dNormalize(n, n);

        const auto& t0 = normal.uvs[i];
        const auto& t1 = fat.uvs[i];
        const auto& t2 = ripped.uvs[i];
        auto& t = out.uvs[i];
        a = r2 * t2[0], b = r1 * t1[0], s = a + b, c = r0 * t0[0];
        t[0] = s + c;
        a = r1 * t1[1], b = r2 * t2[1], s = a + b, c = r0 * t0[1];
        t[1] = s + c;

        std::array<float, 9> weights{};
        std::array<std::uint8_t, 8> bones{};
        const ClothesMesh* shapes[3] = {&normal, &fat, &ripped};
        const float shapeRatios[3] = {r0, r1, r2};
        for (std::size_t shape = 0; shape < 3; ++shape) {
            for (std::size_t k = 0; k < 4; ++k) {
                AddWeightToBoneVertex(weights, bones, shapeRatios[shape] * shapes[shape]->weights[i][k],
                                      shapes[shape]->boneIndices[i][k]);
            }
        }
        out.boneIndices[i] = {bones[0], bones[1], bones[2], bones[3]};
        auto& w = out.weights[i];
        w = {weights[0], weights[1], weights[2], weights[3]};
        if (weights[4] != 0.f) {
            const float total = ((weights[3] + weights[2]) + weights[1]) + weights[0];
            const float scale = 1.f / total;
            for (float& value : w) {
                value = scale * value;
            }
        }
    }
    return out;
}

std::optional<ClothesBody> CreateSkinnedClump(ClothesTextureDictionary& dictionary, PedClothesDesc& newDesc,
                                              const PedClothesDesc* oldDesc, bool cutscenePlayer,
                                              const ClothesBuildInputs& inputs, std::vector<std::string>* problems,
                                              ClothesChanges* changesOut) {
    static constexpr const char* kStockModels[] = {"torso", "head", "hands", "legs", "feet"}; // 0x8D0A38
    for (std::int32_t part = 0; part < 5; ++part) {
        if (newDesc.modelKeys[static_cast<std::size_t>(part)] == 0) {
            newDesc.SetModel(kStockModels[part], part);
        }
    }
    ClothesChanges changes{true, true, true};
    if (oldDesc) {
        changes = {};
        changes.stats = !(oldDesc->fatStat == newDesc.fatStat) || !(oldDesc->muscleStat == newDesc.muscleStat);
        changes.models = changes.stats || oldDesc->modelKeys != newDesc.modelKeys;
        changes.textures = oldDesc->textureKeys != newDesc.textureKeys;
    }
    if (changesOut) {
        *changesOut = changes;
    }
    if (!changes.stats && !changes.models && !changes.textures) {
        return std::nullopt;
    }
    PedClothesDesc desc = newDesc;
    static const ClothesRules kNoRules;
    PreprocessClothesDesc(desc, inputs.rules ? *inputs.rules : kNoRules, cutscenePlayer);

    static const ClothesLibrary kEmptyLibrary;
    const ClothesLibrary& library = inputs.library ? *inputs.library : kEmptyLibrary;
    ClothesBody body;
    body.ratios = CalculateBlendRatios(desc.fatStat, inputs.statMuscle);
    if ((changes.textures || changes.stats) && !cutscenePlayer) {
        dictionary.textures.clear();
        ConstructTextures(dictionary, desc.textureKeys, body.ratios, library, problems);
        body.texturesRebuilt = true;
    }

    // 0x5A6B2C: one white material per model slot that finds its texture.
    static constexpr const char* kTextureNames[kClothesModelCount] = {
        "torso", "head", "torso", "legs", "feet", "necklace", "watch", "glasses", "hat", "extra1"}; // 0x8D0A7C
    std::array<const ClothesImage*, kClothesModelCount> slotTextures{};
    for (std::size_t i = 0; i < kClothesModelCount; ++i) {
        slotTextures[i] = dictionary.FindNamedTexture(kTextureNames[i]);
    }

    // CClothesBuilder::ConstructGeometryArray (0x5A55A0).
    std::array<SlotGeometry, kClothesModelCount> slots{};
    for (std::size_t i = 0; i < kClothesModelCount; ++i) {
        const std::uint32_t key = desc.modelKeys[i];
        if (key == 0) {
            continue;
        }
        const ClothesItemModel* model = library.FindModel(key);
        if (!model) {
            Problem(problems, "no clothing model for " + KeyText(key));
            continue;
        }
        if (!ShapesMatch(*model) || model->nodeBoneIds.size() > kBoneRow) {
            Problem(problems, "the clothing model " + KeyText(key) + " has mismatched shapes or over 64 nodes");
            continue;
        }
        SlotGeometry& slot = slots[i];
        slot.present = true;
        slot.mesh = BlendGeometry(*model, body.ratios);
        slot.boneRow.fill(-1);
        for (std::size_t n = 0; n < model->nodeBoneIds.size(); ++n) {
            slot.boneRow[n] = static_cast<std::int16_t>(model->nodeBoneIds[n]);
        }
    }

    // CClothesBuilder::ConstructGeometryAndSkinArrays (0x5A6530).
    ClothesMesh& mesh = body.mesh;
    std::size_t vertexCount = 0;
    for (const SlotGeometry& slot : slots) {
        vertexCount += slot.present ? slot.mesh.VertexCount() : 0;
    }
    if (vertexCount > 0xFFFF) {
        Problem(problems, "the body has more than 65535 vertices");
    }
    std::array<std::int32_t, kClothesModelCount> materialOfSlot;
    materialOfSlot.fill(-1);
    std::uint16_t base = 0;
    for (std::size_t i = 0; i < kClothesModelCount; ++i) {
        const SlotGeometry& slot = slots[i];
        if (!slot.present) {
            continue;
        }
        mesh.positions.insert(mesh.positions.end(), slot.mesh.positions.begin(), slot.mesh.positions.end());
        mesh.normals.insert(mesh.normals.end(), slot.mesh.normals.begin(), slot.mesh.normals.end());
        mesh.uvs.insert(mesh.uvs.end(), slot.mesh.uvs.begin(), slot.mesh.uvs.end());
        for (const auto& triangle : slot.mesh.triangles) {
            mesh.triangles.push_back({static_cast<std::uint16_t>(triangle[0] + base),
                                      static_cast<std::uint16_t>(triangle[1] + base),
                                      static_cast<std::uint16_t>(triangle[2] + base)});
            // RpGeometryTriangleSetMaterial (0x74C6C0): the slot's material, appended to the
            // geometry's material list on first use; none for a slot without texture.
            std::int32_t material = -1;
            if (slotTextures[i]) {
                if (materialOfSlot[i] < 0) {
                    materialOfSlot[i] = static_cast<std::int32_t>(body.materials.size());
                    body.materials.push_back({static_cast<std::int32_t>(i), slotTextures[i]->name});
                }
                material = materialOfSlot[i];
            }
            body.triangleMaterials.push_back(material);
        }
        base = static_cast<std::uint16_t>(base + slot.mesh.VertexCount());
    }
    // The bone index table is one stack array for all slots (0x5A67BA); the original's
    // starts with whatever the stack held.
    std::array<std::uint8_t, kBoneRow> table{};
    for (std::size_t i = 0; i < kClothesModelCount; ++i) {
        const SlotGeometry& slot = slots[i];
        if (!slot.present) {
            continue;
        }
        for (std::size_t t = 0; t < kBoneRow; ++t) { // BuildBoneIndexConversionTable (0x5A56E0)
            const std::int32_t id = slot.boneRow[t];
            if (id == -1) {
                break;
            }
            const auto index = static_cast<std::uint8_t>(HAnimIDGetIndex(inputs.playerBoneIds, id));
            table[t] = index == 0xFF ? 0 : index;
        }
        for (std::size_t v = 0; v < slot.mesh.VertexCount(); ++v) {
            std::array<std::uint8_t, 4> indices{};
            for (std::size_t k = 0; k < 4; ++k) {
                const std::uint8_t source = slot.mesh.boneIndices[v][k];
                if (source >= kBoneRow) {
                    Problem(problems, "a vertex names a bone outside the 64-entry table");
                }
                indices[k] = source < kBoneRow ? table[source] : 0;
            }
            mesh.boneIndices.push_back(indices);
            mesh.weights.push_back(slot.mesh.weights[v]);
        }
    }
    return body;
}

bool ClothesState::Init(std::string_view clothesDat, std::string* error) {
    for (std::int32_t part = 0; part < static_cast<std::int32_t>(kClothesTextureCount); ++part) {
        playerClothes_.textureKeys[static_cast<std::size_t>(part)] = 0xFFFFFFFFu;
        const std::int32_t model = GetTextureDependency(part);
        if (model != ClothesModelUnavailable) {
            playerClothes_.modelKeys[static_cast<std::size_t>(model)] = 0xFFFFFFFFu;
        }
    }
    return rules_.LoadClothesFile(clothesDat, error);
}

std::optional<ClothesBody> ClothesState::RebuildPlayer(PedClothesDesc& playerDesc, ClothesTextureDictionary& dictionary,
                                                       float statFat, float statMuscle, bool ignoreFatAndMuscle,
                                                       const ClothesLibrary& library,
                                                       std::span<const std::int32_t> playerBoneIds,
                                                       std::vector<std::string>* problems) {
    if (!ignoreFatAndMuscle) {
        playerDesc.fatStat = statFat;
        playerDesc.muscleStat = statMuscle;
    }
    ClothesBuildInputs inputs;
    inputs.library = &library;
    inputs.rules = &rules_;
    inputs.playerBoneIds = playerBoneIds;
    inputs.statMuscle = statMuscle;
    std::optional<ClothesBody> body =
        CreateSkinnedClump(dictionary, playerDesc, &playerClothes_, false, inputs, problems);
    playerClothes_ = playerDesc;
    return body;
}

std::optional<ClothesBody> ClothesState::RebuildPlayerIfNeeded(PedClothesDesc& playerDesc,
                                                               ClothesTextureDictionary& dictionary, float statFat,
                                                               float statMuscle, const ClothesLibrary& library,
                                                               std::span<const std::int32_t> playerBoneIds,
                                                               std::vector<std::string>* problems) {
    if (statFat == playerDesc.fatStat && statMuscle == playerDesc.muscleStat) {
        return std::nullopt;
    }
    return RebuildPlayer(playerDesc, dictionary, statFat, statMuscle, false, library, playerBoneIds, problems);
}

std::optional<ClothesBody> ClothesState::RebuildCutscenePlayer(PedClothesDesc& playerDesc,
                                                               ClothesTextureDictionary& cutsceneDictionary,
                                                               float statFat, float statMuscle,
                                                               const ClothesLibrary& library,
                                                               std::span<const std::int32_t> playerBoneIds,
                                                               std::vector<std::string>* problems) {
    playerDesc.fatStat = statFat;
    playerDesc.muscleStat = statMuscle;
    ClothesBuildInputs inputs;
    inputs.library = &library;
    inputs.rules = &rules_;
    inputs.playerBoneIds = playerBoneIds;
    inputs.statMuscle = statMuscle;
    return CreateSkinnedClump(cutsceneDictionary, playerDesc, nullptr, true, inputs, problems);
}

} // namespace sa
