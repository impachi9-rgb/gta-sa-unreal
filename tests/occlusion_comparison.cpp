// COcclusion against the executable (tools/prepare_occlusion_oracle.py, docs/notes/occlusion.ru.md):
// AddOne, LoadOcclusionVolume, ProcessBeforeRendering, IsEntityOccluded and IsPositionOccluded,
// bit for bit.
#include "Occlusion.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int gFailures = 0;
int gChecks = 0;

void Fail(const std::string& message) {
    ++gFailures;
    if (gFailures <= 25) {
        std::printf("%s\n", message.c_str());
    }
}

float Hex(std::istream& in) {
    std::string word;
    in >> word;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(word, nullptr, 16)));
}

std::uint32_t Bits(float value) { return std::bit_cast<std::uint32_t>(value); }

sa::Vector3 HexVector(std::istream& in) {
    const float x = Hex(in);
    const float y = Hex(in);
    const float z = Hex(in);
    return {x, y, z};
}

std::uint16_t Word(const sa::Occluder& o, bool interior) {
    if (interior) {
        return 0;
    }
    return static_cast<std::uint16_t>((o.flag ? 0x8000 : 0) | (static_cast<std::uint16_t>(o.next) & 0x7FFF));
}

// "occluders count interior far near walk previous" and the "o" lines after it.
void CheckOccluders(const sa::Occlusion& port, std::ifstream& in, const std::string& header, const char* part) {
    std::istringstream words(header);
    std::string tag;
    int count = 0, interior = 0, far = 0, near = 0, walk = 0, previous = 0;
    words >> tag >> count >> interior >> far >> near >> walk >> previous;
    ++gChecks;
    char text[256];
    if (count != static_cast<int>(port.Occluders().size()) || interior != static_cast<int>(port.InteriorOccluders().size()) ||
        far != port.FarAwayList() || near != port.NearbyList() || walk != port.ListWalkThroughFA() ||
        previous != port.PreviousListWalkThroughFA()) {
        std::snprintf(text, sizeof text, "%s: counts/lists port %zu %zu %d %d %d %d, exe %d %d %d %d %d %d", part,
                      port.Occluders().size(), port.InteriorOccluders().size(), port.FarAwayList(), port.NearbyList(),
                      port.ListWalkThroughFA(), port.PreviousListWalkThroughFA(), count, interior, far, near, walk,
                      previous);
        Fail(text);
    }
    std::string line;
    for (int i = 0; i < count + interior && std::getline(in, line); ++i) {
        std::istringstream o(line);
        int mx, my, mz, sy, sx, h, rz, ry, rx, word;
        o >> tag >> mx >> my >> mz >> sy >> sx >> h >> rz >> ry >> rx >> word;
        const bool isInterior = i >= count;
        const auto& list = isInterior ? port.InteriorOccluders() : port.Occluders();
        const std::size_t index = static_cast<std::size_t>(isInterior ? i - count : i);
        if (index >= list.size()) {
            continue;
        }
        const sa::Occluder& p = list[index];
        ++gChecks;
        if (p.midX != mx || p.midY != my || p.midZ != mz || p.sizeY != sy || p.sizeX != sx || p.height != h ||
            p.rotZ != rz || p.rotY != ry || p.rotX != rx || Word(p, isInterior) != word) {
            std::snprintf(text, sizeof text,
                          "%s: occluder %d port %d %d %d %d %d %d %d %d %d %04x, exe %d %d %d %d %d %d %d %d %d %04x",
                          part, i, p.midX, p.midY, p.midZ, p.sizeY, p.sizeX, p.height, p.rotZ, p.rotY, p.rotX,
                          Word(p, isInterior), mx, my, mz, sy, sx, h, rz, ry, rx, word);
            Fail(text);
        }
    }
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: occlusion_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 2;
    }
    sa::Occlusion port;
    std::string line, part;
    int frames = 0, actives = 0, entities = 0, hidden = 0, positions = 0;
    int frameIndex = 0;
    char text[512];
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string tag;
        words >> tag;
        if (tag == "part") {
            words >> part;
            if (part != "frames") {
                port.Init();
            }
        } else if (tag == "add") {
            float v[9];
            for (float& value : v) {
                value = Hex(words);
            }
            int flags = 0, interior = 0;
            words >> flags >> interior;
            port.AddOne(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], flags, interior != 0);
        } else if (tag == "load") {
            std::string name;
            words >> name;
            std::string rest;
            std::getline(words, rest);
            rest.erase(0, rest.find_first_not_of(' '));
            port.LoadOcclusionVolume(rest, name);
        } else if (tag == "occluders") {
            CheckOccluders(port, in, line, part.c_str());
        } else if (tag == "frame") {
            sa::OcclusionCamera camera;
            camera.position = HexVector(words);
            camera.view.right = HexVector(words);
            camera.view.forward = HexVector(words);
            camera.view.up = HexVector(words);
            camera.view.position = HexVector(words);
            int area = 0;
            words >> camera.screenWidth >> camera.screenHeight;
            camera.fov = Hex(words);
            words >> area;
            port.ProcessBeforeRendering(camera, area);
            ++frames;
            ++frameIndex;
        } else if (tag == "state") {
            int count = 0, far = 0, near = 0, walk = 0, previous = 0;
            words >> count >> far >> near >> walk >> previous;
            ++gChecks;
            if (count != port.NumActiveOccluders() || far != port.FarAwayList() || near != port.NearbyList() ||
                walk != port.ListWalkThroughFA() || previous != port.PreviousListWalkThroughFA()) {
                std::snprintf(text, sizeof text, "frame %d: active/lists port %d %d %d %d %d, exe %d %d %d %d %d",
                              frameIndex, port.NumActiveOccluders(), port.FarAwayList(), port.NearbyList(),
                              port.ListWalkThroughFA(), port.PreviousListWalkThroughFA(), count, far, near, walk,
                              previous);
                Fail(text);
            }
            for (int i = 0; i < count && std::getline(in, line); ++i) {
                std::istringstream a(line);
                int dist = 0, lines = 0, planes = 0;
                a >> tag >> dist >> lines >> planes;
                ++actives;
                if (i >= port.NumActiveOccluders()) {
                    continue;
                }
                const sa::ActiveOccluder& p = port.Active(i);
                ++gChecks;
                bool same = p.distanceToCamera == dist && p.numLines == lines && p.numPlanes == planes;
                std::string detail;
                for (int k = 0; same && k < lines; ++k) {
                    const auto& l = p.lines[static_cast<std::size_t>(k)];
                    const float values[5] = {Hex(a), Hex(a), Hex(a), Hex(a), Hex(a)};
                    const float port5[5] = {l.originX, l.originY, l.directionX, l.directionY, l.length};
                    for (int m = 0; m < 5; ++m) {
                        if (Bits(values[m]) != Bits(port5[m])) {
                            same = false;
                            std::snprintf(text, sizeof text, " line %d value %d port %08x exe %08x", k, m,
                                          Bits(port5[m]), Bits(values[m]));
                            detail = text;
                            break;
                        }
                    }
                }
                for (int k = 0; same && k < planes; ++k) {
                    const sa::Vector3 n = HexVector(a);
                    const float d = Hex(a);
                    const auto& pn = p.normals[static_cast<std::size_t>(k)];
                    const float pd = p.offsets[static_cast<std::size_t>(k)];
                    if (Bits(n.x) != Bits(pn.x) || Bits(n.y) != Bits(pn.y) || Bits(n.z) != Bits(pn.z) ||
                        Bits(d) != Bits(pd)) {
                        same = false;
                        std::snprintf(text, sizeof text, " plane %d port %08x %08x %08x %08x exe %08x %08x %08x %08x", k,
                                      Bits(pn.x), Bits(pn.y), Bits(pn.z), Bits(pd), Bits(n.x), Bits(n.y), Bits(n.z),
                                      Bits(d));
                        detail = text;
                    }
                }
                if (!same) {
                    std::snprintf(text, sizeof text, "frame %d active %d: port %d %d %d, exe %d %d %d%s", frameIndex, i,
                                  p.distanceToCamera, p.numLines, p.numPlanes, dist, lines, planes, detail.c_str());
                    Fail(text);
                }
            }
        } else if (tag == "e") {
            sa::Matrix m;
            m.right = HexVector(words);
            m.forward = HexVector(words);
            m.up = HexVector(words);
            m.position = HexVector(words);
            const sa::Vector3 sphere = HexVector(words);
            const float radius = Hex(words);
            const sa::Vector3 boxMin = HexVector(words);
            const sa::Vector3 boxMax = HexVector(words);
            int expected = 0;
            words >> expected;
            const bool result = port.IsEntityOccluded(m, sphere, radius, boxMin, boxMax);
            ++entities;
            hidden += expected;
            ++gChecks;
            if (result != (expected != 0)) {
                std::snprintf(text, sizeof text, "frame %d entity at %g %g %g: port %d, exe %d", frameIndex,
                              m.position.x, m.position.y, m.position.z, result ? 1 : 0, expected);
                Fail(text);
            }
        } else if (tag == "p") {
            const sa::Vector3 point = HexVector(words);
            const float radius = Hex(words);
            int expected = 0;
            words >> expected;
            const bool result = port.IsPositionOccluded(point, radius);
            ++positions;
            ++gChecks;
            if (result != (expected != 0)) {
                std::snprintf(text, sizeof text, "frame %d position %g %g %g r %g: port %d, exe %d", frameIndex, point.x,
                              point.y, point.z, radius, result ? 1 : 0, expected);
                Fail(text);
            }
        }
    }
    std::printf("%d frames, %d active occluders, %d entities (%d occluded), %d positions: %d checks, %d failures\n",
                frames, actives, entities, hidden, positions, gChecks, gFailures);
    return gChecks > 0 && gFailures == 0 && frames > 0 && hidden > 0 ? 0 : 1;
}
