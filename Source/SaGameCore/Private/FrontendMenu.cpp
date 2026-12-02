// CMenuManager (FrontEndMenuManager) of gta_sa.exe 1.0 US, written from its instructions and checked
// against them by tools/prepare_frontend_menu_oracle.py, prepare_frontend_input_oracle.py and
// prepare_menu_helper_oracle.py.
#include "FrontendMenu.h"
#include "Hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace sa::ui {

namespace {

enum Action : std::int8_t {
    kActionNa = 0, kActionText = 1, kActionBack = 2, kActionYes = 3, kActionNo = 4, kActionMenu = 5,
    kActionUserTracksScan = 6, kActionCtrlsJoypad = 7, kActionCtrlsFoot = 8, kActionCtrlsCar = 9,
    kActionNewGame = 10, kActionMissionPack = 11, kActionMissionPackGame = 12, kActionSaveSlot = 13,
    kActionStandardGame = 14, kAction15 = 15, kActionSaveGame = 18,
    kActionSkip = 20, kActionStat = 21, kActionFrameLimiter = 24, kActionSubtitles = 25, kActionWidescreen = 26,
    kActionBrightness = 27, kActionRadioVol = 28, kActionSfxVol = 29, kActionRadioEq = 30, kActionRadioRetune = 31,
    kActionRadioStation = 32, kActionShowLegend = 33, kActionRadarMode = 34, kActionHudMode = 35,
    kActionLangEnglish = 37, kActionLangSpanish = 41, kActionFxQuality = 42, kActionMipMapping = 43,
    kActionAntialiasing = 44, kActionMouseInvertY = 46, kActionPadInvertX1 = 47, kActionPadSwapAxis2 = 52,
    kActionQuit = 53, kActionMenuClose = 54, kActionPause = 55,
    kActionResolution = 56, kActionResetCfg = 57, kActionControlType = 58, kActionMouseSteering = 59,
    kActionMouseFly = 60, kActionDrawDist = 61, kActionMouseSens = 62, kActionUserTracksPlayMode = 63,
    kActionUserTracksAutoScan = 64, kActionStorePhotos = 65,
    // Not in the executable: the port's "Graphics: Original / Modern" entry (EnableGraphicsEntry).
    kActionPortGraphics = 100,
};
enum EntryType : std::int8_t { kTypeString = 0, kTypeSlot1 = 1, kTypeSlot8 = 8, kTypeMpack = 9, kTypeMouseJoypad = 10,
                               kTypeEnter = 11, kTypeOption = 12 };

// eAudioEvents the menu reports, and SCREEN_USER_TRACKS_OPTIONS.
constexpr std::int32_t kAudioFrontendStart = 0, kAudioFrontendSelect = 1, kAudioFrontendBack = 2,
                       kAudioFrontendHighlight = 3, kAudioFrontendError = 4, kAudioFrontendNoiseTest = 5,
                       kAudioFrontendRadioRetuneStop = 35;
constexpr std::int8_t kScreenUserTracksOptions = 26;

constexpr Rgba kMenuBg{0, 0, 0, 255};
constexpr Rgba kMenuShadow{0, 0, 0, 200};
constexpr Rgba kMenuTextNormal{74, 90, 107, 255};
constexpr Rgba kMenuTextSelected{172, 203, 241, 255};
constexpr Rgba kMenuTextLightGray{225, 225, 225, 255};
constexpr Rgba kMenuTextWhite{255, 255, 255, 255};
// eHelperText.
constexpr std::int32_t kHelperNone = 0, kHelperApply = 1, kHelperDefaults = 2, kHelperRestored = 3;
constexpr Rgba kMenuMapBackground{111, 137, 170, 255};
constexpr Rgba kMenuMapBorder{100, 100, 100, 255};

constexpr float kMapFrameLeft = 60.0f, kMapFrameRight = 580.0f, kMapFrameTop = 60.0f, kMapFrameBottom = 388.0f;
constexpr float kMapViewLeft = 64.0f, kMapViewRight = 576.0f, kMapViewTop = 64.0f, kMapViewBottom = 384.0f;
constexpr float kMapCentreX = 320.0f, kMapCentreY = 224.0f;

bool IsSlot(std::int8_t type) { return type >= kTypeSlot1 && type <= kTypeSlot8; }

// strncpy(to, from, 8) into a title or an item name of the table.
void CopyKey(char* to, const char* from) {
    std::size_t i = 0;
    for (; i < 8 && from[i]; ++i) {
        to[i] = from[i];
    }
    for (; i < 8; ++i) {
        to[i] = 0;
    }
}

}

FrontendMenu::FrontendMenu(MenuSettings& settings) : settings_(settings), screens_(DefaultMenuScreens()) {
    // LoadSettings reads m_nDisplayAntialiasing, then sets m_nPrefsAntialiasing to it.
    displayAntialiasing_ = settings_.antialiasing;
    mapLegend_ = settings_.mapLegend;
}

std::uint32_t FrontendMenu::GetNumberOfMenuOptions() {
    if (currentScreen_ == kScreenMap || currentScreen_ == kScreenBrief) {
        return 2;
    }
    if (prevNumberScreen_ == currentScreen_) {
        return numberOfOptions_;
    }
    std::uint32_t count = 0;
    for (const auto& item : screens_[currentScreen_].items) {
        if (!item.action) {
            break;
        }
        if (item.action != kActionText && item.action != kActionSkip) {
            ++count;
        }
    }
    prevNumberScreen_ = currentScreen_;
    numberOfOptions_ = count;
    return count;
}

void FrontendMenu::EnableGraphicsEntry() {
    // The Options page (FET_OPT): Controls, Audio, Display, Language, Back. The entry goes under
    // Language, laid out like it (30 units under the row before, centred), and before Back,
    // which keeps its own position. Not in the executable (docs/notes/graphics-settings.ru.md).
    auto& items = screens_[kScreenOptions].items;
    std::size_t back = 0;
    while (back < items.size() && items[back].action && items[back].action != kActionBack) {
        ++back;
    }
    if (back == 0 || back + 1 >= items.size() || items[back].action != kActionBack) {
        return; // not the layout of the 1.0 US table: leave the page as it is
    }
    for (std::size_t i = items.size() - 1; i > back; --i) {
        items[i] = items[i - 1];
    }
    MenuScreenItem entry{};
    entry.action = kActionPortGraphics;
    CopyKey(entry.name, "SA_GFX");
    entry.type = kTypeOption;
    entry.target = kScreenOptions;
    entry.align = items[back - 1].align;
    items[back] = entry;
    prevNumberScreen_ = -1;
}

void FrontendMenu::SwitchToNewScreen(std::int8_t screen) {
    prevScreen_ = currentScreen_;
    ResetHelperText();
    if (currentScreen_ == kScreenDisplay) {
        // 0x57369B: leaving the display page drops an antialiasing level that was not applied
        // (the video mode is the host's window).
        displayAntialiasing_ = settings_.antialiasing;
    }
    if (screen == kScreenGoBack) {
        // 0x5736D9: before a game exists the three screens under the main menu return to its
        // row they were entered from, not to the pause menu's.
        const std::int8_t from = currentScreen_;
        if (gameNotLoaded_ && from == kScreenStartGame) {
            currentItem_ = 0;
        } else if (gameNotLoaded_ && from == kScreenOptions) {
            currentItem_ = 1;
        } else if (gameNotLoaded_ && from == kScreenQuitAsk) {
            currentItem_ = 2;
        } else {
            currentItem_ = screens_[from].startEntry;
        }
        currentScreen_ = screens_[from].parent;
    } else if (screen) {
        currentItem_ = 0;
        currentScreen_ = screen;
    } else {
        const std::int8_t target = screens_[currentScreen_].items[currentItem_].target;
        currentItem_ = 0;
        currentScreen_ = target;
    }
    if (currentScreen_ == kScreenGameSave) {
        currentItem_ = 9;
    }
    if (prevScreen_ == kScreenAudio) {
        audioEvents_.push_back(kAudioStopRadio);
        audioEvents_.push_back(kAudioFrontendRadioRetuneStop);
    }
    if (currentScreen_ == kScreenAudio) {
        audioEvents_.push_back(kAudioStartRadio);
    }
    if (gameNotLoaded_) {
        // 0x5737D8: with no game to lose the questions are not asked.
        if (currentScreen_ == kScreenNewGameAsk) {
            missionPackGame_ = 0;
            DoSettingsBeforeStartingAGame();
            dontDrawFrontEnd_ = true;
        } else if (currentScreen_ == kScreenMissionPackAsk) {
            missionPackGame_ = selectedMissionPack_;
            DoSettingsBeforeStartingAGame();
            dontDrawFrontEnd_ = true;
        } else if (currentScreen_ == kScreenLoadGameAsk) {
            currentScreen_ = kScreenLoadFirstSave;
        }
    }
}

void FrontendMenu::DoSettingsBeforeStartingAGame() {
    // 0x573330. The executable also clears fourteen words at 0xB78E58, picks a random radio
    // station (0x4D9C10), calls CStats::UpdateRespectStat and CHud::SetZoneName and fades the
    // camera out and in: the host starts its game anew instead.
    if (menuActive_) {
        audioEvents_.push_back(kAudioReset);
    }
    dontDrawFrontEnd_ = true;
    wantToRestart_ = true;
    if (targetBlip_) {
        if (radar_) {
            radar_->ClearBlip(targetBlip_);
        }
        targetBlip_ = 0;
    }
    hasPlayerCheated_ = false;
}

void FrontendMenu::ProcessMissionPackNewGame() {
    // 0x57D520: MPACK<n>/MPACK.DAT in the user files are not read (mission packs are not
    // ported), so the list is empty and the question follows at once.
    selectedMissionPack_ = 0;
    SwitchToNewScreen(kScreenNewGameAsk);
    CopyKey(screens_[currentScreen_].items[0].name, missionPackGame_ ? "FESZ_MR" : "FESZ_QR");
}

void FrontendMenu::JumpToGenericMessageScreen(std::int8_t screen, const char* title, const char* message) {
    SwitchToNewScreen(screen);
    if (screen == kScreenGameSaved) {
        screens_[currentScreen_].items[1].target = kScreenStartGame;
    } else if (screen == kScreenGameLoaded) {
        screens_[currentScreen_].items[1].target = kScreenGameSave;
    }
    CopyKey(screens_[currentScreen_].title, title);
    CopyKey(screens_[currentScreen_].items[0].name, message);
}

void FrontendMenu::PopulateSlots() {
    if (files_.populateSlotInfo) {
        slots_ = files_.populateSlotInfo();
    }
}

void FrontendMenu::ProcessFileActions() {
    // Each action waits one frame, so its "please wait" screen is drawn before the file work.
    switch (currentScreen_) {
    case kScreenLoadFirstSave:
        if (!loadWait_) {
            loadWait_ = true;
            return;
        }
        loadWait_ = false;
        if (!(files_.checkSlotDataValid && files_.checkSlotDataValid(selectedSaveGame_))) {
            JumpToGenericMessageScreen(kScreenGameSaved, "FET_LG", "FES_LCE");
            return;
        }
        if (!gameNotLoaded_) {
            DoSettingsBeforeStartingAGame();
        }
        dontDrawFrontEnd_ = true;
        missionPackGame_ = 0;
        wantToLoad_ = true;
        return;
    case kScreenDeleteFinished:
        if (!deleteWait_) {
            deleteWait_ = true;
            return;
        }
        deleteWait_ = false;
        if (!(files_.deleteSlot && files_.deleteSlot(selectedSaveGame_))) {
            JumpToGenericMessageScreen(kScreenGameSaved, "FES_DEL", "FES_DEE");
            return;
        }
        PopulateSlots();
        SwitchToNewScreen(kScreenDeleteSuccess);
        currentItem_ = 1;
        return;
    case kScreenSaveDone1: {
        if (!saveWait_) {
            saveWait_ = true;
            return;
        }
        saveWait_ = false;
        // 0x578D99: a mission pack game needs its MPACK<n>/SCR.SCM; without mission packs
        // bMissionPackGame is 0 and the check passes.
        const bool written = files_.saveSlot && files_.saveSlot(selectedSaveGame_);
        PopulateSlots();
        if (written) {
            SwitchToNewScreen(kScreenSaveDone2);
        } else {
            JumpToGenericMessageScreen(kScreenGameLoaded, "FET_SG", "FES_CMP");
        }
        return;
    }
    default:
        return;
    }
}

bool FrontendMenu::LeaveFrontend() {
    if (!gameNotLoaded_ || (menuActive_ && !wantToLoad_)) {
        return false;
    }
    gameNotLoaded_ = false;
    return true;
}

