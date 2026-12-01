#include "ScriptDrawing.h"
#include "ScriptVm.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// Executable comparison of the script text and sprite commands (docs/notes/script-drawing.ru.md):
// tools/prepare_script_drawing_oracle.py runs generated scripts through gta_sa.exe 1.0 US's
// CTheScripts::Process and CHud::DrawScriptText in Unicorn and records digests of
// IntroTextLines, IntroRectangles, the script's locals and the drawing calls after every frame.
// The byte layouts and the call text here match its own.
namespace {

using namespace sa::scm;

std::uint64_t Fnv(const std::string& data) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (unsigned char b : data) {
        h = (h ^ b) * 0x100000001B3ull;
    }
    return h;
}

template <typename T>
void Put(std::string& out, std::size_t at, T value) {
    std::memcpy(&out[at], &value, sizeof(T));
}

void PutColour(std::string& out, std::size_t at, sa::ui::Rgba c) {
    out[at] = static_cast<char>(c.r);
    out[at + 1] = static_cast<char>(c.g);
    out[at + 2] = static_cast<char>(c.b);
    out[at + 3] = static_cast<char>(c.a);
}

std::string Lines(const ScriptDrawing& d) {
    std::string out(0x44 * 96 + 2, '\0');
    for (int i = 0; i < 96; ++i) {
        const IntroTextLine& l = d.lines[i];
        const std::size_t b = static_cast<std::size_t>(0x44 * i);
        Put(out, b + 0x00, l.scaleX);
        Put(out, b + 0x04, l.scaleY);
        PutColour(out, b + 0x08, l.colour);
        Put<std::uint8_t>(out, b + 0x0C, l.justify);
        Put<std::uint8_t>(out, b + 0x0D, l.centre);
        Put<std::uint8_t>(out, b + 0x0E, l.background);
        Put<std::uint8_t>(out, b + 0x0F, l.backgroundOnlyText);
        Put(out, b + 0x10, l.wrapX);
        Put(out, b + 0x14, l.centreSize);
        PutColour(out, b + 0x18, l.backgroundColour);
        Put<std::uint8_t>(out, b + 0x1C, l.proportional);
        PutColour(out, b + 0x1D, l.dropColour);
        Put(out, b + 0x21, l.shadow);
        Put(out, b + 0x22, l.edge);
        Put<std::uint8_t>(out, b + 0x23, l.drawBeforeFade);
        Put<std::uint8_t>(out, b + 0x24, l.rightJustify);
        Put(out, b + 0x28, l.font);
        Put(out, b + 0x2C, l.x);
        Put(out, b + 0x30, l.y);
        std::memcpy(&out[b + 0x34], l.gxt.data(), 8);
        Put(out, b + 0x3C, l.number1);
        Put(out, b + 0x40, l.number2);
    }
    Put(out, 0x44 * 96, d.numberOfLines);
    return out;
}

std::string Rects(const ScriptDrawing& d) {
    std::string out(0x3C * 128 + 2, '\0');
    for (int i = 0; i < 128; ++i) {
        const IntroRectangle& r = d.rectangles[i];
        const std::size_t b = static_cast<std::size_t>(0x3C * i);
        Put(out, b + 0x00, r.type);
        Put<std::uint8_t>(out, b + 0x04, r.beforeFade);
        Put(out, b + 0x06, r.sprite);
        Put(out, b + 0x08, r.ax);
        Put(out, b + 0x0C, r.ay);
        Put(out, b + 0x10, r.bx);
        Put(out, b + 0x14, r.by);
        Put(out, b + 0x18, r.angle);
        PutColour(out, b + 0x1C, r.colour);
        std::memcpy(&out[b + 0x20], r.gxt1.data(), 10);
        std::memcpy(&out[b + 0x2A], r.gxt2.data(), 10);
        Put(out, b + 0x34, r.windowFlag);
        Put(out, b + 0x38, r.style);
    }
    Put(out, 0x3C * 128, d.numberOfRectangles);
    return out;
}

std::string Hex32(std::uint32_t v) {
    char b[12];
    std::snprintf(b, sizeof(b), "%08x", v);
    return b;
}
std::string F(float v) { return Hex32(std::bit_cast<std::uint32_t>(v)); }
std::string C(sa::ui::Rgba c) {
    return Hex32(static_cast<std::uint32_t>(c.r) | (static_cast<std::uint32_t>(c.g) << 8) |
                 (static_cast<std::uint32_t>(c.b) << 16) | (static_cast<std::uint32_t>(c.a) << 24));
}
std::string HexText(const std::string& s) {
    if (s.empty()) {
        return "-";
    }
    std::string out;
    for (unsigned char ch : s) {
        char b[4];
        std::snprintf(b, sizeof(b), "%02x", ch);
        out += b;
    }
    return out;
}

