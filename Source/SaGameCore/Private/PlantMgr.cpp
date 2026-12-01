#include "PlantMgr.h"

#include "MapData.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <string>

// Ported from gta_sa.exe 1.0 US (docs/notes/plants.ru.md). gta-reversed (pinned
// _refs/gta-reversed-pinned) is a name map only; the executable's instructions decide the order
// of operations, and the note lists where the two differ.

namespace sa::plants {

namespace {

float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

const float kRandUnit = B(0x38000100u);  // 1 / 32767 (0x858C7C)
const float kThird = B(0x3EAAAAABu);     // 0x859040
const float kEntityDistanceSq = 115600.0f; // PROC_OBJECTS_MAX_DISTANCE squared (0x86BF20)
constexpr std::int32_t kAreaEverywhere = 13;

std::int32_t Ftol(float v) { return static_cast<std::int32_t>(v); }

// CMatrix::CopyToRwMatrix and RwV3dTransformPoint (0x7ED730) as FUN_0054EEF0 transforms points:
// x = ((vx * right.x + vy * up.x) + vz * at.x) + pos.x, RW up and at being CMatrix forward and up.
Vector3 RwTransformPoint(const Matrix& m, const Vector3& v) {
    return {v.x * m.right.x + v.y * m.forward.x + v.z * m.up.x + m.position.x,
            v.x * m.right.y + v.y * m.forward.y + v.z * m.up.y + m.position.y,
            v.x * m.right.z + v.y * m.forward.z + v.z * m.up.z + m.position.z};
}

// CCollisionData::GetTrianglePoint (0x40F5E0).
Vector3 TrianglePoint(const ColModel& model, std::uint16_t index) {
    return model.Vertex(index);
}

// atol / atof of a strtok token as the executable's CRT reads it.
std::int32_t Atol(const std::string& s) { return static_cast<std::int32_t>(std::strtol(s.c_str(), nullptr, 10)); }
float Atof(const std::string& s) { return static_cast<float>(std::strtod(s.c_str(), nullptr)); }

}

// --- CPlantSurfPropMgr ----------------------------------------------------------------------------

// 0x5DD6C0 and 0x5DD3B0.
bool SurfPropMgr::Load(std::string_view text, std::string* error) {
    allocated = 0;
    index.fill(-1);
    props.fill(SurfProp{});
    std::size_t lineNumber = 0;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        const std::string_view raw = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        ++lineNumber;
        const std::string line = LoadLine(raw);
        if (line == ";the end") {
            break;
        }
        if (!line.empty() && line[0] == ';') {
            continue;
        }
        // strtok(line, " \t"): an empty line yields no token and the field count check fails.
        std::vector<std::string> tokens;
        std::size_t p = 0;
        while (p < line.size()) {
            while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
            if (p >= line.size()) break;
            std::size_t q = p;
            while (q < line.size() && line[q] != ' ' && line[q] != '\t') ++q;
            tokens.push_back(line.substr(p, q - p));
            p = q;
        }
        SurfProp* prop = nullptr;
        PlantData* plant = nullptr;
        std::size_t field = 0;
        for (const std::string& token : tokens) {
            switch (field) {
            case 0: {
                const std::uint32_t surface = SurfaceInfos::GetSurfaceIdFromName(token);
                if (static_cast<std::int16_t>(surface) == 0) {
                    if (error) *error = "Unknown surface name '" + token + "' in plants.dat (line " +
                                        std::to_string(lineNumber) + ")";
                    return false;
                }
                if (surface < kSurfaceIds && index[surface] >= 0) {
                    prop = &props[static_cast<std::size_t>(index[surface])];
                } else {
                    if (allocated > 0x38) {
                        if (error) *error = "plants.dat: too many surfaces";
                        return false;
                    }
                    index[surface] = static_cast<std::int16_t>(allocated);
                    prop = &props[static_cast<std::size_t>(allocated++)];
                }
                break;
            }
            case 1: {
                std::uint16_t pcd = static_cast<std::uint16_t>(Atol(token));
                if (pcd > 2) pcd = 0;
                plant = &prop->plants[pcd];
                break;
            }
            case 2: prop->slotId = static_cast<std::uint16_t>(Atol(token)); break;
            case 3: plant->modelId = static_cast<std::uint16_t>(Atol(token)); break;
            case 4: plant->uvOffset = static_cast<std::uint16_t>(Atol(token)); break;
            case 5: plant->red = static_cast<std::uint8_t>(Atol(token)); break;
            case 6: plant->green = static_cast<std::uint8_t>(Atol(token)); break;
            case 7: plant->blue = static_cast<std::uint8_t>(Atol(token)); break;
            case 8: plant->intensity = static_cast<std::uint8_t>(Atol(token)); break;
            case 9: plant->intensityVariation = static_cast<std::uint8_t>(Atol(token)); break;
            case 10: plant->alpha = static_cast<std::uint8_t>(Atol(token)); break;
            case 11: plant->scaleXY = Atof(token); break;
            case 12: plant->scaleZ = Atof(token); break;
            case 13: plant->scaleVariationXY = Atof(token); break;
            case 14: plant->scaleVariationZ = Atof(token); break;
            case 15: plant->windBendingScale = Atof(token); break;
            case 16: plant->windBendingVariation = Atof(token); break;
            case 17: plant->density = Atof(token); break;
            default: break;
            }
            ++field;
        }
        if (field < 18) {
            if (error) *error = "plants.dat: line " + std::to_string(lineNumber) + " has " + std::to_string(field) + " fields";
            return false;
        }
    }
    return true;
}

