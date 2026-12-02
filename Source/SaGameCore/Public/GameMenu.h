#pragma once

#include "SaCoreExport.h"
#include "ControllerConfig.h"
#include "Font.h"
#include "FrontendMenu.h"
#include "GraphicsSettings.h"
#include "GxtText.h"
#include "MenuSettings.h"
#include "UiDraw.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The port's game menu (docs/notes/game-menu.ru.md, docs/adr/0166-game-menu.ru.md): one modern,
// mouse-friendly menu in place of the original front end. Not a port of a function: the original
// pages (aScreens, 0x8CE008) are its inventory, and every function they offer is here, on tabs.
// The settings it changes are the original's (MenuSettings, CControllerConfigManager's table,
// SetDefaultPreferences 0x573AE0 for each page's defaults) and the port's graphics registry
// (sa::gfx, ADR 0154), which is its Graphics tab. The game's actions (new game, load, delete,
// save, quit) go through sa::ui::FrontendMenu, which keeps the executable's flags the host reads;
// the map, the Brief and the stats pages are the executable's own pages (PrintMap, PrintBriefs,
// PrintStats), drawn by FrontendMenu inside this menu's frame.
//
// Everything here is headless: the page model, keyboard, pad and mouse navigation, the layout and
// its hit testing, and the drawing into a DrawList with the game's fonts and frontend sprites. The
// host feeds it input and draws the list (SaInterface.cpp).
namespace sa::menu {

// A text: the GXT key the original menu shows, else the port's own English text.
struct SA_CORE_API Text {
    std::string gxt;
    std::string english;
    std::vector<ui::GxtChar> chars;   // a game text as it is (a save's name and date), zero terminated
    std::int32_t number = -1;          // replaces "~1~" (CMessages::InsertNumberInString), -1 none
};
SA_CORE_API Text Gxt(const char* key, std::string english = {});
SA_CORE_API Text English(std::string text);

// In the order of the original pause menu: Resume and the game, Map, Stats, Brief, then Options.
enum class Tab : std::uint8_t { Game, Map, Stats, Brief, Controls, Audio, Display, Graphics, Language };
inline constexpr std::int32_t kTabCount = 9;

// The views a tab shows: its root list, or a list opened from it.
enum class View : std::uint8_t {
    Map, Brief, Stats, Game, LoadList, DeleteList, SaveList, Controls, BindFoot, BindCar, Audio, Display,
    Graphics, Language,
};

enum class RowKind : std::uint8_t { Action, Toggle, Choice, Slider, Binding, Slot, Header };

// One line of a list. The callbacks act on the menu's state; a row is rebuilt every frame.
struct SA_CORE_API Row {
    std::string id;           // stable: tests, -SaMenuClick=, logs
    RowKind kind = RowKind::Action;
    Text label;
    Text value;               // Toggle / Choice / Slot (the date): what is shown on the right
    std::string description;  // the port's English explanation, in the side panel
    bool enabled = true;
    std::string disabledReason;
    bool restart = false;     // applies after a restart
    bool pending = false;     // changed, not applied yet (graphics, display mode)
    float slider = 0.0f;      // Slider: 0..1
    std::int32_t sliderSteps = 16;
    std::vector<Text> bindings;          // Binding: the texts of its keys, in order
    bool conflict = false;    // Binding: a key is bound to another action of the list too
    std::function<void(std::int32_t)> step;   // left (-1) / right (+1), Toggle and Choice
    std::function<void()> accept;             // Enter or a click
    std::function<void(float)> setSlider;     // Slider: a drag to a fraction
};

// One frame of input. Keys are presses (the host repeats held arrows in real time); the mouse is
// a position in screen pixels and its buttons.
enum class Key : std::uint8_t {
    Up, Down, Left, Right, Accept, Back, NextTab, PrevTab, Apply, Revert, Clear, PageUp, PageDown, Pause,
};
struct SA_CORE_API Input {
    std::vector<Key> keys;
    bool mouseMoved = false;
    float mouseX = 0.0f, mouseY = 0.0f;
    bool leftPressed = false, leftHeld = false, leftReleased = false;
    bool rightPressed = false;
    std::int32_t wheel = 0;   // notches, up positive
    // Rebinding: the executable's key code (RsKeyCodes) or mouse button pressed this frame, for a
    // row waiting for a key; -1 none.
    std::int32_t boundKeyCode = -1;
    std::int32_t boundMouseButton = -1;
    // The original menu's input of this frame (held arrows, the wheel, the map's keys): what the
    // map, Brief and stats pages read, filtered by the game menu.
    ui::MenuInputs raw;
};

// What the host knows this frame.
struct SA_CORE_API Context {
    bool gameRunning = false;      // a game exists (not the main menu before one)
    bool hasStats = false;         // the stats pages have CStats
    // Display mode: the host's window. Labels of the resolutions, the current one, the window
    // modes (fullscreen, borderless, windowed).
    std::vector<std::string> resolutions;
    std::int32_t resolution = -1;
    std::int32_t windowMode = 0;
    // The antialiasing levels the menu offers: SilentPatch's (off, 2x, 4x, 8x) or the exe's.
    bool silentPatchAntialiasing = true;
    std::uint32_t maxMultiSamplingLevels = 4;
    std::uint32_t antialiasingLevelCap = 4;
    // The languages whose GXT the user's content has, by MenuSettings::language (0 American ..
    // 4 Spanish).
    std::array<bool, 5> languages{true, false, false, false, false};
    // The graphics tab: the player's profile (applied by the host) and the profile the run
    // started with (its restart options).
    sa::gfx::Profile* graphics = nullptr;
    const sa::gfx::Profile* graphicsRunning = nullptr;
    sa::gfx::ScreenModel::Availability graphicsAvailable;
    std::string frameTime;         // "8.3 ms" for the graphics tab's header
};

// What the menu asks of the host since the last call.
struct SA_CORE_API Requests {
    bool saveSettings = false;     // MenuSettings or the key table changed: write them
    bool graphicsApplied = false;  // the graphics profile changed: apply it and save it
    bool applyDisplayMode = false; // resolution / window mode below
    std::int32_t resolution = -1, windowMode = 0;
    bool opened = false, closed = false;
};

// Layout of one frame, in screen pixels: what is where, for drawing and for the mouse.
enum class HitKind : std::uint8_t {
    None, Tab, Row, RowLeftArrow, RowRightArrow, RowSlider, SubTab, DialogButton, Footer, Back, ScrollUp, ScrollDown,
    StatsPage,
};
struct SA_CORE_API Hit {
    HitKind kind = HitKind::None;
    std::int32_t index = -1;
    bool operator==(const Hit&) const = default;
};
struct SA_CORE_API Box {
    ui::Rect rect;   // x1, y1, x2, y2 (top-left, bottom-right)
    Hit hit;
};
struct SA_CORE_API Layout {
    ui::Rect header, tabs, title, list, panel, footer, dialog;
    ui::Rect content;        // the column everything but the backdrop sits in: 16:9 at most, centred
    float unit = 1.0f;       // screen height / 1080
    // The one font height (1080 units) of every tab label and of every graphics category: the
    // labels shrink together when the row is too narrow, never one alone (bug 330).
    float tabTextHeight = 0.0f, subTabTextHeight = 0.0f;
    float rowHeight = 56.0f;
    std::int32_t visibleRows = 0;
    std::vector<Box> boxes;  // in drawing order; the last box containing a point wins
    std::vector<Box> headers;   // the list's section headers (drawn, not hit)
    Hit HitTest(float x, float y) const;
};

// A question with buttons (the original's ask screens).
struct SA_CORE_API Dialog {
    Text title;
    Text message;
    std::vector<Text> buttons;
    std::vector<std::function<void()>> actions;   // per button; an empty one only closes
    std::int32_t selected = 0;
    std::int32_t cancel = 0;   // the button Back chooses
};

class SA_CORE_API GameMenu {
public:
    GameMenu(ui::FrontendMenu& frontend, MenuSettings& settings, ControllerConfig& controls);
    GameMenu(const GameMenu&) = delete;
    GameMenu& operator=(const GameMenu&) = delete;
    GameMenu(GameMenu&&) = default;
    GameMenu& operator=(GameMenu&&) = delete;

