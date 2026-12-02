// The port's game menu (GameMenu.h, docs/notes/game-menu.ru.md): its tabs and rows, keyboard and
// mouse navigation, hit testing of the layout, the game's actions through FrontendMenu, the
// redefine screen's rows and binding texts from the executable, each page's defaults
// (SetDefaultPreferences 0x573AE0), the settings file and the graphics tab. Headless.
#include "GameMenu.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

using namespace sa::menu;
using sa::ui::kScreenMap;

const sa::ui::Screen kScreen{1920, 1080, {}};

struct Fixture {
    sa::MenuSettings settings;
    sa::ControllerConfig controls;
    sa::ui::FrontendMenu frontend{settings};
    GameMenu menu{frontend, settings, controls};
    Context context;
    bool slotValid = true;
    std::int32_t saved = -1, deleted = -1;

    Fixture() {
        controls.InitDefaultControlConfiguration(0);
        controls.InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
        context.gameRunning = true;
        context.hasStats = true;
        context.resolutions = {"1280 x 720", "1920 x 1080", "2560 x 1440"};
        context.resolution = 1;
        sa::ui::MenuFiles files;
        files.checkSlotDataValid = [this](std::int32_t) { return slotValid; };
        files.deleteSlot = [this](std::int32_t slot) { deleted = slot; return true; };
        files.saveSlot = [this](std::int32_t slot) { saved = slot; return true; };
        files.populateSlotInfo = [] {
            sa::ui::SaveSlots slots;
            slots[0].state = sa::ui::kSlotFilled;
            slots[0].name = sa::ui::AsciiToGxt("THE INTRO");
            slots[0].date = sa::ui::AsciiToGxt("02 December 2026 10:00:00");
            slots[2].state = sa::ui::kSlotCorrupted;
            return slots;
        };
        frontend.SetFiles(std::move(files));
    }

    void Frame(Input input = {}) { menu.Frame(kScreen, input, context); }
    void Key(sa::menu::Key key) {
        Input in;
        in.keys = {key};
        Frame(in);
    }
    // A click at the centre of the first box of a kind (and index).
    bool Click(HitKind kind, std::int32_t index = -1, float at = 0.5f, bool right = false) {
        const std::vector<Box> boxes = menu.LastLayout().boxes;   // Frame lays out again
        for (const Box& box : boxes) {
            if (box.hit.kind == kind && (index < 0 || box.hit.index == index)) {
                Input in;
                in.mouseMoved = true;
                in.mouseX = box.rect.x1 + (box.rect.x2 - box.rect.x1) * at;
                in.mouseY = (box.rect.y1 + box.rect.y2) * 0.5f;
                Frame(in);
                in.mouseMoved = false;
                if (right) {
                    in.rightPressed = true;
                    Frame(in);
                    return true;
                }
                in.leftPressed = in.leftHeld = true;
                Frame(in);
                in.leftPressed = false;
                in.leftHeld = false;
                in.leftReleased = true;
                Frame(in);
                return true;
            }
        }
        return false;
    }
    std::int32_t RowBox(const std::string& id) { return menu.FindRow(id); }
};

void PauseMenuTabsAndBack() {
    Fixture f;
    f.Key(Key::Back);   // Escape opens the pause menu during a game
    Check(f.menu.Active(), "Escape opens the menu during a game");
    Check(f.menu.Tabs().size() == 9, "the pause menu has nine tabs");
    Check(f.menu.CurrentTab() == Tab::Game && f.menu.Rows()[0].id == "resume", "it opens on Resume");
    const Requests opened = f.menu.TakeRequests();
    Check(opened.opened, "opening is reported");
    f.Key(Key::NextTab);
    Check(f.menu.CurrentTab() == Tab::Map && f.menu.EmbeddedScreen() == kScreenMap, "the next tab is the map, drawn by FrontendMenu");
    f.Key(Key::PrevTab);
    f.Key(Key::PrevTab);
    Check(f.menu.CurrentTab() == Tab::Language, "tabs wrap around");
    f.Key(Key::Back);
    Check(!f.menu.Active(), "Back from a tab's root resumes the game");
    Check(f.menu.TakeRequests().closed, "closing is reported");
    const std::vector<std::int32_t> sounds = f.menu.TakeAudioEvents();
    Check(std::find(sounds.begin(), sounds.end(), sa::ui::FrontendMenu::kAudioStopRadio) != sounds.end(),
          "closing stops the radio as CheckForMenuClosing does");
}

