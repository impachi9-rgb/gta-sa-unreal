// The script text and sprite commands of gta_sa.exe 1.0 US (bug 306: the arcade games draw
// with them): each writes CTheScripts::IntroTextLines[NumberOfIntroTextLinesThisFrame] or
// IntroRectangles[NumberOfIntroRectanglesThisFrame] (ScriptDrawing.h). Case addresses are the
// handlers' in the command switches. docs/notes/script-drawing.ru.md.
#include "ScriptCommandHelpers.h"

#include <cstring>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// CRGBA(r, g, b, a) of four parameters, each its low byte.
ui::Rgba Colour(ScriptVm& vm, int first) {
    return {static_cast<std::uint8_t>(I(vm, first)), static_cast<std::uint8_t>(I(vm, first + 1)),
            static_cast<std::uint8_t>(I(vm, first + 2)), static_cast<std::uint8_t>(I(vm, first + 3))};
}

// The key of a DISPLAY_TEXT line: strncpy of the 8-byte label (CText::Get's result is unused).
void SetKey(IntroTextLine& line, const char (&label)[8]) {
    line.gxt.fill(0);
    std::memcpy(line.gxt.data(), label, strnlen(label, 8));
}

// ---- Text lines ----------------------------------------------------------------------------

// 0x033E DISPLAY_TEXT x y key (C2 T, case 0x481A08): position and key, numbers -1, next line.
CMD(DisplayText) {
    vm.CollectParameters(s, 2);
    char label[8]{};
    vm.ReadTextLabelFromScript(s, label, 8);
    IntroTextLine& line = vm.drawing.Line();
    line.x = F(vm, 0);
    line.y = F(vm, 1);
    SetKey(line, label);
    line.number1 = -1;
    line.number2 = -1;
    vm.drawing.NextLine();
    return R::Continue;
}

// 0x045A DISPLAY_TEXT_WITH_NUMBER x y key n (C2 T C1, case 0x48A5B5) and 0x045B
// DISPLAY_TEXT_WITH_2_NUMBERS x y key n1 n2 (C2 T C2, case 0x48A660). The position is written
// before the numbers are read.
CMD(DisplayTextWithNumbers) {
    vm.CollectParameters(s, 2);
    char label[8]{};
    vm.ReadTextLabelFromScript(s, label, 8);
    IntroTextLine& line = vm.drawing.Line();
    line.x = F(vm, 0);
    line.y = F(vm, 1);
    const bool two = command == 0x045B;
    vm.CollectParameters(s, two ? 2 : 1);
    SetKey(line, label);
    line.number1 = I(vm, 0);
    line.number2 = two ? I(vm, 1) : -1;
    vm.drawing.NextLine();
    return R::Continue;
}

