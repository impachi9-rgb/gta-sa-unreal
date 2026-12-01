#include "FrontendMenu.h"
#include "AnimBlendHierarchy.h"
#include "ExeTablesForTests.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// The front end before a game exists and its save screens (docs/notes/frontend-menu.ru.md):
// the start-up flow as behaviour checks and, with a fixture of
// tools/prepare_frontend_menu_oracle.py as the argument, the screen table, the transitions and
// the slot listing against gta_sa.exe 1.0 US itself.
namespace sa::ui {

// The private state and functions the executable's fixture addresses directly.
struct FrontendMenuTestAccess {
    FrontendMenu& menu;

    void Start(bool notLoaded, std::int8_t page, std::int32_t entry, bool onlySave, bool active, std::int32_t blip,
               bool cheated, Radar& radar) {
        menu.gameNotLoaded_ = notLoaded;
        menu.currentScreen_ = page;
        menu.currentItem_ = entry;
        menu.onlySaveMenu_ = onlySave;
        menu.menuActive_ = active;
        menu.targetBlip_ = blip;
        menu.hasPlayerCheated_ = cheated;
        menu.radar_ = &radar;
    }
    void Input(bool down, bool up, bool enter, bool back, std::int8_t leftRight) {
        menu.ProcessUserInput(down, up, enter, back, leftRight);
    }
    void Switch(std::int8_t screen) { menu.SwitchToNewScreen(screen); }
    void FileActions() { menu.ProcessFileActions(); }
    void Closing(const MenuInputs& in, const MenuWorld& world, Radar& radar) { menu.CheckForMenuClosing(in, world, radar); }
    void BeginFrontEnd() { menu.BeginFrontEnd(); }
    void SetGameLoaded() { menu.gameNotLoaded_ = false; }
    MenuScreenItem Item(std::int8_t page, int index) const { return menu.screens_[page].items[index]; }
    void SetScroll(std::int8_t direction, float speed, std::uint8_t row) {
        menu.statsScrollDirection_ = direction;
        menu.statsScrollSpeed_ = speed;
        menu.selectedRow_ = row;
    }

    std::string State() const {
        std::ostringstream out;
        const std::int8_t page = menu.currentScreen_;
        out << int(page) << ' ' << menu.currentItem_ << ' ' << int(menu.prevScreen_) << ' ' << menu.menuActive_ << ' '
            << menu.dontDrawFrontEnd_ << ' ' << menu.startUpRequested_ << ' ' << menu.wantToRestart_ << ' '
            << menu.wantToLoad_ << ' ' << int(menu.selectedSaveGame_) << ' ' << menu.onlySaveMenu_ << ' '
            << menu.saveMenuActive_ << ' ' << menu.gameNotLoaded_ << ' ' << menu.targetBlip_ << ' '
            << int(menu.missionPackGame_) << ' ' << menu.hasPlayerCheated_ << ' ';
        if (page >= 0 && page < 44) {
            const MenuScreen& screen = menu.screens_[page];
            const auto name = [](const char* text) {
                const std::string value(text, strnlen(text, 8));
                return value.empty() ? std::string("-") : value;
            };
            out << name(screen.title) << ' ' << name(screen.items[0].name) << ' ' << int(screen.items[1].target);
        } else {
            out << "? ? 0";
        }
        out << ' ';
        for (int slot = 0; slot < kSaveSlotCount; ++slot) {
            out << (slot ? "," : "") << menu.slots_[slot].state;
        }
        std::uint32_t speed;
        std::memcpy(&speed, &menu.statsScrollSpeed_, 4);
        out << ' ' << int(menu.statsScrollDirection_) << ' ' << std::hex << speed << std::dec << ' '
            << int(menu.selectedRow_);
        return out.str();
    }
};

}

