// Stencil shadows: headless behaviour checks, and with a fixture from
// tools/prepare_stencil_shadows_oracle.py a bit-for-bit comparison with the executable.
#include "StencilShadows.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;
using namespace sa::stencil;

namespace {

int failures{};
std::size_t line{};

void Check(bool ok, const std::string& what) {
    if (!ok && failures++ < 40) {
        std::cerr << "line " << line << ": " << what << '\n';
    }
}

std::uint32_t Bits(float f) { return std::bit_cast<std::uint32_t>(f); }

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& text) : in(text) {}
    std::uint32_t U() { std::uint32_t v{}; in >> v; return v; }
    std::int32_t I() { std::int32_t v{}; in >> v; return v; }
    float F() { return std::bit_cast<float>(U()); }
    Vector3 V() { Vector3 v; v.x = F(); v.y = F(); v.z = F(); return v; }
    Matrix M() { Matrix m; m.right = V(); m.forward = V(); m.up = V(); m.position = V(); return m; }
};

struct Mesh {
    std::vector<ColVertex> vertices;
    std::vector<ColTriangle> triangles;
};

void Behaviour() {
    // The alpha of RenderStencilShadows: (int32 at the strength * 50) >> 8, a byte.
    Check(DarkeningAlpha(217, 0) == 42, "alpha 217");
    Check(DarkeningAlpha(255, 77) == 49, "alpha ignores the light shadow strength");
    Check(DarkeningAlpha(0, 0) == 0, "alpha 0");
    Check(VehicleExtrusion(3) == 40.0f && VehicleExtrusion(4) == 40.0f && VehicleExtrusion(0) == 5.0f &&
              VehicleExtrusion(9) == 5.0f,
        "vehicle extrusion");
    Check(Enabled(1, 32) && !Enabled(0, 32) && !Enabled(2, 16), "enabled");

    // A closed box: its volume is the lit faces, the far cap and four side quads, and every
    // silhouette edge appears once.
    Mesh box;
    for (int z : {-128, 128}) {
        for (int y : {-128, 128}) {
            for (int x : {-128, 128}) {
                box.vertices.push_back({static_cast<std::int16_t>(x), static_cast<std::int16_t>(y),
                    static_cast<std::int16_t>(z)});
            }
        }
    }
    box.triangles = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4},
        {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
    std::vector<Vector3> volume;
    BuildVolume({&box.vertices, &box.triangles}, Matrix{}, {0.0f, 0.0f, -1.0f}, 60.0f, volume);
    Check(volume.size() == 12 * 3 + 4 * 6, "box volume: 12 cap triangles and 4 side quads");

    // The pool: 64 entries, the newest at the head, full registration every eighth call.
    Pool pool;
    std::vector<Candidate> objects;
    for (int i = 0; i < 70; ++i) {
        Candidate c;
        c.entity = 100 + static_cast<std::uint64_t>(i);
        c.eligible = true;
        c.state = {true, false, false, true, 4, static_cast<float>(i)};
        objects.push_back(c);
    }
    const auto state = [&](std::uint64_t entity) {
        EntityState s{};
        if (entity >= 100 && entity < 170) {
            s = objects[static_cast<std::size_t>(entity - 100)].state;
        }
        return s;
    };
    for (int i = 0; i < 7; ++i) {
        Check(!pool.NextIsFull() || i == 7, "the first seven calls are quick");
        pool.Process(state, {}, objects);
        Check(pool.List().empty(), "nothing registered in a quick pass");
    }
    Check(pool.NextIsFull(), "the eighth call is full");
    const auto rebuilt = pool.Process(state, {}, objects);
    const auto list = pool.List();
    Check(list.size() == 64, "the pool holds 64");
    Check(!list.empty() && pool.Entry(list.front()).entity == 163, "the last registered is at the head");
    Check(rebuilt.size() == 16, "one object in four is rebuilt");
    // Out of range: destroyed in the next full pass only.
    objects[5].state.measure = 2501.0f;
    for (int i = 0; i < 7; ++i) {
        pool.Process(state, {}, objects);
    }
    Check(pool.Has(105), "kept until the full pass");
    pool.Process(state, {}, objects);
    Check(!pool.Has(105) && pool.Has(164), "replaced in the full pass by the next candidate");
    // A broken object goes at once.
    objects[0].state.isObject = true;
    objects[0].state.objectHidden = true;
    pool.Process(state, {}, objects);
    Check(!pool.Has(100), "a broken object loses its shadow in a quick pass");
}

