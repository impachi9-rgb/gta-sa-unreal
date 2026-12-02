// The port's game menu: pages, rows, keyboard / pad / mouse navigation and the game's actions
// (GameMenu.h, docs/notes/game-menu.ru.md). Not a port of a function; the rows are the original
// menu's (aScreens 0x8CE008) and act on the same settings as its ProcessMenuOptions (0x576FE0).
#include "GameMenu.h"

#include "AudioRadio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sa::menu {
namespace {

// eAudioEvents the menu reports (FrontendMenu.cpp keeps the same values).
constexpr std::int32_t kAudioFrontendStart = 0, kAudioFrontendSelect = 1, kAudioFrontendBack = 2,
                       kAudioFrontendHighlight = 3, kAudioFrontendError = 4, kAudioFrontendNoiseTest = 5,
                       kAudioFrontendRadioRetuneStop = 35;

// SetDefaultPreferences' page numbers (the executable's screens).
constexpr std::int32_t kPageAudio = 3, kPageDisplay = 4, kPageController = 36;

const char* const kNotPorted = "Not ported yet: the setting is kept, the game does not use it.";

Text OnOff(bool on) { return Gxt(on ? "FEM_ON" : "FEM_OFF"); }

std::int32_t Wrap(std::int32_t value, std::int32_t count) { return ((value % count) + count) % count; }

}

Text Gxt(const char* key, std::string english) { return Text{key ? key : "", std::move(english), {}}; }
Text English(std::string text) { return Text{{}, std::move(text), {}}; }

const char* GameMenu::TabName(Tab tab) {
    switch (tab) {
    case Tab::Game: return "game";
    case Tab::Map: return "map";
    case Tab::Stats: return "stats";
    case Tab::Brief: return "brief";
    case Tab::Controls: return "controls";
    case Tab::Audio: return "audio";
    case Tab::Display: return "display";
    case Tab::Graphics: return "graphics";
    case Tab::Language: return "language";
    }
    return "?";
}

const char* GameMenu::ViewName(View view) {
    switch (view) {
    case View::Map: return "map";
    case View::Brief: return "brief";
    case View::Stats: return "stats";
    case View::Game: return "game";
    case View::LoadList: return "load";
    case View::DeleteList: return "delete";
    case View::SaveList: return "save";
    case View::Controls: return "controls";
    case View::BindFoot: return "bind-foot";
    case View::BindCar: return "bind-car";
    case View::Audio: return "audio";
    case View::Display: return "display";
    case View::Graphics: return "graphics";
    case View::Language: return "language";
    }
    return "?";
}

namespace {

View RootView(Tab tab) {
    switch (tab) {
    case Tab::Game: return View::Game;
    case Tab::Map: return View::Map;
    case Tab::Stats: return View::Stats;
    case Tab::Brief: return View::Brief;
    case Tab::Controls: return View::Controls;
    case Tab::Audio: return View::Audio;
    case Tab::Display: return View::Display;
    case Tab::Graphics: return View::Graphics;
    case Tab::Language: return View::Language;
    }
    return View::Game;
}

}

GameMenu::GameMenu(ui::FrontendMenu& frontend, MenuSettings& settings, ControllerConfig& controls)
    : frontend_(&frontend), settings_(&settings), controls_(&controls) {
    // The map tab zooms faster and counts every wheel notch (ADR 0166); -SaClassicMenu, which
    // has no GameMenu, keeps the exe's 28 per notch.
    frontend_->SetModernMapZoom(true);
}

std::vector<Tab> GameMenu::Tabs() const {
    if (saveMenu_) {
        return {Tab::Game};
    }
    if (mainMenu_) {
        return {Tab::Game, Tab::Controls, Tab::Audio, Tab::Display, Tab::Graphics, Tab::Language};
    }
    return {Tab::Game, Tab::Map, Tab::Stats, Tab::Brief, Tab::Controls, Tab::Audio, Tab::Display, Tab::Graphics,
            Tab::Language};
}

void GameMenu::Open(const Context& context, std::optional<Tab> tab) {
    context_ = context;
    const bool wasActive = active_;
    active_ = true;
    mainMenu_ = !context.gameRunning;
    saveMenu_ = false;
    dialog_.reset();
    listening_ = -1;
    dragging_ = false;
    pointerShown_ = false;
    hover_ = {};
    parentSelected_.clear();
    pendingResolution_ = pendingWindowMode_ = -1;
    if (!wasActive) {
        requests_.opened = true;
        Sound(kAudioFrontendStart);
    }
    tab_ = Tab::Game;
    view_ = View::Game;
    selected_ = 0;
    scroll_ = 0;
    if (tab) {
        const std::vector<Tab> tabs = Tabs();
        if (std::find(tabs.begin(), tabs.end(), *tab) != tabs.end()) {
            tab_ = *tab;
            SetView(RootView(*tab));
        }
    }
}

void GameMenu::OpenSaveMenu(const Context& context) {
    // m_bSaveMenuActive (0x576EF1): the save list alone; after a cheat the warning comes first.
    Open(context);
    saveMenu_ = true;
    tab_ = Tab::Game;
    SetView(View::SaveList);
    if (frontend_->HasPlayerCheated()) {
        Dialog warning;
        warning.title = Gxt("FET_SG");
        warning.message = Gxt("FES_CHE");
        warning.buttons = {Gxt("FEM_OK")};
        warning.actions = {nullptr};
        Ask(std::move(warning));
    }
}

void GameMenu::Close() {
    if (!active_) {
        return;
    }
    if (tab_ == Tab::Graphics && graphics_) {
        graphics_->Close();
    }
    active_ = false;
    dialog_.reset();
    listening_ = -1;
    dragging_ = false;
    requests_.closed = true;
    // CheckForMenuClosing: no start sound when a load closes the menu; the radio stops.
    if (!frontend_->WantToLoad()) {
        Sound(kAudioFrontendStart);
    }
    Sound(ui::FrontendMenu::kAudioStopRadio);
    Sound(kAudioFrontendRadioRetuneStop);
    requests_.saveSettings = true;   // CheckForMenuClosing's SaveSettings
}

std::int8_t GameMenu::EmbeddedScreen() const {
    if (!active_ || dialog_) {
        return -1;
    }
    switch (view_) {
    case View::Map: return ui::kScreenMap;
    case View::Brief: return ui::kScreenBrief;
    case View::Stats: return ui::kScreenStats;
    default: return -1;
    }
}

void GameMenu::SetView(View view) {
    view_ = view;
    selected_ = 0;
    scroll_ = 0;
    listening_ = -1;
    if (view == View::Graphics && context_.graphics) {
        if (!graphics_) {
            graphics_ = std::make_unique<sa::gfx::ScreenModel>(context_.graphics->GetRegistry());
        }
        graphics_->SetAvailability(context_.graphicsAvailable);
        graphics_->Open(*context_.graphics);
        graphics_->SelectTab(graphicsTab_);
    }
    if (view == View::LoadList || view == View::DeleteList || view == View::SaveList) {
        frontend_->RefreshSlots();
    }
    // The first row that can be chosen.
    const std::vector<Row> rows = Rows();
    while (selected_ < static_cast<std::int32_t>(rows.size()) && rows[static_cast<std::size_t>(selected_)].kind == RowKind::Header) {
        ++selected_;
    }
}

void GameMenu::SelectTab(Tab tab) {
    if (dialog_ || tab == tab_) {
        return;
    }
    const std::vector<Tab> tabs = Tabs();
    if (std::find(tabs.begin(), tabs.end(), tab) == tabs.end()) {
        return;
    }
    LeaveGraphics([this, tab] {
        tab_ = tab;
        parentSelected_.clear();
        SetView(RootView(tab));
        Sound(kAudioFrontendHighlight);
    });
}

bool GameMenu::GraphicsDirty() const {
    return view_ == View::Graphics && graphics_ && context_.graphics && graphics_->Dirty(*context_.graphics);
}

void GameMenu::LeaveGraphics(std::function<void()> then) {
    if (!GraphicsDirty()) {
        then();
        return;
    }
    // ScreenModel's question when it is closed with changes not applied.
    Dialog ask;
    ask.title = English("Graphics");
    ask.message = English("Apply the graphics changes?");
    ask.buttons = {English("Apply"), English("Discard"), English("Cancel")};
    ask.actions = {
        [this, then] {
            const sa::gfx::ScreenResult result = graphics_->Press(sa::gfx::ScreenKey::Apply, *context_.graphics);
            requests_.graphicsApplied |= result.applied;
            then();
        },
        [this, then] {
            graphics_->Open(*context_.graphics);
            then();
        },
        nullptr};
    ask.cancel = 2;
    Ask(std::move(ask));
}

