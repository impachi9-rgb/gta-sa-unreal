#pragma once

// CShopping of gta_sa.exe 1.0 US: shopping.dat, the loaded shop and price section, buying
// (money, stats, clothes, weapons, food) and the SHOPPING block of a save.
// docs/notes/shops.ru.md.
#include "Clothes.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

// ePriceSection, the order of ms_sectionNames (0x8A61D8).
enum PriceSection : std::int32_t {
    kPriceNone = 0, kPriceCarMods, kPricePaintjobs, kPriceFurniture, kPriceClothes, kPriceHaircuts,
    kPriceTattoos, kPriceGifts, kPriceFood, kPriceWeapons, kPriceProperty,
};

// What Buy changes outside CShopping: the player of CWorld::PlayerInMultiplayer... index 0.
struct ShoppingPlayer {
    std::int32_t* money{};          // CPlayerInfo::m_nMoney
    std::function<void(std::uint16_t, float)> modifyStat;   // CStats::ModifyStat
    PedClothesDesc* clothes{};      // CPlayerPedData::m_pPedClothesDesc
    std::uint8_t maxArmour{100};    // CPlayerInfo::m_nMaxArmour
    std::function<void(float)> setArmour;                    // CPed::m_fArmour
    std::function<void(std::int32_t, std::int32_t)> giveWeapon; // CPed::GiveWeapon(type, ammo, false)
    std::function<void(std::int32_t)> setCurrentWeaponSlot;  // CPed::SetCurrentWeapon(GetWeaponSlot)
    std::function<void()> clearWantedAndParole;              // CWanted::ClearWantedLevelAndGoOnParole
    // 0x49B0E0 after a car mod: AddVehicleUpgrade and the repairs; not ported in the core.
    std::function<void(std::uint32_t)> carModBought;
};

class SA_CORE_API Shopping {
public:
    static constexpr int kItems = 0x230;          // ms_keys, ms_bHasBought, ms_statModifiers
    static constexpr int kPrices = 300;           // ms_prices, ms_shopContents
    static constexpr int kPriceModifiers = 20;

    struct ItemPrice {                            // 0x18 bytes
        std::uint32_t key{};
        std::int32_t price{};
        std::int32_t extra1{}, extra2{};          // ammo; clothes model key and part; tattoo part and key
        std::string nameTag;                      // 8 characters
    };
    struct StatModifier {
        std::int8_t stat{-1};                     // GetChangingStatIndex: fat respect sexy health stamina calories
        std::int8_t change{};
    };

    // shopping.dat; CModelInfo::GetModelInfo by name for the car mod and furniture keys (-1 when
    // unknown); IsValidModForVehicle (0x49B010) for car mod shops.
    void SetData(std::string text) { data_ = std::move(text); }
    std::function<std::int32_t(std::string_view)> modelIndex;
    std::function<bool(std::uint32_t)> isValidModForPlayerVehicle;
    // The animation block of the section name is streamed in by LoadPrices (CAnimManager); the
    // host may load it here.
    std::function<void(std::string_view)> requestSectionAnimations;

    void Init();                                  // 0x49C290
    void ShutdownForRestart();                    // 0x49B640
    void LoadStats();                             // 0x49B6A0
    void LoadPrices(std::string_view section);    // 0x49B8D0
    void LoadShop(std::string_view section);      // 0x49BBE0
    void RemoveLoadedPrices() { priceSectionLoaded_ = kPriceNone; } // 0x49AC90
    void RemoveLoadedShop() { shopLoaded_.clear(); RemoveLoadedPrices(); } // 0x49AE30
    std::uint32_t GetKey(std::string_view name, std::int32_t section) const; // 0x49AB30 (0x1561A10)

