// The commands of shops, script menus, save points and float stats: parameters in the order of
// gta_sa.exe 1.0 US, the work in ScriptShops (CMenuSystem, CShopping, the frontend's save
// menu). docs/notes/shops.ru.md.
#include "ScriptCommandHelpers.h"

#include "Stats.h"
#include "WeaponInfo.h"

#include <cstring>
#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// The "DUMMY" text label stands for an empty one in the menu commands (0x47551D).
std::string MenuLabel(ScriptVm& vm, RunningScript& s) {
    std::string label = Label(vm, s);
    std::string lower = label;
    for (char& c : lower) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return lower == "dummy" ? std::string{} : label;
}

// A 16-byte text label (LOAD_PRICES, LOAD_SHOP read 0x10 bytes).
std::string Label16(ScriptVm& vm, RunningScript& s) {
    char text[16]{};
    vm.ReadTextLabelFromScript(s, text, 16);
    return std::string(text, strnlen(text, 16));
}

// strncpy(var, text, 8) into a text label variable.
void StoreText8(ScriptVm& vm, RunningScript& s, const std::string& text) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    if (char* bytes = vm.VarBytes(var, 8)) {
        char buffer[8]{};
        std::memcpy(buffer, text.data(), std::min<std::size_t>(text.size(), 8));
        std::memcpy(bytes, buffer, 8);
    }
}

ScriptShops& Shops(ScriptVm& vm) { return *vm.world.shops; }
MenuSystem& Menus(ScriptVm& vm) { return vm.world.shops->menus; }

// CREATE_MENU's scale: RsGlobal.maximumWidth * (1/640) and maximumHeight * (1/448), each
// rounded to single precision (0x475546).
float ScaleX(ScriptVm& vm) { return static_cast<float>(Menus(vm).screenWidth) * (1.0f / 640.0f); }
float ScaleY(ScriptVm& vm) { return static_cast<float>(Menus(vm).screenHeight) * (1.0f / 448.0f); }

// 0x03D8 ACTIVATE_SAVE_MENU (case 0x48542C).
CMD(ActivateSaveMenu) {
    Shops(vm).ActivateSaveMenu();
    return R::Continue;
}

// 0x03D9 HAS_SAVE_GAME_FINISHED (case 0x48548A).
CMD(HasSaveGameFinished) {
    vm.UpdateCompareFlag(s, Shops(vm).HasSaveGameFinished());
    return R::Continue;
}

// 0x0624 INCREMENT_FLOAT_STAT, 0x0626 DECREMENT_FLOAT_STAT stat value (C2, cases 0x49209D and
// 0x492105): the stat is the low 16 bits; the "stat increased/decreased" line follows.
// 0x0A1F INCREMENT_FLOAT_STAT_NO_MESSAGE (0x47BC8F) has no line.
CMD(ChangeFloatStat) {
    vm.CollectParameters(s, 2);
    const std::uint16_t stat = static_cast<std::uint16_t>(I(vm, 0));
    const float value = F(vm, 1);
    if (sa::Stats* stats = Shops(vm).PlayerStats()) {
        if (command == 0x0626) {
            stats->DecrementStat(stat, value);
        } else {
            stats->IncrementStat(stat, value);
        }
    }
    if (command != 0x0A1F) {
        vm.world.game->DisplayScriptStatUpdateMessage(command != 0x0626, I(vm, 0), value);
    }
    return R::Continue;
}

// 0x0653 GET_FLOAT_STAT stat -> value (C1 S1, case 0x494470).
CMD(GetFloatStat) {
    vm.CollectParameters(s, 1);
    const sa::Stats* stats = Shops(vm).PlayerStats();
    const float value = stats ? stats->GetStatValue(static_cast<std::uint16_t>(I(vm, 0))) : 0.0f;
    Store(vm, s, {Bits(value)});
    return R::Continue;
}