int Compare(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open " << path << '\n';
        return 1;
    }
    std::map<int, Mesh> meshes;
    std::string text;
    std::size_t lights = 0, distances = 0, volumes = 0;
    while (std::getline(file, text)) {
        ++line;
        Reader r(text);
        std::string kind;
        r.in >> kind;
        if (kind == "L") {
            const float fx = r.F(), fy = r.F();
            const Vector3 port = LightDirection(fx, fy);
            const Vector3 exe = r.V();
            Check(Bits(port.x) == Bits(exe.x) && Bits(port.y) == Bits(exe.y) && Bits(port.z) == Bits(exe.z),
                "light direction");
            ++lights;
        } else if (kind == "D") {
            const Matrix m = r.M();
            const Vector3 centre = r.V();
            const float radius = r.F();
            const Vector3 camera = r.V();
            const std::uint32_t exe = r.U();
            Check(Bits(SphereDistanceMeasure(m, centre, radius, camera)) == exe, "sphere distance measure");
            ++distances;
        } else if (kind == "M") {
            const int index = r.I();
            std::string name;
            r.in >> name;
            const int nv = r.I(), nt = r.I();
            Mesh& mesh = meshes[index];
            for (int i = 0; i < nv; ++i) {
                ColVertex v;
                v.x = static_cast<std::int16_t>(r.I());
                v.y = static_cast<std::int16_t>(r.I());
                v.z = static_cast<std::int16_t>(r.I());
                mesh.vertices.push_back(v);
            }
            for (int i = 0; i < nt; ++i) {
                ColTriangle t;
                t.a = static_cast<std::uint16_t>(r.I());
                t.b = static_cast<std::uint16_t>(r.I());
                t.c = static_cast<std::uint16_t>(r.I());
                mesh.triangles.push_back(t);
            }
        } else if (kind == "O" || kind == "V") {
            const Mesh& mesh = meshes[r.I()];
            const std::int32_t subtype = r.I();
            r.I();  // the vehicle type: the lean matrix is already the one written
            const std::int32_t stored = r.I();
            const Matrix m = r.M();
            const Vector3 light = r.V();
            const std::uint32_t built = r.U();
            const std::uint32_t count = r.U();
            // RenderForObject/Vehicle build nothing when the entry's triangle count differs.
            const bool match = stored == static_cast<std::int32_t>(mesh.triangles.size());
            Check(built == (match ? 1u : 0u), "built or not");
            std::vector<Vector3> port;
            if (match) {
                BuildVolume({&mesh.vertices, &mesh.triangles}, m, light,
                    kind == "O" ? kObjectExtrusion : VehicleExtrusion(subtype), port);
            }
            Check(port.size() == count, "volume size " + std::to_string(port.size()) + " vs " + std::to_string(count));
            for (std::uint32_t i = 0; i < count && i < port.size(); ++i) {
                const Vector3 e = r.V();
                if (Bits(port[i].x) != Bits(e.x) || Bits(port[i].y) != Bits(e.y) || Bits(port[i].z) != Bits(e.z)) {
                    Check(false, "volume vertex " + std::to_string(i));
                    break;
                }
            }
            ++volumes;
        }
    }
    std::cout << "compared " << lights << " light directions, " << distances << " distances, " << volumes
              << " volumes\n";
    return 0;
}

}  // namespace

// Every directed edge has its reverse as often: the mesh (and so its volume) is closed.
bool Closed(const std::vector<ColTriangle>& triangles) {
    std::map<std::pair<int, int>, int> directed;
    for (const ColTriangle& t : triangles) {
        ++directed[{t.a, t.b}];
        ++directed[{t.b, t.c}];
        ++directed[{t.c, t.a}];
    }
    for (const auto& [edge, count] : directed) {
        const auto reverse = directed.find({edge.second, edge.first});
        if (reverse == directed.end() || reverse->second != count) {
            return false;
        }
    }
    return true;
}

