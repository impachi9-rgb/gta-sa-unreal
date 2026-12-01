// CTagManager (TagManager.h) against the executable: tools/prepare_tags_oracle.py runs
// GetPercentageTaggedInArea, GetNearestTag, SetAlphaInArea and SetAlpha in Unicorn over
// generated tag sets; this runs the port on the same cases. Without a fixture it checks a few
// behaviours by hand.
#include "TagManager.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(const std::string& hex) {
    const std::uint32_t b = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}

std::string State(const sa::TagManager& m) {
    std::string s;
    for (const sa::TagDesc& t : m.tags) {
        s += std::to_string(t.alpha) + ' ';
    }
    return s + "| " + std::to_string(m.numTagged);
}

std::string Trim(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

int Fixture(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "no fixture " << path << '\n';
        return 1;
    }
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(in, line)) {
        std::vector<std::string> parts;
        std::size_t start = 0, at;
        while ((at = line.find(" ; ", start)) != std::string::npos) {
            parts.push_back(line.substr(start, at - start));
            start = at + 3;
        }
        parts.push_back(line.substr(start));
        std::istringstream head(parts[0]);
        std::string kind;
        int count = 0, wide = 0;
        head >> kind >> count >> wide;
        sa::TagManager m;
        m.Init();
        for (int i = 0; i < count; ++i) {
            std::string x, y, z;
            int a;
            head >> x >> y >> z >> a;
            m.AddTag({F(x), F(y), F(z)}, {}, i);
            m.tags.back().alpha = static_cast<std::uint8_t>(a);
        }
        m.UpdateNumTagged();
        std::istringstream args(parts[1]);
        std::string got, want = Trim(parts[2]);
        if (kind == "pct" || kind == "area") {
            std::string a, b, c, d;
            args >> a >> b >> c >> d;
            const sa::TagRect r = sa::ScriptTagRect(F(a), F(b), F(c), F(d));
            if (kind == "pct") {
                got = std::to_string(m.GetPercentageTaggedInArea(r));
            } else {
                int alpha;
                args >> alpha;
                m.SetAlphaInArea(r, static_cast<std::uint8_t>(alpha));
                got = State(m);
            }
        } else if (kind == "near") {
            std::string x, y;
            args >> x >> y;
            got = std::to_string(m.GetNearestTag(F(x), F(y)));
        } else {
            int index, alpha;
            args >> index >> alpha;
            const sa::TagMessage msg = m.SetAlpha(static_cast<std::size_t>(index), static_cast<std::uint8_t>(alpha), wide != 0);
            got = State(m) + " ; " +
                (msg.show ? (msg.all ? std::string("TAG_ALL -1 5000 -1")
                                     : "TAG_ONE " + std::to_string(msg.tagged) + " 5000 " + std::to_string(msg.total))
                          : std::string("none"));
            want = Trim(parts[2]) + " ; " + Trim(parts[3]);
        }
        ++cases;
        if (got != want) {
            if (++failures <= 10) {
                std::cerr << "mismatch: " << line << "\n  port: " << got << '\n';
            }
        }
    }
    std::cout << cases << " cases, " << failures << " mismatches\n";
    return failures == 0 && cases > 0 ? 0 : 1;
}

int Behaviour() {
    int failures = 0;
    const auto expect = [&](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "FAIL: " << what << '\n';
            ++failures;
        }
    };
    sa::TagManager m;
    m.Init();
    m.AddTag({0, 0, 0}, {0, 1, 0}, 0);
    m.AddTag({10, 0, 0}, {1, 0, 0}, 1);
    m.AddTag({10, 10, 0}, {0, -1, 0}, 2);
    const sa::TagRect all = sa::ScriptTagRect(20, 20, -5, -5);
    expect(m.GetPercentageTaggedInArea(all) == 0, "nothing tagged: 0 %");
    expect(m.GetPercentageTaggedInArea(sa::ScriptTagRect(100, 100, 200, 200)) == 0, "no tags in the area: 0 / 0 -> 0");
    // The spray can: 8 alpha a hit, the 32nd hit reaches 255 and the 29th crosses 228.
    sa::Vector3 dir{};
    sa::TagMessage msg;
    std::int32_t painted = 0;
    int hits = 0;
    while (painted != 2 && hits < 100) {
        painted = m.SprayPaintWorld({0.5f, 0, 0}, dir, 1.0f, false, msg);
        ++hits;
    }
    expect(hits == 32 && m.tags[0].alpha == 255, "32 hits of 8 reach 255");
    expect(msg.show && !msg.all && msg.tagged == 1 && msg.total == 3, "TAG_ONE 1 of 3");
    expect(dir.y == 1.0f, "outDir is the tag's forward");
    expect(m.SprayPaintWorld({50, 50, 0}, dir, 1.0f, false, msg) == 0, "nothing in range");
    expect(m.GetPercentageTaggedInArea(all) == 33, "1 of 3: 33 %");
    m.SetAlphaInArea(sa::ScriptTagRect(10, 0, 10, 10), 255);
    expect(m.numTagged == 3 && m.GetPercentageTaggedInArea(all) == 100, "borders are inside");
    expect(m.GetNearestTag(9, 9) == 2, "nearest");
    expect(m.SetAlpha(1, 0, false).show == false && m.numTagged == 2, "untagging shows nothing");
    const sa::TagMessage last = m.SetAlpha(1, 229, false);
    expect(last.show && last.all, "TAG_ALL when every tag is tagged");
    expect(!m.SetAlpha(1, 0, true).show && !m.SetAlpha(1, 255, true).show, "no message under the widescreen borders");
    std::cout << (failures ? "behaviour FAILED\n" : "behaviour ok\n");
    return failures ? 1 : 0;
}

}

int main(int argc, char** argv) {
    int result = Behaviour();
    if (argc > 1) {
        result |= Fixture(argv[1]);
    }
    return result;
}
