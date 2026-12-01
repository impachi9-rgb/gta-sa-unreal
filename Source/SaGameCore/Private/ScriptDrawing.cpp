// CTheScripts' script text and rectangles and their drawing (CHud::DrawScriptText 0x58C080,
// CTheScripts::DrawScriptSpritesAndRectangles 0x464980) from gta_sa.exe 1.0 US.
// docs/notes/script-drawing.ru.md.
#include "ScriptDrawing.h"

#include "Font.h"
#include "FrontendMenu.h"
#include "GxtText.h"
#include "Hud.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace sa::scm {

void ScriptDrawing::Init() {
    lines.fill({});
    rectangles.fill({});
    numberOfLines = 0;
    numberOfRectangles = 0;
}

// 0x46A088..0x46A1B9: each line to its defaults (number1/2 -1, key cleared, x/y 0), each
// rectangle's type and before-fade byte to 0 (its other fields stay), both counts to 0.
void ScriptDrawing::ClearFrame() {
    lines.fill({});
    for (IntroRectangle& r : rectangles) {
        r.type = 0;
        r.beforeFade = false;
    }
    numberOfLines = 0;
    numberOfRectangles = 0;
}

IntroTextLine& ScriptDrawing::Line() {
    if (numberOfLines < kTextLines) {
        return lines[numberOfLines];
    }
    ++overflowWrites;
    return scratchLine_;
}

IntroRectangle& ScriptDrawing::Rectangle() {
    if (numberOfRectangles < kRectangles) {
        return rectangles[numberOfRectangles];
    }
    ++overflowWrites;
    return scratchRectangle_;
}

void ScriptDrawing::NextLine() { ++numberOfLines; }
void ScriptDrawing::NextRectangle() { ++numberOfRectangles; }

void ScriptDrawing::LoadTextureDictionary(const std::string& name) {
    // CTxdStore::LoadTxd into the slot "script" (added when missing); the old dictionary of the
    // slot is replaced. The sprites keep what SetTexture gave them.
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    dictionary = lower;
}

bool ScriptDrawing::LoadSprite(std::int32_t slot, const std::string& name) {
    // 0x48409B: the label (15 bytes) lower-cased A..Z only, then CSprite2d::SetTexture from the
    // current dictionary, which is "script" (PushCurrentTxd / SetCurrentTxd).
    std::string lower = name;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + 0x20);
        }
    }
    const std::int32_t index = slot - 1;
    if (index < 0 || index >= kSprites) {
        return false;
    }
    sprites[index] = dictionary.empty() ? ScriptSprite{} : ScriptSprite{dictionary, lower};
    return true;
}

void ScriptDrawing::RemoveScriptTextureDictionary() {
    sprites.fill({});
    dictionary.clear();
}

void ScriptSpriteCorners(const ui::Screen& screen, float x, float y, float width, float height, IntroRectangle& r) {
    // x87 at PC=24 (each operation rounds to float): half sizes, screen scales, then
    // cornerA = (centre - half) * scale and cornerB = (half + centre) * scale.
    const float halfWidth = width * 0.5f;                                   // 0x858B8C
    const float halfHeight = height * 0.5f;
    const float scaleX = static_cast<float>(screen.width) * ui::Screen::kInv640; // 0x859520
    const float scaleY = static_cast<float>(screen.height) * ui::Screen::kInv448; // 0x859524
    r.ax = (x - halfWidth) * scaleX;
    r.ay = (y - halfHeight) * scaleY;
    r.bx = (halfWidth + x) * scaleX;
    r.by = (halfHeight + y) * scaleY;
}

void ScriptWindowCorners(const ui::Screen& screen, float x1, float y1, float x2, float y2, IntroRectangle& r) {
    const float scaleX = static_cast<float>(screen.width) * ui::Screen::kInv640;
    const float scaleY = static_cast<float>(screen.height) * ui::Screen::kInv448;
    r.ax = x1 * scaleX;
    r.ay = y1 * scaleY;
    r.bx = scaleX * x2;
    r.by = scaleY * y2;
}

