#pragma once

// CMenuSystem of gta_sa.exe 1.0 US: the two script menus of shops, garages and gyms (CREATE_MENU
// and the commands after it). State, input and the layout of what DisplayStandardMenu and
// DisplayGridMenu draw; the host draws the items with its font. docs/notes/shops.ru.md.
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sa::ui {
class DrawList;
class Font;
class GxtText;
struct Screen;
}

namespace sa {

// CMenuSystem::Menu (0x418 bytes). Text labels are GXT keys of up to 8 characters.
struct ScriptMenu {
    static constexpr int kColumns = 4;
    static constexpr int kRows = 12;
    std::array<std::uint8_t, 64> usedCarColours{};                    // +0x00
    std::uint8_t type{};                                              // +0x40: 0 standard, 1 grid
    std::array<std::array<std::string, kRows>, kColumns> rowTitles{}; // +0x41, char[4][12][10]
    std::array<std::array<std::int32_t, kRows>, kColumns> numberInRow{};       // +0x224
    std::array<std::array<std::int32_t, kRows>, kColumns> secondNumberInRow{}; // +0x2E4
    std::array<std::string, kColumns> columnHeaders{};                // +0x3A4
    std::string title;                                                // +0x3CC
    std::array<bool, kRows> rowSelectable{};                          // +0x3D6
    std::array<std::uint8_t, kRows> rowAlreadyBought{};               // +0x3E2
    std::array<std::int8_t, kColumns> columnAlignment{};              // +0x3EE (0 centre, 1 left, 2 right)
    std::array<std::int8_t, kColumns> headerAlignment{};              // +0x3F2 (-1: the column's)
    std::uint8_t numRows{};                                           // +0x3F6
    std::uint8_t numColumns{};                                        // +0x3F7
    bool interactive{};                                               // +0x3F8
    bool dpadInput{};                                                 // +0x3F9
    std::array<float, kColumns> columnWidth{};                        // +0x3FC (pixels)
    float x{}, y{};                                                   // +0x40C (pixels)
    bool background{};                                                // +0x414
    std::int8_t selectedRow{};                                        // +0x415
    std::int8_t acceptedRow{};                                        // +0x416
};

// What InputStandardMenu and InputGridMenu read from CPad 0 this frame.
struct MenuPadInput {
    bool trianglePressed{};   // ButtonTriangle went down (+0x1E, old +0x4E)
    bool crossPressed{};      // ButtonCross went down (+0x20, old +0x50)
    bool dpadUpPressed{}, dpadDownPressed{}, dpadLeftPressed{}, dpadRightPressed{};
    bool enterPressed{}, upKeyPressed{}, downKeyPressed{}; // keyboard keys that went down
    std::int16_t leftStickX{}, leftStickY{};               // NewState.LeftStickX/Y (0xB73458)
    bool paused{};            // CTimer::m_UserPause || m_CodePause
};

// One string DisplayStandardMenu prints. The host takes TheText.Get(key), inserts the numbers
// (CMessages::InsertNumberInString, -1 = none) and the control keys, and draws it at (x, y) with
// FONT_SUBTITLES, drop shadow 2. For a row, when the text is wider than maxWidth the scale's x
// is lowered by 0.05 until it fits (0x5811C0); a header (maxWidth 0) is not fitted.
struct MenuText {
    std::string key;
    std::int32_t number1{-1}, number2{-1};
    float x{}, y{};
    std::int8_t alignment{};          // eFontAlignment: 0 centre, 1 left, 2 right
    int hudColour{-1};                // CHudColours index; -1: grey 225 - fade
    std::uint8_t fade{};              // 0 for the current menu, 120 for the other ('x')
    float maxWidth{};
};
struct MenuRect {
    float left{}, top{}, right{}, bottom{};
    std::uint8_t r{}, g{}, b{}, a{};
    int carColour{-1};                // CVehicleModelInfo::ms_vehicleColourTable index
};
struct MenuDrawList {
    bool window{};                    // CMenuManager::DrawWindow, colour (0, 0, 0, 190)
    MenuRect windowRect;
    std::string windowTitle;
    std::uint8_t windowFade{};
    std::vector<MenuText> texts;
    std::vector<MenuRect> rects;
    float fontScaleX{}, fontScaleY{};
};

// The frontend sounds the input reports (CAudioEngine::ReportFrontendAudioEvent).
enum class MenuSound { Select = 1, Back = 2, Highlight = 3 };

class SA_CORE_API MenuSystem {
public:
    static constexpr int kMenus = 2;
    static constexpr std::int8_t kUndefined = -99;

    // RsGlobal.maximumWidth / maximumHeight: CREATE_MENU scales 640 x 448 script units with it.
    std::int32_t screenWidth{640}, screenHeight{448};
    std::function<void(MenuSound)> sound;
    // CMenuSystem::FillGridWithCarColours (0x5820E0) for a grid menu: the host fills
    // usedCarColours from the player's car (not ported in the core).
    std::function<void(ScriptMenu&)> fillGridWithCarColours;