void MainMenuNewGameAndBack() {
    Fixture f;
    f.context.gameRunning = false;
    f.frontend.FrontendLoaded();
    f.menu.Open(f.context);
    Check(f.menu.MainMenu() && f.menu.Tabs().size() == 6, "the main menu has no map, stats or brief");
    Check(f.menu.Rows()[0].id == "new-game", "the main menu starts on New Game");
    f.Key(Key::Back);
    Check(f.menu.Active(), "Back does not close the main menu");
    Check(!f.frontend.LeaveFrontendWith(f.menu.Active()), "the game does not start while the main menu is open");
    f.Key(Key::Accept);
    Check(!f.menu.Active() && f.frontend.WantToRestart(), "New Game before a game starts it at once (no question)");
    Check(f.frontend.LeaveFrontendWith(f.menu.Active()), "then WinMain's state 7 leaves the front end");
}

void PauseNewGameAsks() {
    Fixture f;
    f.menu.Open(f.context);
    f.Key(Key::Down);
    f.Key(Key::Accept);
    Check(f.menu.CurrentDialog().has_value(), "New Game during a game asks first");
    Check(f.menu.CurrentDialog()->message.gxt == "FESZ_QR", "with the original's question");
    f.Key(Key::Accept);   // No is first
    Check(!f.menu.CurrentDialog() && f.menu.Active() && !f.frontend.WantToRestart(), "No keeps the game");
    f.Key(Key::Accept);
    f.Key(Key::Down);     // -SaMenuKeys=down,enter
    f.Key(Key::Accept);
    Check(f.frontend.WantToRestart() && !f.menu.Active(), "Yes restarts and closes the menu");
}

void LoadDeleteAndSave() {
    Fixture f;
    f.menu.Open(f.context);
    Check(f.menu.ClickRow("load-game") && f.menu.CurrentView() == View::LoadList, "Load Game opens the slot list");
    std::vector<Row> rows = f.menu.Rows();
    Check(rows.size() == 8 && rows[0].enabled && !rows[1].enabled && !rows[2].enabled,
          "only a slot that holds a game can be loaded");
    Check(rows[0].value.chars.size() > 1, "a slot shows its date");
    f.slotValid = false;
    f.menu.ClickRow("slot-1");
    f.Key(Key::Down);
    f.Key(Key::Accept);
    Check(f.menu.CurrentDialog() && f.menu.CurrentDialog()->message.gxt == "FES_LCE", "a slot that fails the check gives FES_LCE");
    f.Key(Key::Accept);
    f.slotValid = true;
    f.menu.ClickRow("slot-1");
    f.Key(Key::Down);
    f.Key(Key::Accept);
    Check(f.frontend.WantToLoad() && f.frontend.SelectedSaveGame() == 0 && !f.menu.Active(), "a valid slot is loaded");

    Fixture d;
    d.menu.Open(d.context);
    d.menu.ClickRow("delete-game");
    d.Key(Key::Back);
    Check(d.menu.CurrentView() == View::Game && d.menu.Selected() == 3, "Back returns to the row the list was opened from");
    d.menu.ClickRow("delete-game");
    d.menu.ClickRow("slot-3");
    d.Key(Key::Down);
    d.Key(Key::Accept);
    Check(d.deleted == 2 && d.menu.CurrentDialog() && d.menu.CurrentDialog()->message.gxt == "FES_DSC", "a corrupted slot can be deleted");

    Fixture s;
    s.frontend.SetHasPlayerCheated(true);
    s.menu.OpenSaveMenu(s.context);
    Check(s.menu.SaveMenu() && s.menu.CurrentDialog() && s.menu.CurrentDialog()->message.gxt == "FES_CHE",
          "after a cheat the save menu warns first");
    s.Key(Key::Accept);
    Check(s.menu.CurrentView() == View::SaveList && s.menu.Tabs().size() == 1, "then the save list alone");
    s.menu.ClickRow("slot-1");
    Check(s.menu.CurrentDialog()->message.gxt == "FESZ_QO", "a filled slot asks to overwrite");
    s.Key(Key::Down);
    s.Key(Key::Accept);
    Check(s.saved == 0 && s.menu.CurrentDialog()->message.gxt == "FES_SSC", "the game is saved");
    s.Key(Key::Accept);
    Check(!s.menu.Active(), "OK closes the save menu");
}