bool FrontendMenu::LeaveFrontendWith(bool menuOpen) {
    if (!gameNotLoaded_ || (menuOpen && !wantToLoad_)) {
        return false;
    }
    gameNotLoaded_ = false;
    return true;
}

void FrontendMenu::MenuOpened(const MenuWorld& world, Radar& radar) {
    // The game menu opens: Initialise as CheckForMenuClosing does, the menu itself not shown.
    startUpRequested_ = false;
    dontDrawFrontEnd_ = false;
    onlySaveMenu_ = false;
    Initialise(world, radar);
    mapLegend_ = settings_.mapLegend;
}

void FrontendMenu::MenuClosed(Radar& radar) {
    // CheckForMenuClosing's closing side (0x576C88..), without the sounds the game menu makes.
    menuActive_ = false;
    embedded_ = false;
    hoverOption_ = 0;
    statsScrollSpeed_ = 150.0f;   // 0x576CDF
    SaveSettings();
    dontDrawFrontEnd_ = false;
    startUpRequested_ = false;
    saveMenuActive_ = false;
    onlySaveMenu_ = false;
    radar.SetMapView(nullptr);
}

void FrontendMenu::EmbedPage(std::int8_t screen) {
    if (embedded_ && menuActive_ && currentScreen_ == screen) {
        return;
    }
    menuActive_ = true;
    embedded_ = true;
    dontDrawFrontEnd_ = false;
    startUpRequested_ = false;
    prevScreen_ = currentScreen_;
    currentScreen_ = screen;
    if (screen == kScreenStats) {
        currentItem_ = std::clamp(currentItem_, 0, 7);
        statsPreviousPage_ = 15;   // the list starts again at -120 (PrintStats' page change)
    }
}

void FrontendMenu::LeaveEmbeddedPage() {
    menuActive_ = false;
    embedded_ = false;
}

void FrontendMenu::StartNewGame() {
    // kActionStandardGame (screen 6's Yes) and, before a game, SwitchToNewScreen's own call.
    selectedMissionPack_ = 0;
    missionPackGame_ = 0;
    const bool active = menuActive_;
    menuActive_ = true;   // DoSettingsBeforeStartingAGame resets the audio of an open menu
    DoSettingsBeforeStartingAGame();
    menuActive_ = active;
    dontDrawFrontEnd_ = false;
}

bool FrontendMenu::LoadGame(std::int32_t slot) {
    // Screen 13 in ProcessFileActions: the slot is checked, then the game is loaded.
    selectedSaveGame_ = static_cast<std::int8_t>(slot);
    if (!(files_.checkSlotDataValid && files_.checkSlotDataValid(selectedSaveGame_))) {
        return false;
    }
    if (!gameNotLoaded_) {
        const bool active = menuActive_;
        menuActive_ = true;
        DoSettingsBeforeStartingAGame();
        menuActive_ = active;
    }
    dontDrawFrontEnd_ = false;
    missionPackGame_ = 0;
    wantToLoad_ = true;
    return true;
}

bool FrontendMenu::DeleteGame(std::int32_t slot) {
    selectedSaveGame_ = static_cast<std::int8_t>(slot);
    const bool deleted = files_.deleteSlot && files_.deleteSlot(selectedSaveGame_);
    PopulateSlots();
    return deleted;
}

bool FrontendMenu::SaveGame(std::int32_t slot) {
    selectedSaveGame_ = static_cast<std::int8_t>(slot);
    const bool written = files_.saveSlot && files_.saveSlot(selectedSaveGame_);
    PopulateSlots();
    return written;
}

void FrontendMenu::QuitGame() {
    // DrawQuitGameScreen (screen 43).
    quitRequested_ = true;
    SaveSettings();
}

void FrontendMenu::Initialise(const MenuWorld& world, Radar& radar) {
    currentItem_ = 0;
    selectedSaveGame_ = 0;
    displayMouse_ = false;
    // m_fMapZoom = FRONTEND_MAP_RANGE_MAX, then the origin is pulled so the map covers the screen
    // (each test uses the origin before that axis was moved).
    map_.zoom = 1100.0f;
    const float yLow = map_.origin.y - 1100.0f, yHigh = map_.origin.y + 1100.0f;
    const float xLow = map_.origin.x - 1100.0f, xHigh = map_.origin.x + 1100.0f;
    if (xLow > 0.0f) map_.origin.x -= xLow;
    if (xHigh < 640.0f) map_.origin.x += 640.0f - xHigh;
    if (yLow > 0.0f) map_.origin.y -= yLow;
    if (yHigh < 448.0f) map_.origin.y += 448.0f - yHigh;
    selectedRow_ = 3;   // m_nSelectedRow (0x574531)
    radar.SetMapView(&map_);
    radar.SetMapCentreToPlayerCoords(world.radar);
    radar.SetMapView(nullptr);
    if (!onlySaveMenu_) {
        currentScreen_ = kScreenInitial;
        map_.mapLoaded = true;
        oldMouseX_ = oldMouseY_ = 0;
        displayMouse_ = false;
    }
    PopulateSlots();
    // CTimer::StartUserPause: the host pauses the game while Active().
}

void FrontendMenu::OpenAt(std::int8_t screen, const MenuWorld& world, Radar& radar) {
    if (!menuActive_) {
        menuActive_ = true;
        Initialise(world, radar);
    }
    currentScreen_ = kScreenPause;
    if (screen != kScreenPause && screen != kScreenInitial) {
        SwitchToNewScreen(screen);
    }
}

void FrontendMenu::CheckForMenuClosing(const MenuInputs& in, const MenuWorld& world, Radar& radar) {
    // Escape opens the menu and closes it from the pause, save and cheat-warning screens; the
    // main menu is none of them. Replays and the cutscene borders, which block it, are not ported.
    const bool escape = (!menuActive_ || currentScreen_ == kScreenPause || currentScreen_ == kScreenGameSave ||
                         currentScreen_ == kScreenWarningDontSave) && in.escJustPressed;
    if ((escape || dontDrawFrontEnd_ || startUpRequested_) && !world.radioRetuneInProgress) {
        if (currentScreen_ == kScreenSaveDone1 || currentScreen_ == kScreenDeleteFinished) {
            dontDrawFrontEnd_ = false;   // 0x576FCD: a file action in progress keeps the menu
            return;
        }
        // 0x576BFD: no start sound when a load closes the menu (nor when the byte at +0x35 is
        // set together with the start-up request; nothing ported sets it).
        if (!wantToLoad_) {
            audioEvents_.push_back(kAudioFrontendStart);
        }
        menuActive_ = !menuActive_;
        if (dontDrawFrontEnd_) {
            menuActive_ = false;
        }
        if (startUpRequested_) {
            menuActive_ = true;
        }
        if (!menuActive_) {
            audioEvents_.push_back(kAudioStopRadio);
            audioEvents_.push_back(kAudioFrontendRadioRetuneStop);
            hoverOption_ = 0;
            statsScrollSpeed_ = 150.0f;   // 0x576CDF
            SaveSettings();
            dontDrawFrontEnd_ = false;
            startUpRequested_ = false;
            saveMenuActive_ = false;
            onlySaveMenu_ = false;
            radar.SetMapView(nullptr);
        } else if (!onlySaveMenu_) {
            Initialise(world, radar);
        }
    }
    if (saveMenuActive_) {
        // 0x576EF1: the save menu a script asked for; after a cheat the warning comes first.
        audioEvents_.push_back(kAudioFrontendStart);
        saveMenuActive_ = false;
        menuActive_ = true;
        onlySaveMenu_ = true;
        Initialise(world, radar);
        currentItem_ = 0;
        if (hasPlayerCheated_) {
            startUpRequested_ = false;
            dontDrawFrontEnd_ = false;
            currentScreen_ = kScreenWarningDontSave;
            return;
        }
        currentScreen_ = kScreenGameSave;
    }
    startUpRequested_ = false;
    dontDrawFrontEnd_ = false;
}

void FrontendMenu::Process(const Screen& screen, const MenuInputs& in, const MenuWorld& world, Radar& radar) {
    timeInMsPauseMode_ = in.timeInMsPauseMode;
    maxMultiSamplingLevels_ = world.maxMultiSamplingLevels;
    antialiasingLevelCap_ = world.antialiasingLevelCap;
    silentPatchAntialiasing_ = world.silentPatchAntialiasing;
    radioRetuneInProgress_ = world.radioRetuneInProgress;
    radar_ = &radar;
    if (menuActive_) {
        // ProcessStreaming: the radar tiles are resident, so a waiting map is loaded at once.
        if (currentScreen_ == kScreenMap && map_.mapLoaded && streamingWait_) {
            streamingWait_ = false;
        }
        radar.SetMapView(&map_);
        UserInput(screen, in, radar);
        radar.SetMapView(nullptr);
        ProcessFileActions();
    }
    CheckForMenuClosing(in, world, radar);
    radar_ = nullptr;
}

Vec2 FrontendMenu::MouseWorldPosScreenPos(Radar& radar, const Screen& screen) {
    Vec2 r = radar.TransformRealWorldPointToRadarSpace(map_.mousePos);
    radar.LimitRadarPoint(r);
    return radar.TransformRadarPointToScreenSpace(r, screen);
}

std::uint32_t FrontendMenu::TakeReferenceFrames(double& clock, std::uint32_t now) {
    // How many 1/30 s frames of pause-mode time passed since the clock; a clock that is unset or
    // more than a second behind (the menu was closed) starts again at this frame.
    const double t = static_cast<double>(now);
    if (clock < 0.0 || t - clock > 1000.0 || t < clock) {
        clock = t;
        return 1;
    }
    std::uint32_t frames = 0;
    while (t - clock >= kReferenceFrameMs) {
        clock += kReferenceFrameMs;
        ++frames;
    }
    return frames;
}

void FrontendMenu::AdditionalOptionInput(const Screen& screen, const MenuInputs& in, Radar& radar, bool& up, bool& down) {
    if (currentScreen_ == kScreenStats) {
        return;   // 'S' writes stats.html (SaveStatsToFile, 0x57DDE0): not ported
    }
    if (currentScreen_ == kScreenBrief) {
        // 0x578C84: up shows older briefs while there are any, down newer ones down to the
        // newest four.
        const auto& briefs = world_.briefs ? &world_.briefs->Entries() : nullptr;
        if (in.upJustPressed && selectedRow_ < 0x13 && briefs && (*briefs)[selectedRow_ + 1].text) {
            ++selectedRow_;
            up = true;
        }
        if (in.downJustPressed && selectedRow_ > 3) {
            --selectedRow_;
            down = true;
        }
        return;
    }
    if (currentScreen_ == kScreenMap && !streamingWait_) {
        MapInput(screen, in, radar);
    }
}

