// CFont of gta_sa.exe 1.0 US (0x7187C0..0x71A820), written from its instructions and checked
// against them by tools/prepare_font_oracle.py (tests/font_comparison.cpp).
#include "Font.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace sa::ui {

namespace {

// The integers at the start of a line, up to `count` (LoadFontValues' scanf).
int ReadInts(const std::string& line, int* out, int count) {
    std::istringstream stream(line);
    int read = 0;
    while (read < count && (stream >> out[read])) {
        ++read;
    }
    return read;
}

std::string FirstWord(const std::string& line) {
    std::istringstream stream(line);
    std::string word;
    stream >> word;
    return word;
}

// CFileLoader::LoadLine: control characters become spaces, leading blanks are skipped.
std::vector<std::string> Lines(std::string_view text) {
    std::vector<std::string> lines;
    std::string line;
    const auto flush = [&] {
        for (char& c : line) {
            if (static_cast<unsigned char>(c) < 32 || c == ',') {
                c = ' ';
            }
        }
        const auto first = line.find_first_not_of(' ');
        lines.push_back(first == std::string::npos ? std::string{} : line.substr(first));
        line.clear();
    };
    for (char c : text) {
        if (c == '\n') {
            flush();
        } else if (c != '\r') {
            line += c;
        }
    }
    if (!line.empty()) {
        flush();
    }
    return lines;
}

}

bool Font::LoadFontValues(std::string_view fontsDat, std::string* error) {
    fontData_.fill(0);
    const auto lines = Lines(fontsDat);
    std::size_t fontId = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::string attr = FirstWord(line);
        if (attr.empty()) {
            continue;
        }
        const auto next = [&]() -> const std::string& {
            static const std::string empty;
            return ++i < lines.size() ? lines[i] : empty;
        };
        if (attr == "[TOTAL_FONTS]") {
            next();
        } else if (attr == "[FONT_ID]") {
            int id = 0;
            if (ReadInts(next(), &id, 1) != 1 || id < 0 || id > 1) {
                if (error) *error = "fonts.dat: bad [FONT_ID]";
                return false;
            }
            fontId = static_cast<std::size_t>(id);
        } else if (attr == "[REPLACEMENT_SPACE_CHAR]") {
            int value = 0;
            ReadInts(next(), &value, 1);
            fontData_[fontId * 210 + 208] = static_cast<std::uint8_t>(value);
        } else if (attr == "[PROP]") {
            for (int row = 0; row < 26; ++row) {
                int v[8]{};
                if (ReadInts(next(), v, 8) != 8) {
                    if (error) *error = "fonts.dat: short [PROP] row";
                    return false;
                }
                for (int j = 0; j < 8; ++j) {
                    fontData_[fontId * 210 + static_cast<std::size_t>(row * 8 + j)] = static_cast<std::uint8_t>(v[j]);
                }
            }
        } else if (attr == "[UNPROP]") {
            int value = 0;
            ReadInts(next(), &value, 1);
            fontData_[fontId * 210 + 209] = static_cast<std::uint8_t>(value);
        }
    }
    return true;
}

void Font::InitPerFrame() {
    details_.edgeAmount = 0;
    details_.edgeSpace = 0;
    details_.dropAmount = 0;
    newLine_ = false;
    symbol_ = 0;
    currentTexture_ = 0;
    queue_.clear();
    bufferUsed_ = 0;
}

void Font::SetScaleForCurrentLanguage(float w, float h) {
    // FRENCH, GERMAN, ITALIAN, SPANISH
    if (language_ >= 1 && language_ <= 4) {
        SetScale(w * 0.8f, h);
    } else {
        SetScale(w, h);
    }
}

