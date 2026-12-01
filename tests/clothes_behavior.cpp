#include "AnimBlendHierarchy.h"
#include "AnimManager.h"
#include "Clothes.h"
#include "ClothesBuilder.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of CPedClothesDesc, CClothes and
// CClothesBuilder (addresses in docs/notes/clothes.ru.md), on hand-made items and rules.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::uint32_t Key(const char* name) { return sa::UppercaseKey(name); }

void DescriptorAndTables() {
    sa::PedClothesDesc desc;
    desc.SetTextureAndModel("vestblack", "vest", sa::ClothesTextureTorso);
    Check(desc.textureKeys[0] == Key("VESTBLACK") && desc.modelKeys[0] == Key("vest"), "SetTextureAndModel by name");
    desc.SetTextureAndModel("4weed", "anything", sa::ClothesTextureUpperLeftArm);
    Check(desc.textureKeys[5] == Key("4weed") && desc.modelKeys[2] == 0, "a tattoo slot has no model");
    desc.SetTextureAndModel(0x12345678u, 7u, sa::ClothesTextureUnavailable);
    Check(std::bit_cast<std::uint32_t>(desc.fatStat) == 0x12345678u, "texture slot 18 is the fat stat word");
    desc.SetModel(static_cast<const char*>(nullptr), sa::ClothesModelHats);
    Check(desc.modelKeys[8] == 0, "SetModel(nullptr) clears");
    Check(sa::GetTextureDependency(2) == 3 && sa::GetTextureDependency(8) == 10 && sa::GetTextureDependency(17) == 9,
          "GetTextureDependency");
    Check(sa::GetDependentTexture(2) == 18 && sa::GetDependentTexture(3) == 2 && sa::GetDependentTexture(9) == 17,
          "GetDependentTexture");
    sa::PedClothesDesc start;
    sa::SetNewGameClothes(start);
    Check(start.modelKeys[0] == Key("vest") && start.textureKeys[2] == Key("jeansdenim") &&
              start.modelKeys[4] == Key("sneaker") && start.textureKeys[1] == Key("player_face") &&
              start.modelKeys[1] == Key("head"),
          "new game clothes of main.scm");
}

