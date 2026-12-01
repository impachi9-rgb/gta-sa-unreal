// CShopping of gta_sa.exe 1.0 US, read from the disassembly; gta-reversed Shopping.cpp is a name
// map (its LoadPrices counts comment lines, its RestoreClothesState does nothing, its price
// modifier loop stops at the first match: the executable differs, docs/notes/shops.ru.md).
#include "Shopping.h"

#include "AnimBlendHierarchy.h"
#include "WeaponInfo.h"

#include <cstring>

namespace sa {
namespace {

constexpr std::size_t kLineSize = 0x200; // CFileLoader::LoadLine's buffer (0x536F85)

// ms_sectionNames (0x8A61D8).
constexpr const char* kSectionNames[11] = {"none", "CarMods", "CarPaintjobs", "Furniture", "Clothes", "Haircuts",
                                           "Tattoos", "Gifts", "Food", "Weapons", "Property"};

char LowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// CRT _stricmp in the "C" locale.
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

// CRT atol: optional sign and decimal digits after leading white space.
std::int32_t Atol(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) {
        ++i;
    }
    bool negative = false;
    if (i < text.size() && (text[i] == '-' || text[i] == '+')) {
        negative = text[i] == '-';
        ++i;
    }
    std::uint32_t value = 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
        value = value * 10u + static_cast<std::uint32_t>(text[i] - '0');
        ++i;
    }
    return static_cast<std::int32_t>(negative ? 0u - value : value);
}

// CFileMgr::OpenFile("data\\shopping.dat") with CFileMgr::ReadLine (fgets into 0x200 bytes)
// and CFileLoader::LoadLine (0x536F80): controls and commas become spaces, leading spaces go.
class LineFile {
public:
    explicit LineFile(std::string_view text) : text_(text) {}
    bool Next(std::string& line) {
        if (at_ >= text_.size()) {
            return false;
        }
        line.clear();
        while (at_ < text_.size() && line.size() < kLineSize - 1) {
            const char c = text_[at_++];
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
        line.erase(0, first);
        // The trailing newline became a space; strtok never returns it as a token.
        return true;
    }

private:
    std::string_view text_;
    std::size_t at_{};
};

// strtok over one line with the delimiters " \t," (0x85A51C) or " \t" (0x85A510); after the
// last token it answers "" where strtok answers null (atol and the key functions never see a
// null with the original data).
class Tokens {
public:
    explicit Tokens(const std::string& line, bool commas = true) : line_(line), commas_(commas) {}
    std::string_view Next() {
        while (at_ < line_.size() && IsDelimiter(line_[at_])) {
            ++at_;
        }
        const std::size_t start = at_;
        while (at_ < line_.size() && !IsDelimiter(line_[at_])) {
            ++at_;
        }
        return std::string_view(line_).substr(start, at_ - start);
    }

private:
    bool IsDelimiter(char c) const { return c == ' ' || c == '\t' || (commas_ && c == ','); }
    const std::string& line_;
    std::size_t at_{};
    bool commas_;
};

bool StartsWith(const std::string& line, std::string_view prefix) {
    return line.compare(0, prefix.size(), prefix) == 0;
}

bool IsSkipped(const std::string& line) {
    return line.empty() || line[0] == '#';
}

// The "end" test of the loaders: the first three characters.
bool IsEnd(const std::string& line) {
    return line.size() >= 3 && line[0] == 'e' && line[1] == 'n' && line[2] == 'd';
}

// CShopping::FindSection (0x49AE70, 0x15659E0): reads on until the line "section <name>" one
// level down from where it starts; an "end" that closes the starting level stops it.
bool FindSection(LineFile& file, std::string_view name) {
    std::string line;
    int depth = 0;
    while (file.Next(line)) {
        if (IsSkipped(line)) {
            continue;
        }
        if (StartsWith(line, "section")) {
            ++depth;
            Tokens tokens(line, false);
            tokens.Next();
            if (depth == 1 && EqualNoCase(name, tokens.Next())) {
                return true;
            }
        } else if (StartsWith(line, "end") && --depth < 0) {
            break;
        }
    }
    return false;
}

// CShopping::GetNextSection (0x49AF10): the name of the next "section" line, none at "end".
bool GetNextSection(LineFile& file, std::string& name) {
    std::string line;
    while (file.Next(line)) {
        if (IsSkipped(line)) {
            continue;
        }
        if (StartsWith(line, "section")) {
            Tokens tokens(line, false);
            tokens.Next();
            name = std::string(tokens.Next());
            return true;
        }
        if (StartsWith(line, "end")) {
            return false;
        }
    }
    return false;
}

// CShopping::GetPriceSectionFromName (0x49AAD0), -1 for an unknown name.
std::int32_t SectionFromName(std::string_view name) {
    for (std::int32_t i = 0; i < 11; ++i) {
        if (EqualNoCase(name, kSectionNames[i])) {
            return i;
        }
    }
    return -1;
}

// GetChangingStatIndex (0x49ABD0, 0x1565360): "-" and unknown names are -1.
std::int8_t ChangingStatIndex(std::string_view name) {
    constexpr const char* names[] = {"fat", "respect", "sexy", "health", "stamina", "calories"};
    for (std::int8_t i = 0; i < 6; ++i) {
        if (name == names[i]) {
            return i;
        }
    }
    return -1;
}

}