const SurfProp* SurfPropMgr::Get(std::uint32_t surface) const {
    if (surface >= kSurfaceIds || index[surface] < 0) {
        return nullptr;
    }
    return &props[static_cast<std::size_t>(index[surface])];
}

// --- helpers --------------------------------------------------------------------------------------

PlantSurfaces PlantSurfaces::From(const SurfaceInfos& infos) {
    PlantSurfaces s;
    for (std::uint32_t id = 0; id < 256; ++id) {
        s.plants[id] = infos.CreatesPlants(id);
        s.objects[id] = infos.CreatesObjects(id);
    }
    return s;
}

// 0x5DB650.
bool PlantFriendly(const ColModel& model, const PlantSurfaces& surfaces) {
    for (const ColTriangle& t : model.triangles) {
        if (surfaces.plants[t.material] || surfaces.objects[t.material]) {
            return true;
        }
    }
    return false;
}

// 0x5DC210.
float PlantDensity(const Vector3& v1, const Vector3& v2, const Vector3& v3) {
    const Vector3 a{v2.x - v1.x, v2.y - v1.y, v2.z - v1.z};
    const Vector3 b{v3.x - v1.x, v3.y - v1.y, v3.z - v1.z};
    // CrossProduct (0x59C730).
    const float x = b.z * a.y - a.z * b.y;
    const float y = a.z * b.x - b.z * a.x;
    const float z = a.x * b.y - b.x * a.y;
    return std::sqrt(z * z + y * y + x * x) * 0.5f;
}

// 0x5DAB00.
Vector3 GenPointInTriangle(const Vector3& v1, const Vector3& v2, const Vector3& v3, float a, float b) {
    if (a + b > 1.0f) {
        a = 1.0f - a;
        b = 1.0f - b;
    }
    const float w = 1.0f - a - b;
    return {w * v1.x + a * v2.x + b * v3.x, w * v1.y + a * v2.y + b * v3.y, w * v1.z + a * v2.z + b * v3.z};
}

// --- pools ----------------------------------------------------------------------------------------

void PlantMgr::Configure(const PlantDrawOptions& options) {
    options_ = options;
    options_.poolSize = std::clamp(options_.poolSize, 1, kLocTrisMax);
    farDist = options_.farDist;
    poolDistanceSq_ = options_.poolDistance * options_.poolDistance;
    ReloadConfig();
}

void PlantMgr::StepAppear() {
    for (int i = 0; i < options_.poolSize; ++i) {
        LocTri& t = locTris[static_cast<std::size_t>(i)];
        t.appear = static_cast<std::uint8_t>(std::min(255, t.appear + 16));
    }
}

std::int32_t PlantMgr::UsedLocTris() const {
    std::int32_t unused = 0;
    for (std::int16_t i = unusedLocTri; i >= 0; i = locTris[static_cast<std::size_t>(i)].next) {
        ++unused;
    }
    return options_.poolSize - unused;
}

// 0x5DD780.
void PlantMgr::ReloadConfig() {
    closeLocTri.fill(-1);
    unusedLocTri = 0;
    const int size = options_.poolSize;
    for (int i = 0; i < size; ++i) {
        LocTri& t = locTris[static_cast<std::size_t>(i)];
        t = LocTri{};
        t.prev = static_cast<std::int16_t>(i - 1);
        t.next = static_cast<std::int16_t>(i + 1 < size ? i + 1 : -1);
    }
    closeEntry = -1;
    unusedEntry = 0;
    for (int i = 0; i < kColEntities; ++i) {
        ColEntEntry& e = entries[i];
        e = ColEntEntry{};
        e.prev = static_cast<std::int16_t>(i - 1);
        e.next = static_cast<std::int16_t>(i + 1 < kColEntities ? i + 1 : -1);
    }
}

// 0x5DB590.
void PlantMgr::MoveLocTri(std::int16_t& fromHead, std::int16_t& toHead, std::int16_t index) {
    LocTri& t = locTris[static_cast<std::size_t>(index)];
    if (t.prev >= 0) {
        if (t.next >= 0) {
            locTris[static_cast<std::size_t>(t.next)].prev = t.prev;
            locTris[static_cast<std::size_t>(t.prev)].next = t.next;
        } else {
            locTris[static_cast<std::size_t>(t.prev)].next = -1;
        }
    } else {
        fromHead = t.next;
        if (fromHead >= 0) {
            locTris[static_cast<std::size_t>(fromHead)].prev = -1;
        }
    }
    t.next = toHead;
    t.prev = -1;
    toHead = index;
    if (t.next >= 0) {
        locTris[static_cast<std::size_t>(t.next)].prev = index;
    }
}