void Rules() {
    sa::ClothesRules rules;
    const char* text =
        "# comment\nsetc gimpleg head gimpmask gimpmask\nrule\n"
        "SETC\tgimpleg\t\thead\t\tgimpmask\tgimpmask\n"
        "SETC gimpleg hands gimphands -\n"
        "HIDE gimpleg legs\n"
        "IGNORE cornrows\n"
        "SETC cap head head -\n"
        "ENDIGNORE cornrows\n"
        "CUTS vest torso\n"
        "TEX hoodya hoodyablack\n"
        "end\nSETC never parsed x y\n";
    Check(rules.LoadClothesFile(text), "clothes.dat parses");
    const std::vector<std::uint32_t> expected = {
        1, Key("gimpleg"), 1, Key("gimpmask"), Key("gimpmask"),
        1, Key("gimpleg"), 2, Key("gimphands"), 0,
        3, Key("gimpleg"), 3,
        5, Key("cornrows"),
        1, Key("cap"), 1, Key("head"), 0,
        4, Key("cornrows"),
        0, Key("vest"), Key("torso"),
        2, Key("hoodya"), Key("hoodyablack")};
    Check(rules.Words() == expected, "rule words");

    sa::PedClothesDesc gimp;
    gimp.SetModel("gimpleg", sa::ClothesModelSpecial);
    gimp.SetModel("legs", sa::ClothesModelLegs);
    gimp.textureKeys[1] = Key("hairgreen");
    sa::PreprocessClothesDesc(gimp, rules, false);
    Check(gimp.modelKeys[1] == Key("gimpmask") && gimp.textureKeys[1] == Key("gimpmask"), "SETC model and texture");
    Check(gimp.modelKeys[2] == Key("gimphands"), "SETC hands sets only the model");
    Check(gimp.modelKeys[3] == 0, "HIDE");

    sa::PedClothesDesc capped;
    capped.SetModel("cap", sa::ClothesModelHats);
    capped.SetModel("afro", sa::ClothesModelHead);
    capped.textureKeys[1] = Key("afroblond");
    sa::PedClothesDesc cornrows = capped;
    cornrows.SetModel("cornrows", sa::ClothesModelHead);
    sa::PreprocessClothesDesc(capped, rules, false);
    Check(capped.modelKeys[1] == Key("head") && capped.textureKeys[1] == Key("afroblond"),
          "SETC keeps the texture for -");
    sa::PreprocessClothesDesc(cornrows, rules, false);
    Check(cornrows.modelKeys[1] == Key("cornrows"), "IGNORE blocks rules whose tested slot holds the item");

    sa::PedClothesDesc vest;
    vest.SetModel("vest", sa::ClothesModelTorso);
    sa::PedClothesDesc cutscene = vest;
    sa::PreprocessClothesDesc(vest, rules, false);
    sa::PreprocessClothesDesc(cutscene, rules, true);
    Check(vest.modelKeys[0] == Key("vest") && cutscene.modelKeys[0] == Key("torso"), "CUTS only for cutscenes");

    sa::PedClothesDesc hood;
    hood.SetModel("hoodya", sa::ClothesModelTorso);
    sa::PreprocessClothesDesc(hood, rules, false);
    Check(hood.textureKeys[0] == Key("hoodyablack") && hood.modelKeys[0] == Key("hoodya"), "TEX");

    Check(!sa::ClothesRules().LoadClothesFile("rule\nwhatever a b\n"), "an unknown first tag fails");
    std::string many = "rule\n";
    for (int i = 0; i < 121; ++i) {
        many += "SETC a b c d\n";
    }
    Check(!sa::ClothesRules().LoadClothesFile(many), "over 600 words fail");
}

void Ratios() {
    auto r = sa::CalculateBlendRatios(200.f, 0.f);
    Check(r.normal == 1.f && r.fat == 0.f && r.muscle == 0.f, "slim and weak is the normal body");
    r = sa::CalculateBlendRatios(600.f, 500.f);
    Check(r.fat == 400.f * std::bit_cast<float>(0x3AA3D70Au) && r.muscle == 500.f * std::bit_cast<float>(0x3A83126Fu) &&
              r.normal == 1.f - (r.fat + r.muscle),
          "ratios below one");
    r = sa::CalculateBlendRatios(1000.f, 1000.f);
    Check(r.normal == 0.f && r.fat == 0.5f && r.muscle == 0.5f, "ratios over one are scaled");
    r = sa::CalculateBlendRatios(5000.f, -10.f);
    Check(r.fat == 1.f && r.muscle == 0.f && r.normal == 0.f, "clamps");
    Check(sa::GetPlayerMotionGroupToLoad(600.f, 100.f) == sa::kAnimGroupFat, "fat group");
    Check(sa::GetPlayerMotionGroupToLoad(600.f, 700.f) == sa::kAnimGroupMuscular, "muscle wins over less fat");
    Check(sa::GetPlayerMotionGroupToLoad(500.f, 500.f) == sa::kAnimGroupPlayer, "500 is not over 500");
    sa::AnimManager anims;
    Check(sa::GetDefaultPlayerMotionGroup(900.f, 0.f, anims) == sa::kAnimGroupPlayer, "no fat block loaded");
}

sa::ClothesMesh Quad(float x, std::uint8_t bone) {
    sa::ClothesMesh mesh;
    for (int i = 0; i < 4; ++i) {
        mesh.positions.push_back({x + static_cast<float>(i), 0.f, 1.f});
        mesh.normals.push_back({0.f, 0.f, 2.f});
        mesh.uvs.push_back({0.25f * static_cast<float>(i), 0.5f});
        mesh.boneIndices.push_back({bone, 1, 0, 0});
        mesh.weights.push_back({0.75f, 0.25f, 0.f, 0.f});
    }
    mesh.triangles = {{0, 1, 2}, {0, 2, 3}};
    return mesh;
}

