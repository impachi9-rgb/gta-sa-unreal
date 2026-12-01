#pragma once

// What the scripts draw on the screen themselves: CTheScripts::IntroTextLines (0xA913E8, 96 of
// tScriptText, 0x44 bytes), IntroRectangles (0xA92D68, 128 of tScriptRectangle, 0x3C bytes)
// and ScriptSprites (0xA94B68, 128 CSprite2d of the "script" texture dictionary), the commands
// that fill them (DISPLAY_TEXT and the SET_TEXT_* styles, DRAW_SPRITE, DRAW_RECT,
// DRAW_SPRITE_WITH_ROTATION, DRAW_WINDOW, LOAD_SPRITE, LOAD_TEXTURE_DICTIONARY) and
// CHud::DrawScriptText (0x58C080) with CTheScripts::DrawScriptSpritesAndRectangles (0x464980),
// which draw them. The arcade games (DUALITY, GO GO SPACE MONKEY, LET'S GET READY TO BUMBLE)
// draw everything this way. docs/notes/script-drawing.ru.md.
#include "SaCoreExport.h"
#include "UiDraw.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sa::ui {
class Font;
class GxtText;
}

namespace sa::scm {

// tScriptText (0x44 bytes): the defaults CTheScripts::Process writes (0x46A0A0..0x46A185).
struct IntroTextLine {
    float scaleX{0.48f};                         // +0x00 (0x3EF5C28F)
    float scaleY{1.12f};                         // +0x04 (0x3F8F5C29)
    ui::Rgba colour{225, 225, 225, 255};         // +0x08
    bool justify{};                              // +0x0C SET_TEXT_JUSTIFY
    bool centre{};                               // +0x0D SET_TEXT_CENTRE
    bool background{};                           // +0x0E SET_TEXT_BACKGROUND
    bool backgroundOnlyText{};                   // +0x0F
    float wrapX{182.0f};                         // +0x10 SET_TEXT_WRAPX
    float centreSize{640.0f};                    // +0x14 SET_TEXT_CENTRE_SIZE
    ui::Rgba backgroundColour{128, 128, 128, 128}; // +0x18
    bool proportional{true};                     // +0x1C SET_TEXT_PROPORTIONAL
    ui::Rgba dropColour{0, 0, 0, 255};           // +0x1D
    std::uint8_t shadow{2};                      // +0x21 SET_TEXT_DROPSHADOW
    std::uint8_t edge{};                         // +0x22 SET_TEXT_EDGE
    bool drawBeforeFade{};                       // +0x23 SET_TEXT_DRAW_BEFORE_FADE
    bool rightJustify{};                         // +0x24 SET_TEXT_RIGHT_JUSTIFY
    std::int32_t font{1};                        // +0x28 SET_TEXT_FONT
    float x{}, y{};                              // +0x2C, +0x30
    std::array<char, 8> gxt{};                   // +0x34: the key, not the text
    std::int32_t number1{-1}, number2{-1};       // +0x3C, +0x40
};

// tScriptRectangle (0x3C bytes): the defaults of CTheScripts::Init (0x4691A2).
struct IntroRectangle {
    std::int32_t type{};             // +0x00: 0 none, 1 windowed text, 2 window, 3 rect, 4 sprite, 5 rotated sprite
    bool beforeFade{};               // +0x04 SET_SPRITES_DRAW_BEFORE_FADE
    std::int16_t sprite{-1};         // +0x06 ScriptSprites index
    float ax{}, ay{}, bx{}, by{};    // +0x08 cornerA, +0x10 cornerB (screen pixels)
    float angle{};                   // +0x18 radians
    ui::Rgba colour{255, 255, 255, 255}; // +0x1C
    std::array<char, 10> gxt1{};     // +0x20
    std::array<char, 10> gxt2{};     // +0x2A
    std::int32_t windowFlag{};       // +0x34
    std::int32_t style{3};           // +0x38
};

// One CSprite2d slot of the script: the texture CSprite2d::SetTexture found in the "script"
// dictionary when LOAD_SPRITE ran (its lower-case name), empty for none.
struct ScriptSprite {
    std::string dictionary;
    std::string name;
    bool Loaded() const { return !name.empty(); }
};

// One draw of DrawScriptSpritesAndRectangles: the CRect corners as the executable passes them
// (left = cornerA.x, field 1 = cornerB.y, right = cornerB.x, field 3 = cornerA.y), or for a
// rotated sprite the eight floats of CSprite2d::Draw(x1, y1, .. x4, y4, colour).
struct ScriptDrawCall {
    std::int32_t type{};
    std::int16_t sprite{-1};
    std::array<float, 8> v{};
    ui::Rgba colour{};
    std::string gxt1;
    std::uint8_t style{};
};

// One line of CHud::DrawScriptText: what it passes to CFont and where it prints.
struct ScriptTextCall {
    float scaleX{}, scaleY{};
    ui::Rgba colour{};
    bool justify{};
    std::uint8_t orientation{};      // CFont::SetOrientation: 0 centre, 1 left, 2 right
    float wrapX{}, centreSize{};
    bool background{};
    ui::Rgba backgroundColour{};
    bool proportional{};
    ui::Rgba dropColour{};
    bool edge{};                     // SetEdge(edgeValue) instead of SetDropShadowPosition(shadow)
    std::uint8_t edgeValue{}, shadow{};
    std::uint8_t font{};
    std::string key;                 // CText::Get's key: up to the first zero of the 8 bytes
    std::int32_t number1{}, number2{};
    float x{}, y{};
};

class SA_CORE_API ScriptDrawing {
public:
    static constexpr int kTextLines = 96;
    static constexpr int kRectangles = 128;
    static constexpr int kSprites = 128;