void GameMenu::Ask(Dialog dialog) {
    if (dialog.actions.size() < dialog.buttons.size()) {
        dialog.actions.resize(dialog.buttons.size());
    }
    dialog_ = std::move(dialog);
    listening_ = -1;
    dragging_ = false;
}

void GameMenu::Message(Text title, Text message) {
    Dialog info;
    info.title = std::move(title);
    info.message = std::move(message);
    info.buttons = {Gxt("FEM_OK")};
    info.actions = {nullptr};
    Ask(std::move(info));
}

void GameMenu::NoteUnported(const std::string& what) {
    if (std::find(unportedSeen_.begin(), unportedSeen_.end(), what) == unportedSeen_.end()) {
        unportedSeen_.push_back(what);
        unportedNotes_.push_back(what);
    }
}

// ---- Rows -------------------------------------------------------------------------------------

std::vector<Row> GameMenu::Rows() {
    std::vector<Row> rows;
    switch (view_) {
    case View::Game: rows = GameRows(); break;
    case View::LoadList:
    case View::DeleteList:
    case View::SaveList: rows = SlotRows(view_); break;
    case View::Controls: rows = ControlsRows(); break;
    case View::BindFoot: rows = BindingRows(false); break;
    case View::BindCar: rows = BindingRows(true); break;
    case View::Audio: rows = AudioRows(); break;
    case View::Display: rows = DisplayRows(); break;
    case View::Graphics: rows = GraphicsRows(); break;
    case View::Language: rows = LanguageRows(); break;
    case View::Stats: rows = StatsRows(); break;
    case View::Map:
    case View::Brief: break;
    }
    for (const Row& row : rows) {
        if (!row.enabled && row.disabledReason == kNotPorted) {
            NoteUnported(row.id);
        }
    }
    return rows;
}

std::int32_t GameMenu::FindRow(const std::string& id) {
    const std::vector<Row> rows = Rows();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].id == id) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

bool GameMenu::ClickRow(const std::string& id) {
    const std::int32_t index = FindRow(id);
    if (index < 0) {
        return false;
    }
    selected_ = index;
    AcceptRow(index);
    return true;
}

std::vector<Row> GameMenu::GameRows() {
    std::vector<Row> rows;
    if (!mainMenu_) {
        Row resume;
        resume.id = "resume";
        resume.label = Gxt("FEP_RES");
        resume.description = "Back to the game.";
        resume.accept = [this] { Close(); };
        rows.push_back(std::move(resume));
    }
    Row newGame;
    newGame.id = "new-game";
    newGame.label = Gxt("FES_NGA");
    newGame.description = mainMenu_ ? "Start the story from the beginning." :
                                      "Start the story from the beginning. Progress since your last save is lost.";
    newGame.accept = [this] {
        const auto start = [this] {
            frontend_->StartNewGame();
            Close();
        };
        if (mainMenu_) {
            // SwitchToNewScreen (0x5737D8): with no game to lose the question is not asked.
            start();
            return;
        }
        Dialog ask;
        ask.title = Gxt("FES_NGA");
        ask.message = Gxt("FESZ_QR");
        ask.buttons = {Gxt("FEM_NO"), Gxt("FEM_YES")};
        ask.actions = {nullptr, start};
        Ask(std::move(ask));
    };
    rows.push_back(std::move(newGame));
    Row load;
    load.id = "load-game";
    load.label = Gxt("FES_LOA");
    load.description = "Continue a saved game.";
    load.accept = [this] {
        parentSelected_.push_back(selected_);
        SetView(View::LoadList);
    };
    rows.push_back(std::move(load));
    Row erase;
    erase.id = "delete-game";
    erase.label = Gxt("FES_DEL");
    erase.description = "Delete a saved game file.";
    erase.accept = [this] {
        parentSelected_.push_back(selected_);
        SetView(View::DeleteList);
    };
    rows.push_back(std::move(erase));
    Row quit;
    quit.id = "quit";
    quit.label = Gxt("FEP_QUI");
    quit.description = mainMenu_ ? "Leave the game." : "Leave the game. Progress since your last save is lost.";
    quit.accept = [this] {
        Dialog ask;
        ask.title = Gxt("FET_QG", "Quit Game");
        ask.message = Gxt(mainMenu_ ? "FEQ_SRW" : "FEQ_SRE");
        ask.buttons = {Gxt("FEM_NO"), Gxt("FEM_YES")};
        ask.actions = {nullptr, [this] { frontend_->QuitGame(); }};
        Ask(std::move(ask));
    };
    rows.push_back(std::move(quit));
    return rows;
}

std::vector<Row> GameMenu::SlotRows(View view) {
    std::vector<Row> rows;
    const ui::SaveSlots& slots = frontend_->Slots();
    for (std::int32_t slot = 0; slot < ui::kSaveSlotCount; ++slot) {
        const ui::SaveSlot& saved = slots[static_cast<std::size_t>(slot)];
        Row row;
        row.kind = RowKind::Slot;
        row.id = "slot-" + std::to_string(slot + 1);
        // C_PcSave's slot texts as the load, delete and save screens show them (0x579BC1).
        if (saved.state == ui::kSlotFilled && saved.name.size() > 1) {
            row.label.chars = saved.name;
            row.value.chars = saved.date;
        } else if (saved.state == ui::kSlotCorrupted) {
            row.label = Gxt("FESZ_CS");
        } else {
            static const char* const keys[ui::kSaveSlotCount] = {"FEM_SL1", "FEM_SL2", "FEM_SL3", "FEM_SL4",
                                                                 "FEM_SL5", "FEM_SL6", "FEM_SL7", "FEM_SL8"};
            row.label = Gxt(keys[slot]);
        }
        const bool filled = saved.state == ui::kSlotFilled;
        if (view == View::LoadList) {
            // 0x577065: a slot that holds a game goes to its question.
            row.enabled = filled;
            row.disabledReason = saved.state == ui::kSlotFree ? "This slot is empty." : "This save file is corrupted.";
            row.description = "Load this game.";
            row.accept = [this, slot] {
                Dialog ask;
                ask.title = Gxt("FET_LG");
                ask.message = Gxt(mainMenu_ ? "FES_LCG" : "FESZ_QL");
                ask.buttons = {Gxt("FEM_NO"), Gxt("FEM_YES")};
                ask.actions = {nullptr, [this, slot] {
                    if (frontend_->LoadGame(slot)) {
                        Close();
                    } else {
                        Sound(kAudioFrontendError);
                        Message(Gxt("FET_LG"), Gxt("FES_LCE"));
                    }
                }};
                Ask(std::move(ask));
            };
        } else if (view == View::DeleteList) {
            row.enabled = saved.state != ui::kSlotFree;
            row.disabledReason = "This slot is empty.";
            row.description = "Delete this save file. It cannot be undone.";
            row.accept = [this, slot] {
                Dialog ask;
                ask.title = Gxt("FES_DEL");
                ask.message = Gxt("FESZ_QD");
                ask.buttons = {Gxt("FEM_NO"), Gxt("FEM_YES")};
                ask.actions = {nullptr, [this, slot] {
                    if (frontend_->DeleteGame(slot)) {
                        Message(Gxt("FES_DEL"), Gxt("FES_DSC"));
                    } else {
                        Sound(kAudioFrontendError);
                        Message(Gxt("FES_DEL"), Gxt("FES_DEE"));
                    }
                }};
                Ask(std::move(ask));
            };
        } else {
            row.description = filled ? "Save over this game." : "Save the game to this slot.";
            row.accept = [this, slot, state = saved.state] {
                Dialog ask;
                ask.title = Gxt("FET_SG");
                ask.message = Gxt(state == ui::kSlotFilled ? "FESZ_QO" : state == ui::kSlotCorrupted ? "FESZ_QC" : "FESZ_QZ");
                ask.buttons = {Gxt("FEM_NO"), Gxt("FEM_YES")};
                ask.actions = {nullptr, [this, slot] {
                    if (frontend_->SaveGame(slot)) {
                        // Screen 19: OK closes the menu (kActionMenuClose).
                        Dialog done;
                        done.title = Gxt("FET_SG");
                        done.message = Gxt("FES_SSC");
                        done.buttons = {Gxt("FEM_OK")};
                        done.actions = {[this] { Close(); }};
                        Ask(std::move(done));
                    } else {
                        Sound(kAudioFrontendError);
                        Message(Gxt("FET_SG"), Gxt("FES_CMP"));
                    }
                }};
                Ask(std::move(ask));
            };
        }
        rows.push_back(std::move(row));
    }
    if (view == View::SaveList) {
        Row cancel;
        cancel.id = "cancel";
        cancel.label = Gxt("FESZ_CA", "Cancel");
        cancel.description = "Leave without saving.";
        cancel.accept = [this] { Close(); };
        rows.push_back(std::move(cancel));
    }
    return rows;
}