// 0x49C290
void Shopping::Init() {
    keys_.fill(0);
    hasBought_.fill(false);
    numPrices_ = 0;
    numPriceModifiers_ = 0;
    numBuyableItems_ = 0;
    clothesStored_ = false;
    LoadStats();
}

// 0x49B640
void Shopping::ShutdownForRestart() {
    RemoveLoadedShop();
    numPriceModifiers_ = 0;
    hasBought_.fill(false);
}

// 0x49AB30 (body at 0x1561A10): clothes, haircuts and tattoos by GetUppercaseKey, weapons by
// type, paint jobs by nothing (the caller's slot keeps its value), the rest by model index.
std::uint32_t Shopping::GetKey(std::string_view name, std::int32_t section) const {
    if (section == kPriceClothes || section == kPriceTattoos || section == kPriceHaircuts) {
        return UppercaseKey(name);
    }
    if (section == kPriceWeapons) {
        return static_cast<std::uint32_t>(WeaponInfoTable::FindWeaponType(name));
    }
    if (section == kPricePaintjobs) {
        return static_cast<std::uint32_t>(section);
    }
    return static_cast<std::uint32_t>(modelIndex ? modelIndex(name) : -1);
}

// 0x49B6A0
void Shopping::LoadStats() {
    LineFile file(data_);
    FindSection(file, "prices");
    numBuyableItems_ = 0;
    std::string name;
    std::string line;
    std::uint32_t key = 0xFFFFFFFFu; // local_10: a paint job line keeps the previous key
    while (GetNextSection(file, name)) {
        const std::int32_t section = SectionFromName(name);
        while (file.Next(line)) {
            if (IsSkipped(line)) {
                continue;
            }
            if (IsEnd(line)) {
                break;
            }
            if (numBuyableItems_ >= kItems) {
                continue; // the executable writes past ms_keys here
            }
            Tokens tokens(line);
            const std::string_view model = tokens.Next();
            if (section == kPriceClothes || section == kPriceTattoos || section == kPriceHaircuts) {
                key = UppercaseKey(model);
            } else if (section == kPriceWeapons) {
                key = static_cast<std::uint32_t>(WeaponInfoTable::FindWeaponType(model));
            } else if (section != kPricePaintjobs) {
                key = static_cast<std::uint32_t>(modelIndex ? modelIndex(model) : -1);
            }
            keys_[numBuyableItems_] = key;
            hasBought_[numBuyableItems_] = false;
            tokens.Next(); // name tag
            if (section > 3) {
                if (section < 7) {
                    tokens.Next();
                    tokens.Next();
                } else if (section == kPriceWeapons) {
                    tokens.Next();
                }
            }
            const std::string_view stat1 = tokens.Next();
            const std::string_view change1 = tokens.Next();
            const std::string_view stat2 = tokens.Next();
            const std::string_view change2 = tokens.Next();
            auto& modifiers = statModifiers_[numBuyableItems_];
            modifiers[0] = {ChangingStatIndex(stat1), static_cast<std::int8_t>(Atol(change1))};
            modifiers[1] = {ChangingStatIndex(stat2), static_cast<std::int8_t>(Atol(change2))};
            ++numBuyableItems_;
        }
    }
}