namespace {

using namespace sa::ui;

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

void Put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

// A version 4, 8-bit GXT file with one main table.
std::vector<std::uint8_t> Gxt(const std::vector<std::pair<std::string, std::string>>& entries) {
    std::vector<std::pair<std::uint32_t, std::string>> keyed;
    for (const auto& [key, text] : entries) {
        keyed.emplace_back(sa::UppercaseKey(key), text);
    }
    std::sort(keyed.begin(), keyed.end());
    std::vector<std::uint8_t> data;
    std::vector<std::uint32_t> offsets;
    for (const auto& [hash, text] : keyed) {
        offsets.push_back(static_cast<std::uint32_t>(data.size()));
        data.insert(data.end(), text.begin(), text.end());
        data.push_back(0);
    }
    std::vector<std::uint8_t> out = {4, 0, 8, 0, 'T', 'A', 'B', 'L'};
    Put32(out, 12);
    out.insert(out.end(), {'M', 'A', 'I', 'N', 0, 0, 0, 0});
    Put32(out, 0);
    out.insert(out.end(), {'T', 'K', 'E', 'Y'});
    Put32(out, static_cast<std::uint32_t>(8 * keyed.size()));
    for (std::size_t i = 0; i < keyed.size(); ++i) {
        Put32(out, offsets[i]);
        Put32(out, keyed[i].first);
    }
    out.insert(out.end(), {'T', 'D', 'A', 'T'});
    Put32(out, static_cast<std::uint32_t>(data.size()));
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

std::vector<std::uint8_t> Bytes(const std::string& hex) {
    std::vector<std::uint8_t> out;
    if (hex == "-") {
        return out;
    }
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
}

std::string Text(const std::vector<GxtChar>& text) {
    return std::string(text.begin(), std::find(text.begin(), text.end(), GxtChar{0}));
}

std::vector<int> Numbers(const std::string& list) {
    std::vector<int> out;
    if (list == "-") {
        return out;
    }
    std::istringstream in(list);
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    return out;
}

// A saved game's first bytes: the block tag and simple variables with a name and a time.
std::vector<std::uint8_t> SaveHead(const std::string& name, std::uint16_t year, std::uint16_t month, std::uint16_t day,
                                   std::uint16_t hour, std::uint16_t minute, std::uint16_t second) {
    std::vector<std::uint8_t> out(5 + 0x138);
    std::memcpy(out.data(), "BLOCK", 5);
    std::memcpy(out.data() + 5 + 4, name.data(), std::min<std::size_t>(name.size(), 99));
    const std::uint16_t time[8] = {year, month, 0, day, hour, minute, second, 0};
    std::memcpy(out.data() + 5 + 0x11E, time, sizeof(time));
    return out;
}

MenuInputs Frame(std::uint32_t& time) {
    MenuInputs in;
    time += 50;
    in.timeInMsPauseMode = time;
    return in;
}

// The game as it starts: WinMain's states 6 and 7 with the main menu, then a new game, a load
// and quitting.
struct Frontend {
    sa::MenuSettings settings;
    FrontendMenu menu{settings};
    Radar radar;
    MenuWorld world;
    std::uint32_t time{1000};
    SaveSlots slots;
    std::vector<int> valid = std::vector<int>(8, 1);
    int populated{}, deleted{-1}, saved{-1};

    Frontend() {
        radar.Initialise();
        MenuFiles files;
        files.checkSlotDataValid = [this](std::int32_t slot) { return valid[slot] != 0; };
        files.deleteSlot = [this](std::int32_t slot) {
            deleted = slot;
            slots[slot] = SaveSlot{};
            return true;
        };
        files.saveSlot = [this](std::int32_t slot) {
            saved = slot;
            slots[slot].state = kSlotFilled;
            return true;
        };
        files.populateSlotInfo = [this] {
            ++populated;
            return slots;
        };
        menu.SetFiles(files);
    }
    // One frame of Game::FrontendIdle: Process, then DrawFrontEnd's choice of screen.
    void Step(MenuInputs in) {
        menu.Process({640, 448}, in, world, radar);
        if (menu.Active()) {
            FrontendMenuTestAccess{menu}.BeginFrontEnd();
        }
    }
    void Key(bool MenuInputs::* key) {
        MenuInputs in = Frame(time);
        in.*key = true;
        Step(in);
    }
    void Idle() { Step(Frame(time)); }
};

void Behaviour() {
    {
        // Not in the executable: the port's "Graphics: Original / Modern" entry on the Options page
        // (docs/notes/graphics-settings.ru.md), only when the host enables it.
        Frontend plain;
        Check(FrontendMenuTestAccess{plain.menu}.Item(kScreenOptions, 4).action == 2, "without the entry, Back is the fifth row");
        Frontend game;
        game.menu.EnableGraphicsEntry();
        const MenuScreenItem entry = FrontendMenuTestAccess{game.menu}.Item(kScreenOptions, 4);
        const MenuScreenItem back = FrontendMenuTestAccess{game.menu}.Item(kScreenOptions, 5);
        Check(entry.action == 100 && entry.type == 12 && back.action == 2 && back.x == 490 && back.y == 380,
              "the entry goes under Language, Back keeps its place");
        game.menu.FrontendLoaded();
        game.Idle();
        FrontendMenuTestAccess{game.menu}.Start(true, kScreenOptions, 4, false, true, 0, false, game.radar);
        Check(game.menu.GraphicsModern(), "Modern by default");
        game.Key(&MenuInputs::rightJustPressed);
        Check(!game.menu.GraphicsModern() && game.menu.TakeGraphicsModeChanged() && !game.menu.TakeGraphicsModeChanged(),
              "right switches to Original, reported once");
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.GraphicsModern() && game.menu.TakeGraphicsModeChanged() && !game.menu.TakeGraphicsScreenRequest(),
              "Enter on Original switches to Modern");
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.TakeGraphicsScreenRequest() && !game.menu.TakeGraphicsModeChanged() && game.menu.CurrentScreen() == kScreenOptions,
              "Enter on Modern asks for the graphics screen and stays on the page");
        game.Key(&MenuInputs::downJustPressed);
        Check(game.menu.CurrentItem() == 5, "down from the entry is Back");
    }
    {
        Frontend game;
        game.menu.FrontendLoaded();
        Check(!game.menu.Active() && game.menu.GameNotLoaded(), "state 6 asks for the menu and marks no game");
        game.Idle();
        Check(game.menu.Active() && game.menu.CurrentScreen() == kScreenMainMenu && game.menu.CurrentItem() == 0,
              "the first frame opens the main menu on Start Game");
        Check(game.populated == 1, "opening the menu lists the save slots");
        Check(!game.menu.LeaveFrontend(), "the front end stays while the menu is open");
        game.Key(&MenuInputs::escJustPressed);
        Check(game.menu.Active() && game.menu.CurrentScreen() == kScreenMainMenu, "Escape does not close the main menu");
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenStartGame && game.menu.CurrentItem() == 0, "Start Game opens its screen");
        game.Key(&MenuInputs::escJustPressed);
        Check(game.menu.CurrentScreen() == kScreenMainMenu && game.menu.CurrentItem() == 0,
              "Escape returns to the main menu's first row");
        game.Key(&MenuInputs::enterJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        // New Game: no question before a game exists.
        Check(game.menu.WantToRestart() && !game.menu.WantToLoad(), "New Game asks for a new game at once");
        Check(!game.menu.Active(), "and the menu closes in the same frame");
        Check(game.menu.LeaveFrontend() && !game.menu.GameNotLoaded(), "the front end is left for the game");
        Check(!game.menu.LeaveFrontend(), "once");
        game.menu.ClearStartRequests();
        game.Key(&MenuInputs::escJustPressed);
        Check(game.menu.Active() && game.menu.CurrentScreen() == kScreenPause, "during the game Escape opens the pause menu");
    }
    {
        // Load Game: the slot list, a refused empty slot, then a filled one.
        Frontend game;
        game.slots[2].state = kSlotFilled;
        game.slots[2].name = AsciiToGxt("Ryder");
        game.menu.FrontendLoaded();
        game.Idle();
        game.Key(&MenuInputs::enterJustPressed);
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenLoadGame && game.menu.CurrentItem() == 1, "Load Game lists the slots");
        game.menu.TakeAudioEvents();
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenLoadGame && game.menu.TakeAudioEvents() == std::vector<std::int32_t>{4},
              "an empty slot answers with the error sound");
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenLoadFirstSave && game.menu.SelectedSaveGame() == 2 && game.menu.Active(),
              "a filled slot goes to the loading screen without a question");
        Check(!game.menu.WantToLoad(), "which is shown for one frame first");
        game.Idle();
        Check(game.menu.WantToLoad() && !game.menu.WantToRestart() && !game.menu.Active(), "then the load is wanted");
        Check(game.menu.LeaveFrontend(), "and the front end is left");
    }
    {
        // A slot whose file fails the check: the message screen, back to Start Game.
        Frontend game;
        game.slots[0].state = kSlotFilled;
        game.valid[0] = 0;
        game.menu.FrontendLoaded();
        game.Idle();
        game.Key(&MenuInputs::enterJustPressed);
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        game.Idle();
        Check(game.menu.CurrentScreen() == kScreenGameSaved && !game.menu.WantToLoad() && game.menu.Active(),
              "a slot that fails the check gives the message screen");
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenStartGame, "whose OK returns to Start Game");
        // Delete Game: question, the file work, the confirmation.
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenDeleteGame, "Delete Game lists the slots");
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenDeleteGameAsk, "a filled slot is asked about");
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenDeleteFinished && game.deleted == -1, "Yes shows the deleting screen");
        game.Idle();
        Check(game.deleted == 0 && game.menu.CurrentScreen() == kScreenDeleteSuccess &&
                  game.menu.Slots()[0].state == kSlotFree,
              "the slot is deleted and the list read again");
    }
    {
        // Quit from the main menu.
        Frontend game;
        game.menu.FrontendLoaded();
        game.Idle();
        game.Key(&MenuInputs::upJustPressed);
        Check(game.menu.CurrentItem() == 2, "Up wraps to Quit");
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenQuitAsk, "Quit asks");
        game.Key(&MenuInputs::escJustPressed);
        Check(game.menu.CurrentScreen() == kScreenMainMenu && game.menu.CurrentItem() == 2, "Escape returns to the Quit row");
        game.Key(&MenuInputs::enterJustPressed);
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenEmpty && !game.menu.LeaveFrontend(), "Yes goes to the quit screen");
    }
    {
        // During a game the questions are asked, and a new game restarts.
        Frontend game;
        game.Key(&MenuInputs::escJustPressed);
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenNewGameAsk && !game.menu.WantToRestart() && game.menu.CurrentItem() == 1,
              "during a game New Game asks first");
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.WantToRestart() && !game.menu.Active(), "Yes restarts the game");
        // The save menu of a save point.
        game.menu.ClearStartRequests();
        game.menu.RequestSaveMenu();
        game.Idle();
        Check(game.menu.Active() && game.menu.CurrentScreen() == kScreenGameSave, "a save point opens the save screen");
        game.Key(&MenuInputs::enterJustPressed);
        Check(game.menu.CurrentScreen() == kScreenSaveWriteAsk && game.menu.SelectedSaveGame() == 0, "a slot is asked about");
        game.Key(&MenuInputs::downJustPressed);
        game.Key(&MenuInputs::enterJustPressed);
        game.Idle();
        Check(game.saved == 0 && game.menu.CurrentScreen() == kScreenSaveDone2, "Yes writes the slot");
        game.menu.SetHasPlayerCheated(true);
        game.Key(&MenuInputs::enterJustPressed);
        Check(!game.menu.Active(), "OK closes the save menu");
        game.menu.RequestSaveMenu();
        game.Idle();
        Check(game.menu.CurrentScreen() == kScreenWarningDontSave, "after a cheat the warning comes first");
    }
    {
        // The slot listing.
        GxtText text;
        text.Load(Gxt({{"MONTH3", "March"}, {"MONTH12", "Dec/?*\x80"}, {"FEC_SLC", "Slot ~1~ is corrupted"}}));
        const auto ryder = SaveHead("Ryder", 2005, 3, 9, 7, 5, 59);
        const auto longName = SaveHead("A very long name of a saved game here", 2004, 12, 31, 23, 0, 1);
        const auto notValid = SaveHead("THIS FILE IS NOT VALID YET", 2005, 3, 9, 7, 5, 59);
        const auto badMonth = SaveHead("Sweet", 2006, 13, 1, 2, 3, 4);
        std::array<SaveSlotFile, kSaveSlotCount> files{};
        files[0] = {true, badMonth, true};
        files[1] = {true, ryder, true};
        files[3] = {true, longName, true};
        files[4] = {true, notValid, true};
        files[5] = {true, ryder, false};
        files[6] = {true, badMonth, true};
        const SaveSlots slots = PopulateSlotInfo(files, text);
        Check(slots[1].state == kSlotFilled && Text(slots[1].name) == "Ryder" && Text(slots[1].date) == "09 March 2005 07:05:59",
              "a slot shows its name and date");
        Check(slots[2].state == kSlotFree && Text(slots[2].name).empty(), "a missing file is a free slot");
        Check(Text(slots[3].name) == "A very long name of a sa" && Text(slots[3].date) == "31 Dec     2004 23:00:01",
              "the name ends at 24 characters; the month text loses what a file name cannot hold");
        Check(slots[4].state == kSlotFree, "a file that was never written is a free slot");
        Check(slots[5].state == kSlotFilled && Text(slots[5].name) == "Slot 6 is corrupted" && Text(slots[5].date).empty(),
              "a file that fails its checksum is named so and stays listed");
        Check(Text(slots[0].date) == "01 (null) 2006 02:03:04" && Text(slots[6].date) == "01 Dec     2006 02:03:04",
              "a month out of range repeats the last month text");
    }
}

