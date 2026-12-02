#include "StencilShadows.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

// CStencilShadows of gta_sa.exe 1.0 US (docs/notes/stencil-shadows.ru.md).
namespace sa::stencil {
namespace {

constexpr float kVertexScale = 1.0f / 128.0f;  // 0x858B88

// CVector::Normalise (0x59C910): x becomes 1 when the squared length is not positive.
Vector3 Normalise(Vector3 v) {
    const float dot = v.x * v.x + v.y * v.y + v.z * v.z;
    if (dot <= 0.0f) {
        v.x = 1.0f;
        return v;
    }
    const float reciprocal = 1.0f / std::sqrt(dot);
    return {reciprocal * v.x, reciprocal * v.y, reciprocal * v.z};
}

// CMatrix::CopyToRwMatrix and RwV3dTransformPoint (0x7ED730): x = ((vx * right.x + vy * up.x)
// + vz * at.x) + pos.x, the RW up and at being the CMatrix forward and up.
Vector3 RwTransformPoint(const Matrix& m, const Vector3& v) {
    const float x = v.x * m.right.x + v.y * m.forward.x + v.z * m.up.x + m.position.x;
    const float y = v.x * m.right.y + v.y * m.forward.y + v.z * m.up.y + m.position.y;
    const float z = v.x * m.right.z + v.y * m.forward.z + v.z * m.up.z + m.position.z;
    return {x, y, z};
}

struct Edge {
    std::uint16_t a{}, b{};
};

// FUN_0070FA70: the edge (a, b) is added at the end unless it is there already in either
// direction; then the last edge takes its place. The executable searches the list linearly; the
// port finds the edge through an index by its unordered vertex pair (bug 254: quadratic in a car's
// triangles every frame), with the same list and the same order as the linear search. The index
// is an open-addressing table (linear probing, tombstones) that keeps its storage between calls.
class EdgeList {
public:
    void Reset(std::size_t triangles) {
        edges_.clear();
        std::size_t size = 64;
        while (size < triangles * 8) {
            size *= 2;
        }
        if (keys_.size() != size) {
            keys_.assign(size, kEmpty);
            slots_.assign(size, 0);
        } else {
            std::fill(keys_.begin(), keys_.end(), kEmpty);
        }
        mask_ = size - 1;
    }
    void Toggle(std::uint16_t a, std::uint16_t b) {
        const std::uint32_t key = Key(a, b);
        std::size_t free = kNone;
        for (std::size_t h = Hash(key) & mask_;; h = (h + 1) & mask_) {
            const std::uint64_t k = keys_[h];
            if (k == key) {
                const std::size_t i = slots_[h];
                keys_[h] = kTomb;
                if (edges_.size() > 1) {
                    edges_[i] = edges_.back();
                    if (i + 1 != edges_.size()) {
                        slots_[Find(Key(edges_[i].a, edges_[i].b))] = static_cast<std::uint32_t>(i);
                    }
                }
                edges_.pop_back();
                return;
            }
            if (k == kEmpty) {
                const std::size_t at = free != kNone ? free : h;
                keys_[at] = key;
                slots_[at] = static_cast<std::uint32_t>(edges_.size());
                edges_.push_back({a, b});
                return;
            }
            if (k == kTomb && free == kNone) {
                free = h;
            }
        }
    }
    const std::vector<Edge>& Edges() const { return edges_; }

private:
    static constexpr std::uint64_t kEmpty = ~0ull;
    static constexpr std::uint64_t kTomb = ~0ull - 1;
    static constexpr std::size_t kNone = ~std::size_t{0};
    static std::uint32_t Key(std::uint16_t a, std::uint16_t b) {
        return a < b ? (static_cast<std::uint32_t>(a) << 16) | b : (static_cast<std::uint32_t>(b) << 16) | a;
    }
    static std::size_t Hash(std::uint32_t key) { return static_cast<std::size_t>((key * 0x9E3779B1u) >> 7); }
    std::size_t Find(std::uint32_t key) const {
        std::size_t h = Hash(key) & mask_;
        while (keys_[h] != key) {
            h = (h + 1) & mask_;
        }
        return h;
    }
    std::vector<Edge> edges_;
    std::vector<std::uint64_t> keys_;
    std::vector<std::uint32_t> slots_;
    std::size_t mask_{};
};

// The scratch of one BuildVolume call, kept per thread (the host builds volumes on workers).
struct VolumeScratch {
    std::vector<Vector3> local, world;
    EdgeList edges;
};

Vector3 Add(const Vector3& a, const Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

}  // namespace

bool Enabled(std::int32_t fxQuality, std::int32_t frameBufferDepth) {
    return fxQuality >= 1 && frameBufferDepth >= 32;
}

Vector3 LightDirection(float shadowFrontX, float shadowFrontY) {
    // 0x53C168: FLD, FADD ST0,ST0 for each of x and y; z is -1.5 (0xBFC00000).
    return Normalise({shadowFrontX + shadowFrontX, shadowFrontY + shadowFrontY, -1.5f});
}

float SphereDistanceMeasure(const Matrix& entity, const Vector3& sphereCentre, float sphereRadius,
    const Vector3& camera) {
    // CEntity::TransformFromObjectSpace: operator*(CMatrix, CVector) (0x59C890).
    const Vector3 c = TransformPoint(entity, sphereCentre);
    const float dx = camera.x - c.x;
    const float dy = camera.y - c.y;
    const float dz = camera.z - c.z;
    // 0x711199: (dz * dz + dy * dy) + dx * dx.
    const float d = std::sqrt(dz * dz + dy * dy + dx * dx);
    const float sign = d < sphereRadius ? -1.0f : 1.0f;  // 0x858C1C, 0x858624
    const float e = d - sphereRadius;
    return sign * e * e;
}

std::uint8_t DarkeningAlpha(std::int16_t shadowStrength, std::int16_t lightShadowStrength) {
    const std::uint32_t value = static_cast<std::uint32_t>(static_cast<std::uint16_t>(shadowStrength)) |
        (static_cast<std::uint32_t>(static_cast<std::uint16_t>(lightShadowStrength)) << 16);
    return static_cast<std::uint8_t>((value * 50u) >> 8);
}

float VehicleExtrusion(std::int32_t vehicleSubType) {
    return vehicleSubType == 4 || vehicleSubType == 3 ? 40.0f : 5.0f;
}

void BuildVolume(const ShadowMesh& mesh, const Matrix& entity, const Vector3& light, float extrusion,
    std::vector<Vector3>& out, std::vector<float>* reach) {
    out.clear();
    if (reach) {
        reach->clear();
    }
    if (!mesh.vertices || !mesh.triangles) {
        return;
    }
    const auto& vertices = *mesh.vertices;
    const auto& triangles = *mesh.triangles;
    const std::size_t capacity = triangles.size() * 15;
    const Matrix inverse = Invert(entity);
    const Vector3 origin = TransformPoint(inverse, Vector3{0.0f, 0.0f, 0.0f});
    const Vector3 lit = TransformPoint(inverse, light);
    const Vector3 l{lit.x - origin.x, lit.y - origin.y, lit.z - origin.z};

    thread_local VolumeScratch scratch;
    std::vector<Vector3>& local = scratch.local;
    std::vector<Vector3>& world = scratch.world;
    local.resize(vertices.size());
    world.resize(vertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        local[i] = {static_cast<float>(vertices[i].x) * kVertexScale,
            static_cast<float>(vertices[i].y) * kVertexScale, static_cast<float>(vertices[i].z) * kVertexScale};
        world[i] = RwTransformPoint(entity, local[i]);
    }
    const Vector3 move{light.x * extrusion, light.y * extrusion, light.z * extrusion};
    EdgeList& edges = scratch.edges;
    edges.Reset(triangles.size());
    bool full = false;
    for (const ColTriangle& t : triangles) {
        const Vector3& a = local[t.a];
        const Vector3& b = local[t.b];
        const Vector3& c = local[t.c];
        const float cax = c.x - a.x;
        const float nx = (c.z - a.z) * (b.y - a.y) - (c.y - a.y) * (b.z - a.z);
        const float ny = cax * (b.z - a.z) - (c.z - a.z) * (b.x - a.x);
        const float nz = (c.y - a.y) * (b.x - a.x) - cax * (b.y - a.y);
        // 0x71068D: (nz * lz + ny * ly) + nx * lx, compared with 0 (0x858B50).
        const float dot = nz * l.z + ny * l.y + nx * l.x;
        if (out.size() + 3 >= capacity) {
            full = true;
            break;
        }
        if (dot < 0.0f) {
            out.push_back(Add(world[t.a], move));
            out.push_back(Add(world[t.c], move));
            out.push_back(Add(world[t.b], move));
            if (reach) {
                reach->insert(reach->end(), 3, extrusion);
            }
        } else {
            edges.Toggle(t.a, t.b);
            edges.Toggle(t.b, t.c);
            edges.Toggle(t.c, t.a);
            out.push_back(world[t.a]);
            out.push_back(world[t.c]);
            out.push_back(world[t.b]);
            if (reach) {
                reach->insert(reach->end(), 3, 0.0f);
            }
        }
    }
    if (full) {
        return;
    }
    for (const Edge& e : edges.Edges()) {
        if (out.size() + 6 >= capacity) {
            break;
        }
        const Vector3& p0 = world[e.a];
        const Vector3& p1 = world[e.b];
        out.push_back(p0);
        out.push_back(p1);
        out.push_back(Add(p0, move));
        out.push_back(p1);
        out.push_back(Add(p1, move));
        out.push_back(Add(p0, move));
        if (reach) {
            const float side[6] = {0.0f, 0.0f, extrusion, 0.0f, extrusion, extrusion};
            reach->insert(reach->end(), side, side + 6);
        }
    }
}

std::int32_t CloseShadowMeshHoles(std::vector<ColTriangle>& triangles) {
    std::map<std::pair<std::uint16_t, std::uint16_t>, std::int32_t> directed;
    for (const ColTriangle& t : triangles) {
        ++directed[{t.a, t.b}];
        ++directed[{t.b, t.c}];
        ++directed[{t.c, t.a}];
    }
    // A boundary edge: more triangles have it than its reverse. Each vertex may start one.
    std::map<std::uint16_t, std::uint16_t> next;
    for (const auto& [edge, count] : directed) {
        const auto reverse = directed.find({edge.second, edge.first});
        const std::int32_t unpaired = count - (reverse != directed.end() ? reverse->second : 0);
        if (unpaired <= 0) {
            continue;
        }
        if (unpaired > 1 || !next.emplace(edge.first, edge.second).second) {
            return 0;
        }
    }
    std::vector<std::vector<std::uint16_t>> loops;
    std::set<std::uint16_t> used;
    for (const auto& [start, unusedNext] : next) {
        if (used.count(start)) {
            continue;
        }
        std::vector<std::uint16_t> loop;
        std::uint16_t v = start;
        do {
            if (!used.insert(v).second) {
                return 0;
            }
            loop.push_back(v);
            const auto found = next.find(v);
            if (found == next.end()) {
                return 0;
            }
            v = found->second;
        } while (v != start);
        if (loop.size() < 3) {
            return 0;
        }
        loops.push_back(std::move(loop));
    }
    std::int32_t added = 0;
    for (const auto& loop : loops) {
        // The loop runs v0 -> v1 -> ...; the fan (v0, v[i + 1], v[i]) holds every reverse edge.
        for (std::size_t i = 1; i + 1 < loop.size(); ++i) {
            ColTriangle t;
            t.a = loop[0];
            t.b = loop[i + 1];
            t.c = loop[i];
            triangles.push_back(t);
            ++added;
        }
    }
    return added;
}

std::vector<std::int32_t> SectorEntities(CollisionWorld& world, const Vector3& camera) {
    constexpr float kRange = 50.0f;  // 0x858B40
    const auto clampLow = [](std::int32_t v) { return v < 1 ? 0 : v; };
    const auto clampHigh = [](std::int32_t v) { return v < 0x77 ? v : 0x77; };
    const std::int32_t x0 = clampLow(CollisionWorld::SectorX(camera.x - kRange));
    const std::int32_t y0 = clampLow(CollisionWorld::SectorY(camera.y - kRange));
    const std::int32_t x1 = clampHigh(CollisionWorld::SectorX(camera.x + kRange));
    const std::int32_t y1 = clampHigh(CollisionWorld::SectorY(camera.y + kRange));
    std::vector<std::int32_t> out;
    world.AdvanceScanCode();
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            for (const std::int32_t e : world.SectorBuildings(x, y)) {
                if (world.TakeScan(e)) {
                    out.push_back(e);
                }
            }
            for (const std::int32_t e : world.RepeatSectorObjects(x, y)) {
                if (world.TakeScan(e)) {
                    out.push_back(e);
                }
            }
        }
    }
    return out;
}