// 0x49B8D0. Every matching price modifier is applied (the last one wins); comment lines do not
// take a price slot.
void Shopping::LoadPrices(std::string_view sectionName) {
    const std::int32_t section = SectionFromName(sectionName);
    if (section == priceSectionLoaded_) {
        return;
    }
    numPrices_ = 0;
    numItemsInShop_ = 0;
    priceSectionLoaded_ = section;
    LineFile file(data_);
    if (FindSection(file, "prices")) {
        FindSection(file, sectionName);
    }
    std::string line;
    while (file.Next(line)) {
        if (IsSkipped(line)) {
            continue;
        }
        if (IsEnd(line)) {
            break;
        }
        if (numPrices_ >= kPrices) {
            continue; // past ms_prices in the executable
        }
        ItemPrice& price = prices_[static_cast<std::size_t>(numPrices_)];
        Tokens tokens(line);
        price.key = GetKey(tokens.Next(), priceSectionLoaded_);
        price.nameTag = std::string(tokens.Next().substr(0, 8));
        switch (priceSectionLoaded_) {
        case kPriceClothes:
        case kPriceHaircuts: {
            const std::string_view model = tokens.Next();
            const std::string_view part = tokens.Next();
            price.extra1 = static_cast<std::int32_t>(UppercaseKey(model));
            price.extra2 = Atol(part);
            break;
        }
        case kPriceTattoos: {
            const std::string_view part = tokens.Next();
            const std::string_view texture = tokens.Next();
            price.extra1 = !part.empty() && part[0] == '-' ? -1 : Atol(part);
            price.extra2 = static_cast<std::int32_t>(UppercaseKey(texture));
            break;
        }
        case kPriceWeapons:
            price.extra1 = Atol(tokens.Next());
            break;
        default:
            break;
        }
        for (int i = 0; i < 4; ++i) {
            tokens.Next();
        }
        price.price = Atol(tokens.Next());
        for (std::int32_t i = 0; i < numPriceModifiers_; ++i) {
            if (price.key == priceModifiers_[static_cast<std::size_t>(i)].key) {
                price.price = priceModifiers_[static_cast<std::size_t>(i)].price;
            }
        }
        ++numPrices_;
    }
    if (requestSectionAnimations && section >= 0 && section < 11) {
        requestSectionAnimations(kSectionNames[section]);
    }
}

// 0x49BBE0. "bought" lists the bought items of the loaded prices.
void Shopping::LoadShop(std::string_view sectionName) {
    if (EqualNoCase(sectionName, shopLoaded_)) {
        return;
    }
    shopLoaded_ = std::string(sectionName.substr(0, 23));
    numItemsInShop_ = 0;
    if (EqualNoCase("bought", sectionName)) {
        for (std::int32_t i = 0; i < numPrices_; ++i) {
            const std::uint32_t key = prices_[static_cast<std::size_t>(i)].key;
            const std::int32_t index = GetItemIndex(key);
            if (index >= 0 && hasBought_[static_cast<std::size_t>(index)] && numItemsInShop_ < kPrices) {
                shopContents_[static_cast<std::size_t>(numItemsInShop_++)] = key;
            }
        }
        return;
    }
    LineFile file(data_);
    if (FindSection(file, "shops")) {
        FindSection(file, sectionName);
    }
    std::string line;
    while (file.Next(line)) {
        if (IsSkipped(line)) {
            continue;
        }
        if (IsEnd(line)) {
            break;
        }
        Tokens tokens(line, false);
        const std::string_view type = tokens.Next();
        if (type == "type") {
            const std::string name(tokens.Next());
            LoadPrices(name);
        } else if (type == "item") {
            const std::uint32_t key = GetKey(tokens.Next(), priceSectionLoaded_);
            if (priceSectionLoaded_ == kPriceCarMods &&
                !(isValidModForPlayerVehicle && isValidModForPlayerVehicle(key))) {
                continue;
            }
            if (numItemsInShop_ < kPrices) {
                shopContents_[static_cast<std::size_t>(numItemsInShop_++)] = key;
            }
        }
    }
}