// 0x075D LOAD_PRICES section, 0x075E LOAD_SHOP section (16-byte labels, cases 0x46EB37 and 0x46EB59).
CMD(LoadPrices) {
    const std::string section = Label16(vm, s);
    if (command == 0x075D) {
        Shops(vm).shopping.LoadPrices(section);
    } else {
        Shops(vm).shopping.LoadShop(section);
    }
    return R::Continue;
}

// 0x075F GET_NUMBER_OF_ITEMS_IN_SHOP -> count (S1, case 0x46EB7B).
CMD(GetNumberOfItemsInShop) {
    Store(vm, s, {Shops(vm).shopping.NumItemsInShop()});
    return R::Continue;
}

// 0x0760 GET_ITEM_IN_SHOP index -> key (C1 S1, case 0x46EB97).
CMD(GetItemInShop) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {static_cast<std::int32_t>(Shops(vm).shopping.ShopItem(I(vm, 0)))});
    return R::Continue;
}

// 0x0761 GET_PRICE_OF_ITEM key -> price (C1 S1, case 0x46EBAF).
CMD(GetPriceOfItem) {
    vm.CollectParameters(s, 1);
    ScriptShops& shops = Shops(vm);
    Store(vm, s, {shops.shopping.GetPrice(static_cast<std::uint32_t>(I(vm, 0)), vm.world.game->GetCurrentLevel())});
    return R::Continue;
}

// 0x0781 GET_WEAPONTYPE_MODEL type -> model, 0x0782 GET_WEAPONTYPE_SLOT type -> slot (C1 S1,
// cases 0x46B960 and 0x46B992): CWeaponInfo::GetWeaponInfo(type, 1) +0x0C and +0x14.
CMD(GetWeaponTypeInfo) {
    vm.CollectParameters(s, 1);
    std::int32_t value = 0;
    const sa::WeaponInfoTable* weapons = Shops(vm).Weapons();
    if (const sa::WeaponInfo* info = weapons ? weapons->Get(I(vm, 0), 1) : nullptr) {
        value = command == 0x0781 ? info->modelId1 : info->slot;
    }
    Store(vm, s, {value});
    return R::Continue;
}

// 0x0783 GET_SHOPPING_EXTRA_INFO key index -> value (C2 S1, case 0x46B9C5).
CMD(GetShoppingExtraInfo) {
    vm.CollectParameters(s, 2);
    Store(vm, s, {Shops(vm).shopping.GetExtraInfo(static_cast<std::uint32_t>(I(vm, 0)), I(vm, 1))});
    return R::Continue;
}

// 0x0784 GIVE_PLAYER_CLOTHES player texture model part (C4, case 0x46B9F8):
// CPedClothesDesc::SetTextureAndModel with the keys (0x5A8050).
CMD(GivePlayerClothes) {
    vm.CollectParameters(s, 4);
    PedClothesDesc* clothes = Shops(vm).PlayerClothes(I(vm, 0));
    if (clothes && I(vm, 3) >= 0 && I(vm, 3) <= 18) {
        clothes->SetTextureAndModel(static_cast<std::uint32_t>(I(vm, 1)), static_cast<std::uint32_t>(I(vm, 2)), I(vm, 3));
    }
    return R::Continue;
}

// 0x078C GET_NAME_OF_ITEM key -> text label (C1 V, case 0x46BC30): strncpy of 8 characters.
CMD(GetNameOfItem) {
    vm.CollectParameters(s, 1);
    StoreText8(vm, s, Shops(vm).shopping.GetNameTag(static_cast<std::uint32_t>(I(vm, 0))));
    return R::Continue;
}

// 0x0790 BUY_ITEM key (C1, case 0x46BCC6).
CMD(BuyItem) {
    vm.CollectParameters(s, 1);
    ScriptShops& shops = Shops(vm);
    ShoppingPlayer player = shops.BuyingPlayer();
    // CTheZones::m_CurrLevel (0xBA6718) picks the price multiplier.
    shops.shopping.Buy(static_cast<std::uint32_t>(I(vm, 0)), vm.world.game->GetCurrentLevel(), player);
    return R::Continue;
}

