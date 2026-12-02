#pragma once

#include "SaCoreExport.h"
#include "Font.h"
#include "GxtText.h"
#include "HelpBox.h"
#include "MenuSettings.h"
#include "PreviousBriefs.h"
#include "Radar.h"
#include "StatsDisplay.h"
#include "UiDraw.h"

#include <array>
#include <utility>
#include <vector>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace sa::ui {

// tMenuScreenItem / tMenuScreen as stored in the exe (aScreens, 0x8CE008).
struct MenuScreenItem {
    std::int8_t action{};
    char name[8]{};
    std::int8_t type{};
    std::int8_t target{};
    std::uint16_t x{}, y{};
    std::int8_t align{};
};
struct MenuScreen {
    char title[8]{};
    std::int8_t parent{};
    std::int8_t startEntry{};
    std::array<MenuScreenItem, 12> items{};
};
SA_CORE_API const std::array<MenuScreen, 44>& DefaultMenuScreens();

enum MenuScreenId : std::int8_t {
    kScreenGoBack = -2, kScreenStats = 0, kScreenStartGame = 1, kScreenBrief = 2, kScreenAudio = 3,
    kScreenDisplay = 4, kScreenMap = 5, kScreenNewGameAsk = 6, kScreenSelectMissionPack = 7,
    kScreenMissionPackAsk = 8, kScreenLoadGame = 9, kScreenDeleteGame = 10, kScreenLoadGameAsk = 11,
    kScreenDeleteGameAsk = 12, kScreenLoadFirstSave = 13, kScreenDeleteFinished = 14, kScreenDeleteSuccess = 15,
    kScreenGameSave = 16, kScreenSaveWriteAsk = 17, kScreenSaveDone1 = 18, kScreenSaveDone2 = 19,
    kScreenGameSaved = 20, kScreenGameLoaded = 21, kScreenWarningDontSave = 22,
    kScreenDisplayAdvanced = 27, kScreenOptions = 33, kScreenMainMenu = 34, kScreenQuitAsk = 35,
    kScreenControllerSetup = 36, kScreenControlsDefinition = 38, kScreenMouse = 39, kScreenJoypad = 40,
    kScreenPause = 41, kScreenInitial = 42, kScreenEmpty = 43,
};

// CGenericGameStorage::ms_Slots (0xC16EBC) with ms_SlotFileName (0xC16368) and ms_SlotSaveDate
// (0xC16138): one saved game as the load, delete and save screens list it. The executable's
// PopulateSlotInfo leaves a slot whose checksum fails as filled, named by FEC_SLC; nothing in
// the 1.0 US image stores the corrupted state, which the menu only reads.
enum SaveSlotState : std::int32_t { kSlotFilled = 0, kSlotFree = 1, kSlotCorrupted = 2 };
struct SaveSlot {
    std::int32_t state{kSlotFree};
    std::vector<GxtChar> name{0};   // NUL-terminated: the save's name cut at 24 characters
    std::vector<GxtChar> date{0};   // NUL-terminated: "DD Month YYYY HH:MM:SS"
};
inline constexpr int kSaveSlotCount = 8;
using SaveSlots = std::array<SaveSlot, kSaveSlotCount>;

// A slot's file GTASAsf<n>.b for PopulateSlotInfo: whether it opens, its first bytes (the block
// tag and the simple variables, 5 + 0x138 bytes are read) and what
// CGenericGameStorage::CheckDataNotCorrupt (0x5D1170) says of the whole file.
struct SaveSlotFile {
    bool exists{};
    std::span<const std::uint8_t> head;
    bool dataNotCorrupt{};
};
// C_PcSave::PopulateSlotInfo (0x619140). A date whose month is not 1..12 repeats the month text
// of the last slot that had one ("(null)" before any), as the executable's stale pointer does.
// A file shorter than the simple variables reads as zeros past its end (the executable leaves
// its stack buffer as it was).
SA_CORE_API SaveSlots PopulateSlotInfo(const std::array<SaveSlotFile, kSaveSlotCount>& files, const GxtText& text);