std::int32_t Shopping::FindItem(std::uint32_t key) const {
    for (std::int32_t i = 0; i < numPrices_; ++i) {
        if (prices_[static_cast<std::size_t>(i)].key == key) {
            return i;
        }
    }
    return -1;
}

std::int32_t Shopping::GetItemIndex(std::uint32_t key) const {
    for (std::int32_t i = 0; i < kItems; ++i) {
        if (keys_[static_cast<std::size_t>(i)] == key) {
            return i;
        }
    }
    return -1;
}

std::uint32_t Shopping::ShopItem(std::int32_t index) const {
    return index >= 0 && index < kPrices ? shopContents_[static_cast<std::size_t>(index)] : 0;
}

// 0x49AD50: FILD price, FMUL the level's multiplier in single precision (RenderWare's control
// word), _ftol. An unknown key reads the slot before ms_prices in the executable; 0 here.
std::int32_t Shopping::GetPrice(std::uint32_t key, std::int32_t level) const {
    const std::int32_t index = FindItem(key);
    if (index < 0) {
        return 0;
    }
    const float multiplier = kPriceMultipliers[static_cast<std::size_t>(level & 3)];
    const double product = static_cast<double>(prices_[static_cast<std::size_t>(index)].price) * multiplier;
    return static_cast<std::int32_t>(static_cast<float>(product));
}

std::int32_t Shopping::GetExtraInfo(std::uint32_t key, std::int32_t index) const {
    const std::int32_t item = FindItem(key);
    if (item < 0) {
        return 0;
    }
    if (index == 0) {
        return prices_[static_cast<std::size_t>(item)].extra1;
    }
    if (index == 1) {
        return prices_[static_cast<std::size_t>(item)].extra2;
    }
    return 0;
}

std::string Shopping::GetNameTag(std::uint32_t key) const {
    const std::int32_t item = FindItem(key);
    return item < 0 ? std::string{} : prices_[static_cast<std::size_t>(item)].nameTag;
}

bool Shopping::HasPlayerBought(std::uint32_t key) const {
    const std::int32_t index = GetItemIndex(key);
    return index >= 0 && hasBought_[static_cast<std::size_t>(index)];
}

void Shopping::SetPlayerHasBought(std::uint32_t key) {
    const std::int32_t index = GetItemIndex(key);
    if (index >= 0) {
        hasBought_[static_cast<std::size_t>(index)] = true;
    }
}

// 0x49BDD0 (ADD_PRICE_MODIFIER): an existing key gets the new price, a new one is appended;
// the loaded price of the key changes too. The executable appends past 20 modifiers.
void Shopping::AddPriceModifier(std::uint32_t key, std::int32_t price) {
    std::int32_t i = 0;
    while (i < numPriceModifiers_ && priceModifiers_[static_cast<std::size_t>(i)].key != key) {
        ++i;
    }
    if (i < numPriceModifiers_) {
        priceModifiers_[static_cast<std::size_t>(i)].price = price;
    } else if (numPriceModifiers_ < kPriceModifiers) {
        priceModifiers_[static_cast<std::size_t>(numPriceModifiers_++)] = {key, price};
    }
    const std::int32_t item = FindItem(key);
    if (item >= 0) {
        prices_[static_cast<std::size_t>(item)].price = price;
    }
}

