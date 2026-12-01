// Compares sa::BreakManager (BreakObject.h) with the executable's BreakObject_c run in Unicorn
// (tools/prepare_break_objects_oracle.py): the state after Init in full, a hash of the state
// after every frame (and the full state at some frames), the ground query and the effects.
#include "BreakObject.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::uint32_t Hex(const std::string& s) { return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16)); }
float F(const std::string& s) { return std::bit_cast<float>(Hex(s)); }
std::uint32_t B(float f) { return std::bit_cast<std::uint32_t>(f); }

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string w; in >> w;) {
        out.push_back(w);
    }
    return out;
}

void Words(const sa::BreakGroup& g, std::vector<std::uint32_t>& w) {
    const sa::AnimRwMatrix& m = g.matrix;
    for (const sa::Vector3* v : {&m.right, &m.up, &m.at, &m.pos}) {
        w.push_back(B(v->x));
        w.push_back(B(v->y));
        w.push_back(B(v->z));
    }
    w.push_back(m.flags & 0xFFFF);
    w.push_back(B(g.velocity.x));
    w.push_back(B(g.velocity.y));
    w.push_back(B(g.velocity.z));
    w.push_back(g.atRest ? 1 : 0);
    w.push_back(g.restAxis);
    w.push_back(B(g.restOffset));
    w.push_back(B(g.spinSpeed));
    w.push_back(B(g.spinAxis.x));
    w.push_back(B(g.spinAxis.y));
    w.push_back(B(g.spinAxis.z));
    w.push_back(static_cast<std::uint32_t>(g.timer));
}

std::vector<std::uint32_t> ObjectWords(const sa::BreakObject& o) {
    std::vector<std::uint32_t> w{o.active ? 1u : 0u, static_cast<std::uint32_t>(o.age)};
    if (o.active) {
        for (const sa::BreakGroup& g : o.groups) {
            Words(g, w);
        }
    }
    return w;
}

std::uint32_t Fnv(const std::vector<std::uint32_t>& words) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::uint32_t w : words) {
        for (int k = 0; k < 4; ++k) {
            h ^= (w >> (8 * k)) & 0xFF;
            h *= 0x01000193u;
        }
    }
    return h;
}

std::string HexWords(const std::vector<std::uint32_t>& w) {
    std::string s;
    char buf[16];
    for (std::uint32_t v : w) {
        std::snprintf(buf, sizeof(buf), "%08x ", v);
        s += buf;
    }
    return s;
}

struct Case {
    std::vector<std::string> lines;
};

int failures = 0;
bool verbose = false;

bool Fail(int index, const std::string& what, const std::string& expected, const std::string& got) {
    ++failures;
    std::cerr << "case " << index << ": " << what << "\n  exe:  " << expected << "\n  port: " << got << "\n";
    return false;
}