Row GameMenu::RestoreDefaultsRow(std::int32_t page) {
    Row row;
    row.id = "defaults";
    row.label = Gxt("FET_DEF");
    row.description = "Set every option of this page back to the game's defaults.";
    row.accept = [this, page] {
        Dialog ask;
        ask.title = Gxt("FET_DEF");
        ask.message = Gxt("FED_RDP");
        ask.buttons = {Gxt("FEM_NO"), Gxt("FEM_YES")};
        ask.actions = {nullptr, [this, page] {
            SetDefaultPreferences(*settings_, page);
            if (page == kPageDisplay) {
                frontend_->SetMapLegend(settings_->mapLegend);
                if (context_.graphics) {
                    // The original's frame limiter default (on) has no rate: the port's frame
                    // limit keeps the player's.
                }
            }
            Changed();
            Message(Gxt("FET_DEF"), Gxt("FET_HRD"));
        }};
        Ask(std::move(ask));
    };
    return row;
}

std::vector<Row> GameMenu::ControlsRows() {
    std::vector<Row> rows;
    MenuSettings& s = *settings_;
    Row method;
    method.id = "control-method";
    method.kind = RowKind::Choice;
    method.label = Gxt("FEC_CFG");
    method.value = Gxt(s.controlMethod == 1 ? "FET_CCN" : "FET_SCN");
    method.description = "Mouse + Keys aims with the mouse; Joypad plays with a controller (the camera and the "
                         "vehicle controls follow the choice, as in the original).";
    method.step = [this](std::int32_t) {
        settings_->controlMethod = settings_->controlMethod == 0 ? 1 : 0;
        Changed();
    };
    rows.push_back(std::move(method));

    Row mouse;
    mouse.kind = RowKind::Header;
    mouse.id = "mouse-header";
    mouse.label = Gxt("FEC_MOU");
    rows.push_back(std::move(mouse));
    Row sensitivity;
    sensitivity.id = "mouse-sensitivity";
    sensitivity.kind = RowKind::Slider;
    sensitivity.label = Gxt("FEC_MSH");
    sensitivity.slider = s.mouseAccelHorizontal / 0.005f;
    sensitivity.description = "How far the camera turns for a move of the mouse.";
    sensitivity.step = [this](std::int32_t leftRight) {
        // CheckSliderMovement (0x573440): a fifteenth of 1/200 per step, 1/3200 .. 1/200.
        settings_->mouseAccelHorizontal = std::fmin(
            std::fmax(static_cast<float>(leftRight) * (1.0f / 200.0f) / 15.0f + settings_->mouseAccelHorizontal, 1.0f / 3200.0f),
            1.0f / 200.0f);
        Changed();
    };
    sensitivity.setSlider = [this](float f) {
        settings_->mouseAccelHorizontal = std::clamp(f * 0.005f, 1.0f / 3200.0f, 1.0f / 200.0f);
        Changed();
    };
    rows.push_back(std::move(sensitivity));
    Row invert;
    invert.id = "mouse-invert";
    invert.kind = RowKind::Toggle;
    invert.label = Gxt("FEC_IVV");
    invert.value = OnOff(!s.invertMouseY);
    invert.description = "Moving the mouse forward looks down.";
    invert.step = [this](std::int32_t) {
        settings_->invertMouseY = !settings_->invertMouseY;
        Changed();
    };
    rows.push_back(std::move(invert));
    for (const bool flying : {false, true}) {
        Row row;
        row.id = flying ? "mouse-fly" : "mouse-steer";
        row.kind = RowKind::Toggle;
        row.label = Gxt(flying ? "FET_MFL" : "FET_MST");
        const bool on = flying ? s.mouseFlying : s.mouseSteering;
        row.value = OnOff(on);
        row.description = flying ? "Fly aircraft with the mouse." : "Steer vehicles with the mouse.";
        row.enabled = false;
        row.disabledReason = kNotPorted;
        rows.push_back(std::move(row));
    }

    Row pad;
    pad.kind = RowKind::Header;
    pad.id = "pad-header";
    pad.label = Gxt("FEJ_TIT");
    rows.push_back(std::move(pad));
    static const char* const padKeys[6] = {"FEJ_INX", "FEJ_INY", "FEJ_RNX", "FEJ_RNY", "FEJ_INA", "FEJ_RNA"};
    static const std::int32_t padFlag[6] = {0, 1, 2, 3, 4, 5};
    static const char* const padIds[6] = {"pad-invert-lx", "pad-invert-ly", "pad-invert-rx", "pad-invert-ry",
                                         "pad-swap-left", "pad-swap-right"};
    for (int i = 0; i < 6; ++i) {
        Row row;
        row.id = padIds[i];
        row.kind = RowKind::Toggle;
        row.label = Gxt(padKeys[i]);
        row.value = OnOff(s.padFlags[static_cast<std::size_t>(padFlag[i])]);
        row.description = "A joypad axis option of the original.";
        row.enabled = false;
        row.disabledReason = kNotPorted;
        rows.push_back(std::move(row));
    }

    Row redefine;
    redefine.kind = RowKind::Header;
    redefine.id = "redefine-header";
    redefine.label = Gxt("FEC_RED");
    rows.push_back(std::move(redefine));
    for (const bool car : {false, true}) {
        Row row;
        row.id = car ? "bind-car" : "bind-foot";
        row.label = Gxt(car ? "FET_CCR" : "FET_CFT");
        row.description = car ? "Keys and mouse buttons of each action in a vehicle." :
                                "Keys and mouse buttons of each action on foot.";
        row.accept = [this, car] {
            parentSelected_.push_back(selected_);
            SetView(car ? View::BindCar : View::BindFoot);
        };
        rows.push_back(std::move(row));
    }
    rows.push_back(RestoreDefaultsRow(kPageController));
    return rows;
}

