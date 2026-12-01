// The procedural plants against the executable: the fixture of tools/prepare_plants_oracle.py
// (CPlantMgr::Update and Render with CGrassRenderer run in Unicorn over generated worlds),
// compared bit for bit. Without a fixture only the behaviour checks below run.
#include "PlantMgr.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace sa;
using namespace sa::plants;

int failures{};
int records{};
std::map<std::string, int> printed;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (printed[what.substr(0, what.find_first_of(":\n "))]++ < 5) {
            std::cerr << "FAILED (record " << records << "): " << what << '\n';
        }
        ++failures;
    }
}

std::string Bits(float v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", std::bit_cast<std::uint32_t>(v));
    return buffer;
}

bool Same(float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); }

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& line) : in(line) {}
    std::string Word() {
        std::string w;
        if (!(in >> w)) throw std::runtime_error("fixture line ends early");
        return w;
    }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(Word(), nullptr, 16))); }
    std::int64_t I() { return std::stoll(Word()); }
    Vector3 V() {
        const float x = F();
        const float y = F();
        const float z = F();
        return {x, y, z};
    }
    void Expect(const char* token) {
        const std::string w = Word();
        if (w != token) throw std::runtime_error(std::string("malformed fixture, expected ") + token + " got " + w);
    }
};

struct Entity {
    std::int32_t area{};
    bool proc{}, friendly{};
    Matrix matrix;
    ColModel col;
    bool alive{true};
};

class World final : public PlantWorld {
public:
    std::map<std::int32_t, Entity> entities;
    std::map<std::pair<int, int>, std::vector<std::int32_t>> sectors;
    std::vector<std::int32_t> none;

    const std::vector<std::int32_t>& SectorBuildings(std::int32_t x, std::int32_t y) const override {
        const auto it = sectors.find({x, y});
        return it == sectors.end() ? none : it->second;
    }
    bool Exists(std::int32_t entity) const override {
        const auto it = entities.find(entity);
        return it != entities.end() && it->second.alive;
    }
    const ColModel* Col(std::int32_t entity) const override {
        const auto it = entities.find(entity);
        return it == entities.end() ? nullptr : &it->second.col;
    }
    Matrix EntityMatrix(std::int32_t entity) const override { return entities.at(entity).matrix; }
    std::int32_t AreaCode(std::int32_t entity) const override { return entities.at(entity).area; }
    bool IsProcObject(std::int32_t entity) const override { return entities.at(entity).proc; }
    bool PlantFriendlyAtomic(std::int32_t entity) const override { return entities.at(entity).friendly; }
    void Delete(std::int32_t id) {
        entities.at(id).alive = false;
        for (auto& [key, ids] : sectors) {
            std::erase(ids, id);
        }
    }
};

struct Case {
    PlantMgr mgr;
    World world;
    PlantSurfaces surfaces;
    CrtRandom random;
};

std::unique_ptr<Case> current;

void ReadCase(Reader& r) {
    current = std::make_unique<Case>();
    r.I();
    current->random.Seed(static_cast<std::uint32_t>(r.I()));
    current->mgr.updateEntCache = static_cast<std::uint8_t>(r.I());
    const auto flags = r.I();
    for (std::int64_t k = 0; k < flags; ++k) {
        const auto s = static_cast<std::size_t>(r.I());
        current->surfaces.plants[s] = r.I() != 0;
        current->surfaces.objects[s] = r.I() != 0;
    }
    current->mgr.surfProps.index.fill(-1);
    current->mgr.surfProps.allocated = 0;
}

void ReadProp(Reader& r) {
    SurfPropMgr& m = current->mgr.surfProps;
    const auto surface = static_cast<std::size_t>(r.I());
    SurfProp& p = m.props[static_cast<std::size_t>(m.allocated)];
    m.index[surface] = static_cast<std::int16_t>(m.allocated++);
    p.slotId = static_cast<std::uint16_t>(r.I());
    for (PlantData& d : p.plants) {
        d.modelId = static_cast<std::uint16_t>(r.I());
        d.uvOffset = static_cast<std::uint16_t>(r.I());
        d.red = static_cast<std::uint8_t>(r.I());
        d.green = static_cast<std::uint8_t>(r.I());
        d.blue = static_cast<std::uint8_t>(r.I());
        d.alpha = static_cast<std::uint8_t>(r.I());
        d.intensity = static_cast<std::uint8_t>(r.I());
        d.intensityVariation = static_cast<std::uint8_t>(r.I());
        d.scaleXY = r.F();
        d.scaleZ = r.F();
        d.scaleVariationXY = r.F();
        d.scaleVariationZ = r.F();
        d.density = r.F();
        d.windBendingScale = r.F();
        d.windBendingVariation = r.F();
    }
}

