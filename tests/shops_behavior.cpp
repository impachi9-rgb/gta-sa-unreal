// CShopping and CMenuSystem (docs/notes/shops.ru.md): behaviour on small hand-written data, and,
// with the player's shopping.dat and a fixture of tools/prepare_shops_oracle.py, the executable's
// own results case by case.
#include "MenuSystem.h"
#include "ScriptVm.h"
#include "ScriptWorld.h"
#include "Shopping.h"
#include "Stats.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        ++failures;
        if (failures < 40 || std::getenv("SA_SHOPS_ALL")) {
            std::printf("FAIL: %s\n", what.c_str());
        }
    }
}

const char* kData = R"(section prices
	section Clothes
		#name nametag model type stats price
		vest	CLO_V	vest	0	respect 1	sexy 0	10
		hoodie	CLO_H	hoodyb	0	respect 2	sexy -1	55
	end
	section Food
		burger	FOOD1	fat 3	calories 5	2
		salad	FOOD2	-  0	health 4	7
	end
	section Weapons
		colt45	AMMU1	30	respect 0	sexy 0	200
		armour	ARMOUR	0	respect 0	sexy 0	100
	end
end
section shops
	section shop1
		type Clothes
		item vest
		# a comment
		item hoodie
	end
	section food1
		type food
		item burger
		item salad
	end
end
)";

void ShoppingBehaviour() {
    sa::Shopping shopping;
    shopping.SetData(kData);
    shopping.modelIndex = [](std::string_view name) { return name == "burger" ? 2000 : (name == "salad" ? 2001 : -1); };
    shopping.Init();
    Check(shopping.NumBuyableItems() == 6, "six buyable items");
    Check(shopping.Modifiers(0)[0].stat == 1 && shopping.Modifiers(0)[0].change == 1, "vest: respect +1");
    Check(shopping.Modifiers(3)[0].stat == -1 && shopping.Modifiers(3)[1].stat == 3, "salad: '-' then health");
    shopping.LoadShop("SHOP1");
    Check(shopping.PriceSectionLoaded() == sa::kPriceClothes, "shop1 loads Clothes");
    Check(shopping.NumPrices() == 2 && shopping.NumItemsInShop() == 2, "two prices, two items (comment skipped)");
    const std::uint32_t vest = shopping.ShopItem(0);
    Check(shopping.GetPrice(vest, 0) == 10 && shopping.GetPrice(vest, 3) == 12, "price x1.2 in Las Venturas");
    Check(shopping.GetNameTag(vest) == "CLO_V", "name tag");
    shopping.LoadShop("shop1");
    Check(shopping.NumItemsInShop() == 2, "the same shop again (case-insensitive) is not reloaded");
    shopping.AddPriceModifier(vest, 3);
    Check(shopping.GetPrice(vest, 0) == 3, "a price modifier changes the loaded price");
    shopping.AddPriceModifier(vest, 4);
    Check(shopping.NumPriceModifiers() == 1 && shopping.GetPrice(vest, 0) == 4, "the same key is updated");

    std::int32_t money = 100;
    sa::PedClothesDesc clothes;
    std::vector<std::pair<std::uint16_t, float>> stats;
    bool parole = false;
    sa::ShoppingPlayer player;
    player.money = &money;
    player.clothes = &clothes;
    player.modifyStat = [&](std::uint16_t id, float value) { stats.emplace_back(id, value); };
    player.clearWantedAndParole = [&] { parole = true; };
    shopping.Buy(vest, 0, player);
    Check(money == 96, "money paid");
    Check(clothes.textureKeys[0] == vest, "torso texture set");
    Check(parole, "torso clothes: wanted cleared, parole");
    Check(stats.size() == 4 && stats[0].first == 0x42 && stats[0].second == 10.0f, "respect counts tenfold");
    Check(shopping.HasPlayerBought(vest), "bought");
    shopping.LoadShop("bought");
    Check(shopping.NumItemsInShop() == 1 && shopping.ShopItem(0) == vest, "the 'bought' shop lists it");

    shopping.LoadShop("food1");
    stats.clear();
    shopping.Buy(2000, 0, player);
    Check(stats.size() == 5 && stats[3].first == 200 && stats[4].first == 0x14, "food: meals eaten and food budget");

    const std::vector<std::uint8_t> saved = shopping.Save();
    sa::Shopping loaded;
    loaded.SetData(kData);
    loaded.Init();
    Check(loaded.Load(saved.data(), saved.size()) == saved.size(), "the SHOPPING block reads back whole");
    Check(loaded.Save() == saved, "and writes the same bytes");
}