namespace {

// What a token letter does in CFont::ParseToken (0x718F00), read from its jump table on the
// letter minus '<' (0x3C..0x79): give the next drawn character a symbol (0xC71A54), recolour the
// text with a HUD colour, brighten it (~h~), or start a new line (0xC71A55). Letters are folded
// to upper case except 'l', the only lower-case-only one (black); 'L', 'E', 'F', 'I' and the
// signs between 'Z' and '`' do nothing.
struct TokenAction {
    enum Kind : std::uint8_t { None, Symbol, Colour, Brighten, NewLine } kind{None};
    std::uint8_t value{};
};

TokenAction TokenFor(GxtChar letter) {
    if (letter == 'l') {
        return {TokenAction::Colour, kHudBlack};
    }
    const GxtChar folded = letter >= 'a' && letter <= 'z' ? static_cast<GxtChar>(letter - ('a' - 'A')) : letter;
    switch (folded) {
    case '<': return {TokenAction::Symbol, 3};
    case '>': return {TokenAction::Symbol, 4};
    case 'A': return {TokenAction::Symbol, 11};
    case 'B': return {TokenAction::Colour, kHudDarkBlue};
    case 'C': return {TokenAction::Symbol, 14};
    case 'D': return {TokenAction::Symbol, 2};
    case 'G': return {TokenAction::Colour, kHudGreen};
    case 'H': return {TokenAction::Brighten, 0};
    case 'J': return {TokenAction::Symbol, 12};
    case 'K': return {TokenAction::Symbol, 9};
    case 'M': return {TokenAction::Symbol, 10};
    case 'N': return {TokenAction::NewLine, 0};
    case 'O': return {TokenAction::Symbol, 6};
    case 'P': return {TokenAction::Colour, kHudPurple};
    case 'Q': return {TokenAction::Symbol, 7};
    case 'R': return {TokenAction::Colour, kHudRed};
    case 'S': return {TokenAction::Colour, kHudLightGray};
    case 'T': return {TokenAction::Symbol, 8};
    case 'U': return {TokenAction::Symbol, 1};
    case 'V': return {TokenAction::Symbol, 13};
    case 'W': return {TokenAction::Colour, kHudLightGray};
    case 'X': return {TokenAction::Symbol, 5};
    case 'Y': return {TokenAction::Colour, kHudCream};
    default: return {};
    }
}

// ~h~ (0x718FA0): each channel times 1.5 (0x858CE8), at most 255, truncated by _ftol.
std::uint8_t Brighter(std::uint8_t channel) {
    const float scaled = static_cast<float>(channel) * 1.5f;
    return static_cast<std::uint8_t>(scaled < 255.0f ? scaled : 255.0f);
}

}

const GxtChar* Font::ParseToken(const GxtChar* text, Rgba& colour, bool isBlip, GxtChar* tag) {
    const GxtChar* letter = text + 1;
    const TokenAction action = TokenFor(*letter);
    switch (action.kind) {
    case TokenAction::Symbol:
        symbol_ = action.value;
        break;
    case TokenAction::NewLine:
        newLine_ = true;
        break;
    case TokenAction::Colour:
    case TokenAction::Brighten:
        // A blip keeps its colour; the letter still goes to tag.
        if (!isBlip) {
            colour = action.kind == TokenAction::Colour
                         ? HudRgba(static_cast<HudColour>(action.value), colour.a)
                         : Rgba{Brighter(colour.r), Brighter(colour.g), Brighter(colour.b), colour.a};
        }
        if (tag) {
            *tag = *letter;
        }
        break;
    case TokenAction::None:
        break;
    }
    // 0x719171: on to the closing '~' and past it. The exe does not stop at the terminator of an
    // unclosed token and reads past it; this stops there instead.
    const GxtChar* end = letter;
    while (*end && *end != '~') {
        ++end;
    }
    return *end ? end + 1 : end;
}