void FrontendMenu::MapInput(const Screen& screen, const MenuInputs& in, Radar& radar) {
    // The map page of CMenuManager::AdditionalOptionInput (0x57740E..0x578C6A). The pad's
    // shoulder buttons, stick and d-pad and the blip legend panel on Space (CMenuSystem) are not
    // ported; neither are the script flags HideAllFrontEndMapBlips and bPlayerIsOffTheMap that
    // block the waypoint (never set here).
    pendingWheelUp_ |= in.wheelUp;
    pendingWheelDown_ |= in.wheelDown;
    pendingWheelNotches_ += (in.wheelUp ? 1 : 0) - (in.wheelDown ? 1 : 0);
    const bool act = TakeReferenceFrames(mapActionClock_, in.timeInMsPauseMode) > 0;  // 0x57764B: > 20 ms
    bool wheelIn = pendingWheelUp_ && act;
    bool wheelOut = pendingWheelDown_ && act;
    // The new menu: the notches of this action, each at the larger step (ADR 0166).
    float wheelStep = 21.0f;
    if (modernMapZoom_ && act) {
        wheelIn = pendingWheelNotches_ > 0;
        wheelOut = pendingWheelNotches_ < 0;
        const std::int32_t notches = pendingWheelNotches_ < 0 ? -pendingWheelNotches_ : pendingWheelNotches_;
        wheelStep = kModernMapWheelStep * static_cast<float>(notches);
    }
    if (act) {
        pendingWheelUp_ = pendingWheelDown_ = false;
        pendingWheelNotches_ = 0;
    }
    map_.drawingMap = true;
    radar.InitFrontEndMap();  // the radar state PrintMap leaves for the transforms
    const Vec2 before = map_.origin;
    const float edgeBottom = before.y - map_.zoom, edgeTop = map_.zoom + before.y;
    const float edgeLeft = before.x - map_.zoom, edgeRight = before.x + map_.zoom;
    // The frame's centre relative to the map, in units of the old zoom: zooming keeps it put.
    const float centreDx = kMapCentreX - before.x, centreDy = kMapCentreY - before.y;
    const float perZoom = 1.0f / map_.zoom;
    const float centreU = centreDx * perZoom, centreV = perZoom * centreDy;
    const auto marker = [&] { return MouseWorldPosScreenPos(radar, screen); };
    const auto zoomAboutCentre = [&] {
        map_.origin.x = map_.origin.x - (centreU * map_.zoom - centreDx);
        map_.origin.y = map_.origin.y - (centreV * map_.zoom - centreDy);
    };

    // 0x577493: T or the right button (not with the left held) sets the waypoint at the marker
    // or clears it.
    if (in.keyTJustPressed || (in.mouseRightJustPressed && !in.mouseLeftHeld)) {
        if (targetBlip_ == 0) {
            audioEvents_.push_back(kAudioFrontendSelect);
            targetBlip_ = radar.SetWaypoint(map_.mousePos);
        } else {
            audioEvents_.push_back(kAudioFrontendBack);
            radar.ClearBlip(targetBlip_);
            targetBlip_ = 0;
        }
    }
    // 0x5775E5: zoom in by 7, 28 on a wheel notch, up to 1100; the marker is walked back into
    // the view one unit at a time.
    if ((wheelIn || in.pageUpHeld) && act) {
        if (map_.zoom >= 1100.0f) {
            map_.zoom = 1100.0f;
        } else {
            map_.zoom = map_.zoom + 7.0f;
            if (wheelIn) map_.zoom = map_.zoom + wheelStep;
            if (modernMapZoom_ && map_.zoom > 1100.0f) map_.zoom = 1100.0f;  // several notches at once
            zoomAboutCentre();
        }
        for (Vec2 s = marker(); s.x > kMapViewRight; s = marker()) map_.mousePos.x = map_.mousePos.x - 1.0f;
        for (Vec2 s = marker(); s.x < kMapViewLeft; s = marker()) map_.mousePos.x = map_.mousePos.x + 1.0f;
        for (Vec2 s = marker(); s.y < kMapViewTop; s = marker()) map_.mousePos.y = map_.mousePos.y - 1.0f;
        for (Vec2 s = marker(); s.y > kMapViewBottom; s = marker()) map_.mousePos.y = map_.mousePos.y + 1.0f;
    }
    // 0x577946: zoom out by 7, 28 on a notch, down to 300.
    if ((wheelOut || in.pageDownHeld) && act) {
        if (map_.zoom <= 300.0f) {
            map_.zoom = 300.0f;
        } else {
            map_.zoom = map_.zoom - 7.0f;
            if (wheelOut) map_.zoom = map_.zoom - wheelStep;
            if (modernMapZoom_ && map_.zoom < 300.0f) map_.zoom = 300.0f;
            zoomAboutCentre();
        }
    }

    // 0x5779F5: the arrows push the marker (or the map) by a full axis; the mouse decides how.
    Vec2 s = marker();
    std::int16_t pushX = 0, pushY = 0;
    if (in.upHeld) pushY = -128;
    if (in.downHeld) pushY = 128;
    if (in.leftHeld) pushX = -128;
    if (in.rightHeld) pushX = 128;
    // With the pointer shown the marker moves 25 times faster, and the map only while dragging.
    const std::uint8_t speed = displayMouse_ ? 50 : 2;  // the marker's step per axis unit, times 7/128
    bool mapMoves = !displayMouse_;  // a push past the centre moves the map while it covers the frame
    bool follow = false;             // the marker walks to the pointer instead
    if (displayMouse_) {
        const float px = static_cast<float>(mouseX_), py = static_cast<float>(mouseY_);
        const bool inFrame = StretchY(screen, kMapFrameTop) < py && py < StretchY(screen, kMapFrameBottom) &&
                             StretchX(screen, kMapFrameLeft) < px && px < StretchX(screen, kMapFrameRight);
        if (inFrame) {
            s = marker();
            if (in.mouseLeftHeld) {
                // 0x577D43: dragging pushes by the pointer's distance from the screen's centre.
                mapMoves = true;
                const float halfX = StretchX(screen, kMapCentreX), halfY = StretchY(screen, kMapCentreY);
                if (mouseX_ < screen.width / 2) {
                    pushX = static_cast<std::int16_t>(-(128.0f - px / halfX * 128.0f));
                } else if (mouseX_ > screen.width / 2) {
                    pushX = static_cast<std::int16_t>((px - halfX) / halfX * 128.0f);
                }
                if (mouseY_ < screen.height / 2) {
                    pushY = static_cast<std::int16_t>(-(128.0f - py / halfY * 128.0f));
                } else if (mouseY_ > screen.height / 2) {
                    pushY = static_cast<std::int16_t>((py - halfY) / halfY * 128.0f);
                }
            } else {
                // 0x577F95: without the button the marker follows the pointer in steps of 14.
                follow = true;
                for (; px < StretchX(screen, s.x) && s.x > kMapViewLeft; s = marker()) {
                    map_.mousePos.x = map_.mousePos.x - 14.0f;
                }
                for (; StretchX(screen, s.x) < px && s.x < kMapViewRight; s = marker()) {
                    map_.mousePos.x = map_.mousePos.x - -14.0f;
                }
                for (; py < StretchY(screen, s.y) && s.y > kMapViewTop; s = marker()) {
                    map_.mousePos.y = map_.mousePos.y + 14.0f;
                }
                for (; StretchY(screen, s.y) < py && s.y < kMapViewBottom; s = marker()) {
                    map_.mousePos.y = map_.mousePos.y - 14.0f;
                }
            }
        }
    }
    if (!follow) {
        const float markerStep = static_cast<float>(speed * 7);
        const float axis = 1.0f / 128.0f;  // 0x858B88
        if (pushX > 0) {
            if (edgeRight <= kMapFrameRight || s.x < kMapCentreX || !mapMoves) {
                if (act && s.x < kMapViewRight) {
                    map_.mousePos.x = map_.mousePos.x - static_cast<float>(-pushX) * axis * markerStep;
                }
            } else {
                if (act) map_.origin.x = map_.origin.x - static_cast<float>(pushX) * axis * 7.0f;
                for (s = marker(); edgeRight > kMapFrameRight && s.x < kMapCentreX; s = marker()) {
                    map_.mousePos.x = map_.mousePos.x + 1.0f;
                }
            }
        }
        if (pushX < 0) {
            if (kMapFrameLeft <= edgeLeft || kMapCentreX < s.x || !mapMoves) {
                if (act && kMapViewLeft < s.x) {
                    map_.mousePos.x = static_cast<float>(pushX) * axis * markerStep + map_.mousePos.x;
                }
            } else {
                if (act) map_.origin.x = static_cast<float>(-pushX) * axis * 7.0f + map_.origin.x;
                for (s = marker(); edgeLeft < kMapFrameLeft && kMapCentreX < s.x; s = marker()) {
                    map_.mousePos.x = map_.mousePos.x - 1.0f;
                }
            }
        }
        if (pushY > 0) {
            if (edgeTop <= kMapFrameBottom || s.y < kMapCentreY || !mapMoves) {
                if (act && s.y < kMapViewBottom) {
                    map_.mousePos.y = map_.mousePos.y - static_cast<float>(pushY) * axis * markerStep;
                }
            } else {
                if (act) map_.origin.y = map_.origin.y - static_cast<float>(pushY) * axis * 7.0f;
                for (s = marker(); edgeTop > kMapFrameBottom && s.y < kMapCentreY; s = marker()) {
                    map_.mousePos.y = map_.mousePos.y - 1.0f;
                }
            }
        }
        if (pushY < 0) {
            if (kMapFrameTop <= edgeBottom || kMapCentreY < s.y || !mapMoves) {
                if (act && kMapViewTop < s.y) {
                    map_.mousePos.y = static_cast<float>(-pushY) * axis * markerStep + map_.mousePos.y;
                }
            } else {
                if (act) map_.origin.y = static_cast<float>(-pushY) * axis * 7.0f + map_.origin.y;
                for (s = marker(); edgeBottom < kMapFrameTop && kMapCentreY < s.y; s = marker()) {
                    map_.mousePos.y = map_.mousePos.y + 1.0f;
                }
            }
        }
    }

    // 0x578760: the map is pulled back over the whole frame, the marker kept within 3000.
    const float left = map_.origin.x - map_.zoom, right = map_.origin.x + map_.zoom;
    const float bottom = map_.origin.y - map_.zoom, top = map_.zoom + map_.origin.y;
    if (kMapFrameLeft < left) map_.origin.x = map_.origin.x - (left - kMapFrameLeft);
    if (right < kMapFrameRight) map_.origin.x = (kMapFrameRight - right) + map_.origin.x;
    if (kMapFrameTop < bottom) map_.origin.y = map_.origin.y - (bottom - kMapFrameTop);
    if (top < kMapFrameBottom) map_.origin.y = (kMapFrameBottom - top) + map_.origin.y;
    for (float* axisValue : {&map_.mousePos.x, &map_.mousePos.y}) {
        if (3000.0f < *axisValue) *axisValue = 3000.0f;
        if (*axisValue < -3000.0f) *axisValue = -3000.0f;
    }
    // 0x578BF0: L shows or hides the legend.
    if (in.keyLJustPressed) {
        mapLegend_ = !mapLegend_;
        settings_.mapLegend = mapLegend_;
    }
    map_.drawingMap = false;
}

void FrontendMenu::UserInput(const Screen& screen, const MenuInputs& in, Radar& radar) {
    const MenuKeys keys = ReadUserInput(screen, in, radar);
    ProcessUserInput(keys.down, keys.up, keys.enter, keys.back, keys.leftRight);
}

namespace {

// The slider rows: they take no click (0x57FF63) and repeat while left or right is held.
bool IsSliderAction(std::int8_t action) {
    return action == kActionBrightness || action == kActionRadioVol || action == kActionSfxVol ||
           action == kActionDrawDist || action == kActionMouseSens;
}

}