std::vector<Row> GameMenu::BindingRows(bool car) {
    std::vector<Row> rows;
    const std::vector<BindingRow> list = sa::menu::BindingRows(car, settings_->controlMethod == 1);
    // The keys of every row, to mark a key two actions of the list share. The default layout
    // shares some on purpose (the wheel cycles weapons and zooms the sniper scope): only a
    // sharing the default layout does not have is marked.
    static const ControllerConfig defaults = [] {
        ControllerConfig config;
        config.InitDefaultControlConfiguration(0);
        config.InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
        return config;
    }();
    const auto keysOf = [&](const ControllerConfig& config) {
        std::vector<std::vector<std::int32_t>> keys(list.size());
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].action < 0) {
                continue;
            }
            const auto& action = config.actions[static_cast<std::size_t>(list[i].action)];
            for (std::int32_t type = 0; type < 3; ++type) {
                const std::int32_t code = action[static_cast<std::size_t>(type)].keyCode;
                const bool blank = type == controller_type::Mouse ? code == 0 : code == rs_key::Null || code == 0;
                if (!blank) {
                    keys[i].push_back(type == controller_type::Mouse ? -code : code);
                }
            }
        }
        return keys;
    };
    const std::vector<std::vector<std::int32_t>> keys = keysOf(*controls_);
    const std::vector<std::vector<std::int32_t>> defaultKeys = keysOf(defaults);
    const auto has = [](const std::vector<std::int32_t>& v, std::int32_t key) { return std::find(v.begin(), v.end(), key) != v.end(); };
    for (std::size_t i = 0; i < list.size(); ++i) {
        Row row;
        row.kind = RowKind::Binding;
        row.id = std::string(car ? "car-" : "foot-") + list[i].gxt;
        row.label = Gxt(list[i].gxt);
        if (list[i].action < 0) {
            row.enabled = false;
            row.disabledReason = "The original cannot set a control for this action.";   // FET_EIG
            rows.push_back(std::move(row));
            continue;
        }
        const std::int32_t action = list[i].action;
        const auto& bound = controls_->actions[static_cast<std::size_t>(action)];
        // GetControllerSettingTextWithOrderNumber: the bindings in the order they were given.
        for (std::int32_t order = 1; order <= 4; ++order) {
            for (std::int32_t type = 0; type < 3; ++type) {
                const ControllerKey& key = bound[static_cast<std::size_t>(type)];
                if (key.order != order) {
                    continue;
                }
                Text text = type == controller_type::Mouse ? MouseBindingText(key.keyCode)
                                                           : KeyboardBindingText(key.keyCode, settings_->language);
                if (text.gxt.empty() && text.english.empty()) {
                    continue;
                }
                row.bindings.push_back(std::move(text));
            }
        }
        for (const std::int32_t key : keys[i]) {
            for (std::size_t j = 0; j < keys.size(); ++j) {
                if (j != i && list[j].action != action && has(keys[j], key) &&
                    !(has(defaultKeys[i], key) && has(defaultKeys[j], key))) {
                    row.conflict = true;
                }
            }
        }
        row.description = "Enter or a click, then press a key or a mouse button. Delete clears the action. "
                          "Esc cancels.";
        row.accept = [this, index = static_cast<std::int32_t>(i)] {
            listening_ = index;
            listenSkipRelease_ = false;   // a click starts this on its release: the next press is the key
            Sound(kAudioFrontendSelect);
        };
        row.step = [](std::int32_t) {};
        rows.push_back(std::move(row));
    }
    Row reset;
    reset.id = "controls-reset";
    reset.label = English("Default controls");
    reset.description = "Every key and mouse button back to the original's default layout "
                        "(CControllerConfigManager::InitDefaultControlConfiguration).";
    reset.accept = [this] {
        Dialog ask;
        ask.title = Gxt("FEC_RED");
        ask.message = English("Set every key and mouse button back to the default layout?");
        ask.buttons = {Gxt("FEM_NO"), Gxt("FEM_YES")};
        ask.actions = {nullptr, [this] {
            *controls_ = ControllerConfig();
            controls_->InitDefaultControlConfiguration(0);
            controls_->InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
            Changed();
        }};
        Ask(std::move(ask));
    };
    rows.push_back(std::move(reset));
    return rows;
}

void GameMenu::Bind(std::int32_t keyCode, bool mouse) {
    const std::vector<BindingRow> list = sa::menu::BindingRows(view_ == View::BindCar, settings_->controlMethod == 1);
    if (listening_ < 0 || listening_ >= static_cast<std::int32_t>(list.size())) {
        listening_ = -1;
        return;
    }
    const std::int32_t action = list[static_cast<std::size_t>(listening_)].action;
    listening_ = -1;
    if (action < 0) {
        return;
    }
    auto& bound = controls_->actions[static_cast<std::size_t>(action)];
    if (mouse) {
        controls_->SetMouseButtonAssociatedWithAction(action, keyCode);
    } else {
        // The first keyboard binding when it is blank, else the extra key when that is, else the
        // first is replaced (the port's rule; the original's redefine order is not ported).
        const auto blank = [](const ControllerKey& key) { return key.keyCode == rs_key::Null || key.keyCode == 0; };
        if (bound[controller_type::Keyboard].keyCode == keyCode || bound[controller_type::OptionalExtraKey].keyCode == keyCode) {
            Sound(kAudioFrontendSelect);
            return;
        }
        const std::int32_t type = blank(bound[controller_type::Keyboard]) ? controller_type::Keyboard
                                  : blank(bound[controller_type::OptionalExtraKey]) ? controller_type::OptionalExtraKey
                                                                                    : controller_type::Keyboard;
        controls_->SetControllerKeyAssociatedWithAction(action, keyCode, type);
    }
    Sound(kAudioFrontendSelect);
    Changed();
}

std::vector<Row> GameMenu::AudioRows() {
    std::vector<Row> rows;
    MenuSettings& s = *settings_;
    for (const bool radio : {true, false}) {
        Row row;
        row.id = radio ? "radio-volume" : "sfx-volume";
        row.kind = RowKind::Slider;
        row.label = Gxt(radio ? "FEA_MUS" : "FEA_SFX");
        row.slider = static_cast<float>(radio ? s.radioVolume : s.sfxVolume) / 64.0f;
        row.description = radio ? "Volume of the radio and the music." : "Volume of the sound effects and speech.";
        row.step = [this, radio](std::int32_t leftRight) {
            // CheckSliderMovement: 4 per step, 0 .. 64.
            std::uint8_t& volume = radio ? settings_->radioVolume : settings_->sfxVolume;
            volume = static_cast<std::uint8_t>(std::clamp(4 * leftRight + volume, 0, 64));
            if (!radio) {
                Sound(kAudioFrontendNoiseTest);
            }
            Changed();
        };
        row.setSlider = [this, radio](float f) {
            std::uint8_t& volume = radio ? settings_->radioVolume : settings_->sfxVolume;
            const auto next = static_cast<std::uint8_t>(std::clamp(static_cast<std::int32_t>(std::lround(f * 64.0f)), 0, 64));
            if (next != volume) {
                volume = next;
                Changed();
            }
        };
        rows.push_back(std::move(row));
    }
    Row eq;
    eq.id = "radio-eq";
    eq.kind = RowKind::Toggle;
    eq.label = Gxt("FEA_BAS");
    eq.value = OnOff(s.radioEq);
    eq.description = "The radio's bass boost.";
    eq.step = [this](std::int32_t) {
        settings_->radioEq = !settings_->radioEq;
        Changed();
    };
    rows.push_back(std::move(eq));
    Row tune;
    tune.id = "radio-autotune";
    tune.kind = RowKind::Toggle;
    tune.label = Gxt("FEA_ART");
    tune.value = OnOff(s.radioAutoSelect);
    tune.description = "Getting into a vehicle tunes to your favourite station.";
    tune.step = [this](std::int32_t) {
        settings_->radioAutoSelect = !settings_->radioAutoSelect;
        Changed();
    };
    rows.push_back(std::move(tune));
    Row station;
    station.id = "radio-station";
    station.kind = RowKind::Choice;
    station.label = Gxt("FEA_RSS");
    station.value = Text{AudioRadioTrackManager::GetRadioStationNameKey(static_cast<std::int8_t>(s.radioStation)),
                         std::to_string(s.radioStation), {}};
    station.description = "The station the radio plays first; the original previews it here.";
    station.enabled = false;
    station.disabledReason = kNotPorted;
    rows.push_back(std::move(station));

    Row tracks;
    tracks.kind = RowKind::Header;
    tracks.id = "user-tracks-header";
    tracks.label = Gxt("FEA_TIT");
    rows.push_back(std::move(tracks));
    Row mode;
    mode.id = "user-tracks-mode";
    mode.kind = RowKind::Choice;
    mode.label = Gxt("FEA_MPM");
    static const char* const modeKeys[3] = {"FEA_PR1", "FEA_PR2", "FEA_PR3"};
    mode.value = Gxt(modeKeys[std::clamp<std::int32_t>(s.radioMode, 0, 2)]);
    mode.description = "How the user track player picks the next song: as a radio station, at random or in order. "
                       "Put shortcuts to your music in the User Tracks folder.";
    mode.step = [this](std::int32_t direction) {
        settings_->radioMode = static_cast<std::int8_t>(Wrap(settings_->radioMode + direction, 3));
        Changed();
    };
    rows.push_back(std::move(mode));
    Row autoScan;
    autoScan.id = "user-tracks-autoscan";
    autoScan.kind = RowKind::Toggle;
    autoScan.label = Gxt("FEA_AMS");
    autoScan.value = OnOff(s.tracksAutoScan);
    autoScan.description = "Scan the User Tracks folder each time the game starts.";
    autoScan.enabled = false;
    autoScan.disabledReason = kNotPorted;
    rows.push_back(std::move(autoScan));
    Row scan;
    scan.id = "user-tracks-scan";
    scan.label = Gxt("FEA_SCN");
    scan.description = "Read the User Tracks folder now (CAEUserRadioTrackManager::ScanUserTracks).";
    scan.enabled = false;
    scan.disabledReason = kNotPorted;
    rows.push_back(std::move(scan));
    rows.push_back(RestoreDefaultsRow(kPageAudio));
    return rows;
}

