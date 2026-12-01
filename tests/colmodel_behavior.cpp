#include "ColModel.h"
#include "CollisionWorld.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

// COL record layout as CFileLoader::LoadCollisionModel/Ver2/Ver3 read it.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

struct Writer {
    std::vector<std::uint8_t> bytes;
    template <typename T> void Put(T value) {
        const auto* p = reinterpret_cast<const std::uint8_t*>(&value);
        bytes.insert(bytes.end(), p, p + sizeof(T));
    }
    template <typename T> void At(std::size_t offset, T value) { std::memcpy(bytes.data() + offset, &value, sizeof(T)); }
    void Vec(float x, float y, float z) { Put(x); Put(y); Put(z); }
};

// A COL3 record: one sphere, one box, two triangles with one face group, four
// vertices, and a one-triangle shadow mesh.
std::vector<std::uint8_t> Col3Record() {
    Writer w;
    w.bytes.insert(w.bytes.end(), {'C', 'O', 'L', '3'});
    w.Put<std::uint32_t>(0); // size, patched below
    char name[22] = "test_model";
    w.bytes.insert(w.bytes.end(), name, name + 22);
    w.Put<std::uint16_t>(1234);
    const std::size_t header = w.bytes.size();
    w.Vec(-1, -2, -3); w.Vec(4, 5, 6);   // box
    w.Vec(1, 1, 1); w.Put(7.5f);          // sphere
    w.Put<std::uint16_t>(1); w.Put<std::uint16_t>(1); w.Put<std::uint16_t>(2);
    w.Put<std::uint8_t>(0); w.Put<std::uint8_t>(0);
    w.Put<std::uint32_t>(2 | 8 | 16);     // volumes, face groups, shadow mesh
    for (int i = 0; i < 6; ++i) w.Put<std::uint32_t>(0); // offsets, patched below
    w.Put<std::uint32_t>(1);              // shadow faces
    w.Put<std::uint32_t>(0); w.Put<std::uint32_t>(0);
    const auto offset = [&]() { return static_cast<std::uint32_t>(w.bytes.size() - 4); };
    w.At(header + 52, offset());          // spheres
    w.Vec(0, 0, 1); w.Put(2.0f); w.Put<std::uint32_t>(0x01020304);
    w.At(header + 56, offset());          // boxes
    w.Vec(0, 0, 0); w.Vec(1, 1, 1); w.Put<std::uint32_t>(0x05060708);
    w.At(header + 64, offset());          // vertices
    for (std::int16_t v : {0, 0, 0, 128, 0, 0, 0, 256, 0, -64, 0, 384}) w.Put(v);
    w.Vec(0, 0, 0); w.Vec(2, 2, 0); w.Put<std::uint16_t>(0); w.Put<std::uint16_t>(1); // face group
    w.Put<std::uint32_t>(1);              // face group count
    w.At(header + 68, offset());          // faces
    w.Put<std::uint16_t>(0); w.Put<std::uint16_t>(1); w.Put<std::uint16_t>(2); w.Put<std::uint8_t>(9); w.Put<std::uint8_t>(3);
    w.Put<std::uint16_t>(1); w.Put<std::uint16_t>(2); w.Put<std::uint16_t>(3); w.Put<std::uint8_t>(10); w.Put<std::uint8_t>(4);
    w.At(header + 80, offset());          // shadow vertices
    for (std::int16_t v : {0, 0, 0, 128, 128, 0}) w.Put(v);
    w.At(header + 84, offset());          // shadow faces
    w.Put<std::uint16_t>(0); w.Put<std::uint16_t>(1); w.Put<std::uint16_t>(1); w.Put<std::uint8_t>(1); w.Put<std::uint8_t>(0);
    w.At<std::uint32_t>(4, static_cast<std::uint32_t>(w.bytes.size() - 8));
    return w.bytes;
}

std::vector<std::uint8_t> Col1Record() {
    Writer w;
    w.bytes.insert(w.bytes.end(), {'C', 'O', 'L', 'L'});
    w.Put<std::uint32_t>(0);
    char name[22] = "old";
    w.bytes.insert(w.bytes.end(), name, name + 22);
    w.Put<std::uint16_t>(7);
    w.Put(3.0f); w.Vec(0, 0, 1); w.Vec(-1, -1, -1); w.Vec(1, 1, 1);
    w.Put<std::uint32_t>(0); w.Put<std::uint32_t>(0); w.Put<std::uint32_t>(0); // spheres, lines, boxes
    w.Put<std::uint32_t>(3); w.Vec(0, 0, 0); w.Vec(1.5f, 0, 0); w.Vec(0, 1.25f, 0);
    w.Put<std::uint32_t>(1); w.Put<std::uint32_t>(0); w.Put<std::uint32_t>(1); w.Put<std::uint32_t>(2);
    w.Put<std::uint32_t>(0x11000005);
    w.At<std::uint32_t>(4, static_cast<std::uint32_t>(w.bytes.size() - 8));
    return w.bytes;
}