std::int16_t& PlantMgr::LocTriHead(const LocTri& t) {
    if (!t.createsObjects || t.createsPlants) {
        const SurfProp* prop = surfProps.Get(t.surface);
        return closeLocTri[prop ? prop->slotId & 3 : 0];
    }
    return closeLocTri[3];
}

// 0x5DC290.
bool PlantMgr::AddLocTri(std::int16_t index, const Vector3& p1, const Vector3& p2, const Vector3& p3,
                         std::uint8_t surface, std::uint8_t lighting, bool createsPlants, bool createsObjects,
                         CrtRandom& random) {
    LocTri& t = locTris[static_cast<std::size_t>(index)];
    t.v1 = p1;
    t.v2 = p2;
    t.v3 = p3;
    t.lighting = lighting;
    t.surface = surface;
    t.createsPlants = createsPlants;
    t.createsObjects = createsObjects;
    t.createdObjects = false;
    t.appear = options_.fadeIn ? 0 : 255;
    t.center = {(p2.x + p1.x + p3.x) * kThird, (p2.y + p1.y + p3.y) * kThird, (p2.z + p1.z + p3.z) * kThird};
    const float dx = t.center.x - t.v1.x, dy = t.center.y - t.v1.y, dz = t.center.z - t.v1.z;
    t.sphereRadius = std::sqrt(dz * dz + dy * dy + dx * dx) * 1.75f;
    if (!t.createsObjects || t.createsPlants) {
        const SurfProp* prop = surfProps.Get(surface);
        static const SurfProp kNone{};
        if (!prop) {
            prop = &kNone; // the executable reads through a null pointer here
        }
        const float area = PlantDensity(t.v1, t.v2, t.v3);
        const std::uint16_t c0 = static_cast<std::uint16_t>(Ftol(area * prop->plants[0].density));
        const std::uint16_t c1 = static_cast<std::uint16_t>(Ftol(area * prop->plants[1].density));
        const std::uint16_t c2 = static_cast<std::uint16_t>(Ftol(area * prop->plants[2].density));
        if (static_cast<std::uint32_t>(c2) + c1 + c0 != 0) {
            t.seed[0] = static_cast<float>(random.Next()) * kRandUnit;
            t.seed[1] = static_cast<float>(random.Next()) * kRandUnit;
            t.seed[2] = static_cast<float>(random.Next()) * kRandUnit;
            t.maxNumPlants = {c0, c1, c2};
            MoveLocTri(unusedLocTri, closeLocTri[prop->slotId & 3], index);
            return true;
        }
        if (!t.createsObjects) {
            return false;
        }
        t.createsPlants = false;
    }
    MoveLocTri(unusedLocTri, closeLocTri[3], index);
    return true;
}

// 0x5DB6D0.
void PlantMgr::ReleaseLocTri(std::int16_t index) {
    LocTri& t = locTris[static_cast<std::size_t>(index)];
    t.maxNumPlants = {0, 0, 0};
    // ProcObjectMan_c::ProcessTriangleRemoved for created objects: procedural objects are not ported.
    const bool plantList = !t.createsObjects || t.createsPlants;
    std::int16_t& head = LocTriHead(t);
    if (t.prev >= 0) {
        if (t.next >= 0) {
            locTris[static_cast<std::size_t>(t.next)].prev = t.prev;
            locTris[static_cast<std::size_t>(t.prev)].next = t.next;
        } else {
            locTris[static_cast<std::size_t>(t.prev)].next = -1;
        }
    } else {
        head = t.next;
        if (head >= 0) {
            locTris[static_cast<std::size_t>(head)].prev = -1;
        }
    }
    t.next = unusedLocTri;
    t.prev = -1;
    unusedLocTri = index;
    if (t.next >= 0) {
        locTris[static_cast<std::size_t>(t.next)].prev = index;
    }
    t.surface = plantList ? 0xFF : 0xFE;
    t.createsPlants = false;
    t.createsObjects = false;
    t.createdObjects = false;
}

// 0x5DB7D0.
bool PlantMgr::AddEntry(std::int16_t index, std::int32_t entity, const PlantWorld& world) {
    ColEntEntry& e = entries[static_cast<std::size_t>(index)];
    e.entity = entity;
    const ColModel* col = world.Col(entity);
    if (!col || col->triangles.empty()) {
        return false;
    }
    e.numTriangles = static_cast<std::uint16_t>(col->triangles.size());
    e.objects.assign(e.numTriangles, -1);
    if (e.prev >= 0) {
        if (e.next >= 0) {
            entries[static_cast<std::size_t>(e.next)].prev = e.prev;
            entries[static_cast<std::size_t>(e.prev)].next = e.next;
        } else {
            entries[static_cast<std::size_t>(e.prev)].next = -1;
        }
    } else {
        unusedEntry = e.next;
        if (unusedEntry >= 0) {
            entries[static_cast<std::size_t>(unusedEntry)].prev = -1;
        }
    }
    e.next = closeEntry;
    e.prev = -1;
    closeEntry = index;
    if (e.next >= 0) {
        entries[static_cast<std::size_t>(e.next)].prev = index;
    }
    return true;
}