void MouseHoverClickSliderAndBack() {
    Fixture f;
    f.menu.Open(f.context, Tab::Display);
    f.Frame();
    const Layout& layout = f.menu.LastLayout();
    Check(std::count_if(layout.boxes.begin(), layout.boxes.end(), [](const Box& b) { return b.hit.kind == HitKind::Tab; }) == 9,
          "every tab has a box");
    // Hover moves the focus.
    const std::int32_t hud = f.RowBox("hud");
    Input move;
    move.mouseMoved = true;
    for (const Box& box : layout.boxes) {
        if (box.hit.kind == HitKind::Row && box.hit.index == hud) {
            move.mouseX = box.rect.x1 + 10.0f;
            move.mouseY = (box.rect.y1 + box.rect.y2) * 0.5f;
        }
    }
    f.Frame(move);
    Check(f.menu.Selected() == hud, "hovering a row selects it");
    Check(f.menu.LastLayout().HitTest(move.mouseX, move.mouseY) == Hit{HitKind::Row, hud}, "hit testing finds the row");
    const bool before = f.settings.hud;
    Check(f.Click(HitKind::Row, hud, 0.1f) && f.settings.hud != before, "a click on a toggle flips it");
    Check(f.menu.TakeRequests().saveSettings, "and asks for the settings to be saved");
    // The arrows step a choice both ways.
    const std::int32_t radar = f.RowBox("radar-mode");
    f.Click(HitKind::RowLeftArrow, radar);
    Check(f.settings.radarMode == 2, "the left arrow steps the radar mode back (wrapping)");
    f.Click(HitKind::RowRightArrow, radar);
    Check(f.settings.radarMode == 0, "the right arrow steps it forward");
    // Dragging a slider sets the value where it is let go.
    const std::int32_t brightness = f.RowBox("brightness");
    // A copy: every Frame lays the menu out again.
    const std::vector<Box> boxes = f.menu.LastLayout().boxes;
    for (const Box& box : boxes) {
        if (box.hit.kind == HitKind::RowSlider && box.hit.index == brightness) {
            Input in;
            in.mouseMoved = true;
            in.mouseX = box.rect.x1;
            in.mouseY = (box.rect.y1 + box.rect.y2) * 0.5f;
            f.Frame(in);
            in.leftPressed = in.leftHeld = true;
            f.Frame(in);
            in.leftPressed = false;
            in.mouseX = box.rect.x1 + (box.rect.x2 - box.rect.x1) * 0.75f;
            f.Frame(in);
            in.leftHeld = false;
            in.leftReleased = true;
            f.Frame(in);
        }
    }
    Check(f.settings.brightness == 288, "dragging the brightness to three quarters gives 288 of 384");
    // Keyboard steps keep the executable's slider arithmetic.
    f.menu.ClickRow("brightness");
    f.Key(Key::Right);
    Check(f.settings.brightness == 312, "a step of brightness is 363/15 truncated (+24)");
    // A tab by a click, and Back by the right button.
    Check(f.Click(HitKind::Tab, 5) && f.menu.CurrentTab() == Tab::Audio, "a click on a tab opens it");
    f.Click(HitKind::Row, 0, 0.1f, true);
    Check(!f.menu.Active(), "the right button goes back (here: resumes)");
}

// Bug 329: fast navigation reports one AE_FRONTEND_HIGHLIGHT per move, by keys (several in one
// frame or one a frame) and by the pointer across rows (CMenuManager::UserInput, 0x57FFCD).
void RapidNavigationSounds() {
    constexpr std::int32_t kHighlight = 3;
    const auto highlights = [](const std::vector<std::int32_t>& events) {
        return std::count(events.begin(), events.end(), kHighlight);
    };
    Fixture f;
    f.menu.Open(f.context, Tab::Display);
    f.Frame();
    f.menu.TakeAudioEvents();
    Input burst;
    burst.keys = {Key::Down, Key::Down, Key::Down, Key::Down, Key::Down};
    f.Frame(burst);
    Check(highlights(f.menu.TakeAudioEvents()) == 5, "five moves in one frame report five highlights");
    for (int i = 0; i < 12; ++i) {
        f.Key(i % 3 == 2 ? Key::Up : Key::Down);
    }
    Check(highlights(f.menu.TakeAudioEvents()) == 12, "a move a frame, taken late, loses none");
    // The pointer down the rows: a highlight for each row it moves the selection to, none while it
    // stays on one.
    std::vector<Box> rows;
    for (const Box& box : f.menu.LastLayout().boxes) {
        if (box.hit.kind == HitKind::Row) {
            rows.push_back(box);
        }
    }
    Check(rows.size() >= 6, "the display list shows rows");
    std::int32_t moves = 0;
    std::int32_t last = f.menu.Selected();
    for (std::size_t i = 0; i < 6; ++i) {
        for (int twice = 0; twice < 2; ++twice) {
            Input move;
            move.mouseMoved = true;
            move.mouseX = rows[i].rect.x1 + 20.0f + static_cast<float>(twice);
            move.mouseY = (rows[i].rect.y1 + rows[i].rect.y2) * 0.5f;
            f.Frame(move);
        }
        moves += f.menu.Selected() != last ? 1 : 0;
        last = f.menu.Selected();
    }
    Check(moves > 0 && highlights(f.menu.TakeAudioEvents()) == moves, "the pointer reports a highlight per row it selects");
}

