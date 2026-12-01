#include "AnimBlendHierarchy.h"
#include "Clothes.h"
#include "ClothesBuilder.h"

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Compares the clothes port with CClothes::Init, PreprocessClothesDesc, the blend ratios,
// GetPlayerMotionGroupToLoad, RwV3dNormalize and whole CClothesBuilder::CreateSkinnedClump
// builds of gta_sa.exe 1.0 US run in Unicorn on the player's own content/clothes
// (tools/prepare_clothes_oracle.py). Argument: the fixture.
namespace {

std::uint32_t Hex(const std::string& text) { return static_cast<std::uint32_t>(std::stoul(text, nullptr, 16)); }
float Float(const std::string& text) { return std::bit_cast<float>(Hex(text)); }
std::uint32_t Bits(float value) { return std::bit_cast<std::uint32_t>(value); }

std::string HexText(std::uint64_t value, int digits = 8) {
    std::ostringstream out;
    out << std::hex;
    out.width(digits);
    out.fill('0');
    out << value;
    return out.str();
}

std::uint64_t Fnv64(const std::vector<std::uint8_t>& data) {
    std::uint64_t value = 0xCBF29CE484222325ull;
    for (std::uint8_t byte : data) {
        value = (value ^ byte) * 0x100000001B3ull;
    }
    return value;
}

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> words;
    for (std::string word; in >> word;) {
        words.push_back(word);
    }
    return words;
}

std::array<std::uint32_t, 30> DescWords(const sa::PedClothesDesc& desc) {
    std::array<std::uint32_t, 30> words{};
    for (std::size_t i = 0; i < 10; ++i) words[i] = desc.modelKeys[i];
    for (std::size_t i = 0; i < 18; ++i) words[10 + i] = desc.textureKeys[i];
    words[28] = Bits(desc.fatStat);
    words[29] = Bits(desc.muscleStat);
    return words;
}

sa::PedClothesDesc Desc(const std::vector<std::string>& words, std::size_t at) {
    sa::PedClothesDesc desc;
    for (std::size_t i = 0; i < 10; ++i) desc.modelKeys[i] = Hex(words[at + i]);
    for (std::size_t i = 0; i < 18; ++i) desc.textureKeys[i] = Hex(words[at + 10 + i]);
    desc.fatStat = Float(words[at + 28]);
    desc.muscleStat = Float(words[at + 29]);
    return desc;
}

std::string DescText(const sa::PedClothesDesc& desc) {
    std::string text;
    for (std::uint32_t word : DescWords(desc)) text += HexText(word) + ' ';
    return text;
}

class Comparison {
public:
    int Run(const std::string& path) {
        std::ifstream file(path);
        directory_ = std::filesystem::path(path).parent_path();
        for (std::string line; std::getline(file, line);) {
            lines_.push_back(line);
        }
        while (at_ < lines_.size()) {
            const std::string& line = lines_[at_++];
            const std::vector<std::string> w = Split(line);
            if (w.empty()) continue;
            const std::string& kind = w[0];
            if (kind == "item") Item(w);
            else if (kind == "dict") Dictionary(w);
            else if (kind == "clothesdat") ClothesDat(line.substr(11));
            else if (kind == "rules") Rules(w);
            else if (kind == "playerclothes") PlayerClothes(w, line);
            else if (kind == "norm") Normalize(w, line);
            else if (kind == "ratio") Ratio(w, line);
            else if (kind == "motion") Motion(w, line);
            else if (kind == "pre") Preprocess(w, line);
            else if (kind == "case") Case(line);
            else if (kind == "blend2") Blend2(w, line);
            else Fail("unknown line", line, "");
        }
        for (const auto& [name, count] : counts_) {
            std::cout << name << ": " << count << " compared, " << failuresBy_[name] << " mismatches\n";
        }
        std::cout << library_.models.size() << " items, " << library_.dictionaries.size() << " dictionaries, "
                  << failures_ << " mismatches\n";
        return failures_ || counts_.size() < 12 ? 1 : 0;
    }

private:
    void Count(const std::string& what) { ++counts_[what]; }
    void Fail(const std::string& what, const std::string& line, const std::string& port) {
        if (++failuresBy_[what] <= 4) {
            std::cerr << what << ": " << line.substr(0, 400) << "\n  port: " << port.substr(0, 400) << '\n';
        }
        ++failures_;
    }

