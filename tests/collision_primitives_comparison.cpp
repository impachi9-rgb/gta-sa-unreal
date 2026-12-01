#include "Collision.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Compares single CCollision primitives with the executable runs written by
// tools/collision_primitives_oracle.py. Argument: the collision oracle fixture.
namespace {

float Float(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::string Hex(float value) {
    char text[9];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

struct Line {
    std::vector<std::string> in;
    std::vector<std::string> out;
};

sa::ColSphere Sphere(const std::vector<std::string>& v, std::size_t at) {
    return {{Float(v[at]), Float(v[at + 1]), Float(v[at + 2])}, Float(v[at + 3]), {}};
}

void SetSurface(sa::ColSphere& sphere, const std::vector<std::string>& v, std::size_t at) {
    sphere.surface = {static_cast<std::uint8_t>(std::stoi(v[at])), static_cast<std::uint8_t>(std::stoi(v[at + 1])),
                      static_cast<std::uint8_t>(std::stoi(v[at + 2])), static_cast<std::uint8_t>(std::stoi(v[at + 3]))};
}

// The point as the fixture lists it: hit, touch, point, normal, depth, six surface bytes.
std::vector<std::string> PointOutputs(bool hit, float touch, const sa::ColPoint& p) {
    std::vector<std::string> o{hit ? "1" : "0", Hex(touch)};
    for (const float v : {p.point.x, p.point.y, p.point.z, p.normal.x, p.normal.y, p.normal.z, p.depth}) {
        o.push_back(Hex(v));
    }
    for (const int v : {p.surfaceA, p.pieceA, p.lightingA, p.surfaceB, p.pieceB, p.lightingB}) {
        o.push_back(std::to_string(v));
    }
    return o;
}

using Check = std::function<std::vector<std::string>(const std::vector<std::string>&)>;

const std::map<std::string, Check>& Checks() {
    static const std::map<std::string, Check> checks{
        {"tsb", [](const auto& v) {
             const auto s = Sphere(v, 0);
             const bool hit = sa::TestSphereBox(s, {Float(v[4]), Float(v[5]), Float(v[6])},
                                                {Float(v[7]), Float(v[8]), Float(v[9])});
             return std::vector<std::string>{hit ? "1" : "0"};
         }},
        {"tss", [](const auto& v) {
             return std::vector<std::string>{sa::TestSphereSphere(Sphere(v, 0), Sphere(v, 4)) ? "1" : "0"};
         }},
        {"pss", [](const auto& v) {
             auto a = Sphere(v, 0);
             auto b = Sphere(v, 4);
             SetSurface(a, v, 8);
             SetSurface(b, v, 12);
             float touch = Float(v[16]);
             sa::ColPoint point;
             const bool hit = sa::ProcessSphereSphere(a, b, point, touch);
             return PointOutputs(hit, touch, point);
         }},
        {"psb", [](const auto& v) {
             auto s = Sphere(v, 0);
             SetSurface(s, v, 10);
             sa::ColBox box{{Float(v[4]), Float(v[5]), Float(v[6])}, {Float(v[7]), Float(v[8]), Float(v[9])}, {}};
             box.surface = {static_cast<std::uint8_t>(std::stoi(v[14])), static_cast<std::uint8_t>(std::stoi(v[15])),
                            static_cast<std::uint8_t>(std::stoi(v[16])), static_cast<std::uint8_t>(std::stoi(v[17]))};
             float touch = Float(v[18]);
             sa::ColPoint point;
             const bool hit = sa::ProcessSphereBox(s, box, point, touch);
             return PointOutputs(hit, touch, point);
         }},
        {"pst", [](const auto& v) {
             auto s = Sphere(v, 0);
             SetSurface(s, v, 18);
             std::vector<sa::ColVertex> vertices;
             for (int i = 0; i < 3; ++i) {
                 vertices.push_back({static_cast<std::int16_t>(std::stoi(v[4 + 3 * i])),
                                     static_cast<std::int16_t>(std::stoi(v[5 + 3 * i])),
                                     static_cast<std::int16_t>(std::stoi(v[6 + 3 * i]))});
             }
             const sa::ColTrianglePlane plane{static_cast<std::int16_t>(std::stoi(v[13])),
                                              static_cast<std::int16_t>(std::stoi(v[14])),
                                              static_cast<std::int16_t>(std::stoi(v[15])),
                                              static_cast<std::int16_t>(std::stoi(v[16])),
                                              static_cast<std::uint8_t>(std::stoi(v[17]))};
             const sa::ColTriangle triangle{0, 1, 2, static_cast<std::uint8_t>(std::stoi(v[22])),
                                            static_cast<std::uint8_t>(std::stoi(v[23]))};
             float touch = Float(v[24]);
             sa::ColPoint point;
             const bool hit = sa::ProcessSphereTriangle(s, vertices, triangle, plane, point, touch);
             return PointOutputs(hit, touch, point);
         }},
        {"tst", [](const auto& v) {
             const auto s = Sphere(v, 0);
             std::vector<sa::ColVertex> vertices;
             for (int i = 0; i < 3; ++i) {
                 vertices.push_back({static_cast<std::int16_t>(std::stoi(v[4 + 3 * i])),
                                     static_cast<std::int16_t>(std::stoi(v[5 + 3 * i])),
                                     static_cast<std::int16_t>(std::stoi(v[6 + 3 * i]))});
             }
             const sa::ColTrianglePlane plane{static_cast<std::int16_t>(std::stoi(v[13])),
                                              static_cast<std::int16_t>(std::stoi(v[14])),
                                              static_cast<std::int16_t>(std::stoi(v[15])),
                                              static_cast<std::int16_t>(std::stoi(v[16])),
                                              static_cast<std::uint8_t>(std::stoi(v[17]))};
             const sa::ColTriangle triangle{0, 1, 2, 0, 0};
             return std::vector<std::string>{sa::TestSphereTriangle(s, vertices, triangle, plane) ? "1" : "0"};
         }},
    };
    return checks;
}

std::string g_collisionFolder;
std::map<std::string, std::vector<sa::ColFileEntry>> g_files;

const sa::ColModel* FindModel(const std::string& file, const std::string& name) {
    auto& entries = g_files[file];
    if (entries.empty()) {
        std::ifstream col(g_collisionFolder + "/" + file, std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(col)), {});
        std::string error;
        sa::LoadCollisionFile(bytes, entries, &error);
    }
    for (const auto& entry : entries) {
        if (entry.name == name) {
            return &entry.model;
        }
    }
    return nullptr;
}

// ProcessColModels on a model pair, in the fixture's output token order.
std::vector<std::string> ColModels(const std::vector<std::string>& v) {
    const auto* foundA = FindModel(v[0], v[1]);
    const auto* foundB = FindModel(v[2], v[3]);
    if (!foundA || !foundB) {
        return {"missing"};
    }
    sa::ColModel a = *foundA;
    sa::ColModel b = *foundB;
    std::size_t at = 4;
    const int lines = std::stoi(v[at++]);
    for (int i = 0; i < lines; ++i, at += 6) {
        a.lines.push_back({{Float(v[at]), Float(v[at + 1]), Float(v[at + 2])}, 0.0f,
                           {Float(v[at + 3]), Float(v[at + 4]), Float(v[at + 5])}, 0.0f});
    }
    const auto matrix = [&](std::size_t s) {
        sa::Matrix m;
        m.right = {Float(v[s]), Float(v[s + 1]), Float(v[s + 2])};
        m.forward = {Float(v[s + 3]), Float(v[s + 4]), Float(v[s + 5])};
        m.up = {Float(v[s + 6]), Float(v[s + 7]), Float(v[s + 8])};
        m.position = {Float(v[s + 9]), Float(v[s + 10]), Float(v[s + 11])};
        return m;
    };
    const sa::Matrix ma = matrix(at);
    const sa::Matrix mb = matrix(at + 12);
    const bool all = v[at + 24] == "1";
    std::array<sa::ColPoint, 32> contacts{};
    std::vector<sa::ColPoint> lineContacts(static_cast<std::size_t>(std::max(1, lines)));
    std::vector<float> touch(static_cast<std::size_t>(std::max(1, lines)), 1.0f);
    const int count = sa::ProcessColModels(ma, a, mb, b, contacts, lineContacts.data(), touch.data(), all);
    std::vector<std::string> o{std::to_string(count)};
    const auto emit = [&](const sa::ColPoint& p, const float* lead) {
        if (lead) {
            o.push_back(Hex(*lead));
        }
        for (const float f : {p.point.x, p.point.y, p.point.z, p.normal.x, p.normal.y, p.normal.z}) {
            o.push_back(Hex(f));
        }
        if (!lead) {
            o.push_back(Hex(p.depth));
        }
        for (const int s : {p.surfaceA, p.pieceA, p.lightingA, p.surfaceB, p.pieceB, p.lightingB}) {
            o.push_back(std::to_string(s));
        }
    };
    for (int i = 0; i < count; ++i) {
        if (i) {
            o.push_back("|");
        }
        emit(contacts[static_cast<std::size_t>(i)], nullptr);
    }
    o.push_back("||");
    for (int i = 0; i < lines; ++i) {
        if (i) {
            o.push_back("|");
        }
        emit(lineContacts[static_cast<std::size_t>(i)], &touch[static_cast<std::size_t>(i)]);
    }
    return o;
}

}

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) {
        std::cerr << "usage: collision_primitives_comparison <fixture> [collision folder]\n";
        return 2;
    }
    if (argc == 3) {
        g_collisionFolder = argv[2];
    }
    std::ifstream fixture(argv[1]);
    std::map<std::string, std::pair<int, int>> counts;
    std::string text;
    int failures = 0;
    while (std::getline(fixture, text)) {
        std::istringstream in(text);
        std::string kind;
        in >> kind;
        const auto check = Checks().find(kind);
        const bool pairs = kind == "pcm" && !g_collisionFolder.empty();
        if (check == Checks().end() && !pairs) {
            continue;
        }
        Line line;
        std::string token;
        bool output = false;
        while (in >> token) {
            if (token == "=") {
                output = true;
            } else {
                (output ? line.out : line.in).push_back(token);
            }
        }
        auto actual = pairs ? ColModels(line.in) : check->second(line.in);
        // A missed hit leaves the point as the caller passed it (zero here), so compare
        // only the hit flag and touch value when both sides missed.
        const bool same = pairs ? actual == line.out
            : line.out[0] == "0" && actual[0] == "0"
            ? (line.out.size() < 2 || line.out[1] == actual[1])
            : actual == line.out;
        auto& [total, bad] = counts[kind];
        ++total;
        if (!same) {
            ++bad;
            ++failures;
            if (failures <= 20) {
                std::cerr << "MISMATCH " << text << "\n  port:";
                for (const auto& value : actual) std::cerr << ' ' << value;
                std::cerr << '\n';
            }
        }
    }
    for (const auto& [kind, count] : counts) {
        std::cout << kind << ": " << count.first << " runs, " << count.second << " mismatches\n";
    }
    return failures || counts.empty() ? 1 : 0;
}