std::vector<Row> GameMenu::DisplayRows() {
    std::vector<Row> rows;
    MenuSettings& s = *settings_;
    Row brightness;
    brightness.id = "brightness";
    brightness.kind = RowKind::Slider;
    brightness.label = Gxt("FED_BRI");
    brightness.slider = static_cast<float>(s.brightness) / 384.0f;
    brightness.description = "The picture's gamma (CGamma::SetGamma).";
    brightness.step = [this](std::int32_t leftRight) {
        settings_->brightness = std::clamp(
            static_cast<std::int32_t>(static_cast<float>(leftRight) * (363.0f / 15.0f) + static_cast<float>(settings_->brightness)), 0, 384);
        Changed();
    };
    brightness.setSlider = [this](float f) {
        const std::int32_t next = std::clamp(static_cast<std::int32_t>(std::lround(f * 384.0f)), 0, 384);
        if (next != settings_->brightness) {
            settings_->brightness = next;
            Changed();
        }
    };
    rows.push_back(std::move(brightness));
    const auto toggle = [&](const char* id, const char* key, bool value, std::string description, auto flip) {
        Row row;
        row.id = id;
        row.kind = RowKind::Toggle;
        row.label = Gxt(key);
        row.value = OnOff(value);
        row.description = std::move(description);
        row.step = [this, flip](std::int32_t) {
            flip();
            Changed();
        };
        rows.push_back(std::move(row));
    };
    toggle("legend", "MAP_LEG", s.mapLegend, "The legend of the blips beside the map.",
           [this] { frontend_->SetMapLegend(!settings_->mapLegend); });
    Row radar;
    radar.id = "radar-mode";
    radar.kind = RowKind::Choice;
    radar.label = Gxt("FED_RDR");
    radar.value = Gxt(s.radarMode == 0 ? "FED_RDM" : s.radarMode == 1 ? "FED_RDB" : "FEM_OFF");
    radar.description = "What the radar shows: the map and blips, the blips only, or nothing.";
    radar.step = [this](std::int32_t direction) {
        settings_->radarMode = Wrap(settings_->radarMode + direction, 3);
        Changed();
    };
    rows.push_back(std::move(radar));
    toggle("hud", "FED_HUD", s.hud, "Show the HUD: money, health, weapon, radar.", [this] { settings_->hud = !settings_->hud; });
    toggle("subtitles", "FED_SUB", s.subtitles, "Subtitles of the cutscenes and the mission dialogue.",
           [this] { settings_->subtitles = !settings_->subtitles; });
    toggle("gallery", "FED_GLS", s.savePhotos, "Save the photos taken with the camera to the Gallery folder.",
           [this] { settings_->savePhotos = !settings_->savePhotos; });

    Row advanced;
    advanced.kind = RowKind::Header;
    advanced.id = "advanced-header";
    advanced.label = Gxt("FED_ADV");
    rows.push_back(std::move(advanced));
    Row distance;
    distance.id = "draw-distance";
    distance.kind = RowKind::Slider;
    distance.label = Gxt("FEM_LOD");
    distance.slider = (s.drawDistance - 0.925f) / 0.875f;
    distance.description = "How far the world's detailed models are drawn (CRenderer::ms_lodDistScale).";
    distance.step = [this](std::int32_t leftRight) {
        constexpr float step = 7.0f / 128.0f;
        const float next = leftRight <= 0 ? settings_->drawDistance - step : settings_->drawDistance + step;
        settings_->drawDistance = std::clamp(next, 0.925f, 1.8f);
        Changed();
    };
    distance.setSlider = [this](float f) {
        settings_->drawDistance = std::clamp(0.925f + std::clamp(f, 0.0f, 1.0f) * 0.875f, 0.925f, 1.8f);
        Changed();
    };
    rows.push_back(std::move(distance));
    // The original's frame limiter is the port's frame limit (a shared graphics option).
    Row limiter;
    limiter.id = "frame-limiter";
    limiter.kind = RowKind::Choice;
    limiter.label = Gxt("FEM_FRM");
    limiter.description = "Caps the frame rate. The game itself always runs its own fixed step, so any rate plays "
                          "the same.";
    const sa::gfx::Setting* limit = context_.graphics ? context_.graphics->GetRegistry().Find("framelimit") : nullptr;
    if (limit) {
        const std::int32_t value = context_.graphics->Value("framelimit");
        limiter.value = English(value == 0 ? "OFF" : limit->values[static_cast<std::size_t>(value)].name + " FPS");
        limiter.step = [this, limit](std::int32_t direction) {
            const std::int32_t count = static_cast<std::int32_t>(limit->values.size());
            const std::int32_t next = Wrap(context_.graphics->Value("framelimit") + direction, count);
            context_.graphics->SetModernValue("framelimit", next);
            settings_->frameLimiter = next != 0;
            requests_.graphicsApplied = true;
            Changed();
        };
    } else {
        limiter.value = OnOff(s.frameLimiter);
        limiter.enabled = false;
        limiter.disabledReason = "The graphics settings are not loaded.";
    }
    rows.push_back(std::move(limiter));
    toggle("widescreen", "FED_WIS", s.widescreen, "A 16:9 picture in the original's way (the HUD and the view).",
           [this] { settings_->widescreen = !settings_->widescreen; });
    Row fx;
    fx.id = "fx-quality";
    fx.kind = RowKind::Choice;
    fx.label = Gxt("FED_FXQ");
    static const char* const fxKeys[4] = {"FED_FXL", "FED_FXM", "FED_FXH", "FED_FXV"};
    fx.value = Gxt(fxKeys[std::clamp(s.fxQuality, 0, 3)]);
    fx.description = "Particles, shadows, sky and texture filtering, as the original's quality levels.";
    fx.step = [this](std::int32_t direction) {
        settings_->fxQuality = Wrap(settings_->fxQuality + direction, 4);
        Changed();
    };
    rows.push_back(std::move(fx));
    Row mip;
    mip.id = "mip-mapping";
    mip.kind = RowKind::Toggle;
    mip.label = Gxt("FED_MIP");
    mip.value = OnOff(s.mipMapping);
    mip.description = "Smaller copies of the textures for far surfaces; the original changes it only before a game.";
    mip.enabled = false;
    mip.disabledReason = kNotPorted;
    rows.push_back(std::move(mip));
    Row aa;
    aa.id = "antialiasing";
    aa.kind = RowKind::Choice;
    aa.label = Gxt("FED_AAS");
    const std::uint32_t top = context_.silentPatchAntialiasing
        ? SilentPatchMaxMultiSamplingLevels(context_.maxMultiSamplingLevels)
        : context_.antialiasingLevelCap != 0 && context_.maxMultiSamplingLevels > context_.antialiasingLevelCap
            ? context_.antialiasingLevelCap : context_.maxMultiSamplingLevels;
    if (s.antialiasing <= 1) {
        aa.value = Gxt("FEM_OFF");
    } else {
        aa.value = English(context_.silentPatchAntialiasing ? std::to_string(SilentPatchMultiSampleType(s.antialiasing)) + "x"
                                                            : std::to_string(s.antialiasing - 1));
    }
    aa.description = "Smooths the edges. The renderer has no multisampling: any level above off draws SMAA "
                     "(docs/adr/0159-deferred-only.ru.md).";
    aa.step = [this, top](std::int32_t direction) {
        // 1 .. top as ProcessMenuOptions steps the shown level; applied at once.
        const std::int32_t levels = static_cast<std::int32_t>(std::max<std::uint32_t>(top, 1));
        settings_->antialiasing = Wrap(settings_->antialiasing - 1 + direction, levels) + 1;
        Changed();
    };
    rows.push_back(std::move(aa));
    // Resolution and window mode: the host's window, applied with the row below.
    Row resolution;
    resolution.id = "resolution";
    resolution.kind = RowKind::Choice;
    resolution.label = Gxt("FED_RES");
    const std::int32_t shownResolution = pendingResolution_ >= 0 ? pendingResolution_ : context_.resolution;
    resolution.value = English(shownResolution >= 0 && shownResolution < static_cast<std::int32_t>(context_.resolutions.size())
                                   ? context_.resolutions[static_cast<std::size_t>(shownResolution)] : "-");
    resolution.pending = pendingResolution_ >= 0 && pendingResolution_ != context_.resolution;
    resolution.description = "The screen resolution. Choose, then Apply display mode.";
    resolution.enabled = !context_.resolutions.empty();
    resolution.disabledReason = "The window's modes are not known.";
    resolution.step = [this](std::int32_t direction) {
        const std::int32_t count = static_cast<std::int32_t>(context_.resolutions.size());
        const std::int32_t from = pendingResolution_ >= 0 ? pendingResolution_ : std::max(context_.resolution, 0);
        pendingResolution_ = Wrap(from + direction, count);
    };
    rows.push_back(std::move(resolution));
    Row window;
    window.id = "window-mode";
    window.kind = RowKind::Choice;
    window.label = English("Window mode");
    static const char* const windowNames[3] = {"Fullscreen", "Borderless", "Windowed"};
    const std::int32_t shownWindow = pendingWindowMode_ >= 0 ? pendingWindowMode_ : context_.windowMode;
    window.value = English(windowNames[std::clamp(shownWindow, 0, 2)]);
    window.pending = pendingWindowMode_ >= 0 && pendingWindowMode_ != context_.windowMode;
    window.description = "Fullscreen, a borderless window over the desktop, or a window.";
    window.step = [this](std::int32_t direction) {
        const std::int32_t from = pendingWindowMode_ >= 0 ? pendingWindowMode_ : context_.windowMode;
        pendingWindowMode_ = Wrap(from + direction, 3);
    };
    rows.push_back(std::move(window));
    Row apply;
    apply.id = "apply-display-mode";
    apply.label = English("Apply display mode");
    const bool modePending = (pendingResolution_ >= 0 && pendingResolution_ != context_.resolution) ||
                             (pendingWindowMode_ >= 0 && pendingWindowMode_ != context_.windowMode);
    apply.enabled = modePending;
    apply.disabledReason = "Nothing to apply.";
    apply.description = "Use the resolution and window mode chosen above.";
    apply.accept = [this] {
        requests_.applyDisplayMode = true;
        requests_.resolution = pendingResolution_ >= 0 ? pendingResolution_ : context_.resolution;
        requests_.windowMode = pendingWindowMode_ >= 0 ? pendingWindowMode_ : context_.windowMode;
        context_.resolution = requests_.resolution;
        context_.windowMode = requests_.windowMode;
        pendingResolution_ = pendingWindowMode_ = -1;
    };
    rows.push_back(std::move(apply));
    rows.push_back(RestoreDefaultsRow(kPageDisplay));
    return rows;
}