// 0x5DB8A0.
void PlantMgr::ReleaseEntry(std::int16_t index) {
    ColEntEntry& e = entries[static_cast<std::size_t>(index)];
    if (!e.objects.empty() || e.numTriangles != 0) {
        for (std::int16_t& tri : e.objects) {
            if (tri >= 0) {
                ReleaseLocTri(tri);
            }
        }
        e.objects.clear();
        e.numTriangles = 0;
    }
    e.entity = -1;
    if (e.prev >= 0) {
        if (e.next >= 0) {
            entries[static_cast<std::size_t>(e.next)].prev = e.prev;
            entries[static_cast<std::size_t>(e.prev)].next = e.next;
        } else {
            entries[static_cast<std::size_t>(e.prev)].next = -1;
        }
    } else {
        closeEntry = e.next;
        if (closeEntry >= 0) {
            entries[static_cast<std::size_t>(closeEntry)].prev = -1;
        }
    }
    e.next = unusedEntry;
    e.prev = -1;
    unusedEntry = index;
    if (e.next >= 0) {
        entries[static_cast<std::size_t>(e.next)].prev = index;
    }
}

// --- Update ---------------------------------------------------------------------------------------

namespace {

// 0x5DBE40: the distance from the camera to the collision's bounding sphere, squared.
float DistanceSqToEntity(const PlantWorld& world, std::int32_t entity, const Vector3& camera) {
    const ColModel* col = world.Col(entity);
    if (!col) {
        return 0.0f;
    }
    const Vector3 c = TransformPoint(world.EntityMatrix(entity), col->sphereCentre);
    const float dx = camera.x - c.x, dy = camera.y - c.y, dz = camera.z - c.z;
    float d = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (col->sphereRadius < d) {
        d = d - col->sphereRadius;
    }
    return d * d;
}

// The sector of a coordinate in _ColEntityCache_Update: ftol(floor(v * 0.02 + 60)), clamped.
std::int32_t SectorOf(float v, bool lowEnd) {
    const float s = v * 0.02f + 60.0f;
    const std::int32_t i = Ftol(static_cast<float>(std::floor(static_cast<double>(s))));
    if (lowEnd) {
        return i < 1 ? 0 : i;
    }
    return i < 0x77 ? i : 0x77;
}

}

// 0x5DC510.
void PlantMgr::ColEntityCacheUpdate(const Vector3& camera, bool fast, const PlantWorld& world, std::int32_t currArea) {
    if (fast) {
        for (std::int16_t e = closeEntry; e >= 0;) {
            const std::int16_t next = entries[static_cast<std::size_t>(e)].next;
            if (!world.Exists(entries[static_cast<std::size_t>(e)].entity)) {
                ReleaseEntry(e);
            }
            e = next;
        }
        return;
    }
    for (std::int16_t e = closeEntry; e >= 0;) {
        const std::int16_t next = entries[static_cast<std::size_t>(e)].next;
        const std::int32_t entity = entries[static_cast<std::size_t>(e)].entity;
        if (!world.Exists(entity) || DistanceSqToEntity(world, entity, camera) > kEntityDistanceSq ||
            (world.AreaCode(entity) != currArea && world.AreaCode(entity) != kAreaEverywhere)) {
            ReleaseEntry(e);
        }
        e = next;
    }
    if (unusedEntry < 0) {
        return;
    }
    const std::int32_t x0 = SectorOf(camera.x - 340.0f, true);
    const std::int32_t y0 = SectorOf(camera.y - 340.0f, true);
    const std::int32_t x1 = SectorOf(camera.x + 340.0f, false);
    const std::int32_t y1 = SectorOf(camera.y + 340.0f, false);
    // CWorld::AdvanceCurrentScanCode: an entity in several sectors is looked at once.
    std::vector<std::int32_t> seen;
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            const std::int32_t sx = x < 0 ? 0 : (x > 0x76 ? 0x77 : x);
            const std::int32_t sy = y < 0 ? 0 : (y > 0x76 ? 0x77 : y);
            for (const std::int32_t entity : world.SectorBuildings(sx, sy)) {
                if (world.IsProcObject(entity)) {
                    continue;
                }
                bool already = false;
                for (const std::int32_t s : seen) {
                    if (s == entity) {
                        already = true;
                        break;
                    }
                }
                if (already) {
                    continue;
                }
                seen.push_back(entity);
                const std::int32_t area = world.AreaCode(entity);
                if (area != currArea && area != kAreaEverywhere) {
                    continue;
                }
                if (!world.PlantFriendlyAtomic(entity)) {
                    continue;
                }
                bool cached = false;
                for (std::int16_t e = closeEntry; e >= 0; e = entries[static_cast<std::size_t>(e)].next) {
                    if (entries[static_cast<std::size_t>(e)].entity == entity) {
                        cached = true;
                        break;
                    }
                }
                if (cached) {
                    continue;
                }
                if (DistanceSqToEntity(world, entity, camera) <= kEntityDistanceSq) {
                    if (unusedEntry < 0) {
                        return;
                    }
                    AddEntry(unusedEntry, entity, world);
                    if (unusedEntry < 0) {
                        return;
                    }
                }
            }
        }
    }
}