    // Opens the menu: the main menu before a game exists (Game tab), the pause menu during one
    // (Map tab, as the original's pause screen starts on Resume and the map is its first page),
    // or the save menu a script asked for (SaveList only).
    void Open(const Context& context, std::optional<Tab> tab = std::nullopt);
    void OpenSaveMenu(const Context& context);
    void Close();
    bool Active() const { return active_; }
    bool MainMenu() const { return mainMenu_; }
    bool SaveMenu() const { return saveMenu_; }

    // One frame: input, then the layout for the screen. Esc opens the pause menu when the menu is
    // closed and a game runs.
    void Frame(const ui::Screen& screen, const Input& input, const Context& context);
    // The frame laid out last (Frame): DrawBackground first, then the host draws the embedded
    // page (EmbeddedScreen), then Draw the tabs, lists, panel, dialog and pointer over it.
    void DrawBackground(ui::DrawList& list, const ui::Screen& screen);
    void Draw(ui::DrawList& list, ui::Font& font, const ui::GxtText& text, const ui::Screen& screen);
    // The executable's page the host draws under this menu's frame (kScreenMap, kScreenBrief,
    // kScreenStats), or -1. The stats page is StatsPage() (FrontendMenu's selected item).
    std::int8_t EmbeddedScreen() const;
    std::int32_t StatsPage() const { return statsPage_; }
    // The embedded page's input: what is left of this frame's input for FrontendMenu.
    const ui::MenuInputs& EmbeddedInput() const { return embeddedInput_; }

