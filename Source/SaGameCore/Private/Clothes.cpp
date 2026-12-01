#include "Clothes.h"

#include "AnimBlendHierarchy.h"
#include "AnimManager.h"

#include <bit>
#include <cstring>

namespace sa {
namespace {

constexpr std::size_t kLineSize = 0x200; // CFileLoader::LoadLine's buffer (0x536F85)

// CFileMgr::ReadLine (fgets into 0x200 bytes) and CFileLoader::LoadLine (0x536F80): control
// characters and commas become spaces, leading spaces are skipped.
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

// strtok with the delimiters " \t," (the local 0x2C0920 of 0x5A7B30).
class Tokens {
public:
    explicit Tokens(const std::string& line) : line_(line) {}
    const char* Next() {
        while (at_ < line_.size() && IsDelimiter(line_[at_])) {
            ++at_;
        }
        if (at_ >= line_.size()) {
            return nullptr;
        }
        const std::size_t start = at_;
        while (at_ < line_.size() && !IsDelimiter(line_[at_])) {
            ++at_;
        }
        token_ = line_.substr(start, at_ - start);
        if (at_ < line_.size()) {
            ++at_;
        }
        return token_.c_str();
    }

private:
    static bool IsDelimiter(char c) { return c == ' ' || c == '\t' || c == ','; }
    std::string line_;
    std::size_t at_{};
    std::string token_;
};

bool EqualNoCase(const char* a, const char* b) { // _stricmp (0x8229B6), ASCII
    for (;; ++a, ++b) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(*a) != lower(*b)) {
            return false;
        }
        if (*a == '\0') {
            return true;
        }
    }
}

// GetClothesModelFromName (0x5A7A20): exact names, torso for anything else.
std::uint32_t ClothesModelFromName(std::string_view name) {
    constexpr const char* kNames[] = {"torso", "head", "hands", "legs", "feet", "necklace", "watch", "glasses", "hat",
                                      "extra1"};
    for (std::uint32_t i = 0; i < 10; ++i) {
        if (name == kNames[i]) {
            return i;
        }
    }
    return 0;
}

} // namespace

std::int32_t GetTextureDependency(std::int32_t texturePart) {
    switch (texturePart) {
    case ClothesTextureTorso: return ClothesModelTorso;
    case ClothesTextureHead: return ClothesModelHead;
    case ClothesTextureLegs: return ClothesModelLegs;
    case ClothesTextureShoes: return ClothesModelShoes;
    case ClothesTextureNecklace: return ClothesModelNecklace;
    case ClothesTextureBracelet: return ClothesModelBracelet;
    case ClothesTextureGlasses: return ClothesModelGlasses;
    case ClothesTextureHats: return ClothesModelHats;
    case ClothesTextureSpecial: return ClothesModelSpecial;
    default: return ClothesModelUnavailable;
    }
}

std::int32_t GetDependentTexture(std::int32_t modelPart) {
    switch (modelPart) {
    case ClothesModelTorso: return ClothesTextureTorso;
    case ClothesModelHead: return ClothesTextureHead;
    case ClothesModelLegs: return ClothesTextureLegs;
    case ClothesModelShoes: return ClothesTextureShoes;
    case ClothesModelNecklace: return ClothesTextureNecklace;
    case ClothesModelBracelet: return ClothesTextureBracelet;
    case ClothesModelGlasses: return ClothesTextureGlasses;
    case ClothesModelHats: return ClothesTextureHats;
    case ClothesModelSpecial: return ClothesTextureSpecial;
    default: return ClothesTextureUnavailable;
    }
}

void PedClothesDesc::Initialise() {
    modelKeys.fill(0);
    textureKeys.fill(0);
    fatStat = 0.f;
    muscleStat = 0.f;
}

void PedClothesDesc::SetModel(std::uint32_t modelKey, std::int32_t part) {
    modelKeys[static_cast<std::size_t>(part)] = modelKey;
}

void PedClothesDesc::SetModel(const char* modelName, std::int32_t part) {
    modelKeys[static_cast<std::size_t>(part)] = modelName ? UppercaseKey(modelName) : 0;
}

bool PedClothesDesc::GetIsWearingBalaclava() const {
    return modelKeys[ClothesModelSpecial] == UppercaseKey("balaclava");
}

void PedClothesDesc::SetTextureAndModel(std::uint32_t textureKey, std::uint32_t modelKey, std::int32_t texturePart) {
    if (texturePart == ClothesTextureUnavailable) {
        fatStat = std::bit_cast<float>(textureKey); // textureKeys[18] is the next word
    } else {
        textureKeys[static_cast<std::size_t>(texturePart)] = textureKey;
    }
    const std::int32_t modelPart = GetTextureDependency(texturePart);
    if (modelPart != ClothesModelUnavailable) {
        modelKeys[static_cast<std::size_t>(modelPart)] = modelKey;
    }
}

void PedClothesDesc::SetTextureAndModel(const char* textureName, const char* modelName, std::int32_t texturePart) {
    SetTextureAndModel(textureName ? UppercaseKey(textureName) : 0, modelName ? UppercaseKey(modelName) : 0,
                       texturePart);
}