namespace {

// The layout constants of CFont (gta_sa.exe 1.0 US .rdata).
constexpr float kHalf = 0.5f;             // 0x858B8C
constexpr float kGlyphCells = 32.0f;      // 0x85950C: a glyph cell is 32 units wide, 32 high
constexpr float kRectPadding = 4.0f;      // 0x858B90: GetTextRect's margin
constexpr float kOutlineGrow = 1.0f;      // 0x858624: an outlined background grows by this
constexpr float kInv255 = 1.0f / 255.0f;  // 0x859A3C
constexpr float kOpaque = 255.0f;         // 0x859AAC
constexpr float kButtonAdvance = 17.0f;   // 0x85F100: a button symbol's advance, in scale y
// s_RenderFontBuffer (0xC716B0..0xC7187C): 460 bytes of 48-byte headers and NUL-terminated text,
// each record padded to four bytes. A string that would reach the end flushes the buffer first.
constexpr std::size_t kBufferBytes = 0xC7187C - 0xC716B0;
constexpr std::size_t kRecordHeader = 0x30;

// _ftol's low byte, as SetColor and SetDropColor store it.
std::uint8_t FadedAlpha(std::uint8_t alpha, float fade) {
    const float scaled = static_cast<float>(alpha) * fade * kInv255;
    if (!(scaled > -2147483648.0f && scaled < 2147483648.0f)) {
        return 0; // _ftol's integer indefinite, 0x80000000
    }
    return static_cast<std::uint8_t>(static_cast<std::int32_t>(scaled));
}

// The menu and pricedown halves of a font texture (0x7192C0). The pricedown letters are tried
// first; then the ranges both styles share, each moved by its own offset.
std::uint8_t SubFontGlyph(std::uint8_t letter, bool pricedown) {
    if (pricedown) {
        constexpr std::uint8_t kPricedown[][2]{{26, 154}, {8, 94}, {9, 95}, {4, 93}, {7, 206}, {14, 207}, {1, 208}};
        for (const auto& pair : kPricedown) {
            if (letter == pair[0]) return pair[1];
        }
    }
    constexpr std::uint8_t kSingles[][2]{{143, 205}, {31, 91}, {6, 10}, {62, 32}};
    for (const auto& pair : kSingles) {
        if (letter == pair[0]) return pair[1];
    }
    struct Range {
        std::uint8_t first, last, shift;
    };
    constexpr Range kRanges[]{{16, 25, 128}, {33, 58, 122}, {65, 90, 90}, {96, 118, 85}, {119, 140, 62}};
    for (const Range& range : kRanges) {
        if (letter >= range.first && letter <= range.last) return static_cast<std::uint8_t>(letter + range.shift);
    }
    return letter == 141 || letter == 142 ? std::uint8_t{204} : letter;
}

// The glyph a character (already minus 0x20) draws with in a texture style: the subtitles and
// gothic half has no glyph past 155 and draws 145 as 64 (0x719650).
std::uint8_t StyleGlyph(std::uint8_t letter, std::uint8_t style) {
    if (style != 0) return SubFontGlyph(letter, style == 1);
    if (letter == 145) return 64;
    return letter > 155 ? std::uint8_t{0} : letter;
}

// How far a font texture's glyph table advances: one of 208 proportional widths, or the
// unproportional width at 209.
std::uint8_t GlyphWidth(const std::array<std::uint8_t, 2 * 210 + 46>& data, std::uint8_t texture, std::uint8_t glyph,
                        bool proportional) {
    return data[texture * 210u + (proportional ? glyph : 209u)];
}

}

void Font::SetColor(Rgba colour) {
    details_.colour = colour;
    if (details_.alphaFade < kOpaque) {
        details_.colour.a = FadedAlpha(colour.a, details_.alphaFade);
    }
}

void Font::SetDropColor(Rgba colour) {
    details_.dropColour = colour;
    // 0x719540: the fade scales the text colour's alpha, not the drop colour's own.
    if (details_.alphaFade < kOpaque) {
        details_.dropColour.a = FadedAlpha(details_.colour.a, details_.alphaFade);
    }
}

void Font::SetFontStyle(FontStyle style) {
    // 0x719490: menu and pricedown share the second half of a texture; the others use the
    // texture of their own number with the plain half.
    switch (style) {
    case FontStyle::Menu:
        details_.textureName = 0;
        details_.textureStyle = TextureStyle::Menu;
        return;
    case FontStyle::Pricedown:
        details_.textureName = 1;
        details_.textureStyle = TextureStyle::Pricedown;
        return;
    default:
        details_.textureName = static_cast<std::uint8_t>(style);
        details_.textureStyle = TextureStyle::SubtitlesAndGothic;
        return;
    }
}

float Font::PropValue(std::uint8_t font, std::uint8_t index) const {
    const std::size_t at = font * 210u + index;
    return at < fontData_.size() ? static_cast<float>(fontData_[at]) : 0.0f;
}