    const std::vector<std::string> Next() { return Split(lines_.at(at_++)); }

    void Item(const std::vector<std::string>& w) {
        sa::ClothesItemModel model;
        for (std::size_t i = 2; i < w.size(); ++i) model.nodeBoneIds.push_back(std::stoi(w[i]));
        for (sa::ClothesMesh& shape : model.shapes) {
            const auto header = Next();
            const std::size_t vertices = std::stoul(header[2]), triangles = std::stoul(header[3]);
            for (std::size_t v = 0; v < vertices; ++v) {
                const auto x = Next();
                shape.positions.push_back({Float(x[1]), Float(x[2]), Float(x[3])});
                shape.normals.push_back({Float(x[4]), Float(x[5]), Float(x[6])});
                shape.uvs.push_back({Float(x[7]), Float(x[8])});
                shape.boneIndices.push_back({static_cast<std::uint8_t>(std::stoi(x[9])),
                                             static_cast<std::uint8_t>(std::stoi(x[10])),
                                             static_cast<std::uint8_t>(std::stoi(x[11])),
                                             static_cast<std::uint8_t>(std::stoi(x[12]))});
                shape.weights.push_back({Float(x[13]), Float(x[14]), Float(x[15]), Float(x[16])});
            }
            for (std::size_t t = 0; t < triangles; ++t) {
                const auto x = Next();
                shape.triangles.push_back({static_cast<std::uint16_t>(std::stoi(x[1])),
                                           static_cast<std::uint16_t>(std::stoi(x[2])),
                                           static_cast<std::uint16_t>(std::stoi(x[3]))});
            }
        }
        library_.AddModel(w[1], std::move(model));
    }

    void Dictionary(const std::vector<std::string>& w) {
        sa::ClothesTextureDictionary dictionary;
        const std::size_t count = std::stoul(w[2]);
        for (std::size_t i = 0; i < count; ++i) {
            const auto x = Next();
            sa::ClothesImage image;
            image.name = x[1];
            image.width = static_cast<std::uint32_t>(std::stoul(x[2]));
            image.height = static_cast<std::uint32_t>(std::stoul(x[3]));
            std::ifstream data(directory_ / "tex" / x[4], std::ios::binary);
            image.bgra.assign(std::istreambuf_iterator<char>(data), {});
            if (image.bgra.size() != static_cast<std::size_t>(image.width) * image.height * 4) {
                Fail("texture file", x[4], std::to_string(image.bgra.size()));
            }
            dictionary.textures.push_back(std::move(image));
        }
        library_.AddDictionary(w[1], std::move(dictionary));
    }

    void ClothesDat(const std::string& path) {
        std::ifstream file(path, std::ios::binary);
        clothesDat_.assign(std::istreambuf_iterator<char>(file), {});
        std::string error;
        if (!state_.Init(clothesDat_, &error)) {
            Fail("clothes.dat", path, error);
        }
        player_ = state_.PlayerClothes();
    }

    void Rules(const std::vector<std::string>& w) {
        Count("rules");
        std::vector<std::uint32_t> expected;
        for (std::size_t i = 1; i < w.size(); ++i) expected.push_back(Hex(w[i]));
        if (expected != state_.Rules().Words()) {
            Fail("rules", std::to_string(expected.size()) + " words", std::to_string(state_.Rules().Words().size()));
        }
    }

    void PlayerClothes(const std::vector<std::string>& w, const std::string& line) {
        Count("playerclothes");
        if (DescText(Desc(w, 1)) != DescText(state_.PlayerClothes())) {
            Fail("playerclothes", line, DescText(state_.PlayerClothes()));
        }
    }