    // CTheScripts::Init (0x468D50): every line and rectangle back to its defaults.
    void Init();
    // CTheScripts::Process (0x46A07C..0x46A1B9), while UseTextCommands is not 0: the lines get
    // their defaults, the rectangles type 0 and draw-after-fade, both counts 0.
    void ClearFrame();

    // The line or rectangle the next command writes. The executable writes past the arrays when
    // a script adds more than 96 lines or 128 rectangles a frame; the port writes into a scratch
    // entry that is never drawn and counts the overflow.
    IntroTextLine& Line();
    IntroRectangle& Rectangle();
    void NextLine();
    void NextRectangle();

    // LOAD_TEXTURE_DICTIONARY (0x4840F2): models\txd\<name>.txd into the "script" slot.
    void LoadTextureDictionary(const std::string& name);
    // LOAD_SPRITE (0x484075): ScriptSprites[slot - 1] takes the lower-cased texture of the
    // "script" dictionary. False when the slot is outside the array (the exe writes there).
    bool LoadSprite(std::int32_t slot, const std::string& name);
    // CTheScripts::RemoveScriptTextureDictionary (0x465A40): every sprite deleted, the
    // dictionary removed.
    void RemoveScriptTextureDictionary();

    // CTheScripts::DrawScriptSpritesAndRectangles (0x464980): the rectangles of this pass in
    // array order; type 1 (DrawWindowedText) has no command in the port and is listed as is.
    std::vector<ScriptDrawCall> SpriteAndRectangleCalls(bool beforeFade) const;
    // CHud::DrawScriptText's lines of this pass (a key, the matching before-fade byte).
    std::vector<ScriptTextCall> TextCalls(const ui::Screen& screen, bool beforeFade) const;

    std::array<IntroTextLine, kTextLines> lines{};
    std::uint16_t numberOfLines{};               // NumberOfIntroTextLinesThisFrame 0xA44B68
    std::array<IntroRectangle, kRectangles> rectangles{};
    std::uint16_t numberOfRectangles{};          // NumberOfIntroRectanglesThisFrame 0xA44B5C
    std::array<ScriptSprite, kSprites> sprites{};
    std::string dictionary;                      // the "script" slot's dictionary, empty for none
    std::uint32_t overflowWrites{};

private:
    IntroTextLine scratchLine_{};
    IntroRectangle scratchRectangle_{};
};

// The executable's computations of the drawing commands, kept apart for the oracle.
// DRAW_SPRITE (0x483E80), DRAW_RECT (0x483F8F), DRAW_SPRITE_WITH_ROTATION (0x46E55E): the
// centre and size in 640x448 units to the two corners in pixels.
SA_CORE_API void ScriptSpriteCorners(const ui::Screen& screen, float x, float y, float width, float height,
                                     IntroRectangle& rectangle);
// DRAW_WINDOW (0x477017): the corners in 640x448 units to pixels.
SA_CORE_API void ScriptWindowCorners(const ui::Screen& screen, float x1, float y1, float x2, float y2,
                                     IntroRectangle& rectangle);
// LIMIT_ANGLE (0x4945D5): plus 360 while below 0, minus 360 while above 360.
SA_CORE_API float LimitAngle(float angle);
// DO_2D_RECTANGLES_COLLIDE (0x48F339): centres and sizes of two boxes.
SA_CORE_API bool Do2dRectanglesCollide(float x1, float y1, float width1, float height1, float x2, float y2,
                                       float width2, float height2);

// What CHud::DrawScriptText needs besides the lines.
struct ScriptTextDraw {
    const ui::GxtText* text{};
    // CMessages::InsertPlayerControlKeysInString (0x69E160); not applied when empty.
    std::function<void(std::array<std::uint8_t, 400>&)> insertControlKeys;
    // The texture id the draw list uses for ScriptSprites[index], kNoTexture for an empty slot.
    std::function<std::int32_t(std::int16_t)> spriteTexture;
};

// CHud::DrawScriptText(beforeFade) (0x58C080): DrawScriptSpritesAndRectangles, then every
// line with a key whose draw-before-fade flag matches.
SA_CORE_API void DrawScriptText(ui::DrawList& list, ui::Font& font, const ui::Screen& screen,
                                const ScriptDrawing& drawing, bool beforeFade, const ScriptTextDraw& inputs);

}