// The file work of CMenuManager::ProcessFileActions (0x578D60), done by the host.
struct MenuFiles {
    std::function<bool(std::int32_t)> checkSlotDataValid;   // CGenericGameStorage::CheckSlotDataValid (0x5D1380)
    std::function<bool(std::int32_t)> deleteSlot;           // C_PcSave::DeleteSlot (0x6190D0)
    std::function<bool(std::int32_t)> saveSlot;             // C_PcSave::SaveSlot (0x619060): true when written
    std::function<SaveSlots()> populateSlotInfo;            // C_PcSave::PopulateSlotInfo (0x619140)
};

// One frame of CPad state the front end reads (keyboard and mouse).
struct MenuInputs {
    bool escJustPressed{};
    bool enterJustPressed{}, enterJustReleased{};
    bool upJustPressed{}, downJustPressed{}, leftJustPressed{}, rightJustPressed{};
    bool upHeld{}, downHeld{}, leftHeld{}, rightHeld{};
    bool pageUpHeld{}, pageDownHeld{};
    bool wheelUp{}, wheelDown{};
    bool mouseLeftHeld{}, mouseLeftJustPressed{}, mouseLeftJustReleased{}, mouseRightJustPressed{};
    bool keyZ{}, keyL{}, keyT{};          // standard keys held this frame
    bool keyLJustPressed{}, keyTJustPressed{};
    std::int32_t mouseX{}, mouseY{};      // window position (m_nMousePosWinX / Y)
    std::uint32_t timeInMsPauseMode{};    // CTimer::m_snTimeInMillisecondsPauseMode
    std::uint32_t frameCounter{};
};

// What the front end needs from the rest of the game.
struct MenuWorld {
    RadarInputs radar;                    // the player for the map
    // CPlaceName::GetForMap: the GXT text of the smallest zone at a map position.
    std::function<const GxtChar*(Vec2)> placeName;
    std::function<bool(Vec2)> zoneUnlocked;  // CTheZones::GetCurrentZoneLockedOrUnlocked
    std::int32_t zonesRevealed{};          // CTheZones::ZonesRevealed
    const std::uint8_t* zonesVisited{};    // CTheZones::ZonesVisited[10][10]
    std::string videoMode;                 // the current mode's menu text ("1920 X 1080 X 32")
    // RwD3D9EngineGetMaxMultiSamplingLevels (0x7F84E0): the largest D3DMULTISAMPLE_TYPE the
    // device supports (1 without multisampling).
    std::uint32_t maxMultiSamplingLevels{4};
    // 0x57D0DF `cmp eax, 4`: the executable offers no level above 4 (four samples) whatever the
    // device supports. 0 lifts that cap so the menu goes up to maxMultiSamplingLevels; the
    // Unreal host does so on request, a documented deviation from the executable.
    std::uint32_t antialiasingLevelCap{4};
    // SilentPatch's "Fixed MSAA options" in place of the executable's levels, a documented
    // deviation the Unreal host turns on: no cap of 4 (it removes the jumps at 0x57D0E8 and
    // 0x57D126), sa::SilentPatchMaxMultiSamplingLevels levels, each shown as its sample count
    // ("2x", "4x", "8x", the call at 0x57A0FC) and applied as sa::SilentPatchMultiSampleType.
    bool silentPatchAntialiasing{};
    // CAudioEngine::IsRadioRetuneInProgress (0x506FF0): the menu neither opens nor closes and
    // Back only gives the error sound while the radio retunes. The radio is not ported: false.
    bool radioRetuneInProgress{};
    // The stats pages (PrintStats, 0x574900): the player's CStats and what ConstructStatLine
    // reads besides; without stats the pages show their items only.
    sa::Stats* stats{};
    sa::StatLineWorld statLines;
    // The Brief page (PrintBriefs, 0x576320): CMessages::PreviousBriefs, and the help box whose
    // InsertPlayerControlKeys stands for CMessages::InsertPlayerControlKeysInString (0x69E160).
    const PreviousBriefs* briefs{};
    const HelpBox* controlKeys{};
    // DrawRadarGangOverlay (0x586650) on the map page.
    GangOverlayInputs gangOverlay;
};