    Requests TakeRequests() { return std::exchange(requests_, {}); }
    std::vector<std::int32_t> TakeAudioEvents() { return std::exchange(audioEvents_, {}); }

    // State for drawing and tests.
    Tab CurrentTab() const { return tab_; }
    View CurrentView() const { return view_; }
    std::vector<Tab> Tabs() const;
    std::vector<Row> Rows();
    std::int32_t Selected() const { return selected_; }
    std::int32_t Scroll() const { return scroll_; }
    const Layout& LastLayout() const { return layout_; }
    const std::optional<Dialog>& CurrentDialog() const { return dialog_; }
    bool Listening() const { return listening_ >= 0; }
    Hit Hover() const { return hover_; }
    // Opens a tab as a click on it does (a pending graphics change asks first).
    void SelectTab(Tab tab);
    // The rows of a view by id: tests and -SaMenuClick=.
    std::int32_t FindRow(const std::string& id);
    // Drives the menu like a click on a row (unattended runs): selects it and accepts it.
    bool ClickRow(const std::string& id);
    // Text helpers shared with the host's logs.
    static const char* TabName(Tab tab);
    static const char* ViewName(View view);

    // MenuSettings::language values the original lists (FEL_ENG, FEL_SPA).
    static constexpr std::uint8_t kLanguageAmerican = 0;
    static constexpr std::uint8_t kLanguageSpanish = 4;

private:
    struct Inner;
    friend struct Inner;

    void Press(Key key);
    void Back();
    void Mouse(const Input& input);
    void Move(std::int32_t delta);
    void StepRow(std::int32_t index, std::int32_t direction);
    void AcceptRow(std::int32_t index);
    void SetView(View view);
    void Ask(Dialog dialog);
    void Message(Text title, Text message);
    void Changed() { requests_.saveSettings = true; }
    void Sound(std::int32_t event) { audioEvents_.push_back(event); }
    bool GraphicsDirty() const;
    void LeaveGraphics(std::function<void()> then);
    void BuildLayout(const ui::Screen& screen);
    void ClampScroll();
    void Bind(std::int32_t keyCode, bool mouse);

    std::vector<Row> GameRows();
    std::vector<Row> SlotRows(View view);
    std::vector<Row> ControlsRows();
    std::vector<Row> BindingRows(bool car);
    std::vector<Row> AudioRows();
    std::vector<Row> DisplayRows();
    std::vector<Row> GraphicsRows();
    std::vector<Row> LanguageRows();
    std::vector<Row> StatsRows();
    Row RestoreDefaultsRow(std::int32_t page);