Pool::Pool() {
    Clear();
}

void Pool::Clear() {
    for (int i = 0; i < kSize; ++i) {
        entries_[static_cast<std::size_t>(i)] = {};
        nodes_[static_cast<std::size_t>(i)] = {i + 1 < kSize ? i + 1 : -1, i - 1};
    }
    free_ = 0;
    active_ = -1;
    frame_ = 0;
    counter_ = 0;
}

void Pool::Unlink(int& head, int index) {
    Node& n = nodes_[static_cast<std::size_t>(index)];
    if (n.prev == -1) {
        head = n.next;
        if (head != -1) {
            nodes_[static_cast<std::size_t>(head)].prev = -1;
        }
    } else if (n.next == -1) {
        nodes_[static_cast<std::size_t>(n.prev)].next = -1;
    } else {
        nodes_[static_cast<std::size_t>(n.next)].prev = n.prev;
        nodes_[static_cast<std::size_t>(n.prev)].next = n.next;
    }
}

void Pool::PushFront(int& head, int index) {
    Node& n = nodes_[static_cast<std::size_t>(index)];
    n.next = head;
    n.prev = -1;
    head = index;
    if (n.next != -1) {
        nodes_[static_cast<std::size_t>(n.next)].prev = index;
    }
}

bool Pool::Has(std::uint64_t entity) const {
    for (int i = active_; i != -1; i = nodes_[static_cast<std::size_t>(i)].next) {
        if (entries_[static_cast<std::size_t>(i)].entity == entity) {
            return true;
        }
    }
    return false;
}