    void Normalize(const std::vector<std::string>& w, const std::string& line) {
        Count("norm");
        const std::array<float, 3> in{Float(w[1]), Float(w[2]), Float(w[3])};
        std::array<float, 3> out{};
        const float length = sa::RwV3dNormalize(out, in);
        if (Bits(length) != Hex(w[4]) || Bits(out[0]) != Hex(w[5]) || Bits(out[1]) != Hex(w[6]) ||
            Bits(out[2]) != Hex(w[7])) {
            Fail("norm", line, HexText(Bits(length)) + ' ' + HexText(Bits(out[0])) + ' ' + HexText(Bits(out[1])) + ' ' +
                                   HexText(Bits(out[2])));
        }
    }

    void Ratio(const std::vector<std::string>& w, const std::string& line) {
        Count("ratio");
        const sa::ClothesBlendRatios r = sa::CalculateBlendRatios(Float(w[1]), Float(w[2]));
        if (Bits(r.normal) != Hex(w[3]) || Bits(r.fat) != Hex(w[4]) || Bits(r.muscle) != Hex(w[5])) {
            Fail("ratio", line, HexText(Bits(r.normal)) + ' ' + HexText(Bits(r.fat)) + ' ' + HexText(Bits(r.muscle)));
        }
    }

    void Motion(const std::vector<std::string>& w, const std::string& line) {
        Count("motion");
        const std::int32_t group = sa::GetPlayerMotionGroupToLoad(Float(w[1]), Float(w[2]));
        if (static_cast<std::uint32_t>(group) != Hex(w[3])) {
            Fail("motion", line, std::to_string(group));
        }
    }

    void Preprocess(const std::vector<std::string>& w, const std::string& line) {
        Count("pre");
        sa::PedClothesDesc desc = Desc(w, 2);
        sa::PreprocessClothesDesc(desc, state_.Rules(), w[1] == "1");
        if (DescText(desc) != DescText(Desc(w, 32))) {
            Fail("pre", line, DescText(desc));
        }
    }

    void Blend2(const std::vector<std::string>& w, const std::string& line) {
        Count("blend2");
        const sa::ClothesTextureDictionary* body = library_.FindDictionary(sa::UppercaseKey("player_torso"));
        const sa::ClothesTextureDictionary* tattoo = library_.FindDictionary(sa::UppercaseKey("4weed"));
        const sa::ClothesImage* torso = tattoo && !tattoo->textures.empty() ? &tattoo->textures.front() : nullptr;
        const sa::ClothesImage* source = body ? body->FindNamedTexture(w[1]) : nullptr;
        if (!torso || !source) {
            Fail("blend2", line, "no player_torso");
            return;
        }
        sa::ClothesImage target = *torso;
        sa::BlendTextures(target, *source, Float(w[2]), Float(w[3]));
        if (HexText(Fnv64(target.bgra), 16) != w[4]) {
            Fail("blend2", line, HexText(Fnv64(target.bgra), 16));
        }
    }

