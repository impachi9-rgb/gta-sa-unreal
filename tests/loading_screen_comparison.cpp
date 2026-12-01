// The loading screens (LoadingScreen.h): CLoadingScreen::Init with LoadSplashes, the title's fade
// in and out and 141 NewChunkLoaded calls, frame by frame, compared with
// tools/prepare_loading_screen_oracle.py. Without a fixture only the behaviour checks run.
#include "LoadingScreen.h"
#include "Weather.h"

#include <bit>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {
unsigned failures{}, checks{};
std::string where;
std::map<std::string, unsigned> byText;
void Check(bool condition, const char* text) {
    ++checks;
    if (!condition) ++byText[text];
    if (!condition && failures++ < 30) std::cerr << where << ": " << text << '\n';
}
std::uint32_t B(float f) { return std::bit_cast<std::uint32_t>(f); }

std::string Name(std::int32_t splash) {
    return splash == -2 ? "title_pc_US" : splash < 0 ? "-" : "loadsc" + std::to_string(splash);
}

struct Reader {
    std::ifstream file;
    std::size_t line{};
    bool Next(std::istringstream& in, std::string& tag) {
        std::string text;
        if (!std::getline(file, text)) return false;
        ++line;
        in = std::istringstream(text);
        in >> tag;
        return true;
    }
};

// Compares the frames the port drew with the f / d / b lines that follow.
void CompareFrames(Reader& r, const std::vector<sa::LoadingScreenFrame>& frames, const sa::ui::Screen& screen) {
    const std::array<std::int32_t, 7> slots{0, 1, 2, 3, 4, 5, 6};
    for (const sa::LoadingScreenFrame& f : frames) {
        std::istringstream in;
        std::string tag;
        if (!r.Next(in, tag) || tag != "f") {
            Check(false, "frame count");
            return;
        }
        where = "line " + std::to_string(r.line);
        int cur, fading, legal, fadeIn, fadeOut, ready, alpha, draws, bar;
        std::uint32_t percent;
        long long tune;
        in >> cur >> fading >> legal >> fadeIn >> fadeOut >> ready >> alpha >> percent >> tune >> draws >> bar;
        Check(cur == f.splash, "splash");
        Check(fading == int(f.fading) && fadeIn == int(f.fadeInFromBlack) && fadeOut == int(f.fadeOutToBlack), "fade flags");
        Check(legal == int(f.legalScreen) && ready == int(f.readyToDelete), "legal / delete flags");
        Check(alpha == f.fadeAlpha, "fade alpha");
        Check(percent == B(f.percentLoaded), "percent");
        Check(tune == (f.loadingTuneVolume < 0.0f ? -1LL : static_cast<long long>(B(f.loadingTuneVolume))), "tune");
        sa::ui::DrawList list;
        sa::DrawLoadingScreenFrame(f, screen, slots, list);
        const auto& prims = list.Primitives();
        const bool barDrawn = sa::LoadingBarCalled(f) && sa::LoadingBarDrawn(f);
        const std::size_t splashPrims = barDrawn ? static_cast<std::size_t>(draws) : prims.size();
        Check(splashPrims <= prims.size(), "draw count");
        if (!barDrawn) Check(prims.size() == static_cast<std::size_t>(draws), "draw count");
        for (int n = 0; n < draws; ++n) {
            r.Next(in, tag);
            std::string kind;
            int slot;
            std::uint32_t left, bottom, right, top;
            int cr, cg, cb, ca;
            in >> kind >> slot >> left >> bottom >> right >> top >> cr >> cg >> cb >> ca;
            if (static_cast<std::size_t>(n) >= prims.size()) continue;
            const auto& p = prims[static_cast<std::size_t>(n)];
            const std::int32_t expectedTexture = kind == "R" || slot < 0 || slot > 6 ? -1 : slot;
            Check(p.texture == expectedTexture, "sprite");
            Check(B(p.vertices[0].x) == left && B(p.vertices[0].y) == top && B(p.vertices[2].x) == right &&
                      B(p.vertices[2].y) == bottom, "rect");
            const auto& c = p.vertices[0].colour;
            Check(c.r == cr && c.g == cg && c.b == cb && c.a == ca, "colour");
        }
        Check((bar >= 0) == sa::LoadingBarCalled(f), "bar called");
        bool drawn = false;
        for (int n = 0; n < (bar < 0 ? 0 : bar); ++n) {
            r.Next(in, tag);
            std::string kind;
            in >> kind;
            if (kind == "C") {
                int index;
                in >> index;
                Check(index == 4, "bar colour HUD_COLOUR_LIGHT_GRAY");
                continue;
            }
            drawn = true;
            std::uint32_t x, y, progress;
            int w, h, addition, pct, border;
            in >> x >> y >> w >> h >> progress >> addition >> pct >> border;
            const sa::LoadingBarGeometry g = sa::LoadingBar(screen);
            Check(x == B(g.x) && y == B(g.y) && w == g.width && h == g.height, "bar geometry");
            Check(progress == B(f.percentLoaded) && addition == 0 && pct == 0 && border == 1, "bar arguments");
        }
        Check(drawn == barDrawn, "bar drawn");
    }
}