// CMenuManager (FrontEndMenuManager) for the pause menu: CheckForMenuClosing, UserInput and
// DrawFrontEnd from the gta_sa.exe 1.0 US code, gta-reversed's MenuManager*.cpp as the map of
// names. Settings changes apply to the player's MenuSettings in memory; where the exe calls
// SaveSettings (0x57C660) the menu raises TakeSaveRequest for the host to write gta_sa.set. The
// antialiasing level, as m_nPrefsAntialiasing, changes only when a new level is applied with
// Enter. Before a game exists (m_bGameNotLoaded, set by WinMain's state 6) the same menu is the
// main menu: FrontendLoaded, then LeaveFrontend after each Process. The load, delete and save
// screens list SaveSlots and ask the host for the file work through MenuFiles. The stats pages
// (PrintStats) and the Brief page (PrintBriefs) draw from MenuWorld; the radio station list of
// the audio page and control redefinition are not ported.
// docs/notes/frontend-menu.ru.md.
// The hint below the menu when no key is given (CMenuManager::DisplayHelperText, 0x57E240): the
// fade of a helper message other than 0 and 1 (fadeSteps steps of -2; the exe takes one step when
// more than 10 ms of pause-mode time passed), then the text key, its alpha and how far above the
// bottom it is drawn. helper is m_nHelperTextIndex (+0x1B18), fadingAlpha +0x1AEC, action the
// selected item's action and page the current page; for the menu_helper oracle.
struct MenuHelperTextChoice {
    const char* key{};
    std::uint8_t alpha{255};
    float fromBottom{10.0f};
};
SA_CORE_API MenuHelperTextChoice ChooseMenuHelperText(std::int32_t& helper, std::int32_t& fadingAlpha,
                                                      std::int32_t fadeSteps, std::int32_t action, std::int32_t page);

class SA_CORE_API FrontendMenu {
public:
    explicit FrontendMenu(MenuSettings& settings);

    // CMenuManager::Process (0x57B440) then CheckForMenuClosing (0x576B70).
    void Process(const Screen& screen, const MenuInputs& in, const MenuWorld& world, Radar& radar);
    // CMenuManager::DrawFrontEnd (0x57C290), then CFont::DrawFonts.
    void Draw(DrawList& list, Font& font, const GxtText& text, Radar& radar, const Screen& screen,
              const MenuInputs& in, const MenuWorld& world);

    // Opens the menu as Escape does and switches to `screen` (captures and tests).
    void OpenAt(std::int8_t screen, const MenuWorld& world, Radar& radar);
    bool Active() const { return menuActive_; }
    bool QuitRequested() const { return quitRequested_; }

