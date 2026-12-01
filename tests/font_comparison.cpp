// CFont against the gta_sa.exe 1.0 US instructions (tools/prepare_font_oracle.py): the same setter
// calls, string widths, line counts, text rectangles and the quads PrintString, PrintStringFromBottom
// and DrawFonts produce, bit for bit. Button symbols (CSprite2d::Draw 0x728350) are not ported: the
// fixture's X records are counted and must have no quad of the port in their place.
#include "Font.h"

#include <bit>
#include <cstdlib>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace sa::ui;

namespace {

int failures{};
unsigned record{};
std::string op;

unsigned reported{}, lastReported{~0u};

// Every mismatch counts; the first of each record is printed, for the first 40 records.
void Fail(const std::string& what) {
    ++failures;
    if (record != lastReported && reported++ < 40) {
        lastReported = record;
        std::cerr << "record " << record << " (" << op << "): " << what << "\n";
    }
}

std::vector<GxtChar> Unhex(const std::string& s) {
    std::vector<GxtChar> out;
    if (s != "-") {
        for (std::size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(static_cast<GxtChar>(std::stoi(s.substr(i, 2), nullptr, 16)));
    }
    out.push_back(0);
    return out;
}

Rgba Colour(std::uint32_t c) {
    return Rgba{static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(c >> 8), static_cast<std::uint8_t>(c >> 16),
                static_cast<std::uint8_t>(c >> 24)};
}

float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }

// fonts.dat with the fixture's two tFontData records (208 widths, space, unproportional).
std::string FontsDat(const std::string& hex) {
    const auto bytes = Unhex(hex);
    std::string out = "[TOTAL_FONTS]\n2\n";
    for (int font = 0; font < 2; ++font) {
        out += "[FONT_ID]\n" + std::to_string(font) + "\n[PROP]\n";
        for (int i = 0; i < 208; ++i) out += std::to_string(bytes[font * 210 + i]) + (i % 8 == 7 ? "\n" : " ");
        out += "[UNPROP]\n" + std::to_string(bytes[font * 210 + 209]) + "\n";
        out += "[REPLACEMENT_SPACE_CHAR]\n" + std::to_string(bytes[font * 210 + 208]) + "\n";
    }
    return out;
}

void Setter(Font& font, std::istringstream& in) {
    std::string name;
    in >> name;
    std::uint32_t a{}, b{};
    in >> a;
    in >> b;
    if (name == "scale") font.SetScale(F(a), F(b));
    else if (name == "style") font.SetFontStyle(static_cast<FontStyle>(a));
    else if (name == "colour") font.SetColor(Colour(a));
    else if (name == "fade") font.SetAlphaFade(F(a));
    else if (name == "wrapx") font.SetWrapx(F(a));
    else if (name == "centre") font.SetCentreSize(F(a));
    else if (name == "rightwrap") font.SetRightJustifyWrap(F(a));
    else if (name == "orientation") font.SetOrientation(static_cast<FontAlign>(a));
    else if (name == "justify") font.SetJustify(a != 0);
    else if (name == "proportional") font.SetProportional(a != 0);
    else if (name == "dropcolour") font.SetDropColor(Colour(a));
    else if (name == "drop") font.SetDropShadowPosition(static_cast<std::uint8_t>(a));
    else if (name == "edge") font.SetEdge(static_cast<std::uint8_t>(a));
    else if (name == "background") font.SetBackground(a != 0, b != 0);
    else if (name == "backcolour") font.SetBackgroundColor(Colour(a));
    else if (name == "slantref") font.SetSlantRefPoint(F(a), F(b));
    else if (name == "slant") font.SetSlant(F(a));
    else Fail("unknown setter " + name);
}

unsigned buttons{}, quads{};

// The quads the executable drew for one call against the port's draw list.
void Draws(std::istringstream& head, std::ifstream& file, const DrawList& list) {
    unsigned count{};
    head >> count;
    std::size_t next = 0;
    for (unsigned i = 0; i < count; ++i) {
        std::string line;
        std::getline(file >> std::ws, line);
        std::istringstream in(line);
        char tag{};
        in >> tag;
        if (tag == 'X') {
            ++buttons; // a button symbol: not ported, the port draws nothing in its place
            continue;
        }
        ++quads;
        int texture{};
        std::uint32_t w[13]{};
        in >> texture;
        for (auto& word : w) in >> word;
        if (texture == -1 && F(w[1]) > F(w[3])) std::swap(w[1], w[3]);
        if (next >= list.Primitives().size()) {
            Fail("missing quad " + std::to_string(i));
            continue;
        }
        const auto& p = list.Primitives()[next++];
        const auto& v = p.vertices;
        const auto c = p.colour();
        const std::uint32_t colour = c.r | (std::uint32_t(c.g) << 8) | (std::uint32_t(c.b) << 16) | (std::uint32_t(c.a) << 24);
        const std::uint32_t actual[13]{std::bit_cast<std::uint32_t>(v[0].x), std::bit_cast<std::uint32_t>(v[0].y),
                                       std::bit_cast<std::uint32_t>(v[2].x), std::bit_cast<std::uint32_t>(v[2].y), colour,
                                       std::bit_cast<std::uint32_t>(v[0].u), std::bit_cast<std::uint32_t>(v[0].v),
                                       std::bit_cast<std::uint32_t>(v[1].u), std::bit_cast<std::uint32_t>(v[1].v),
                                       std::bit_cast<std::uint32_t>(v[3].u), std::bit_cast<std::uint32_t>(v[3].v),
                                       std::bit_cast<std::uint32_t>(v[2].u), std::bit_cast<std::uint32_t>(v[2].v)};
        if (p.texture != texture) Fail("quad " + std::to_string(i) + " texture " + std::to_string(p.texture) + " expected " + std::to_string(texture));
        for (int k = 0; k < 13; ++k) {
            if (actual[k] != w[k]) {
                Fail("quad " + std::to_string(i) + " field " + std::to_string(k) + " expected " + std::to_string(w[k]) +
                     " actual " + std::to_string(actual[k]));
                break;
            }
        }
    }
    if (next != list.Primitives().size()) Fail("extra quads: " + std::to_string(list.Primitives().size() - next));
    if (const char* dump = std::getenv("SA_FONT_DUMP"); dump && std::to_string(record) == dump) {
        for (const auto& p : list.Primitives()) {
            std::cerr << "port " << p.texture << ' ' << p.vertices[0].x << ' ' << p.vertices[0].y << ' ' << p.vertices[0].u
                      << ' ' << p.vertices[0].v << "\n";
        }
    }
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cout << "SKIP: no font fixture (SA_FONT_EXE)\n";
        return 0;
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::cerr << "cannot open " << argv[1] << '\n';
        return 1;
    }
    Font font;
    unsigned cases{}, calls{};
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty()) continue;
        ++record;
        std::istringstream in(line);
        in >> op;
        if (std::getenv("SA_FONT_TRACE")) std::cerr << "trace " << record << ' ' << op << std::endl;
        if (op == "F") {
            unsigned id{};
            Screen screen;
            std::string data;
            in >> id >> screen.width >> screen.height >> data;
            font = Font{};
            font.Initialise(screen);
            if (!font.LoadFontValues(FontsDat(data))) Fail("fonts.dat");
            font.InitPerFrame();
            ++cases;
        } else if (op == "S") {
            Setter(font, in);
        } else {
            std::string hex, bar;
            in >> hex;
            const auto text = Unhex(hex);
            DrawList list;
            ++calls;
            if (op == "W") {
                unsigned full{};
                std::uint32_t width{};
                in >> full >> bar >> width;
                const float actual = font.GetStringWidth(text.data(), full != 0);
                if (std::bit_cast<std::uint32_t>(actual) != width) {
                    Fail("width " + std::to_string(actual) + " expected " + std::to_string(F(width)));
                }
            } else if (op == "N") {
                std::uint32_t x{}, y{};
                unsigned lines{};
                in >> x >> y >> bar >> lines;
                const auto actual = static_cast<std::uint16_t>(font.GetNumberLines(F(x), F(y), text.data()));
                if (actual != lines) Fail("lines " + std::to_string(actual) + " expected " + std::to_string(lines));
            } else if (op == "R") {
                std::uint32_t x{}, y{}, r[4]{};
                in >> x >> y >> bar >> r[0] >> r[1] >> r[2] >> r[3];
                Rect rect;
                font.GetTextRect(rect, F(x), F(y), text.data());
                const std::uint32_t actual[4]{std::bit_cast<std::uint32_t>(rect.x1), std::bit_cast<std::uint32_t>(rect.y1),
                                              std::bit_cast<std::uint32_t>(rect.x2), std::bit_cast<std::uint32_t>(rect.y2)};
                for (int k = 0; k < 4; ++k) {
                    if (actual[k] != r[k]) Fail("rect " + std::to_string(k) + " " + std::to_string(F(actual[k])) + " expected " + std::to_string(F(r[k])));
                }
            } else if (op == "P" || op == "B") {
                std::uint32_t x{}, y{};
                in >> x >> y >> bar;
                if (op == "P") font.PrintString(list, F(x), F(y), text.data());
                else font.PrintStringFromBottom(list, F(x), F(y), text.data());
            } else if (op == "D") {
                in >> bar;
                font.DrawFonts(list);
            } else {
                Fail("unknown record");
                break;
            }
            if (op != "W" && op != "N" && op != "R") Draws(in, file, list);
            else {
                unsigned count{};
                in >> count;
                if (count) Fail("a query drew");
            }
        }
    }
    if (cases != 1000) Fail("fixture cases " + std::to_string(cases));
    std::cout << cases << " fonts, " << calls << " calls, " << quads << " quads, " << buttons
              << " button symbols (not ported), " << failures << " failures\n";
    return failures ? 1 : 0;
}