void Calls(const ScriptDrawing& d, const sa::ui::Screen& screen, bool beforeFade, std::vector<std::string>& out) {
    for (const ScriptDrawCall& c : d.SpriteAndRectangleCalls(beforeFade)) {
        const std::string rect = F(c.v[0]) + " " + F(c.v[1]) + " " + F(c.v[2]) + " " + F(c.v[3]);
        switch (c.type) {
        case 2:
            out.push_back("window " + rect + " " + HexText(c.gxt1) + " " + C(c.colour) + " " + std::to_string(c.style));
            break;
        case 3:
            out.push_back("rect " + rect + " " + C(c.colour));
            break;
        case 4:
            out.push_back("sprite " + std::to_string(c.sprite) + " " + rect + " " + C(c.colour));
            break;
        case 5: {
            std::string q = "quad " + std::to_string(c.sprite);
            for (float v : c.v) {
                q += " " + F(v);
            }
            out.push_back(q + " " + C(c.colour));
            break;
        }
        default:
            out.push_back("windowed-text");
            break;
        }
    }
    for (const ScriptTextCall& t : d.TextCalls(screen, beforeFade)) {
        out.push_back("scale " + F(t.scaleX) + " " + F(t.scaleY));
        out.push_back("colour " + C(t.colour));
        out.push_back("justify " + std::to_string(t.justify ? 1 : 0));
        out.push_back("orientation " + std::to_string(t.orientation));
        out.push_back("wrapx " + F(t.wrapX));
        out.push_back("centresize " + F(t.centreSize));
        out.push_back("background " + std::to_string(t.background ? 1 : 0) + " 0");
        out.push_back("bgcolour " + C(t.backgroundColour));
        out.push_back("proportional " + std::to_string(t.proportional ? 1 : 0));
        out.push_back("dropcolour " + C(t.dropColour));
        out.push_back(t.edge ? "edge " + std::to_string(t.edgeValue) : "shadow " + std::to_string(t.shadow));
        out.push_back("font " + std::to_string(t.font));
        out.push_back("get " + HexText(t.key));
        out.push_back("numbers " + Hex32(static_cast<std::uint32_t>(t.number1)) + " " +
                      Hex32(static_cast<std::uint32_t>(t.number2)));
        out.push_back("print " + F(t.x) + " " + F(t.y));
        out.push_back("edge 0");
    }
}

std::vector<std::uint8_t> Hex(const std::string& text) {
    std::vector<std::uint8_t> out(text.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::uint8_t>(std::stoul(text.substr(2 * i, 2), nullptr, 16));
    }
    return out;
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: script_drawing_comparison <fixture> [scenario frame]\n";
        return 2;
    }
    std::ifstream input(argv[1]);
    std::string line;
    std::uint32_t time = 0;
    std::unique_ptr<ScriptVm> vm;
    std::string log;
    sa::ui::Screen screen;
    int scenario = -1, frame = 0, scenarios = 0, frames = 0, mismatches = 0, calls = 0;
    bool failed = false;
    std::uint32_t origin = 0;
    while (std::getline(input, line)) {
        std::istringstream fields(line);
        std::string kind;
        fields >> kind;
        if (kind == "scenario") {
            std::string at, code;
            fields >> scenario >> screen.width >> screen.height >> at >> code;
            ScriptHost host;
            host.timeInMilliseconds = [&] { return time; };
            host.timeStep = [] { return 1.0f; };
            host.timeStepNonClipped = [] { return 1.0f; };
            host.log = [&](std::string_view text) { log += std::string(text) + '\n'; };
            vm = std::make_unique<ScriptVm>(host);
            vm->screen = screen;
            vm->drawing.Init();
            origin = static_cast<std::uint32_t>(std::stoul(at, nullptr, 16));
            const auto bytes = Hex(code);
            std::memcpy(&vm->scriptSpace[origin], bytes.data(), bytes.size());
            vm->StartNewScript(origin);
            time = 0;
            frame = 0;
            failed = false;
            ++scenarios;
        } else if (kind == "frame") {
            std::string lines, rects, locals, callDigest;
            int count = 0;
            fields >> time >> lines >> rects >> locals >> callDigest >> count;
            vm->Process();
            std::vector<std::string> made;
            Calls(vm->drawing, screen, true, made);
            Calls(vm->drawing, screen, false, made);
            std::string joined;
            for (std::size_t i = 0; i < made.size(); ++i) {
                joined += (i ? "\n" : "") + made[i];
            }
            const RunningScript* s = vm->activeScripts >= 0 ? &vm->scripts[vm->activeScripts] : nullptr;
            std::string localBytes(33, '\0');
            if (s) {
                std::memcpy(localBytes.data(), s->locals.data(), 32);
                localBytes[32] = s->condResult ? 1 : 0;
            }
            const bool sameLines = Fnv(Lines(vm->drawing)) == std::stoull(lines, nullptr, 16);
            const bool sameRects = Fnv(Rects(vm->drawing)) == std::stoull(rects, nullptr, 16);
            const bool sameLocals = Fnv(localBytes) == std::stoull(locals, nullptr, 16);
            const bool sameCalls = Fnv(joined) == std::stoull(callDigest, nullptr, 16);
            calls += count;
            ++frames;
            if (argc > 3 && std::atoi(argv[2]) == scenario && std::atoi(argv[3]) == frame) {
                std::ofstream(std::string(argv[1]) + ".port.calls", std::ios::binary) << joined;
                const std::string l = Lines(vm->drawing), r = Rects(vm->drawing);
                std::ofstream(std::string(argv[1]) + ".port.lines", std::ios::binary).write(l.data(), static_cast<std::streamsize>(l.size()));
                std::ofstream(std::string(argv[1]) + ".port.rects", std::ios::binary).write(r.data(), static_cast<std::streamsize>(r.size()));
            }
            if (!failed && !(sameLines && sameRects && sameLocals && sameCalls)) {
                failed = true;
                if (++mismatches <= 10) {
                    std::cerr << "scenario " << scenario << " frame " << frame << " differs:" << (sameLines ? "" : " lines")
                              << (sameRects ? "" : " rectangles") << (sameLocals ? "" : " locals")
                              << (sameCalls ? "" : " calls") << " (" << made.size() << " calls, the exe " << count << ")\n";
                    if (!log.empty()) {
                        std::cerr << log;
                    }
                }
            }
            log.clear();
            ++frame;
        }
    }
    std::cout << scenarios << " scenarios, " << frames << " frames, " << calls << " drawing calls, " << mismatches
              << " differ\n";
    return mismatches == 0 && scenarios > 0 ? 0 : 1;
}