FrontendMenu::MenuKeys FrontendMenu::ReadUserInput(const Screen& screen, const MenuInputs& in, Radar& radar) {
    // CMenuManager::UserInput (0x57FD70) up to its ProcessUserInput call. The pad (cross,
    // triangle, d-pad, sticks) is not ported, nor the slider arrows under a held left button
    // (hover options 6..15, which the port's DrawStandardMenus never sets) and the control
    // redefinition screen (RedefineScreenUserInput: Escape leaves it).
    MenuKeys keys;
    auto& items = screens_[currentScreen_].items;
    const bool mouseMoved = oldMouseX_ != 0 && oldMouseY_ != 0 && (oldMouseX_ != mouseX_ || oldMouseY_ != mouseY_);
    if (!displayMouse_ && mouseMoved) {
        displayMouse_ = true;
    }
    // 0x57FDF0: the first row under the pointer (strictly inside its 26 units) takes the
    // highlight when the mouse moved; rows above it put a moved highlight back.
    const std::int8_t entered = static_cast<std::int8_t>(currentItem_);
    const float pointerY = static_cast<float>(mouseY_);
    for (std::int8_t row = 0; row < 12; ++row) {
        const MenuScreenItem& item = items[static_cast<std::size_t>(row)];
        if (item.action == kActionNa || item.action == kActionText) {
            continue;
        }
        const float top = static_cast<float>(static_cast<std::int16_t>(item.y));
        if (StretchY(screen, top) < pointerY && pointerY < StretchY(screen, top + 26.0f)) {
            if (mouseMoved) {
                currentItem_ = row;
                displayMouse_ = true;
            }
            if (!IsSliderAction(item.action)) {
                hoverOption_ = kHoverItem;
            }
            break;
        }
        if (displayMouse_) {
            currentItem_ = entered;
        }
    }
    if (displayMouse_ && currentItem_ != entered) {
        if (items[static_cast<std::size_t>(currentItem_)].action == kActionText) {
            ++currentItem_;
        }
        audioEvents_.push_back(kAudioFrontendHighlight);
    }
    oldMouseY_ = mouseY_;
    oldMouseX_ = mouseX_;
    mouseX_ = in.mouseX < 0 ? 0 : in.mouseX;
    mouseX_ = screen.width < mouseX_ ? screen.width : mouseX_;
    mouseY_ = in.mouseY < 0 ? 0 : in.mouseY;
    mouseY_ = screen.height < mouseY_ ? screen.height : mouseY_;

    if (currentScreen_ == kScreenControlsDefinition) {
        keys.back = in.escJustPressed;
    } else {
        if (GetNumberOfMenuOptions() > 1) {
            AdditionalOptionInput(screen, in, radar, keys.up, keys.down);
            if (in.downJustPressed || in.upJustPressed) {
                (in.downJustPressed ? keys.down : keys.up) = true;
                displayMouse_ = false;
            }
        }
        // 0x5800BB: Resume (the pause page's first row) on Enter's release, the rest on its press.
        const bool resume = currentItem_ == 0 && currentScreen_ == kScreenPause;
        if (resume ? in.enterJustReleased : in.enterJustPressed) {
            displayMouse_ = false;
            keys.enter = true;
        }
        // 0x580189: a row is chosen when the button comes up over it; on the map only below
        // the frame.
        if (in.mouseLeftJustReleased && hoverOption_ == kHoverItem) {
            if (currentScreen_ == kScreenMap) {
                keys.enter = keys.enter || StretchY(screen, kMapFrameBottom) < static_cast<float>(mouseY_);
            } else if (displayMouse_) {
                keys.enter = true;
            }
        }
        // 0x58021C: a slider (or the volume test) sounds on any change key.
        if (in.mouseLeftJustPressed || in.leftJustPressed || in.rightJustPressed || in.wheelUp || in.wheelDown) {
            const auto action = items[static_cast<std::size_t>(currentItem_)].action;
            if (action == kActionSfxVol) {
                audioEvents_.push_back(kAudioFrontendNoiseTest);
            } else if (IsSliderAction(action)) {
                audioEvents_.push_back(kAudioFrontendSelect);
            }
        }
        // 0x58035F: Escape goes back except on the top pages and the message screens.
        constexpr std::int8_t kNoBack[]{kScreenMainMenu, kScreenPause, kScreenGameSave, kScreenWarningDontSave,
                                        kScreenSaveDone1, kScreenDeleteFinished, kScreenEmpty};
        if (in.escJustPressed && std::find(std::begin(kNoBack), std::end(kNoBack), currentScreen_) == std::end(kNoBack)) {
            displayMouse_ = false;
            keys.back = true;
        }
        if (keys.down || keys.up || keys.enter) {
            keys.back = false;
        }
    }
    // 0x5803E0: a held arrow steps a slider (or a stats row) every 200 ms; its clock restarts
    // whenever 200 ms passed, slider or not.
    const auto repeat = [&](std::uint32_t& clock, std::int8_t step) {
        if (in.timeInMsPauseMode - clock > 200) {
            const auto action = items[static_cast<std::size_t>(currentItem_)].action;
            if (IsSliderAction(action) || action == kActionStat) {
                keys.leftRight = step;
            }
            clock = in.timeInMsPauseMode;
        }
    };
    if (in.leftHeld) {
        repeat(slideLeftTime_, -1);
    } else if (in.rightHeld) {
        repeat(slideRightTime_, 1);
    }
    if (currentScreen_ != kScreenMap) {
        if (in.wheelUp) {
            keys.leftRight = 1;
        } else if (in.wheelDown) {
            keys.leftRight = -1;
        }
    }
    if (in.rightJustPressed || in.leftJustPressed) {
        displayMouse_ = false;
        keys.leftRight = in.rightJustPressed ? 1 : -1;
    }
    // 0x58058F: an option page clicks when a row that is no slider, link or station changes.
    if (keys.leftRight != 0) {
        const std::int8_t page = currentScreen_;
        const bool optionsPage = page == kScreenAudio || page == kScreenUserTracksOptions || page == kScreenDisplay ||
                                 page == kScreenDisplayAdvanced || page == kScreenControllerSetup || page == kScreenMouse;
        const auto action = items[static_cast<std::size_t>(currentItem_)].action;
        constexpr std::int8_t kSilent[]{kActionBack, kActionMenu, kActionCtrlsJoypad, kActionCtrlsFoot, kActionCtrlsCar,
                                        kActionBrightness, kActionRadioVol, kActionSfxVol, kActionRadioStation,
                                        kActionResetCfg, kActionDrawDist, kActionMouseSens};
        if (optionsPage && std::find(std::begin(kSilent), std::end(kSilent), action) == std::end(kSilent)) {
            audioEvents_.push_back(kAudioFrontendSelect);
        }
    }
    return keys;
}

void FrontendMenu::ProcessUserInput(bool down, bool up, bool enter, bool back, std::int8_t leftRight) {
    if (currentScreen_ == kScreenEmpty) {
        return;
    }
    auto& items = screens_[currentScreen_].items;
    if (GetNumberOfMenuOptions() > 1 && down) {
        if (currentScreen_ != kScreenMap) {
            audioEvents_.push_back(kAudioFrontendHighlight);
        }
        ++currentItem_;
        while (currentItem_ < 12 && items[currentItem_].action == kActionSkip) {
            ++currentItem_;
        }
        if (currentItem_ >= kTypeOption || !items[currentItem_].action) {
            currentItem_ = items[0].action == kActionText ? 1 : 0;
        }
    }
    if (GetNumberOfMenuOptions() > 1 && up) {
        if (currentScreen_ != kScreenMap) {
            audioEvents_.push_back(kAudioFrontendHighlight);
        }
        const bool firstText = items[0].action == kActionText;
        if (currentItem_ <= (firstText ? 1 : 0)) {
            while (currentItem_ < kTypeEnter && items[currentItem_ + 1].action) {
                ++currentItem_;
            }
            while (items[currentItem_].action == kActionSkip) {
                --currentItem_;
            }
        } else {
            --currentItem_;
            while (items[currentItem_].action == kActionSkip) {
                --currentItem_;
            }
        }
    }
    if (enter) {
        ProcessMenuOptions(0, back, true);
        if (!back) {
            // 0x57B67C: a slot that holds no game answers with the error sound, except in the
            // save menu.
            const auto type = screens_[currentScreen_].items[currentItem_].type;
            const bool refused = !onlySaveMenu_ && IsSlot(type) && slots_[currentItem_ - 1].state != kSlotFilled;
            audioEvents_.push_back(refused ? kAudioFrontendError : kAudioFrontendSelect);
        }
    }
    if (leftRight && screens_[currentScreen_].items[currentItem_].type == kTypeOption) {
        ProcessMenuOptions(leftRight, back, false);
        CheckSliderMovement(leftRight);
    }
    if (back) {
        // 0x57B719: m_bAudioRetuneInProgress (+0x1AE9) is set by DrawFrontEnd while the radio
        // is not retuning; during a retune Back is refused.
        if (radioRetuneInProgress_) {
            audioEvents_.push_back(kAudioFrontendError);
        } else {
            audioEvents_.push_back(kAudioFrontendBack);
            SwitchToNewScreen(kScreenGoBack);
        }
    }
}

void FrontendMenu::CheckSliderMovement(std::int32_t leftRight) {
    switch (screens_[currentScreen_].items[currentItem_].action) {
    case kActionBrightness:
        settings_.brightness = std::clamp(static_cast<std::int32_t>(leftRight * (363.0f / 15.0f) + settings_.brightness), 0, 384);
        break;
    case kActionRadioVol:
        settings_.radioVolume = static_cast<std::uint8_t>(std::clamp(4 * leftRight + settings_.radioVolume, 0, 64));
        break;
    case kActionSfxVol:
        settings_.sfxVolume = static_cast<std::uint8_t>(std::clamp(4 * leftRight + settings_.sfxVolume, 0, 64));
        break;
    case kActionDrawDist: {
        constexpr float step = 7.0f / 128.0f;
        const float next = leftRight <= 0 ? settings_.drawDistance - step : settings_.drawDistance + step;
        settings_.drawDistance = std::clamp(next, 0.925f, 1.8f);
        break;
    }
    case kActionMouseSens:
        settings_.mouseAccelHorizontal = std::fmin(
            std::fmax(leftRight * (1.0f / 200.0f) / 15.0f + settings_.mouseAccelHorizontal, 1.0f / 3200.0f), 1.0f / 200.0f);
        break;
    default:
        return;
    }
    SaveSettings();
}

void FrontendMenu::ProcessMenuOptions(std::int8_t leftRight, bool& back, bool accept) {
    MenuScreenItem& item = screens_[currentScreen_].items[currentItem_];
    switch (item.action) {
    // ProcessPCMenuOptions (0x57CD50).
    case kActionCtrlsJoypad:
        SwitchToNewScreen(settings_.controlMethod == 0 ? kScreenMouse : kScreenJoypad);
        return;
    case kActionCtrlsFoot:
    case kActionCtrlsCar:
        SwitchToNewScreen(kScreenControlsDefinition);
        return;
    case kActionFrameLimiter: settings_.frameLimiter = !settings_.frameLimiter; SaveSettings(); return;
    case kActionRadarMode:
        settings_.radarMode = settings_.radarMode + 1;
        if (settings_.radarMode < 0) settings_.radarMode = 2;
        else if (settings_.radarMode >= 3) settings_.radarMode = 0;
        SaveSettings();
        return;
    case kActionLangEnglish:
    case kActionLangSpanish: {
        const auto language = static_cast<std::uint8_t>(item.action - kActionLangEnglish);
        if (settings_.language != language) {
            settings_.language = language; // the GXT is not reloaded: only American text is ported
            SaveSettings();
        }
        return;
    }
    case kActionFxQuality:
        settings_.fxQuality = settings_.fxQuality + 1;
        if (settings_.fxQuality >= 4) settings_.fxQuality = 0;
        SaveSettings();
        return;
    case kActionMipMapping:
        // 0x57CFA2: only before a game exists (RwTextureSetMipmapping is the host's).
        if (gameNotLoaded_) {
            settings_.mipMapping = !settings_.mipMapping;
            SaveSettings();
        }
        return;
    case kActionAntialiasing:
        // 0x57D0C6: Enter applies the shown level (m_nPrefsAntialiasing, then
        // RwD3D9ChangeMultiSamplingLevels, SetVideoMode and SaveSettings); left and right only
        // change the shown level, 1 .. min(4, RwD3D9EngineGetMaxMultiSamplingLevels()), the
        // maximum compared unsigned. The cap of 4 is MenuWorld::antialiasingLevelCap.
        if (accept) {
            if (displayAntialiasing_ != settings_.antialiasing) {
                settings_.antialiasing = displayAntialiasing_;
                SaveSettings();
            }
        } else {
            // With SilentPatch both hooked calls return the same level count and the cap is gone.
            const std::uint32_t top = silentPatchAntialiasing_
                ? SilentPatchMaxMultiSamplingLevels(maxMultiSamplingLevels_)
                : antialiasingLevelCap_ != 0 && maxMultiSamplingLevels_ > antialiasingLevelCap_
                ? antialiasingLevelCap_ : maxMultiSamplingLevels_;
            if (leftRight > 0) {
                ++displayAntialiasing_;
                if (static_cast<std::uint32_t>(displayAntialiasing_) > top) {
                    displayAntialiasing_ = 1;
                }
            } else if (--displayAntialiasing_ < 1) {
                displayAntialiasing_ = static_cast<std::int32_t>(top);
            }
        }
        return;
    case kActionMouseInvertY: settings_.invertMouseY = !settings_.invertMouseY; SaveSettings(); return;
    case kActionQuit: SwitchToNewScreen(kScreenEmpty); return;
    case kActionMenuClose: dontDrawFrontEnd_ = true; return;
    case kActionPause: SwitchToNewScreen(kScreenGoBack); return;
    case kActionResolution: return; // video modes are the host's window
    case kActionResetCfg: {
        const std::int8_t target = screens_[currentScreen_].items[2].target;
        // SetDefaultPreferences (0x573AE0) is not ported: the settings stay as they are.
        SaveSettings();
        SwitchToNewScreen(target);
        SetHelperText(kHelperDefaults);
        return;
    }
    case kActionControlType: settings_.controlMethod = settings_.controlMethod == 0 ? 1 : 0; SaveSettings(); return;
    case kActionMouseSteering:
        if (settings_.controlMethod == 0) {
            settings_.mouseSteering = !settings_.mouseSteering;
            SaveSettings();
        }
        return;
    case kActionMouseFly:
        if (settings_.controlMethod == 0) {
            settings_.mouseFlying = !settings_.mouseFlying;
            SaveSettings();
        }
        return;
    case kActionUserTracksAutoScan: settings_.tracksAutoScan = !settings_.tracksAutoScan; SaveSettings(); return;
    case kActionStorePhotos: settings_.savePhotos = !settings_.savePhotos; SaveSettings(); return;
    case kActionPortGraphics:
        // Not in the executable (docs/notes/graphics-settings.ru.md): left or right switches
        // Original and Modern; Enter on Modern opens the port's graphics screen, on Original
        // switches to Modern.
        if (accept && graphicsModern_) {
            graphicsScreenRequested_ = true;
        } else {
            graphicsModern_ = !graphicsModern_;
            graphicsModeChanged_ = true;
        }
        return;
    // ProcessMenuOptions (0x576FE0).
    case kActionBack: back = true; return;
    case kActionYes:
    case kActionNo:
    case kActionMenu: SwitchToNewScreen(item.target); return;
    case kActionNewGame: ProcessMissionPackNewGame(); return;
    case kActionMissionPack:
        // The pack of this row; the list is empty (ProcessMissionPackNewGame).
        selectedMissionPack_ = 0;
        SwitchToNewScreen(kScreenMissionPackAsk);
        return;
    case kActionMissionPackGame:
        missionPackGame_ = selectedMissionPack_;
        DoSettingsBeforeStartingAGame();
        return;
    case kActionSaveSlot:
        // 0x577065: a slot of the load screen that holds a game, or of the delete screen that
        // is not free, goes to its question.
        if (IsSlot(item.type)) {
            selectedSaveGame_ = static_cast<std::int8_t>(currentItem_ - 1);
            const std::int32_t state = slots_[selectedSaveGame_].state;
            if (currentScreen_ == kScreenLoadGame) {
                if (state != kSlotFree && state != kSlotCorrupted) {
                    SwitchToNewScreen(kScreenLoadGameAsk);
                }
            } else if (currentScreen_ == kScreenDeleteGame && state != kSlotFree) {
                SwitchToNewScreen(kScreenDeleteGameAsk);
            }
        }
        return;
    case kActionStandardGame:
        missionPackGame_ = 0;
        DoSettingsBeforeStartingAGame();
        dontDrawFrontEnd_ = true;
        return;
    case kAction15: dontDrawFrontEnd_ = true; return;
    case kActionSaveGame:
        if (IsSlot(item.type)) {
            selectedSaveGame_ = static_cast<std::int8_t>(currentItem_ - 1);
            SwitchToNewScreen(kScreenSaveWriteAsk);
        }
        return;
    case kActionSubtitles: settings_.subtitles = !settings_.subtitles; SaveSettings(); return;
    case kActionWidescreen: settings_.widescreen = !settings_.widescreen; SaveSettings(); return;
    case kActionRadioEq: settings_.radioEq = !settings_.radioEq; SaveSettings(); return;
    case kActionRadioRetune: settings_.radioAutoSelect = !settings_.radioAutoSelect; SaveSettings(); return;
    case kActionStat: {
        // 0x577108: Right starts or stops the scroll up, anything else the scroll down; a
        // second press while it runs at 150 makes it fast (20).
        const bool up = leftRight == 1;
        const bool stopped = statsScrollSpeed_ == 0.0f;
        if (up ? statsScrollDirection_ == 0 : statsScrollDirection_ != 0) {
            statsScrollSpeed_ = stopped ? 150.0f : 0.0f;
        } else if (stopped) {
            statsScrollSpeed_ = 150.0f;
        } else if (statsScrollSpeed_ == 150.0f) {
            statsScrollSpeed_ = 20.0f;
        }
        statsScrollDirection_ = up ? 1 : 0;
        return;
    }
    case kActionShowLegend:
        mapLegend_ = !mapLegend_;
        settings_.mapLegend = mapLegend_;
        return;
    case kActionHudMode: settings_.hud = !settings_.hud; SaveSettings(); return;
    case kActionUserTracksPlayMode:
        SaveSettings();   // 0x57D3F6: m_nPrefsRadioMode itself is not ported
        return;
    default:
        if (item.action >= kActionPadInvertX1 && item.action <= kActionPadSwapAxis2) {
            SaveSettings();   // 0x57D1D0: the pad inversion flags themselves are not ported
        }
        return; // the radio station list: not ported
    }
}

