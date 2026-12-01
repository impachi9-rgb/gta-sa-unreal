// The pause menu's input against gta_sa.exe 1.0 US (tools/prepare_frontend_input_oracle.py): the
// map page's waypoint, zoom and panning (AdditionalOptionInput 0x5773D0) and what UserInput
// (0x57FD70) hands to ProcessUserInput, from the same keyboard and mouse states, bit for bit.
#include "FrontendMenu.h"
#include "ExeTablesForTests.h"
#include "Radar.h"

#include <bit>
#include <cstdlib>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace sa::ui {

// The private state the fixture addresses directly.
struct FrontendMenuTestAccess {
    FrontendMenu& menu;

    FrontendMenu& operator*() const { return menu; }
    void Map(Radar& radar, const Screen& screen, const MenuInputs& in, bool& up, bool& down) {
        menu.AdditionalOptionInput(screen, in, radar, up, down);
    }
    FrontendMenu::MenuKeys User(Radar& radar, const Screen& screen, const MenuInputs& in) {
        return menu.ReadUserInput(screen, in, radar);
    }
    std::int8_t& Page() { return menu.currentScreen_; }
    std::int32_t& Item() { return menu.currentItem_; }
    bool& NotLoaded() { return menu.gameNotLoaded_; }
    bool& ShowMouse() { return menu.displayMouse_; }
    std::int32_t& MouseX() { return menu.mouseX_; }
    std::int32_t& MouseY() { return menu.mouseY_; }
    std::int32_t& OldX() { return menu.oldMouseX_; }
    std::int32_t& OldY() { return menu.oldMouseY_; }
    std::int32_t& Hover() { return menu.hoverOption_; }
    MapView& View() { return menu.map_; }
    bool& Legend() { return menu.mapLegend_; }
    std::int32_t& Blip() { return menu.targetBlip_; }
    double& MapClock() { return menu.mapActionClock_; }
    std::uint32_t& SlideLeft() { return menu.slideLeftTime_; }
    std::uint32_t& SlideRight() { return menu.slideRightTime_; }
    std::array<MenuScreen, 44>& Screens() { return menu.screens_; }
    SaveSlots& Slots() { return menu.slots_; }
    void Place(const Screen& screen) {
        DrawList list;
        Font font;
        font.Initialise(screen);
        GxtText text;
        menu.DrawStandardMenus(list, font, text, screen, true);
    }
};

}

namespace {

using namespace sa::ui;

int failures{};
unsigned line{}, mapCases{}, userCases{};

void Fail(const std::string& what) {
    if (failures++ < 40 || std::getenv("SA_ALL_FAILURES")) std::cerr << "line " << line << ": " << what << '\n';
}

float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }

std::vector<std::string> Split(const std::string& text, char separator) {
    std::vector<std::string> out;
    if (text == "-") return out;
    std::stringstream in(text);
    for (std::string part; std::getline(in, part, separator);) out.push_back(part);
    return out;
}

// "key=NO" pairs: N the new state, O the old one.
struct Keys {
    std::map<std::string, std::pair<bool, bool>> state;
    explicit Keys(const std::string& text) {
        for (const auto& pair : Split(text, ',')) {
            const auto eq = pair.find('=');
            state[pair.substr(0, eq)] = {pair[eq + 1] == '1', pair[eq + 2] == '1'};
        }
    }
    bool New(const char* key) const { const auto it = state.find(key); return it != state.end() && it->second.first; }
    bool Old(const char* key) const { const auto it = state.find(key); return it != state.end() && it->second.second; }
    bool Just(const char* key) const { return New(key) && !Old(key); }
    bool Released(const char* key) const { return !New(key) && Old(key); }
};