void DialogIsModal() {
    Fixture f;
    f.menu.Open(f.context);
    f.menu.ClickRow("quit");
    f.Frame();
    const Layout& layout = f.menu.LastLayout();
    Check(layout.HitTest(layout.tabs.x1 + 4.0f, layout.tabs.y1 + 4.0f).kind == HitKind::None, "a dialog covers the tabs");
    Check(f.Click(HitKind::DialogButton, 1), "the dialog's Yes can be clicked");
    Check(f.frontend.QuitRequested(), "Yes on the quit question quits");
}

void EmbeddedPagesFilterInput() {
    Fixture f;
    f.menu.Open(f.context, Tab::Map);
    Input in;
    in.raw.escJustPressed = true;
    in.raw.mouseRightJustPressed = true;
    in.rightPressed = true;
    in.mouseMoved = true;
    in.mouseX = 960.0f;
    in.mouseY = 540.0f;   // over the map, not the frame
    f.Frame(in);
    Check(f.menu.Active() && f.menu.EmbeddedScreen() == kScreenMap, "a right click over the map is the map's (waypoint)");
    Check(!f.menu.EmbeddedInput().escJustPressed && f.menu.EmbeddedInput().mouseRightJustPressed,
          "the map gets the right button but not Escape");
    f.menu.SelectTab(Tab::Stats);
    f.Key(Key::Down);
    f.Key(Key::Down);
    Check(f.menu.StatsPage() == 2, "up and down choose the stats page");
    f.Key(Key::Up);
    f.Key(Key::Up);
    f.Key(Key::Up);
    Check(f.menu.StatsPage() == 7, "the stats pages wrap");
}

void Rebinding() {
    Fixture f;
    f.menu.Open(f.context, Tab::Controls);
    f.menu.ClickRow("bind-foot");
    Check(f.menu.CurrentView() == View::BindFoot && f.menu.Rows().size() == 23, "22 rows on foot with mouse + keys, then the reset");
    {
        const std::vector<Row> rows = f.menu.Rows();
        Check(std::none_of(rows.begin(), rows.end(), [](const Row& r) { return r.conflict; }),
              "the default layout's shared keys (the wheel) are not marked");
    }
    const std::int32_t jump = f.menu.FindRow("foot-FEC_JMP");
    f.menu.ClickRow("foot-FEC_JMP");
    Check(f.menu.Listening(), "Enter waits for a key");
    Input key;
    key.boundKeyCode = 'J';
    f.Frame(key);
    Check(!f.menu.Listening(), "a key ends the wait");
    const auto& bound = f.controls.actions[sa::controller_action::PedJumping];
    Check(bound[sa::controller_type::Keyboard].keyCode == 'J' || bound[sa::controller_type::OptionalExtraKey].keyCode == 'J',
          "the key is bound to Jump");
    f.menu.ClickRow("foot-FEC_JMP");
    Input escape;
    escape.keys = {Key::Back};
    f.Frame(escape);
    Check(!f.menu.Listening() && f.menu.CurrentView() == View::BindFoot, "Escape cancels the wait only");
    f.Frame();
    (void)jump;
    f.menu.ClickRow("foot-FEC_JMP");
    Input mouse;
    mouse.boundMouseButton = sa::mouse_button::Middle;
    f.Frame(mouse);
    Check(f.controls.actions[sa::controller_action::PedJumping][sa::controller_type::Mouse].keyCode == sa::mouse_button::Middle,
          "a mouse button binds to the mouse slot");
    f.menu.ClickRow("foot-FEC_JMP");
    Input taken;
    taken.boundKeyCode = 'W';   // Forward's key
    f.Frame(taken);
    Check(f.menu.Rows()[static_cast<std::size_t>(f.menu.FindRow("foot-FEC_JMP"))].conflict, "a key another action has is marked");
    // Delete clears the action.
    f.Key(Key::Clear);
    const auto& cleared = f.controls.actions[sa::controller_action::PedJumping];
    Check(cleared[sa::controller_type::Mouse].keyCode == 0 &&
              (cleared[sa::controller_type::Keyboard].keyCode == sa::rs_key::Null || cleared[sa::controller_type::Keyboard].keyCode == 0),
          "Delete clears the action's bindings");
}