void SetNewGameClothes(PedClothesDesc& desc) {
    desc.SetTextureAndModel("VEST", "VEST", ClothesTextureTorso);
    desc.SetTextureAndModel("JEANSDENIM", "JEANS", ClothesTextureLegs);
    desc.SetTextureAndModel("SNEAKERBINCBLK", "SNEAKER", ClothesTextureShoes);
    desc.SetTextureAndModel("PLAYER_FACE", "HEAD", ClothesTextureHead);
}

bool ClothesRules::LoadClothesFile(std::string_view text, std::string* error) {
    words_.clear();
    const auto fail = [&](const std::string& why, const std::string& line) {
        if (error) {
            *error = why + ": " + line;
        }
        return false;
    };
    bool started = false;
    std::uint32_t tag = 0;
    bool tagKnown = false; // the original's tag local starts uninitialised
    for (const std::string& line : LoadLines(text)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (!started) {
            started = line.compare(0, 4, "rule") == 0;
            continue;
        }
        if (line.compare(0, 3, "end") == 0) {
            started = false;
            continue;
        }
        Tokens tokens(line);
        const char* name = tokens.Next();
        if (!name) {
            continue;
        }
        constexpr struct {
            const char* name;
            std::uint32_t tag;
        } kTags[] = {{"cuts", Cuts}, {"setc", Setc}, {"tex", Tex}, {"hide", Hide}, {"ignore", Ignore},
                     {"endignore", EndIgnore}, {"exclusive", Exclusive}, {"endexclusive", EndExclusive}};
        for (const auto& known : kTags) {
            if (EqualNoCase(name, known.name)) {
                tag = known.tag;
                tagKnown = true;
                break;
            }
        }
        if (!tagKnown) {
            return fail("the first rule has an unknown tag", line);
        }
        const auto push = [&](std::uint32_t word) {
            if (words_.size() >= kMaxWords) {
                return false;
            }
            words_.push_back(word);
            return true;
        };
        if (!push(tag)) {
            return fail("more than 600 rule words", line);
        }
        // Two tokens are always taken after the tag.
        const char* a = tokens.Next();
        const std::string first(a ? a : "");
        const bool hasFirst = a != nullptr;
        const char* b = tokens.Next();
        const std::string secondToken(b ? b : "");
        const bool hasSecond = b != nullptr;
        bool ok = true;
        switch (tag) {
        case Cuts:
        case Tex:
            if (!hasFirst || !hasSecond) {
                return fail("a rule misses a name", line);
            }
            ok = push(UppercaseKey(first)) && push(UppercaseKey(secondToken));
            break;
        case Setc: {
            const char* c = tokens.Next();
            const std::string third(c ? c : "");
            const bool hasThird = c != nullptr;
            const char* d = tokens.Next();
            const std::string fourth(d ? d : "");
            const bool hasFourth = d != nullptr;
            if (!hasFirst || !hasSecond || !hasThird || !hasFourth) {
                return fail("a SETC rule misses a name", line);
            }
            ok = push(UppercaseKey(first)) && push(ClothesModelFromName(secondToken)) &&
                 push(third == "-" ? 0 : UppercaseKey(third)) && push(fourth == "-" ? 0 : UppercaseKey(fourth));
            break;
        }
        case Hide:
            if (!hasFirst || !hasSecond) {
                return fail("a HIDE rule misses a name", line);
            }
            ok = push(UppercaseKey(first)) && push(ClothesModelFromName(secondToken));
            break;
        default:
            if (!hasFirst) {
                return fail("a rule misses a name", line);
            }
            ok = push(UppercaseKey(first));
            break;
        }
        if (!ok) {
            return fail("more than 600 rule words", line);
        }
    }
    return true;
}