// The host's reading of the keyboard and mouse (SaInterface::PollInput).
MenuInputs Inputs(const Keys& k, std::uint32_t now) {
    MenuInputs in;
    in.escJustPressed = k.Just("esc");
    in.enterJustPressed = k.Just("enter");
    in.enterJustReleased = k.Released("enter");
    in.upJustPressed = k.Just("up");
    in.downJustPressed = k.Just("down");
    in.leftJustPressed = k.Just("left");
    in.rightJustPressed = k.Just("right");
    in.upHeld = k.New("up");
    in.downHeld = k.New("down");
    in.leftHeld = k.New("left");
    in.rightHeld = k.New("right");
    in.pageUpHeld = k.New("pgup");
    in.pageDownHeld = k.New("pgdn");
    in.wheelUp = k.New("wheelup");
    in.wheelDown = k.New("wheeldown");
    in.mouseLeftHeld = k.New("lmb");
    in.mouseLeftJustPressed = k.Just("lmb");
    in.mouseLeftJustReleased = k.Released("lmb");
    in.mouseRightJustPressed = k.Just("rmb");
    in.keyT = k.New("T");
    in.keyL = k.New("L");
    in.keyTJustPressed = k.Just("T");
    in.keyLJustPressed = k.Just("L");
    in.timeInMsPauseMode = now;
    return in;
}

std::string Audio(const std::vector<std::int32_t>& events) {
    std::string out;
    for (std::int32_t e : events) out += (out.empty() ? "" : ",") + std::to_string(e);
    return out.empty() ? "-" : out;
}

void CompareMap(const std::vector<std::uint32_t>& expected, FrontendMenuTestAccess& a, Radar& radar, std::int32_t blipBefore,
                const std::string& blips) {
    const MapView& v = a.View();
    const std::uint32_t actual[]{B(v.zoom), B(v.origin.x), B(v.origin.y), B(v.mousePos.x), B(v.mousePos.y)};
    static const char* const names[]{"zoom", "origin x", "origin y", "marker x", "marker y"};
    for (int i = 0; i < 5; ++i) {
        if (actual[i] != expected[i]) {
            Fail(std::string(names[i]) + " " + std::to_string(F(actual[i])) + " expected " + std::to_string(F(expected[i])));
        }
    }
    // The executable's SetCoordBlip answers 0x1234; the port's own handle stands for it.
    const std::int32_t exeBlip = static_cast<std::int32_t>(expected[5]);
    const bool newBlip = exeBlip == 0x1234;
    if (newBlip ? (a.Blip() == 0 || a.Blip() == blipBefore) : a.Blip() != exeBlip) {
        Fail("target blip " + std::to_string(a.Blip()) + " expected " + std::to_string(exeBlip));
    }
    if (newBlip && a.Blip() != 0) {
        const auto parts = Split(Split(blips, ';').back(), ',');
        const auto& trace = radar.Traces()[radar.GetActualBlipArrayIndex(a.Blip())];
        if (parts.size() < 7 || parts[0] != "set" || std::stoul(parts[1]) != 4 ||
            std::stoul(parts[2]) != B(trace.position.x) || std::stoul(parts[3]) != B(trace.position.y) ||
            std::stoul(parts[4]) != 0 || std::stoul(parts[6]) != 2) {
            Fail("waypoint " + blips);
        }
    }
    if (a.Legend() != (expected[6] != 0)) Fail("legend");
}

void MapCase(std::istringstream& in, std::istream& file) {
    unsigned w{}, h{}, show{};
    std::uint32_t now{}, delay{};
    std::int32_t mx{}, my{};
    std::string keys;
    std::uint32_t before[7]{};
    in >> w >> h >> now >> delay >> show >> mx >> my >> keys;
    for (auto& value : before) in >> value;
    std::string result;
    std::getline(file, result);
    ++line;
    std::istringstream r(result);
    std::string tag, audio, blips;
    std::vector<std::uint32_t> expected(7);
    unsigned up{}, down{};
    r >> tag;
    for (auto& value : expected) r >> value;
    r >> up >> down >> audio >> blips;

    sa::MenuSettings settings;
    FrontendMenu menu{settings};
    FrontendMenuTestAccess a{menu};
    Screen screen;
    screen.width = static_cast<std::int32_t>(w);
    screen.height = static_cast<std::int32_t>(h);
    a.Page() = kScreenMap;
    a.View().zoom = F(before[0]);
    a.View().origin = {F(before[1]), F(before[2])};
    a.View().mousePos = {F(before[3]), F(before[4])};
    a.Blip() = static_cast<std::int32_t>(before[5]);
    a.Legend() = before[6] != 0;
    a.ShowMouse() = show != 0;
    a.MouseX() = mx;
    a.MouseY() = my;
    // The exe acts when more than 20 ms passed since the last action; the port per 1/30 s.
    a.MapClock() = delay > 20 ? static_cast<double>(now) - 40.0 : static_cast<double>(now);
    Radar radar;
    radar.SetMapView(&a.View());
    bool pressedUp = false, pressedDown = false;
    a.Map(radar, screen, Inputs(Keys(keys), now), pressedUp, pressedDown);
    CompareMap(expected, a, radar, static_cast<std::int32_t>(before[5]), blips);
    if (pressedUp != (up != 0) || pressedDown != (down != 0)) Fail("up/down");
    const std::string events = Audio(menu.TakeAudioEvents());
    if (events != audio) Fail("audio " + events + " expected " + audio);
    ++mapCases;
}