float LimitAngle(float angle) {
    // The loops keep the value on the x87 stack; the stored result is the float.
    float a = angle;
    while (a < 0.0f) {
        a = a + 360.0f; // 0x859E2C
    }
    while (a > 360.0f) {
        a = a - 360.0f;
    }
    return a;
}

bool Do2dRectanglesCollide(float x1, float y1, float width1, float height1, float x2, float y2, float width2,
                           float height2) {
    // The halves are multiplied by the double 0.5 at 0x859060 (exact either way).
    const float h1 = height1 * 0.5f;
    const float h2 = height2 * 0.5f;
    const float w1 = width1 * 0.5f;
    const float w2 = width2 * 0.5f;
    const float top1 = y1 - h1;     // stored
    const float bottom2 = y2 + h2;  // stored
    const float left1 = x1 - w1;    // stored
    const float left2 = x2 - w2;    // stored
    const float right1 = x1 + w1;   // stored
    const float right2 = x2 + w2;   // stored
    // Each test clears the result only when its comparison is ordered and the wrong way round
    // (TEST AH,0x41 / TEST AH,5 on the FPU flags): a NaN keeps it set.
    bool collide = true;
    // 0x48F3F4: y2 - h2 against y1 + h1 straight from the stack.
    if (y2 - h2 > y1 + h1) {
        collide = false;
    }
    if (top1 > bottom2) {
        collide = false;
    }
    if (right1 < left2) {
        collide = false;
    }
    if (left1 > right2) {
        collide = false;
    }
    return collide;
}

std::vector<ScriptDrawCall> ScriptDrawing::SpriteAndRectangleCalls(bool beforeFade) const {
    std::vector<ScriptDrawCall> calls;
    for (const IntroRectangle& r : rectangles) {
        if (r.beforeFade != beforeFade || r.type < 1 || r.type > 5) {
            continue;
        }
        ScriptDrawCall call;
        call.type = r.type;
        call.sprite = r.sprite;
        call.colour = r.colour;
        call.style = static_cast<std::uint8_t>(r.style);
        call.gxt1.assign(r.gxt1.data(), strnlen(r.gxt1.data(), r.gxt1.size()));
        if (r.type != 5) {
            // CRect(left, bottom, right, top) as the cases build it on the stack.
            call.v = {r.ax, r.by, r.bx, r.ay, 0.0f, 0.0f, 0.0f, 0.0f};
            if (r.type == 2) {
                call.colour = {0, 0, 0, 0xBE}; // CRGBA(0, 0, 0, 190) at 0x464A21
            }
        } else {
            // 0x464A9A: the centre, the corner offsets turned by the angle (cos/sin of the float
            // angle; sin stored as a float), each product stored as a float.
            const float cx = (r.bx + r.ax) * 0.5f;
            const float cy = (r.by + r.ay) * 0.5f;
            const float dx = cx - r.ax;
            const float dy = cy - r.ay;
            const double c = std::cos(static_cast<double>(r.angle));
            const float s = static_cast<float>(std::sin(static_cast<double>(r.angle)));
            const float cdy = static_cast<float>(c * dy);
            const float sdx = s * dx;
            const float cdx = static_cast<float>(c * dx);
            const float sdy = s * dy;
            call.v = {-cdx + sdy + cx, -sdx - cdy + cy, sdy + cdx + cx, sdx - cdy + cy,
                      -cdx - sdy + cx, cdy - sdx + cy, cdx - sdy + cx, sdx + cdy + cy};
        }
        calls.push_back(call);
    }
    return calls;
}