// FUN_00711280: the first free entry, given the entity and the shadow triangle count.
bool Pool::Create(const Candidate& c, Kind kind) {
    if (free_ == -1 || c.state.shadowTriangles <= 0) {
        return false;
    }
    const int index = free_;
    ShadowObject& e = entries_[static_cast<std::size_t>(index)];
    e.entity = c.entity;
    e.kind = kind;
    e.triangleCount = c.state.shadowTriangles;
    e.volume.clear();
    Unlink(free_, index);
    PushFront(active_, index);
    return true;
}

// CStencilShadowObject::Destroy: back to the free list.
void Pool::Destroy(int index) {
    entries_[static_cast<std::size_t>(index)] = {};
    Unlink(active_, index);
    PushFront(free_, index);
}

std::vector<int> Pool::List() const {
    std::vector<int> list;
    for (int i = active_; i != -1; i = nodes_[static_cast<std::size_t>(i)].next) {
        list.push_back(i);
    }
    return list;
}

std::vector<int> Pool::RebuildList() {
    std::vector<int> rebuild;
    std::uint8_t objects = 0;
    for (int i = active_; i != -1; i = nodes_[static_cast<std::size_t>(i)].next) {
        if (entries_[static_cast<std::size_t>(i)].kind == Kind::Object) {
            if ((objects & 3) == counter_) {
                rebuild.push_back(i);
            }
            objects = static_cast<std::uint8_t>(objects + 1);
        } else {
            rebuild.push_back(i);
        }
    }
    counter_ = static_cast<std::uint8_t>((counter_ + 1) & 3);
    return rebuild;
}

}  // namespace sa::stencil