void ReadEntity(Reader& r) {
    const auto id = static_cast<std::int32_t>(r.I());
    Entity e;
    e.area = static_cast<std::int32_t>(r.I());
    e.proc = r.I() != 0;
    e.friendly = r.I() != 0;
    e.matrix.right = r.V();
    e.matrix.forward = r.V();
    e.matrix.up = r.V();
    e.matrix.position = r.V();
    e.col.boxMin = r.V();
    e.col.boxMax = r.V();
    e.col.sphereCentre = r.V();
    e.col.sphereRadius = r.F();
    const auto verts = r.I();
    for (std::int64_t k = 0; k < verts; ++k) {
        ColVertex v;
        v.x = static_cast<std::int16_t>(r.I());
        v.y = static_cast<std::int16_t>(r.I());
        v.z = static_cast<std::int16_t>(r.I());
        e.col.vertices.push_back(v);
    }
    const auto tris = r.I();
    for (std::int64_t k = 0; k < tris; ++k) {
        ColTriangle t;
        t.a = static_cast<std::uint16_t>(r.I());
        t.b = static_cast<std::uint16_t>(r.I());
        t.c = static_cast<std::uint16_t>(r.I());
        t.material = static_cast<std::uint8_t>(r.I());
        t.light = static_cast<std::uint8_t>(r.I());
        e.col.triangles.push_back(t);
    }
    const auto groups = r.I();
    for (std::int64_t k = 0; k < groups; ++k) {
        ColFaceGroup g;
        g.min = r.V();
        g.max = r.V();
        g.first = static_cast<std::uint16_t>(r.I());
        g.last = static_cast<std::uint16_t>(r.I());
        e.col.faceGroups.push_back(g);
    }
    current->world.entities[id] = std::move(e);
}

void ReadSector(Reader& r) {
    const int x = static_cast<int>(r.I());
    const int y = static_cast<int>(r.I());
    const auto n = r.I();
    auto& ids = current->world.sectors[{x, y}];
    for (std::int64_t k = 0; k < n; ++k) ids.push_back(static_cast<std::int32_t>(r.I()));
}