std::vector<ScriptTextCall> ScriptDrawing::TextCalls(const ui::Screen& screen, bool beforeFade) const {
    // 0x58C0BB: the scales are FILD of the screen size times 1/640 or 1/448, then the field
    // (and 0.5 for the height); PrintString's position is the screen size minus the scale times
    // the distance from the far edge, 640 (0x85951C) and 448 (0x8652B0).
    std::vector<ScriptTextCall> calls;
    const float width = static_cast<float>(screen.width);
    const float height = static_cast<float>(screen.height);
    const float scaleX = width * ui::Screen::kInv640;
    const float scaleY = height * ui::Screen::kInv448;
    for (const IntroTextLine& line : lines) {
        if (line.gxt[0] == 0 || line.drawBeforeFade != beforeFade) {
            continue;
        }
        ScriptTextCall call;
        call.scaleX = scaleX * line.scaleX;
        call.scaleY = scaleY * line.scaleY * 0.5f;
        call.colour = line.colour;
        call.justify = line.justify;
        call.orientation = line.rightJustify ? 2 : line.centre ? 0 : 1;
        call.wrapX = scaleX * line.wrapX;
        call.centreSize = scaleX * line.centreSize;
        call.background = line.background;
        call.backgroundColour = line.backgroundColour;
        call.proportional = line.proportional;
        call.dropColour = line.dropColour;
        call.edge = line.edge != 0;
        call.edgeValue = line.edge;
        call.shadow = line.shadow;
        call.font = static_cast<std::uint8_t>(line.font);
        call.key.assign(line.gxt.data(), strnlen(line.gxt.data(), line.gxt.size()));
        call.number1 = line.number1;
        call.number2 = line.number2;
        call.x = width - scaleX * (640.0f - line.x);
        call.y = height - scaleY * (448.0f - line.y);
        calls.push_back(call);
    }
    return calls;
}

void DrawScriptText(ui::DrawList& list, ui::Font& font, const ui::Screen& screen, const ScriptDrawing& drawing,
                    bool beforeFade, const ScriptTextDraw& in) {
    const auto texture = [&](std::int16_t sprite) {
        return in.spriteTexture ? in.spriteTexture(sprite) : ui::kNoTexture;
    };
    for (const ScriptDrawCall& call : drawing.SpriteAndRectangleCalls(beforeFade)) {
        // CRect memory (left, field 1, right, field 3); CSprite2d::SetVertices puts uv (0, 0) at
        // (left, field 3), which is ui::Rect's (x1, y1).
        const ui::Rect rect{call.v[0], call.v[3], call.v[2], call.v[1]};
        switch (call.type) {
        case 2:
            if (in.text) {
                ui::DrawMenuWindow(list, font, *in.text, screen, rect, call.gxt1.c_str(), call.colour);
                font.RenderFontBuffer(list);
            }
            break;
        case 3:
            list.Rectangle(rect, call.colour);
            break;
        case 4:
            list.Sprite(texture(call.sprite), rect, call.colour);
            break;
        case 5:
            list.Quad(texture(call.sprite), call.v[0], call.v[1], call.v[2], call.v[3], call.v[4], call.v[5], call.v[6],
                      call.v[7], call.colour);
            break;
        default: // 1: DrawWindowedText, which no ported command adds
            break;
        }
    }
    for (const ScriptTextCall& line : drawing.TextCalls(screen, beforeFade)) {
        font.SetScale(line.scaleX, line.scaleY);
        font.SetColor(line.colour);
        font.SetJustify(line.justify);
        font.SetOrientation(line.orientation == 2 ? ui::FontAlign::Right
                                                  : line.orientation == 0 ? ui::FontAlign::Center : ui::FontAlign::Left);
        font.SetWrapx(line.wrapX);
        font.SetCentreSize(line.centreSize);
        font.SetBackground(line.background, false);
        font.SetBackgroundColor(line.backgroundColour);
        font.SetProportional(line.proportional);
        font.SetDropColor(line.dropColour);
        if (line.edge) {
            font.SetEdge(line.edgeValue);
        } else {
            font.SetDropShadowPosition(line.shadow);
        }
        font.SetFontStyle(static_cast<ui::FontStyle>(line.font));
        const ui::GxtChar* string = in.text ? in.text->Get(line.key.c_str()) : nullptr;
        const std::vector<ui::GxtChar> inserted =
            ui::InsertNumberInString(string, {line.number1, line.number2, -1, -1, -1, -1});
        std::array<std::uint8_t, 400> buffer{};
        std::copy_n(inserted.begin(), std::min<std::size_t>(inserted.size(), buffer.size() - 1), buffer.begin());
        if (in.insertControlKeys) {
            in.insertControlKeys(buffer);
        }
        font.PrintString(list, line.x, line.y, buffer.data());
        font.SetEdge(0);
    }
}

}