// The styles of the next line (cases 0x481AAE..0x481C82, 0x485532, 0x4855B6, 0x491575,
// 0x473DD1): each writes its field of IntroTextLines[NumberOfIntroTextLinesThisFrame].
CMD(TextStyle) {
    IntroTextLine* line = nullptr;
    switch (command) {
    case 0x033F: // SET_TEXT_SCALE w h
        vm.CollectParameters(s, 2);
        line = &vm.drawing.Line();
        line->scaleX = F(vm, 0);
        line->scaleY = F(vm, 1);
        break;
    case 0x0340: // SET_TEXT_COLOUR r g b a
        vm.CollectParameters(s, 4);
        vm.drawing.Line().colour = Colour(vm, 0);
        break;
    case 0x0341: // SET_TEXT_JUSTIFY on
        vm.CollectParameters(s, 1);
        vm.drawing.Line().justify = I(vm, 0) != 0;
        break;
    case 0x0342: // SET_TEXT_CENTRE on
        vm.CollectParameters(s, 1);
        vm.drawing.Line().centre = I(vm, 0) != 0;
        break;
    case 0x0343: // SET_TEXT_WRAPX x
        vm.CollectParameters(s, 1);
        vm.drawing.Line().wrapX = F(vm, 0);
        break;
    case 0x0344: // SET_TEXT_CENTRE_SIZE x
        vm.CollectParameters(s, 1);
        vm.drawing.Line().centreSize = F(vm, 0);
        break;
    case 0x0345: // SET_TEXT_BACKGROUND on
        vm.CollectParameters(s, 1);
        vm.drawing.Line().background = I(vm, 0) != 0;
        break;
    case 0x0348: // SET_TEXT_PROPORTIONAL on
        vm.CollectParameters(s, 1);
        vm.drawing.Line().proportional = I(vm, 0) != 0;
        break;
    case 0x0349: // SET_TEXT_FONT font
        vm.CollectParameters(s, 1);
        vm.drawing.Line().font = I(vm, 0);
        break;
    case 0x03E0: // SET_TEXT_DRAW_BEFORE_FADE on
        vm.CollectParameters(s, 1);
        vm.drawing.Line().drawBeforeFade = I(vm, 0) != 0;
        break;
    case 0x03E4: // SET_TEXT_RIGHT_JUSTIFY on
        vm.CollectParameters(s, 1);
        vm.drawing.Line().rightJustify = I(vm, 0) != 0;
        break;
    case 0x060D: // SET_TEXT_DROPSHADOW shadow r g b a: the colour, then the shadow byte
        vm.CollectParameters(s, 5);
        line = &vm.drawing.Line();
        line->dropColour = Colour(vm, 1);
        line->shadow = static_cast<std::uint8_t>(I(vm, 0));
        break;
    default: // 0x081C SET_TEXT_EDGE edge r g b a
        vm.CollectParameters(s, 5);
        line = &vm.drawing.Line();
        line->dropColour = Colour(vm, 1);
        line->edge = static_cast<std::uint8_t>(I(vm, 0));
        break;
    }
    return R::Continue;
}

// ---- Rectangles and sprites ----------------------------------------------------------------

// 0x038D DRAW_SPRITE sprite x y w h r g b a (C9, case 0x483E80): type 4 of sprite - 1 (a word).
// 0x038E DRAW_RECT x y w h r g b a (C8, case 0x483F8F): type 3, sprite -1.
// 0x074B DRAW_SPRITE_WITH_ROTATION sprite x y w h angle r g b a (C10, case 0x46E55E): type 5,
// the angle in degrees times 0x8595EC. Each clears the first byte of gxt1 and leaves the
// before-fade byte of the entry as SET_SPRITES_DRAW_BEFORE_FADE left it.
CMD(DrawSprite) {
    const bool rect = command == 0x038E;
    const bool rotated = command == 0x074B;
    vm.CollectParameters(s, rect ? 8 : rotated ? 10 : 9);
    const int first = rect ? 0 : 1;
    IntroRectangle& r = vm.drawing.Rectangle();
    r.type = rect ? 3 : rotated ? 5 : 4;
    r.sprite = rect ? std::int16_t{-1} : static_cast<std::int16_t>(I(vm, 0) - 1);
    ScriptSpriteCorners(vm.screen, F(vm, first), F(vm, first + 1), F(vm, first + 2), F(vm, first + 3), r);
    r.angle = rotated ? F(vm, 5) * std::bit_cast<float>(0x3C8EFA35u) : 0.0f;
    r.colour = Colour(vm, rotated ? 6 : first + 4);
    vm.drawing.NextRectangle();
    r.gxt1[0] = 0;
    return R::Continue;
}

// 0x0937 DRAW_WINDOW x1 y1 x2 y2 key style (C4 T C1, case 0x477017): type 2. The key is copied
// unless it is "DUMMY" (_stricmp); the colour is CRGBA(0, 0, 0, 190).
CMD(DrawWindow) {
    vm.CollectParameters(s, 4);
    const float x1 = F(vm, 0), y1 = F(vm, 1), x2 = F(vm, 2), y2 = F(vm, 3);
    char label[8]{};
    vm.ReadTextLabelFromScript(s, label, 8);
    char key[9]{};
    const bool dummy = strnlen(label, 8) == 5 && (label[0] | 0x20) == 'd' && (label[1] | 0x20) == 'u' &&
                       (label[2] | 0x20) == 'm' && (label[3] | 0x20) == 'm' && (label[4] | 0x20) == 'y';
    if (!dummy) {
        std::memcpy(key, label, 8);
    }
    vm.CollectParameters(s, 1);
    IntroRectangle& r = vm.drawing.Rectangle();
    r.type = 2;
    r.sprite = -1;
    ScriptWindowCorners(vm.screen, x1, y1, x2, y2, r);
    r.angle = 0.0f;
    r.colour = {0, 0, 0, 0xBE};
    // strcpy into gxt1 (10 bytes): the key and its terminator; the bytes after it stay. A label
    // of eight characters has no terminator in the exe (the copy runs on into the stack).
    std::memcpy(r.gxt1.data(), key, strnlen(key, 8) + 1);
    vm.drawing.NextRectangle();
    r.gxt2[0] = 0;
    r.windowFlag = 1;
    r.style = I(vm, 0);
    return R::Continue;
}

