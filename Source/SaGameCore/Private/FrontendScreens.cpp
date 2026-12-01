// The front end's menu screens: aScreens (0x8CE008) of gta_sa.exe 1.0 US, 44 screens of 0xE2 bytes,
// read from the player's executable (docs/adr/0134-exe-tables-at-runtime.ru.md).
#include "FrontendMenu.h"

#include "ExeTablesInternal.h"

#include <cstring>

namespace sa::ui {
namespace {

std::array<MenuScreen, 44> gScreens{}; // per-process: read once by exe_tables::LoadFrontendScreens

constexpr std::uint32_t kScreens = 0x8CE008;
constexpr std::uint32_t kScreenSize = 0xE2;
constexpr std::uint32_t kItemSize = 0x12;

// A char[8] field as the exe stores it; false when it is not a terminated printable string.
void ReadName(ExeReader& reader, std::uint32_t at, char (&name)[8]) {
    const std::string text = reader.String(at, 8);
    std::memset(name, 0, sizeof(name));
    std::memcpy(name, text.data(), text.size());
}

}

const std::array<MenuScreen, 44>& DefaultMenuScreens() { return gScreens; }

}

namespace sa::exe_tables {

bool LoadFrontendScreens(ExeReader& reader) {
    std::array<ui::MenuScreen, 44> screens{};
    for (std::uint32_t s = 0; s < screens.size(); ++s) {
        // tMenuScreen: title[8], parent, startEntry, then 12 tMenuScreenItem of 0x12 bytes: action,
        // name[8], type, target, a pad byte, x, y (uint16), align, a pad byte.
        const std::uint32_t at = ui::kScreens + ui::kScreenSize * s;
        ui::MenuScreen& screen = screens[s];
        ui::ReadName(reader, at, screen.title);
        screen.parent = reader.I8(at + 8);
        screen.startEntry = reader.I8(at + 9);
        for (std::uint32_t i = 0; i < screen.items.size(); ++i) {
            const std::uint32_t item = at + 10 + ui::kItemSize * i;
            ui::MenuScreenItem& m = screen.items[i];
            m.action = reader.I8(item);
            ui::ReadName(reader, item + 1, m.name);
            m.type = reader.I8(item + 9);
            m.target = reader.I8(item + 10);
            m.x = reader.U16(item + 12);
            m.y = reader.U16(item + 14);
            m.align = reader.I8(item + 16);
        }
    }
    if (!reader.Ok()) {
        return false;
    }
    ui::gScreens = screens;
    return true;
}

}