void Step(Reader& r) {
    Case& c = *current;
    const Vector3 cam = r.V();
    const auto time = static_cast<std::uint32_t>(r.I());
    const float wind = r.F();
    const auto area = static_cast<std::int32_t>(r.I());
    const float dn = r.F();
    const auto quality = static_cast<std::int32_t>(r.I());
    const auto deletes = r.I();
    for (std::int64_t k = 0; k < deletes; ++k) c.world.Delete(static_cast<std::int32_t>(r.I()));
    std::vector<int> visible(static_cast<std::size_t>(r.I()));
    for (int& v : visible) v = static_cast<int>(r.I());
    r.Expect("=");

    c.mgr.Update(cam, c.world, c.surfaces, time, wind, area, c.random);
    const float windBending = r.F();
    Check(Same(c.mgr.windBending, windBending), "update: wind bending " + Bits(c.mgr.windBending) + " exe " + Bits(windBending));
    Check(c.mgr.unusedLocTri == r.I(), "update: unused loc tri head");
    for (int s = 0; s < kSlots; ++s) {
        Check(c.mgr.closeLocTri[static_cast<std::size_t>(s)] == r.I(), "update: close list head " + std::to_string(s));
    }
    for (int s = 0; s < kSlots; ++s) {
        const auto n = r.I();
        std::int16_t t = c.mgr.closeLocTri[static_cast<std::size_t>(s)];
        for (std::int64_t k = 0; k < n; ++k) {
            const auto index = static_cast<std::int16_t>(r.I());
            float v[13];
            for (float& x : v) x = r.F();
            const float seeds[3] = {r.F(), r.F(), r.F()};
            const std::uint16_t counts[3] = {static_cast<std::uint16_t>(r.I()), static_cast<std::uint16_t>(r.I()),
                                             static_cast<std::uint16_t>(r.I())};
            const auto surface = r.I(), lighting = r.I(), flags = r.I(), prev = r.I();
            Check(t == index, "update: list " + std::to_string(s) + " order");
            if (t < 0) continue;
            const LocTri& lt = c.mgr.locTris[static_cast<std::size_t>(t)];
            const float got[13] = {lt.v1.x, lt.v1.y, lt.v1.z, lt.v2.x, lt.v2.y, lt.v2.z, lt.v3.x, lt.v3.y, lt.v3.z,
                                   lt.center.x, lt.center.y, lt.center.z, lt.sphereRadius};
            for (int j = 0; j < 13; ++j) {
                Check(Same(got[j], v[j]), "update: loc tri field " + std::to_string(j) + " " + Bits(got[j]) + " exe " + Bits(v[j]));
            }
            for (int j = 0; j < 3; ++j) {
                Check(Same(lt.seed[static_cast<std::size_t>(j)], seeds[j]),
                      "update: seed of tri " + std::to_string(t) + "[" + std::to_string(j) + "] " +
                          Bits(lt.seed[static_cast<std::size_t>(j)]) + " exe " + Bits(seeds[j]) + " counts " +
                          std::to_string(counts[0]) + "," + std::to_string(counts[1]) + "," + std::to_string(counts[2]));
                Check(lt.maxNumPlants[static_cast<std::size_t>(j)] == counts[j],
                      "update: plant count " + std::to_string(lt.maxNumPlants[static_cast<std::size_t>(j)]) + " exe " +
                          std::to_string(counts[j]));
            }
            const int gotFlags = (lt.createsPlants ? 1 : 0) | (lt.createsObjects ? 2 : 0) | (lt.createdObjects ? 4 : 0);
            Check(lt.surface == surface && lt.lighting == lighting && gotFlags == flags && lt.prev == prev,
                  "update: loc tri surface, lighting, flags, prev");
            t = lt.next;
        }
        Check(t < 0, "update: list " + std::to_string(s) + " longer than the executable's");
    }
    Check(c.mgr.unusedEntry == r.I(), "update: unused entry head");
    const auto entryCount = r.I();
    std::int16_t e = c.mgr.closeEntry;
    for (std::int64_t k = 0; k < entryCount; ++k) {
        const auto index = r.I(), entity = r.I(), count = r.I();
        std::vector<std::int64_t> tris(static_cast<std::size_t>(count));
        for (auto& x : tris) x = r.I();
        Check(e == index, "update: entry order");
        if (e < 0) continue;
        const ColEntEntry& entry = c.mgr.entries[static_cast<std::size_t>(e)];
        Check(entry.entity == entity && entry.numTriangles == count, "update: entry entity " + std::to_string(entry.entity) +
                                                                         " exe " + std::to_string(entity));
        for (std::size_t j = 0; j < tris.size() && j < entry.objects.size(); ++j) {
            Check(entry.objects[j] == tris[j], "update: entry triangle " + std::to_string(j) + " " +
                                                   std::to_string(entry.objects[j]) + " exe " + std::to_string(tris[j]));
        }
        e = entry.next;
    }
    Check(e < 0, "update: more entries than the executable's");

    r.Expect("|");
    RenderInputs in;
    in.fxQuality = quality;
    in.dnBalance = dn;
    std::size_t asked = 0;
    in.sphereVisible = [&](const Vector3&, float) {
        const bool v = asked < visible.size() ? visible[asked] != 0 : true;
        ++asked;
        return v;
    };
    std::vector<PlantInstance> plants;
    c.mgr.Render(in, plants, c.random);
    Check(static_cast<std::int64_t>(asked) == r.I(), "render: visibility questions");
    const auto count = r.I();
    Check(static_cast<std::int64_t>(plants.size()) == count,
          "render: plant count " + std::to_string(plants.size()) + " exe " + std::to_string(count));
    for (std::int64_t k = 0; k < count; ++k) {
        const auto model = r.I(), texture = r.I();
        const Vector3 pos = r.V(), right = r.V(), up = r.V(), at = r.V();
        const auto red = r.I(), green = r.I(), blue = r.I(), alpha = r.I();
        if (static_cast<std::size_t>(k) >= plants.size()) continue;
        const PlantInstance& p = plants[static_cast<std::size_t>(k)];
        const std::int64_t gotTexture = (p.slot & 1) * 4 + p.uvOffset;
        Check(p.modelId == model && gotTexture == texture, "render: model and texture");
        Check(Same(p.position.x, pos.x) && Same(p.position.y, pos.y) && Same(p.position.z, pos.z),
              "render: position " + std::to_string(k) + " " + Bits(p.position.x) + " exe " + Bits(pos.x));
        Check(Same(p.scaleXY, right.x) && Same(p.scaleXY, up.y) && Same(p.scaleZ, at.z) && right.y == 0.0f &&
                  up.x == 0.0f, "render: scale " + Bits(p.scaleXY) + " exe " + Bits(right.x));
        Check(Same(p.bend, at.x) && Same(p.bend, at.y), "render: bend " + Bits(p.bend) + " exe " + Bits(at.x));
        Check(p.red == red && p.green == green && p.blue == blue && p.alpha == alpha,
              "render: colour " + std::to_string(p.red) + "," + std::to_string(p.alpha) + " exe " + std::to_string(red) +
                  "," + std::to_string(alpha));
    }
    CrtRandom probe = c.random;
    Check(probe.Next() == r.I(), "render: the game's rand after the buffers");
}