// 0x03E3 SET_SPRITES_DRAW_BEFORE_FADE on (C1, case 0x485574): the next rectangle's byte.
CMD(SetSpritesDrawBeforeFade) {
    vm.CollectParameters(s, 1);
    vm.drawing.Rectangle().beforeFade = I(vm, 0) != 0;
    return R::Continue;
}

// 0x038F LOAD_SPRITE slot name (C1 T of 15 bytes, case 0x484075).
CMD(LoadSprite) {
    vm.CollectParameters(s, 1);
    char name[16]{};
    vm.ReadTextLabelFromScript(s, name, 15);
    if (!vm.drawing.LoadSprite(I(vm, 0), std::string(name, strnlen(name, 15)))) {
        vm.world.text->Unimplemented("Drawing", "LOAD_SPRITE outside ScriptSprites (the executable writes past it)");
    }
    return R::Continue;
}

// 0x0390 LOAD_TEXTURE_DICTIONARY name (T, case 0x4840F2): with mission cleanup, entry type 13.
CMD(LoadTextureDictionary) {
    vm.drawing.LoadTextureDictionary(Label(vm, s));
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(1, 13);
    }
    return R::Continue;
}

// 0x0391 REMOVE_TEXTURE_DICTIONARY (case 0x4841BB).
CMD(RemoveTextureDictionary) {
    vm.drawing.RemoveScriptTextureDictionary();
    if (s.usesMissionCleanup) {
        vm.RemoveFromMissionCleanup(1, 13);
    }
    return R::Continue;
}

// ---- Arithmetic of the arcade scripts ------------------------------------------------------

// 0x05A5 DO_2D_RECTANGLES_COLLIDE x1 y1 w1 h1 x2 y2 w2 h2 (C8, case 0x48F339).
CMD(Do2dRectanglesCollideCommand) {
    vm.CollectParameters(s, 8);
    vm.UpdateCompareFlag(s, Do2dRectanglesCollide(F(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3), F(vm, 4), F(vm, 5),
                                                  F(vm, 6), F(vm, 7)));
    return R::Continue;
}

// 0x0656 LIMIT_ANGLE angle -> angle (C1 S1, case 0x4945D5).
CMD(LimitAngleCommand) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Bits(LimitAngle(F(vm, 0)))});
    return R::Continue;
}

}

void RegisterScriptDrawingCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x033E, DisplayText}, {0x045A, DisplayTextWithNumbers}, {0x045B, DisplayTextWithNumbers},
        {0x033F, TextStyle}, {0x0340, TextStyle}, {0x0341, TextStyle}, {0x0342, TextStyle}, {0x0343, TextStyle},
        {0x0344, TextStyle}, {0x0345, TextStyle}, {0x0348, TextStyle}, {0x0349, TextStyle}, {0x03E0, TextStyle},
        {0x03E4, TextStyle}, {0x060D, TextStyle}, {0x081C, TextStyle},
        {0x038D, DrawSprite}, {0x038E, DrawSprite}, {0x074B, DrawSprite}, {0x0937, DrawWindow},
        {0x03E3, SetSpritesDrawBeforeFade}, {0x038F, LoadSprite}, {0x0390, LoadTextureDictionary},
        {0x0391, RemoveTextureDictionary},
        {0x05A5, Do2dRectanglesCollideCommand}, {0x0656, LimitAngleCommand},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}
