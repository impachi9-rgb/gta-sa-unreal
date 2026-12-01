#include "ClothesBuilder.h"

#include "AnimBlendHierarchy.h"

#include <algorithm>
#include <bit>

// The texture half of CClothesBuilder (0x5A5730..0x5A6520). Pixels are bytes in raster order
// (B, G, R, A); the blends treat the first three alike and keep or copy the fourth.
namespace sa {
namespace {

std::size_t PixelCount(const ClothesImage& image) {
    return std::min<std::size_t>(static_cast<std::size_t>(image.width) * image.height, image.bgra.size() / 4);
}

// _ftol (0x821B40) of the blended value, then the low byte: the clamps that follow test a
// byte against 0 and 0xFF, so they never change it.
std::uint8_t Byte(float value) {
    return static_cast<std::uint8_t>(static_cast<std::int32_t>(value));
}

float Value(std::uint8_t channel) {
    return static_cast<float>(channel);
}

void Problem(std::vector<std::string>* problems, std::string text) {
    if (problems) {
        problems->push_back(std::move(text));
    }
}

// A texture dictionary CClothesBuilder::RequestTexture (0x5A4220) asked for: none for key 0
// (-1 in the original), otherwise the library's dictionary of that name.
struct Requested {
    bool requested{};
    std::uint32_t key{};
    const ClothesTextureDictionary* dictionary{};
};

class Requests {
public:
    Requests(const ClothesLibrary& library, std::vector<std::string>* problems)
        : library_(library), problems_(problems) {}

    Requested Request(std::uint32_t key) const {
        if (key == 0) {
            return {};
        }
        return {true, key, library_.FindDictionary(key)};
    }

    // GetFirstTexture (0x734940) of a loaded dictionary; the original would crash on none.
    const ClothesImage* First(const Requested& txd) const {
        if (!txd.dictionary || txd.dictionary->textures.empty()) {
            Problem(problems_, "no clothes texture dictionary with a texture for the requested key");
            return nullptr;
        }
        return &txd.dictionary->textures.front();
    }

    const ClothesImage* Find(const Requested& txd, std::string_view name) const {
        return txd.dictionary ? txd.dictionary->FindNamedTexture(name) : nullptr;
    }

    // GetTextureFromTxdAndLoadNextTxd (0x5A5F70): requests the next dictionary, then puts the
    // first texture of this one on top of target, or copies it when there is no target.
    std::optional<ClothesImage> TakeFirst(std::optional<ClothesImage> target, const Requested& txd,
                                          std::uint32_t nextKey, Requested& next) const {
        next = Request(nextKey);
        if (!txd.requested) {
            return target;
        }
        const ClothesImage* texture = First(txd);
        if (!texture) {
            return target;
        }
        if (target) {
            PlaceTextureOnTopOfTexture(*target, *texture);
            return target;
        }
        return CopyTexture(*texture);
    }