    // WinMain's state 6 (0x748C6B): m_bStartUpFrontEndRequested and m_bGameNotLoaded; the next
    // Process opens the menu, whose first screen is then the main menu.
    // Not in the executable: the port's "Graphics: Original / Modern" entry on the Options page
    // (docs/notes/graphics-settings.ru.md). The host enables it and keeps its mode; the menu
    // reports a switch of the mode and a request to open the port's graphics screen.
    void EnableGraphicsEntry();
    void SetGraphicsModern(bool modern) { graphicsModern_ = modern; }
    bool GraphicsModern() const { return graphicsModern_; }
    bool TakeGraphicsModeChanged() { return std::exchange(graphicsModeChanged_, false); }
    bool TakeGraphicsScreenRequest() { return std::exchange(graphicsScreenRequested_, false); }
    void FrontendLoaded() { startUpRequested_ = true; gameNotLoaded_ = true; }
    // Not in the executable: the port's game menu (GameMenu.h) in place of the original screens.
    // It starts the game's actions here, where the executable's flags are kept, by the same paths
    // as the screens' answers, and shows the map, Brief and stats pages through this class
    // without the original's frame (title, rows, helper text, pointer).
    void MenuOpened(const MenuWorld& world, Radar& radar);   // Initialise (0x5744D0) on opening
    void MenuClosed(Radar& radar);                           // the closing side of CheckForMenuClosing
    void EmbedPage(std::int8_t screen);                      // shows a page: kScreenMap, kScreenBrief, kScreenStats
    void LeaveEmbeddedPage();
    bool Embedded() const { return embedded_; }
    void SetStatsPage(std::int32_t page) { currentItem_ = page; }
    void SetMapLegend(bool on) { mapLegend_ = on; settings_.mapLegend = on; }
    void StartNewGame();                       // screen 6's Yes (kActionStandardGame); before a game, at once
    bool LoadGame(std::int32_t slot);          // screens 11 / 13: false when CheckSlotDataValid refuses
    bool DeleteGame(std::int32_t slot);        // screens 12 / 14: false when DeleteSlot fails
    bool SaveGame(std::int32_t slot);          // screens 17 / 18: false when SaveSlot fails
    void QuitGame();                           // screen 43: DrawQuitGameScreen
    void RefreshSlots() { PopulateSlots(); }
    // The save menu a script asked for (m_bSaveMenuActive), taken by the game menu.
    bool TakeSaveMenuRequest() { return std::exchange(saveMenuActive_, false); }
    // WinMain's state 7 test (LeaveFrontend) with the game menu's own open state.
    bool LeaveFrontendWith(bool menuOpen);
    bool GameNotLoaded() const { return gameNotLoaded_; }
    // WinMain's state 7 after Game::FrontendIdle (0x748CCA), called after Process: true once the
    // menu has closed or a load is wanted, when state 8 initialises the game and clears
    // m_bGameNotLoaded (0x748D0F).
    bool LeaveFrontend();
    // m_bWantToRestart (+0x5D): a new game or a load was chosen (DoSettingsBeforeStartingAGame);
    // during a game the main loop restarts it. m_bWantToLoad (+0x60): the game to start is the
    // slot SelectedSaveGame(). The host clears both when it has acted.
    bool WantToRestart() const { return wantToRestart_; }
    bool WantToLoad() const { return wantToLoad_; }
    std::int32_t SelectedSaveGame() const { return selectedSaveGame_; }
    void ClearStartRequests() { wantToRestart_ = wantToLoad_ = false; }
    // m_bSaveMenuActive (+0x5F), set by the script command that opens the save menu.
    void RequestSaveMenu() { saveMenuActive_ = true; }
    bool SaveMenuRequested() const { return saveMenuActive_; }
    // CCheat::m_bHasPlayerCheated (0x96918C): the save menu warns first; a new game clears it.
    void SetHasPlayerCheated(bool cheated) { hasPlayerCheated_ = cheated; }
    bool HasPlayerCheated() const { return hasPlayerCheated_; }
    void SetFiles(MenuFiles files) { files_ = std::move(files); }
    void SetSaveSlots(SaveSlots slots) { slots_ = std::move(slots); }
    const SaveSlots& Slots() const { return slots_; }
    bool DisplayMouse() const { return displayMouse_; }
    // The new game menu's faster map wheel (ADR 0166); off: the exe's zoom per notch.
    void SetModernMapZoom(bool on) { modernMapZoom_ = on; }
    bool MapLegend() const { return mapLegend_; }
    std::int8_t CurrentScreen() const { return currentScreen_; }
    std::int32_t CurrentItem() const { return currentItem_; }
    MapView& Map() { return map_; }
    const MenuSettings& Settings() const { return settings_; }
    // A SaveSettings call since the last request was taken.
    bool TakeSaveRequest() { const bool r = saveRequested_; saveRequested_ = false; return r; }
    std::int32_t DisplayAntialiasing() const { return displayAntialiasing_; }
    // The CAudioEngine calls the menu made since the last call, in order: frontend audio event ids,
    // or kAudioStopRadio for AudioEngine.StopRadio(nullptr, false), kAudioStartRadio for
    // AudioEngine.StartRadio(m_nPrefsRadioStation, 0) and kAudioReset for AudioEngine.Reset().
    static constexpr std::int32_t kAudioStopRadio = -1;
    static constexpr std::int32_t kAudioStartRadio = -2;
    static constexpr std::int32_t kAudioReset = -3;
    std::vector<std::int32_t> TakeAudioEvents() { return std::exchange(audioEvents_, {}); }

private:
    friend struct FrontendMenuTestAccess;   // tests/frontend_menu_comparison.cpp
    void Initialise(const MenuWorld& world, Radar& radar);   // 0x5744D0
    bool BeginFrontEnd();                                    // 0x57C290 up to DrawBackground
    void ProcessFileActions();                               // 0x578D60
    void ProcessMissionPackNewGame();                        // 0x57D520
    void DoSettingsBeforeStartingAGame();                    // 0x573330
    void JumpToGenericMessageScreen(std::int8_t screen, const char* title, const char* message);  // 0x576AE0
    void PopulateSlots();
    void CheckForMenuClosing(const MenuInputs& in, const MenuWorld& world, Radar& radar);
    void UserInput(const Screen& screen, const MenuInputs& in, Radar& radar);
    // What UserInput (0x57FD70) passes to ProcessUserInput.
    struct MenuKeys {
        bool down{}, up{}, enter{}, back{};
        std::int8_t leftRight{};
    };
    MenuKeys ReadUserInput(const Screen& screen, const MenuInputs& in, Radar& radar);
    void AdditionalOptionInput(const Screen& screen, const MenuInputs& in, Radar& radar, bool& up, bool& down);
    void MapInput(const Screen& screen, const MenuInputs& in, Radar& radar);  // its map page
    void ProcessUserInput(bool down, bool up, bool enter, bool back, std::int8_t leftRight);
    void ProcessMenuOptions(std::int8_t leftRight, bool& back, bool accept);
    void CheckSliderMovement(std::int32_t leftRight);
    void SwitchToNewScreen(std::int8_t screen);
    void SaveSettings() { saveRequested_ = true; }  // 0x57C660, written by the host
    void SetHelperText(std::int32_t id) { helperText_ = id; helperTextFadingAlpha_ = 300; }  // 0x57CD10
    void ResetHelperText() { helperText_ = 0; helperTextFadingAlpha_ = 300; }                  // 0x57CD30
    std::uint32_t GetNumberOfMenuOptions();
    // CMenuManager::StretchX / StretchY (0x5733E0, 0x573410): width * x, then / 640, in floats.
    float StretchX(const Screen& s, float x) const {
        return s.width == 640 ? x : static_cast<float>(s.width) * x * Screen::kInv640;
    }
    float StretchY(const Screen& s, float y) const {
        return s.height == 448 ? y : static_cast<float>(s.height) * y * Screen::kInv448;
    }