sa::ClothesItemModel Item(std::uint8_t fatBone) {
    sa::ClothesItemModel model;
    model.shapes[0] = Quad(0.f, 0);
    model.shapes[1] = Quad(2.f, fatBone);
    model.shapes[2] = Quad(4.f, 2);
    model.nodeBoneIds = {2, 3, 307};
    return model;
}

void Geometry() {
    std::array<float, 3> n{};
    const float length = sa::RwV3dNormalize(n, {3.f, 4.f, 0.f});
    Check(std::fabs(length - 5.f) < 0.01f && std::fabs(n[0] - 0.6f) < 0.001f && std::fabs(n[1] - 0.8f) < 0.001f,
          "RwV3dNormalize approximates");
    sa::RwV3dNormalize(n, {0.f, 0.f, 0.f});
    Check(n[0] == 0.f && n[1] == 0.f && n[2] == 0.f, "a zero vector stays zero");

    std::array<float, 9> weights{};
    std::array<std::uint8_t, 8> bones{};
    sa::AddWeightToBoneVertex(weights, bones, 0.5f, 3);
    sa::AddWeightToBoneVertex(weights, bones, 0.f, 4);
    sa::AddWeightToBoneVertex(weights, bones, 0.25f, 3);
    sa::AddWeightToBoneVertex(weights, bones, 0.25f, 9);
    Check(weights[0] == 0.75f && bones[0] == 3 && weights[1] == 0.25f && bones[1] == 9 && weights[2] == 0.f,
          "AddWeightToBoneVertex merges bones");

    const sa::ClothesItemModel item = Item(5);
    sa::ClothesMesh normal = sa::BlendGeometry(item, {1.f, 0.f, 0.f});
    Check(normal.positions == item.shapes[0].positions && normal.normals[0][2] == 1.f, "normal body, unit normals");
    sa::ClothesMesh blended = sa::BlendGeometry(item, {0.25f, 0.25f, 0.5f});
    Check(blended.positions[0][0] == 0.25f * 2.f + 0.5f * 4.f, "positions blend");
    // Weights: bone 0 (0.1875), 1 (0.0625+0.0625+0.125), 5 (0.1875), 2 (0.375): four bones.
    Check(blended.boneIndices[0] == std::array<std::uint8_t, 4>{0, 1, 5, 2}, "four bones kept in order");
    Check(blended.weights[0][3] == 0.375f, "no fifth bone, no renormalisation");
}

sa::ClothesImage Image(std::uint8_t value, std::uint8_t alpha) {
    sa::ClothesImage image;
    image.width = 2;
    image.height = 1;
    image.bgra = {value, value, value, alpha, value, value, value, static_cast<std::uint8_t>(alpha + 1)};
    return image;
}

void Textures() {
    sa::ClothesImage target = Image(100, 10);
    sa::ClothesImage over = Image(200, 0);
    over.bgra[7] = 0;
    over.bgra[4] = 7;
    over.bgra[7] = 1;
    sa::PlaceTextureOnTopOfTexture(target, over);
    Check(target.bgra[0] == 100 && target.bgra[4] == 7 && target.bgra[7] == 1, "only pixels with alpha land");

    sa::ClothesImage blend = Image(100, 10);
    sa::BlendTextures(blend, Image(200, 50), 0.5f, 0.5f);
    Check(blend.bgra[0] == 150 && blend.bgra[3] == 10 && blend.bgra[7] == 10, "two-way blend copies pixel 0 alpha");

    sa::ClothesImage three = Image(90, 10);
    sa::BlendTextures(three, Image(30, 0), Image(60, 0), 0.5f, 0.25f, 0.25f);
    Check(three.bgra[0] == 67 && three.bgra[3] == 10 && three.bgra[7] == 11, "three-way blend truncates");

    sa::ClothesImage tattooed = Image(100, 10);
    sa::ClothesImage tattoo = Image(0, 255);
    tattoo.bgra[7] = 0;
    sa::BlendTextures(tattooed, Image(100, 0), Image(100, 0), 1.f, 0.f, 0.f, tattoo);
    Check(tattooed.bgra[0] == 0 && tattooed.bgra[4] == 100, "tattoo by its alpha");

    const sa::ClothesImage copy = sa::CopyTexture(Image(1, 2));
    Check(copy.filterAddressing == 0x1102 && copy.name.empty(), "CopyTexture filter");
}