std::int32_t FrontendMenu::DisplaySlider(DrawList& list, const Screen& screen, float x, float y, float h1, float h2,
                                         float length, float value, std::int32_t spacing) {
    const float maxHeight = std::max(h1, h2);
    std::int32_t lastActive = 0;
    for (int i = 0; i < 16; ++i) {
        const float index = static_cast<float>(i);
        const float barX = x + index * length * (1.0f / 16.0f);
        const float free = (h1 * (16.0f - index) + h2 * index) * (1.0f / 16.0f);
        const bool active = index * (1.0f / 16.0f) + (1.0f / 32.0f) < value;
        if (active) {
            lastActive = static_cast<std::int32_t>(barX);
        }
        const Rect bar{barX, y + maxHeight - free, barX + static_cast<float>(spacing), y + maxHeight};
        list.Rectangle({bar.x1 + StretchX(screen, 2.0f), bar.y1 + StretchY(screen, 2.0f), bar.x2 + StretchX(screen, 2.0f),
                        bar.y2 + StretchY(screen, 2.0f)}, kMenuShadow);
        list.Rectangle(bar, active ? kMenuTextSelected : kMenuTextNormal);
    }
    return lastActive;
}

void FrontendMenu::DrawWindow(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const Rect& rect,
                              const char* key, Rgba background) {
    DrawMenuWindow(list, font, text, screen, rect, key, background);
}

void DrawMenuWindow(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const Rect& rect,
                    const char* key, Rgba background) {
    list.Rectangle(rect, background);
    if (key && *key) {
        font.SetWrapx(rect.x2);
        font.SetColor(kMenuTextLightGray);
        font.SetDropColor(kMenuBg);
        font.SetEdge(2);
        font.SetOrientation(FontAlign::Left);
        font.SetFontStyle(FontStyle::Gothic);
        font.SetScale(screen.StretchX(1.0f), screen.StretchY(1.4f));
        font.PrintString(list, rect.x1 + screen.StretchX(10.0f), std::min(rect.y1, rect.y2) - screen.StretchY(16.0f),
                         text.Get(key));
    }
}

// 0x57E2DA..0x57E466. A helper other than 0 and 1 fades by 2 a step (the exe's step is a frame
// once 10 ms of pause-mode time passed; the port counts 30 FPS reference frames) and, below 1, is
// cleared with its alpha back at 300; the alpha drawn is at most 255. Helpers 1..6 name their own
// text (4..6, the user-track scan and stats-saved messages, this port does not raise); otherwise the
// item's action picks the hint (jump table 0x57E484 on action - 2), and the rest fall back to the
// page's: save on page 0, adjust elsewhere, 2 instead of 10 from the bottom on the map page (5).
MenuHelperTextChoice ChooseMenuHelperText(std::int32_t& helper, std::int32_t& fadingAlpha, std::int32_t fadeSteps,
                                          std::int32_t action, std::int32_t page) {
    MenuHelperTextChoice choice;
    if (helper != kHelperNone && helper != kHelperApply) {
        fadingAlpha -= 2 * fadeSteps;
        if (fadingAlpha < 1) {
            helper = kHelperNone;
            fadingAlpha = 300;
        }
        choice.alpha = static_cast<std::uint8_t>(fadingAlpha > 255 ? 255 : fadingAlpha);
    }
    static constexpr const char* kHelperKeys[] = {"FET_APP", "FET_HRD", "FET_RSO", "FEA_SCF", "FEA_SCS", "FET_STS"};
    if (helper >= 1 && helper <= 6) {
        choice.key = kHelperKeys[helper - 1];
        return choice;
    }
    switch (action) {
    case kActionBack:
        choice.key = "FEH_BPO";
        break;
    case kActionMenu:
    case kActionCtrlsJoypad:
    case kActionCtrlsFoot:
    case kActionCtrlsCar:
        choice.key = "FEH_JMP";
        break;
    case kActionUserTracksScan:
        choice.key = "FEH_SNC";
        break;
    case kActionResolution:
        choice.key = "FET_MIG";
        break;
    default:
        choice.key = page == 0 ? "FEH_SSA" : "FET_MIG";
        if (page == kScreenMap) {
            choice.fromBottom = 2.0f;
        }
        break;
    }
    return choice;
}

void FrontendMenu::DisplayHelperText(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const char* key) {
    font.SetScale(StretchX(screen, 0.4f), currentScreen_ == kScreenMap ? StretchY(screen, 0.5f) : StretchY(screen, 0.6f));
    font.SetFontStyle(FontStyle::Menu);
    font.SetOrientation(FontAlign::Right);
    font.SetEdge(0);
    const float x = StretchX(screen, 610.0f);
    float y = screen.FromBottom(10.0f);
    const GxtChar* message;
    if (key) {
        message = text.Get(key);
        font.SetColor(kMenuTextWhite);
    } else {
        const auto steps = static_cast<std::int32_t>(
            helperText_ != kHelperNone && helperText_ != kHelperApply
                ? TakeReferenceFrames(helperTextFadeClock_, timeInMsPauseMode_)
                : 0);
        const MenuHelperTextChoice choice = ChooseMenuHelperText(
            helperText_, helperTextFadingAlpha_, steps, screens_[currentScreen_].items[currentItem_].action, currentScreen_);
        font.SetColor({255, 255, 255, choice.alpha});
        y = screen.FromBottom(choice.fromBottom);
        message = text.Get(choice.key);
    }
    font.PrintStringFromBottom(list, x, y, message);
}

void FrontendMenu::SmallMessageScreen(DrawList& list, Font& font, const GxtText& text, const Screen& screen, const char* key) {
    font.SetBackground(false, false);
    font.SetProportional(true);
    font.SetFontStyle(FontStyle::Subtitles);
    font.SetCentreSize(screen.StretchX(430.0f));
    font.SetOrientation(FontAlign::Center);
    font.SetColor(HudRgb(kHudLightGray));
    font.SetDropShadowPosition(0);
    font.SetScale(StretchX(screen, 0.56f), StretchY(screen, 1.0f));
    list.Rectangle({StretchX(screen, 95.0f), StretchY(screen, 125.0f), screen.FromRight(95.0f), screen.FromBottom(165.0f)}, kMenuBg);
    float y = StretchY(screen, 190.0f);
    const auto lines = font.GetNumberLines(StretchX(screen, 320.0f), StretchX(screen, 135.0f), text.Get(key));
    if (lines > 1) {
        y = StretchY(screen, static_cast<float>(200 - lines * 9));
    }
    font.PrintString(list, StretchX(screen, 320.0f), y, text.Get(key));
}