    ui::FrontendMenu* frontend_;
    MenuSettings* settings_;
    ControllerConfig* controls_;
    Context context_;
    Requests requests_;
    std::vector<std::int32_t> audioEvents_;
    bool active_ = false;
    bool mainMenu_ = false;
    bool saveMenu_ = false;
    Tab tab_ = Tab::Game;
    View view_ = View::Game;
    std::int32_t selected_ = 0;
    std::int32_t scroll_ = 0;
    std::vector<std::int32_t> parentSelected_;   // the row to return to from a sub-view
    std::optional<Dialog> dialog_;
    std::int32_t listening_ = -1;   // the binding row waiting for a key
    bool listenSkipRelease_ = false;
    Hit hover_;
    float mouseX_ = -1.0f, mouseY_ = -1.0f;   // the pointer, drawn with the frontend's sprite
    bool pointerShown_ = false;
    Hit pressed_;                   // the box the left button went down on
    bool dragging_ = false;
    Layout layout_;
    ui::Screen screen_;
    ui::MenuInputs embeddedInput_;
    std::int32_t statsPage_ = 0;
    std::int32_t graphicsTab_ = 0;   // sa::gfx::Category shown
    std::unique_ptr<sa::gfx::ScreenModel> graphics_;
    std::int32_t pendingResolution_ = -1, pendingWindowMode_ = -1;
    // The labels' widths in 1080 units at the full tab and category heights, measured with the
    // game's font when the menu is drawn (0: not measured yet, the cells are then equal).
    std::array<float, kTabCount> tabLabelWidths_{};
    std::array<float, sa::gfx::kCategoryCount> subTabLabelWidths_{};
public:
    // Unported functions the menu showed disabled, once each (the host logs them).
    std::vector<std::string> TakeUnportedNotes() { return std::exchange(unportedNotes_, {}); }
private:
    std::vector<std::string> unportedNotes_;
    std::vector<std::string> unportedSeen_;
    void NoteUnported(const std::string& what);
};

// CControllerConfigManager's text for a binding (GetControllerSettingTextKeyBoard 0x52FE10,
// GetControllerSettingTextMouse 0x52F390): the GXT key of a named key or button, else the
// character itself. key is empty when the binding is blank.
// FEC_FNC and FEC_NMN take the key's number (Text::number).
SA_CORE_API Text KeyboardBindingText(std::int32_t keyCode, std::uint8_t language = 0);
SA_CORE_API Text MouseBindingText(std::int32_t button);

// The redefine screen's rows (CMenuManager::DrawControllerSetupScreen 0x57F300 and
// DrawControllerBound 0x57E6E0): each row's GXT key and the action its bindings belong to, on
// foot (22 rows with the mouse and keys, 28 with a pad) and in a vehicle (25). -1: the row has no
// action (the executable draws nothing to its right).
struct SA_CORE_API BindingRow {
    const char* gxt;
    std::int32_t action;
};
SA_CORE_API std::vector<BindingRow> BindingRows(bool inVehicle, bool joypad);

// SetDefaultPreferences (0x573AE0) for one page: 3 audio, 4 / 27 display, 36 controller setup.
// What the executable sets and this struct does not hold (the gamma call, the map legend's blip
// filters, the video mode) is left out; padFlags are m_bPrefsInvertPadX1..m_bPrefsSwapPadAxis2.
SA_CORE_API void SetDefaultPreferences(MenuSettings& settings, std::int32_t page);

// The port's settings file (SaUnrealSettings.ini in the user files): every MenuSettings field and
// the key table by action, as "key=value" lines. Read fills only what it understands and returns
// the lines it could not use.
SA_CORE_API std::string WriteSettingsIni(const MenuSettings& settings, const ControllerConfig& controls);
SA_CORE_API std::vector<std::string> ReadSettingsIni(std::string_view text, MenuSettings& settings, ControllerConfig& controls);

}