bool RunCase(const Case& c, int& frames, int& impacts) {
    std::size_t at = 0;
    const auto next = [&]() -> const std::string& { return c.lines[at++]; };
    const std::vector<std::string> h = Split(next());
    const int index = std::stoi(h[1]);
    const bool smashed = h[2] == "1";
    const int materials = std::stoi(h[3]);
    std::size_t k = 7;
    sa::BreakObjectSource source;
    sa::Vector3 rows[4];
    for (auto& r : rows) {
        r = {F(h[k]), F(h[k + 1]), F(h[k + 2])};
        k += 3;
    }
    source.ltm.right = rows[0];
    source.ltm.up = rows[1];
    source.ltm.at = rows[2];
    source.ltm.pos = rows[3];
    source.ltm.flags = 3;
    source.matrix.right = rows[0];
    source.matrix.forward = rows[1];
    source.matrix.up = rows[2];
    source.matrix.position = rows[3];
    source.boundingMin = {F(h[k]), F(h[k + 1]), F(h[k + 2])};
    source.boundingMax = {F(h[k + 3]), F(h[k + 4]), F(h[k + 5])};
    k += 6;
    bool hasVelocity = h[k] != "-";
    sa::Vector3 velocity{};
    if (hasVelocity) {
        velocity = {F(h[k]), F(h[k + 1]), F(h[k + 2])};
        k += 3;
    } else {
        ++k;
    }
    const float spread = F(h[k++]);
    bool hasGround = h[k] != "none";
    float groundZ = 0.0f;
    sa::Vector3 groundNormal{};
    if (hasGround) {
        groundZ = F(h[k]);
        groundNormal = {F(h[k + 1]), F(h[k + 2]), F(h[k + 3])};
        k += 4;
    } else {
        ++k;
    }
    source.produceSparks = h[k++] == "1";
    source.drawLast = h[k++] == "1";
    source.ambient = {F(h[k]), F(h[k + 1]), F(h[k + 2])};
    k += 3;
    source.visionFx = h[k++] == "1";
    const float timeStep = F(h[k++]);
    std::uint32_t state = Hex(h[k++]);

    sa::BreakableGeometry geometry;
    geometry.positionRule = static_cast<std::uint32_t>(std::stoul(h[6]));
    geometry.materialCount = static_cast<std::uint16_t>(materials);
    {
        const auto v = Split(next());
        for (std::size_t i = 1; i + 2 < v.size(); i += 3) {
            geometry.vertices.push_back({F(v[i]), F(v[i + 1]), F(v[i + 2])});
        }
        const auto u = Split(next());
        for (std::size_t i = 1; i < u.size(); i += 2) {
            geometry.texCoords.push_back({F(u[i]), F(u[i + 1])});
        }
        const auto col = Split(next());
        for (std::size_t i = 1; i < col.size(); ++i) {
            const std::uint32_t x = Hex(col[i]);
            geometry.colours.push_back({static_cast<std::uint8_t>(x >> 24), static_cast<std::uint8_t>(x >> 16),
                                        static_cast<std::uint8_t>(x >> 8), static_cast<std::uint8_t>(x)});
        }
        const auto t = Split(next());
        for (std::size_t i = 1; i < t.size(); ++i) {
            unsigned a, b, cc, m;
            std::sscanf(t[i].c_str(), "%u,%u,%u,%u", &a, &b, &cc, &m);
            geometry.triangles.push_back({static_cast<std::uint16_t>(a), static_cast<std::uint16_t>(b),
                                          static_cast<std::uint16_t>(cc)});
            geometry.triangleMaterials.push_back(static_cast<std::uint16_t>(m));
        }
        const auto p = Split(next());
        for (std::size_t i = 1; i < p.size(); i += 3) {
            geometry.surfaceProperties.push_back({F(p[i]), F(p[i + 1]), F(p[i + 2])});
        }
    }

    sa::BreakManager manager;
    std::vector<std::string> events;
    manager.rand = [&state] {
        state = state * 214013u + 2531011u;
        return static_cast<std::int32_t>((state >> 16) & 0x7FFF);
    };
    manager.groundBelow = [&](const sa::Vector3& origin, float& z, sa::Vector3& normal) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "ground %08x %08x %08x c47a0000 1 0 0 0 0", B(origin.x), B(origin.y),
                      B(origin.z));
        events.push_back(buf);
        if (!hasGround) {
            return false;
        }
        z = groundZ;
        normal = groundNormal;
        return true;
    };
    manager.Add(source, &geometry, hasVelocity ? &velocity : nullptr, spread, smashed);
    const sa::BreakObject& o = manager.objects[0];

    const auto expectEvents = [&](const std::string& where) {
        for (const std::string& e : events) {
            const std::string& line = next();
            if (line != e) {
                return Fail(index, where + " effect", line, e);
            }
        }
        events.clear();
        return true;
    };
    if (!expectEvents("init")) {
        return false;
    }
    {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "init %d %d %d %d %d %d %08x %08x %08x %08x %08x %08x %08x", o.active ? 1 : 0,
                      o.smashed ? 1 : 0, o.produceSparks ? 1 : 0, o.drawLast ? 1 : 0, static_cast<int>(o.groups.size()),
                      o.age, B(o.groundZ), B(o.groundNormal.x), B(o.groundNormal.y), B(o.groundNormal.z),
                      B(manager.ambientScaled.z), B(manager.ambientScaled.y), B(manager.ambientScaled.x));
        const std::string& line = next();
        if (line != buf) {
            return Fail(index, "init", line, buf);
        }
    }
    for (std::size_t g = 0; g < o.groups.size(); ++g) {
        const sa::BreakGroup& group = o.groups[g];
        std::vector<std::uint32_t> w;
        Words(group, w);
        std::string text = "group " + std::to_string(g) + " " + HexWords(w) + std::to_string(group.triangles.size()) + " |";
        if (group.triangles.empty()) {
            text += " ";
        }
        for (std::size_t t = 0; t < group.triangles.size(); ++t) {
            const sa::BreakTriangle& tri = group.triangles[t];
            std::vector<std::uint32_t> tw;
            for (const sa::Vector3& v : tri.vertices) {
                tw.push_back(B(v.x));
                tw.push_back(B(v.y));
                tw.push_back(B(v.z));
            }
            for (const auto& uv : tri.texCoords) {
                tw.push_back(B(uv[0]));
                tw.push_back(B(uv[1]));
            }
            text += " " + HexWords(tw);
            char buf[8];
            for (const auto& c : tri.colours) {
                for (std::uint8_t b : c) {
                    std::snprintf(buf, sizeof(buf), "%02x", b);
                    text += buf;
                }
            }
            if (t + 1 < group.triangles.size()) {
                text += " |";
            }
        }
        const std::string& line = next();
        if (line != text) {
            return Fail(index, "group " + std::to_string(g) + " after Init", line, text);
        }
    }
    int frame = 0;
    while (o.active) {
        manager.Update(timeStep);
        const std::vector<std::uint32_t> w = ObjectWords(o);
        const auto words = Split(next());
        if (words.size() < 3 || words[0] != "frame") {
            return Fail(index, "frame count", "fewer frames", "frame " + std::to_string(frame));
        }
        if (Hex(words[2]) != Fnv(w)) {
            std::string expected = "hash " + words[2];
            if (words.size() > 3) {
                expected = "";
                for (std::size_t i = 4; i < words.size(); ++i) {
                    expected += words[i] + " ";
                }
            }
            return Fail(index, "state after frame " + std::to_string(frame), expected, HexWords(w));
        }
        for (const sa::BreakImpact& impact : manager.impacts) {
            for (const auto& p : impact.particles) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "particle %08x %08x %08x %08x %08x %08x", B(p.position.x),
                              B(p.position.y), B(p.position.z), B(p.velocity.x), B(p.velocity.y), B(p.velocity.z));
                events.push_back(buf);
            }
            if (impact.sparks) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "sparks %08x %08x %08x %d", B(impact.sparksPosition.x),
                              B(impact.sparksPosition.y), B(impact.sparksPosition.z), impact.sparksCount);
                events.push_back(buf);
            }
            ++impacts;
        }
        manager.impacts.clear();
        if (!expectEvents("frame " + std::to_string(frame))) {
            return false;
        }
        ++frame;
        ++frames;
        if (frame >= 400) {
            break;
        }
    }
    const auto end = Split(next());
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%08x", state);
    if (end[0] != "end" || std::stoi(end[1]) != frame || end[2] != buf) {
        return Fail(index, "end", end[0] + " " + end[1] + " " + end[2], "end " + std::to_string(frame) + " " + buf);
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: break_objects_comparison <fixture>\n";
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::cerr << "cannot open " << argv[1] << "\n";
        return 2;
    }
    std::vector<Case> cases;
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("case ", 0) == 0) {
            cases.emplace_back();
        }
        if (!cases.empty()) {
            cases.back().lines.push_back(line);
        }
    }
    int frames = 0, impacts = 0, passed = 0;
    for (const Case& c : cases) {
        if (RunCase(c, frames, impacts)) {
            ++passed;
        } else if (failures >= 5) {
            break;
        }
    }
    std::cout << passed << "/" << cases.size() << " break objects, " << frames << " frames, " << impacts
              << " ground impacts\n";
    return passed == static_cast<int>(cases.size()) ? 0 : 1;
}