// Bug 289 (a deviation): CloseShadowMeshHoles closes each boundary loop with a fan.
void HoleClosing() {
    line = 0;
    // A cube (vertices 0..7, outward winding) as 12 triangles; the top (4, 5, 6, 7) is the last two.
    const std::vector<ColTriangle> cube = {{0, 2, 1}, {0, 3, 2}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5},
        {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}, {4, 5, 6}, {4, 6, 7}};
    std::vector<ColTriangle> closed = cube;
    Check(Closed(closed) && CloseShadowMeshHoles(closed) == 0 && closed.size() == 12, "a closed mesh is kept");
    std::vector<ColTriangle> open(cube.begin(), cube.end() - 2);
    Check(!Closed(open), "the open cube is open");
    Check(CloseShadowMeshHoles(open) == 2 && Closed(open), "a square hole gets two triangles and closes");
    // Two holes: the top and the bottom.
    std::vector<ColTriangle> tube(cube.begin() + 2, cube.end() - 2);
    Check(CloseShadowMeshHoles(tube) == 4 && Closed(tube), "two holes close");
    // An edge two triangles share in one direction: not simple loops, left as it is.
    std::vector<ColTriangle> bad = {{0, 1, 2}, {0, 1, 3}};
    Check(CloseShadowMeshHoles(bad) == 0 && bad.size() == 2, "a non-manifold boundary is left");
    std::vector<ColTriangle> twice = {{0, 1, 2}, {0, 1, 2}};
    Check(CloseShadowMeshHoles(twice) == 0 && twice.size() == 2, "a boundary edge taken twice is left");
    // The volume of the closed mesh pairs every face edge: its side quads come only from
    // silhouette edges, so the triangle count is the caps plus two per silhouette edge.
    Mesh box;
    for (int i = 0; i < 8; ++i) {
        const std::int16_t x = (i == 1 || i == 2 || i == 5 || i == 6) ? 128 : 0;
        const std::int16_t y = (i == 2 || i == 3 || i == 6 || i == 7) ? 128 : 0;
        box.vertices.push_back({x, y, static_cast<std::int16_t>(i >= 4 ? 128 : 0)});
    }
    box.triangles.assign(cube.begin(), cube.end() - 2);
    CloseShadowMeshHoles(box.triangles);
    Matrix identity;
    identity.right = {1, 0, 0};
    identity.forward = {0, 1, 0};
    identity.up = {0, 0, 1};
    std::vector<Vector3> volume;
    BuildVolume({&box.vertices, &box.triangles}, identity, LightDirection(0.3f, 0.2f), 5.0f, volume);
    Check(volume.size() % 3 == 0 && volume.size() >= 36, "the closed box gives a volume");

    // ADR 0173: the reach of each vertex leaves the volume as it was and, stepped back along the
    // light, lands on the box (the shadow mesh): 0 on the near cap, the extrusion on the far one.
    const Vector3 light = LightDirection(0.3f, 0.2f);
    std::vector<Vector3> withReach;
    std::vector<float> reach;
    BuildVolume({&box.vertices, &box.triangles}, identity, light, 5.0f, withReach, &reach);
    Check(withReach.size() == volume.size() && reach.size() == volume.size(), "one reach per vertex");
    bool same = withReach.size() == volume.size();
    bool onMesh = true, bothEnds = false, nearEnd = false;
    for (std::size_t i = 0; same && i < volume.size(); ++i) {
        same = volume[i].x == withReach[i].x && volume[i].y == withReach[i].y && volume[i].z == withReach[i].z;
        const float r = reach[i];
        const Vector3 p{withReach[i].x - light.x * r, withReach[i].y - light.y * r, withReach[i].z - light.z * r};
        const auto in = [](float v) { return v > -1e-4f && v < 1.0f + 1e-4f; };
        onMesh = onMesh && (r == 0.0f || r == 5.0f) && in(p.x) && in(p.y) && in(p.z);
        bothEnds = bothEnds || r == 5.0f;
        nearEnd = nearEnd || r == 0.0f;
    }
    Check(same, "the reach does not change the volume");
    Check(onMesh && bothEnds && nearEnd, "each vertex steps back along the light onto the shadow mesh");
}

int main(int argc, char** argv) {
    Behaviour();
    HoleClosing();
    if (argc > 1 && Compare(argv[1]) != 0) {
        return 1;
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "stencil shadows: ok\n";
    return 0;
}
