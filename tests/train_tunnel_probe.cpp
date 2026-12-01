// A tool, not a test: what the port's camera collision sees around a train on a track.
//
// Loads the level as FSaWorldStreamer::Initialise does (default.dat and gta.dat, the IDE
// files, object.dat, every collision file with the first record of a name winning, the
// stream IPL slots, the base IPLs), then CStreaming::LoadScene at the train, and adds each
// entity to a CollisionWorld through the same rule as FSaWorldStreamer::EntityAdded. It
// then lists the entities near the train with their collision records, runs the follow car
// camera (FollowCamera::ProcessCarFrame) behind the engine with and without that world, and
// casts CWorld::ProcessLineOfSight from the target to the uncollided camera.
//
// train_tunnel_probe <content root> [track distance [boxMinY boxMaxY boxMaxZ lift radius]]
//   track, distance    the engine's place (default 0 200, as in docs/bugs.ru.md bug 12)
//   boxMinY..boxMaxZ   the engine's collisionBounds (default: freight.glb)
//   lift               engine z over the rail (-boundMinZ + suspension lower limit; default 2.6)
//   radius             the entities listed are those whose bounding sphere comes this close (40)
#include "CameraCollision.h"
#include "ColModel.h"
#include "CollisionWorld.h"
#include "FollowCamera.h"
#include "MapData.h"
#include "ObjectData.h"
#include "Placement.h"
#include "PlayerControl.h"
#include "Train.h"
#include "WorldStreaming.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string ReadFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Host final : sa::StreamingHost {
    sa::WorldStreaming* core{};
    sa::CollisionWorld* collision{};
    std::map<std::string, std::int32_t> colByName;
    std::vector<sa::ColModel> colModels;
    std::map<std::int32_t, std::int32_t> worldModel;
    std::map<std::int32_t, std::int32_t> entityCollision;
    void StartRead(std::int32_t, std::span<const std::int32_t>) override {}
    bool IsReadDone(std::int32_t) override { return true; }
    void SyncRead(std::int32_t) override {}
    bool CreateModel(std::int32_t) override { return true; }
    void DeleteModel(std::int32_t) override {}
    // FSaWorldStreamer::EntityAdded.
    void EntityAdded(std::int32_t entity) override {
        const auto& render = core->Renderer().Entities()[static_cast<std::size_t>(entity)];
        if (!core->EntityUsesCollision(entity) || render.bigBuilding) return;
        const sa::IdeModel* model = core->Model(render.model);
        const auto col = model ? colByName.find(Upper(model->name)) : colByName.end();
        if (col == colByName.end()) return;
        auto found = worldModel.find(col->second);
        if (found == worldModel.end()) {
            found = worldModel.emplace(col->second, collision->AddModel(colModels[static_cast<std::size_t>(col->second)])).first;
        }
        entityCollision[entity] = collision->AddBuilding(
            {found->second, core->EntityMatrix(entity), colModels[static_cast<std::size_t>(col->second)].hasCollisionVolumes});
    }
    void EntityRemoved(std::int32_t entity) override { entityCollision.erase(entity); }
};