float Font::GetCharacterSize(std::uint8_t letter) const {
    // 0x719750: '?' measures as the space; the edge adds its signed byte to the width.
    const std::uint8_t glyph = StyleGlyph(letter == '?' ? std::uint8_t{0} : letter,
                                          static_cast<std::uint8_t>(details_.textureStyle));
    const std::int32_t width = GlyphWidth(fontData_, details_.textureName, glyph, details_.proportional);
    return static_cast<float>(width + static_cast<std::int8_t>(details_.edgeAmount)) * details_.scaleX;
}

float Font::GetStringWidth(const GxtChar* text, bool full) const {
    // 0x71A0E0 measures a copy of at most 399 characters (with the controller keys inserted,
    // which the port's strings never ask for). Without `full` it stops at the first space or at a
    // token that follows a letter or another token.
    std::size_t length = 0;
    while (length < 399 && text[length]) ++length;
    const GxtChar* p = text;
    const GxtChar* const end = text + length;
    float width = 0.0f;
    bool afterToken = false, afterLetter = false;
    while (p < end) {
        const GxtChar c = *p;
        if (c == ' ' && !full) break;
        if (c != '~') {
            if (!full && c == ' ' && afterToken) break;
            width = GetCharacterSize(static_cast<std::uint8_t>(c - 0x20)) + width;
            afterLetter = true;
            ++p;
            continue;
        }
        if (!full && (afterToken || afterLetter)) break;
        // Over the token to its closing '~'. The executable reads on past the copy's end when a
        // token is not closed; this stops at the end instead.
        do {
            ++p;
        } while (p < end && *p != '~');
        if (p == end) break;
        ++p;
        if (afterLetter || (p < end && *p == '~')) afterToken = true;
    }
    return width;
}

std::int16_t Font::GetNumberLines(float x, float y, const GxtChar* text) {
    return LayOut(nullptr, x, y, text);
}

void Font::GetTextRect(Rect& rect, float x, float y, const GxtChar* text) {
    // 0x71A620. The rectangle is (left, top on screen, right, bottom on screen) in y-down units;
    // the executable keeps the line count in a byte. SilentPatch's TextRectPaddingScalingFixes
    // scales five of the six paddings (0x71A653, 0x71A66B, 0x71A69D, 0x71A6AB on x, 0x71A6BF,
    // 0x71A6EC on y) by RsGlobal.MaximumWidth / 640 or MaximumHeight / 448; the left edge of
    // right-justified text (0x71A68B) keeps 4.
    const std::uint8_t lines = static_cast<std::uint8_t>(LayOut(nullptr, x, y, text));
    float marginX = kRectPadding, marginY = kRectPadding;
    if (silentPatchPadding_) {
        marginX = kRectPadding * (static_cast<float>(screen_.width) * Screen::kInv640);
        marginY = kRectPadding * (static_cast<float>(screen_.height) * Screen::kInv448);
    }
    float left = 0.0f, right = 0.0f;
    if (details_.centre) {
        const float half = details_.centreX * kHalf + marginX;
        left = x - half;
        right = half + x;
    } else if (details_.rightJustify) {
        left = details_.rightJustifyWrap - kRectPadding;
        right = x + marginX;
    } else {
        left = x - marginX;
        right = details_.wrapEnd + marginX;
    }
    rect.x1 = left;
    rect.x2 = right;
    rect.y1 = y - marginY;
    rect.y2 = GetHeight() * static_cast<float>(lines) + y + marginY;
}

void Font::PrintString(DrawList& list, float x, float y, const std::string& ascii) {
    const auto text = AsciiToGxt(ascii);
    PrintString(list, x, y, text.data());
}

void Font::PrintString(DrawList& list, float x, float y, const GxtChar* text) {
    // 0x71A700: '*' starts a string that is not printed.
    if (text[0] == '*' || text[0] == '\0') return;
    if (details_.background) {
        Rect box;
        GetTextRect(box, x, y, text);
        if (details_.backgroundOutline) {
            // CMenuManager::DrawWindow without a title over the grown rectangle: its window
            // is the same flat rectangle.
            box = {box.x1 - kOutlineGrow, box.y1 - kOutlineGrow, box.x2 + kOutlineGrow, box.y2 + kOutlineGrow};
        }
        list.Rectangle(box, details_.backgroundColour);
        details_.background = false;
    }
    LayOut(&list, x, y, text);
}