void ExecutableTables() {
    const std::vector<BindingRow> foot = BindingRows(false, false);
    const std::vector<BindingRow> pad = BindingRows(false, true);
    const std::vector<BindingRow> car = BindingRows(true, false);
    Check(foot.size() == 22 && pad.size() == 28 && car.size() == 25, "22 / 28 / 25 rows as DrawControllerBound counts them");
    Check(std::string(foot[0].gxt) == "FEC_FIR" && foot[0].action == 0, "on foot the first row is Fire");
    Check(std::string(foot[3].gxt) == "FEC_GPF" && foot[3].action == 49, "group forward is action 49");
    Check(std::string(pad[22].gxt) == "FEC_LOL" && pad[22].action == 32, "first-person look left only with a pad");
    Check(std::string(car[2].gxt) == "FEC_ACC" && car[2].action == 24, "in a vehicle the third row is Accelerate");
    Check(std::string(car[9].gxt) == "FEC_TSK" && car[9].action == 47, "Trip Skip is Conversation Yes");
    Check(std::string(car[23].gxt) == "FEC_TFU" && car[23].action == 41, "the turret's up row edits action 41 as the executable does");
    const Text f5 = KeyboardBindingText(sa::rs_key::F1 + 4);
    Check(f5.gxt == "FEC_FNC" && f5.number == 5, "F5 is FEC_FNC with 5");
    Check(KeyboardBindingText(sa::rs_key::PadIns).number == 0, "numpad 0 is FEC_NMN with 0");
    Check(KeyboardBindingText('W').english == "W", "a letter is itself");
    Check(KeyboardBindingText(' ').gxt == "FEC_SPC", "space is FEC_SPC");
    Check(KeyboardBindingText(sa::rs_key::Null).gxt.empty() && KeyboardBindingText(sa::rs_key::Null).english.empty(), "a blank binding has no text");
    Check(MouseBindingText(sa::mouse_button::Right).gxt == "FEC_MSR", "the right button is FEC_MSR");
}

void DefaultsAndSettingsFile() {
    sa::MenuSettings s;
    s.sfxVolume = 3;
    s.radioEq = false;
    SetDefaultPreferences(s, 3);
    Check(s.sfxVolume == 64 && s.radioVolume == 64 && s.radioEq && s.radioAutoSelect && s.radioStation == 1, "audio defaults");
    s.brightness = 10;
    s.hud = false;
    s.widescreen = true;
    SetDefaultPreferences(s, 27);
    Check(s.brightness == 256 && s.hud && !s.widescreen && s.fxQuality == 2 && s.drawDistance == 1.2f && s.antialiasing == 1,
          "display defaults (advanced page too)");
    s.invertMouseY = true;
    s.mouseAccelHorizontal = 0.004f;
    SetDefaultPreferences(s, 36);
    Check(!s.invertMouseY && s.mouseAccelHorizontal == 0.0025f && s.mouseFlying && !s.mouseSteering,
          "controller defaults: 0xBA6745 is cleared (the menu then shows inversion ON, as the executable)");

    sa::ControllerConfig controls;
    controls.InitDefaultControlConfiguration(0);
    controls.SetControllerKeyAssociatedWithAction(12, 'K', sa::controller_type::OptionalExtraKey);
    s.drawDistance = 1.4734375f;
    s.padFlags[3] = true;
    s.language = 4;
    const std::string ini = WriteSettingsIni(s, controls);
    sa::MenuSettings read;
    sa::ControllerConfig readControls;
    const std::vector<std::string> warnings = ReadSettingsIni(ini, read, readControls);
    Check(warnings.empty(), "the file reads back without warnings");
    Check(read.drawDistance == s.drawDistance && read.mouseAccelHorizontal == s.mouseAccelHorizontal, "floats survive exactly");
    Check(read.padFlags[3] && read.language == 4 && read.brightness == s.brightness, "the other fields survive");
    bool same = true;
    for (std::size_t a = 0; a < controls.actions.size(); ++a) {
        for (std::size_t t = 0; t < controls.actions[a].size(); ++t) {
            same &= controls.actions[a][t].keyCode == readControls.actions[a][t].keyCode &&
                    controls.actions[a][t].order == readControls.actions[a][t].order;
        }
    }
    Check(same, "the key table survives");
    sa::MenuSettings odd;
    const std::vector<std::string> bad = ReadSettingsIni("brightness=999\nunknown=1\nhud=1\n", odd, readControls);
    Check(bad.size() == 2 && odd.brightness == 0 && odd.hud, "bad and unknown lines are reported, the rest is used");
}

