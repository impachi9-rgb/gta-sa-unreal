#pragma once

#include "SaCoreExport.h"
#include "GxtText.h"
#include "UiDraw.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sa::ui {

enum class FontStyle : std::uint8_t { Gothic, Subtitles, Menu, Pricedown };
enum class FontAlign : std::uint8_t { Center, Left, Right };

// CFont from the gta_sa.exe 1.0 US code (0x7187C0..0x71A820), checked against the executable by
// tools/prepare_font_oracle.py. Strings are queued as in s_RenderFontBuffer (460 bytes) and turned
// into textured quads (CSprite2d::AddToBuffer) when the buffer is flushed: on a texture change, a
// full buffer or DrawFonts, the order the exe draws them in. The PS2/PC button symbols are laid
// out but not drawn (the HUD and menus ported here print none).
class SA_CORE_API Font {
public:
    // CFont::LoadFontValues (0x7187C0) from data/fonts.dat.
    bool LoadFontValues(std::string_view fontsDat, std::string* error = nullptr);

    // CFont::Initialise: details start with the screen width as wrap, centre size and slant
    // reference. SetScreen alone follows a window size change.
    void Initialise(const Screen& screen) {
        screen_ = screen;
        details_ = Details{};
        details_.slopeRefX = details_.wrapEnd = details_.centreX = screen.Width();
    }
    void SetScreen(const Screen& screen) { screen_ = screen; }
    // SilentPatch's TextRectPaddingScalingFixes: GetTextRect's 4-unit padding scaled to the
    // resolution (docs/notes/help-box.ru.md). Off is the executable (4 pixels).
    void SetSilentPatchPadding(bool on) { silentPatchPadding_ = on; }
    void SetLanguage(std::uint8_t language) { language_ = language; }
    void InitPerFrame(); // 0x719800

    void SetScale(float w, float h) { details_.scaleX = w; details_.scaleY = h; }
    void SetScaleForCurrentLanguage(float w, float h);
    void SetSlantRefPoint(float x, float y) { details_.slopeRefX = x; details_.slopeRefY = y; }
    void SetSlant(float value) { details_.slope = value; }
    void SetColor(Rgba colour);
    void SetFontStyle(FontStyle style);
    void SetWrapx(float value) { details_.wrapEnd = value; }
    void SetCentreSize(float value) { details_.centreX = value; }
    void SetRightJustifyWrap(float value) { details_.rightJustifyWrap = value; }
    void SetAlphaFade(float alpha) { details_.alphaFade = alpha; }
    void SetDropColor(Rgba colour);
    void SetDropShadowPosition(std::uint8_t value) { details_.edgeAmount = details_.edgeSpace = 0; details_.dropAmount = value; }
    void SetEdge(std::uint8_t value) { details_.dropAmount = 0; details_.edgeAmount = details_.edgeSpace = value; }
    void SetProportional(bool on) { details_.proportional = on; }
    void SetBackground(bool enable, bool includeWrap) { details_.background = enable; details_.backgroundOutline = includeWrap; }
    void SetBackgroundColor(Rgba colour) { details_.backgroundColour = colour; }
    void SetJustify(bool on) { details_.justify = on; }
    void SetOrientation(FontAlign align) {
        details_.centre = align == FontAlign::Center;
        details_.rightJustify = align == FontAlign::Right;
    }

    // CFont::GetTextRect (0x71A620): the background rectangle PrintString draws.
    void GetTextRect(Rect& rect, float x, float y, const GxtChar* text);
    // CFont::PrintString (0x71A700). The text background is drawn into `list` straight away.
    void PrintString(DrawList& list, float x, float y, const GxtChar* text);
    void PrintString(DrawList& list, float x, float y, const std::string& ascii);
    void PrintStringFromBottom(DrawList& list, float x, float y, const GxtChar* text);
    float GetStringWidth(const GxtChar* text, bool full) const; // 0x71A0E0 (no script text)
    std::int16_t GetNumberLines(float x, float y, const GxtChar* text);
    float GetHeight() const { const float y = details_.scaleY; return y * 32.0f * .5f + (y + y); }
    // CFont::RenderFontBuffer (0x719840): queued strings into quads.
    void RenderFontBuffer(DrawList& list);
    void DrawFonts(DrawList& list) { RenderFontBuffer(list); }

    const Rgba& Colour() const { return details_.colour; }
    float ScaleX() const { return details_.scaleX; }
    float ScaleY() const { return details_.scaleY; }

private:
    enum class TextureStyle : std::uint8_t { SubtitlesAndGothic, Pricedown, Menu };
    struct Details {
        Rgba colour{255, 255, 255, 0};
        float scaleX{1.0f}, scaleY{1.0f};
        float slope{};
        float slopeRefX{640.0f}, slopeRefY{};
        bool justify{}, centre{}, rightJustify{}, background{}, backgroundOutline{};
        bool proportional{true};
        bool shadow{};
        float alphaFade{255.0f};
        Rgba backgroundColour{128, 128, 128, 128};
        float wrapEnd{640.0f}, centreX{640.0f}, rightJustifyWrap{};
        std::uint8_t textureName{}; // 0 font2, 1 font1
        TextureStyle textureStyle{};
        std::uint8_t dropAmount{};
        Rgba dropColour{};
        std::uint8_t edgeAmount{}, edgeSpace{};
    };
    // CFontChar: one queued string's state.
    struct Queued {
        float width{}, height{};
        Rgba colour;
        float wrap{}, slope{}, slopeRefX{}, slopeRefY{};
        bool containImages{};
        TextureStyle style{};
        bool propOn{};
        std::uint8_t texture{};
        std::uint8_t outline{};
        float x{}, y{};
        std::vector<GxtChar> text;
    };

    // CFont::ProcessCurrentString (0x71A220): the line count; queues the lines when `list` is set.
    std::int16_t LayOut(DrawList* list, float x, float y, const GxtChar* text);
    // CFont::PrintString(x, y, start, end, gap) (0x719B40): one line and its shadow into the buffer.
    void QueueLine(DrawList& list, float x, float y, const GxtChar* start, const GxtChar* end, float gap);
    const GxtChar* ParseToken(const GxtChar* text, Rgba& colour, bool isBlip, GxtChar* tag);
    float GetCharacterSize(std::uint8_t letter) const;
    float PropValue(std::uint8_t font, std::uint8_t index) const;
    void DrawGlyph(DrawList& list, const Queued& line, float x, float y, std::uint8_t glyph) const; // 0x718A10

    Screen screen_;
    bool silentPatchPadding_{};
    std::uint8_t language_{};
    Details details_;
    // s_FontData: two tFontData records (208 proportional values, space value, unproportional
    // value) back to back, so out-of-range indices read on into the next record as in the exe.
    std::array<std::uint8_t, 2 * 210 + 46> fontData_{};
    std::vector<Queued> queue_;
    std::size_t bufferUsed_{};       // bytes the queue takes in s_RenderFontBuffer
    std::uint8_t currentTexture_{}; // RenderState.FontTexture
    bool newLine_{};
    std::uint8_t symbol_{};          // PS2Symbol
    bool renderContainImages_{};     // RenderState.ContainImages, read stale by PrintString
};

}