void Behaviour() {
    // data/plants.dat's format: 18 fields, the density last in the file but at +0x1C.
    SurfPropMgr m;
    std::string error;
    const bool ok = m.Load(";comment\nGRASS_SHORT_LUSH\t0\t2\t1\t3\t220\t210\t165\t160\t22\t40\t0.5\t0.51\t1.5\t0.65\t5.0\t1.0\t0.1\n"
                           "GRASS_SHORT_LUSH 1 2 0 1 1 2 3 4 5 6 1.5 0.61 1.5 0.85 5.0 1.0 0.08\n;the end\nrubbish\n",
                           &error);
    Check(ok, "behaviour: plants.dat parses: " + error);
    const SurfProp* p = m.Get(SurfaceInfos::GetSurfaceIdFromName("GRASS_SHORT_LUSH"));
    Check(p && p->slotId == 2 && p->plants[0].modelId == 1 && p->plants[0].uvOffset == 3 && p->plants[0].red == 220 &&
              p->plants[0].intensity == 160 && p->plants[0].intensityVariation == 22 && p->plants[0].alpha == 40 &&
              p->plants[0].density == 0.1f && p->plants[0].windBendingVariation == 1.0f && p->plants[1].alpha == 6 &&
              p->plants[2].modelId == 0xFFFF,
          "behaviour: plants.dat fields");
    Check(!m.Load("NO_SUCH_SURFACE 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n"), "behaviour: unknown surface fails");
    Check(!m.Load("GRASS_SHORT_LUSH 0 0 0\n"), "behaviour: short line fails");

    // A plant point stays inside its triangle.
    const Vector3 a{0, 0, 0}, b{10, 0, 0}, c{0, 10, 0};
    const Vector3 q = GenPointInTriangle(a, b, c, 0.9f, 0.8f);
    Check(q.x >= 0 && q.y >= 0 && q.x + q.y <= 10.0001f, "behaviour: GenPointInTriangle folds the square");
    Check(PlantDensity(a, b, c) == 50.0f, "behaviour: triangle area");

    // The draw distance deviation: alpha full to farDist, 0 at farDist + 20; nothing beyond.
    TriPlant tp;
    tp.alpha = 255;
    tp.center = {0.f, 95.f, 0.f};
    const Vector3 origin{0.f, 0.f, 0.f};
    Check(TriPlantAlpha(tp, 3, origin, 60.0f) == -1, "behaviour: the executable draws nothing at 95 m");
    Check(TriPlantAlpha(tp, 3, origin, 100.0f) == 255, "behaviour: a far distance of 100 m draws it fully");
    tp.center = {0.f, 110.f, 0.f};
    Check(TriPlantAlpha(tp, 3, origin, 100.0f) == 127, "behaviour: half way through the 20 m fade");

    // The fade-in deviation: a triangle added starts at 0 and reaches 255 in 16 frames; the
    // executable's options leave it at 255.
    SurfPropMgr lushProps;
    lushProps.Load("GRASS_SHORT_LUSH 0 2 1 3 220 210 165 160 22 40 0.5 0.51 1.5 0.65 5.0 1.0 0.1\n");
    PlantMgr mgr;
    PlantDrawOptions options;
    options.fadeIn = true;
    options.poolSize = 1024;
    mgr.Configure(options);
    Check(mgr.UsedLocTris() == 0, "behaviour: an empty pool of 1024");
    mgr.surfProps = lushProps;
    CrtRandom random(1);
    const std::uint8_t lush = static_cast<std::uint8_t>(SurfaceInfos::GetSurfaceIdFromName("GRASS_SHORT_LUSH"));
    Check(mgr.AddLocTri(mgr.unusedLocTri, a, b, c, lush, 0xFF, true, false, random), "behaviour: triangle added");
    Check(mgr.UsedLocTris() == 1 && mgr.locTris[0].appear == 0, "behaviour: it starts transparent");
    int frames = 0;
    while (mgr.locTris[0].appear < 255 && frames < 100) {
        mgr.StepAppear();
        ++frames;
    }
    Check(frames == 16, "behaviour: it fades in over 16 frames");
    // The thinning deviation: off at 0; every eighth plant always; the odd ones gone 10 m past
    // thinFrom, half way through they are at half alpha; a quarter stays to 30 %, an eighth to 60 %.
    Check(PlantThinAlpha(1, 500.0f, 0.0f, 100.0f) == 1.0f, "behaviour: no thinning by default");
    Check(PlantThinAlpha(8, 99.0f, 60.0f, 100.0f) == 1.0f, "behaviour: every eighth plant stays");
    Check(PlantThinAlpha(1, 65.0f, 60.0f, 100.0f) == 0.5f && PlantThinAlpha(1, 70.0f, 60.0f, 100.0f) == 0.0f,
          "behaviour: odd plants fade over 60..70 m");
    Check(PlantThinAlpha(2, 70.0f, 60.0f, 100.0f) == 1.0f && PlantThinAlpha(2, 82.0f, 60.0f, 100.0f) == 0.0f,
          "behaviour: a quarter fades over 72..82 m");
    Check(PlantThinAlpha(4, 84.0f, 60.0f, 100.0f) == 1.0f && PlantThinAlpha(4, 94.0f, 60.0f, 100.0f) == 0.0f,
          "behaviour: an eighth fades over 84..94 m");
    PlantMgr exe;
    exe.surfProps = lushProps;
    Check(exe.AddLocTri(exe.unusedLocTri, a, b, c, lush, 0xFF, true, false, random) && exe.locTris[0].appear == 255,
          "behaviour: the executable's triangle is drawn at once");

    // RenderTris (the host's near and far patches): the plants of each triangle go to the list
    // its target names, the same plants Render makes, and the generator ends where Render leaves
    // it whatever is skipped.
    const Vector3 d{20, 0, 0}, e{30, 0, 0}, f{20, 10, 0};
    Check(exe.AddLocTri(exe.unusedLocTri, d, e, f, lush, 0xFF, true, false, random), "behaviour: a second triangle added");
    RenderInputs in;
    in.fxQuality = 3;
    std::vector<TriPlant> tris;
    exe.TriPlants(in, tris);
    Check(tris.size() == 2 && tris[0].locTri != tris[1].locTri && tris[0].locTri >= 0 && tris[1].locTri >= 0,
          "behaviour: each patch names its loc tri");
    CrtRandom whole(77), split(77), skipped(77);
    std::vector<PlantInstance> all, first, second, only;
    exe.Render(in, all, whole);
    exe.RenderTris(in, tris, split, [&](std::size_t k) { return k == 0 ? &first : &second; });
    exe.RenderTris(in, tris, skipped, [&](std::size_t k) { return k == 1 ? &only : nullptr; });
    bool same = !first.empty() && !second.empty() && first.size() + second.size() == all.size();
    for (std::size_t k = 0; same && k < all.size(); ++k) {
        const PlantInstance& p = k < first.size() ? first[k] : second[k - first.size()];
        same = p.position.x == all[k].position.x && p.position.y == all[k].position.y && p.bend == all[k].bend &&
               p.alpha == all[k].alpha && p.scaleZ == all[k].scaleZ;
    }
    Check(same, "behaviour: split patches make Render's plants");
    Check(only.size() == second.size() && only.front().position.x == second.front().position.x,
          "behaviour: a patch alone makes the same plants");
    const int w = whole.Next(), s = split.Next(), o = skipped.Next();
    Check(w == s && w == o, "behaviour: the generator ends where Render leaves it");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::cerr << "cannot open " << argv[1] << '\n';
            return 2;
        }
        std::string line;
        int steps = 0;
        while (std::getline(file, line)) {
            if (line.empty() || line[0] == '#') continue;
            ++records;
            Reader r(line);
            const std::string kind = r.Word();
            if (kind == "case") ReadCase(r);
            else if (kind == "prop") ReadProp(r);
            else if (kind == "entity") ReadEntity(r);
            else if (kind == "sector") ReadSector(r);
            else if (kind == "step") { Step(r); ++steps; }
            else throw std::runtime_error("unknown record " + kind);
        }
        std::cout << "steps " << steps << '\n';
    }
    if (failures != 0) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "plants comparison: " << records << " records, all match\n";
    return 0;
}