    void Initialise();                                               // 0x5822D0
    // 0x582300. Returns the menu id (the number of menus in use before the call).
    std::uint8_t CreateNewMenu(std::uint8_t type, const std::string& title, float x, float y, float width,
                               std::uint8_t columns, bool interactive, bool background, std::int8_t alignment);
    void SwitchOffMenu(std::uint8_t id);                             // 0x580750
    void ActivateItems(std::uint8_t id, const std::array<bool, 12>& rows); // 0x581990
    void ActivateOneItem(std::uint8_t id, std::uint8_t row, bool enable);  // 0x581B30
    void HighlightOneItem(std::uint8_t id, std::uint8_t row, bool bought); // 0x581C10
    // 0x581E00: header and twelve rows ("" for DUMMY); numbers reset to -1 in every column.
    void InsertMenu(std::uint8_t id, std::uint8_t column, const std::string& header,
                    const std::array<std::string, 12>& rows);
    void InsertOneMenuItemWithNumber(std::uint8_t id, std::uint8_t column, std::uint8_t row,
                                     const std::string& text, std::int32_t number1, std::int32_t number2); // 0x581D70
    void SetActiveMenuItem(std::uint8_t id, std::int8_t row) { menu(id).selectedRow = row; } // 0x5820C0
    void SetColumnOrientation(std::uint8_t id, std::uint8_t column, std::uint8_t orientation); // 0x582080
    void SetColumnWidth(std::uint8_t id, std::uint8_t column, std::uint16_t width);            // 0x582050
    std::int8_t CheckForAccept(std::uint8_t id) const;               // 0x5807C0
    std::int8_t CheckForSelected(std::uint8_t id) const;             // 0x5807E0
    std::uint8_t GetCarColourFromGrid(std::uint8_t id, std::uint8_t index) const; // 0x5822B0

    // 0x582630 with id -99 (CHud::DrawScriptText calls it so): the other menu is drawn faded,
    // the current one bright, and the current one reads the pad.
    MenuDrawList Process(const MenuPadInput& pad) { MenuDrawList out = Display(); InputCurrent(pad); return out; }
    // Process in two halves for a host that draws every rendered frame and reads the pad once a
    // 30 Hz step: what it displays, and the current menu's Input when it is interactive.
    MenuDrawList Display() const;
    void InputCurrent(const MenuPadInput& pad);
    void Input(std::uint8_t id, const MenuPadInput& pad);            // 0x5825D0
    void InputStandardMenu(std::uint8_t id, const MenuPadInput& pad); // 0x580800
    void InputGridMenu(std::uint8_t id, const MenuPadInput& pad);     // 0x580BD0
    void DisplayStandardMenu(std::uint8_t id, bool bright, MenuDrawList& out) const; // 0x580E00
    void DisplayGridMenu(std::uint8_t id, bool bright, MenuDrawList& out) const;     // 0x5816E0

    bool InUse(std::uint8_t id) const { return id < kMenus && menuInUse_[id]; }
    const ScriptMenu& Menu(std::uint8_t id) const { return menus_[id & 1]; }
    std::uint8_t NumMenusInUse() const { return numMenusInUse_; }
    std::int8_t CurrentMenuInUse() const { return currentMenuInUse_; }

    // CPad::GetAnaloguePadUp/Down/Left/Right (0x540950, 0x540980, 0x5409B0, 0x5409E0): the stick
    // crossed +-15 while it was within +-5 the last time the same query was asked.
    bool AnaloguePadUp(std::int16_t y);
    bool AnaloguePadDown(std::int16_t y);
    bool AnaloguePadLeft(std::int16_t x);
    bool AnaloguePadRight(std::int16_t x);

private:
    ScriptMenu& menu(std::uint8_t id) { return menus_[id & 1]; }
    // The executable reads past the arrays with a row of -1 or 12; those bytes never change a
    // result (the loops stop on the row bound in the same step), so they read as false here.
    bool RowUsable(const ScriptMenu& m, int row) const;
    void CalcNonEmptyRows(ScriptMenu& m);

    std::array<ScriptMenu, kMenus> menus_{};           // MenuNumber 0xBA82D8 (operator new 0x418)
    std::array<bool, kMenus> menuInUse_{};             // 0xBA82E0
    std::int8_t currentMenuInUse_{};                   // 0xBA82E2
    std::uint8_t numMenusInUse_{};                     // 0xBA82E3
    std::int16_t padUpOld_{}, padDownOld_{}, padLeftOld_{}, padRightOld_{}; // 0xB736F0..FC
};

// The drawing of a MenuDrawList with the ported CFont and CMenuManager::DrawWindow: what
// DisplayStandardMenu and DisplayGridMenu print. The window's title is drawn unfaded
// (DrawMenuWindow has no fade); CMessages::InsertPlayerControlKeysInString is not applied.
// carColour maps a grid cell's colour index to its colour (ms_vehicleColourTable).
SA_CORE_API void DrawScriptMenus(ui::DrawList& list, ui::Font& font, const ui::GxtText& text, const ui::Screen& screen,
                                 const MenuDrawList& menus,
                                 const std::function<void(int, std::uint8_t&, std::uint8_t&, std::uint8_t&)>& carColour = {});

}