void Font::PrintStringFromBottom(DrawList& list, float x, float y, const GxtChar* text) {
    // 0x71A820: up by the height of all lines, and by the slant at x.
    const std::int16_t lines = LayOut(nullptr, x, y, text);
    float top = y - GetHeight() * static_cast<float>(lines);
    if (details_.slope != 0.0f) {
        top = top - ((details_.slopeRefX - x) * details_.slope + details_.slopeRefY);
    }
    PrintString(list, x, top, text);
}

std::int16_t Font::LayOut(DrawList* list, float x, float y, const GxtChar* text) {
    // CFont::ProcessCurrentString (0x71A220): words are added to a line until the next one
    // would pass the wrap limit; each finished line is queued (when `list` is given). A colour
    // token that was in force when a line broke is written again at the start of the next.
    const Rgba startColour = details_.colour;
    const bool fromLeft = !details_.centre && !details_.rightJustify;
    // The width a line may reach (the exe reads it per word; nothing in the loop changes it).
    float limit = details_.wrapEnd;
    if (details_.centre) limit = details_.centreX;
    else if (details_.rightJustify) limit = x - details_.rightJustifyWrap;
    std::array<GxtChar, 256> carried{};  // the next line with its colour token in front (acStack_100)
    const GxtChar* lineStart = text;
    const GxtChar* p = text;
    float lineY = y;
    float width = fromLeft ? x : 0.0f;  // where the line has reached; from x when left-aligned
    float widthAtLastSpace = 0.0f;
    std::int16_t spaces = 0, lines = 0;
    bool firstWord = true;
    GxtChar colourTag = 0;
    const auto queueLine = [&](float lineX, const GxtChar* end, float gap) {
        ++lines;
        if (list) QueueLine(*list, lineX, lineY, lineStart, end, gap);
    };
    Rgba ignoredColour{};  // a token here only sets the symbol, ~n~ and the tag to carry
    while (*p) {
        symbol_ = 0;
        const float reached = GetStringWidth(p, false) + width;  // the next word, its token included
        if (*p == '~') p = ParseToken(p, ignoredColour, true, &colourTag);
        if ((limit < reached && !firstWord) || newLine_) {
            // The line ends before this word (or at ~n~): a symbol token goes to the next line.
            if (symbol_) p -= 3;
            const GxtChar* lineEnd = newLine_ ? p - 3 : p;
            float gap = 0.0f, lineX = x;
            if (details_.centre) {
                lineX = x - width * kHalf;
            } else {
                if (details_.justify) {
                    // no guard: a justified line without a space divides by zero in the exe too
                    gap = (details_.wrapEnd - widthAtLastSpace) / static_cast<float>(spaces);
                }
                if (details_.rightJustify) lineX = x - (width - GetCharacterSize(0));
            }
            queueLine(lineX, lineEnd, gap);
            lineStart = p;
            if (colourTag) {
                // sprintf "~%c~" then strcat the rest into the same 256-byte stack buffer, which
                // the rest may already lie in: its terminator, written first, then ends the copy
                // when the rest starts at the fourth byte (the line after a carried tag and a
                // symbol), and the text after it is dropped, as in the executable. The exe writes
                // past the buffer's end for a longer rest; this stops at 255 characters.
                carried[0] = '~';
                carried[1] = colourTag;
                carried[2] = '~';
                carried[3] = 0;
                std::size_t at = 3;
                for (const GxtChar* q = p; *q && at + 1 < carried.size(); ++q) carried[at++] = *q;
                carried[at] = 0;
                lineStart = carried.data();
                colourTag = 0;
            }
            newLine_ = false;
            lineY = GetHeight() + lineY;
            width = fromLeft ? x : 0.0f;
            spaces = 0;
            widthAtLastSpace = 0.0f;
            firstWord = true;
            p = lineStart;
        } else {
            while (*p != ' ' && *p != '\0' && *p != '~') ++p;  // CFont::GetNextSpace (0x718ED0)
            width = reached;
            if (*p == '\0') {
                const float lineX = details_.centre ? x - reached * kHalf : details_.rightJustify ? x - reached : x;
                queueLine(lineX, p, 0.0f);
            } else {
                if (!firstWord) ++spaces;
                if (*p != '~') {
                    ++p;
                    width = GetCharacterSize(0) + width;
                }
                widthAtLastSpace = width;
                firstWord = false;
            }
        }
        symbol_ = 0;
    }
    if (list) SetColor(startColour);
    return lines;
}