// 0x0793 STORE_CLOTHES_STATE, 0x0794 RESTORE_CLOTHES_STATE (cases 0x46BD15, 0x46BD21): the
// player of CWorld::PlayerInFocus.
CMD(ClothesState) {
    ScriptShops& shops = Shops(vm);
    PedClothesDesc* clothes = shops.PlayerClothes(-1);
    if (!clothes) {
        shops.Unimplemented("Shops", "PlayerClothes");
        return R::Continue;
    }
    if (command == 0x0793) {
        shops.shopping.StoreClothesState(*clothes);
    } else {
        shops.shopping.RestoreClothesState(*clothes);
    }
    return R::Continue;
}

// 0x07B0 GET_LOADED_SHOP -> text label (V, case 0x46C364): the first 8 characters, upper case.
CMD(GetLoadedShop) {
    std::string name = Shops(vm).shopping.ShopLoaded().substr(0, 8);
    for (char& c : name) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    StoreText8(vm, s, name);
    return R::Continue;
}

// 0x08C8 ADD_PRICE_MODIFIER key price (C2, case 0x4753B0); 0x08C9 REMOVE_PRICE_MODIFIER key (C1).
CMD(AddPriceModifier) {
    vm.CollectParameters(s, 2);
    Shops(vm).shopping.AddPriceModifier(static_cast<std::uint32_t>(I(vm, 0)), I(vm, 1));
    return R::Continue;
}

CMD(RemovePriceModifier) {
    vm.CollectParameters(s, 1);
    Shops(vm).shopping.RemovePriceModifier(static_cast<std::uint32_t>(I(vm, 0)));
    return R::Continue;
}

// 0x08F7 GET_CLOTHES_ITEM player part -> texture model (C2 S2, case 0x47603F): the texture of
// the part and the model of the slot GetTextureDependency names.
CMD(GetClothesItem) {
    vm.CollectParameters(s, 2);
    const std::int32_t part = I(vm, 1);
    std::uint32_t texture = 0, model = 0;
    if (const PedClothesDesc* clothes = Shops(vm).PlayerClothes(I(vm, 0))) {
        const std::int32_t slot = GetTextureDependency(part);
        if (part >= 0 && part < static_cast<std::int32_t>(kClothesTextureCount)) {
            texture = clothes->textureKeys[static_cast<std::size_t>(part)];
        }
        if (slot >= 0 && slot < static_cast<std::int32_t>(kClothesModelCount)) {
            model = clothes->modelKeys[static_cast<std::size_t>(slot)];
        }
    }
    Store(vm, s, {static_cast<std::int32_t>(texture), static_cast<std::int32_t>(model)});
    return R::Continue;
}

// 0x0942 HAS_PLAYER_BOUGHT_ITEM key (C1, case 0x4773CB).
CMD(HasPlayerBoughtItem) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, Shops(vm).shopping.HasPlayerBought(static_cast<std::uint32_t>(I(vm, 0))));
    return R::Continue;
}

// 0x094B GET_NAME_OF_ENTRY_EXIT_CHAR_USED ped -> text label (C1 V, case 0x4775B3).
CMD(GetNameOfEntryExitCharUsed) {
    vm.CollectParameters(s, 1);
    const std::string name = Shops(vm).GetNameOfEntryExitCharUsed(I(vm, 0));
    StoreText8(vm, s, name);
    return R::Continue;
}

// 0x08D4 CREATE_MENU title x y width columns interactive background alignment -> menu
// (T C7 S1, case 0x475500).
CMD(CreateMenu) {
    const std::string title = MenuLabel(vm, s);
    vm.CollectParameters(s, 7);
    const float sx = ScaleX(vm);
    const float sy = ScaleY(vm);
    const float x = sx * F(vm, 0);
    const float y = F(vm, 1) * sy;
    const float width = F(vm, 2) * sx;
    const std::uint8_t id = Menus(vm).CreateNewMenu(0, title, x, y, width, static_cast<std::uint8_t>(I(vm, 3)),
        static_cast<std::uint8_t>(I(vm, 4)) != 0, static_cast<std::uint8_t>(I(vm, 5)) != 0,
        static_cast<std::int8_t>(I(vm, 6)));
    Store(vm, s, {id});
    return R::Continue;
}