void UserCase(std::istringstream& in, std::istream& file) {
    unsigned w{}, h{}, notLoaded{}, mapDelay{}, show{};
    std::uint32_t now{}, delayLeft{}, delayRight{};
    int page{}, entry{}, hover{};
    std::int32_t mx{}, my{}, oldX{}, oldY{}, tempX{}, tempY{};
    std::uint32_t markerX{}, markerY{};
    std::string keys, ys;
    in >> w >> h >> now >> page >> entry >> notLoaded >> mapDelay >> show >> mx >> my >> oldX >> oldY >> tempX >> tempY >>
        hover >> delayLeft >> delayRight >> markerX >> markerY >> keys >> ys;
    std::string result;
    std::getline(file, result);
    ++line;
    std::istringstream r(result);
    std::string tag, processed, audio;
    unsigned eShow{}, leftNow{}, rightNow{}, sliders{};
    std::int32_t eItem{}, eHover{}, eX{}, eY{}, eOldX{}, eOldY{};
    std::vector<std::uint32_t> mapState(5);
    r >> tag >> processed >> eShow >> eItem >> eHover >> eX >> eY >> eOldX >> eOldY >> leftNow >> rightNow >> audio >> sliders;
    for (auto& value : mapState) r >> value;

    sa::MenuSettings settings;
    FrontendMenu menu{settings};
    FrontendMenuTestAccess a{menu};
    Screen screen;
    screen.width = static_cast<std::int32_t>(w);
    screen.height = static_cast<std::int32_t>(h);
    a.Page() = static_cast<std::int8_t>(page);
    a.Item() = entry;
    a.NotLoaded() = notLoaded != 0;
    const auto rows = Split(ys, ',');
    for (std::size_t row = 0; row < rows.size() && row < 12; ++row) {
        a.Screens()[static_cast<std::size_t>(page)].items[row].y = static_cast<std::uint16_t>(std::stoi(rows[row]));
    }
    a.ShowMouse() = show != 0;
    a.MouseX() = mx;
    a.MouseY() = my;
    a.OldX() = oldX;
    a.OldY() = oldY;
    a.Hover() = hover;
    a.SlideLeft() = now - delayLeft;
    a.SlideRight() = now - delayRight;
    a.View().zoom = 300.0f;
    a.View().origin = {320.0f, 224.0f};
    a.View().mousePos = {F(markerX), F(markerY)};
    a.MapClock() = mapDelay > 20 ? static_cast<double>(now) - 40.0 : static_cast<double>(now);
    MenuInputs input = Inputs(Keys(keys), now);
    input.mouseX = tempX;
    input.mouseY = tempY;
    Radar radar;
    radar.SetMapView(&a.View());
    const auto keysOut = a.User(radar, screen, input);
    std::string actual = std::to_string(keysOut.down) + "," + std::to_string(keysOut.up) + "," +
                         std::to_string(keysOut.enter) + "," + std::to_string(keysOut.back) + "," +
                         std::to_string(static_cast<std::uint8_t>(keysOut.leftRight));
    if (actual != processed) Fail("ProcessUserInput(" + actual + ") expected (" + processed + ")");
    if (a.ShowMouse() != (eShow != 0)) Fail("show mouse");
    if (a.Item() != eItem) Fail("item " + std::to_string(a.Item()) + " expected " + std::to_string(eItem));
    if (a.Hover() != eHover) Fail("hover " + std::to_string(a.Hover()) + " expected " + std::to_string(eHover));
    if (a.MouseX() != eX || a.MouseY() != eY || a.OldX() != eOldX || a.OldY() != eOldY) Fail("mouse position");
    if ((a.SlideLeft() == now) != (leftNow != 0) || (a.SlideRight() == now) != (rightNow != 0)) Fail("slider timers");
    if (sliders != 0) Fail("a slider arrow case");
    const std::string events = Audio(menu.TakeAudioEvents());
    if (events != audio) Fail("audio " + events + " expected " + audio);
    const MapView& v = a.View();
    if (B(v.zoom) != mapState[0] || B(v.origin.x) != mapState[1] || B(v.origin.y) != mapState[2] ||
        B(v.mousePos.x) != mapState[3] || B(v.mousePos.y) != mapState[4]) {
        Fail("map view");
    }
    ++userCases;
}