void Compare(const std::string& path) {
    std::ifstream file(path);
    Check(static_cast<bool>(file), "the fixture opens");
    std::string line;
    int operations = 0, cases = 0, listings = 0;
    GxtText text;
    // One case's state.
    sa::MenuSettings settings;
    std::unique_ptr<FrontendMenu> menu;
    Radar radar;
    radar.Initialise();
    SaveSlots model;
    int populated = 0;
    std::array<int, 3> answers{1, 1, 1};
    std::string operation;
    std::vector<std::pair<bool, std::vector<std::uint8_t>>> slotFiles;
    std::vector<std::array<std::string, 3>> slotRows;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "screens") {
            std::string hex;
            in >> hex;
            const auto bytes = Bytes(hex);
            Check(bytes.size() == 44 * 0xE2, "the table is 44 screens of 0xE2 bytes");
            const auto& screens = DefaultMenuScreens();
            const auto name = [](const void* text) {
                const char* chars = static_cast<const char*>(text);
                return std::string(chars, strnlen(chars, 8));
            };
            for (std::size_t s = 0; s < 44 && bytes.size() == 44 * 0xE2; ++s) {
                const std::uint8_t* row = bytes.data() + 0xE2 * s;
                bool same = name(row) == name(screens[s].title) && static_cast<std::int8_t>(row[8]) == screens[s].parent &&
                            static_cast<std::int8_t>(row[9]) == screens[s].startEntry;
                for (int i = 0; i < 12; ++i) {
                    const std::uint8_t* item = row + 10 + 18 * i;
                    const MenuScreenItem& ported = screens[s].items[i];
                    std::uint16_t x, y;
                    std::memcpy(&x, item + 12, 2);
                    std::memcpy(&y, item + 14, 2);
                    same = same && static_cast<std::int8_t>(item[0]) == ported.action && name(item + 1) == name(ported.name) &&
                           static_cast<std::int8_t>(item[9]) == ported.type &&
                           static_cast<std::int8_t>(item[10]) == ported.target && x == ported.x && y == ported.y &&
                           static_cast<std::int8_t>(item[16]) == ported.align;
                }
                Check(same, "screen " + std::to_string(s) + " of the table");
            }
        } else if (kind == "case") {
            int notLoaded, page, entry, onlySave, active, blip, cheated;
            std::string states;
            in >> notLoaded >> page >> entry >> onlySave >> active >> blip >> cheated >> states;
            int scrollDirection = 1, briefRow = 3;
            std::string scrollSpeed = "43160000";
            in >> scrollDirection >> scrollSpeed >> briefRow;
            settings = sa::MenuSettings{};
            menu = std::make_unique<FrontendMenu>(settings);
            const auto values = Numbers(states);
            for (int slot = 0; slot < kSaveSlotCount; ++slot) {
                model[slot] = SaveSlot{};
                model[slot].state = values[slot];
            }
            menu->SetSaveSlots(model);
            MenuFiles files;
            files.checkSlotDataValid = [&](std::int32_t) { return answers[0] != 0; };
            files.deleteSlot = [&](std::int32_t slot) {
                if (answers[1]) {
                    model[slot & 7].state = kSlotFree;
                }
                return answers[1] != 0;
            };
            files.saveSlot = [&](std::int32_t slot) {
                if (answers[2]) {
                    model[slot & 7].state = kSlotFilled;
                }
                return answers[2] != 0;
            };
            files.populateSlotInfo = [&] {
                ++populated;
                return model;
            };
            menu->SetFiles(files);
            FrontendMenuTestAccess{*menu}.Start(notLoaded != 0, static_cast<std::int8_t>(page), entry, onlySave != 0,
                                                active != 0, blip, cheated != 0, radar);
            {
                const std::uint32_t bits = static_cast<std::uint32_t>(std::stoul(scrollSpeed, nullptr, 16));
                float speed;
                std::memcpy(&speed, &bits, 4);
                FrontendMenuTestAccess{*menu}.SetScroll(static_cast<std::int8_t>(scrollDirection), speed,
                                                        static_cast<std::uint8_t>(briefRow));
            }
            ++cases;
        } else if (kind == "op") {
            operation = line;
            std::string name;
            in >> name;
            FrontendMenuTestAccess access{*menu};
            menu->TakeAudioEvents();
            menu->TakeSaveRequest();
            populated = 0;
            if (name == "input") {
                int down, up, enter, back, leftRight;
                in >> down >> up >> enter >> back >> leftRight;
                access.Input(down != 0, up != 0, enter != 0, back != 0, static_cast<std::int8_t>(leftRight));
            } else if (name == "switch") {
                int screen;
                in >> screen;
                access.Switch(static_cast<std::int8_t>(screen));
            } else if (name == "files") {
                in >> answers[0] >> answers[1] >> answers[2];
                access.FileActions();
            } else if (name == "closing") {
                int escape, retune;
                in >> escape >> retune;
                MenuInputs inputs;
                inputs.escJustPressed = escape != 0;
                MenuWorld world;
                world.radioRetuneInProgress = retune != 0;
                access.Closing(inputs, world, radar);
            } else if (name == "draw") {
                access.BeginFrontEnd();
            } else if (name == "startup") {
                menu->FrontendLoaded();
            } else if (name == "loaded") {
                access.SetGameLoaded();
            } else if (name == "savemenu") {
                menu->RequestSaveMenu();
            } else {
                Check(false, "unknown operation " + name);
            }
            ++operations;
        } else if (kind == "state") {
            // The executable's line: the state, then its audio calls, SaveSettings calls and
            // the other calls it made.
            std::vector<std::string> fields;
            for (std::string field; in >> field;) {
                fields.push_back(field);
            }
            Check(fields.size() == 25, "a state line has 25 fields");
            if (fields.size() != 25) {
                continue;
            }
            // Fields 22..24: the stats scroll direction and speed and the Brief page's row.
            std::string expected;
            for (int i = 0; i < 19; ++i) {
                expected += (i ? " " : "") + fields[i];
            }
            expected += " " + fields[22] + " " + fields[23] + " " + fields[24];
            const std::string actual = FrontendMenuTestAccess{*menu}.State();
            Check(actual == expected, operation + ": state " + actual + ", the executable " + expected);
            std::vector<int> audio;
            for (const std::int32_t event : menu->TakeAudioEvents()) {
                audio.push_back(event);
            }
            Check(audio == Numbers(fields[19]), operation + ": audio calls, the executable " + fields[19]);
            Check(menu->TakeSaveRequest() == (std::stoi(fields[20]) != 0), operation + ": SaveSettings, the executable " + fields[20]);
            int lists = 0;
            std::istringstream calls(fields[21]);
            for (std::string call; std::getline(calls, call, ',');) {
                lists += call == "populate";
            }
            Check(populated == lists, operation + ": PopulateSlotInfo calls, the executable " + fields[21]);
        } else if (kind == "text") {
            std::vector<std::pair<std::string, std::string>> entries;
            for (std::string entry; in >> entry;) {
                const auto at = entry.find('=');
                const auto value = Bytes(entry.substr(at + 1));
                entries.emplace_back(entry.substr(0, at), std::string(value.begin(), value.end()));
            }
            Check(text.Load(Gxt(entries)), "the fixture's text loads");
        } else if (kind == "slots") {
            slotFiles.clear();
            slotRows.clear();
        } else if (kind == "file") {
            int corrupt;
            std::string hex;
            in >> corrupt >> hex;
            slotFiles.emplace_back(corrupt != 0, Bytes(hex));
            slotRows.push_back({hex, "", ""});
        } else if (kind == "slot") {
            std::string state, name, date;
            in >> state >> name >> date;
            slotRows.back() = {state, name, date};
            if (slotRows.size() == kSaveSlotCount) {
                std::array<SaveSlotFile, kSaveSlotCount> files{};
                for (int slot = 0; slot < kSaveSlotCount; ++slot) {
                    const bool exists = !slotFiles[slot].second.empty();
                    files[slot] = {exists, slotFiles[slot].second, !slotFiles[slot].first};
                }
                const SaveSlots slots = PopulateSlotInfo(files, text);
                for (int slot = 0; slot < kSaveSlotCount; ++slot) {
                    const auto expectedName = Bytes(slotRows[slot][1]);
                    const auto expectedDate = Bytes(slotRows[slot][2]);
                    Check(slots[slot].state == std::stoi(slotRows[slot][0]) &&
                              Text(slots[slot].name) == std::string(expectedName.begin(), expectedName.end()) &&
                              Text(slots[slot].date) == std::string(expectedDate.begin(), expectedDate.end()),
                          "listing " + std::to_string(listings) + " slot " + std::to_string(slot) + ": " +
                              std::to_string(slots[slot].state) + " \"" + Text(slots[slot].name) + "\" \"" +
                              Text(slots[slot].date) + "\"");
                }
                ++listings;
            }
        }
    }
    Check(cases > 0 && operations > 0 && listings > 0, "the fixture has cases");
    std::cout << "frontend menu: 44 screens, " << cases << " cases with " << operations << " operations and " << listings
              << " slot listings against the executable\n";
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behaviour();
    if (argc > 1) {
        Compare(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "frontend menu: ok\n";
    return 0;
}