// 0x5DC8B0.
void PlantMgr::AddLocTris(std::int16_t entryIndex, const Vector3& cam, std::uint32_t skipMask, std::int32_t first,
                          std::int32_t last, const PlantWorld& world, const PlantSurfaces& surfaces,
                          CrtRandom& random) {
    ColEntEntry& entry = entries[static_cast<std::size_t>(entryIndex)];
    const ColModel* col = world.Col(entry.entity);
    if (!col) {
        return;
    }
    for (std::int32_t i = first; i <= last; ++i) {
        if (!(skipMask == kSkipMaskAll || skipMask == (static_cast<std::uint32_t>(i) & 7))) {
            continue;
        }
        if (entry.objects[static_cast<std::size_t>(i)] >= 0 || unusedLocTri < 0) {
            continue;
        }
        const ColTriangle& tri = col->triangles[static_cast<std::size_t>(i)];
        const Matrix m = world.EntityMatrix(entry.entity);
        const Vector3 v0 = RwTransformPoint(m, TrianglePoint(*col, tri.a));
        const Vector3 v1 = RwTransformPoint(m, TrianglePoint(*col, tri.b));
        const Vector3 v2 = RwTransformPoint(m, TrianglePoint(*col, tri.c));
        const Vector3 c{(v2.x + v1.x + v0.x) * kThird, (v2.y + v1.y + v0.y) * kThird, (v2.z + (v1.z + v0.z)) * kThird};
        const Vector3 d0{cam.x - v0.x, cam.y - v0.y, cam.z - v0.z};
        const Vector3 d1{cam.x - v1.x, cam.y - v1.y, cam.z - v1.z};
        const Vector3 d2{cam.x - v2.x, cam.y - v2.y, cam.z - v2.z};
        const float dcz = cam.z - c.z;
        const auto mid = [](const Vector3& a, const Vector3& b) {
            const float hx = (a.x + b.x) * 0.5f;
            const float hy = (a.y + b.y) * 0.5f;
            const float sz = a.z + b.z;
            return hx * hx + hy * hy + sz * 0.5f * sz * 0.5f;
        };
        const bool near = d0.x * d0.x + d0.y * d0.y + d0.z * d0.z < poolDistanceSq_ ||
                          d1.x * d1.x + d1.y * d1.y + d1.z * d1.z < poolDistanceSq_ ||
                          d2.x * d2.x + d2.y * d2.y + d2.z * d2.z < poolDistanceSq_ ||
                          (cam.x - c.x) * (cam.x - c.x) + (cam.y - c.y) * (cam.y - c.y) + dcz * dcz < poolDistanceSq_ ||
                          mid(d1, d0) < poolDistanceSq_ || mid(d2, d1) < poolDistanceSq_ ||
                          mid(d2, d0) < poolDistanceSq_;
        if (!near) {
            continue;
        }
        const bool plants = surfaces.plants[tri.material];
        const bool objects = surfaces.objects[tri.material];
        if (!plants && !objects) {
            continue;
        }
        const std::int16_t added = unusedLocTri;
        if (!AddLocTri(added, v0, v1, v2, tri.material, tri.light, plants, objects, random)) {
            continue;
        }
        entry.objects[static_cast<std::size_t>(i)] = added;
        if (locTris[static_cast<std::size_t>(added)].createsObjects) {
            // ProcObjectMan_c::ProcessTriangleAdded: procedural objects are not ported, so no
            // object is ever made and a triangle that only makes objects is given back.
            if (!locTris[static_cast<std::size_t>(added)].createsPlants) {
                ReleaseLocTri(added);
                entry.objects[static_cast<std::size_t>(i)] = -1;
            }
        }
    }
}