// One row as the fixture writes it: action, type, target, x, y, align.
std::vector<int> Row(const std::string& text) {
    std::vector<int> out;
    for (const auto& part : Split(text, ',')) out.push_back(std::stoi(part));
    return out;
}

unsigned placeCases{};

void PlaceCase(std::istringstream& in, std::istream& file) {
    unsigned w{}, h{}, page{}, notLoaded{};
    std::string slots, rows;
    in >> w >> h >> page >> notLoaded >> slots >> rows;
    std::string result;
    std::getline(file, result);
    ++line;
    std::istringstream r(result);
    std::string tag, expected;
    r >> tag >> expected;

    sa::MenuSettings settings;
    FrontendMenu menu{settings};
    FrontendMenuTestAccess a{menu};
    Screen screen;
    screen.width = static_cast<std::int32_t>(w);
    screen.height = static_cast<std::int32_t>(h);
    a.Page() = static_cast<std::int8_t>(page);
    a.NotLoaded() = notLoaded != 0;
    const auto states = Split(slots, ',');
    for (std::size_t slot = 0; slot < states.size() && slot < a.Slots().size(); ++slot) {
        a.Slots()[slot].state = std::stoi(states[slot]);
        a.Slots()[slot].name = {'T', 'E', 'X', 'T', 0};   // the oracle's slot names
    }
    auto& items = a.Screens()[page].items;
    const auto before = Split(rows, ';');
    for (std::size_t row = 0; row < before.size() && row < 12; ++row) {
        const auto v = Row(before[row]);
        items[row].action = static_cast<std::int8_t>(v[0]);
        items[row].type = static_cast<std::int8_t>(v[1]);
        items[row].target = static_cast<std::int8_t>(v[2]);
        items[row].x = static_cast<std::uint16_t>(v[3]);
        items[row].y = static_cast<std::uint16_t>(v[4]);
        items[row].align = static_cast<std::int8_t>(v[5]);
    }
    a.Place(screen);
    const auto after = Split(expected, ';');
    for (std::size_t row = 0; row < after.size() && row < 12; ++row) {
        const auto v = Row(after[row]);
        const MenuScreenItem& item = items[row];
        const int actual[]{item.action, item.type, item.target, static_cast<std::int16_t>(item.x),
                           static_cast<std::int16_t>(item.y), item.align};
        for (int k = 0; k < 6; ++k) {
            if (actual[k] != v[static_cast<std::size_t>(k)]) {
                Fail("page " + std::to_string(page) + " row " + std::to_string(row) + " field " + std::to_string(k) + " " +
                     std::to_string(actual[k]) + " expected " + std::to_string(v[static_cast<std::size_t>(k)]));
                break;
            }
        }
    }
    ++placeCases;
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cout << "SKIP: no frontend input fixture (SA_FRONTEND_INPUT_EXE)\n";
        return 0;
    }
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::cerr << "cannot open " << argv[1] << '\n';
        return 1;
    }
    for (std::string text; std::getline(file, text);) {
        ++line;
        std::istringstream in(text);
        std::string tag;
        in >> tag;
        if (tag == "screens") {
            continue;
        } else if (tag == "map") {
            MapCase(in, file);
        } else if (tag == "user") {
            UserCase(in, file);
        } else if (tag == "place") {
            PlaceCase(in, file);
        } else {
            Fail("unknown record " + tag);
            break;
        }
    }
    std::cout << mapCases << " map cases, " << userCases << " user input cases, " << placeCases << " placement cases, " << failures << " failures\n";
    return failures ? 1 : 0;
}