    void Case(const std::string& line) {
        Count("build");
        const std::size_t bar = line.find('|'), bar2 = line.find('|', bar + 1);
        const std::string name = line.substr(5, bar - 5);
        const auto stats = Split(line.substr(bar + 1, bar2 - bar - 1));
        const auto words = Split(line.substr(bar2 + 1));
        sa::PedClothesDesc desc = Desc(words, 0);
        sa::ClothesBuildInputs inputs;
        inputs.library = &library_;
        inputs.rules = &state_.Rules();
        inputs.statMuscle = Float(stats[1]);
        std::vector<std::string> problems;
        sa::ClothesChanges changes;
        const std::optional<sa::ClothesBody> body =
            sa::CreateSkinnedClump(dictionary_, desc, &player_, false, inputs, &problems, &changes);
        player_ = desc;
        for (const std::string& problem : problems) {
            Fail("problem", name, problem);
        }
        auto w = Next();
        if (w[1] != std::to_string(changes.stats) || w[2] != std::to_string(changes.models) ||
            w[3] != std::to_string(changes.textures)) {
            Fail("changes", name, std::to_string(changes.stats) + std::to_string(changes.models) +
                                      std::to_string(changes.textures));
        }
        w = Next();
        if (DescText(Desc(w, 1)) != DescText(desc)) {
            Fail("filled", name, DescText(desc));
        }
        while (Split(lines_.at(at_))[0] == "slot") ++at_;
        w = Next();
        if (w[1] == "none") {
            if (body) Fail("result", name, "built");
            return;
        }
        if (!body) {
            Fail("result", name, "none");
            return;
        }
        const sa::ClothesMesh& mesh = body->mesh;
        const std::size_t vertices = std::stoul(w[2]), triangles = std::stoul(w[3]);
        if (mesh.VertexCount() != vertices || mesh.triangles.size() != triangles ||
            mesh.boneIndices.size() != vertices || w[4] != "32") {
            Fail("counts", name, std::to_string(mesh.VertexCount()) + ' ' + std::to_string(mesh.triangles.size()));
            return;
        }
        std::size_t vertexFailures = 0;
        for (std::size_t v = 0; v < vertices; ++v) {
            const auto x = Next();
            std::string port;
            for (float c : mesh.positions[v]) port += HexText(Bits(c)) + ' ';
            for (float c : mesh.normals[v]) port += HexText(Bits(c)) + ' ';
            for (float c : mesh.uvs[v]) port += HexText(Bits(c)) + ' ';
            for (std::uint8_t b : mesh.boneIndices[v]) port += std::to_string(b) + ' ';
            for (float c : mesh.weights[v]) port += HexText(Bits(c)) + ' ';
            port.pop_back();
            const std::string expected = lines_[at_ - 1].substr(2);
            Count("vertex");
            if (port != expected && ++vertexFailures) {
                Fail("vertex", name + " #" + std::to_string(v) + ": " + expected, port);
            }
        }
        for (std::size_t t = 0; t < triangles; ++t) {
            const auto x = Next();
            Count("triangle");
            const auto& tri = mesh.triangles[t];
            const std::string port = std::to_string(tri[0]) + ' ' + std::to_string(tri[1]) + ' ' +
                                     std::to_string(tri[2]) + ' ' + std::to_string(body->triangleMaterials[t]);
            if (port != lines_[at_ - 1].substr(2)) {
                Fail("triangle", name + " #" + std::to_string(t) + ": " + lines_[at_ - 1], port);
            }
        }
        std::size_t material = 0;
        while (at_ < lines_.size() && lines_[at_].rfind("m ", 0) == 0) {
            const auto x = Next();
            Count("material");
            const std::string port = material < body->materials.size()
                                         ? std::to_string(body->materials[material].modelPart) + ' ' +
                                               body->materials[material].texture
                                         : "(none)";
            if (port != x[1] + ' ' + x[2]) {
                Fail("material", name + ": " + lines_[at_ - 1], port);
            }
            ++material;
        }
        if (material != body->materials.size()) {
            Fail("material count", name, std::to_string(body->materials.size()));
        }
        std::size_t texture = 0;
        while (at_ < lines_.size() && lines_[at_].rfind("d ", 0) == 0) {
            const auto x = Next();
            Count("texture");
            std::string port = "(none)";
            if (texture < dictionary_.textures.size()) {
                const sa::ClothesImage& image = dictionary_.textures[texture];
                port = image.name + ' ' + std::to_string(image.width) + ' ' + std::to_string(image.height) + ' ' +
                       HexText(image.filterAddressing) + ' ' + HexText(Fnv64(image.bgra), 16);
            }
            if (port != lines_[at_ - 1].substr(2)) {
                Fail("texture", name + ": " + lines_[at_ - 1], port);
            }
            ++texture;
        }
        if (texture != dictionary_.textures.size()) {
            Fail("texture count", name, std::to_string(dictionary_.textures.size()));
        }
    }

    std::vector<std::string> lines_;
    std::size_t at_{};
    std::filesystem::path directory_;
    std::string clothesDat_;
    sa::ClothesLibrary library_;
    sa::ClothesState state_;
    sa::PedClothesDesc player_;
    sa::ClothesTextureDictionary dictionary_;
    std::map<std::string, int> counts_, failuresBy_;
    int failures_{};
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: clothes_comparison <fixture>\n";
        return 2;
    }
    return Comparison().Run(argv[1]);
}