// 0x5DBF20.
void PlantMgr::RemoveLocTris(std::int16_t entryIndex, const Vector3& cam, std::uint32_t skipMask, std::int32_t first,
                             std::int32_t last) {
    ColEntEntry& entry = entries[static_cast<std::size_t>(entryIndex)];
    for (std::int32_t i = first; i <= last; ++i) {
        std::int16_t& index = entry.objects[static_cast<std::size_t>(i)];
        if (!(skipMask == kSkipMaskAll || skipMask == (static_cast<std::uint32_t>(i) & 7)) || index < 0) {
            continue;
        }
        const LocTri& t = locTris[static_cast<std::size_t>(index)];
        const Vector3 d0{cam.x - t.v1.x, cam.y - t.v1.y, cam.z - t.v1.z};
        const Vector3 d1{cam.x - t.v2.x, cam.y - t.v2.y, cam.z - t.v2.z};
        const Vector3 d2{cam.x - t.v3.x, cam.y - t.v3.y, cam.z - t.v3.z};
        const auto mid = [](const Vector3& a, const Vector3& b) {
            const float hx = (a.x + b.x) * 0.5f;
            const float hy = (a.y + b.y) * 0.5f;
            const float hz = (a.z + b.z) * 0.5f;
            return hx * hx + hy * hy + hz * hz;
        };
        const float cx = cam.x - t.center.x, cy = cam.y - t.center.y, cz = cam.z - t.center.z;
        if (poolDistanceSq_ <= d0.y * d0.y + d0.x * d0.x + d0.z * d0.z &&
            poolDistanceSq_ <= d1.x * d1.x + d1.y * d1.y + d1.z * d1.z &&
            poolDistanceSq_ <= d2.x * d2.x + d2.y * d2.y + d2.z * d2.z &&
            poolDistanceSq_ <= cx * cx + cy * cy + cz * cz && poolDistanceSq_ <= mid(d1, d0) &&
            poolDistanceSq_ <= mid(d2, d1) && poolDistanceSq_ <= mid(d2, d0)) {
            ReleaseLocTri(index);
            index = -1;
        }
    }
}