void Font::QueueLine(DrawList& list, float x, float y, const GxtChar* start, const GxtChar* end, float gap) {
    // CFont::PrintString(x, y, start, end, gap) (0x719B40): the outline or drop shadow first, as
    // copies of the line in the drop colour, then the line itself into s_RenderFontBuffer.
    if (currentTexture_ != details_.textureName) {
        RenderFontBuffer(list);
        currentTexture_ = details_.textureName;
    }
    const Rgba ownColour = details_.colour;
    const std::uint8_t drop = details_.dropAmount, edge = details_.edgeAmount;
    if (drop != 0 || edge != 0) {
        const std::uint8_t offset = drop != 0 ? drop : edge;
        details_.shadow = true;
        details_.colour = details_.dropColour;
        if (drop != 0) details_.dropAmount = 0;
        else details_.edgeAmount = 0;
        // The offset in screen units, rounded per step as the x87 does at 24 bits.
        const float dx = static_cast<float>(screen_.width) * Screen::kInv640 * static_cast<float>(offset);
        const float dy = static_cast<float>(screen_.height) * Screen::kInv448 * static_cast<float>(offset);
        if (details_.slope != 0.0f) {
            details_.slopeRefX = dx + details_.slopeRefX;
            details_.slopeRefY = dy + details_.slopeRefY;
        }
        if (drop != 0) {
            QueueLine(list, dx + x, dy + y, start, end, gap);
        } else {
            // Eight copies around the line: the corners, then left and right, then below and above.
            const float copies[8][2]{{dx + x, y - dy}, {x - dx, y - dy}, {dx + x, dy + y}, {x - dx, dy + y},
                                     {dx + x, y},      {x - dx, y},      {x, dy + y},      {x, y - dy}};
            for (const auto& at : copies) QueueLine(list, at[0], at[1], start, end, gap);
        }
        details_.colour = ownColour;
        details_.dropAmount = drop;
        details_.edgeAmount = edge;
        details_.shadow = false;
    }

    const std::size_t length = static_cast<std::size_t>(end - start);
    if (bufferUsed_ + length >= kBufferBytes) {
        RenderFontBuffer(list);
    }
    Queued record;
    record.x = x;
    record.y = y;
    record.width = details_.scaleX;
    record.height = details_.scaleY;
    record.colour = details_.colour;
    record.wrap = gap;
    record.slope = details_.slope;
    record.slopeRefX = details_.slopeRefX;
    record.slopeRefY = details_.slopeRefY;
    record.style = details_.textureStyle;
    record.propOn = details_.proportional;
    record.texture = details_.textureName;
    record.containImages = details_.shadow;
    record.outline = details_.edgeSpace;
    // The text is copied as it is; a colour token in it recolours the font (its alpha stays) unless
    // this is a shadow copy or the token is a symbol. ParseToken reads RenderState.ContainImages,
    // left over from the last string drawn.
    for (const GxtChar* p = start; p < end;) {
        if (*p != '~') {
            record.text.push_back(*p++);
            continue;
        }
        Rgba token = details_.colour;
        const GxtChar* after = ParseToken(p, token, renderContainImages_, nullptr);
        if (!details_.shadow && symbol_ == 0) {
            details_.colour = {token.r, token.g, token.b, details_.colour.a};
        }
        symbol_ = 0;
        record.text.insert(record.text.end(), p, after);
        p = after;
    }
    record.text.push_back(0);
    bufferUsed_ += (kRecordHeader + record.text.size() + 3) & ~std::size_t{3};
    queue_.push_back(std::move(record));
}