// 0x49ACD0 (0x156AC70, REMOVE_PRICE_MODIFIER): the last modifier moves into the removed one's
// slot; the loaded price stays.
void Shopping::RemovePriceModifier(std::uint32_t key) {
    for (std::int32_t i = 0; i < numPriceModifiers_; ++i) {
        if (priceModifiers_[static_cast<std::size_t>(i)].key == key) {
            --numPriceModifiers_;
            priceModifiers_[static_cast<std::size_t>(i)] = priceModifiers_[static_cast<std::size_t>(numPriceModifiers_)];
            return;
        }
    }
}

// 0x49BE70: fat, respect, sexy, health, stamina, calories; respect and sexy count tenfold.
void Shopping::IncrementStat(std::int32_t index, std::int32_t change, const ModifyStatFn& modifyStat) const {
    if (index < 0 || index > 5 || !modifyStat) {
        return;
    }
    constexpr std::uint16_t ids[6] = {0x15, 0x42, 0x50, 0x14F, 0x16, 0xF5};
    const std::uint16_t stat = ids[index];
    if (stat == 0x42 || stat == 0x50) {
        change *= 10;
    }
    modifyStat(stat, static_cast<float>(change));
}

// 0x49BEF0
void Shopping::UpdateStats(std::int32_t index, bool increment, const ModifyStatFn& modifyStat) const {
    for (const StatModifier& modifier : ModifiersAt(index)) {
        IncrementStat(modifier.stat, increment ? modifier.change : -modifier.change, modifyStat);
    }
}

// ms_statModifiers[index]; index -1 (a key not in ms_keys) reads the four bytes before the
// array, the last four flags of ms_bHasBought (0xA974CC), as the executable does.
std::array<Shopping::StatModifier, 2> Shopping::ModifiersAt(std::int32_t index) const {
    if (index >= 0 && index < kItems) {
        return statModifiers_[static_cast<std::size_t>(index)];
    }
    const auto flag = [&](int i) { return static_cast<std::int8_t>(hasBought_[static_cast<std::size_t>(kItems - 4 + i)]); };
    return {StatModifier{flag(0), flag(1)}, StatModifier{flag(2), flag(3)}};
}

// 0x49BF70
void Shopping::Buy(std::uint32_t key, std::int32_t level, ShoppingPlayer& player) {
    const std::int32_t item = FindItem(key);
    const std::int32_t index = item < 0 ? -1 : GetItemIndex(prices_[static_cast<std::size_t>(item)].key);
    const PedClothesDesc* oldClothes = clothesStored_ ? &storedClothes_ : player.clothes;
    const std::int32_t price = GetPrice(key, level);
    if (player.money) {
        *player.money -= price;
    }
    const ModifyStatFn none = [](std::uint16_t, float) {};
    const ModifyStatFn& stat = player.modifyStat ? player.modifyStat : none;
    const auto modifiers = ModifiersAt(index);
    IncrementStat(modifiers[0].stat, modifiers[0].change, stat);
    IncrementStat(modifiers[1].stat, modifiers[1].change, stat);
    const float fPrice = static_cast<float>(price);
    stat(0x3E, fPrice); // total shopping budget
    if (index >= 0) {
        hasBought_[static_cast<std::size_t>(index)] = true;
    }
    const ItemPrice empty{};
    const ItemPrice& info = item < 0 ? empty : prices_[static_cast<std::size_t>(item)];
    const auto replaceClothes = [&](std::uint16_t budgetStat) {
        stat(budgetStat, fPrice);
        const std::int32_t part = info.extra2;
        if (oldClothes && part >= 0 && part < kClothesTextureCount) {
            const std::uint32_t oldKey = oldClothes->textureKeys[static_cast<std::size_t>(part)];
            if (oldKey != 0) {
                UpdateStats(GetItemIndex(oldKey), false, stat);
            }
        }
        if (player.clothes && part >= 0 && part <= 18) {
            player.clothes->SetTextureAndModel(key, static_cast<std::uint32_t>(info.extra1), part);
        }
    };
    switch (priceSectionLoaded_) {
    case kPriceCarMods:
        stat(0x37, fPrice);
        if (player.carModBought) {
            player.carModBought(key);
        }
        break;
    case kPricePaintjobs:
        stat(0x37, fPrice);
        break;
    case kPriceClothes: {
        replaceClothes(0x0E);
        const std::int32_t dependency = GetTextureDependency(info.extra2);
        if (dependency == 0 || dependency == 3 || dependency == 1 || dependency == 7 || dependency == 8) {
            if (player.clearWantedAndParole) {
                player.clearWantedAndParole();
            }
        }
        break;
    }
    case kPriceHaircuts:
        replaceClothes(0x1F);
        if (player.clearWantedAndParole) {
            player.clearWantedAndParole();
        }
        break;
    case kPriceTattoos:
        stat(0x1E, fPrice);
        // A part outside 0..18 ("-" reads as -1) writes beside the texture keys in the
        // executable; shopping.dat has none, and it is skipped here.
        if (player.clothes && info.extra1 >= 0 && info.extra1 <= 18) {
            player.clothes->SetTextureAndModel(key, 0u, info.extra1);
        }
        break;
    case kPriceGifts:
        if (player.giveWeapon) {
            player.giveWeapon(14, 0); // flowers
        }
        break;
    case kPriceFood:
        stat(200, 1.0f); // meals eaten
        stat(0x14, fPrice);
        break;
    case kPriceWeapons:
        stat(0x0D, fPrice);
        if (key == 0x30) {
            if (player.setArmour) {
                player.setArmour(static_cast<float>(player.maxArmour));
            }
        } else {
            if (player.giveWeapon) {
                player.giveWeapon(static_cast<std::int32_t>(key), info.extra1);
            }
            if (player.setCurrentWeaponSlot) {
                player.setCurrentWeaponSlot(static_cast<std::int32_t>(key));
            }
        }
        break;
    default:
        break;
    }
}