void FrontendMenu::PrintMap(DrawList& list, Font& font, const GxtText& text, Radar& radar, const Screen& screen,
                            const MenuInputs& in, const MenuWorld& world) {
    if (in.keyZ) {
        map_.mapLoaded = false;
        displayMouse_ = false;
    }
    map_.drawingMap = true;
    radar.InitFrontEndMap();
    if (!map_.mapLoaded) {
        map_.origin = {320.0f, 206.0f};
        map_.zoom = 140.0f;
        Vec2 r = radar.TransformRealWorldPointToRadarSpace(world.radar.playerCentre);
        radar.LimitRadarPoint(r);
        const Vec2 s = radar.TransformRadarPointToScreenSpace(r, screen);
        const float dx = s.x - map_.origin.x, dy = s.y - map_.origin.y;
        constexpr float kBoundary = 140.0f;
        if (dx > kBoundary) map_.zoom -= dx - kBoundary;
        else if (dx < -kBoundary) map_.zoom -= -kBoundary - dx;
        else if (dy > kBoundary) map_.zoom -= dy - kBoundary;
        else if (dy < -kBoundary) map_.zoom -= -kBoundary - dy;
        map_.zoom = std::max(map_.zoom, 70.0f);
    }
    const float tileX = map_.zoom / 6.0f, tileY = map_.zoom / 5.0f;
    const Rect area{StretchX(screen, 60.0f), StretchY(screen, 60.0f), StretchX(screen, 580.0f), StretchY(screen, 388.0f)};
    const Vec2 offset{StretchX(screen, map_.origin.x - map_.zoom), StretchY(screen, map_.origin.y - map_.zoom)};
    if (map_.mapLoaded) {
        if (in.timeInMsPauseMode - radarVisibilityChangeTime_ > 400) {
            viewRadar_ = true;
        }
    } else {
        radarVisibilityChangeTime_ = in.timeInMsPauseMode;
        viewRadar_ = false;
    }
    if (map_.mapLoaded) {
        const Rect whole{0.0f, 0.0f, screen.Width(), screen.Height()};
        if (viewRadar_) {
            list.Rectangle(whole, kMenuMapBackground);
            const float sx = StretchX(screen, tileX), sy = StretchY(screen, tileX);
            for (int x = 0; x < 12; ++x) {
                for (int y = 0; y < 12; ++y) {
                    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
                    if (area.x1 - sx < fx * sx + offset.x && area.y1 - sy < fy * sy + offset.y &&
                        area.x2 + sx > (fx + 1.0f) * sx + offset.x && area.y2 + sy > (fy + 1.0f) * sy + offset.y) {
                        radar.DrawRadarSectionMap(list, x, y,
                            {sx * fx + offset.x, sy * fy + offset.y, sx * (fx + 1.0f) + offset.x, sy * (fy + 1.0f) + offset.y});
                    }
                }
            }
        } else {
            list.Rectangle(whole, kMenuBg);
            SmallMessageScreen(list, font, text, screen, "FEM_PWT");
            streamingWait_ = true;
        }
    } else {
        list.Rectangle({StretchX(screen, map_.origin.x - 145.0f), StretchY(screen, map_.origin.y - 145.0f),
                        StretchX(screen, map_.origin.x + 145.0f), StretchY(screen, map_.origin.y + 145.0f)}, kMenuMapBorder);
        list.Rectangle({StretchX(screen, map_.origin.x - 141.0f), StretchY(screen, map_.origin.y - 141.0f),
                        StretchX(screen, map_.origin.x + 141.0f), StretchY(screen, map_.origin.y + 141.0f)}, kMenuBg);
        list.Rectangle({StretchX(screen, map_.origin.x - 140.0f), StretchY(screen, map_.origin.y - 140.0f),
                        StretchX(screen, map_.origin.x + 140.0f), StretchY(screen, map_.origin.y + 140.0f)}, kMenuMapBackground);
        list.Sprite(kFrontendMap, {StretchX(screen, map_.origin.x - map_.zoom), StretchY(screen, map_.origin.y - map_.zoom),
                                   StretchX(screen, map_.origin.x + map_.zoom), StretchY(screen, map_.origin.y + map_.zoom)},
                    {255, 255, 255, 255});
    }
    if (viewRadar_ || !map_.mapLoaded) {
        GangOverlayInputs overlay = world.gangOverlay;
        overlay.timeInMsPauseMode = in.timeInMsPauseMode;
        radar.DrawRadarGangOverlay(list, screen, overlay, true);
        if (world.zonesRevealed < 80 && world.zonesVisited) {
            const float sx = StretchX(screen, tileY), sy = StretchY(screen, tileY);
            for (int x = 0; x < 10; ++x) {
                for (int y = 0; y < 10; ++y) {
                    if (!world.zonesVisited[x * 10 + y]) {
                        const float fx = static_cast<float>(x), fy = static_cast<float>(y);
                        list.Rectangle({sx * fx + offset.x, sy * fy + offset.y, sx * (fx + 1.0f) + offset.x,
                                        sy * (fy + 1.0f) + offset.y}, {111, 137, 170, 200});
                    }
                }
            }
        }
        RadarInputs radarIn = world.radar;
        radarIn.timeInMsPauseMode = in.timeInMsPauseMode;
        map_.mouseX = mouseX_;
        map_.mouseY = mouseY_;
        map_.displayMouse = displayMouse_;
        map_.mouseLeftButton = in.mouseLeftHeld;
        radar.DrawBlips(list, screen, radarIn);
    }
    if (map_.mapLoaded) {
        list.Rectangle({0.0f, 0.0f, screen.Width(), area.y1}, kMenuMapBorder);
        list.Rectangle({0.0f, area.y2, screen.Width(), screen.Height()}, kMenuMapBorder);
        list.Rectangle({0.0f, 0.0f, area.x1, screen.Height()}, kMenuMapBorder);
        list.Rectangle({area.x2, 0.0f, screen.Width(), screen.Height()}, kMenuMapBorder);
        list.Rectangle({0.0f, 0.0f, screen.Width(), area.y1 - StretchY(screen, 4.0f)}, kMenuBg);
        list.Rectangle({0.0f, area.y2 + StretchY(screen, 4.0f), screen.Width(), screen.Height()}, kMenuBg);
        list.Rectangle({0.0f, 0.0f, area.x1 - StretchX(screen, 4.0f), screen.Height()}, kMenuBg);
        list.Rectangle({area.x2 + StretchX(screen, 4.0f), 0.0f, screen.Width(), screen.Height()}, kMenuBg);
    }
    if (viewRadar_) {
        if (world.zonesRevealed >= 80 || ((world.zoneUnlocked && world.zoneUnlocked(map_.mousePos)) && !in.mouseLeftHeld)) {
            font.SetFontStyle(FontStyle::Pricedown);
            font.SetWrapx(640.0f);
            font.SetDropColor(kMenuBg);
            font.SetScale(StretchX(screen, 0.8f), StretchY(screen, 0.8f));
            font.SetColor(kMenuTextLightGray);
            font.SetEdge(2);
            font.SetOrientation(FontAlign::Right);
            if (world.placeName) {
                font.PrintString(list, area.x2 - StretchX(screen, 30.0f), area.y2 - StretchY(screen, 30.0f),
                                 world.placeName(map_.mousePos));
            }
        }
        if (mapLegend_) {
            const auto& legend = radar.Legend();
            const int counter = static_cast<int>(legend.size());
            const int iterations = (counter - 1) / 2 + 3;
            float y = StretchY(screen, 100.0f);
            if (iterations > 0) {
                y += StretchY(screen, 19.0f) * static_cast<float>(iterations);
            }
            DrawWindow(list, font, text, screen, {StretchX(screen, 95.0f), StretchY(screen, 100.0f), StretchX(screen, 550.0f), y},
                       "FE_MLG", {0, 0, 0, 190});
            font.SetWrapx(screen.Width() - 40.0f);
            font.SetRightJustifyWrap(84.0f);
            font.SetDropShadowPosition(1);
            font.SetDropColor(kMenuBg);
            font.SetOrientation(FontAlign::Left);
            font.SetFontStyle(FontStyle::Menu);
            font.SetScale(StretchX(screen, 0.3f), StretchY(screen, 0.55f));
            font.SetColor(kMenuTextSelected);
            float cy = StretchY(screen, 127.0f), cx = StretchX(screen, 160.0f);
            const int mid = (counter - 1) / 2;
            for (int i = 0; i < counter; ++i) {
                radar.DrawLegend(list, font, text, screen, static_cast<int>(cx), static_cast<int>(cy), legend[i]);
                if (i == mid) {
                    cx = StretchX(screen, 350.0f);
                    cy = StretchY(screen, 127.0f);
                } else {
                    cy += StretchY(screen, 19.0f);
                }
            }
        }
    }
    map_.drawingMap = false;
    font.SetWrapx(screen.Width() - 10.0f);
    font.SetRightJustifyWrap(10.0f);
    if (map_.mapLoaded && !embedded_) {
        DisplayHelperText(list, font, text, screen, "FEH_MPH");
    }
    map_.mapLoaded = true;
}

namespace {

// The stats and Brief pages' screen scaling: the value itself at 640 x 448, else the screen size
// times the image's constant (a / 640 or a / 448 as a float), rounded as the x87 does at PC 24.
float PageX(const Screen& s, float a) {
    return s.width == 640 ? a : static_cast<float>(static_cast<float>(s.width) * static_cast<float>(a / 640.0));
}
float PageY(const Screen& s, float a) {
    return s.height == 448 ? a : static_cast<float>(static_cast<float>(s.height) * static_cast<float>(a / 448.0));
}

}

void FrontendMenu::PrintStats(DrawList& list, Font& font, const GxtText& text, const Screen& screen,
                              const MenuInputs& in, const MenuWorld& world) {
    if (!world.stats) {
        return;
    }
    // 0x57490B: the page is the selected item, at most 8.
    const std::uint8_t page = static_cast<std::uint8_t>(currentItem_ < 8 ? currentItem_ : 8);
    if (statsPreviousPage_ != static_cast<std::int8_t>(page)) {
        statsScrollPosition_ = -120.0f;
        statsPreviousPage_ = static_cast<std::int8_t>(page);
    }
    const std::int32_t count = sa::ConstructStatLine(*world.stats, world.statLines, text, 99999, page, statLine_);
    font.SetFontStyle(FontStyle::Menu);
    font.SetScale(PageX(screen, 0.3f), PageY(screen, 0.75f));
    statsScrollFrames_ += TakeReferenceFrames(statsScrollClock_, in.timeInMsPauseMode);
    for (; statsScrollFrames_ >= 2; statsScrollFrames_ -= 2) {
        if (statsScrollSpeed_ > 0.0f) {
            const float step = PageY(screen, 100.0f) / statsScrollSpeed_;
            statsScrollPosition_ = statsScrollDirection_ == 0 ? statsScrollPosition_ - step : step + statsScrollPosition_;
        }
    }
    const float height = static_cast<float>(screen.height);
    const float wrap = [&] {
        const float rows = static_cast<float>(count + 7) * 54.0f;
        return screen.height == 448 ? rows : static_cast<float>(rows * height) * 0.00223214296f;
    }();
    for (std::int32_t i = 0; i < count; ++i) {
        float y = (static_cast<float>(i) * PageY(screen, 54.0f) + PageY(screen, 50.0f)) - statsScrollPosition_;
        while (y < PageY(screen, 50.0f)) {
            y = wrap + y;
        }
        while (!(y <= height - PageY(screen, 50.0f))) {
            y = y - wrap;
        }
        if (!(PageY(screen, 50.0f) < y) || !(y < PageY(screen, 360.0f))) {
            continue;
        }
        sa::ConstructStatLine(*world.stats, world.statLines, text, i, page, statLine_);
        if (statLine_.label.empty() || statLine_.label[0] == 0) {
            y = y - PageY(screen, 37.0f);
        }
        // 0x574BDF: the lines fade in between 80 and 110 and out between 300 and 330.
        float alpha = 0.0f;
        if (y < PageY(screen, 330.0f) && PageY(screen, 300.0f) < y) {
            alpha = (PageY(screen, 330.0f) - y) * 8.0f;
        }
        if (PageY(screen, 80.0f) < y && y < PageY(screen, 110.0f)) {
            alpha = (y - PageY(screen, 80.0f)) * 8.0f;
        }
        if (!(y < PageY(screen, 110.0f)) && y <= PageY(screen, 300.0f)) {
            alpha = 255.0f;
        } else if (!(alpha <= 255.0f)) {
            alpha = 255.0f;
        }
        const std::uint8_t a = static_cast<std::uint8_t>(static_cast<std::int32_t>(alpha));
        font.SetDropColor({0, 0, 0, a});
        font.SetEdge(1);
        font.SetOrientation(FontAlign::Center);
        font.SetColor({225, 225, 225, a});
        font.PrintString(list, PageX(screen, 450.0f), y, statLine_.label.data());
        if (statLine_.barStat == 0) {
            font.SetColor({172, 203, 241, a});
            font.PrintString(list, PageX(screen, 450.0f), PageY(screen, 17.0f) + y, statLine_.value.data());
        } else {
            const std::uint16_t id = statLine_.barStat;
            const double exact = id < 82 ? static_cast<double>(world.stats->floats[id])
                                         : id >= 120 && id < 343 ? static_cast<double>(world.stats->ints[id - 120]) : 0.0;
            float progress = static_cast<float>(static_cast<float>(exact * static_cast<double>(0.001f)) * 100.0f);
            if (!(progress < 1000.0f)) {
                progress = 1000.0f;
            }
            const auto width = static_cast<std::uint16_t>(
                static_cast<std::int32_t>(static_cast<float>(static_cast<float>(screen.width) * 0.0015625f) * 100.0f));
            const auto barHeight = static_cast<std::uint8_t>(
                static_cast<std::int32_t>(static_cast<float>(height * 0.00223214296f) * 10.0f));
            list.BarChart(screen, PageX(screen, 400.0f), y + PageY(screen, 17.0f), width, barHeight, progress, true,
                          {172, 203, 241, a});
        }
    }
    font.SetEdge(1);
    font.SetDropColor({0, 0, 0, 255});
    font.SetColor({225, 225, 225, 255});
    font.SetFontStyle(FontStyle::Pricedown);
    font.SetScale(PageX(screen, 0.6f), PageY(screen, 0.8f));
    font.SetOrientation(FontAlign::Center);
    const std::int32_t rating = world.stats->FindCriminalRatingNumber();
    const std::vector<GxtChar> number = AsciiToGxt(std::to_string(rating));
    const GxtChar* name = text.Get(sa::FindCriminalRatingString(*world.stats));
    font.PrintString(list, PageX(screen, 450.0f), PageY(screen, 40.0f), name);
    font.PrintString(list, PageX(screen, 450.0f), PageY(screen, 57.0f), number.data());
}