    std::vector<std::string>* Problems() const { return problems_; }

private:
    const ClothesLibrary& library_;
    std::vector<std::string>* problems_;
};

bool SameSize(const ClothesImage& a, const ClothesImage& b) {
    return a.width == b.width && a.height == b.height && a.bgra.size() == b.bgra.size();
}

} // namespace

ClothesImage CopyTexture(const ClothesImage& source) {
    ClothesImage copy;
    copy.width = source.width;
    copy.height = source.height;
    copy.bgra = source.bgra;
    copy.filterAddressing = 0x1102; // RwTextureCreate's 0x1101 with the filter byte set to 2
    return copy;
}

void PlaceTextureOnTopOfTexture(ClothesImage& target, const ClothesImage& source) {
    const std::size_t count = std::min(PixelCount(source), PixelCount(target));
    for (std::size_t i = 0; i < count; ++i) {
        if (source.bgra[i * 4 + 3] != 0) {
            std::copy_n(source.bgra.begin() + static_cast<std::ptrdiff_t>(i * 4), 4,
                        target.bgra.begin() + static_cast<std::ptrdiff_t>(i * 4));
        }
    }
}

void BlendTextures(ClothesImage& target, const ClothesImage& source, float targetRatio, float sourceRatio) {
    const std::size_t count = std::min(PixelCount(source), PixelCount(target));
    if (count == 0) {
        return;
    }
    // Every pixel takes the alpha of the target's first pixel (0x5A5884 reads it through a
    // pointer the loop never advances).
    const std::uint8_t alpha = target.bgra[3];
    for (std::size_t i = 0; i < count; ++i) {
        std::uint8_t* t = &target.bgra[i * 4];
        const std::uint8_t* s = &source.bgra[i * 4];
        for (std::size_t c = 0; c < 3; ++c) {
            const float a = Value(s[c]) * sourceRatio;
            const float b = Value(t[c]) * targetRatio;
            t[c] = Byte(a + b);
        }
        t[3] = alpha;
    }
}

void BlendTextures(ClothesImage& target, const ClothesImage& fat, const ClothesImage& muscle, float targetRatio,
                   float fatRatio, float muscleRatio) {
    const std::size_t count = std::min({PixelCount(fat), PixelCount(muscle), PixelCount(target)});
    for (std::size_t i = 0; i < count; ++i) {
        std::uint8_t* t = &target.bgra[i * 4];
        const std::uint8_t* f = &fat.bgra[i * 4];
        const std::uint8_t* m = &muscle.bgra[i * 4];
        for (std::size_t c = 0; c < 3; ++c) {
            const float a = Value(m[c]) * muscleRatio;
            const float b = Value(f[c]) * fatRatio;
            const float s = a + b;
            const float d = Value(t[c]) * targetRatio;
            t[c] = Byte(s + d);
        }
    }
}

void BlendTextures(ClothesImage& target, const ClothesImage& fat, const ClothesImage& muscle, float targetRatio,
                   float fatRatio, float muscleRatio, const ClothesImage& tattoos) {
    const std::size_t count = std::min({PixelCount(fat), PixelCount(muscle), PixelCount(target), PixelCount(tattoos)});
    const float kScale = std::bit_cast<float>(0x3B808081u); // 1/255 (0x859A3C)
    for (std::size_t i = 0; i < count; ++i) {
        std::uint8_t* t = &target.bgra[i * 4];
        const std::uint8_t* f = &fat.bgra[i * 4];
        const std::uint8_t* m = &muscle.bgra[i * 4];
        const std::uint8_t* tattoo = &tattoos.bgra[i * 4];
        const std::int32_t coverage = tattoo[3];
        std::uint8_t body[3];
        for (std::size_t c = 0; c < 3; ++c) {
            const float a = Value(m[c]) * muscleRatio;
            const float b = Value(f[c]) * fatRatio;
            const float s = a + b;
            const float d = Value(t[c]) * targetRatio;
            body[c] = Byte(s + d);
        }
        for (std::size_t c = 0; c < 3; ++c) {
            const std::int32_t difference = (static_cast<std::int32_t>(tattoo[c]) - body[c]) * coverage;
            const float scaled = static_cast<float>(difference) * kScale;
            t[c] = Byte(scaled + static_cast<float>(body[c]));
        }
    }
}

void ConstructTextures(ClothesTextureDictionary& dictionary,
                       const std::array<std::uint32_t, kClothesTextureCount>& keys, const ClothesBlendRatios& input,
                       const ClothesLibrary& library, std::vector<std::string>* problems) {
    const Requests requests(library, problems);
    ClothesBlendRatios ratios = input;

    // The tattoos (slots 4..12), each put on top of the ones before.
    Requested current = requests.Request(keys[ClothesTextureLowerLeftArm]);
    Requested next;
    Requested torsoBody;
    std::optional<ClothesImage> tattoos;
    for (std::size_t slot = ClothesTextureLowerLeftArm; slot <= ClothesTextureLowerBack; ++slot) {
        if (slot < ClothesTextureLowerBack) {
            tattoos = requests.TakeFirst(std::move(tattoos), current, keys[slot + 1], next);
            current = next;
        } else {
            tattoos = requests.TakeFirst(std::move(tattoos), current, UppercaseKey("player_torso"), torsoBody);
        }
    }
    if (ratios.fat < 0.f) { // 0x5A60A6
        ratios.normal = ratios.normal + ratios.fat;
        ratios.fat = 0.f;
    }

    // The torso: the three bodies blended (with the tattoos), the clothes texture on top.
    const Requested torsoClothes = requests.Request(keys[ClothesTextureTorso]);
    const ClothesImage* torso = requests.Find(torsoBody, "torso");
    const ClothesImage* torsoFat = requests.Find(torsoBody, "torso_fat");
    const ClothesImage* torsoRipped = requests.Find(torsoBody, "torso_ripped");
    Requested legsBody;
    std::optional<ClothesImage> built;
    if (!torso || !torsoFat || !torsoRipped || !SameSize(*torso, *torsoFat) || !SameSize(*torso, *torsoRipped)) {
        Problem(problems, "player_torso needs torso, torso_fat and torso_ripped of one size");
        legsBody = requests.Request(UppercaseKey("player_legs"));
    } else {
        built = CopyTexture(*torso);
        if (tattoos) {
            BlendTextures(*built, *torsoFat, *torsoRipped, ratios.normal, ratios.fat, ratios.muscle, *tattoos);
        } else {
            BlendTextures(*built, *torsoFat, *torsoRipped, ratios.normal, ratios.fat, ratios.muscle);
        }
        built = requests.TakeFirst(std::move(built), torsoClothes, UppercaseKey("player_legs"), legsBody);
        built->name = "torso";
        dictionary.AddTexture(std::move(*built));
    }

    // The legs, the same way without tattoos.
    const Requested legsClothes = requests.Request(keys[ClothesTextureLegs]);
    const ClothesImage* legs = requests.Find(legsBody, "legs");
    const ClothesImage* legsFat = requests.Find(legsBody, "legs_fat");
    const ClothesImage* legsRipped = requests.Find(legsBody, "legs_ripped");
    const std::uint32_t headKey =
        keys[ClothesTextureHead] ? keys[ClothesTextureHead] : UppercaseKey("player_face");
    Requested face;
    if (!legs || !legsFat || !legsRipped || !SameSize(*legs, *legsFat) || !SameSize(*legs, *legsRipped)) {
        Problem(problems, "player_legs needs legs, legs_fat and legs_ripped of one size");
        face = requests.Request(headKey);
    } else {
        built = CopyTexture(*legs);
        BlendTextures(*built, *legsFat, *legsRipped, ratios.normal, ratios.fat, ratios.muscle);
        built = requests.TakeFirst(std::move(built), legsClothes, headKey, face);
        built->name = "legs";
        dictionary.AddTexture(std::move(*built));
    }

    // The head: face, blended towards face_fat by the fat ratio.
    const Requested feet = requests.Request(keys[ClothesTextureShoes] ? keys[ClothesTextureShoes]
                                                                       : UppercaseKey("player_feet"));
    const ClothesImage* faceTexture = requests.Find(face, "face");
    const ClothesImage* faceFat = requests.Find(face, "face_fat");
    std::optional<ClothesImage> head;
    if (faceTexture) {
        head = CopyTexture(*faceTexture);
        if (faceFat) {
            const float total = (ratios.normal + ratios.fat) + ratios.muscle;
            const float fatShare = ratios.fat / total;
            const float rest = (ratios.normal + ratios.muscle) / total;
            BlendTextures(*head, *faceFat, rest, fatShare);
        }
    } else if (const ClothesImage* first = requests.First(face)) {
        head = CopyTexture(*first);
    }
    if (head) {
        head->name = "head";
        dictionary.AddTexture(std::move(*head));
    }

    // Feet and the accessories: the first texture of each dictionary.
    struct Accessory {
        std::size_t nextSlot;
        const char* name;
    };
    static constexpr Accessory kAccessories[] = {{ClothesTextureNecklace, "feet"},
                                                 {ClothesTextureBracelet, "necklace"},
                                                 {ClothesTextureGlasses, "watch"},
                                                 {ClothesTextureHats, "glasses"},
                                                 {ClothesTextureSpecial, "hat"}};
    current = feet;
    for (const Accessory& accessory : kAccessories) {
        std::optional<ClothesImage> texture = requests.TakeFirst(std::nullopt, current, keys[accessory.nextSlot], next);
        current = next;
        if (texture) {
            texture->name = accessory.name;
            dictionary.AddTexture(std::move(*texture));
        } else if (accessory.name == std::string_view("feet")) {
            Problem(problems, "no feet texture (the original would crash)");
        }
    }
    if (current.requested) {
        if (const ClothesImage* first = requests.First(current)) {
            ClothesImage special = CopyTexture(*first);
            special.name = "extra1";
            dictionary.AddTexture(std::move(special));
        }
    }
}

} // namespace sa