// 0x08D6 SET_MENU_COLUMN_ORIENTATION menu column orientation (C3, case 0x4755D0).
CMD(SetMenuColumnOrientation) {
    vm.CollectParameters(s, 3);
    Menus(vm).SetColumnOrientation(static_cast<std::uint8_t>(I(vm, 0)), static_cast<std::uint8_t>(I(vm, 1)),
                                   static_cast<std::uint8_t>(I(vm, 2)));
    return R::Continue;
}

// 0x08D7 GET_MENU_ITEM_SELECTED, 0x08D8 GET_MENU_ITEM_ACCEPTED menu -> row (C1 S1): -99 when the
// menu is not in use. The whole parameter is the menu index here, as in the executable.
CMD(GetMenuItem) {
    vm.CollectParameters(s, 1);
    const std::uint8_t id = static_cast<std::uint8_t>(I(vm, 0));
    const std::int8_t row = command == 0x08D7 ? Menus(vm).CheckForSelected(id) : Menus(vm).CheckForAccept(id);
    Store(vm, s, {row});
    return R::Continue;
}

// 0x08D9 ACTIVATE_MENU_ITEM menu row on (C3, case 0x475661).
CMD(ActivateMenuItem) {
    vm.CollectParameters(s, 3);
    Menus(vm).ActivateOneItem(static_cast<std::uint8_t>(I(vm, 0)), static_cast<std::uint8_t>(I(vm, 1)),
                              static_cast<std::uint8_t>(I(vm, 2)) != 0);
    return R::Continue;
}

// 0x08DA DELETE_MENU menu (C1, case 0x475693).
CMD(DeleteMenu) {
    vm.CollectParameters(s, 1);
    Menus(vm).SwitchOffMenu(static_cast<std::uint8_t>(I(vm, 0)));
    return R::Continue;
}

// 0x08DB SET_MENU_COLUMN menu column header row0..row11 (C2 T x13, case 0x4756B4).
CMD(SetMenuColumn) {
    vm.CollectParameters(s, 2);
    const std::uint8_t id = static_cast<std::uint8_t>(I(vm, 0));
    const std::uint8_t column = static_cast<std::uint8_t>(I(vm, 1));
    const std::string header = MenuLabel(vm, s);
    std::array<std::string, 12> rows;
    for (std::string& row : rows) {
        row = MenuLabel(vm, s);
    }
    Menus(vm).InsertMenu(id, column, header, rows);
    return R::Continue;
}

// 0x08EE SET_MENU_ITEM_WITH_NUMBER menu column row text number (C3 T C1), 0x08EF
// SET_MENU_ITEM_WITH_2_NUMBERS ... number number (C3 T C2), case 0x475DE4.
CMD(SetMenuItemWithNumber) {
    vm.CollectParameters(s, 3);
    const std::int32_t id = I(vm, 0), column = I(vm, 1), row = I(vm, 2);
    const std::string text = Label(vm, s);
    std::int32_t second = -1;
    if (command == 0x08EE) {
        vm.CollectParameters(s, 1);
    } else {
        vm.CollectParameters(s, 2);
        second = I(vm, 1);
    }
    Menus(vm).InsertOneMenuItemWithNumber(static_cast<std::uint8_t>(id), static_cast<std::uint8_t>(column),
                                          static_cast<std::uint8_t>(row), text, I(vm, 0), second);
    return R::Continue;
}

// 0x090E SET_ACTIVE_MENU_ITEM menu row (C2, case 0x476659).
CMD(SetActiveMenuItem) {
    vm.CollectParameters(s, 2);
    Menus(vm).SetActiveMenuItem(static_cast<std::uint8_t>(I(vm, 0)), static_cast<std::int8_t>(I(vm, 1)));
    return R::Continue;
}