std::vector<Row> GameMenu::LanguageRows() {
    std::vector<Row> rows;
    // The languages of the 1.0 US table (screen 28): FEL_ENG and FEL_SPA.
    const std::pair<const char*, std::uint8_t> languages[] = {{"FEL_ENG", kLanguageAmerican}, {"FEL_SPA", kLanguageSpanish}};
    for (const auto& [key, language] : languages) {
        Row row;
        row.id = language == kLanguageAmerican ? "english" : "spanish";
        row.kind = RowKind::Toggle;
        row.label = Gxt(key);
        // The chosen language says so; the other is chosen by Enter or a click (no arrows).
        row.value = settings_->language == language ? English("Selected") : English("");
        row.restart = true;
        row.description = "The game's text in this language (its GXT file). The port changes it at the next start.";
        row.enabled = context_.languages[language];
        row.disabledReason = "The text file of this language is not in your game's content.";
        const auto choose = [this, language = language] {
            if (settings_->language != language) {
                settings_->language = language;
                Changed();
            }
        };
        row.step = [choose](std::int32_t) { choose(); };
        row.accept = choose;
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<Row> GameMenu::StatsRows() {
    std::vector<Row> rows;
    static const char* const keys[8] = {"FES_PLA", "FES_MON", "FES_WEA", "FES_CRI", "FES_GAN", "FES_ACH", "FES_MIS", "FES_MSC"};
    for (std::int32_t page = 0; page < 8; ++page) {
        Row row;
        row.id = std::string("stats-") + keys[page];
        row.label = Gxt(keys[page]);
        row.enabled = context_.hasStats;
        row.disabledReason = "No stats yet.";
        row.accept = [this, page] { statsPage_ = page; };
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<Row> GameMenu::GraphicsRows() {
    std::vector<Row> rows;
    if (!graphics_ || !context_.graphics) {
        Row none;
        none.id = "graphics-none";
        none.label = English("Graphics settings are not loaded.");
        none.enabled = false;
        rows.push_back(std::move(none));
        return rows;
    }
    using namespace sa::gfx;
    const Profile& edited = graphics_->Edited();
    const Profile& live = *context_.graphics;
    const std::vector<ScreenRow> model = graphics_->Rows();
    for (std::size_t i = 0; i < model.size(); ++i) {
        const ScreenRow& item = model[i];
        if (item.kind == sa::gfx::RowKind::Footer) {
            continue;   // the buttons under the list
        }
        Row row;
        row.kind = sa::menu::RowKind::Choice;
        const auto press = [this, index = static_cast<std::int32_t>(i)](ScreenKey key) {
            graphics_->SelectRow(index);
            const ScreenResult result = graphics_->Press(key, *context_.graphics);
            requests_.graphicsApplied |= result.applied;
        };
        row.step = [press](std::int32_t direction) { press(direction < 0 ? ScreenKey::Left : ScreenKey::Right); };
        row.accept = [press] { press(ScreenKey::Accept); };
        if (item.kind == sa::gfx::RowKind::Mode) {
            row.id = "gfx-mode";
            row.label = English("Graphics");
            row.value = English(edited.GetMode() == Mode::Modern ? "Modern" : "Original");
            row.pending = edited.GetMode() != live.GetMode();
            row.description = "Original shows the game as the original executable draws it: every visual change of "
                              "the port is off and there are no Unreal post effects. Bug fixes and widescreen stay. "
                              "Modern uses your modern settings below; switching back and forth never loses them.";
        } else if (item.kind == sa::gfx::RowKind::Preset) {
            row.id = "gfx-preset";
            row.label = English("Preset");
            row.value = English(PresetName(edited.CurrentPreset()));
            row.pending = edited.CurrentPreset() != live.CurrentPreset();
            row.description = "Low, Medium, High and Ultra set render scale, anti-aliasing, detail distance, grass, "
                              "bloom and lens flares together. High is the port's default.";
        } else {
            const Setting& setting = *item.setting;
            const std::int32_t value = edited.Value(setting.id);
            row.id = "gfx-" + setting.id;
            row.label = English(setting.label);
            row.value = English(setting.values[static_cast<std::size_t>(value)].name);
            row.pending = value != live.Value(setting.id);
            row.restart = setting.applies == Applies::Restart;
            row.enabled = graphics_->Enabled(item);
            row.disabledReason = "Switch Graphics to Modern to change this.";
            std::string text = setting.description;
            if (setting.scope == Scope::Look) {
                text += "\nOriginal: " + setting.values[static_cast<std::size_t>(setting.original)].name +
                        ". Modern default: " + setting.values[static_cast<std::size_t>(setting.modern)].name + ".";
            } else {
                text += "\nYours in both modes: not part of the look.";
            }
            const std::string& cost = setting.values[static_cast<std::size_t>(value)].note;
            if (!cost.empty() && setting.applies == Applies::Live) {
                text += "\nGPU cost: " + cost + ".";
            }
            if (!setting.reference.empty()) {
                text += "\nMore: " + setting.reference;
            }
            row.description = std::move(text);
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

// ---- Input ------------------------------------------------------------------------------------

void GameMenu::Move(std::int32_t delta) {
    const std::vector<Row> rows = Rows();
    const std::int32_t count = static_cast<std::int32_t>(rows.size());
    if (count == 0) {
        return;
    }
    std::int32_t next = selected_;
    for (std::int32_t tries = 0; tries < count; ++tries) {
        next = Wrap(next + delta, count);
        if (rows[static_cast<std::size_t>(next)].kind != RowKind::Header) {
            break;
        }
    }
    if (next != selected_) {
        selected_ = next;
        Sound(kAudioFrontendHighlight);
    }
    // Keep the selection in view.
    if (layout_.visibleRows > 0) {
        if (selected_ < scroll_) {
            scroll_ = selected_;
        } else if (selected_ >= scroll_ + layout_.visibleRows) {
            scroll_ = selected_ - layout_.visibleRows + 1;
        }
    }
}

void GameMenu::StepRow(std::int32_t index, std::int32_t direction) {
    std::vector<Row> rows = Rows();
    if (index < 0 || index >= static_cast<std::int32_t>(rows.size())) {
        return;
    }
    Row& row = rows[static_cast<std::size_t>(index)];
    if (!row.enabled) {
        Sound(kAudioFrontendError);
        return;
    }
    if (row.step) {
        row.step(direction);
        if (row.kind != RowKind::Slider || row.id != "sfx-volume") {
            Sound(kAudioFrontendSelect);
        }
    }
}

void GameMenu::AcceptRow(std::int32_t index) {
    std::vector<Row> rows = Rows();
    if (index < 0 || index >= static_cast<std::int32_t>(rows.size())) {
        return;
    }
    Row& row = rows[static_cast<std::size_t>(index)];
    if (!row.enabled || row.kind == RowKind::Header) {
        Sound(kAudioFrontendError);
        return;
    }
    if (row.accept) {
        Sound(kAudioFrontendSelect);
        row.accept();
    } else if (row.step && (row.kind == RowKind::Toggle || row.kind == RowKind::Choice)) {
        row.step(1);
        Sound(kAudioFrontendSelect);
    }
}

void GameMenu::Back() {
    if (dialog_) {
        Dialog dialog = std::move(*dialog_);
        dialog_.reset();
        const std::size_t cancel = static_cast<std::size_t>(std::clamp<std::int32_t>(dialog.cancel, 0, static_cast<std::int32_t>(dialog.actions.size()) - 1));
        Sound(kAudioFrontendBack);
        if (!dialog.actions.empty() && dialog.actions[cancel]) {
            dialog.actions[cancel]();
        }
        return;
    }
    if (listening_ >= 0) {
        listening_ = -1;
        Sound(kAudioFrontendBack);
        return;
    }
    if (view_ == View::LoadList || view_ == View::DeleteList || view_ == View::BindFoot || view_ == View::BindCar) {
        if (!saveMenu_) {
            const std::int32_t back = parentSelected_.empty() ? 0 : parentSelected_.back();
            if (!parentSelected_.empty()) {
                parentSelected_.pop_back();
            }
            SetView(view_ == View::BindFoot || view_ == View::BindCar ? View::Controls : View::Game);
            selected_ = back;
            Sound(kAudioFrontendBack);
            return;
        }
    }
    if (saveMenu_) {
        Close();
        return;
    }
    LeaveGraphics([this] {
        if (!mainMenu_) {
            Close();   // Escape from the pause menu resumes the game
            return;
        }
        // The main menu does not close (CheckForMenuClosing); Back goes to its first tab.
        if (tab_ != Tab::Game) {
            tab_ = Tab::Game;
            SetView(View::Game);
            Sound(kAudioFrontendBack);
        } else {
            Sound(kAudioFrontendError);
        }
    });
}

void GameMenu::Press(Key key) {
    if (dialog_) {
        Dialog& dialog = *dialog_;
        const std::int32_t count = static_cast<std::int32_t>(dialog.buttons.size());
        switch (key) {
        case Key::Up:
        case Key::Left:
            dialog.selected = Wrap(dialog.selected - 1, count);
            Sound(kAudioFrontendHighlight);
            break;
        case Key::Down:
        case Key::Right:
            dialog.selected = Wrap(dialog.selected + 1, count);
            Sound(kAudioFrontendHighlight);
            break;
        case Key::Accept: {
            Dialog taken = std::move(dialog);
            dialog_.reset();
            Sound(kAudioFrontendSelect);
            const auto& action = taken.actions[static_cast<std::size_t>(taken.selected)];
            if (action) {
                action();
            }
            break;
        }
        case Key::Back:
            Back();
            break;
        default:
            break;
        }
        return;
    }
    if (listening_ >= 0) {
        if (key == Key::Back) {
            Back();
        }
        return;   // the key itself arrives as boundKeyCode
    }
    const bool embeddedKeys = view_ == View::Map || view_ == View::Brief;
    switch (key) {
    case Key::Up:
    case Key::Down:
        if (view_ == View::Stats) {
            statsPage_ = Wrap(statsPage_ + (key == Key::Up ? -1 : 1), 8);
            selected_ = statsPage_;
            Sound(kAudioFrontendHighlight);
        } else if (!embeddedKeys) {
            Move(key == Key::Up ? -1 : 1);
        }
        break;
    case Key::Left:
    case Key::Right:
        if (!embeddedKeys && view_ != View::Stats) {
            StepRow(selected_, key == Key::Left ? -1 : 1);
        }
        break;
    case Key::Accept:
        if (!embeddedKeys && view_ != View::Stats) {
            AcceptRow(selected_);
        }
        break;
    case Key::Back:
        Back();
        break;
    case Key::NextTab:
    case Key::PrevTab: {
        const std::vector<Tab> tabs = Tabs();
        const auto at = std::find(tabs.begin(), tabs.end(), tab_);
        const std::int32_t index = at == tabs.end() ? 0 : static_cast<std::int32_t>(at - tabs.begin());
        SelectTab(tabs[static_cast<std::size_t>(Wrap(index + (key == Key::NextTab ? 1 : -1), static_cast<std::int32_t>(tabs.size())))]);
        break;
    }
    case Key::PageUp:
    case Key::PageDown:
        if (view_ == View::Graphics && graphics_) {
            graphicsTab_ = Wrap(graphicsTab_ + (key == Key::PageDown ? 1 : -1), sa::gfx::kCategoryCount);
            graphics_->SelectTab(graphicsTab_);
            selected_ = std::min(selected_, static_cast<std::int32_t>(Rows().size()) - 1);
            Sound(kAudioFrontendHighlight);
        } else if (!embeddedKeys) {
            Move(key == Key::PageUp ? -std::max(layout_.visibleRows - 1, 1) : std::max(layout_.visibleRows - 1, 1));
        }
        break;
    case Key::Apply:
    case Key::Revert:
        if (view_ == View::Graphics && graphics_ && context_.graphics) {
            const sa::gfx::ScreenResult result = graphics_->Press(
                key == Key::Apply ? sa::gfx::ScreenKey::Apply : sa::gfx::ScreenKey::Revert, *context_.graphics);
            requests_.graphicsApplied |= result.applied;
            Sound(kAudioFrontendSelect);
        }
        break;
    case Key::Clear:
        if (view_ == View::BindFoot || view_ == View::BindCar) {
            const std::vector<BindingRow> list = sa::menu::BindingRows(view_ == View::BindCar, settings_->controlMethod == 1);
            if (selected_ >= 0 && selected_ < static_cast<std::int32_t>(list.size()) && list[static_cast<std::size_t>(selected_)].action >= 0) {
                const std::int32_t action = list[static_cast<std::size_t>(selected_)].action;
                for (std::int32_t type = 0; type < 3; ++type) {
                    controls_->ClearSettingsAssociatedWithAction(action, type);
                }
                Sound(kAudioFrontendSelect);
                Changed();
            }
        }
        break;
    case Key::Pause:
        if (!mainMenu_ && !saveMenu_) {
            LeaveGraphics([this] { Close(); });
        }
        break;
    }
}

void GameMenu::ClampScroll() {
    const std::int32_t count = static_cast<std::int32_t>(Rows().size());
    const std::int32_t most = std::max(0, count - std::max(layout_.visibleRows, 1));
    scroll_ = std::clamp(scroll_, 0, most);
}

void GameMenu::Mouse(const Input& input) {
    if (input.mouseMoved) {
        pointerShown_ = true;
    }
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    const Hit hit = pointerShown_ ? layout_.HitTest(input.mouseX, input.mouseY) : Hit{};
    if (input.mouseMoved || input.leftPressed) {
        if (hit != hover_ && (hit.kind == HitKind::Tab || hit.kind == HitKind::DialogButton || hit.kind == HitKind::Footer ||
                              hit.kind == HitKind::Back || hit.kind == HitKind::SubTab)) {
            Sound(kAudioFrontendHighlight);
        }
        hover_ = hit;
        // The focus follows the pointer over the list, as the original's rows do (m_nHoverOption).
        const bool rowHit = hit.kind == HitKind::Row || hit.kind == HitKind::RowLeftArrow ||
                            hit.kind == HitKind::RowRightArrow || hit.kind == HitKind::RowSlider;
        if (rowHit && !dialog_ && listening_ < 0 && hit.index != selected_) {
            const std::vector<Row> rows = Rows();
            if (hit.index < static_cast<std::int32_t>(rows.size()) && rows[static_cast<std::size_t>(hit.index)].kind != RowKind::Header) {
                selected_ = hit.index;
                // CMenuManager::UserInput (0x57FD70, call at 0x57FFCD): the pointer moving the
                // entry to another one reports AE_FRONTEND_HIGHLIGHT, as the keys do (bug 329).
                Sound(kAudioFrontendHighlight);
                if (view_ == View::Stats) {
                    statsPage_ = hit.index;
                }
            }
        }
        if (dialog_ && hit.kind == HitKind::DialogButton) {
            dialog_->selected = hit.index;
        }
    }
    if (input.wheel != 0 && !dialog_ && listening_ < 0 && view_ != View::Map && view_ != View::Brief) {
        scroll_ -= input.wheel;
        ClampScroll();
    }
    if (input.rightPressed && listening_ < 0) {
        // The map's own right click (the waypoint) stays the map's when it is over the map.
        const bool overMap = view_ == View::Map && !dialog_ && hit.kind == HitKind::None;
        if (!overMap) {
            Back();
            return;
        }
    }
    if (input.leftPressed) {
        pressed_ = hit;
        if (dialog_) {
            return;
        }
        switch (hit.kind) {
        case HitKind::RowSlider: {
            std::vector<Row> rows = Rows();
            Row& row = rows[static_cast<std::size_t>(hit.index)];
            if (row.enabled && row.setSlider) {
                dragging_ = true;
            }
            break;
        }
        case HitKind::RowLeftArrow:
        case HitKind::RowRightArrow:
            StepRow(hit.index, hit.kind == HitKind::RowLeftArrow ? -1 : 1);
            break;
        default:
            break;
        }
    }
    if (dragging_ && (input.leftHeld || input.leftPressed)) {
        for (const Box& box : layout_.boxes) {
            if (box.hit.kind == HitKind::RowSlider && box.hit.index == pressed_.index) {
                std::vector<Row> rows = Rows();
                if (pressed_.index < static_cast<std::int32_t>(rows.size())) {
                    const float width = std::max(box.rect.x2 - box.rect.x1, 1.0f);
                    rows[static_cast<std::size_t>(pressed_.index)].setSlider(std::clamp((input.mouseX - box.rect.x1) / width, 0.0f, 1.0f));
                }
                break;
            }
        }
    }
    if (input.leftReleased) {
        const Hit down = pressed_;
        pressed_ = {};
        if (dragging_) {
            dragging_ = false;
            Sound(kAudioFrontendSelect);
            return;
        }
        if (listenSkipRelease_) {
            listenSkipRelease_ = false;
            if (listening_ >= 0) {
                return;   // the click that started listening is not the key
            }
        }
        if (hit != down || hit.kind == HitKind::None) {
            return;
        }
        switch (hit.kind) {
        case HitKind::Tab: {
            const std::vector<Tab> tabs = Tabs();
            if (hit.index >= 0 && hit.index < static_cast<std::int32_t>(tabs.size())) {
                SelectTab(tabs[static_cast<std::size_t>(hit.index)]);
            }
            break;
        }
        case HitKind::Row:
            if (view_ == View::Stats) {
                statsPage_ = hit.index;
                selected_ = hit.index;
                Sound(kAudioFrontendSelect);
            } else {
                AcceptRow(hit.index);
            }
            break;
        case HitKind::DialogButton:
            if (dialog_) {
                dialog_->selected = hit.index;
                Press(Key::Accept);
            }
            break;
        case HitKind::Back:
            Back();
            break;
        case HitKind::SubTab:
            if (graphics_) {
                graphicsTab_ = hit.index;
                graphics_->SelectTab(graphicsTab_);
                Sound(kAudioFrontendHighlight);
            }
            break;
        case HitKind::Footer:
            if (graphics_ && context_.graphics) {
                // Apply, Revert, Defaults.
                const std::vector<sa::gfx::ScreenRow> model = graphics_->Rows();
                graphics_->SelectRow(static_cast<std::int32_t>(model.size()) - 1);
                graphics_->SelectFooter(static_cast<sa::gfx::FooterButton>(hit.index));
                const sa::gfx::ScreenResult result = graphics_->Press(sa::gfx::ScreenKey::Accept, *context_.graphics);
                requests_.graphicsApplied |= result.applied;
                graphics_->SelectRow(0);
                Sound(kAudioFrontendSelect);
            }
            break;
        case HitKind::ScrollUp:
            scroll_ -= 1;
            ClampScroll();
            break;
        case HitKind::ScrollDown:
            scroll_ += 1;
            ClampScroll();
            break;
        default:
            break;
        }
    }
}

void GameMenu::Frame(const ui::Screen& screen, const Input& input, const Context& context) {
    context_ = context;
    screen_ = screen;
    embeddedInput_ = {};
    if (!active_) {
        // Escape (or the pad's Start) opens the pause menu during a game.
        const bool open = std::find(input.keys.begin(), input.keys.end(), Key::Back) != input.keys.end() ||
                          std::find(input.keys.begin(), input.keys.end(), Key::Pause) != input.keys.end();
        if (open && context.gameRunning) {
            Open(context);
            BuildLayout(screen);
        }
        return;
    }
    if (mainMenu_ && context.gameRunning && !saveMenu_) {
        mainMenu_ = false;   // a game started behind the menu
    }
    if (graphics_ && view_ == View::Graphics && context.graphics) {
        graphics_->SetAvailability(context.graphicsAvailable);
    }
    BuildLayout(screen);
    // A row waiting for a key takes the first key or mouse button (Esc cancels it).
    if (listening_ >= 0) {
        const bool escape = std::find(input.keys.begin(), input.keys.end(), Key::Back) != input.keys.end();
        if (escape) {
            Back();
        } else if (input.boundKeyCode >= 0) {
            Bind(input.boundKeyCode, false);
        } else if (input.boundMouseButton > 0 && !(input.boundMouseButton == mouse_button::Left && listenSkipRelease_)) {
            Bind(input.boundMouseButton, true);
            listenSkipRelease_ = input.boundMouseButton == mouse_button::Left;
        }
        if (input.leftReleased) {
            listenSkipRelease_ = false;
        }
        BuildLayout(screen);
        return;
    }
    for (const Key key : input.keys) {
        if (!active_) {
            break;
        }
        Press(key);
    }
    if (active_) {
        Mouse(input);
    }
    if (!active_) {
        return;
    }
    ClampScroll();
    BuildLayout(screen);
    // The embedded page's input: the original menu's, without what belongs to this menu's frame.
    if (EmbeddedScreen() >= 0) {
        ui::MenuInputs in = input.raw;
        in.escJustPressed = false;
        in.enterJustPressed = in.enterJustReleased = false;
        const Hit hit = layout_.HitTest(input.mouseX, input.mouseY);
        const bool overFrame = hit.kind != HitKind::None && pointerShown_;
        if (view_ == View::Stats) {
            // The list is this menu's; left and right turn the scrolling as on the original page.
            in.upJustPressed = in.downJustPressed = in.upHeld = in.downHeld = false;
            in.mouseLeftJustPressed = in.mouseLeftJustReleased = in.mouseLeftHeld = false;
            in.wheelUp = in.wheelDown = false;
        } else if (view_ == View::Brief) {
            in.upJustPressed |= input.wheel > 0;
            in.downJustPressed |= input.wheel < 0;
            in.mouseLeftJustPressed = in.mouseLeftJustReleased = in.mouseLeftHeld = false;
        } else if (overFrame || dragging_) {
            in.mouseLeftJustPressed = in.mouseLeftJustReleased = in.mouseLeftHeld = false;
            in.mouseRightJustPressed = false;
            in.wheelUp = in.wheelDown = false;
        }
        embeddedInput_ = in;
    }
}

}
