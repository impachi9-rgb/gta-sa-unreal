// CMenuSystem of gta_sa.exe 1.0 US, read from the disassembly; gta-reversed MenuSystem.cpp is a
// name map (its InsertMenu, CalcNonEmptyRows and Process differ from the executable: see
// docs/notes/shops.ru.md).
#include "MenuSystem.h"

#include "Font.h"
#include "FrontendMenu.h"
#include "GxtText.h"
#include "UiDraw.h"

#include <algorithm>
#include <string>
#include <vector>

namespace sa {
namespace {

// CHudColours indices DisplayStandardMenu reads (HudColour 0xBAB22C + 4 * index).
constexpr int kHudGreen = 1;      // 0xBAB230
constexpr int kHudLightBlue = 3;  // 0xBAB238
constexpr int kHudDarkGrey = 8;   // 0xBAB24C
constexpr int kHudNightBlue = 12; // 0xBAB25C

// _ftol into the 16-bit registers the display keeps its running offsets in.
std::uint16_t Ftol16(float value) {
    return static_cast<std::uint16_t>(static_cast<std::int32_t>(value));
}

}

bool MenuSystem::RowUsable(const ScriptMenu& m, int row) const {
    if (row < 0 || row >= ScriptMenu::kRows) {
        return false;
    }
    return m.rowSelectable[row] && !m.rowTitles[0][row].empty();
}

// 0x5822D0
void MenuSystem::Initialise() {
    for (std::uint8_t i = 0; i < kMenus; ++i) {
        if (menuInUse_[i]) {
            SwitchOffMenu(i);
        }
    }
    currentMenuInUse_ = 0;
}

// 0x582300. The executable allocates the menu with operator new and leaves the parts the type
// does not set as they were; here they start zeroed.
std::uint8_t MenuSystem::CreateNewMenu(std::uint8_t type, const std::string& title, float x, float y, float width,
                                       std::uint8_t columns, bool interactive, bool background,
                                       std::int8_t alignment) {
    const std::uint8_t id = numMenusInUse_;
    ScriptMenu& m = menu(id);
    m = ScriptMenu{};
    menuInUse_[id & 1] = true;
    m.type = type;
    if (type == 0) {
        m.numRows = 0;
        m.numColumns = std::min<std::uint8_t>(columns, 4);
        m.selectedRow = 0;
        m.interactive = interactive;
        m.dpadInput = true;
        m.x = x;
        m.y = y;
        m.background = background;
        m.title = title;
        m.acceptedRow = kUndefined;
        ActivateItems(id, {true, true, true, true, true, true, true, true, true, true, true, true});
        for (int c = 0; c < ScriptMenu::kColumns; ++c) {
            m.columnWidth[c] = width;
            m.columnAlignment[c] = alignment;
            m.headerAlignment[c] = -1;
            m.columnHeaders[c].clear();
            for (int r = 0; r < ScriptMenu::kRows; ++r) {
                m.rowTitles[c][r].clear();
                m.rowAlreadyBought[r] = 0;
            }
        }
    } else if (type == 1) {
        m.columnWidth[0] = width;
        m.background = background;
        m.interactive = interactive;
        m.dpadInput = true;
        m.numColumns = columns > 7 ? 8 : columns;
        m.x = x;
        m.y = y;
        m.acceptedRow = kUndefined;
        m.selectedRow = 0;
        m.numRows = static_cast<std::uint8_t>(m.numColumns * m.numColumns);
        if (fillGridWithCarColours) {
            fillGridWithCarColours(m);
        }
    }
    ++numMenusInUse_;
    return id;
}

// 0x580750
void MenuSystem::SwitchOffMenu(std::uint8_t id) {
    if (!InUse(id)) {
        return;
    }
    menus_[id] = ScriptMenu{};
    menuInUse_[id] = false;
    --numMenusInUse_;
    currentMenuInUse_ = 0;
    for (int i = 0; i < kMenus; ++i) {
        if (menuInUse_[i]) {
            currentMenuInUse_ = static_cast<std::int8_t>(i);
            break;
        }
    }
}

// 0x581990
void MenuSystem::ActivateItems(std::uint8_t id, const std::array<bool, 12>& rows) {
    ScriptMenu& m = menu(id);
    m.rowSelectable = rows;
    while (!RowUsable(m, m.selectedRow) && m.selectedRow < m.numRows) {
        ++m.selectedRow;
    }
    if (m.selectedRow >= m.numRows) {
        m.selectedRow = 0;
        while (!RowUsable(m, m.selectedRow) && m.selectedRow < m.numRows) {
            ++m.selectedRow;
        }
    }
    if (m.selectedRow >= m.numRows) {
        m.selectedRow = 0;
    }
}

// 0x581B30: the same walk as ActivateItems after one row changed.
void MenuSystem::ActivateOneItem(std::uint8_t id, std::uint8_t row, bool enable) {
    ScriptMenu& m = menu(id);
    if (row < ScriptMenu::kRows) {
        m.rowSelectable[row] = enable;
    }
    while (!RowUsable(m, m.selectedRow) && m.selectedRow < m.numRows) {
        ++m.selectedRow;
    }
    if (m.selectedRow >= m.numRows) {
        m.selectedRow = 0;
        while (!RowUsable(m, m.selectedRow) && m.selectedRow < m.numRows) {
            ++m.selectedRow;
        }
    }
    if (m.selectedRow >= m.numRows) {
        m.selectedRow = 0;
    }
}

// 0x581C10
void MenuSystem::HighlightOneItem(std::uint8_t id, std::uint8_t row, bool bought) {
    ScriptMenu& m = menu(id);
    if (row < ScriptMenu::kRows) {
        m.rowAlreadyBought[row] = bought;
        m.rowSelectable[row] = true;
    }
}

// The row count both inserters leave (0x582026, 0x581DCF): one past the last row of column 0
// that has a title, empty rows before it included.
void MenuSystem::CalcNonEmptyRows(ScriptMenu& m) {
    m.numRows = 0;
    std::uint8_t sinceLast = 0;
    for (int r = 0; r < ScriptMenu::kRows; ++r) {
        ++sinceLast;
        if (!m.rowTitles[0][r].empty()) {
            m.numRows = static_cast<std::uint8_t>(m.numRows + sinceLast);
            sinceLast = 0;
        }
    }
}

// 0x581E00. Only this column's numbers go back to -1 (0x581FED); the row count is computed for
// column 0 only.
void MenuSystem::InsertMenu(std::uint8_t id, std::uint8_t column, const std::string& header,
                            const std::array<std::string, 12>& rows) {
    ScriptMenu& m = menu(id);
    const int c = column & 3;
    m.columnHeaders[c] = header;
    for (int r = 0; r < ScriptMenu::kRows; ++r) {
        m.rowTitles[c][r] = rows[r];
        m.numberInRow[c][r] = -1;
        m.secondNumberInRow[c][r] = -1;
    }
    if (column == 0) {
        CalcNonEmptyRows(m);
    }
}

// 0x581D70: the row count is recomputed whatever the column.
void MenuSystem::InsertOneMenuItemWithNumber(std::uint8_t id, std::uint8_t column, std::uint8_t row,
                                             const std::string& text, std::int32_t number1, std::int32_t number2) {
    ScriptMenu& m = menu(id);
    if (column < ScriptMenu::kColumns && row < ScriptMenu::kRows) {
        m.rowTitles[column][row] = text;
        m.numberInRow[column][row] = number1;
        m.secondNumberInRow[column][row] = number2;
    }
    CalcNonEmptyRows(m);
}

// 0x582080
void MenuSystem::SetColumnOrientation(std::uint8_t id, std::uint8_t column, std::uint8_t orientation) {
    menu(id).columnAlignment[column & 3] = static_cast<std::int8_t>(orientation);
}

// 0x582050: FILD of the 16-bit width.
void MenuSystem::SetColumnWidth(std::uint8_t id, std::uint8_t column, std::uint16_t width) {
    menu(id).columnWidth[column & 3] = static_cast<float>(width);
}

// 0x5807C0
std::int8_t MenuSystem::CheckForAccept(std::uint8_t id) const {
    return InUse(id) ? menus_[id].acceptedRow : kUndefined;
}

// 0x5807E0
std::int8_t MenuSystem::CheckForSelected(std::uint8_t id) const {
    return InUse(id) ? menus_[id].selectedRow : kUndefined;
}

// 0x5822B0
std::uint8_t MenuSystem::GetCarColourFromGrid(std::uint8_t id, std::uint8_t index) const {
    return menus_[id & 1].usedCarColours[index & 63];
}

bool MenuSystem::AnaloguePadUp(std::int16_t y) {
    const bool result = y < -15 && padUpOld_ >= -5;
    padUpOld_ = y;
    return result;
}

bool MenuSystem::AnaloguePadDown(std::int16_t y) {
    const bool result = y > 15 && padDownOld_ <= 5;
    padDownOld_ = y;
    return result;
}

bool MenuSystem::AnaloguePadLeft(std::int16_t x) {
    const bool result = x < -15 && padLeftOld_ >= -5;
    padLeftOld_ = x;
    return result;
}

bool MenuSystem::AnaloguePadRight(std::int16_t x) {
    const bool result = x > 15 && padRightOld_ <= 5;
    padRightOld_ = x;
    return result;
}

// 0x5825D0
void MenuSystem::Input(std::uint8_t id, const MenuPadInput& pad) {
    if (menu(id).type == 0) {
        InputStandardMenu(id, pad);
    } else if (menu(id).type == 1) {
        InputGridMenu(id, pad);
    }
}

// 0x580800
void MenuSystem::InputStandardMenu(std::uint8_t id, const MenuPadInput& pad) {
    if (currentMenuInUse_ < 0) {
        currentMenuInUse_ = 1;
    }
    while (!menuInUse_[currentMenuInUse_ & 1] && currentMenuInUse_ >= 1) {
        --currentMenuInUse_;
    }
    if (currentMenuInUse_ > 1) {
        currentMenuInUse_ = 0;
    }
    // 0x5808A0: the walk up past the second menu reads the byte after MenuInUse (the current
    // menu index itself); with two menus it stops at index 2 at the latest.
    while (currentMenuInUse_ <= 1 && !menuInUse_[currentMenuInUse_]) {
        ++currentMenuInUse_;
    }
    if (pad.trianglePressed && !pad.paused && sound) {
        sound(MenuSound::Back);
    }
    ScriptMenu& m = menu(id);
    if (pad.crossPressed || (pad.paused && pad.enterPressed)) {
        if (!pad.paused && sound) {
            sound(MenuSound::Select);
        }
        if (m.selectedRow >= 0 && m.selectedRow < ScriptMenu::kRows && m.rowSelectable[m.selectedRow]) {
            m.acceptedRow = m.selectedRow;
        }
    }
    if (m.acceptedRow != m.selectedRow) {
        m.acceptedRow = kUndefined;
    }
    if (m.numRows <= 1) {
        return;
    }
    // GetAnaloguePadUp is asked first; the d-pad and keyboard are not asked when it answers.
    if (AnaloguePadUp(pad.leftStickY) || (m.dpadInput && pad.dpadUpPressed) || (pad.paused && pad.upKeyPressed)) {
        if (sound) {
            sound(MenuSound::Highlight);
        }
        do {
            --m.selectedRow;
        } while (!RowUsable(m, m.selectedRow) && m.selectedRow > -1);
    }
    if (AnaloguePadDown(pad.leftStickY) || (m.dpadInput && pad.dpadDownPressed) || (pad.paused && pad.downKeyPressed)) {
        if (sound) {
            sound(MenuSound::Highlight);
        }
        ++m.selectedRow;
        while (!RowUsable(m, m.selectedRow) && m.selectedRow < m.numRows) {
            ++m.selectedRow;
        }
    }
    if (m.selectedRow < 0) {
        m.selectedRow = static_cast<std::int8_t>(m.numRows);
        do {
            --m.selectedRow;
        } while (!RowUsable(m, m.selectedRow) && m.selectedRow > -1);
    }
    if (m.selectedRow >= m.numRows) {
        m.selectedRow = 0;
        while (!RowUsable(m, m.selectedRow) && m.selectedRow < m.numRows) {
            ++m.selectedRow;
        }
    }
}

// 0x580BD0 (gta-reversed's reading; car colour grids of the mod garages).
void MenuSystem::InputGridMenu(std::uint8_t id, const MenuPadInput& pad) {
    ScriptMenu& m = menu(id);
    if (pad.crossPressed || (pad.paused && pad.enterPressed)) {
        if (m.selectedRow >= 0 && m.selectedRow < ScriptMenu::kRows && m.rowSelectable[m.selectedRow]) {
            m.acceptedRow = m.selectedRow;
        }
    }
    if (m.acceptedRow != m.selectedRow) {
        m.acceptedRow = kUndefined;
    }
    if (AnaloguePadUp(pad.leftStickY) || (m.dpadInput && pad.dpadUpPressed)) {
        if (m.selectedRow >= m.numColumns) {
            m.selectedRow = static_cast<std::int8_t>(m.selectedRow - m.numColumns);
        }
    }
    if (AnaloguePadDown(pad.leftStickY) || (m.dpadInput && pad.dpadDownPressed)) {
        if (m.selectedRow < m.numRows - m.numColumns) {
            m.selectedRow = static_cast<std::int8_t>(m.selectedRow + m.numColumns);
        }
    }
    if (AnaloguePadLeft(pad.leftStickX) || (m.dpadInput && pad.dpadLeftPressed)) {
        if (m.selectedRow > 0) {
            --m.selectedRow;
        }
    }
    if (AnaloguePadRight(pad.leftStickX) || (m.dpadInput && pad.dpadRightPressed)) {
        if (m.selectedRow < m.numRows - 1) {
            ++m.selectedRow;
        }
    }
}

// 0x582630 with id -99: the other menu faded, then the current one bright.
MenuDrawList MenuSystem::Display() const {
    MenuDrawList out;
    for (int i = 0; i < kMenus; ++i) {
        if (i != currentMenuInUse_ && menuInUse_[i]) {
            if (menus_[i].type == 0) {
                DisplayStandardMenu(static_cast<std::uint8_t>(i), false, out);
            } else if (menus_[i].type == 1) {
                DisplayGridMenu(static_cast<std::uint8_t>(i), false, out);
            }
        }
    }
    if (currentMenuInUse_ >= 0 && currentMenuInUse_ < kMenus && menuInUse_[currentMenuInUse_]) {
        const std::uint8_t current = static_cast<std::uint8_t>(currentMenuInUse_);
        if (menus_[current].type == 0) {
            DisplayStandardMenu(current, true, out);
        } else if (menus_[current].type == 1) {
            DisplayGridMenu(current, true, out);
        }
    }
    return out;
}

// 0x5826E7: the current menu reads the pad when it is interactive.
void MenuSystem::InputCurrent(const MenuPadInput& pad) {
    if (currentMenuInUse_ >= 0 && currentMenuInUse_ < kMenus && menuInUse_[currentMenuInUse_] &&
        menus_[currentMenuInUse_].interactive) {
        Input(static_cast<std::uint8_t>(currentMenuInUse_), pad);
    }
}

// 0x580E00. Offsets between columns and rows are kept in 16-bit integers (_ftol), as there.
void MenuSystem::DisplayStandardMenu(std::uint8_t id, bool bright, MenuDrawList& out) const {
    const ScriptMenu& m = menus_[id & 1];
    const float sx = static_cast<float>(screenWidth) * (1.0f / 640.0f);
    const float sy = static_cast<float>(screenHeight) * (1.0f / 448.0f);
    const std::uint8_t fade = bright ? 0 : 120;
    std::uint16_t rowY = Ftol16(sy * 20.0f);
    if (m.background) {
        std::uint16_t width = 0;
        std::uint8_t height = 50;
        for (int c = 0; c < m.numColumns; ++c) {
            width = Ftol16(static_cast<float>(width) + m.columnWidth[c]);
            if (!m.columnHeaders[c].empty()) {
                height = 70;
                rowY = Ftol16(sy * 40.0f);
            }
        }
        out.window = true;
        out.windowRect.left = m.x;
        out.windowRect.top = m.y;
        out.windowRect.right = sx * 20.0f + static_cast<float>(width) + m.x;
        out.windowRect.bottom = static_cast<float>(height) * sy + sy * 16.0f * static_cast<float>(m.numRows) + m.y;
        out.windowRect.a = 190;
        out.windowTitle = m.title;
        out.windowFade = fade;
    }
    out.fontScaleX = sx * 0.52f;
    out.fontScaleY = sy;
    const auto columnX = [&](int c, std::int8_t alignment) {
        std::uint16_t offset = 0;
        for (int i = 0; i < c; ++i) {
            offset = Ftol16(static_cast<float>(offset) + m.columnWidth[i]);
        }
        const float base = sx * 10.0f;
        if (alignment == 0) {
            return m.columnWidth[c] * 0.5f + base + m.x + static_cast<float>(offset);
        }
        if (alignment == 2) {
            return base + m.columnWidth[c] + m.x + static_cast<float>(offset);
        }
        return base + m.x + static_cast<float>(offset);
    };
    for (int c = 0; c < m.numColumns; ++c) {
        if (m.columnHeaders[c].empty()) {
            continue;
        }
        std::int8_t alignment = m.headerAlignment[c];
        if (alignment < 0) {
            alignment = m.columnAlignment[c];
        }
        MenuText text;
        text.key = m.columnHeaders[c];
        // 0x58106A: the x follows the header's own orientation, the y is fixed.
        text.x = columnX(c, alignment);
        text.y = sy * 20.0f + m.y;
        text.alignment = alignment;
        text.fade = fade;
        out.texts.push_back(text);
    }
    for (int r = 0; r < m.numRows && r < ScriptMenu::kRows; ++r) {
        for (int c = 0; c < m.numColumns; ++c) {
            if (m.rowTitles[c][r].empty()) {
                continue;
            }
            int colour;
            if (!m.interactive) {
                colour = m.rowAlreadyBought[r] ? kHudGreen : (m.rowSelectable[r] ? kHudLightBlue : kHudNightBlue);
            } else if (r == m.selectedRow && m.rowSelectable[r]) {
                colour = kHudLightBlue;
            } else if (m.rowAlreadyBought[r]) {
                colour = kHudGreen;
            } else {
                colour = m.rowSelectable[r] ? kHudNightBlue : kHudDarkGrey;
            }
            MenuText text;
            text.key = m.rowTitles[c][r];
            text.number1 = m.numberInRow[c][r];
            text.number2 = m.secondNumberInRow[c][r];
            text.alignment = m.columnAlignment[c];
            text.x = columnX(c, m.columnAlignment[c]);
            text.y = static_cast<float>(rowY) + m.y;
            text.hudColour = colour;
            text.fade = fade;
            text.maxWidth = m.columnWidth[c];
            out.texts.push_back(text);
        }
        rowY = Ftol16(static_cast<float>(rowY) + sy * 16.0f);
    }
}

// 0x5816E0 (gta-reversed's reading): a square of numColumns x numColumns colour cells, the
// selected one framed in (225, 225, 225).
void MenuSystem::DisplayGridMenu(std::uint8_t id, bool bright, MenuDrawList& out) const {
    const ScriptMenu& m = menus_[id & 1];
    const float sx = static_cast<float>(screenWidth) * (1.0f / 640.0f);
    const float sy = static_cast<float>(screenHeight) * (1.0f / 448.0f);
    const float cell = m.columnWidth[0];
    const float side = static_cast<float>(m.numColumns) * cell;
    if (m.background) {
        out.window = true;
        out.windowRect = {m.x, m.y, side + m.x, side + m.y, 0, 0, 0, 190};
        out.windowFade = bright ? 0 : 120;
    }
    int index = 0;
    for (int c = 0; c < m.numColumns; ++c) {
        for (int r = 0; r < m.numColumns; ++r) {
            const float left = static_cast<float>(r) * cell + m.x;
            const float top = static_cast<float>(c) * cell + m.y;
            if (index == m.selectedRow) {
                out.rects.push_back({left, top, (static_cast<float>(r) + 1.0f) * cell + m.x,
                                     (static_cast<float>(c) + 1.0f) * cell + m.y, 225, 225, 225, 255});
            }
            MenuRect colour{left + sx * 3.0f, top + sy * 3.0f, left + cell - sx * 3.0f, top + cell - sy * 3.0f,
                            0, 0, 0, 255};
            colour.carColour = GetCarColourFromGrid(id, static_cast<std::uint8_t>(index));
            out.rects.push_back(colour);
            ++index;
        }
    }
}

}