    std::int32_t FindItem(std::uint32_t key) const;      // 0x49AD20: index in the prices, -1
    std::int32_t GetItemIndex(std::uint32_t key) const;  // 0x49AB10: index in ms_keys, -1
    // 0x49AD50: price * gPriceMultipliers[CTheZones::m_CurrLevel], truncated.
    std::int32_t GetPrice(std::uint32_t key, std::int32_t level) const;
    std::int32_t GetExtraInfo(std::uint32_t key, std::int32_t index) const; // 0x49ADE0
    std::string GetNameTag(std::uint32_t key) const;     // 0x49ADA0
    bool HasPlayerBought(std::uint32_t key) const;       // 0x49B5E0
    void SetPlayerHasBought(std::uint32_t key);          // 0x49B610
    void AddPriceModifier(std::uint32_t key, std::int32_t price);  // 0x49BDD0 (ADD_PRICE_MODIFIER)
    void RemovePriceModifier(std::uint32_t key);                   // 0x49ACD0 (REMOVE_PRICE_MODIFIER)

    // 0x49BF70 for the player in `player`; `level` as for GetPrice.
    void Buy(std::uint32_t key, std::int32_t level, ShoppingPlayer& player);
    using ModifyStatFn = std::function<void(std::uint16_t, float)>;
    void IncrementStat(std::int32_t index, std::int32_t change, const ModifyStatFn& modifyStat) const; // 0x49BE70
    void UpdateStats(std::int32_t index, bool increment, const ModifyStatFn& modifyStat) const;       // 0x49BEF0

    void StoreClothesState(const PedClothesDesc& clothes);   // 0x49B200
    void RestoreClothesState(PedClothesDesc& clothes);       // 0x49B240 (0x1565320)

    // CShopping::Save (0x5D3DE0) / Load (0x5D3E40): the block's bytes after its BLOCK mark.
    std::vector<std::uint8_t> Save() const;
    // Returns the bytes the block took, 0 when the data is short.
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    std::int32_t PriceSectionLoaded() const { return priceSectionLoaded_; }
    const std::string& ShopLoaded() const { return shopLoaded_; }
    std::int32_t NumItemsInShop() const { return numItemsInShop_; }
    std::uint32_t ShopItem(std::int32_t index) const;   // ms_shopContents[index]
    std::int32_t NumPrices() const { return numPrices_; }
    const ItemPrice& Price(std::int32_t index) const { return prices_[static_cast<std::size_t>(index)]; }
    std::uint32_t NumBuyableItems() const { return numBuyableItems_; }
    std::uint32_t Key(std::int32_t index) const { return keys_[static_cast<std::size_t>(index)]; }
    const std::array<StatModifier, 2>& Modifiers(std::int32_t index) const {
        return statModifiers_[static_cast<std::size_t>(index)];
    }
    bool ClothesStored() const { return clothesStored_; }
    std::int32_t NumPriceModifiers() const { return numPriceModifiers_; }

private:
    std::array<StatModifier, 2> ModifiersAt(std::int32_t index) const;

    std::string data_;
    std::array<std::uint32_t, kItems> keys_{};             // 0xA97D90
    std::array<bool, kItems> hasBought_{};                 // 0xA972A0
    std::array<std::array<StatModifier, 2>, kItems> statModifiers_{}; // 0xA974D0
    struct PriceModifier { std::uint32_t key{}; std::int32_t price{}; };
    std::array<PriceModifier, kPriceModifiers> priceModifiers_{};      // 0xA98650
    std::array<ItemPrice, kPrices> prices_{};              // 0xA986F0
    std::uint32_t numBuyableItems_{};                      // 0xA9A310
    std::array<std::uint32_t, kPrices> shopContents_{};    // 0xA9A318
    std::int32_t priceSectionLoaded_{};                    // 0xA9A7C8
    std::int32_t numPrices_{};                             // 0xA9A7CC
    std::int32_t numPriceModifiers_{};                     // 0xA9A7D0
    std::string shopLoaded_;                               // 0xA9A7D8, 24 bytes
    std::int32_t numItemsInShop_{};                        // 0xA9A7F0
    bool clothesStored_{};                                 // gClothesHaveBeenStored 0xA97298
    PedClothesDesc storedClothes_{};                       // gStoredClothesState 0xA9A810
};

// gPriceMultipliers (0x8A6204) by CTheZones::m_CurrLevel: countryside, LS, SF, LV.
inline constexpr std::array<float, 4> kPriceMultipliers{1.0f, 1.0f, 1.0f, 1.2f};

}