void Shopping::StoreClothesState(const PedClothesDesc& clothes) {
    storedClothes_ = clothes;
    clothesStored_ = true;
}

void Shopping::RestoreClothesState(PedClothesDesc& clothes) {
    clothes = storedClothes_;
    clothesStored_ = false;
}

std::vector<std::uint8_t> Shopping::Save() const {
    std::vector<std::uint8_t> out;
    const auto put32 = [&](std::uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        }
    };
    put32(static_cast<std::uint32_t>(numPriceModifiers_));
    for (std::int32_t i = 0; i < numPriceModifiers_; ++i) {
        put32(priceModifiers_[static_cast<std::size_t>(i)].key);
        put32(static_cast<std::uint32_t>(priceModifiers_[static_cast<std::size_t>(i)].price));
    }
    put32(numBuyableItems_);
    for (std::uint32_t i = 0; i < numBuyableItems_; ++i) {
        out.push_back(hasBought_[i] ? 1 : 0);
    }
    return out;
}

std::size_t Shopping::Load(const std::uint8_t* data, std::size_t size) {
    std::size_t at = 0;
    const auto get32 = [&](std::uint32_t& value) {
        if (at + 4 > size) {
            return false;
        }
        value = static_cast<std::uint32_t>(data[at]) | static_cast<std::uint32_t>(data[at + 1]) << 8 |
                static_cast<std::uint32_t>(data[at + 2]) << 16 | static_cast<std::uint32_t>(data[at + 3]) << 24;
        at += 4;
        return true;
    };
    std::uint32_t count = 0;
    if (!get32(count) || count > kPriceModifiers) {
        return 0;
    }
    numPriceModifiers_ = static_cast<std::int32_t>(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t key = 0, price = 0;
        if (!get32(key) || !get32(price)) {
            return 0;
        }
        priceModifiers_[i] = {key, static_cast<std::int32_t>(price)};
    }
    std::uint32_t buyable = 0;
    if (!get32(buyable) || buyable > kItems || at + buyable > size) {
        return 0;
    }
    numBuyableItems_ = buyable;
    for (std::uint32_t i = 0; i < buyable; ++i) {
        hasBought_[i] = data[at + i] != 0;
    }
    return at + buyable;
}

}