sa::ClothesTextureDictionary Dictionary(std::initializer_list<const char*> names, std::uint32_t width,
                                        std::uint8_t value) {
    sa::ClothesTextureDictionary dictionary;
    for (const char* name : names) {
        sa::ClothesImage image;
        image.name = name;
        image.width = width;
        image.height = 1;
        image.bgra.assign(width * 4, value);
        dictionary.textures.push_back(image);
    }
    return dictionary;
}

void Builder() {
    sa::ClothesLibrary library;
    for (const char* name : {"torso", "head", "hands", "legs", "feet"}) {
        library.AddModel(name, Item(1));
    }
    library.AddDictionary("player_torso", Dictionary({"torso", "torso_fat", "torso_ripped"}, 2, 80));
    library.AddDictionary("player_legs", Dictionary({"legs", "legs_fat", "legs_ripped"}, 2, 80));
    library.AddDictionary("player_face", Dictionary({"face"}, 2, 90));
    library.AddDictionary("player_feet", Dictionary({"foot"}, 1, 70));

    sa::ClothesState state;
    Check(state.Init("rule\nend\n"), "Init");
    Check(state.PlayerClothes().textureKeys[3] == 0xFFFFFFFFu && state.PlayerClothes().modelKeys[0] == 0xFFFFFFFFu &&
              state.PlayerClothes().modelKeys[2] == 0,
          "Init marks PlayerClothes");
    sa::PedClothesDesc desc;
    sa::ClothesTextureDictionary dictionary;
    std::vector<std::string> problems;
    auto body = state.RebuildPlayer(desc, dictionary, 0.f, 0.f, false, library, sa::StockPedBoneIds(), &problems);
    Check(body.has_value() && body->texturesRebuilt, "first build");
    if (body) {
        Check(desc.modelKeys[2] == Key("hands") && desc.modelKeys[4] == Key("feet"), "stock models filled in");
        Check(body->mesh.VertexCount() == 20 && body->mesh.triangles.size() == 10, "five quads");
        Check(body->mesh.triangles[2] == std::array<std::uint16_t, 3>{4, 5, 6}, "triangles move by the vertex base");
        Check(body->mesh.boneIndices[0] == std::array<std::uint8_t, 4>{2, 3, 2, 2},
              "bones map to the player's (unused slots too)");
        Check(body->materials.size() == 5 && body->materials[2].texture == "torso" && body->materials[1].texture == "head",
              "one material per slot, hands on the torso texture");
        Check(dictionary.FindNamedTexture("feet") && dictionary.textures.front().name == "feet", "feet added last");
    }
    Check(problems.empty(), "no problems");
    Check(!state.RebuildPlayerIfNeeded(desc, dictionary, 0.f, 0.f, library).has_value(), "nothing to rebuild");
    auto heavier = state.RebuildPlayerIfNeeded(desc, dictionary, 1000.f, 0.f, library);
    Check(heavier.has_value() && heavier->ratios.fat == 1.f, "fat rebuilds");
    desc.SetModel("missing", sa::ClothesModelHats);
    problems.clear();
    auto missing = state.RebuildPlayer(desc, dictionary, 1000.f, 0.f, false, library, sa::StockPedBoneIds(), &problems);
    Check(missing.has_value() && !missing->texturesRebuilt && problems.size() == 1, "a missing model is named");
}

} // namespace

int main() {
    DescriptorAndTables();
    Rules();
    Ratios();
    Geometry();
    Textures();
    Builder();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "clothes_behavior: all checks passed\n";
    return 0;
}