void GraphicsTab() {
    Fixture f;
    sa::gfx::Registry registry;
    sa::gfx::AddBuiltinSettings(registry);
    sa::gfx::Profile profile(registry);
    const sa::gfx::Profile running = profile;
    f.context.graphics = &profile;
    f.context.graphicsRunning = &running;
    f.menu.Open(f.context, Tab::Graphics);
    f.Frame();
    std::vector<Row> rows = f.menu.Rows();
    Check(!rows.empty() && rows[0].id == "gfx-mode", "the graphics tab starts with Original / Modern");
    const std::int32_t vsync = f.menu.FindRow("gfx-vsync");
    Check(vsync >= 0, "the Display category lists vsync");
    f.menu.ClickRow("gfx-vsync");
    Check(f.menu.Rows()[static_cast<std::size_t>(vsync)].pending, "a change waits for Apply");
    f.Key(Key::NextTab);
    Check(f.menu.CurrentDialog().has_value() && f.menu.CurrentTab() == Tab::Graphics, "leaving with changes asks first");
    f.Key(Key::Accept);   // Apply
    Check(f.menu.CurrentTab() == Tab::Language && profile.Value("vsync") == 1, "Apply keeps the change and leaves");
    Check(f.menu.TakeRequests().graphicsApplied, "and asks the host to apply it");
    // The Display tab's frame limiter is the shared frame limit.
    f.menu.SelectTab(Tab::Display);
    f.menu.ClickRow("frame-limiter");
    Check(profile.Value("framelimit") == 1 && f.settings.frameLimiter, "the original's frame limiter sets the port's frame limit");
    // The footer buttons by mouse.
    f.menu.SelectTab(Tab::Graphics);
    f.Frame();
    f.menu.ClickRow("gfx-vsync");
    Check(f.Click(HitKind::Footer, 1), "Revert has a button");
    Check(!f.menu.Rows()[static_cast<std::size_t>(vsync)].pending, "Revert drops the change");
    Check(f.Click(HitKind::SubTab, 1) && f.menu.FindRow("gfx-aa") >= 0, "a category by a click");
}

void DrawsSomething() {
    Fixture f;
    f.menu.Open(f.context, Tab::Display);
    f.Frame();
    sa::ui::DrawList list;
    sa::ui::Font font;
    sa::ui::GxtText text;
    font.Initialise(kScreen);
    font.InitPerFrame();
    f.menu.DrawBackground(list, kScreen);
    f.menu.Draw(list, font, text, kScreen);
    Check(list.Primitives().size() > 20, "the menu draws its frame and rows");
    f.menu.ClickRow("defaults");
    f.Frame();
    sa::ui::DrawList withDialog;
    f.menu.Draw(withDialog, font, text, kScreen);
    Check(withDialog.Primitives().size() > list.Primitives().size() / 2, "a dialog draws over the page");
    const std::vector<std::string> notes = f.menu.TakeUnportedNotes();
    Check(std::find(notes.begin(), notes.end(), "mip-mapping") != notes.end(), "an unported option is reported once");
    Check(f.menu.TakeUnportedNotes().empty(), "and only once");
}

}

int main() {
    PauseMenuTabsAndBack();
    MainMenuNewGameAndBack();
    PauseNewGameAsks();
    LoadDeleteAndSave();
    MouseHoverClickSliderAndBack();
    RapidNavigationSounds();
    DialogIsModal();
    EmbeddedPagesFilterInput();
    Rebinding();
    ExecutableTables();
    DefaultsAndSettingsFile();
    GraphicsTab();
    DrawsSomething();
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "game_menu_behavior: all checks passed\n";
    return 0;
}