void Behaviour() {
    where = "behaviour";
    sa::LoadingScreen screen;
    sa::CrtRandom random;
    screen.Init(true, false, 1234u, random, 10000u);
    Check(screen.Active() && screen.Splashes()[0] == -2, "init: the title first");
    std::vector<sa::LoadingScreenFrame> frames;
    screen.DoPCTitleFadeIn(10000u, frames);
    Check(frames.size() == 51 && frames.back().fadeAlpha == 255, "title fade in: 51 frames");
    frames.clear();
    screen.DoPCTitleFadeOut(20000u, frames);
    Check(frames.size() == 250, "title fade out: 250 frames");
    frames.clear();
    // A load as fast as possible: the first chunk changes the screen (the menu took over 5.5 s),
    // the rest redraw it, the 141st fades it to black.
    for (int i = 0; i < 141; ++i) screen.Chunk(20000u, frames);
    Check(!screen.Active(), "the screens end at chunk 140");
    Check(frames.size() == 71 + 139 + 71, "frames of a fast load");
}
}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        Reader r;
        r.file.open(argv[1]);
        if (!r.file) {
            std::cerr << "no fixture\n";
            return 1;
        }
        std::istringstream in;
        std::string tag;
        sa::LoadingScreen screen;
        sa::CrtRandom random;
        sa::ui::Screen size;
        std::vector<sa::LoadingScreenFrame> frames;
        unsigned loads{};
        while (r.Next(in, tag)) {
            where = "line " + std::to_string(r.line);
            if (tag == "L") {
                int number;
                std::uint32_t qpc, clock;
                in >> number >> size.width >> size.height >> qpc >> clock;
                screen = sa::LoadingScreen{};
                screen.Init(true, false, qpc, random, clock);
                r.Next(in, tag);
                for (std::int32_t splash : screen.Splashes()) {
                    std::string name;
                    in >> name;
                    Check(name == Name(splash), "splash names");
                }
                frames.clear();
                screen.DoPCTitleFadeIn(clock, frames);
                CompareFrames(r, frames, size);
                ++loads;
            } else if (tag == "T" || tag == "C") {
                std::uint32_t clock;
                in >> clock;
                frames.clear();
                if (tag == "T") screen.DoPCTitleFadeOut(clock, frames);
                else screen.Chunk(clock, frames);
                CompareFrames(r, frames, size);
            } else if (tag == "E") {
                int active, chunks, appeared, next;
                in >> active >> chunks >> appeared >> next;
                Check(active == int(screen.Active()), "active at the end");
                Check(chunks == screen.ChunksLoaded() && appeared == screen.chunkBarAppeared, "chunk counters");
                Check(next == random.Next(), "rand after the splashes");
            }
        }
        std::cout << loads << " loads\n";
    }
    for (const auto& [text, count] : byText) std::cerr << text << ": " << count << '\n';
    std::cout << checks - failures << '/' << checks << " checks\n";
    return failures == 0 ? 0 : 1;
}