void FrontendMenu::PrintBriefs(DrawList& list, Font& font, const Screen& screen, const MenuInputs& in,
                               const MenuWorld& world) {
    font.SetColor({225, 225, 225, 255});
    font.SetDropColor({0, 0, 0, 255});
    font.SetOrientation(FontAlign::Left);
    font.SetFontStyle(FontStyle::Subtitles);
    font.SetScaleForCurrentLanguage(PageX(screen, 0.49f), PageY(screen, 0.7f));
    font.SetWrapx(PageX(screen, 560.0f));
    font.SetDropShadowPosition(1);
    font.SetJustify(false);
    const auto* briefs = world.briefs ? &world.briefs->Entries() : nullptr;
    float y = 100.0f;
    for (std::int32_t row = selectedRow_; briefs && row >= selectedRow_ - 3; --row) {
        if (row < 0 || row >= PreviousBriefs::kCount) {
            continue;   // the executable reads before the array; m_nSelectedRow never goes below 3
        }
        const PreviousBrief& brief = (*briefs)[row];
        if (!brief.text) {
            continue;
        }
        std::vector<GxtChar> line = InsertNumberInString(brief.textCopy.data(), brief.numbers);
        InsertStringInString(line, brief.string ? brief.stringCopy.data() : nullptr);
        if (world.controlKeys) {
            std::array<GxtChar, 400> keys{};
            for (std::size_t i = 0; i + 1 < keys.size() && i < line.size() && line[i]; ++i) {
                keys[i] = line[i];
            }
            world.controlKeys->InsertPlayerControlKeys(keys);
            line.assign(keys.begin(), std::find(keys.begin(), keys.end(), GxtChar{0}));
            line.push_back(0);
        }
        const float lineY = screen.height == 448 ? y
                                                 : static_cast<float>(static_cast<float>(screen.height) * y) * 0.00223214296f;
        font.PrintString(list, PageX(screen, 70.0f), lineY, line.data());
        y = y + 70.0f;
    }
    font.SetJustify(false);
    if (!map_.mapLoaded) {
        return;
    }
    // 0x576526: the arrows blink every 700 ms of pause-mode time.
    if (in.timeInMsPauseMode - briefArrowTime_ > 700) {
        briefArrowTime_ = in.timeInMsPauseMode;
        briefArrowsShown_ = !briefArrowsShown_;
    }
    if (!briefArrowsShown_) {
        return;
    }
    constexpr Rgba kArrow{225, 225, 225, 255};
    if (selectedRow_ < 0x13 && briefs && (*briefs)[selectedRow_ + 1].text) {
        list.Quad(kNoTexture, PageX(screen, 50.0f), PageY(screen, 100.0f), PageX(screen, 55.0f), PageY(screen, 110.0f),
                  PageX(screen, 45.0f), PageY(screen, 110.0f), PageX(screen, 50.0f), PageY(screen, 100.0f), kArrow);
    }
    if (selectedRow_ > 3) {
        list.Quad(kNoTexture, PageX(screen, 50.0f), PageY(screen, 348.0f), PageX(screen, 55.0f), PageY(screen, 338.0f),
                  PageX(screen, 45.0f), PageY(screen, 338.0f), PageX(screen, 50.0f), PageY(screen, 348.0f), kArrow);
    }
}

void FrontendMenu::DrawStandardMenus(DrawList& list, Font& font, const GxtText& text, const Screen& screen, bool drawTitle) {
    font.SetBackground(false, false);
    font.SetProportional(true);
    font.SetOrientation(FontAlign::Left);
    font.SetWrapx(screen.FromRight(10.0f));
    font.SetRightJustifyWrap(screen.StretchX(10.0f));
    font.SetCentreSize(screen.Width());
    if (currentScreen_ == kScreenStats) {
        MenuInputs in;
        in.timeInMsPauseMode = timeInMsPauseMode_;
        PrintStats(list, font, text, screen, in, world_);
    }
    if (currentScreen_ == kScreenBrief) {
        MenuInputs in;
        in.timeInMsPauseMode = timeInMsPauseMode_;
        PrintBriefs(list, font, screen, in, world_);
    }
    if (embedded_) {
        return;   // the game menu draws its own frame around the page
    }
    // PrintRadioStationList (the audio page): not ported.
    auto& page = screens_[currentScreen_];
    if (drawTitle && page.title[0]) {
        if (currentScreen_ != kScreenMap || !map_.mapLoaded) {
            font.SetOrientation(FontAlign::Left);
            font.SetFontStyle(FontStyle::Gothic);
            font.SetScale(StretchX(screen, 1.3f), StretchY(screen, 2.1f));
            font.SetEdge(1);
            font.SetColor(HudRgb(kHudLightBlue));
            font.SetDropColor(HudRgb(kHudBlack));
            font.PrintString(list, StretchX(screen, 40.0f), StretchY(screen, 28.0f), text.Get(page.title));
        }
    }
    if (page.items[0].action == kActionText) {
        font.SetWrapx(screen.FromRight(40.0f));
        font.SetFontStyle(FontStyle::Subtitles);
        font.SetScaleForCurrentLanguage(StretchX(screen, 0.49f), StretchY(screen, 1.2f));
        font.SetOrientation(FontAlign::Left);
        font.SetEdge(2);
        font.SetDropColor(kMenuBg);
        font.SetColor(kMenuTextNormal);
        // 0x57979A: the questions differ when there is no game to lose, and the overwrite
        // question by the slot's state.
        const char* firstKey = page.items[0].name;
        if (gameNotLoaded_ && currentScreen_ == kScreenNewGameAsk) {
            firstKey = "FESZ_QQ";
        } else if (gameNotLoaded_ && currentScreen_ == kScreenLoadGameAsk) {
            firstKey = "FES_LCG";
        } else if (gameNotLoaded_ && currentScreen_ == kScreenQuitAsk) {
            firstKey = "FEQ_SRW";
        } else if (currentScreen_ == kScreenSaveWriteAsk) {
            const std::int32_t state = slots_[selectedSaveGame_ & 7].state;
            if (state == kSlotFilled) {
                firstKey = "FESZ_QO";
            } else if (state == kSlotCorrupted) {
                firstKey = "FESZ_QC";
            }
        }
        font.PrintString(list, StretchX(screen, 60.0f), StretchY(screen, 97.0f), text.Get(firstKey));
        font.SetWrapx(screen.FromRight(10.0f));
        font.SetRightJustifyWrap(10.0f);
    }
    const bool hasLabel = page.items[0].action == kActionText;
    for (int i = 0; i < 12; ++i) {
        MenuScreenItem& item = page.items[i];
        const GxtChar* right = nullptr;
        const GxtChar* display = nullptr;
        const std::uint16_t lineHeight = item.type == kTypeMpack ? 20 : 30;
        font.SetFontStyle(FontStyle::Menu);
        if (!IsSlot(item.type)) {
            font.SetScale(StretchX(screen, 0.7f), StretchY(screen, 1.0f));
            font.SetEdge(2);
        } else {
            font.SetEdge(1);
            font.SetScale(StretchX(screen, 0.42f), StretchY(screen, 0.95f));
        }
        font.SetDropColor(HudRgb(kHudBlack));
        font.SetColor(i == currentItem_ && map_.mapLoaded ? kMenuTextSelected : kMenuTextNormal);
        switch (item.align) {
        case 1: font.SetOrientation(FontAlign::Left); break;
        case 2: font.SetOrientation(FontAlign::Right); break;
        default: font.SetOrientation(FontAlign::Center); break;
        }
        // 0x579AD5: a row without a position, and a mission pack row on every frame, goes under
        // the row before it (30 units down, 20 for mission packs); the first row, or the second
        // under a question, goes to (320, 130).
        if (item.type == kTypeMpack || (item.x == 0 && item.y == 0)) {
            const bool top = i == 0 || (hasLabel && i == 1);
            item.x = top ? std::uint16_t{320} : page.items[i - 1].x;
            item.y = top ? std::uint16_t{130} : static_cast<std::uint16_t>(lineHeight + page.items[i - 1].y);
        }
        if (item.action == kActionText || !item.name[0]) {
            continue;
        }
        const bool slot = IsSlot(item.type);
        float xOffset = 0.0f;
        std::vector<GxtChar> portText;
        std::vector<GxtChar> slotKey;
        if (item.type == kTypeMpack) {
            item.action = kActionSkip; // no mission packs
            item.y = page.items[i - 1].y;
            display = nullptr;
        } else if (item.action == kActionPortGraphics) {
            // The port's entry has no GXT key: its own text in the menu font.
            portText = AsciiToGxt(graphicsModern_ ? "GRAPHICS: MODERN" : "GRAPHICS: ORIGINAL");
            display = portText.data();
        } else if (item.type == kTypeMouseJoypad) {
            display = text.Get(settings_.controlMethod == 1 ? "FEJ_TIT" : "FEC_MOU");
        } else if (slot) {
            // 0x579BC1: a slot that holds a game shows its name on the left and its date on
            // the right; a corrupted one FESZ_CS; a free or unnamed one "FEM_SL<n>", centred.
            // (A name of more than 253 characters is cut with "..."; names end at 24.)
            item.x = 80;
            font.SetOrientation(FontAlign::Left);
            const SaveSlot& saved = slots_[i - 1];
            if (saved.state == kSlotFilled) {
                display = saved.name.data();
                right = saved.date.data();
            } else if (saved.state == kSlotCorrupted) {
                display = text.Get("FESZ_CS");
            }
            if (!display || !*display) {
                font.SetOrientation(FontAlign::Center);
                item.x = 320;
                char key[16];
                std::snprintf(key, sizeof(key), "FEM_SL%d", i);
                display = text.Get(key);
                xOffset = StretchX(screen, 40.0f);
            }
        } else {
            display = text.Get(item.name);
        }
        const auto onOff = [&](bool on) { return text.Get(on ? "FEM_ON" : "FEM_OFF"); };
        std::vector<GxtChar> buffer;
        switch (item.action) {
        case kActionFrameLimiter: right = onOff(settings_.frameLimiter); break;
        case kActionSubtitles: right = onOff(settings_.subtitles); break;
        case kActionWidescreen: right = onOff(settings_.widescreen); break;
        case kActionRadioEq: right = onOff(settings_.radioEq); break;
        case kActionRadioRetune: right = onOff(settings_.radioAutoSelect); break;
        case kActionShowLegend: right = onOff(mapLegend_); break;
        case kActionHudMode: right = onOff(settings_.hud); break;
        case kActionUserTracksAutoScan: right = onOff(settings_.tracksAutoScan); break;
        case kActionStorePhotos: right = onOff(settings_.savePhotos); break;
        case kActionRadarMode:
            right = text.Get(settings_.radarMode == 0 ? "FED_RDM" : settings_.radarMode == 1 ? "FED_RDB" : "FEM_OFF");
            break;
        case kActionFxQuality: {
            static const char* const keys[4] = {"FED_FXL", "FED_FXM", "FED_FXH", "FED_FXV"};
            right = text.Get(keys[std::clamp(settings_.fxQuality, 0, 3)]);
            break;
        }
        case kActionMipMapping:
            right = onOff(settings_.mipMapping);
            if (!gameNotLoaded_) {
                font.SetColor({14, 30, 47, 255});
            }
            break;
        case kActionAntialiasing:
            if (displayAntialiasing_ <= 1) {
                right = text.Get("FEM_OFF");
            } else {
                // 0x57A0FC: sprintf("%d", level - 1); SilentPatch's MSAAText prints
                // "%ux" of 1 << (level - 1), the shift masked as x86 does.
                buffer = AsciiToGxt(silentPatchAntialiasing_
                    ? std::to_string(SilentPatchMultiSampleType(displayAntialiasing_)) + "x"
                    : std::to_string(displayAntialiasing_ - 1));
                right = buffer.data();
            }
            break;
        case kActionMouseInvertY: right = onOff(!settings_.invertMouseY); break;
        case kActionResolution:
            if (!world_.videoMode.empty()) {
                buffer = AsciiToGxt(world_.videoMode);
                right = buffer.data();
            }
            break;
        case kActionControlType: right = text.Get(settings_.controlMethod == 1 ? "FET_CCN" : "FET_SCN"); break;
        case kActionMouseSteering:
            right = onOff(settings_.mouseSteering);
            if (settings_.controlMethod == 1) font.SetColor({14, 30, 47, 255});
            break;
        case kActionMouseFly:
            right = onOff(settings_.mouseFlying);
            if (settings_.controlMethod == 1) font.SetColor({14, 30, 47, 255});
            break;
        case kActionLangEnglish:
        case kActionLangSpanish:
            break;
        default:
            break;
        }
        // 0x57A5F1: on the antialiasing row a level that differs from the applied one asks for
        // Enter; elsewhere on the display pages it is dropped. The video mode is the host's.
        {
            const bool displayPage = currentScreen_ == kScreenDisplay || currentScreen_ == kScreenDisplayAdvanced;
            if (std::strncmp(page.items[currentItem_].name, "FED_AAS", sizeof(page.items[currentItem_].name)) == 0) {
                if (displayAntialiasing_ == settings_.antialiasing && helperText_ == kHelperApply) {
                    ResetHelperText();
                } else if (displayAntialiasing_ != settings_.antialiasing) {
                    SetHelperText(kHelperApply);
                }
            } else if (displayAntialiasing_ != settings_.antialiasing && displayPage) {
                displayAntialiasing_ = settings_.antialiasing;
                SetHelperText(kHelperRestored);
            }
        }
        const float sx = StretchX(screen, item.x), sy = StretchY(screen, item.y);
        if (display) {
            font.PrintString(list, sx, sy, display);
        }
        if (right) {
            font.SetFontStyle(FontStyle::Menu);
            font.SetEdge(1);
            font.SetOrientation(FontAlign::Right);
            if (slot) {
                font.SetScale(StretchX(screen, 0.35f), StretchY(screen, 0.95f));   // 0x57A2D5: the date
            } else {
                font.SetScale(StretchX(screen, (currentScreen_ == kScreenAudio && i == 5) ? 0.56f : 0.7f),
                              StretchY(screen, 1.0f));
            }
            font.PrintString(list, screen.FromRight(40.0f), sy, right);
        }
        if (display && i == currentItem_ && currentScreen_ != kScreenMap && currentScreen_ != kScreenBrief) {
            if (xOffset == 0.0f) {
                switch (item.align) {
                case 1: xOffset = sx - StretchX(screen, 40.0f); break;
                case 2: xOffset = StretchX(screen, 40.0f) + sx; break;
                default: xOffset = sx - StretchX(screen, 40.0f) - font.GetStringWidth(display, true) * 0.5f; break;
                }
            }
            if (map_.mapLoaded && currentScreen_ != kScreenLoadFirstSave && currentScreen_ != kScreenDeleteFinished &&
                currentScreen_ != kScreenSaveDone1) {
                // m_aFrontEndSprites[0] (the radio arrow): StretchX for both sizes, as the exe.
                list.Sprite(kFrontendArrow, {xOffset, sy - StretchX(screen, 5.0f), xOffset + StretchX(screen, 32.0f),
                                             sy + StretchX(screen, 47.0f)}, {255, 255, 255, 255});
            }
        }
        const auto slider = [&](float value, bool radio) {
            const float off = radio ? 30.0f : 0.0f;
            DisplaySlider(list, screen, StretchX(screen, 500.0f), StretchY(screen, 125.0f - off), StretchY(screen, 4.0f),
                          StretchY(screen, 20.0f), StretchX(screen, 100.0f), value,
                          static_cast<std::int32_t>(StretchX(screen, 3.0f)));
        };
        switch (item.action) {
        case kActionBrightness: slider(settings_.brightness / 384.0f, false); break;
        case kActionRadioVol: slider(settings_.radioVolume / 64.0f, true); break;
        case kActionSfxVol: slider(settings_.sfxVolume / 64.0f, false); break;
        case kActionDrawDist: slider((settings_.drawDistance - 0.925f) / 0.875f, false); break;
        case kActionMouseSens: slider(settings_.mouseAccelHorizontal / 0.005f, false); break;
        default: break;
        }
    }
    switch (currentScreen_) {
    case kScreenStats:
    case kScreenAudio:
    case kScreenDisplay:
    case 26:
    case kScreenDisplayAdvanced:
    case kScreenControllerSetup:
    case kScreenMouse:
    case kScreenJoypad:
        DisplayHelperText(list, font, text, screen, nullptr);
        break;
    default:
        break;
    }
}