void Synthetic() {
    auto bytes = Col3Record();
    const auto second = Col1Record();
    bytes.insert(bytes.end(), second.begin(), second.end());
    bytes.insert(bytes.end(), 16, 0); // padding after the last record
    std::vector<sa::ColFileEntry> entries;
    std::string error;
    Check(sa::LoadCollisionFile(bytes, entries, &error), "a COL3 and a COLL record load");
    Check(entries.size() == 2, "both records are returned and padding ends the walk");
    if (entries.size() != 2) {
        std::cerr << error << '\n';
        return;
    }
    const auto& m = entries[0].model;
    Check(entries[0].version == 3 && entries[0].name == "test_model" && entries[0].modelId == 1234, "COL3 identity");
    Check(m.boxMin.x == -1 && m.boxMax.z == 6 && m.sphereRadius == 7.5f, "COL3 bounds: box, then sphere");
    Check(m.hasCollisionVolumes, "flag 2 marks collision volumes");
    Check(m.spheres.size() == 1 && m.spheres[0].radius == 2 && m.spheres[0].surface.material == 4, "spheres");
    Check(m.boxes.size() == 1 && m.boxes[0].max.y == 1 && m.boxes[0].surface.light == 5, "boxes");
    Check(m.triangles.size() == 2 && m.triangles[1].c == 3 && m.triangles[1].material == 10, "faces");
    Check(m.vertices.size() == 4, "the vertex count is the highest face index plus one");
    Check(m.Vertex(1).x == 1.0f && m.Vertex(3).z == 3.0f && m.Vertex(3).x == -0.5f, "vertices are int16 / 128");
    Check(m.faceGroups.size() == 1 && m.faceGroups[0].last == 1 && m.faceGroups[0].max.x == 2, "face groups precede the faces");
    Check(m.shadowTriangles.size() == 1 && m.shadowVertices.size() == 2, "the COL3 shadow mesh");
    const auto& old = entries[1].model;
    Check(entries[1].version == 1 && old.sphereRadius == 3 && old.sphereCentre.z == 1, "COLL bounds: sphere, then box");
    Check(old.triangles.size() == 1 && old.Vertex(old.triangles[0].c).y == 1.25f, "COLL float vertices");
    Check(old.triangles[0].material == 5 && old.triangles[0].light == 0x11, "COLL face surface");

    auto broken = Col3Record();
    broken[4] = 0xFF;
    broken[5] = 0xFF;
    entries.clear();
    Check(!sa::LoadCollisionFile(broken, entries, &error), "a record longer than the buffer is rejected");
}

// CWorld sectors and FindGroundZFor3DCoord on a flat 20 x 20 m box at z 10.
void World() {
    sa::ColModel ground;
    ground.boxMin = {-10, -10, 9};
    ground.boxMax = {10, 10, 10};
    ground.boxes.push_back({{-10, -10, 9}, {10, 10, 10}, {3, 0, 0, 0}});
    sa::CollisionWorld world;
    const auto model = world.AddModel(ground);
    sa::Matrix at;
    at.position = {48, 0, 0};
    const auto building = world.AddBuilding({model, at});
    Check(sa::CollisionWorld::SectorX(48.0f) == 60 && sa::CollisionWorld::SectorX(-0.1f) == 59, "50 m sectors from -3000");
    Check(world.SectorBuildings(60, 60).size() == 1 && world.SectorBuildings(61, 60).size() == 1,
          "a building is in every sector its bound rect overlaps");
    Check(world.SectorBuildings(59, 60).empty(), "and in no other");
    bool found = false;
    std::int32_t entity = -1;
    Check(world.FindGroundZFor3DCoord({50, 2, 100}, &found, &entity) == 10.0f && found && entity == building,
          "ground below a point is the box top");
    world.FindGroundZFor3DCoord({30, 2, 100}, &found, &entity);
    Check(!found && entity == -1, "no ground outside the box");
    // The query only looks in the sector of the point: the part of the box in sector 59
    // does not exist here, and a point in sector 61 still finds it there.
    Check(world.FindGroundZFor3DCoord({51, 2, 100}, &found) == 10.0f && found, "the neighbouring sector holds it too");
    sa::Matrix off = at;
    world.AddBuilding({model, off, false});
    world.FindGroundZFor3DCoord({50, 2, 100}, &found, &entity);
    Check(entity == building, "entities without collision are skipped");
}

// Every .col file of the converted content when SA_COLLISION_DIR is set.
void Content() {
    const char* directory = std::getenv("SA_COLLISION_DIR");
    if (!directory) {
        return;
    }
    std::size_t files = 0, models = 0, triangles = 0;
    for (const auto& item : std::filesystem::directory_iterator(directory)) {
        if (item.path().extension() != ".col") {
            continue;
        }
        std::ifstream in(item.path(), std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
        std::vector<sa::ColFileEntry> entries;
        std::string error;
        if (!sa::LoadCollisionFile(bytes, entries, &error)) {
            std::cerr << item.path().string() << ": " << error << '\n';
            ++failures;
            continue;
        }
        for (const auto& entry : entries) {
            for (const auto& group : entry.model.faceGroups) {
                Check(group.first <= group.last && group.last < entry.model.triangles.size(), "face groups cover faces");
            }
            triangles += entry.model.triangles.size();
        }
        ++files;
        models += entries.size();
    }
    std::cout << "content: " << files << " files, " << models << " models, " << triangles << " triangles\n";
}

}

int main() {
    Synthetic();
    World();
    Content();
    if (failures) {
        std::cerr << failures << " collision checks failed\n";
        return 1;
    }
    std::cout << "collision model behavior OK\n";
    return 0;
}