void Font::DrawGlyph(DrawList& list, const Queued& line, float x, float y, std::uint8_t glyph) const {
    // CFont::PrintChar (0x718A10) for the two font textures.
    if (!(y >= 0.0f && y <= static_cast<float>(screen_.height) && x >= 0.0f && x <= static_cast<float>(screen_.width))) {
        return;
    }
    if (symbol_) {
        return; // a button symbol (CSprite2d::Draw of ButtonSprite[symbol]): not ported
    }
    if (glyph == 0 || glyph == '?') {
        return; // the space and '?' draw nothing
    }
    if (line.style == TextureStyle::Pricedown && glyph == 0xD0) {
        glyph = 0; // pricedown's 0xD0 draws the cell of glyph 0
    }
    const float u = static_cast<float>(glyph & 15) * 0.0625f;  // 0x858620
    const float v = static_cast<float>(glyph >> 4) * 0.078125f;  // 0x872928 (a double)
    const float uRight = (u + 0.0625f) - 0.001f;               // 0x858CDC
    const float vBottom = v + 0.078125f;                       // 0x8652C8
    const std::int32_t texture = line.texture == 0 ? kFont2 : kFont1;
    const float right = line.width * kGlyphCells + x;
    const float tall = line.height * 40.0f * kHalf;            // 0x858A10
    if (line.slope != 0.0f) {
        const Rect rect{x, y + 0.015f, right, tall + y + 0.015f};  // 0x859F00
        list.Sprite(texture, rect, line.colour, u, v + 0.00055f, uRight, v + 0.0121f, u, vBottom - 0.009f, uRight,
                    (vBottom - 0.0021f) + 0.01f);
        return;
    }
    const float vTop = v + 0.0021f;  // 0x872920
    if (glyph < 0xC0) {
        const Rect rect{x, y, right, tall + y};
        const float vLow = vBottom - 0.0021f;
        list.Sprite(texture, rect, line.colour, u, vTop, uRight, vTop, u, vLow, uRight, vLow);
    } else {
        const Rect rect{x, y, right, line.height * kGlyphCells * kHalf + y};
        list.Sprite(texture, rect, line.colour, u, vTop, uRight, vTop, u, vBottom - 0.016f, uRight, vBottom - 0.015f);
    }
}

void Font::RenderFontBuffer(DrawList& list) {
    // 0x719840: every queued line character by character, its tokens recolouring the rest of
    // the line (a shadow copy keeps the drop colour).
    bool firstLine = true;
    for (Queued& line : queue_) {
        renderContainImages_ = line.containImages;
        float x = line.x, y = line.y;
        Rgba colour = line.colour;
        const GxtChar* p = line.text.data();
        // The exe tests for a line's end at the top of its loop, but a line after the first is
        // loaded inside the loop and its first character read before that test: an empty one
        // (the line before a leading ~n~) draws its terminator, glyph 0xE0 in the menu and
        // pricedown halves.
        bool readOnce = !firstLine;
        firstLine = false;
        while (*p || readOnce) {
            readOnce = false;
            symbol_ = 0;
            while (*p == '~' && symbol_ == 0) {
                p = ParseToken(p, colour, line.containImages, nullptr);
                if (!line.containImages) line.colour = colour;
            }
            const std::uint8_t glyph = StyleGlyph(static_cast<std::uint8_t>(*p - 0x20), static_cast<std::uint8_t>(line.style));
            if (line.slope != 0.0f) {
                y = (line.slopeRefX - x) * line.slope + line.slopeRefY;
            }
            if (symbol_ == 0 || !line.containImages) {
                DrawGlyph(list, line, x, y, glyph);
            }
            float advance = 0.0f;
            if (symbol_ != 0) {
                advance = line.height * kButtonAdvance + static_cast<float>(static_cast<std::int8_t>(line.outline));
            } else {
                const std::uint8_t width = GlyphWidth(fontData_, line.texture, glyph == '?' ? std::uint8_t{0} : glyph, line.propOn);
                advance = static_cast<float>(width + static_cast<std::int8_t>(line.outline)) * line.width;
            }
            x = advance + x;
            if (glyph == 0) x = line.wrap + x;
            // A symbol is drawn in front of the character after its token, which is then read again.
            if (symbol_ == 0 && *p) ++p;
        }
    }
    queue_.clear();
    bufferUsed_ = 0;
    symbol_ = 0;
}

}