void FrontendMenu::DrawBackground(DrawList& list, Font& font, const GxtText& text, Radar& radar, const Screen& screen,
                                  const MenuInputs& in, const MenuWorld& world) {
    // The background sprite per screen and its rect (0x57B764 and 0x57B7E1 jump tables).
    std::int32_t sprite = kFrontendBack8;
    switch (currentScreen_) {
    case kScreenStats: case 28: case kScreenQuitAsk: sprite = kFrontendBack4; break;
    case kScreenStartGame: case 26: case kScreenOptions: sprite = kFrontendBack3; break;
    case kScreenBrief: case 9: case 10: case kScreenGameSave: sprite = kFrontendBack2; break;
    case kScreenAudio: sprite = kFrontendBack5; break;
    case kScreenDisplay: case kScreenDisplayAdvanced: sprite = kFrontendBack7; break;
    case kScreenMap: case kScreenControlsDefinition: sprite = kNoTexture; break;
    case kScreenControllerSetup: case kScreenMouse: sprite = kFrontendBack6; break;
    default: break;
    }
    Rect rect{1000000.0f, 1000000.0f, -1000000.0f, -1000000.0f};
    switch (sprite) {
    case kFrontendBack2: case kFrontendBack3: case kFrontendBack4: case kFrontendBack6: case kFrontendBack7:
        rect = {screen.Width() - StretchX(screen, 256.0f), 0.0f, screen.Width(), StretchY(screen, 256.0f)};
        break;
    case kFrontendBack5: {
        const float half = static_cast<float>(screen.width / 2);
        rect = {half - StretchX(screen, 128.0f), 0.0f, StretchX(screen, 128.0f) + half, StretchY(screen, 256.0f)};
        break;
    }
    case kFrontendBack8:
        rect = {screen.Width() - StretchX(screen, 300.0f), 0.0f, screen.Width(), StretchY(screen, 200.0f)};
        break;
    default:
        break;
    }
    // Inside the port's game menu the page is drawn over the game menu's own background.
    if (!embedded_) {
        list.Rectangle({-5.0f, -5.0f, screen.Width() + 5.0f, screen.Height() + 5.0f}, kMenuBg);
    }
    if (sprite != kNoTexture && !embedded_) {
        list.Sprite(sprite, rect, {255, 255, 255, 255});
    }
    if (currentScreen_ == kScreenMap) {
        const MapView saved = map_;
        radar.SetMapView(&map_);
        PrintMap(list, font, text, radar, screen, in, world);
        radar.SetMapView(nullptr);
        map_.zoom = saved.zoom;
        map_.origin = saved.origin;
    }
    if (currentScreen_ == kScreenEmpty) {
        // DrawQuitGameScreen.
        displayMouse_ = false;
        list.Rectangle({0.0f, 0.0f, screen.Width(), screen.Height()}, kMenuBg);
        quitRequested_ = true;
        SaveSettings();
    } else if (currentScreen_ != kScreenControlsDefinition) {
        DrawStandardMenus(list, font, text, screen, true);
    }
    if (displayMouse_ && !embedded_) {
        font.RenderFontBuffer(list);
        const float mx = static_cast<float>(mouseX_), my = static_cast<float>(mouseY_);
        const bool cross = currentScreen_ == kScreenMap && in.mouseLeftHeld &&
                           mx >= StretchX(screen, 60.0f) && mx <= screen.FromRight(60.0f) &&
                           my >= StretchY(screen, 60.0f) && my <= screen.FromBottom(60.0f);
        const std::int32_t cursor = cross ? kFrontendCrosshair : kFrontendMouse;
        list.Sprite(cursor, {mx + StretchX(screen, 6.0f), my + StretchY(screen, 3.0f), mx + screen.StretchX(24.0f),
                             my + screen.StretchY(21.0f)}, {100, 100, 100, 50});
        list.Sprite(cursor, {mx, my, mx + screen.StretchX(18.0f), my + screen.StretchY(18.0f)}, {255, 255, 255, 255});
    }
}

bool FrontendMenu::BeginFrontEnd() {
    if (dontDrawFrontEnd_) {
        return false;
    }
    // 0x57C2E1: the menu opens on the main menu before a game exists and on the pause menu
    // during one; a page headed by a question starts on its first answer.
    std::int8_t& page = currentScreen_;
    if (page == kScreenInitial) {
        page = gameNotLoaded_ ? std::int8_t{kScreenMainMenu} : std::int8_t{kScreenPause};
    }
    const bool headed = screens_[page].items[0].action == kActionText;
    currentItem_ = headed && currentItem_ == 0 ? 1 : currentItem_;
    return true;
}

namespace {

// 0x69F8C0: a GXT string as ASCII for sprintf; '/', '*', '?' and bytes from 0x7F up become
// spaces, at most 256 characters.
std::string GxtToAscii(const GxtChar* text) {
    std::string out;
    for (; text && *text && out.size() < 256; ++text) {
        out.push_back(*text < 0x7F && *text != '/' && *text != '*' && *text != '?' ? static_cast<char>(*text) : ' ');
    }
    return out;
}

// CMessages::InsertNumberInString (0x69DE90) with one number: every "~1~" after the first
// would take the next number, which the caller gives as -1.
std::vector<GxtChar> InsertNumberInString(const GxtChar* text, std::int32_t number) {
    std::vector<GxtChar> out;
    std::int32_t next = number;
    for (; text && *text;) {
        if (text[0] == '~' && text[1] == '1' && text[2] == '~') {
            for (const char ch : std::to_string(next)) {
                out.push_back(static_cast<GxtChar>(ch));
            }
            next = -1;
            text += 3;
        } else {
            out.push_back(*text++);
        }
    }
    out.push_back(0);
    return out;
}

}

SaveSlots PopulateSlotInfo(const std::array<SaveSlotFile, kSaveSlotCount>& files, const GxtText& text) {
    constexpr std::size_t kTagSize = 5, kVariablesSize = 0x138, kNameOffset = 4, kTimeOffset = 0x11E;
    static constexpr char kNotValidYet[] = "THIS FILE IS NOT VALID YET";   // 0x8D2BE4
    SaveSlots slots;
    bool haveMonth = false;
    std::string month;
    for (int slot = 0; slot < kSaveSlotCount; ++slot) {
        const SaveSlotFile& file = files[slot];
        SaveSlot& out = slots[slot];
        std::array<std::uint8_t, kVariablesSize> variables{};
        if (file.exists) {
            if (file.head.size() > kTagSize) {
                std::memcpy(variables.data(), file.head.data() + kTagSize,
                            std::min(kVariablesSize, file.head.size() - kTagSize));
            }
            if (std::strncmp(reinterpret_cast<const char*>(variables.data() + kNameOffset), kNotValidYet, 0x1A) != 0) {
                // Twelve words of the name, ended at the 24th character.
                std::array<GxtChar, 49> name{};
                std::memcpy(name.data(), variables.data() + kNameOffset, 48);
                name[24] = 0;
                out.name.assign(name.begin(), name.begin() + std::strlen(reinterpret_cast<const char*>(name.data())) + 1);
                out.state = kSlotFilled;
            }
        }
        if (out.state != kSlotFilled) {
            continue;
        }
        if (!file.dataNotCorrupt) {
            out.name = InsertNumberInString(text.Get("FEC_SLC"), slot + 1);
            continue;
        }
        const auto word = [&](std::size_t index) {
            return static_cast<std::uint32_t>(variables[kTimeOffset + 2 * index] |
                                              (variables[kTimeOffset + 2 * index + 1] << 8));
        };
        // SYSTEMTIME: year, month, day of week, day, hour, minute, second.
        const std::uint32_t monthNumber = word(1);
        if (monthNumber >= 1 && monthNumber <= 12) {
            char key[16];
            std::snprintf(key, sizeof(key), "MONTH%u", monthNumber);
            month = GxtToAscii(text.Get(key));
            haveMonth = true;
        }
        char date[384];
        std::snprintf(date, sizeof(date), "%02d %s %04d %02d:%02d:%02d", static_cast<int>(word(3)),
                      haveMonth ? month.c_str() : "(null)", static_cast<int>(word(0)), static_cast<int>(word(4)),
                      static_cast<int>(word(5)), static_cast<int>(word(6)));
        out.date = AsciiToGxt(date);
        if (out.date.empty() || out.date.back() != 0) {
            out.date.push_back(0);
        }
    }
    return slots;
}

void FrontendMenu::Draw(DrawList& list, Font& font, const GxtText& text, Radar& radar, const Screen& screen,
                        const MenuInputs& in, const MenuWorld& world) {
    if (!menuActive_) {
        return;
    }
    world_ = world;
    if (!BeginFrontEnd()) {
        return;
    }
    font.SetAlphaFade(255.0f);
    font.InitPerFrame();
    DrawBackground(list, font, text, radar, screen, in, world);
    font.DrawFonts(list);
}

}