// 0x5DCD80.
void PlantMgr::ProcessEntryCollisionDataSections(std::int16_t entryIndex, const Vector3& camera, std::uint32_t skipMask,
                                                 const PlantWorld& world, const PlantSurfaces& surfaces,
                                                 CrtRandom& random) {
    ColEntEntry& entry = entries[static_cast<std::size_t>(entryIndex)];
    const ColModel* col = world.Col(entry.entity);
    if (!col || static_cast<std::uint16_t>(col->triangles.size()) != entry.numTriangles || entry.numTriangles == 0) {
        return;
    }
    const std::int32_t last = static_cast<std::int32_t>(entry.numTriangles) - 1;
    RemoveLocTris(entryIndex, camera, skipMask, 0, last);
    if (col->faceGroups.empty()) {
        AddLocTris(entryIndex, camera, skipMask, 0, last, world, surfaces, random);
        return;
    }
    // The groups are read from the last one in memory back to the first.
    const Matrix m = world.EntityMatrix(entry.entity);
    for (std::size_t g = col->faceGroups.size(); g-- > 0;) {
        const ColFaceGroup& group = col->faceGroups[g];
        const Vector3 a = RwTransformPoint(m, group.min);
        const Vector3 b = RwTransformPoint(m, group.max);
        // CBox::Set and Recalc (0x40EDE0, 0x40EE70).
        const Vector3 lo{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
        const Vector3 hi{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
        ColSphere sphere;
        sphere.centre = camera;
        sphere.radius = 100.0f;
        if (TestSphereBox(sphere, lo, hi)) {
            AddLocTris(entryIndex, camera, skipMask, group.first, group.last, world, surfaces, random);
        }
    }
}

// 0x5DB3D0.
float PlantMgr::CalculateWindBending(std::uint32_t timeInMilliseconds, float wind, CrtRandom& random) {
    if (!windSeeded) {
        windSeeded = true;
        windSeed = static_cast<std::uint16_t>(random.Next());
    }
    static constexpr std::uint32_t kTreeWindOffsets[16] = {
        0x3F800000u, 0x3F000000u, 0x3E4CCCCDu, 0x3F333333u, 0x3ECCCCCDu, 0x3F800000u, 0x3F000000u, 0x3E99999Au,
        0x3E4CCCCDu, 0x3DCCCCCDu, 0x3F333333u, 0x3F19999Au, 0x3E99999Au, 0x3F800000u, 0x3F000000u, 0x3E4CCCCDu};
    if (0.5f <= wind) {
        const std::uint32_t u = windSeed + timeInMilliseconds * 8u;
        const float frac = static_cast<float>(u & 0xFFF) * B(0x39800000u);
        const std::uint32_t i = (u & 0xFFFF) >> 12;
        const float next = B(kTreeWindOffsets[(i + 1) & 15]);
        const float here = B(kTreeWindOffsets[i]);
        return (frac * next + (1.0f - frac) * here + 1.0f) * wind * B(0x3C75C28Fu);
    }
    const float angle = static_cast<float>(timeInMilliseconds & 0xFFF) * B(0x3AC8F5C3u);
    const double s = std::sin(static_cast<double>(angle));
    if (B(0x3E4CCCCDu) <= wind) {
        return static_cast<float>(s * static_cast<double>(B(0x3C03126Fu)));
    }
    return static_cast<float>(s * static_cast<double>(B(0x3BA3D70Au)));
}

// 0x5DCFA0.
void PlantMgr::Update(const Vector3& camera, const PlantWorld& world, const PlantSurfaces& surfaces,
                      std::uint32_t timeInMilliseconds, float wind, std::int32_t currArea, CrtRandom& random) {
    ++scanCode;
    cameraPosition = camera;
    // UpdateAmbientColor (0x5DB310) sets m_AmbientColor, which the plant drawing does not read.
    windBending = CalculateWindBending(timeInMilliseconds, wind, random);
    ++updateEntCache;
    ColEntityCacheUpdate(camera, (updateEntCache & 0x1F) != 0, world, currArea);
    const std::uint32_t skipMask = locTriSkipCounter & 7u;
    ++locTriSkipCounter;
    for (std::int16_t e = closeEntry; e >= 0; e = entries[static_cast<std::size_t>(e)].next) {
        ProcessEntryCollisionDataSections(e, camera, skipMask, world, surfaces, random);
    }
}

// --- Render ---------------------------------------------------------------------------------------

// 0x5DBAE0.
void PlantMgr::TriPlants(const RenderInputs& in, std::vector<TriPlant>& out) const {
    if (in.fxQuality == 0) {
        return;
    }
    for (std::int32_t slot = 0; slot < kSlots; ++slot) {
        for (std::int16_t i = closeLocTri[static_cast<std::size_t>(slot)]; i >= 0; i = locTris[static_cast<std::size_t>(i)].next) {
            const LocTri& t = locTris[static_cast<std::size_t>(i)];
            if (!t.createsPlants) {
                continue;
            }
            const SurfProp* prop = surfProps.Get(t.surface);
            if (!prop) {
                continue;
            }
            for (int k = 0; k < 3; ++k) {
                if (in.sphereVisible && !in.sphereVisible(t.center, t.sphereRadius)) {
                    continue;
                }
                const PlantData& p = prop->plants[static_cast<std::size_t>(k)];
                if (p.modelId == 0xFFFF) {
                    continue;
                }
                TriPlant tp;
                tp.v1 = t.v1;
                tp.v2 = t.v2;
                tp.v3 = t.v3;
                tp.center = t.center;
                tp.numPlants = static_cast<std::uint16_t>((t.maxNumPlants[static_cast<std::size_t>(k)] + 8) & 0xFFF8);
                tp.modelId = p.modelId;
                tp.scaleXY = p.scaleXY;
                tp.scaleZ = p.scaleZ;
                tp.slot = slot;
                tp.uvOffset = p.uvOffset;
                // tColLighting::GetCurrentLighting: day and night nibbles over 30, mixed by the
                // day and night balance, times 255.
                const float day = static_cast<float>(t.lighting & 0xF) * B(0x3D088889u);
                const float night = static_cast<float>(t.lighting >> 4) * B(0x3D088889u);
                const std::uint32_t mix =
                    static_cast<std::uint32_t>(Ftol((day * (1.0f - in.dnBalance) + night * in.dnBalance) * 255.0f)) & 0xFF;
                tp.red = static_cast<std::uint8_t>((p.red * mix) >> 8);
                tp.green = static_cast<std::uint8_t>((p.green * mix) >> 8);
                tp.blue = static_cast<std::uint8_t>((p.blue * mix) >> 8);
                // Deviation (fadeIn): the material alpha times the triangle's fade-in.
                tp.alpha = t.appear == 255 ? p.alpha : static_cast<std::uint8_t>(p.alpha * t.appear / 255);
                tp.baseAlpha = p.alpha;
                tp.intensity = p.intensity;
                tp.intensityVariation = p.intensityVariation;
                tp.seed = t.seed[static_cast<std::size_t>(k)];
                tp.scaleVariationXY = p.scaleVariationXY;
                tp.scaleVariationZ = p.scaleVariationZ;
                tp.windBendingScale = p.windBendingScale;
                tp.windBendingVariation = p.windBendingVariation;
                tp.locTri = i;
                out.push_back(tp);
            }
        }
    }
}

void PlantMgr::Render(const RenderInputs& in, std::vector<PlantInstance>& out, CrtRandom& random) const {
    std::vector<TriPlant> tris;
    TriPlants(in, tris);
    RenderTris(in, tris, random, [&out](std::size_t) { return &out; });
}

void PlantMgr::RenderTris(const RenderInputs& in, const std::vector<TriPlant>& tris, CrtRandom& random,
                          const std::function<std::vector<PlantInstance>*(std::size_t)>& target) const {
    std::size_t i = 0;
    while (i < tris.size()) {
        // One buffer: the triangles of one slot, at most 32 (gTriPlantBuf, 0xC02DE8).
        std::size_t end = i;
        while (end < tris.size() && end - i < 32 && tris[end].slot == tris[i].slot) {
            ++end;
        }
        const int saved = random.Next();
        for (std::size_t k = i; k < end; ++k) {
            if (std::vector<PlantInstance>* out = target(k)) {
                DrawTriPlant(tris[k], in.fxQuality, cameraPosition, closeDist, farDist, windBending, *out, options_.thinFrom);
            }
        }
        random.Seed(static_cast<std::uint32_t>(saved));
        i = end;
    }
}

// The distance alpha of DrawTriPlants (0x5DAD00).
std::int32_t TriPlantAlpha(const TriPlant& plant, std::int32_t fxQuality, const Vector3& camera, float farDist) {
    const float cx = plant.center.x - camera.x, cy = plant.center.y - camera.y, cz = plant.center.z - camera.z;
    const float camDist = std::sqrt(cz * cz + cy * cy + cx * cx);
    const float far = fxQuality >= 2 ? farDist : farDist * 0.5f;
    const float farEnd = far + 20.0f;
    if (!(camDist <= farEnd)) {
        return -1;
    }
    if (camDist < far) {
        return plant.alpha;
    }
    const float scaled = (farEnd - camDist) * static_cast<float>(static_cast<std::int32_t>(plant.alpha)) * 0.05f;
    float v = static_cast<float>(Ftol(static_cast<float>(std::floor(static_cast<double>(scaled)))));
    if (!(v < 255.0f)) {
        v = 255.0f;
    }
    v = static_cast<float>(Ftol(v));
    if (!(v > 0.0f)) {
        v = 0.0f;
    }
    return static_cast<std::uint8_t>(Ftol(v));
}

// 0x5DAD00.
float PlantThinAlpha(std::uint32_t j, float dist, float thinFrom, float farDist) {
    if (thinFrom <= 0.0f || (j & 7u) == 0) {
        return 1.0f;
    }
    const float span = farDist - thinFrom;
    const float start = (j & 1u) != 0 ? thinFrom : (j & 3u) != 0 ? thinFrom + span * 0.3f : thinFrom + span * 0.6f;
    return std::clamp((start + 10.0f - dist) * 0.1f, 0.0f, 1.0f);
}

void DrawTriPlant(const TriPlant& plant, std::int32_t fxQuality, const Vector3& camera, float closeDist, float farDist,
                  float windBending, std::vector<PlantInstance>& out, float thinFrom) {
    const std::int32_t drawn = TriPlantAlpha(plant, fxQuality, camera, farDist);
    if (drawn < 0) {
        return;
    }
    // srand(ftol(seed)): the C library's generator restarts for every triangle.
    CrtRandom random(static_cast<std::uint32_t>(Ftol(plant.seed)));
    const std::uint8_t alpha = static_cast<std::uint8_t>(drawn);
    float mult = static_cast<float>(plant.intensity);
    if (!(mult < 255.0f)) {
        mult = 255.0f;
    }
    const std::int32_t m = Ftol(mult) & 0xFFFF;
    const std::uint8_t red = static_cast<std::uint8_t>((plant.red * m) >> 8);
    const std::uint8_t green = static_cast<std::uint8_t>((plant.green * m) >> 8);
    const std::uint8_t blue = static_cast<std::uint8_t>((plant.blue * m) >> 8);
    for (std::uint32_t j = 0; j < plant.numPlants; ++j) {
        const float r1 = static_cast<float>(random.Next()) * kRandUnit;
        const float r2 = static_cast<float>(random.Next()) * kRandUnit;
        const Vector3 p = GenPointInTriangle(plant.v1, plant.v2, plant.v3, r1, r2);
        const float px = p.x - camera.x, py = p.y - camera.y, pz = p.z - camera.z;
        const float dist = std::sqrt(pz * pz + py * py + px * px);
        if (!(closeDist - 2.0f <= dist)) {
            random.Next();
            random.Next();
            random.Next();
            continue;
        }
        // Deviation (PlantDrawOptions::thinFrom): fewer plants far away, each fading by its distance;
        // the generator moves on as for a plant drawn, so the layout stays the executable's.
        const float thin = PlantThinAlpha(j, dist, thinFrom, fxQuality >= 2 ? farDist : farDist * 0.5f);
        if (thin <= 0.0f) {
            random.Next();
            random.Next();
            random.Next();
            continue;
        }
        PlantInstance inst;
        inst.slot = plant.slot;
        inst.modelId = plant.modelId;
        inst.uvOffset = plant.uvOffset;
        inst.position = p;
        inst.scaleXY = static_cast<float>(random.Next()) * kRandUnit * plant.scaleVariationXY + plant.scaleXY;
        inst.scaleZ = static_cast<float>(random.Next()) * kRandUnit * plant.scaleVariationZ + plant.scaleZ;
        const float variation = static_cast<float>(random.Next()) * kRandUnit * plant.windBendingVariation + 1.0f;
        inst.bend = variation * (windBending * plant.windBendingScale);
        inst.bendFactor = variation * plant.windBendingScale;
        inst.red = red;
        inst.green = green;
        inst.blue = blue;
        inst.alpha = thin >= 1.0f ? alpha : static_cast<std::uint8_t>(static_cast<float>(alpha) * thin);
        out.push_back(inst);
    }
}

}