namespace sa {

// CMessages::InsertNumberInString (0x69DE90): each "~1~" in turn takes the next number as
// "%d", the first two from the menu row and -1 after them.
static std::vector<ui::GxtChar> InsertNumbers(const ui::GxtChar* text, std::int32_t first, std::int32_t second) {
    std::vector<ui::GxtChar> out;
    int used = 0;
    for (; text && *text;) {
        if (text[0] == '~' && text[1] == '1' && text[2] == '~') {
            const std::int32_t number = used == 0 ? first : (used == 1 ? second : -1);
            ++used;
            for (const char ch : std::to_string(number)) {
                out.push_back(static_cast<ui::GxtChar>(ch));
            }
            text += 3;
        } else {
            out.push_back(*text++);
        }
    }
    out.push_back(0);
    return out;
}

void DrawScriptMenus(ui::DrawList& list, ui::Font& font, const ui::GxtText& text, const ui::Screen& screen,
                     const MenuDrawList& menus,
                     const std::function<void(int, std::uint8_t&, std::uint8_t&, std::uint8_t&)>& carColour) {
    if (menus.window) {
        const MenuRect& r = menus.windowRect;
        // CRect's memory order (left, bottom, right, top): bottom is the larger y here.
        ui::DrawMenuWindow(list, font, text, screen, {r.left, r.bottom, r.right, r.top},
                           menus.windowTitle.empty() ? nullptr : menus.windowTitle.c_str(), {0, 0, 0, 190});
    }
    for (const MenuRect& r : menus.rects) {
        ui::Rgba colour{r.r, r.g, r.b, r.a};
        if (r.carColour >= 0 && carColour) {
            carColour(r.carColour, colour.r, colour.g, colour.b);
        }
        list.Rectangle({r.left, r.top, r.right, r.bottom}, colour);
    }
    font.SetFontStyle(ui::FontStyle::Subtitles);
    font.SetDropShadowPosition(2);
    font.SetDropColor({0, 0, 0, 255});
    for (const MenuText& item : menus.texts) {
        ui::Rgba colour;
        if (item.hudColour < 0) {
            const std::uint8_t grey = static_cast<std::uint8_t>(225 - item.fade);
            colour = {grey, grey, grey, 255};
        } else {
            colour = ui::HudRgb(static_cast<ui::HudColour>(item.hudColour));
            colour.r = static_cast<std::uint8_t>(colour.r - item.fade);
            colour.g = static_cast<std::uint8_t>(colour.g - item.fade);
            colour.b = static_cast<std::uint8_t>(colour.b - item.fade);
            colour.a = 255;
        }
        font.SetColor(colour);
        font.SetOrientation(static_cast<ui::FontAlign>(item.alignment == 1 ? 1 : (item.alignment == 2 ? 2 : 0)));
        float scaleX = 0.52f;
        font.SetScale(screen.StretchX(scaleX), menus.fontScaleY);
        const std::vector<ui::GxtChar> line = InsertNumbers(text.Get(item.key.c_str()), item.number1, item.number2);
        if (item.maxWidth > 0.0f) {
            // 0x5811C0: narrower by 0.05 until the row fits its column.
            while (font.GetStringWidth(line.data(), true) > item.maxWidth && scaleX > 0.05f) {
                scaleX -= 0.05f;
                font.SetScale(screen.StretchX(scaleX), menus.fontScaleY);
            }
        }
        font.PrintString(list, item.x, item.y, line.data());
    }
}

}