float Distance(const sa::Vector3& a, const sa::Vector3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

sa::Vector3 Transform(const sa::Matrix& m, const sa::Vector3& v) {
    return {m.position.x + m.right.x * v.x + m.forward.x * v.y + m.up.x * v.z,
            m.position.y + m.right.y * v.x + m.forward.y * v.y + m.up.y * v.z,
            m.position.z + m.right.z * v.x + m.forward.z * v.y + m.up.z * v.z};
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: train_tunnel_probe <content root> [track distance [boxMinY boxMaxY boxMaxZ lift radius]]\n");
        return 2;
    }
    const fs::path root = argv[1];
    const int track = argc > 3 ? std::atoi(argv[2]) : 0;
    const float railDistance = argc > 3 ? static_cast<float>(std::atof(argv[3])) : 200.f;
    const float boxMinY = argc > 4 ? static_cast<float>(std::atof(argv[4])) : -9.2149515f;
    const float boxMaxY = argc > 5 ? static_cast<float>(std::atof(argv[5])) : 9.185048f;
    const float boxMaxZ = argc > 6 ? static_cast<float>(std::atof(argv[6])) : 2.3501263f;
    const float lift = argc > 7 ? static_cast<float>(std::atof(argv[7])) : 2.6f;
    const float listRadius = argc > 8 ? static_cast<float>(std::atof(argv[8])) : 40.f;

    // The engine's place: CTrain::FindCoorsFromPositionOnTrack, heading along the track.
    sa::Trains trains;
    std::array<std::string, sa::Trains::kTracks> trackFiles;
    for (int i = 0; i < sa::Trains::kTracks; ++i) {
        trackFiles[static_cast<std::size_t>(i)] = ReadFile(root / "data" / "Paths" / sa::Trains::kTrackFiles[i]);
    }
    trains.InitTrains(trackFiles);
    sa::Vector3 rail{}, ahead{};
    if (!trains.FindCoorsFromPositionOnTrack(railDistance, track, rail) ||
        !trains.FindCoorsFromPositionOnTrack(railDistance + 2.f, track, ahead)) {
        std::fprintf(stderr, "no track position %.1f on track %d\n", railDistance, track);
        return 1;
    }
    sa::Matrix engine;
    {
        sa::Vector3 f{ahead.x - rail.x, ahead.y - rail.y, ahead.z - rail.z};
        const float l = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        f = {f.x / l, f.y / l, f.z / l};
        sa::Vector3 r{f.y, -f.x, 0.f};
        const float rl = std::sqrt(r.x * r.x + r.y * r.y);
        r = {r.x / rl, r.y / rl, 0.f};
        engine.right = r;
        engine.forward = f;
        engine.up = {r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
        engine.position = {rail.x, rail.y, rail.z + lift};
    }
    std::printf("engine on track %d at %.1f m: rail %.2f %.2f %.2f, forward %.3f %.3f %.3f\n", track, railDistance,
                rail.x, rail.y, rail.z, engine.forward.x, engine.forward.y, engine.forward.z);

    // FSaWorldStreamer::Initialise.
    sa::WorldStreaming core;
    sa::CollisionWorld collision;
    Host host;
    host.core = &core;
    host.collision = &collision;
    std::vector<sa::LevelDirective> directives;
    for (const char* level : {"maps/default.dat", "maps/gta.dat"}) {
        const auto parsed = sa::ParseLevelFile(ReadFile(root / level));
        directives.insert(directives.end(), parsed.begin(), parsed.end());
    }
    std::vector<sa::IdeModel> models;
    for (const auto& d : directives) {
        if (d.keyword == "IDE") sa::ParseIde(ReadFile(root / d.path), models);
    }
    sa::LinkTimeModels(models);
    core.SetHost(&host);
    core.RegisterModels(models);
    const auto rows = sa::LoadObjectData(ReadFile(root / "data" / "object.dat"));
    for (const auto& m : models) {
        if (m.id >= 0 && m.id < sa::kResourceTxd && rows.count(Lower(m.name))) core.MarkObjectModel(m.id);
    }
    std::map<std::string, std::string> colFileOf;
    std::vector<fs::path> colFiles;
    for (const auto& e : fs::directory_iterator(root / "collision")) {
        if (Lower(e.path().extension().string()) == ".col") colFiles.push_back(e.path());
    }
    std::sort(colFiles.begin(), colFiles.end());
    for (const auto& file : colFiles) {
        const std::string bytes = ReadFile(file);
        std::vector<sa::ColFileEntry> entries;
        if (!sa::LoadCollisionFile(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()), entries)) {
            continue;
        }
        for (auto& entry : entries) {
            const std::string name = Upper(entry.name);
            if (host.colByName.count(name)) continue;
            host.colByName[name] = static_cast<std::int32_t>(host.colModels.size());
            colFileOf[name] = file.filename().string();
            host.colModels.push_back(std::move(entry.model));
        }
    }
    for (const auto& m : models) {
        if (m.id < 0 || m.id >= sa::kResourceTxd) continue;
        sa::StreamingModelData data;
        const auto col = host.colByName.find(Upper(m.name));
        if (col != host.colByName.end()) {
            const sa::ColModel& c = host.colModels[static_cast<std::size_t>(col->second)];
            data.boxMin = c.boxMin;
            data.boxMax = c.boxMax;
            data.sphereCentre = c.sphereCentre;
            data.sphereRadius = c.sphereRadius;
            data.hasCollision = true;
            data.hasCollisionVolumes = c.hasCollisionVolumes;
        }
        core.SetModelData(m.id, data);
    }
    // maps/streaming.json: every quoted .ipl name, in order.
    {
        const std::string text = ReadFile(root / "maps" / "streaming.json");
        std::size_t at = 0;
        while ((at = text.find('"', at)) != std::string::npos) {
            const std::size_t end = text.find('"', at + 1);
            if (end == std::string::npos) break;
            const std::string item = text.substr(at + 1, end - at - 1);
            at = end + 1;
            if (item.size() < 4 || Lower(item.substr(item.size() - 4)) != ".ipl") continue;
            const std::string bytes = ReadFile(root / item);
            sa::IplFile file;
            if (sa::ParseIpl(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()), file)) {
                core.AddIplSlot(item, std::move(file));
            }
        }
    }
    for (const auto& d : directives) {
        if (d.keyword != "IPL") continue;
        const std::string bytes = ReadFile(root / d.path);
        sa::IplFile file;
        if (sa::ParseIpl(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()), file)) {
            core.LoadSceneIpl(d.path, file, 1.0f);
        }
    }
    core.SetCdLayout();
    sa::StreamingUpdateInputs inputs;
    inputs.camera = engine.position;
    inputs.player = engine.position;
    inputs.playerInVehicle = true;
    core.LoadScene(inputs);

    // The entities near the engine.
    std::printf("\nentities whose bounding sphere is within %.0f m of the engine:\n", listRadius);
    std::printf("%-6s %-22s %-18s %4s %3s %3s %4s %4s %5s %5s %6s %-18s %s\n", "entity", "model", "ipl slot", "big",
                "col", "tun", "sph", "box", "tris", "draw", "dist", "colfile", "in camera world");
    const auto& entities = core.Renderer().Entities();
    for (std::int32_t e = 0; e < static_cast<std::int32_t>(entities.size()); ++e) {
        if (!core.EntityAlive(e)) continue;
        const auto& render = entities[static_cast<std::size_t>(e)];
        const sa::IdeModel* ide = core.Model(render.model);
        if (!ide) continue;
        const std::string name = Upper(ide->name);
        const auto col = host.colByName.find(name);
        const sa::ColModel* c = col == host.colByName.end() ? nullptr : &host.colModels[static_cast<std::size_t>(col->second)];
        const sa::Matrix& m = core.EntityMatrix(e);
        const sa::Vector3 centre = c ? Transform(m, c->sphereCentre) : m.position;
        const float reach = Distance(centre, engine.position) - (c ? c->sphereRadius : 0.f);
        if (reach > listRadius) continue;
        const std::int32_t ipl = core.EntityIpl(e);
        const std::string iplName = ipl >= 0 && ipl < static_cast<std::int32_t>(core.IplSlots().size())
            ? core.IplSlots()[static_cast<std::size_t>(ipl)].name : std::to_string(ipl);
        std::printf("%-6d %-22s %-18s %4d %3d %3d %4zu %4zu %5zu %5.0f %6.1f %-18s %s\n", e, ide->name.c_str(),
                    iplName.c_str(), render.bigBuilding ? 1 : 0, core.EntityUsesCollision(e) ? 1 : 0,
                    render.tunnel ? 1 : 0, c ? c->spheres.size() : 0, c ? c->boxes.size() : 0,
                    c ? c->triangles.size() : 0, ide->drawDistance, reach, c ? colFileOf[name].c_str() : "-",
                    host.entityCollision.count(e) ? "yes" : "no");
    }

    // The follow car camera behind the engine, 150 frames at the 50 fps step.
    const auto runCamera = [&](sa::CameraCollisionWorld* world, const char* label) {
        sa::FollowCamera camera;
        sa::FollowCarVehicle car;
        car.matrix = engine;
        car.boxMin = {-1.6525362f, boxMinY, -2.5995426f};
        car.boxMax = {1.6663344f, boxMaxY, boxMaxZ};
        car.lowestSphereZ = car.boxMin.z;
        car.modelId = 537;
        car.status = 0;
        car.vehicleType = 6;    // CTrain: +0x590 and +0x594 are 6
        car.vehicleSubType = 6;
        sa::FollowCarInputs in;
        in.mode = 3;            // MODE_BEHINDCAR
        in.cameraMode = 1;
        sa::PadInput pad;
        sa::FollowCameraOutputs out;
        for (int frame = 0; frame < 150; ++frame) {
            in.timeInMilliseconds = static_cast<std::uint32_t>(frame * 20);
            camera.UpdateCarZoom(0, false, false, in.timeStep); // CamControl's car zoom
            out = camera.ProcessCarFrame(pad, car, in, world);
        }
        std::printf("%s: source %.2f %.2f %.2f, %.2f m from the engine, curDistForCam %.3f, collision tested %d\n", label,
                    out.source.x, out.source.y, out.source.z, Distance(out.source, engine.position),
                    camera.State().curDistForCam, out.collisionTested ? 1 : 0);
        return out.source;
    };
    std::printf("\n");
    const sa::Vector3 free = runCamera(nullptr, "camera without collision");
    sa::CameraCollision cast(collision);
    runCamera(&cast, "camera with the port's camera collision");

    // CWorld::ProcessLineOfSight over buildings from the engine to the uncollided camera.
    sa::ColPoint point;
    std::int32_t hitEntity = -1;
    const sa::Vector3 from{engine.position.x, engine.position.y, engine.position.z + 1.f};
    if (collision.ProcessLineOfSight(from, free, point, hitEntity)) {
        std::string hitName = "?";
        for (const auto& [e, b] : host.entityCollision) {
            if (b == hitEntity) hitName = core.Model(entities[static_cast<std::size_t>(e)].model)->name;
        }
        std::printf("line of sight engine+1m -> free camera: hit %s at %.2f %.2f %.2f (%.2f m from the engine)\n",
                    hitName.c_str(), point.point.x, point.point.y, point.point.z, Distance(point.point, from));
    } else {
        std::printf("line of sight engine+1m -> free camera: no building hit\n");
    }
    return 0;
}
