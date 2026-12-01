// The scripts' own text and sprites (docs/notes/script-drawing.ru.md): the commands fill
// IntroTextLines / IntroRectangles, the frame clears them only under USE_TEXT_COMMANDS, the
// sprites come from the loaded dictionary, the arcade arithmetic, and the draw list.
#include "Font.h"
#include "ScriptDrawing.h"
#include "ScriptVm.h"
#include "ScriptWorld.h"
#include "UiDraw.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace sa::scm;

int failures = 0;
void Check(bool condition, const std::string& what) {
    if (!condition) {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

struct Asm {
    std::vector<std::uint8_t> code;
    void Op(std::uint16_t o) { code.push_back(o & 0xFF); code.push_back(o >> 8); }
    void F(float v) {
        code.push_back(6);
        const auto u = std::bit_cast<std::uint32_t>(v);
        for (int i = 0; i < 4; ++i) code.push_back((u >> (8 * i)) & 0xFF);
    }
    void I(std::int32_t v) {
        code.push_back(1);
        const auto u = static_cast<std::uint32_t>(v);
        for (int i = 0; i < 4; ++i) code.push_back((u >> (8 * i)) & 0xFF);
    }
    void Text(const char* t) {
        code.push_back(9);
        char b[8]{};
        std::strncpy(b, t, 8);
        code.insert(code.end(), b, b + 8);
    }
    void L(std::uint16_t i) { code.push_back(3); code.push_back(i & 0xFF); code.push_back(i >> 8); }
    void Wait() { Op(0x0001); code.push_back(4); code.push_back(0); }
    // WAIT 0 and a GOTO back to it: the script idles there.
    void End() {
        const auto at = static_cast<std::int32_t>(code.size());
        Wait();
        Op(0x0002);
        I(at);
    }
};

struct Run {
    ScriptHost host;
    std::uint32_t time{};
    std::unique_ptr<ScriptVm> vm;
    RunningScript* s{};
    explicit Run(const Asm& a, int width = 640, int height = 448) {
        host.timeInMilliseconds = [this] { return time; };
        host.log = [](std::string_view m) { std::printf("vm: %.*s\n", static_cast<int>(m.size()), m.data()); };
        vm = std::make_unique<ScriptVm>(host);
        std::vector<std::uint8_t> main(a.code);
        main.resize(main.size() + 64, 0);
        vm->Init(main);
        vm->screen = {width, height};
        s = vm->StartTestScript();
    }
    void Step() { vm->ProcessScript(*s); }
};

void TextLines() {
    Asm a;
    a.Op(0x033F); a.F(0.5f); a.F(2.0f);                  // SET_TEXT_SCALE
    a.Op(0x0342); a.I(1);                                 // SET_TEXT_CENTRE
    a.Op(0x03E4); a.I(1);                                 // SET_TEXT_RIGHT_JUSTIFY
    a.Op(0x081C); a.I(3); a.I(1); a.I(2); a.I(3); a.I(4); // SET_TEXT_EDGE
    a.Op(0x045A); a.F(100.0f); a.F(50.0f); a.Text("DUAL_A"); a.I(77);
    a.Op(0x045B); a.F(1.0f); a.F(2.0f); a.Text("NUM"); a.I(5); a.I(6);
    a.Op(0x033E); a.F(3.0f); a.F(4.0f); a.Text("ABCDEFGH");
    a.End();
    Run r(a);
    r.Step();
    const ScriptDrawing& d = r.vm->drawing;
    Check(d.numberOfLines == 3, "three lines this frame");
    const IntroTextLine& l0 = d.lines[0];
    Check(l0.scaleX == 0.5f && l0.scaleY == 2.0f && l0.centre && l0.rightJustify, "the styles go on the next line");
    Check(l0.edge == 3 && l0.dropColour == sa::ui::Rgba{1, 2, 3, 4}, "SET_TEXT_EDGE: edge and drop colour");
    Check(l0.x == 100.0f && l0.y == 50.0f && std::string(l0.gxt.data(), 6) == "DUAL_A", "position and key");
    Check(l0.number1 == 77 && l0.number2 == -1, "one number");
    Check(d.lines[1].number1 == 5 && d.lines[1].number2 == 6 && d.lines[1].scaleX == 0.48f, "two numbers, defaults");
    Check(std::memcmp(d.lines[2].gxt.data(), "ABCDEFGH", 8) == 0 && d.lines[2].number1 == -1, "an 8-character key");
    r.vm->Process();
    Check(d.numberOfLines == 3, "without USE_TEXT_COMMANDS the frame keeps its lines");
    r.vm->useTextCommands = 2;
    r.vm->Process();
    Check(d.numberOfLines == 0 && d.lines[0].gxt[0] == 0 && d.lines[0].scaleX == 0.48f, "USE_TEXT_COMMANDS clears them");
    Check(r.vm->useTextCommands == 2, "state 2 stays on");
    r.vm->useTextCommands = 1;
    r.vm->Process();
    Check(r.vm->useTextCommands == 0, "state 1 turns off after one frame");
}

void Rectangles() {
    Asm a;
    a.Op(0x0390); a.Text("LD_DUAL");                      // LOAD_TEXTURE_DICTIONARY
    a.Op(0x038F); a.I(1); a.Text("BackGnd");              // LOAD_SPRITE 1
    a.Op(0x038D); a.I(1); a.F(320.0f); a.F(224.0f); a.F(640.0f); a.F(448.0f); a.I(255); a.I(254); a.I(253); a.I(252);
    a.Op(0x03E3); a.I(1);                                 // SET_SPRITES_DRAW_BEFORE_FADE
    a.Op(0x038E); a.F(10.0f); a.F(20.0f); a.F(4.0f); a.F(6.0f); a.I(1); a.I(2); a.I(3); a.I(4);
    a.Op(0x074B); a.I(1); a.F(100.0f); a.F(100.0f); a.F(20.0f); a.F(10.0f); a.F(90.0f); a.I(9); a.I(8); a.I(7); a.I(6);
    a.Op(0x0937); a.F(10.0f); a.F(20.0f); a.F(30.0f); a.F(40.0f); a.Text("dummy"); a.I(5);
    a.Op(0x0937); a.F(10.0f); a.F(20.0f); a.F(30.0f); a.F(40.0f); a.Text("TITLE"); a.I(5);
    a.End();
    Run r(a, 1280, 896);
    r.Step();
    const ScriptDrawing& d = r.vm->drawing;
    Check(d.dictionary == "ld_dual" && d.sprites[0].name == "backgnd" && d.sprites[0].dictionary == "ld_dual",
          "LOAD_SPRITE takes the lower-case texture of the loaded dictionary");
    Check(d.numberOfRectangles == 5, "five rectangles");
    const IntroRectangle& s = d.rectangles[0];
    Check(s.type == 4 && s.sprite == 0 && s.ax == 0.0f && s.ay == 0.0f && s.bx == 1280.0f && s.by == 896.0f,
          "DRAW_SPRITE: corners in pixels of the screen");
    Check(s.colour == sa::ui::Rgba{255, 254, 253, 252} && !s.beforeFade, "colour, after the fade");
    const IntroRectangle& rect = d.rectangles[1];
    Check(rect.type == 3 && rect.sprite == -1 && rect.beforeFade, "DRAW_RECT keeps the before-fade byte set for it");
    Check(rect.ax == 16.0f && rect.ay == 34.0f && rect.bx == 24.0f && rect.by == 46.0f, "DRAW_RECT corners");
    const IntroRectangle& rot = d.rectangles[2];
    Check(rot.type == 5 && rot.angle == 90.0f * std::bit_cast<float>(0x3C8EFA35u), "rotated: radians");
    Check(rot.colour == sa::ui::Rgba{9, 8, 7, 6}, "rotated: colour after the angle");
    Check(d.rectangles[3].type == 2 && d.rectangles[3].gxt1[0] == 0 && d.rectangles[3].style == 5, "DUMMY window: no title");
    Check(std::string(d.rectangles[4].gxt1.data()) == "TITLE" && d.rectangles[4].ax == 20.0f && d.rectangles[4].by == 80.0f,
          "window: title and corners");
    // Draw calls: after the fade the sprite, the rotated sprite and two windows; before it the rect.
    const auto after = d.SpriteAndRectangleCalls(false);
    const auto before = d.SpriteAndRectangleCalls(true);
    Check(after.size() == 4 && before.size() == 1 && before[0].type == 3, "passes by the before-fade byte");
    // 90 degrees: the 20x10 box (40x20 pixels) turned on its centre (200, 200).
    const auto& q = after[1].v;
    Check(std::fabs(q[0] - 210.0f) < 0.01f && std::fabs(q[1] - 180.0f) < 0.01f, "rotated corner 1");
    Check(std::fabs(q[6] - 190.0f) < 0.01f && std::fabs(q[7] - 220.0f) < 0.01f, "rotated corner 4");
    Check(after[2].colour == sa::ui::Rgba{0, 0, 0, 190}, "a window is CRGBA(0, 0, 0, 190)");

    sa::ui::DrawList list;
    sa::ui::Font font;
    ScriptTextDraw in;
    in.spriteTexture = [](std::int16_t i) { return 1000 + i; };
    DrawScriptText(list, font, {1280, 896}, d, false, in);
    bool sprite = false;
    for (const auto& p : list.Primitives()) {
        sprite = sprite || (p.texture == 1000 && p.vertices[0].x == 0.0f && p.vertices[2].x == 1280.0f &&
                            p.vertices[0].y == 0.0f && p.vertices[2].y == 896.0f);
    }
    Check(sprite, "the sprite is drawn from its corners with uv (0, 0) at the top left");

    // REMOVE_TEXTURE_DICTIONARY / the mission cleanup.
    r.vm->drawing.RemoveScriptTextureDictionary();
    Check(!d.sprites[0].Loaded() && d.dictionary.empty(), "the dictionary and its sprites go");
}

void Arithmetic() {
    Check(LimitAngle(-30.0f) == 330.0f && LimitAngle(-750.0f) == 330.0f, "LIMIT_ANGLE below 0");
    Check(LimitAngle(360.0f) == 360.0f && LimitAngle(720.0f) == 360.0f && LimitAngle(725.0f) == 5.0f,
          "LIMIT_ANGLE above 360 stops at 360");
    Check(std::isnan(LimitAngle(std::nanf(""))), "LIMIT_ANGLE of NaN");
    Check(Do2dRectanglesCollide(0, 0, 10, 10, 5, 5, 10, 10), "overlapping boxes collide");
    Check(Do2dRectanglesCollide(0, 0, 10, 10, 10, 0, 10, 10), "touching boxes collide");
    Check(!Do2dRectanglesCollide(0, 0, 10, 10, 10.5f, 0, 10, 10), "apart in x");
    Check(!Do2dRectanglesCollide(0, 0, 10, 10, 0, -10.5f, 10, 10), "apart in y");
    Check(Do2dRectanglesCollide(std::nanf(""), 0, 10, 10, 100, 0, 1, 1), "a NaN keeps the result set");

    Asm a;
    a.Op(0x0656); a.F(-90.0f); a.L(0);
    a.Op(0x05A5); a.F(0); a.F(0); a.F(2); a.F(2); a.F(1); a.F(1); a.F(2); a.F(2);
    a.End();
    Run r(a);
    r.Step();
    Check(r.s->locals[0] == std::bit_cast<std::int32_t>(270.0f) && r.s->condResult && !r.s->halted,
          "the commands store and compare");
}

void Overflow() {
    Asm a;
    for (int i = 0; i < 98; ++i) {
        a.Op(0x033E); a.F(0); a.F(0); a.Text("X");
    }
    a.End();
    Run r(a);
    r.Step();
    Check(r.vm->drawing.numberOfLines == 98 && r.vm->drawing.overflowWrites == 2, "lines past 96 go nowhere");
}

}

int main() {
    TextLines();
    Rectangles();
    Arithmetic();
    Overflow();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("script_drawing_behavior: all checks passed\n");
    return 0;
}