// 0x09DB SET_MENU_COLUMN_WIDTH menu column width (C3, case 0x47AD10): the width in 640-wide
// units, FILD W * (1/640) FIMUL width in single precision, _ftol to 16 bits.
CMD(SetMenuColumnWidth) {
    vm.CollectParameters(s, 3);
    const float scaled = ScaleX(vm) * static_cast<float>(static_cast<std::uint16_t>(I(vm, 2)));
    Menus(vm).SetColumnWidth(static_cast<std::uint8_t>(I(vm, 0)), static_cast<std::uint8_t>(I(vm, 1)),
                             static_cast<std::uint16_t>(static_cast<std::int32_t>(scaled)));
    return R::Continue;
}

// 0x0A23 HIGHLIGHT_MENU_ITEM menu row bought (C3, case 0x47BD82).
CMD(HighlightMenuItem) {
    vm.CollectParameters(s, 3);
    Menus(vm).HighlightOneItem(static_cast<std::uint8_t>(I(vm, 0)), static_cast<std::uint8_t>(I(vm, 1)),
                               static_cast<std::uint8_t>(I(vm, 2)) != 0);
    return R::Continue;
}

#undef CMD

}

void RegisterShopCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x03D8, ActivateSaveMenu}, {0x03D9, HasSaveGameFinished}, {0x0624, ChangeFloatStat},
        {0x0626, ChangeFloatStat}, {0x0A1F, ChangeFloatStat}, {0x0653, GetFloatStat}, {0x075D, LoadPrices},
        {0x075E, LoadPrices}, {0x075F, GetNumberOfItemsInShop}, {0x0760, GetItemInShop}, {0x0761, GetPriceOfItem},
        {0x0781, GetWeaponTypeInfo}, {0x0782, GetWeaponTypeInfo}, {0x0783, GetShoppingExtraInfo},
        {0x0784, GivePlayerClothes}, {0x078C, GetNameOfItem}, {0x0790, BuyItem}, {0x0793, ClothesState},
        {0x0794, ClothesState}, {0x07B0, GetLoadedShop}, {0x08C8, AddPriceModifier}, {0x08C9, RemovePriceModifier},
        {0x08F7, GetClothesItem}, {0x0942, HasPlayerBoughtItem}, {0x094B, GetNameOfEntryExitCharUsed},
        {0x08D4, CreateMenu}, {0x08D6, SetMenuColumnOrientation}, {0x08D7, GetMenuItem}, {0x08D8, GetMenuItem},
        {0x08D9, ActivateMenuItem}, {0x08DA, DeleteMenu}, {0x08DB, SetMenuColumn}, {0x08EE, SetMenuItemWithNumber},
        {0x08EF, SetMenuItemWithNumber}, {0x090E, SetActiveMenuItem}, {0x09DB, SetMenuColumnWidth},
        {0x0A23, HighlightMenuItem},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

// The neutral defaults: nothing happens; a save "finishes" at once.
void ScriptShops::ActivateSaveMenu() { Unimplemented("Shops", "ActivateSaveMenu"); }
bool ScriptShops::HasSaveGameFinished() {
    Unimplemented("Shops", "HasSaveGameFinished");
    return true;
}
PedClothesDesc* ScriptShops::PlayerClothes(int) {
    Unimplemented("Shops", "PlayerClothes");
    return nullptr;
}
ShoppingPlayer ScriptShops::BuyingPlayer() {
    Unimplemented("Shops", "BuyingPlayer");
    return {};
}
sa::Stats* ScriptShops::PlayerStats() {
    Unimplemented("Shops", "PlayerStats");
    return nullptr;
}
const sa::WeaponInfoTable* ScriptShops::Weapons() {
    Unimplemented("Shops", "Weapons");
    return nullptr;
}
std::string ScriptShops::GetNameOfEntryExitCharUsed(std::int32_t) {
    Unimplemented("Shops", "GetNameOfEntryExitCharUsed");
    return {};
}

}