void PreprocessClothesDesc(PedClothesDesc& desc, const ClothesRules& rules, bool cutscenePlayer) {
    const std::vector<std::uint32_t>& words = rules.Words();
    const auto word = [&](std::size_t i) { return i < words.size() ? words[i] : 0u; };
    std::array<std::uint32_t, 8> conditionKeys;
    conditionKeys.fill(0xFFFFFFFFu);
    std::array<std::uint8_t, 8> conditionIgnore{}; // 1: IGNORE (skip while worn), 0: EXCLUSIVE
    // Locals of the original that keep their values from rule to rule.
    std::uint32_t model = 0, argument1 = 0, argument2 = 0;
    std::size_t at = 0;
    const auto findSlot = [&](std::uint32_t key) {
        std::size_t slot = 0;
        while (slot < 8 && conditionKeys[slot] != key) {
            ++slot;
        }
        return slot;
    };
    while (at < words.size()) {
        const std::uint32_t tag = word(at++);
        std::int32_t part = -1;
        switch (tag) {
        case ClothesRules::Cuts:
            model = word(at);
            argument1 = word(at + 1);
            at += 2;
            break;
        case ClothesRules::Setc:
            model = word(at);
            part = static_cast<std::int32_t>(word(at + 1));
            argument1 = word(at + 2);
            argument2 = word(at + 3);
            at += 4;
            break;
        case ClothesRules::Tex:
            model = word(at);
            argument2 = word(at + 1);
            at += 2;
            break;
        case ClothesRules::Hide:
            model = word(at);
            part = static_cast<std::int32_t>(word(at + 1));
            at += 2;
            break;
        case ClothesRules::EndIgnore:
        case ClothesRules::EndExclusive: {
            model = word(at++);
            const std::size_t slot = findSlot(model);
            if (slot < 8) {
                conditionKeys[slot] = 0xFFFFFFFFu;
                conditionIgnore[slot] = tag == ClothesRules::EndIgnore ? 1 : 0;
            }
            break;
        }
        case ClothesRules::Ignore:
        case ClothesRules::Exclusive: {
            const std::size_t slot = findSlot(0xFFFFFFFFu);
            if (slot < 8) {
                conditionKeys[slot] = word(at);
                conditionIgnore[slot] = tag == ClothesRules::Ignore ? 1 : 0;
                ++at; // with eight conditions held the key is read as the next tag (0x5A4521)
            }
            break;
        }
        default:
            break;
        }
        for (std::int32_t slot = 0; slot < 10; ++slot) {
            const std::int32_t tested = part == -1 ? slot : part;
            bool blocked = false;
            for (std::size_t c = 0; c < 8; ++c) {
                if (conditionKeys[c] == 0xFFFFFFFFu) {
                    continue;
                }
                const bool worn = desc.modelKeys[static_cast<std::size_t>(tested)] == conditionKeys[c];
                if (static_cast<std::uint8_t>(worn) == conditionIgnore[c]) {
                    blocked = true;
                    break;
                }
            }
            if (blocked || tag > ClothesRules::Hide) {
                continue;
            }
            const std::uint32_t worn = desc.modelKeys[static_cast<std::size_t>(slot)];
            switch (tag) {
            case ClothesRules::Cuts:
                if (cutscenePlayer && worn == model) {
                    desc.SetModel(argument1, slot);
                }
                break;
            case ClothesRules::Setc:
                if (worn != model) {
                    break;
                }
                if (part == ClothesModelHands) {
                    desc.SetModel(argument1, ClothesModelHands);
                    break;
                }
                if (argument2 == 0) {
                    const std::int32_t texture = GetDependentTexture(part);
                    argument2 = texture < ClothesTextureUnavailable
                                    ? desc.textureKeys[static_cast<std::size_t>(texture)]
                                    : std::bit_cast<std::uint32_t>(desc.fatStat); // the word after the keys
                }
                if (argument1 == 0) {
                    argument1 = desc.modelKeys[static_cast<std::size_t>(part)];
                }
                desc.SetTextureAndModel(argument2, argument1, GetDependentTexture(part));
                break;
            case ClothesRules::Tex:
                if (worn == model) {
                    desc.SetTextureAndModel(argument2, model, GetDependentTexture(slot));
                }
                break;
            case ClothesRules::Hide:
                if (worn == model) {
                    desc.SetModel(0u, part);
                }
                break;
            default:
                break;
            }
        }
    }
}

ClothesBlendRatios CalculateBlendRatios(float descFatStat, float statMuscle) {
    float fat = descFatStat - 200.f;
    float muscle = statMuscle;
    if (muscle < 0.f) {
        muscle = 0.f;
    }
    if (fat < 0.f) {
        fat = 0.f;
    }
    ClothesBlendRatios ratios;
    ratios.fat = fat * std::bit_cast<float>(0x3AA3D70Au);       // 0.00125 (0x865354)
    ratios.muscle = muscle * std::bit_cast<float>(0x3A83126Fu); // 0.001 (0x858CDC)
    if (!(ratios.fat <= 1.f)) {
        ratios.fat = 1.f;
    }
    if (!(ratios.muscle <= 1.f)) {
        ratios.muscle = 1.f;
    }
    const float sum = ratios.fat + ratios.muscle;
    ratios.normal = 1.f - sum;
    if (!(sum <= 1.f)) {
        const float scale = 1.f / sum;
        ratios.fat = scale * ratios.fat;
        ratios.muscle = scale * ratios.muscle;
        ratios.normal = 0.f;
    }
    return ratios;
}

std::int32_t GetPlayerMotionGroupToLoad(float statFat, float statMuscle) {
    if (!(statFat <= 500.f) && !(statFat <= statMuscle)) {
        return kAnimGroupFat;
    }
    return statMuscle <= 500.f ? kAnimGroupPlayer : kAnimGroupMuscular;
}

std::int32_t GetDefaultPlayerMotionGroup(float statFat, float statMuscle, const AnimManager& anims) {
    const std::int32_t group = GetPlayerMotionGroupToLoad(statFat, statMuscle);
    if (group == kAnimGroupPlayer) {
        return kAnimGroupPlayer;
    }
    const AnimBlock* block = anims.Group(group).block;
    return block && block->loaded ? group : kAnimGroupPlayer;
}

} // namespace sa