void MenuBehaviour() {
    sa::MenuSystem menus;
    const std::uint8_t id = menus.CreateNewMenu(0, "TITLE", 10, 20, 100, 2, true, true, 1);
    Check(id == 0 && menus.InUse(0) && menus.NumMenusInUse() == 1, "a menu is created");
    menus.InsertMenu(id, 0, "", {"A", "", "C", "", "", "", "", "", "", "", "", ""});
    Check(menus.Menu(id).numRows == 3, "the row count runs to the last titled row");
    sa::MenuPadInput pad;
    pad.dpadDownPressed = true;
    menus.InputStandardMenu(id, pad);
    Check(menus.CheckForSelected(id) == 2, "down skips the empty row");
    menus.InputStandardMenu(id, pad);
    Check(menus.CheckForSelected(id) == 0, "and wraps to the first");
    pad = {};
    pad.crossPressed = true;
    menus.InputStandardMenu(id, pad);
    Check(menus.CheckForAccept(id) == 0, "cross accepts the selected row");
    menus.SwitchOffMenu(id);
    Check(menus.CheckForAccept(id) == sa::MenuSystem::kUndefined, "a deleted menu answers -99");
}

void CommandBehaviour() {
    // SET_MENU_COLUMN with DUMMY rows through the VM's command table.
    Check(sa::scm::ScriptVm::IsPorted(0x08D4) && sa::scm::ScriptVm::IsPorted(0x0790) &&
              sa::scm::ScriptVm::IsPorted(0x03D8),
          "menu, shop and save commands are registered");
}

// The comparison with the executable.
struct Fixture {
    std::map<std::string, std::int32_t> models;
    std::map<std::uint32_t, bool> validMods;
};

std::vector<std::string> Split(const std::string& line) {
    std::vector<std::string> words;
    std::istringstream in(line);
    std::string word;
    while (in >> word) {
        words.push_back(word);
    }
    return words;
}

std::string Dash(const std::string& word) { return word == "-" ? std::string{} : word; }

std::uint32_t U(const std::string& word) { return static_cast<std::uint32_t>(std::stoul(word)); }
std::int32_t S(const std::string& word) { return static_cast<std::int32_t>(std::stol(word)); }

std::string Hex(const std::uint8_t* bytes, std::size_t size) {
    std::string out;
    char buffer[4];
    for (std::size_t i = 0; i < size; ++i) {
        std::snprintf(buffer, sizeof buffer, "%02x", bytes[i]);
        out += buffer;
    }
    return out;
}

std::string MenuState(const sa::MenuSystem& menus, int m) {
    if (!menus.InUse(static_cast<std::uint8_t>(m))) {
        return "menu " + std::to_string(m) + " off";
    }
    const sa::ScriptMenu& menu = menus.Menu(static_cast<std::uint8_t>(m));
    std::uint8_t selectable[12], bought[12], align[8];
    for (int r = 0; r < 12; ++r) {
        selectable[r] = menu.rowSelectable[r] ? 1 : 0;
        bought[r] = menu.rowAlreadyBought[r];
    }
    for (int c = 0; c < 4; ++c) {
        align[c] = static_cast<std::uint8_t>(menu.columnAlignment[c]);
        align[4 + c] = static_cast<std::uint8_t>(menu.headerAlignment[c]);
    }
    std::string out = "menu " + std::to_string(m) + " " + std::to_string(menu.numRows) + " " +
                      std::to_string(menu.numColumns) + " " + std::to_string(menu.selectedRow) + " " +
                      std::to_string(menu.acceptedRow) + " " + Hex(selectable, 12) + " " + Hex(bought, 12) + " " +
                      Hex(align, 8);
    char buffer[16];
    for (int c = 0; c < 4; ++c) {
        std::snprintf(buffer, sizeof buffer, " %08x", std::bit_cast<std::uint32_t>(menu.columnWidth[c]));
        out += buffer;
    }
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 12; ++r) {
            if (!menu.rowTitles[c][r].empty()) {
                out += " " + std::to_string(c) + "." + std::to_string(r) + "=" + menu.rowTitles[c][r] + ":" +
                       std::to_string(menu.numberInRow[c][r]) + ":" + std::to_string(menu.secondNumberInRow[c][r]);
            }
        }
    }
    return out;
}

