#include "AnimBlendHierarchy.h"
#include "Font.h"
#include "FrontendMenu.h"
#include "GxtText.h"
#include "Hud.h"
#include "Radar.h"
#include "Stats.h"
#include "UiDraw.h"
#include "ExeTablesForTests.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

// Behaviour of the ported interface: CFont layout, CHud's player info block and fade states,
// CRadar's transforms and disc clipping, CText lookups and the pause menu's navigation. The
// expected values follow the gta_sa.exe 1.0 US code paths named in the sources.
namespace {

using namespace sa::ui;

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

// fonts.dat with every proportional value 20 and the unproportional value 30 for both fonts.
std::string FontsDat() {
    std::string out = "[TOTAL_FONTS]\n2\n";
    for (int font = 0; font < 2; ++font) {
        out += "[FONT_ID]\n" + std::to_string(font) + "\n[PROP]\n";
        for (int row = 0; row < 26; ++row) {
            out += "20 20 20 20 20 20 20 20 # row\n";
        }
        out += "[UNPROP]\n30\n[REPLACEMENT_SPACE_CHAR]\n10\n";
    }
    return out;
}

void Put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

std::vector<std::uint8_t> Gxt(const std::vector<std::pair<std::string, std::string>>& entries) {
    std::vector<std::pair<std::uint32_t, std::string>> keyed;
    for (const auto& [key, text] : entries) keyed.emplace_back(sa::UppercaseKey(key), text);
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

std::string Text(const GxtChar* p) { return reinterpret_cast<const char*>(p); }

void TestGxt() {
    GxtText text;
    std::string error;
    Check(text.Load(Gxt({{"FEP_RES", "Resume"}, {"FEH_MAP", "Map"}, {"GAN", "Ganton"}}), &error), "GXT loads");
    Check(Text(text.Get("FEP_RES")) == "Resume", "GXT key found");
    Check(Text(text.Get("feh_map")) == "Map", "GXT keys are upper-cased before hashing");
    Check(Text(text.Get("NOPE")).empty(), "a missing key is the empty string");
    Check(Text(text.Get("")).empty(), "an empty key is the empty string");
    const std::vector<std::uint8_t> wide = {4, 0, 16, 0};
    Check(!text.Load(wide, &error), "16-bit GXT is rejected");
}

void TestTextRectPadding() {
    // CFont::GetTextRect pads by 4 pixels in the executable; SilentPatch scales it with the
    // resolution (4 * W/640 on x, 4 * H/448 on y), except the left edge of right-justified text.
    Font font;
    Check(font.LoadFontValues(FontsDat()), "fonts.dat loads (padding)");
    font.Initialise(Screen{1280, 896});
    font.InitPerFrame();
    font.SetWrapx(600.0f);
    const auto text = AsciiToGxt("A");
    Rect exe;
    font.GetTextRect(exe, 100.0f, 50.0f, text.data());
    Check(exe.x1 == 96.0f && exe.x2 == 604.0f && exe.y1 == 46.0f, "executable: 4 pixels");
    font.SetSilentPatchPadding(true);
    Rect patched;
    font.GetTextRect(patched, 100.0f, 50.0f, text.data());
    Check(patched.x1 == 92.0f && patched.x2 == 608.0f && patched.y1 == 42.0f && patched.y2 == exe.y2 + 4.0f,
        "SilentPatch: 8 pixels at twice 640x448");
    font.SetOrientation(FontAlign::Right);
    font.SetRightJustifyWrap(20.0f);
    font.GetTextRect(patched, 100.0f, 50.0f, text.data());
    Check(patched.x1 == 16.0f && patched.x2 == 108.0f, "SilentPatch: right-justified left edge keeps 4");
}

void TestFontLayout() {
    Font font;
    Check(font.LoadFontValues(FontsDat()), "fonts.dat loads");
    const Screen screen{640, 448};
    font.Initialise(screen);
    font.InitPerFrame();
    DrawList list;
    // The HUD clock: pricedown, unproportional, right aligned, edge 2.
    font.SetScale(0.55f, 1.1f);
    font.SetProportional(false);
    font.SetFontStyle(FontStyle::Pricedown);
    font.SetOrientation(FontAlign::Right);
    font.SetRightJustifyWrap(0.0f);
    font.SetEdge(2);
    font.SetDropColor({0, 0, 0, 255});
    font.SetColor(HudRgb(kHudLightGray));
    font.PrintString(list, 608.0f, 22.0f, std::string("12:00"));
    Check(list.Primitives().empty(), "text is queued, not drawn, until the font buffer is flushed");
    font.DrawFonts(list);
    const auto& p = list.Primitives();
    Check(p.size() == 45, "an edge of 2 prints eight outline copies before the text");
    if (p.size() == 45) {
        // Width per character (30 + edge 2) * 0.55 = 17.6; the line is 88 wide, right aligned.
        Check(Near(p[40].vertices[0].x, 520.0f) && Near(p[40].vertices[0].y, 22.0f), "right aligned line starts at x - width");
        Check(Near(p[41].vertices[0].x, 537.6f), "characters advance by (unprop + edge) * scale");
        Check(p[40].colour() == HudRgb(kHudLightGray), "the text has its colour");
        Check(p[0].vertices[0].colour == Rgba{0, 0, 0, 255}, "the outline uses the drop colour");
        Check(Near(p[0].vertices[0].x, 522.0f) && Near(p[0].vertices[0].y, 20.0f), "first outline copy at +edge x, -edge y");
        Check(p[40].texture == kFont1, "pricedown uses font1");
        // A glyph is 32 wide by 20 high times the scale; '1' (17) at row 1 of the pricedown block.
        Check(Near(p[40].vertices[2].x - p[40].vertices[0].x, 17.6f) && Near(p[40].vertices[2].y - p[40].vertices[0].y, 22.0f),
              "glyph quad is 32 x 20 times the scale");
        const std::uint8_t sub = 17 + 128; // FindSubFontCharacter: digits move to the bottom block
        Check(Near(p[40].vertices[0].u, (sub % 16) / 16.0f) && Near(p[40].vertices[0].v, (sub / 16) / 12.8f + 0.0021f, 1e-5f),
              "pricedown digits come from the lower half of font1");
    }
    // Centred, proportional, wrapping at the centre size.
    list.Clear();
    font.InitPerFrame();
    font.SetProportional(true);
    font.SetFontStyle(FontStyle::Menu);
    font.SetScale(1.0f, 1.0f);
    font.SetOrientation(FontAlign::Center);
    font.SetCentreSize(100.0f);
    // Four 'A's are 80 wide and a space 20: each word fills a 100-wide line.
    Check(font.GetNumberLines(320.0f, 0.0f, AsciiToGxt("AAAA AAAA AAAA").data()) == 3, "centred text wraps at the centre size");
    Check(Near(font.GetStringWidth(AsciiToGxt("AB C").data(), false), 40.0f), "word width stops at the space");
    Check(Near(font.GetStringWidth(AsciiToGxt("AB C").data(), true), 80.0f), "full width includes spaces");
}

HudInputs NewGameHud() {
    HudInputs in;
    in.clockHours = 12;
    in.displayMoney = 0;
    in.frameCounter = 8;
    return in;
}

void TestHudLayout() {
    Font font;
    font.LoadFontValues(FontsDat());
    const Screen screen{640, 448};
    font.Initialise(screen);
    Hud hud;
    Radar radar;
    radar.Initialise();
    HudInputs in = NewGameHud();
    hud.ReInitialise(in);
    RadarInputs r;
    r.playerCentre = {2495.0f, -1665.0f};
    DrawList list;
    font.InitPerFrame();
    hud.Draw(list, font, radar, screen, in, r);
    const auto& p = list.Primitives();
    Check(!p.empty(), "the HUD draws");
    // Health: width = ftol(109 * 100 / 176) = 61 at x 640 - 141 + 109 - 61 = 547, y 77 - 10.
    const Primitive& health = p[0];
    Check(health.texture == kNoTexture && health.colour() == HudRgb(kHudRed), "the health bar comes first, red");
    Check(Near(health.vertices[0].x, 547.0f) && Near(health.vertices[0].y, 67.0f), "health bar at (547, 67)");
    Check(Near(health.vertices[2].x, 608.0f) && Near(health.vertices[2].y, 76.0f), "health bar 61 x 9 at full health");
    // Then the empty half (none at full health: currX == endX gives a zero-width rect) and the border.
    Check(p[1].vertices[0].x == p[1].vertices[1].x, "the background part is empty at full health");
    Check(p[2].colour() == Rgba{0, 0, 0, 255}, "the bar has a black border");
    // No armour bar at 0 armour, no breath bar on land: next comes the fist.
    const auto fist = std::find_if(p.begin(), p.end(), [](const Primitive& q) { return q.texture == kHudFist; });
    Check(fist != p.end(), "the unarmed weapon icon is the fist");
    if (fist != p.end()) {
        Check(Near(fist->vertices[0].x, 497.0f) && Near(fist->vertices[0].y, 20.0f), "fist at (497, 20)");
        Check(Near(fist->vertices[2].x, 544.0f) && Near(fist->vertices[2].y, 78.0f), "fist is 47 x 58");
    }
    const auto discs = std::count_if(p.begin(), p.end(), [](const Primitive& q) { return q.texture == kHudRadarDisc; });
    Check(discs == 4, "four quarters of the radar disc");
    const auto disc = std::find_if(p.begin(), p.end(), [](const Primitive& q) { return q.texture == kHudRadarDisc; });
    Check(Near(disc->vertices[0].x, 36.0f) && Near(disc->vertices[0].y, 340.0f) && Near(disc->vertices[2].x, 87.0f) &&
              Near(disc->vertices[2].y, 382.0f) && disc->colour() == Rgba{0, 0, 0, 255},
          "top-left disc quarter, drawn black");
    // Text after the sprites: clock and money, both edge 2 (9 strings each), clock first.
    const auto glyphs = std::count_if(p.begin(), p.end(), [](const Primitive& q) { return q.texture == kFont1; });
    Check(glyphs == 9 * 5 + 9 * 9, "clock (5) and money (9 characters) glyphs with their outlines");
    Check(p.back().texture == kFont1 && p.back().colour() == HudRgb(kHudGreen), "money is printed last, green");
    // Low health flashes on frames with bit 3 clear.
    in.health = 9.0f;
    in.frameCounter = 16;
    list.Clear();
    font.InitPerFrame();
    hud.Draw(list, font, radar, screen, in, r);
    Check(list.Primitives()[0].colour() != HudRgb(kHudRed), "health under 10 is hidden on flash-off frames");
    // Armour shows above 1 and is light grey, 62 wide at (546, 45).
    in.health = 100.0f;
    in.frameCounter = 8;
    in.armour = 50.0f;
    list.Clear();
    font.InitPerFrame();
    hud.Draw(list, font, radar, screen, in, r);
    const auto armour = std::find_if(list.Primitives().begin(), list.Primitives().end(),
                                     [](const Primitive& q) { return q.colour() == HudRgb(kHudLightGray) && q.texture == kNoTexture; });
    Check(armour != list.Primitives().end() && Near(armour->vertices[0].x, 546.0f) && Near(armour->vertices[0].y, 45.0f) &&
              Near(armour->vertices[2].x, 577.0f),
          "half armour bar at (546, 45), 31 of 62 filled");
    // Widescreen-sized window: the 640 x 448 layout is stretched.
    const Screen wide{1920, 1080};
    font.SetScreen(wide);
    list.Clear();
    font.InitPerFrame();
    in.armour = 0.0f;
    hud.Draw(list, font, radar, wide, in, r);
    const float total = std::floor(1920.0f / 640.0f * 100.0f * 109.0f / 176.0f);
    Check(Near(list.Primitives()[0].vertices[2].x - list.Primitives()[0].vertices[0].x, total),
          "the health bar width scales with the window width");
    Check(Near(list.Primitives()[0].vertices[0].y, std::floor(1080.0f / 448.0f * 67.0f), 1.0f), "and its height position with the height");
}

void TestHudFade() {
    HudFade fade;
    Check(fade.state == 5 && fade.Step(true, 1.0f) == 255.0f && fade.state == 5, "state 5 (always shown) ignores changes");
    fade.state = 0;
    float alpha = fade.Step(true, 1.0f);
    // timeStep * 0.02f * 1000 on the x87 stack is 19.99999955 at timeStep 1, truncated to 19.
    Check(fade.state == 2 && fade.fadeTimer == 19 && Near(alpha, 19 * 0.001f * 255.0f, 0.01f), "a change fades in by 19 per frame");
    for (int i = 0; i < 52; ++i) {
        fade.Step(false, 1.0f);
    }
    Check(fade.state == 1 && fade.fadeTimer == 1000, "fully faded in after a second");
    for (int i = 0; i < 500 && fade.state == 1; ++i) {
        fade.Step(false, 1.0f);
    }
    Check(fade.state == 3 && fade.fadeTimer == 3000, "after 10 s shown it fades out from 3000");
    Check(fade.Step(false, 1.0f) == 255.0f, "fade-out alpha is clamped to 255 above 1000");
    while (fade.state == 3) {
        fade.Step(false, 1.0f);
    }
    Check(fade.state == 0 && fade.fadeTimer == 0, "faded out completely");
    fade.state = 3;
    fade.fadeTimer = 500;
    fade.Step(true, 1.0f);
    Check(fade.state == 2 && fade.timer == 24, "a change during the fade-out fades back in");
}

void TestHudItemFlash() {
    // FLASH_HUD_OBJECT (0x03E7) -> CHud::m_ItemToFlash: the item is skipped while bit 3 of the
    // frame counter is clear (RenderArmorBar 0x5890A0, RenderHealthBar 0x589270, DrawRadar
    // 0x58A330, RenderBreathBar 0x589190); other items and other frames are untouched.
    Hud hud;
    Check(!hud.FlashHides(8, 0), "nothing flashes after ReInitialise (-1)");
    hud.itemToFlash = 8;
    int hidden = 0;
    for (std::uint32_t frame = 0; frame < 32; ++frame) {
        hidden += hud.FlashHides(8, frame) ? 1 : 0;
        Check(!hud.FlashHides(4, frame), "only the flashed item is hidden");
    }
    Check(hidden == 16 && hud.FlashHides(8, 0) && hud.FlashHides(8, 7) && !hud.FlashHides(8, 8) &&
              !hud.FlashHides(8, 15) && hud.FlashHides(8, 16),
          "the radar is hidden for 8 frames, shown for 8");
    Font font;
    font.LoadFontValues(FontsDat());
    const Screen screen{640, 448};
    font.Initialise(screen);
    Radar radar;
    radar.Initialise();
    HudInputs in = NewGameHud();
    hud.ReInitialise(in);
    RadarInputs r;
    r.playerCentre = {2495.0f, -1665.0f};
    const auto discs = [&](std::uint32_t frame, std::int32_t item) {
        DrawList list;
        in.frameCounter = frame;
        hud.itemToFlash = item;
        font.InitPerFrame();
        hud.Draw(list, font, radar, screen, in, r);
        return std::count_if(list.Primitives().begin(), list.Primitives().end(),
                             [](const Primitive& q) { return q.texture == kHudRadarDisc; });
    };
    Check(discs(3, 8) == 0 && discs(11, 8) == 4, "the flashed radar is skipped on frames 0..7, drawn on 8..15");
    Check(discs(3, -1) == 4, "the radar is drawn on every frame without a flash");
    const auto healthFirst = [&](std::uint32_t frame, std::int32_t item) {
        DrawList list;
        in.frameCounter = frame;
        hud.itemToFlash = item;
        font.InitPerFrame();
        hud.Draw(list, font, radar, screen, in, r);
        return list.Primitives()[0].colour() == HudRgb(kHudRed);
    };
    Check(!healthFirst(3, 4) && healthFirst(11, 4) && healthFirst(3, 8), "the flashed health bar is skipped the same way");
}

void TestRadar() {
    const Screen screen{640, 448};
    Radar radar;
    radar.Initialise();
    RadarInputs in;
    in.playerCentre = {2495.0f, -1665.0f};
    DrawList list;
    radar.DrawMap(list, screen, in, 0);
    Check(radar.Range() == Radar::kMinRange, "on foot the radar range is 180");
    const Vec2 centre = radar.TransformRadarPointToScreenSpace(radar.TransformRealWorldPointToRadarSpace(in.playerCentre), screen);
    Check(Near(centre.x, 87.0f) && Near(centre.y, 382.0f), "the player is at the radar centre (87, 382)");
    Check(!list.Primitives().empty() && list.Primitives().size() <= 9, "up to nine tile sections");
    bool inside = true, textured = true;
    for (const Primitive& p : list.Primitives()) {
        textured &= p.texture >= kRadarTileFirst && p.texture < kTextureCount;
        for (int i = 0; i < p.count; ++i) {
            const float dx = (p.vertices[i].x - 87.0f) / 47.0f, dy = (p.vertices[i].y - 382.0f) / 38.0f;
            inside &= dx * dx + dy * dy <= 1.0001f;
        }
    }
    Check(inside, "tile sections are clipped to the radar disc");
    Check(textured, "Grove Street's sections are land tiles");
    // Grove Street (2495, -1665) is in tile x = floor(5495 / 500) = 10, y = ceil(11 - 1335 / 500)
    // = 9 (rows count from the north): radar118.
    Check(std::any_of(list.Primitives().begin(), list.Primitives().end(),
                      [](const Primitive& p) { return p.texture == kRadarTileFirst + 9 * 12 + 10; }),
          "the centre section is radar118");
    Check(TexturePath(kRadarTileFirst + 43) == "ui/radar/radar43/radar43.png", "tile texture path");
    Check(TexturePath(kRadarTileFirst + 7) == "ui/radar/radar07/radar07.png", "tile names have two digits");
    // The north blip sits where the world north is: straight up when the camera faces north.
    list.Clear();
    radar.DrawBlips(list, screen, in);
    const auto north = std::find_if(list.Primitives().begin(), list.Primitives().end(),
                                    [](const Primitive& p) { return p.texture == kRadarBlipFirst + kRadarSpriteNorth; });
    Check(north != list.Primitives().end() && Near(north->vertices[0].x, 79.0f) && Near(north->vertices[0].y, 336.0f),
          "N on the rim above the centre, 16 x 16");
    // Turning the camera to face east (heading -90 degrees) puts north on the left.
    in.cameraHeading = -3.14159265f / 2.0f;
    list.Clear();
    radar.DrawMap(list, screen, in, 0);
    list.Clear();
    radar.DrawBlips(list, screen, in);
    const auto west = std::find_if(list.Primitives().begin(), list.Primitives().end(),
                                   [](const Primitive& p) { return p.texture == kRadarBlipFirst + kRadarSpriteNorth; });
    Check(west != list.Primitives().end() && Near(west->vertices[0].x + 8.0f, 40.0f, 0.05f) && Near(west->vertices[0].y + 8.0f, 382.0f, 0.05f),
          "camera facing east: N on the left rim");
    const auto arrow = std::find_if(list.Primitives().begin(), list.Primitives().end(),
                                    [](const Primitive& p) { return p.texture == kRadarBlipFirst + kRadarSpriteCentre; });
    Check(arrow != list.Primitives().end(), "the player arrow is drawn");
    // Blips only: no tiles, no discs.
    list.Clear();
    radar.DrawMap(list, screen, in, 1);
    Check(list.Primitives().empty(), "blips-only radar draws no map");
}

MenuInputs Frame(std::uint32_t& time) {
    MenuInputs in;
    time += 50;
    in.timeInMsPauseMode = time;
    return in;
}

void TestMenu() {
    sa::MenuSettings settings;
    FrontendMenu menu(settings);
    Radar radar;
    radar.Initialise();
    Font font;
    font.LoadFontValues(FontsDat());
    const Screen screen{640, 448};
    font.Initialise(screen);
    GxtText text;
    text.Load(Gxt({{"FEP_RES", "Resume"}, {"FET_PAU", "Pause Menu"}}));
    MenuWorld world;
    world.radar.playerCentre = {2495.0f, -1665.0f};
    std::uint32_t time = 1000;
    DrawList list;
    const auto step = [&](MenuInputs in) {
        menu.Process(screen, in, world, radar);
        list.Clear();
        menu.Draw(list, font, text, radar, screen, in, world);
    };
    step(Frame(time));
    Check(!menu.Active(), "the menu starts closed");
    MenuInputs esc = Frame(time);
    esc.escJustPressed = true;
    step(esc);
    Check(menu.Active() && menu.CurrentScreen() == kScreenPause && menu.CurrentItem() == 0, "Esc opens the pause menu on Resume");
    // SetMapCentreToPlayerCoords at zoom 1100: origin = (320, 224) + 1100 * (-x, y) / 2990.
    Check(Near(menu.Map().zoom, 1100.0f) && Near(menu.Map().origin.x, 320.0f - 1100.0f * 2495.0f / 2990.0f, 0.05f) &&
              Near(menu.Map().origin.y, 224.0f + 1100.0f * -1665.0f / 2990.0f, 0.05f),
          "opening the menu centres the map on the player");
    Check(!list.Primitives().empty() && list.Primitives()[0].colour() == Rgba{0, 0, 0, 255}, "black background first");
    Check(list.Primitives()[1].texture == kFrontendBack8 && Near(list.Primitives()[1].vertices[0].x, 340.0f) &&
              Near(list.Primitives()[1].vertices[2].y, 200.0f),
          "the pause page picture: back8 in the top right 300 x 200");
    const auto arrowSprite = std::find_if(list.Primitives().begin(), list.Primitives().end(),
                                          [](const Primitive& p) { return p.texture == kFrontendArrow; });
    Check(arrowSprite != list.Primitives().end() && Near(arrowSprite->vertices[0].y, 135.0f), "the selection arrow marks Resume");
    for (int i = 0; i < 2; ++i) {
        MenuInputs down = Frame(time);
        down.downJustPressed = true;
        step(down);
    }
    Check(menu.CurrentItem() == 2, "down moves to Map");
    MenuInputs enter = Frame(time);
    enter.enterJustPressed = true;
    step(enter);
    Check(menu.CurrentScreen() == kScreenMap, "Enter opens the map page");
    {
        const auto gold = std::find_if(list.Primitives().begin(), list.Primitives().end(),
                                       [](const Primitive& p) { return p.colour() == HudRgb(kHudGold); });
        Check(gold != list.Primitives().end(), "the map draws the target cross");
        if (gold != list.Primitives().end()) {
            Check(Near(gold->vertices[0].x + 1.0f, 320.0f, 0.5f) && Near((gold + 1)->vertices[0].y + 1.0f, 224.0f, 0.5f),
                  "the cross starts on the player, at the map's centre");
        }
    }
    // The next map frame clamps the map to its frame: Grove Street is near the east edge, so the
    // right edge (x 3000 at 1100 * 3000 / 2990 - 597.9 = 505.8) is pulled out to 580.
    step(Frame(time));
    Check(Near(menu.Map().origin.x + menu.Map().zoom, 580.0f, 0.01f), "the map's right edge is clamped to the frame");
    MenuInputs zoomOut = Frame(time);
    zoomOut.wheelDown = true;
    step(zoomOut);
    Check(Near(menu.Map().zoom, 1072.0f), "the wheel zooms the map out by 28");
    MenuInputs back = Frame(time);
    back.escJustPressed = true;
    step(back);
    Check(menu.Active() && menu.CurrentScreen() == kScreenPause && menu.CurrentItem() == 2,
          "Esc on the map returns to the pause menu on Map");
    MenuInputs up = Frame(time);
    up.upJustPressed = true;
    step(up);
    step(up);
    Check(menu.CurrentItem() == 0, "up returns to Resume");
    MenuInputs press = Frame(time);
    press.enterJustPressed = true;
    step(press);
    Check(menu.Active(), "Resume does not act on the key press");
    MenuInputs release = Frame(time);
    release.enterJustReleased = true;
    step(release);
    Check(!menu.Active(), "Resume closes the menu on the key release");
    // Display setup: radar mode cycles, HUD toggles; nothing is written to gta_sa.set.
    step(esc);
    for (int i = 0; i < 5; ++i) {
        MenuInputs down = Frame(time);
        down.downJustPressed = true;
        step(down);
    }
    step(enter); // Options
    Check(menu.CurrentScreen() == kScreenOptions, "Options page");
    MenuInputs down = Frame(time);
    down.downJustPressed = true;
    step(down);
    step(down);
    step(enter); // Display setup
    Check(menu.CurrentScreen() == kScreenDisplay, "Display Setup page");
    step(down);
    step(down);
    step(enter);
    Check(settings.radarMode == 1, "Enter on Radar Mode cycles to blips only");
    step(down);
    step(enter);
    Check(!settings.hud, "Enter on HUD Mode turns the HUD off");
    step(back);
    step(back);
    Check(menu.CurrentScreen() == kScreenPause && menu.CurrentItem() == 5, "Esc walks back to the pause menu on Options");
    // Quit Game asks first.
    step(down);
    step(enter);
    Check(menu.CurrentScreen() == kScreenQuitAsk && menu.CurrentItem() == 1, "Quit Game asks, defaulting to No");
    step(down);
    step(enter);
    Check(menu.QuitRequested(), "Yes quits");
}

// ProcessPCMenuOptions (0x57D0C6) and DrawStandardMenus (0x57A5F1) for the antialiasing row.
void TestAntialiasing() {
    sa::MenuSettings settings;
    FrontendMenu menu(settings);
    Radar radar;
    radar.Initialise();
    Font font;
    font.LoadFontValues(FontsDat());
    const Screen screen{640, 448};
    font.Initialise(screen);
    GxtText text;
    text.Load(Gxt({{"FEM_OFF", "OFF"}, {"FET_APP", "APPLY"}, {"FET_RSO", "RESTORED"}}));
    MenuWorld world;
    world.maxMultiSamplingLevels = 8;
    std::uint32_t time = 1000;
    DrawList list;
    const auto step = [&](MenuInputs in) {
        menu.Process(screen, in, world, radar);
        list.Clear();
        menu.Draw(list, font, text, radar, screen, in, world);
    };
    menu.OpenAt(kScreenDisplayAdvanced, world, radar);
    for (int i = 0; i < 5; ++i) {
        MenuInputs down = Frame(time);
        down.downJustPressed = true;
        step(down);
    }
    Check(menu.CurrentScreen() == kScreenDisplayAdvanced && menu.CurrentItem() == 5, "the antialiasing row");
    menu.TakeSaveRequest();
    MenuInputs right = Frame(time);
    right.rightJustPressed = true;
    MenuInputs left = Frame(time);
    left.leftJustPressed = true;
    step(right);
    Check(menu.DisplayAntialiasing() == 2 && settings.antialiasing == 1 && !menu.TakeSaveRequest(),
          "right shows the next level without applying or saving it");
    step(right);
    step(right);
    Check(menu.DisplayAntialiasing() == 4, "levels go up to 4");
    step(right);
    Check(menu.DisplayAntialiasing() == 1, "past 4 the level wraps to off even when the device has 8");
    step(left);
    Check(menu.DisplayAntialiasing() == 4, "left from off goes to min(4, device maximum)");
    world.maxMultiSamplingLevels = 2;
    step(left);
    step(left);
    step(left);
    Check(menu.DisplayAntialiasing() == 1, "left steps down to off");
    step(left);
    Check(menu.DisplayAntialiasing() == 2, "left from off goes to the device maximum below 4");
    step(right);
    Check(menu.DisplayAntialiasing() == 1, "right past the device maximum wraps to off");
    world.maxMultiSamplingLevels = 8;
    step(right);
    step(right);
    step(right);
    MenuInputs enter = Frame(time);
    enter.enterJustPressed = true;
    step(enter);
    Check(settings.antialiasing == 4 && menu.TakeSaveRequest(), "Enter applies the shown level and saves");
    step(enter);
    Check(!menu.TakeSaveRequest(), "Enter on the applied level does nothing");
    step(right);
    Check(menu.DisplayAntialiasing() == 1 && settings.antialiasing == 4, "a new level waits for Enter");
    MenuInputs down = Frame(time);
    down.downJustPressed = true;
    step(down);
    Check(menu.DisplayAntialiasing() == 4 && settings.antialiasing == 4, "leaving the row restores the applied level");
    world.antialiasingLevelCap = 0;
    MenuInputs up = Frame(time);
    up.upJustPressed = true;
    step(up);
    for (int i = 0; i < 4; ++i) {
        step(right);
    }
    Check(menu.DisplayAntialiasing() == 8, "without the executable's cap the levels go up to the device maximum");
    step(right);
    Check(menu.DisplayAntialiasing() == 1, "past the device maximum the level wraps to off");
    step(left);
    Check(menu.DisplayAntialiasing() == 8, "left from off goes to the device maximum");
    // SilentPatch: 8 samples at most give four levels (off, 2x, 4x, 8x), whatever the cap.
    world.antialiasingLevelCap = 4;
    world.silentPatchAntialiasing = true;
    step(right);
    Check(menu.DisplayAntialiasing() == 1, "with SilentPatch level 8 is past the last level and wraps to off");
    step(left);
    Check(menu.DisplayAntialiasing() == 4, "with SilentPatch left from off goes to level 4, eight samples");
    step(right);
    Check(menu.DisplayAntialiasing() == 1, "with SilentPatch right past 8x wraps to off");
    world.maxMultiSamplingLevels = 16;
    step(left);
    Check(menu.DisplayAntialiasing() == 5, "with SilentPatch a 16-sample device has a fifth level");
    world.maxMultiSamplingLevels = 4;
    step(right);
    Check(menu.DisplayAntialiasing() == 1, "with SilentPatch a 4-sample device stops at level 3");
    step(left);
    Check(menu.DisplayAntialiasing() == 3, "with SilentPatch left from off on a 4-sample device is level 3");
}

}

// CHud::Draw with Tab held on foot (GetDisplayVitalStats): DrawVitalStats instead of the radar:
// the black window (alpha 190) from x 40 to 210 at 640 x 448, and one bar per stat row (70 wide).
void TestVitalStats() {
    Font font;
    font.LoadFontValues(FontsDat());
    const Screen screen{640, 448};
    font.Initialise(screen);
    Hud hud;
    Radar radar;
    radar.Initialise();
    GxtText text;
    sa::Stats stats;
    HudInputs in = NewGameHud();
    hud.ReInitialise(in);
    RadarInputs r;
    DrawList list;
    font.InitPerFrame();
    in.displayVitalStats = true;
    in.stats = &stats;
    in.text = &text;
    hud.Draw(list, font, radar, screen, in, r);
    int windows = 0, bars = 0;
    for (const Primitive& p : list.Primitives()) {
        const Rgba c = p.colour();
        if (p.texture == kNoTexture && c.r == 0 && c.g == 0 && c.b == 0 && c.a == 190) {
            ++windows;
        }
        if (p.texture == kNoTexture && c.r == 100 && c.g == 100 && c.b == 100 && c.a == 255) {
            ++bars; // the empty part of each bar (200 / 2)
        }
    }
    Check(windows == 1, "Tab on foot: the vital stats window");
    Check(bars == 5, ("five stat bars without a skill weapon: " + std::to_string(bars)).c_str());
    in.weaponType = 22;
    list.Clear();
    font.InitPerFrame();
    hud.Draw(list, font, radar, screen, in, r);
    bars = 0;
    for (const Primitive& p : list.Primitives()) {
        const Rgba c = p.colour();
        bars += p.texture == kNoTexture && c.r == 100 && c.g == 100 && c.b == 100 && c.a == 255;
    }
    Check(bars == 6, ("a pistol adds its skill row: " + std::to_string(bars)).c_str());
    in.inVehicle = true;
    list.Clear();
    font.InitPerFrame();
    hud.Draw(list, font, radar, screen, in, r);
    windows = 0;
    for (const Primitive& p : list.Primitives()) {
        const Rgba c = p.colour();
        windows += p.texture == kNoTexture && c.r == 0 && c.g == 0 && c.b == 0 && c.a == 190;
    }
    Check(windows == 0, "in a vehicle the radar stays");
}

int main() {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    TestGxt();
    TestFontLayout();
    TestTextRectPadding();
    TestHudLayout();
    TestHudFade();
    TestHudItemFlash();
    TestVitalStats();
    TestRadar();
    TestMenu();
    TestAntialiasing();
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "interface behaviour: all checks passed\n";
    return 0;
}