    void DrawBackground(DrawList& list, Font& font, const GxtText& text, Radar& radar, const Screen& screen,
                        const MenuInputs& in, const MenuWorld& world);
    void DrawStandardMenus(DrawList& list, Font& font, const GxtText& text, const Screen& screen, bool drawTitle);
    void PrintMap(DrawList& list, Font& font, const GxtText& text, Radar& radar, const Screen& screen,
                  const MenuInputs& in, const MenuWorld& world);
    void PrintStats(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const MenuInputs& in,
                    const MenuWorld& world);                                             // 0x574900
    void PrintBriefs(DrawList& list, Font& font, const Screen& screen, const MenuInputs& in,
                     const MenuWorld& world);                                            // 0x576320
    void DisplayHelperText(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const char* key);
    void SmallMessageScreen(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const char* key);
    void DrawWindow(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const Rect& rect,
                    const char* key, Rgba background);
    std::int32_t DisplaySlider(DrawList& list, const Screen& screen, float x, float y, float h1, float h2,
                               float length, float value, std::int32_t spacing);
    Vec2 MouseWorldPosScreenPos(Radar& radar, const Screen& screen);

    MenuSettings& settings_;
    std::array<MenuScreen, 44> screens_;
    std::vector<std::int32_t> audioEvents_;
    bool menuActive_{};
    bool dontDrawFrontEnd_{};
    bool quitRequested_{};
    bool gameNotLoaded_{};              // m_bGameNotLoaded (+0xE9)
    bool startUpRequested_{};           // m_bStartUpFrontEndRequested (+0x33)
    bool wantToRestart_{}, wantToLoad_{};
    bool saveMenuActive_{};             // m_bSaveMenuActive (+0x5F)
    bool onlySaveMenu_{};               // m_bOnlySaveMenu (+0xF4)
    bool hasPlayerCheated_{};
    bool radioRetuneInProgress_{};
    std::int8_t selectedSaveGame_{};    // m_nSelectedSaveGame (+0x15F)
    std::uint8_t selectedMissionPack_{};   // m_nSelectedMissionPack (+0x160)
    std::uint8_t missionPackGame_{};    // CGame::bMissionPackGame (0xB72910)
    bool loadWait_{}, deleteWait_{}, saveWait_{};   // 0xBA8284..6: the message screen was drawn once
    SaveSlots slots_;
    MenuFiles files_;
    Radar* radar_{};                    // the radar of the Process call in progress
    std::int8_t currentScreen_{kScreenInitial};
    std::int8_t prevScreen_{};
    std::int32_t currentItem_{};
    bool displayMouse_{};
    std::int32_t mouseX_{}, mouseY_{}, oldMouseX_{}, oldMouseY_{};
    // m_MouseInBounds (+0x1B00): 2 a row under the mouse; 6..15 the slider arrows DrawStandardMenus
    // sets, which the port does not draw (their held-button steps are not ported).
    static constexpr std::int32_t kHoverItem = 2;
    std::int32_t hoverOption_{};
    std::int32_t prevNumberScreen_{-1};
    std::uint32_t numberOfOptions_{};
    MapView map_;
    bool mapLegend_{};                  // m_bMapLegend
    bool viewRadar_{};                  // m_bViewRadar
    bool streamingWait_{};              // the byte at +0x5B that blocks map input
    std::uint32_t radarVisibilityChangeTime_{};
    // The exe gates map panning and zooming by 20 ms of pause-mode time (0x576B79) and fades the
    // helper text by 2 every 10 ms (0x57E2E2): at its 30 FPS limit both act once per frame. The
    // menu here runs every rendered frame, so both act once per 1/30 s of pause-mode time
    // instead (docs/notes/fixed-step.ru.md); a wheel notch waits for the next map action.
    static constexpr double kReferenceFrameMs = 1000.0 / 30.0;
    static std::uint32_t TakeReferenceFrames(double& clock, std::uint32_t now);
    double mapActionClock_{-1.0};
    bool pendingWheelUp_{}, pendingWheelDown_{};
    // The new game menu's map (ADR 0166, a deviation): every wheel notch counts, and a notch zooms
    // by kModernMapWheelStep on top of the 7 instead of 21. The classic menu keeps the exe's.
    bool modernMapZoom_{};
    std::int32_t pendingWheelNotches_{};  // up positive, collected between map actions
    static constexpr float kModernMapWheelStep = 63.0f;
    std::int32_t targetBlip_{};
    std::uint32_t slideLeftTime_{}, slideRightTime_{};
    std::int32_t helperText_{};         // m_HelperText (eHelperText)
    std::int32_t helperTextFadingAlpha_{300};
    double helperTextFadeClock_{-1.0};  // 0xBA82A0 (helper text updated time), see kReferenceFrameMs
    std::int32_t displayAntialiasing_{1};   // m_nDisplayAntialiasing; settings_.antialiasing is m_nPrefs
    std::uint32_t maxMultiSamplingLevels_{4};
    std::uint32_t antialiasingLevelCap_{4};
    bool silentPatchAntialiasing_{};
    bool saveRequested_{};
    bool graphicsModern_{true};
    bool graphicsModeChanged_{};
    bool graphicsScreenRequested_{};
    bool embedded_{};                   // a page shown inside the game menu
    std::uint32_t timeInMsPauseMode_{};
    MenuWorld world_;                   // this frame's world, for DrawStandardMenus
    // The stats and Brief pages.
    std::int8_t statsScrollDirection_{1};   // m_nStatsScrollDirection (+0x00), 1 by the constructor
    float statsScrollSpeed_{150.0f};        // m_fStatsScrollSpeed (+0x04)
    std::uint8_t selectedRow_{3};           // m_nSelectedRow (+0x08): the newest brief shown
    float statsScrollPosition_{-120.0f};    // 0x8CDFF4
    std::int8_t statsPreviousPage_{15};     // 0x8CDFF8
    // PrintStats moves the list when more than 40 ms of pause-mode time passed since the last
    // move (0x5749DA): at the exe's 30 FPS that is every second frame. The port moves it once per
    // two 1/30 s steps of pause-mode time instead, whatever the frame rate.
    double statsScrollClock_{-1.0};
    std::uint32_t statsScrollFrames_{};
    std::uint32_t briefArrowTime_{};        // 0xBA8278
    bool briefArrowsShown_{true};           // 0x8CDFF9
    sa::StatLineBuffers statLine_;          // gString, gString2 and 0xB794CC
};

// CMenuManager::DrawWindow (0x573EE0) with colour 0 and a background: the rectangle, then the
// title key in the gothic font above it. Rect is CRect's memory order (left, bottom, right, top).
SA_CORE_API void DrawMenuWindow(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const Rect& rect,
                                const char* key, Rgba background);

}