void Compare(const std::string& dataPath, const std::string& fixturePath) {
    std::ifstream dataFile(dataPath, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(dataFile)), std::istreambuf_iterator<char>());
    std::ifstream in(fixturePath);
    Check(static_cast<bool>(in) && !data.empty(), "fixture and shopping.dat open");
    Fixture fixture;
    sa::Shopping shopping;
    shopping.SetData(data);
    shopping.modelIndex = [&](std::string_view name) {
        const auto it = fixture.models.find(std::string(name));
        Check(it != fixture.models.end(), "model name the executable asked for: " + std::string(name));
        return it == fixture.models.end() ? -1 : it->second;
    };
    shopping.isValidModForPlayerVehicle = [&](std::uint32_t key) {
        const auto it = fixture.validMods.find(key);
        return it != fixture.validMods.end() && it->second;
    };
    std::vector<std::string> pending; // lines of a case the port produces and compares in order
    std::string line;
    std::uint32_t lineNumber = 0;
    sa::MenuSystem menus;
    std::vector<std::string> events;
    menus.sound = [&](sa::MenuSound sound) { events.push_back("sound " + std::to_string(static_cast<int>(sound))); };
    std::size_t compared = 0;
    // Buy state carried between "buy", "bought" and "events".
    std::int32_t money = 0;
    sa::PedClothesDesc clothes;
    std::uint32_t armourBits = 0;
    std::string lastCommand;
    std::int32_t itemIndex = 0;
    const auto expect = [&](const std::string& actual, const std::string& expected) {
        ++compared;
        Check(actual == expected, "line " + std::to_string(lineNumber) + " (after " + lastCommand + ")\n  port: " +
                                      actual + "\n  exe:  " + expected);
    };
    while (std::getline(in, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::vector<std::string> w = Split(line);
        if (w.empty()) {
            continue;
        }
        const std::string& kind = w[0];
        if (kind == "model") {
            fixture.models[w[1]] = S(w[2]);
        } else if (kind == "validmod") {
            fixture.validMods[U(w[1])] = w[2] == "1";
        } else if (kind == "stats") {
            shopping.Init();
            expect("stats " + std::to_string(shopping.NumBuyableItems()), line);
        } else if (kind == "item") {
            const std::int32_t index = itemIndex++; // the items follow "stats" in order
            const auto& m = shopping.Modifiers(index);
            expect("item " + std::to_string(shopping.Key(index)) + " " + std::to_string(m[0].stat) + " " +
                       std::to_string(m[0].change) + " " + std::to_string(m[1].stat) + " " + std::to_string(m[1].change),
                   line);
        } else if (kind == "case" || kind == "mcase") {
            lastCommand = line;
            if (kind == "mcase") {
                menus = sa::MenuSystem{};
                menus.sound = [&](sa::MenuSound sound) {
                    events.push_back("sound " + std::to_string(static_cast<int>(sound)));
                };
            }
        } else if (kind == "op") {
            lastCommand = line;
            const std::string& op = w[1];
            if (op == "addmod") {
                shopping.AddPriceModifier(U(w[2]), S(w[3]));
            } else if (op == "removemod") {
                shopping.RemovePriceModifier(U(w[2]));
            } else if (op == "shop") {
                shopping.LoadShop(w[2]);
            } else if (op == "prices") {
                shopping.LoadPrices(w[2]);
            } else if (op == "init") {
                shopping.Init();
            } else if (op == "create") {
                const auto f = [](const std::string& hex) {
                    const std::uint32_t le = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
                    const std::uint32_t bits = (le >> 24) | ((le >> 8) & 0xFF00u) | ((le << 8) & 0xFF0000u) | (le << 24);
                    return std::bit_cast<float>(bits);
                };
                const std::uint8_t id = menus.CreateNewMenu(0, Dash(w[3]), f(w[4]), f(w[5]), f(w[6]),
                    static_cast<std::uint8_t>(S(w[7])), S(w[8]) != 0, S(w[9]) != 0, static_cast<std::int8_t>(S(w[10])));
                Check(id == static_cast<std::uint8_t>(S(w[2])), "menu id at line " + std::to_string(lineNumber));
            } else if (op == "insert") {
                std::array<std::string, 12> rows;
                for (int r = 0; r < 12; ++r) {
                    rows[static_cast<std::size_t>(r)] = Dash(w[static_cast<std::size_t>(5 + r)]);
                }
                menus.InsertMenu(static_cast<std::uint8_t>(S(w[2])), static_cast<std::uint8_t>(S(w[3])), Dash(w[4]), rows);
            } else if (op == "number") {
                menus.InsertOneMenuItemWithNumber(static_cast<std::uint8_t>(S(w[2])), static_cast<std::uint8_t>(S(w[3])),
                    static_cast<std::uint8_t>(S(w[4])), Dash(w[5]), S(w[6]), S(w[7]));
            } else if (op == "activate") {
                std::array<bool, 12> rows{};
                for (int r = 0; r < 12; ++r) {
                    rows[static_cast<std::size_t>(r)] = w[3][static_cast<std::size_t>(r)] == '1';
                }
                menus.ActivateItems(static_cast<std::uint8_t>(S(w[2])), rows);
            } else if (op == "activateone") {
                menus.ActivateOneItem(static_cast<std::uint8_t>(S(w[2])), static_cast<std::uint8_t>(S(w[3])), S(w[4]) != 0);
            } else if (op == "highlight") {
                menus.HighlightOneItem(static_cast<std::uint8_t>(S(w[2])), static_cast<std::uint8_t>(S(w[3])), S(w[4]) != 0);
            } else if (op == "setactive") {
                menus.SetActiveMenuItem(static_cast<std::uint8_t>(S(w[2])), static_cast<std::int8_t>(S(w[3])));
            } else if (op == "orientation") {
                menus.SetColumnOrientation(static_cast<std::uint8_t>(S(w[2])), static_cast<std::uint8_t>(S(w[3])),
                                           static_cast<std::uint8_t>(S(w[4])));
            } else if (op == "width") {
                menus.SetColumnWidth(static_cast<std::uint8_t>(S(w[2])), static_cast<std::uint8_t>(S(w[3])),
                                     static_cast<std::uint16_t>(S(w[4])));
            } else if (op == "input") {
                sa::MenuPadInput pad;
                pad.leftStickX = static_cast<std::int16_t>(S(w[3]));
                pad.leftStickY = static_cast<std::int16_t>(S(w[4]));
                pad.dpadUpPressed = S(w[5]) == 1;
                pad.dpadDownPressed = S(w[6]) == 1;
                pad.trianglePressed = S(w[7]) == 1;
                pad.crossPressed = S(w[8]) == 1;
                pad.paused = S(w[9]) != 0;
                pad.enterPressed = S(w[10]) == 1;
                pad.upKeyPressed = S(w[11]) == 1;
                pad.downKeyPressed = S(w[12]) == 1;
                events.clear();
                menus.InputStandardMenu(static_cast<std::uint8_t>(S(w[2])), pad);
            } else if (op == "off") {
                menus.SwitchOffMenu(static_cast<std::uint8_t>(S(w[2])));
            }
        } else if (kind == "state") {
            expect("state " + std::to_string(shopping.PriceSectionLoaded()) + " " + std::to_string(shopping.NumPrices()) +
                       " " + std::to_string(shopping.NumPriceModifiers()) + " " +
                       std::to_string(shopping.NumItemsInShop()) + " " +
                       (shopping.ShopLoaded().empty() ? "-" : shopping.ShopLoaded()),
                   line);
            pending.clear();
            for (std::int32_t i = 0; i < shopping.NumPrices(); ++i) {
                const auto& p = shopping.Price(i);
                pending.push_back("price " + std::to_string(p.key) + " " + std::to_string(p.price) + " " +
                                  std::to_string(p.extra1) + " " + std::to_string(p.extra2) + " " +
                                  (p.nameTag.empty() ? "-" : p.nameTag));
            }
            std::string contents = "contents";
            for (std::int32_t i = 0; i < shopping.NumItemsInShop(); ++i) {
                contents += " " + std::to_string(shopping.ShopItem(i));
            }
            pending.push_back(contents);
            std::reverse(pending.begin(), pending.end());
        } else if (kind == "price" || kind == "contents") {
            std::string expected = line;
            while (!expected.empty() && expected.back() == ' ') {
                expected.pop_back();
            }
            expect(pending.empty() ? "<nothing>" : pending.back(), expected);
            if (!pending.empty()) {
                pending.pop_back();
            }
        } else if (kind == "getprice") {
            std::string actual = "getprice " + w[1];
            for (int level = 0; level < 4; ++level) {
                actual += " " + std::to_string(shopping.GetPrice(U(w[1]), level));
            }
            expect(actual, line);
        } else if (kind == "buy") {
            lastCommand = line;
            const std::uint32_t key = U(w[1]);
            const std::int32_t level = S(w[2]);
            money = S(w[3]);
            const std::uint8_t maxArmour = static_cast<std::uint8_t>(S(w[4]));
            const bool store = w[5] == "1";
            const auto fill = [&](std::size_t at) {
                sa::PedClothesDesc desc;
                for (std::size_t i = 0; i < 10; ++i) desc.modelKeys[i] = U(w[at + i]);
                for (std::size_t i = 0; i < 18; ++i) desc.textureKeys[i] = U(w[at + 10 + i]);
                desc.fatStat = std::bit_cast<float>(U(w[at + 28]));
                desc.muscleStat = std::bit_cast<float>(U(w[at + 29]));
                return desc;
            };
            clothes = fill(6);
            if (store) {
                shopping.StoreClothesState(clothes);
                clothes = fill(37);
            }
            events.clear();
            armourBits = 0;
            sa::ShoppingPlayer player;
            player.money = &money;
            player.clothes = &clothes;
            player.maxArmour = maxArmour;
            player.modifyStat = [&](std::uint16_t id, float value) {
                char buffer[32];
                std::snprintf(buffer, sizeof buffer, "stat %u %08x", id, std::bit_cast<std::uint32_t>(value));
                events.push_back(buffer);
            };
            player.clearWantedAndParole = [&] { events.push_back("parole"); };
            player.giveWeapon = [&](std::int32_t type, std::int32_t ammo) {
                events.push_back("give " + std::to_string(static_cast<std::uint32_t>(type)) + " " +
                                 std::to_string(static_cast<std::uint32_t>(ammo)));
            };
            player.setCurrentWeaponSlot = [&](std::int32_t type) { events.push_back("current " + std::to_string(type)); };
            player.setArmour = [&](float value) { armourBits = std::bit_cast<std::uint32_t>(value); };
            player.carModBought = [&](std::uint32_t) { events.push_back("carmod"); };
            shopping.Buy(key, level, player);
            if (store) {
                // The fixture restores after the comparison lines.
            }
            pending.clear();
            char buffer[16];
            std::snprintf(buffer, sizeof buffer, "%08x", armourBits);
            std::string bought = "bought " + std::to_string(money) + " " + buffer;
            for (auto k : clothes.modelKeys) bought += " " + std::to_string(k);
            for (auto k : clothes.textureKeys) bought += " " + std::to_string(k);
            bought += " " + std::to_string(std::bit_cast<std::uint32_t>(clothes.fatStat));
            bought += " " + std::to_string(std::bit_cast<std::uint32_t>(clothes.muscleStat));
            pending.push_back(bought);
            if (store) {
                sa::PedClothesDesc restored;
                shopping.RestoreClothesState(restored);
            }
        } else if (kind == "bought") {
            expect(pending.empty() ? "<nothing>" : pending.back(), line);
            pending.clear();
        } else if (kind == "events") {
            std::string actual = "events ";
            for (std::size_t i = 0; i < events.size(); ++i) {
                actual += (i ? ";" : "") + events[i];
            }
            std::string expected = line;
            if (expected == "events") {
                expected = "events ";
            }
            expect(actual, expected);
        } else if (kind == "hasbought") {
            std::string flags;
            char buffer[4];
            sa::Shopping copy = shopping;
            const std::vector<std::uint8_t> block = copy.Save();
            const std::size_t skip = 4 + 8 * static_cast<std::size_t>(copy.NumPriceModifiers()) + 4;
            for (std::size_t i = skip; i < block.size(); ++i) {
                std::snprintf(buffer, sizeof buffer, "%02x", block[i]);
                flags += buffer;
            }
            expect("hasbought " + flags, line);
        } else if (kind == "global") {
            const auto u8 = [](std::int8_t v) { return std::to_string(static_cast<std::uint8_t>(v)); };
            expect("global " + std::to_string(menus.CurrentMenuInUse()) + " " + std::to_string(menus.NumMenusInUse()) +
                       " " + u8(menus.CheckForAccept(0)) + " " + u8(menus.CheckForAccept(1)) + " " +
                       u8(menus.CheckForSelected(0)) + " " + u8(menus.CheckForSelected(1)),
                   line);
        } else if (kind == "menu") {
            expect(MenuState(menus, S(w[1])), line);
        }
    }
    std::printf("%zu lines compared with the executable\n", compared);
}

}

int main(int argc, char** argv) {
    ShoppingBehaviour();
    MenuBehaviour();
    CommandBehaviour();
    if (argc >= 3) {
        Compare(argv[1], argv[2]);
    }
    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("shops: all checks passed\n");
    return 0;
}
