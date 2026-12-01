// Behaviour of sa::BreakManager without the executable: a lamp-post-like piece falls, turns its
// thinnest side to the ground, comes to rest on it and fades out; the slots and the edge cases.
#include "BreakObject.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

// A thin upright box (0.3 x 0.4 x 8 m; a square section would tie for the thinnest side) of one material, twelve triangles.
sa::BreakableGeometry Pole() {
    sa::BreakableGeometry g;
    g.positionRule = 1;
    g.materialCount = 1;
    for (int i = 0; i < 8; ++i) {
        g.vertices.push_back({(i & 1) ? 0.15f : -0.15f, (i & 2) ? 0.2f : -0.2f, (i & 4) ? 4.0f : -4.0f});
        g.texCoords.push_back({0.0f, 0.0f});
        g.colours.push_back({200, 100, 50, 255});
    }
    const std::uint16_t faces[12][3] = {{0, 1, 3}, {0, 3, 2}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4},
                                        {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 3, 7}, {1, 7, 5}};
    for (const auto& f : faces) {
        g.triangles.push_back({f[0], f[1], f[2]});
        g.triangleMaterials.push_back(0);
    }
    g.surfaceProperties.push_back({1.0f, 1.0f, 1.0f});
    return g;
}

sa::BreakObjectSource Source() {
    sa::BreakObjectSource s;
    s.ltm.pos = {100.0f, 200.0f, 14.0f};
    s.ltm.flags = 3;
    s.matrix.position = s.ltm.pos;
    s.boundingMin = {-0.2f, -0.2f, -4.0f};
    s.boundingMax = {0.2f, 0.2f, 4.0f};
    return s;
}

}  // namespace

int main() {
    std::uint32_t state = 7;
    sa::BreakManager m;
    m.rand = [&state] {
        state = state * 214013u + 2531011u;
        return static_cast<std::int32_t>((state >> 16) & 0x7FFF);
    };
    sa::Vector3 origin{};
    m.groundBelow = [&](const sa::Vector3& from, float& z, sa::Vector3& n) {
        origin = from;
        z = 10.0f;
        n = {0.0f, 0.0f, 1.0f};
        return true;
    };
    const sa::BreakableGeometry pole = Pole();
    const sa::Vector3 lamp{0.0f, 0.0f, 0.1f};  // object.dat lamppost: break velocity (0, 0, 0.1), rand 0.07

    Check(!m.Add(Source(), nullptr, &lamp, 0.07f, false), "an object without breakable geometry is not broken");
    Check(!m.objects[0].active, "the slot stays free");

    Check(m.Add(Source(), &pole, &lamp, 0.07f, false), "the pole breaks");
    const sa::BreakObject& o = m.objects[0];
    Check(o.active && o.groups.size() == 1 && o.groups[0].triangles.size() == 12, "one group per material");
    Check(o.groups[0].restAxis == 0, "the pole rests on its widest long side");
    Check(std::fabs(o.groups[0].restOffset - 0.15f) < 1e-6f, "half the thin side");
    Check(std::fabs(origin.z - 14.25f) < 1e-4f, "rule 1: the ground is looked for from the box centre + 0.25");
    Check(o.groundZ == 10.0f, "the ground");
    Check(o.groups[0].timer >= 256 && o.groups[0].timer <= 287, "256..287 frames to live");

    const float step = 50.0f / 30.0f;
    int frames = 0;
    bool bounced = false;
    while (o.active && !o.groups[0].atRest && frames < 400) {
        m.Update(step);
        bounced = bounced || !m.impacts.empty();
        m.impacts.clear();
        ++frames;
    }
    Check(o.active && o.groups[0].atRest, "the pole comes to rest");
    Check(bounced, "it hit the ground with the particles");
    const sa::BreakGroup& g = o.groups[0];
    const sa::Vector3& side = g.restAxis == 0 ? g.matrix.right : g.matrix.up;
    Check(std::fabs(std::fabs(side.z) - 1.0f) < 0.05f, "the thin side faces the ground: it lies flat");
    Check(std::fabs(g.matrix.pos.z - (10.0f + g.restOffset)) < 1e-5f, "on the ground");
    std::printf("rest after %d frames at z %.3f, long axis z %.3f\n", frames, g.matrix.pos.z, g.matrix.at.z);

    while (o.active && frames < 400) {
        m.Update(step);
        ++frames;
    }
    Check(!o.active && o.groups.empty(), "the pieces fade out and the slot is freed");
    Check(frames >= 256 && frames <= 288, "after the timer");

    // Smashed: a group per triangle, the slots fill up at 64.
    sa::BreakManager full;
    full.rand = m.rand;
    for (int i = 0; i < sa::BreakManager::kSlots; ++i) {
        Check(full.Add(Source(), &pole, nullptr, 0.1f, true), "a free slot");
    }
    Check(full.objects[0].groups.size() == 12, "a group per triangle when smashed");
    Check(!full.Add(Source(), &pole, nullptr, 0.1f, true), "no 65th slot");
    full.ResetAll();
    Check(!full.objects[63].active, "ResetAll frees them");

    // No ground below: the plane at -1000, straight up.
    sa::BreakManager air;
    air.rand = m.rand;
    air.Add(Source(), &pole, &lamp, 0.0f, false);
    Check(air.objects[0].groundZ == -1000.0f && air.objects[0].groundNormal.z == 1.0f, "no ground");
    Check(air.objects[0].groups[0].velocity.z == 0.1f, "no spread with a zero rand");

    if (failures != 0) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("break objects behaviour: ok\n");
    return 0;
}
