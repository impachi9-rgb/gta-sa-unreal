// A tool, not a test: how the port's world streamer and renderer behave while the camera turns
// or the player drives (docs/bugs.ru.md, bugs 83 and 91).
//
// Loads the level as FSaWorldStreamer::Initialise does (default.dat and gta.dat, the IDE files,
// object.dat, the collision bounds, the stream IPL slots, the base IPLs and the streamed sizes
// from Content/World/WorldRegistry.txt and TxdRegistry.txt), runs CStreaming::LoadScene at the
// start, then simulates the game: CStreaming::Update on every 60 Hz step and
// CRenderer::ConstructRenderList on every drawn frame, with a host whose reads finish a fixed
// number of drawn frames after they start. The camera follows a point 6 m ahead of it.
//
// streaming_turn_probe <content root> <registry dir> [mode [seconds [fps [read frames [hour [exe|near]]]]]]
//   mode         place - a fixed camera from PROBE_CAMERA="x,y,z,lookX,lookY,lookZ" (GTA metres); on
//                        the last frame it prints the entities in each render list whose model
//                        name contains PROBE_FILTER, and those that match but are in none;
//                        PROBE_START="x,y,z" runs LoadScene there instead
//                spin  - stand at Grove Street and turn the camera 360 degrees a second
//                drive - drive from Grove Street to Vinewood at 25 m/s, the camera swinging +-60 degrees,
//                        then turn the camera as in spin
//                look  - bug 293: stand at PROBE_PLAYER="x,y,z" (2118.2,-1753.3,13.0) looking along
//                        PROBE_YAW degrees (270, east; 0 = north), and every 3 s after the first 6
//                        look PROBE_LOOK_DEG (90, to the right, as E in a car) away for
//                        PROBE_LOOK_TIME seconds (0.3) and back
//                route - drive PROBE_ROUTE="x,y,z;x,y,z;..." (tools/road_route.py) at PROBE_SPEED m/s
//                        (25), the camera behind the car looking along the road, then turn the
//                        camera as in spin
//   fps          drawn frames per second (240)
//   read frames  drawn frames a channel read takes (4)
//   hour         the clock hour (12)
//   exe|near|generous  the executable's CD order (default), StreamingOptions::nearVisibleFirst,
//                or the Unreal host's default since bug 151: near first plus the preload ring,
//                LODs all around, the draw distance boost and budget
//                (PROBE_PRELOAD, PROBE_BOOST, PROBE_MEMORY_KB override them)
//   PROBE_DRAW_SCALE  the menu draw distance (CRenderer::ms_lodDistScale, 1.8 = the user's)
//   PROBE_FAR         the far plane (800)
//   PROBE_ENTITY_FADE 1 / 0: StreamingOptions::entityFade on / off (on in generous, off otherwise)
//   PROBE_FADE_HOLD   StreamingOptions::entityFadeHoldSeconds (5 in generous, 0 otherwise)
//
// Fades rise once per 30 FPS frame of the probe's clock (RendererInputs::alphaFrames), as in the
// host. "pops" are sa::LodSwapCounts' appearances and vanishings in view without a transition.
//
// Pop-in: an HD entity (no LOD children) drawn this frame that was not drawn in the previous
// one, although its bounding sphere was inside the previous frame's view, counted when it is
// nearer than 50 m and 100 m; turning the camera on its own causes none. The summary gives them
// per second with the near LODs and the CPU time of CStreaming::Update and ConstructRenderList.
//
// PROBE_PROFILE=1 (bug 280): sa::StreamingStepProfile of every Update; the summary gives p50/p99/
// max of each part and the parts of the slowest steps. PROBE_STATE_LOG=<file>: one line per
// Update and per render list with a digest of what the streamer decided (the request and loaded
// lists, the RW object list, every resource's state and flags, the memory, the render lists), for
// comparing two builds of the core step by step (identical files = identical results).
//
// Every 0.1 s it prints: the LODs drawn within 120 m of the camera whose HD children exist (a
// LOD where the HD model should be), the HD entities drawn, the streaming memory, the request
// list length, the models removed for memory and the reads started in that interval.
//
// Re-entries (bug 293): an HD entity with a LOD parent, nearer than 200 m, that comes back into
// view (its bounding sphere was outside the previous frame's view) after it was drawn at full
// alpha less than PROBE_HOLD seconds (3) before. "degraded" counts those drawn below full alpha
// (its LOD shows) in the frame it is back in view or within 0.5 s after, and those below half
// alpha (the HD fading in again from 0, the symptom of bug 293); PROBE_REENTRY_LOG=1 names them.
#include "ColModel.h"
#include "LodSwapMeter.h"
#include "MapData.h"
#include "ObjectData.h"
#include "WorldRenderer.h"
#include "WorldStreaming.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

// FNV-1a over 32-bit words.
struct Digest {
    std::uint64_t h{1469598103934665603ull};
    void Add(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            h ^= (v >> (i * 8)) & 0xFFu;
            h *= 1099511628211ull;
        }
    }
    void Add(float v) {
        std::uint32_t bits;
        std::memcpy(&bits, &v, sizeof bits);
        Add(bits);
    }
    void Add(const std::vector<std::int32_t>& list) {
        Add(static_cast<std::uint32_t>(list.size()));
        for (const auto v : list) Add(static_cast<std::uint32_t>(v));
    }
};

std::uint64_t StepDigest(const sa::WorldStreaming& core) {
    Digest d;
    d.Add(core.RequestList());
    d.Add(core.LoadedList());
    d.Add(core.RwObjectInstances());
    d.Add(core.MemoryUsed());
    d.Add(static_cast<std::uint32_t>(core.NumModelsRequested()));
    d.Add(static_cast<std::uint32_t>(core.NumPriorityRequests()));
    d.Add(static_cast<std::uint32_t>(core.NumRwObjects()));
    for (std::int32_t r = 0; r < sa::kResourceTotal; ++r) {
        const auto& info = core.Info(r);
        d.Add(static_cast<std::uint32_t>(info.state) | (static_cast<std::uint32_t>(info.flags) << 8));
    }
    for (const auto& slot : core.IplSlots()) d.Add(static_cast<std::uint32_t>(slot.loaded) | (slot.disableDynamicStreaming ? 2u : 0u));
    return d.h;
}

std::uint64_t ListDigest(const sa::RenderLists& lists) {
    Digest d;
    d.Add(lists.visibleEntities);
    d.Add(lists.visibleLods);
    for (const auto* alpha : {&lists.alphaEntities, &lists.alphaUnderwaterEntities}) {
        d.Add(static_cast<std::uint32_t>(alpha->size()));
        for (const auto& e : *alpha) {
            d.Add(static_cast<std::uint32_t>(e.entity));
            d.Add(e.distance);
        }
    }
    d.Add(lists.streamRequests);
    return d.h;
}

double Percentile(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<std::size_t>(q * static_cast<double>(v.size() - 1) + 0.5))];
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
    std::int32_t readFrames{4};
    std::int32_t frame{};
    std::int32_t done[2]{};
    std::int32_t readsStarted{};
    std::int32_t modelsDeleted{};
    void StartRead(std::int32_t channel, std::span<const std::int32_t>) override {
        done[channel] = frame + readFrames;
        ++readsStarted;
    }
    bool IsReadDone(std::int32_t channel) override { return frame >= done[channel]; }
    void SyncRead(std::int32_t channel) override { done[channel] = frame; }
    bool CreateModel(std::int32_t) override { return true; }
    void DeleteModel(std::int32_t) override { ++modelsDeleted; }
};

float Distance(const sa::Vector3& a, const sa::Vector3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: streaming_turn_probe <content root> <registry dir> [spin|drive [seconds [fps [read frames]]]]\n");
        return 2;
    }
    const fs::path root = argv[1];
    const fs::path registry = argv[2];
    const std::string mode = argc > 3 ? argv[3] : "spin";
    const float seconds = argc > 4 ? static_cast<float>(std::atof(argv[4])) : 6.f;
    const std::int32_t fps = argc > 5 ? std::atoi(argv[5]) : 240;
    Host host;
    host.readFrames = argc > 6 ? std::atoi(argv[6]) : 4;

    sa::WorldStreaming core;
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
    std::map<std::string, sa::ColModel> cols;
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
            cols.emplace(Upper(entry.name), std::move(entry.model));
        }
    }
    std::map<std::int32_t, std::uint32_t> sizes;
    {
        std::istringstream in(ReadFile(registry / "WorldRegistry.txt"));
        std::string line;
        while (std::getline(in, line)) {
            const auto a = line.find('\t'), b = line.rfind('\t');
            if (a == std::string::npos || a == b) continue;
            sizes[std::atoi(line.substr(0, a).c_str())] = static_cast<std::uint32_t>(std::atoll(line.substr(b + 1).c_str()));
        }
    }
    for (const auto& m : models) {
        if (m.id < 0 || m.id >= sa::kResourceTxd) continue;
        sa::StreamingModelData data;
        if (const auto col = cols.find(Upper(m.name)); col != cols.end()) {
            data.boxMin = col->second.boxMin;
            data.boxMax = col->second.boxMax;
            data.sphereCentre = col->second.sphereCentre;
            data.sphereRadius = col->second.sphereRadius;
            data.hasCollision = true;
            data.hasCollisionVolumes = col->second.hasCollisionVolumes;
        }
        if (const auto size = sizes.find(m.id); size != sizes.end()) data.sizeBytes = size->second;
        core.SetModelData(m.id, data);
    }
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
    const std::string order = argc > 8 ? argv[8] : "exe";
    const bool generous = order == "generous";
    const float drawScale = std::getenv("PROBE_DRAW_SCALE") ? static_cast<float>(std::atof(std::getenv("PROBE_DRAW_SCALE"))) : 1.8f;
    // The host's boost of the draw distance in the generous mode (sa::kGenerousDrawDistanceBoost).
    const float boost = !generous ? 1.f : std::getenv("PROBE_BOOST") ? static_cast<float>(std::atof(std::getenv("PROBE_BOOST")))
                                                                      : sa::kGenerousDrawDistanceBoost;
    const float lodMult = sa::LodDistanceMultiplier(70.f, drawScale) * boost;
    for (const auto& d : directives) {
        if (d.keyword != "IPL") continue;
        const std::string bytes = ReadFile(root / d.path);
        sa::IplFile file;
        if (sa::ParseIpl(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()), file)) {
            // CCamera::Init leaves m_fLODDistMultiplier at 1 when CFileLoader::LoadScene runs (as the host).
            core.LoadSceneIpl(d.path, file, 1.f);
        }
    }
    {
        std::istringstream in(ReadFile(registry / "TxdRegistry.txt"));
        std::string line;
        while (std::getline(in, line)) {
            const auto a = line.find('\t');
            if (a == std::string::npos) continue;
            core.SetTxdSize(line.substr(0, a), static_cast<std::uint32_t>(std::atoll(line.substr(a + 1).c_str())));
        }
    }
    core.SetCdLayout();
    // The eighth argument: "near" turns on StreamingOptions::nearVisibleFirst, "generous" the
    // Unreal host's default since bug 151 (sa::GenerousStreamingOptions).
    sa::StreamingOptions options;
    options.nearVisibleFirst = order == "near";
    if (generous) {
        options = sa::GenerousStreamingOptions();
        // PROBE_HD: StreamingOptions::hdMaxDistance (the ring follows it unless PROBE_PRELOAD is set).
        if (const char* hd = std::getenv("PROBE_HD")) {
            options.hdMaxDistance = static_cast<float>(std::atof(hd));
            options.preloadRadius = std::max(options.hdMaxDistance, 300.0f) + options.preloadMargin;
        }
        if (const char* preload = std::getenv("PROBE_PRELOAD")) options.preloadRadius = static_cast<float>(std::atof(preload));
        core.SetMemoryAvailable(sa::kGenerousStreamingMemory);
    }
    if (const char* fade = std::getenv("PROBE_ENTITY_FADE")) options.entityFade = std::atoi(fade) != 0;
    if (const char* hold = std::getenv("PROBE_FADE_HOLD")) options.entityFadeHoldSeconds = static_cast<float>(std::atof(hold));
    // PROBE_IPL_MARGIN: StreamingOptions::iplMargin (generous: the HD reach + 50 - 350 m; 0 = the exe).
    if (const char* margin = std::getenv("PROBE_IPL_MARGIN")) options.iplMargin = static_cast<float>(std::atof(margin));
    core.SetOptions(options);
    if (const char* prefetch = std::getenv("PROBE_PREFETCH")) options.prefetchSeconds = static_cast<float>(std::atof(prefetch)), core.SetOptions(options);
    if (std::getenv("PROBE_NO_LODS_AROUND")) options.lodsAllAround = false, core.SetOptions(options);
    // PROBE_MEMORY_KB: another streaming memory budget (-SaStreamMemory), to put the world under pressure.
    if (const char* memory = std::getenv("PROBE_MEMORY_KB")) {
        core.SetMemoryAvailable(static_cast<std::uint32_t>(std::atoi(memory)) * 1024u);
    }

    // The drive: Grove Street, west to Idlewood, north to downtown, west to Market and Vinewood.
    const std::vector<sa::Vector3> route{{2495.f, -1665.f, 13.4f}, {2230.f, -1655.f, 15.f}, {2230.f, -1380.f, 24.f},
                                         {1830.f, -1390.f, 13.5f}, {1530.f, -1600.f, 13.5f}, {1360.f, -1280.f, 13.5f},
                                         {1000.f, -1150.f, 24.f}, {700.f, -1150.f, 16.f}};
    // PROBE_ROUTE: the road route of "route" (tools/road_route.py).
    std::vector<sa::Vector3> road;
    if (const char* spec = std::getenv("PROBE_ROUTE")) {
        std::string text = spec;
        std::size_t at = 0;
        while (at < text.size()) {
            const std::size_t end = std::min(text.find(';', at), text.size());
            sa::Vector3 p{};
            if (std::sscanf(text.substr(at, end - at).c_str(), "%f,%f,%f", &p.x, &p.y, &p.z) == 3) road.push_back(p);
            at = end + 1;
        }
    }
    if (mode == "route" && road.size() < 2) {
        std::printf("route needs PROBE_ROUTE=x,y,z;x,y,z;...\n");
        return 2;
    }
    const float roadSpeed = std::getenv("PROBE_SPEED") ? static_cast<float>(std::atof(std::getenv("PROBE_SPEED"))) : 25.f;
    const std::uint8_t hours = argc > 7 ? static_cast<std::uint8_t>(std::atoi(argv[7])) : 12;
    // The player and the camera: 6 m behind and 2 m above the player, looking at it.
    sa::Vector3 player = mode == "route" ? road.front() : sa::Vector3{2495.f, -1665.f, 13.4f};
    float lookYaw = 270.f * 0.01745329f, lookDeg = 90.f, lookTime = 0.3f;
    if (mode == "look") {
        player = {2118.2f, -1753.3f, 13.0f};
        if (const char* spec = std::getenv("PROBE_PLAYER")) std::sscanf(spec, "%f,%f,%f", &player.x, &player.y, &player.z);
        if (const char* v = std::getenv("PROBE_YAW")) lookYaw = static_cast<float>(std::atof(v)) * 0.01745329f;
        if (const char* v = std::getenv("PROBE_LOOK_DEG")) lookDeg = static_cast<float>(std::atof(v));
        if (const char* v = std::getenv("PROBE_LOOK_TIME")) lookTime = static_cast<float>(std::atof(v));
    }
    const float hold = std::getenv("PROBE_HOLD") ? static_cast<float>(std::atof(std::getenv("PROBE_HOLD"))) : 3.f;
    const bool reentryLog = std::getenv("PROBE_REENTRY_LOG") != nullptr;
    float yaw = 0.f; // radians, 0 = north (+y)
    const auto cameraAt = [&](float heading, sa::Vector3& forward) {
        forward = {-std::sin(heading), std::cos(heading), -0.15f};
        const float l = std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
        forward = {forward.x / l, forward.y / l, forward.z / l};
        return sa::Vector3{player.x - forward.x * 6.f, player.y - forward.y * 6.f, player.z + 2.f};
    };
    const float farClip = std::getenv("PROBE_FAR") ? static_cast<float>(std::atof(std::getenv("PROBE_FAR"))) : 800.f;
    sa::Vector3 placeEye{}, placeLook{};
    if (mode == "place") {
        const char* spec = std::getenv("PROBE_CAMERA");
        if (!spec || std::sscanf(spec, "%f,%f,%f,%f,%f,%f", &placeEye.x, &placeEye.y, &placeEye.z, &placeLook.x,
                                 &placeLook.y, &placeLook.z) != 6) {
            std::printf("place needs PROBE_CAMERA=x,y,z,lookX,lookY,lookZ\n");
            return 2;
        }
        player = placeEye;
    }
    // PROBE_START="x,y,z": where LoadScene runs (the camera's place by default), as the game's
    // spawn before a teleport.
    sa::Vector3 loadSceneAt{};
    const bool loadElsewhere = std::getenv("PROBE_START") &&
        std::sscanf(std::getenv("PROBE_START"), "%f,%f,%f", &loadSceneAt.x, &loadSceneAt.y, &loadSceneAt.z) == 3;
    sa::StreamingUpdateInputs update;
    update.camera = cameraAt(yaw, update.cameraForward);
    update.player = player;
    update.clockHours = hours;
    update.farClipPlane = farClip;
    update.lodDistMultiplier = lodMult;
    update.cameraHeightAboveGround = 2.f;
    if (mode == "place") {
        update.camera = loadElsewhere ? loadSceneAt : placeEye;
        update.player = update.camera;
    }
    const bool profiling = std::getenv("PROBE_PROFILE") && std::atoi(std::getenv("PROBE_PROFILE")) != 0;
    core.SetProfiling(profiling);
    std::vector<sa::StreamingStepProfile> profiles;
    std::FILE* stateLog = std::getenv("PROBE_STATE_LOG") ? std::fopen(std::getenv("PROBE_STATE_LOG"), "w") : nullptr;
    core.LoadScene(update);
    if (stateLog) std::fprintf(stateLog, "scene %016llx\n", static_cast<unsigned long long>(StepDigest(core)));
    std::printf("LoadScene: memory %u KB of %u KB, %d RW objects\n", core.MemoryUsed() / 1024,
                core.MemoryAvailable() / 1024, core.NumRwObjects());

    const std::int32_t frames = static_cast<std::int32_t>(seconds * static_cast<float>(fps));
    const float frameTime = 1.f / static_cast<float>(fps);
    const float stepTime = 1.f / 60.f;
    float stepClock = 0.f;
    std::int32_t intervalFrames = std::max(1, fps / 10);
    std::int32_t worstNearLods = 0, worstDrawn = 1 << 30, sumNearLods = 0, deleted0 = 0, reads0 = 0;
    std::int32_t totalNearLods = 0, peakNearLods = 0;
    // Pop-in (see the header): the HD entities drawn in the previous frame and its view.
    std::vector<std::uint8_t> drawnBefore, drawnNow, scannedBefore;
    std::vector<double> lastFull, reentered;
    std::vector<std::uint8_t> wasInView;
    std::int64_t reentries = 0, degraded = 0, degradedDeep = 0;
    long long hdFarSum = 0, lodsDrawnSum = 0, swaps[4] = {};
    sa::CameraFrustum previousView{};
    bool havePrevious = false;
    std::int64_t pop50 = 0, pop100 = 0, popAll = 0, intervalPop = 0;
    double updateMs = 0, updateMax = 0, listMs = 0, listMax = 0;
    std::int64_t updates = 0, hdDrawnSum = 0;
    std::int32_t onRoadFrames = 0;
    std::int64_t onRoadPop100 = 0, onRoadNearLods = 0;
    sa::Vector3 velocity{}; // m/s
    // LOD <-> HD swaps (sa::LodSwapMeter): all frames, and the frames on the road.
    sa::LodSwapMeter swapMeter;
    std::vector<float> swapFades;
    std::vector<float> previousFades; // PROBE_SWAP_LOG
    std::int64_t onRoadSwapInstant = 0;
    float routeEnd = 0.f;
    std::printf("%6s %8s %8s %9s %6s %7s %6s %6s %6s\n", "t", "yaw", "nearLod", "hdDrawn", "memKB", "reqs", "evict", "reads", "pop100");
    for (std::int32_t f = 0; f < frames; ++f) {
        host.frame = f;
        const float t = static_cast<float>(f) * frameTime;
        if (mode == "route") {
            // Along the road at PROBE_SPEED, the camera behind the car looking along the road.
            float travel = roadSpeed * t;
            std::size_t leg = 0;
            while (leg + 2 < road.size() && travel > Distance(road[leg], road[leg + 1])) {
                travel -= Distance(road[leg], road[leg + 1]);
                ++leg;
            }
            const sa::Vector3& a = road[leg];
            const sa::Vector3& b = road[leg + 1];
            const float length = std::max(Distance(a, b), 0.01f);
            const float u = std::min(travel / length, 1.f);
            player = {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u};
            velocity = u >= 1.f ? sa::Vector3{} : sa::Vector3{(b.x - a.x) / length * roadSpeed, (b.y - a.y) / length * roadSpeed, 0.f};
            // The heading eases towards the road's (a follow camera does not snap at corners).
            const float target = std::atan2(-(b.x - a.x), b.y - a.y);
            if (f == 0) yaw = target;
            if (u >= 1.f) {
                yaw = target + (t - routeEnd) * 6.2831853f;
            } else {
                routeEnd = t;
                const float delta = std::remainder(target - yaw, 6.2831853f);
                yaw += delta * std::min(1.f, frameTime * 3.f);
            }
        } else if (mode == "drive") {
            // Along the route at 25 m/s, the camera swinging +-60 degrees about the heading.
            float travel = 25.f * t;
            std::size_t leg = 0;
            while (leg + 2 < route.size() && travel > Distance(route[leg], route[leg + 1])) {
                travel -= Distance(route[leg], route[leg + 1]);
                ++leg;
            }
            const sa::Vector3& a = route[leg];
            const sa::Vector3& b = route[leg + 1];
            const float length = Distance(a, b);
            const float u = std::min(travel / length, 1.f);
            player = {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u};
            const float heading = std::atan2(-(b.x - a.x), b.y - a.y);
            // At the end of the route the camera turns 360 degrees a second, as in spin.
            yaw = u >= 1.f ? heading + (t - routeEnd) * 6.2831853f : heading + 1.047f * std::sin(t * 2.f);
            if (u < 1.f) {
                routeEnd = t;
            }
        } else if (mode == "look") {
            // The view right of yaw is yaw - 90 degrees (forward = (-sin, cos)).
            const bool away = t >= 6.f && std::fmod(t - 6.f, 3.f) < lookTime;
            yaw = away ? lookYaw - lookDeg * 0.01745329f : lookYaw;
        } else if (mode != "place") {
            yaw = t * 6.2831853f;
        }
        sa::Vector3 forward{};
        sa::Vector3 camera = cameraAt(yaw, forward);
        if (mode == "place") {
            camera = placeEye;
            forward = {placeLook.x - camera.x, placeLook.y - camera.y, placeLook.z - camera.z};
            const float l = std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
            forward = {forward.x / l, forward.y / l, forward.z / l};
            player = camera;
        }
        stepClock += frameTime;
        while (stepClock >= stepTime) {
            stepClock -= stepTime;
            update.camera = camera;
            update.cameraForward = forward;
            update.player = player;
            update.playerInVehicle = mode == "route" || mode == "drive";
            // m_vecMoveSpeed: metres per 1/50 s.
            update.playerVehicleSpeed = {velocity.x / 50.f, velocity.y / 50.f, velocity.z / 50.f};
            const auto u0 = std::chrono::steady_clock::now();
            core.Update(update);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - u0).count();
            updateMs += ms;
            updateMax = std::max(updateMax, ms);
            ++updates;
            if (profiling) profiles.push_back(core.StepProfile());
            if (stateLog) std::fprintf(stateLog, "step %lld %016llx\n", static_cast<long long>(updates),
                                       static_cast<unsigned long long>(StepDigest(core)));
        }
        sa::RendererInputs inputs;
        const sa::Vector3 up0{0.f, 0.f, 1.f};
        sa::Vector3 right{forward.y * up0.z - forward.z * up0.y, forward.z * up0.x - forward.x * up0.z,
                          forward.x * up0.y - forward.y * up0.x};
        const float rl = std::sqrt(right.x * right.x + right.y * right.y + right.z * right.z);
        right = {right.x / rl, right.y / rl, right.z / rl};
        const sa::Vector3 up{right.y * forward.z - right.z * forward.y, right.z * forward.x - right.x * forward.z,
                             right.x * forward.y - right.y * forward.x};
        inputs.camera = sa::CameraFrustum::Make(camera, right, forward, up, 70.f, 1920, 1080, 0.1f, farClip);
        inputs.farClipPlane = farClip;
        inputs.lodDistMultiplier = lodMult;
        inputs.lowLodDistScale = sa::LowLodDistanceScale(true, camera.z, 1.f);
        inputs.clockHours = hours;
        // One alpha step per 30 FPS frame of the probe's clock, as the host's StepFrameCounter.
        inputs.alphaFrames = f == 0 ? 1
            : static_cast<std::int32_t>(std::floor(t * 30.f)) - static_cast<std::int32_t>(std::floor((t - frameTime) * 30.f));
        const auto l0 = std::chrono::steady_clock::now();
        const auto& lists = core.ConstructRenderList(inputs);
        const double lms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - l0).count();
        listMs += lms;
        listMax = std::max(listMax, lms);
        if (stateLog) std::fprintf(stateLog, "list %d %016llx %016llx\n", f, static_cast<unsigned long long>(ListDigest(lists)),
                                   static_cast<unsigned long long>(StepDigest(core)));
        const auto& entities = core.Renderer().Entities();
        sa::ListedFades(core.Renderer(), lists, swapFades);
        const auto sphereIn = [&](std::int32_t e, const sa::CameraFrustum& view) {
            const auto& model = core.Renderer().Models()[static_cast<std::size_t>(entities[static_cast<std::size_t>(e)].model)];
            const sa::Matrix& m = core.EntityMatrix(e);
            const sa::Vector3& c = model.boundCentre;
            const sa::Vector3 centre{m.position.x + m.right.x * c.x + m.forward.x * c.y + m.up.x * c.z,
                                     m.position.y + m.right.y * c.x + m.forward.y * c.y + m.up.y * c.z,
                                     m.position.z + m.right.z * c.x + m.forward.z * c.y + m.up.z * c.z};
            return model.boundRadius <= 0.f || view.IsSphereVisible(centre, model.boundRadius);
        };
        sa::LodSwapInView popView;
        if (havePrevious) {
            popView = [&](std::int32_t e, bool previous) { return sphereIn(e, previous ? previousView : inputs.camera); };
        }
        const std::int32_t frameSwaps = swapMeter.Frame(entities, swapFades.data(), swapFades.size(), camera, t, popView);
        // Re-entries (see the header).
        if (lastFull.size() < entities.size()) {
            lastFull.resize(entities.size(), -1e9);
            reentered.resize(entities.size(), -1e9);
            wasInView.resize(entities.size(), 0);
        }
        for (std::size_t e = 0; e < entities.size() && e < swapFades.size(); ++e) {
            const auto& r = entities[e];
            if (r.lod < 0 || r.numLodChildren > 0 || r.removed || Distance(r.position, camera) >= 200.f) {
                wasInView[e] = 0;
                continue;
            }
            const bool inView = sphereIn(static_cast<std::int32_t>(e), inputs.camera);
            if (inView && havePrevious && !wasInView[e] && t - lastFull[e] < hold) {
                ++reentries;
                reentered[e] = t;
            }
            if (inView && t - reentered[e] < 0.5f && swapFades[e] < 1.f) {
                ++degraded;
                if (swapFades[e] < 0.5f) ++degradedDeep;
                reentered[e] = -1e9; // once per re-entry
                if (reentryLog) {
                    std::printf("degraded %.2f s: %zu %s at %.0f m, fade %.2f, LOD fade %.2f, alpha %d, rw %d, loaded %d, last full %.2f s ago\n",
                                t, e, core.Model(r.model)->name.c_str(), Distance(r.position, camera), swapFades[e],
                                swapFades[static_cast<std::size_t>(r.lod)], core.Renderer().EntityAlpha(static_cast<std::int32_t>(e)),
                                r.hasRwObject ? 1 : 0, core.Renderer().Models()[static_cast<std::size_t>(r.model)].loaded ? 1 : 0,
                                t - lastFull[e]);
                }
            }
            if (inView && swapFades[e] >= 1.f) lastFull[e] = t;
            wasInView[e] = inView ? 1 : 0;
        }
        drawnNow.assign(entities.size(), 0);
        for (const auto e : lists.visibleLods) drawnNow[static_cast<std::size_t>(e)] = 1;
        for (const auto e : lists.visibleEntities) drawnNow[static_cast<std::size_t>(e)] = 1;
        for (const auto& entry : lists.alphaEntities) drawnNow[static_cast<std::size_t>(entry.entity)] = 1;
        for (const auto& entry : lists.alphaUnderwaterEntities) drawnNow[static_cast<std::size_t>(entry.entity)] = 1;
        std::int32_t framePop100 = 0;
        if (havePrevious) {
            for (std::size_t e = 0; e < entities.size(); ++e) {
                const auto& r = entities[e];
                if (!drawnNow[e] || (e < drawnBefore.size() && drawnBefore[e]) || r.numLodChildren > 0) continue;
                const auto& model = core.Renderer().Models()[static_cast<std::size_t>(r.model)];
                const sa::Matrix& m = core.EntityMatrix(static_cast<std::int32_t>(e));
                const sa::Vector3& c = model.boundCentre;
                const sa::Vector3 centre{m.position.x + m.right.x * c.x + m.forward.x * c.y + m.up.x * c.z,
                                         m.position.y + m.right.y * c.x + m.forward.y * c.y + m.up.y * c.z,
                                         m.position.z + m.right.z * c.x + m.forward.z * c.y + m.up.z * c.z};
                if (!previousView.IsSphereVisible(centre, model.boundRadius)) continue;
                const float d = Distance(r.position, camera);
                ++popAll;
                if (d < 100.f) {
                    ++pop100;
                    ++framePop100;
                }
                if (d < 50.f) ++pop50;
                // PROBE_POP_LOG=<metres>: name the pop-ins nearer than that.
                if (std::getenv("PROBE_POP_LOG") && d < static_cast<float>(std::atof(std::getenv("PROBE_POP_LOG")))) {
                    const auto& rm = core.Renderer().Models()[static_cast<std::size_t>(r.model)];
                    std::printf("pop %.2f s: %zu %s at %.0f m, lod %d (children %d), alpha %d, draw %.0f, timed %d, scanned before %d\n", t, e,
                                core.Model(r.model)->name.c_str(), d, r.lod,
                                r.lod >= 0 ? entities[static_cast<std::size_t>(r.lod)].numLodChildren : 0, rm.alpha,
                                rm.drawDistance, rm.timed ? 1 : 0, e < scannedBefore.size() ? scannedBefore[e] : -1);
                }
            }
        }
        intervalPop += framePop100;
        // LOD -> HD swaps: an HD entity drawn now whose LOD was drawn in the previous frame (and
        // it was not), by distance; HD models drawn beyond 300 m; LODs drawn.
        if (havePrevious && drawnBefore.size() == drawnNow.size()) {
            for (std::size_t e = 0; e < entities.size(); ++e) {
                const auto& r = entities[e];
                if (!drawnNow[e] || r.numLodChildren > 0) continue;
                const float d = Distance(r.position, camera);
                if (d > 300.f) ++hdFarSum;
                if (drawnBefore[e] || r.lod < 0 || !drawnBefore[static_cast<std::size_t>(r.lod)]) continue;
                ++swaps[d < 150.f ? 0 : d < 300.f ? 1 : d < 500.f ? 2 : 3];
            }
            for (std::size_t e = 0; e < entities.size(); ++e) {
                if (drawnNow[e] && entities[e].numLodChildren > 0) ++lodsDrawnSum;
            }
        }
        // PROBE_SWAP_LOG=<metres>: name the instant LOD <-> HD swaps nearer than that (the rules of
        // sa::LodSwapMeter), with the entity's fade state.
        if (const char* swapLog = std::getenv("PROBE_SWAP_LOG"); swapLog && previousFades.size() == swapFades.size()) {
            const float limit = static_cast<float>(std::atof(swapLog));
            for (std::size_t e = 0; e < entities.size(); ++e) {
                const auto& r = entities[e];
                if (r.lod < 0 || r.removed) continue;
                const auto lod = static_cast<std::size_t>(r.lod);
                const bool up = previousFades[e] <= 0.f && swapFades[e] >= 1.f && previousFades[lod] > 0.f;
                const bool down = previousFades[e] > 0.f && swapFades[e] <= 0.f && previousFades[lod] <= 0.f && swapFades[lod] >= 1.f;
                const float d = Distance(r.position, camera);
                if ((!up && !down) || d >= limit) continue;
                const auto id = static_cast<std::int32_t>(e);
                std::printf("swap %.2f s: %s %zu %s at %.0f m, fade %.2f -> %.2f, LOD %s %.2f -> %.2f (children %d), alpha %d out %d, "
                            "on screen %d (previous view %d), rw %d\n", t, up ? "LOD->HD" : "HD->LOD", e,
                            core.Model(r.model)->name.c_str(), d, previousFades[e], swapFades[e],
                            core.Model(entities[lod].model)->name.c_str(), previousFades[lod], swapFades[lod],
                            entities[lod].numLodChildren, core.Renderer().EntityAlpha(id), core.Renderer().EntityFadingOut(id) ? 1 : 0,
                            sphereIn(id, inputs.camera) ? 1 : 0, sphereIn(id, previousView) ? 1 : 0, r.hasRwObject ? 1 : 0);
            }
        }
        previousFades = swapFades;
        drawnBefore.swap(drawnNow);
        scannedBefore.assign(entities.size(), 0);
        for (const auto& entry : core.LastScanSectors()) scannedBefore[static_cast<std::size_t>(entry.entity)] = 1;
        previousView = inputs.camera;
        havePrevious = true;
        std::int32_t nearLods = 0, drawn = 0;
        const auto count = [&](std::int32_t e) {
            const auto& r = entities[static_cast<std::size_t>(e)];
            if (r.numLodChildren > 0) {
                if (Distance(r.position, camera) < 120.f) ++nearLods;
            } else {
                ++drawn;
            }
        };
        for (const auto e : lists.visibleLods) count(e);
        for (const auto e : lists.visibleEntities) count(e);
        for (const auto& entry : lists.alphaEntities) count(entry.entity);
        if (std::getenv("PROBE_DEBUG") && f == std::atoi(std::getenv("PROBE_DEBUG"))) {
            std::vector<char> scanned(entities.size());
            for (const auto& e : core.LastScanSectors()) scanned[static_cast<std::size_t>(e.entity)] = 1;
            for (const auto e : lists.visibleLods) {
                const auto& r = entities[static_cast<std::size_t>(e)];
                if (Distance(r.position, camera) >= 120.f) continue;
                std::printf("LOD %d %s at %.0f %.0f children %d:", e, core.Model(r.model)->name.c_str(), r.position.x,
                            r.position.y, r.numLodChildren);
                for (std::size_t c = 0; c < entities.size(); ++c) {
                    if (entities[c].lod != e || !core.EntityAlive(static_cast<std::int32_t>(c))) continue;
                    const auto& m = core.Renderer().Models()[static_cast<std::size_t>(entities[c].model)];
                    std::printf(" [%s scanned %d loaded %d rw %d onscreen %d dist %.0f draw %.0f]", core.Model(entities[c].model)->name.c_str(),
                                scanned[c], m.loaded ? 1 : 0, entities[c].hasRwObject ? 1 : 0,
                                core.Renderer().IsEntityOnScreen(static_cast<std::int32_t>(c)) ? 1 : 0,
                                Distance(entities[c].position, camera), m.drawDistance);
                }
                std::printf("\n");
            }
        }
        if (mode == "place" && f + 1 == frames) {
            const std::string filter = std::getenv("PROBE_FILTER") ? std::getenv("PROBE_FILTER") : "";
            std::vector<const char*> listed(entities.size(), nullptr);
            const auto mark = [&](std::int32_t e, const char* list) { listed[static_cast<std::size_t>(e)] = list; };
            for (const auto e : lists.visibleLods) mark(e, "lods");
            for (const auto e : lists.visibleEntities) mark(e, "entities");
            for (const auto& entry : lists.alphaEntities) mark(entry.entity, "alpha");
            for (const auto& entry : lists.alphaUnderwaterEntities) mark(entry.entity, "underwater");
            std::vector<int> bigScan(entities.size(), -1);
            for (const auto& entry : core.LastScanBigBuildings()) bigScan[static_cast<std::size_t>(entry.entity)] = entry.nearCamera ? 1 : 0;
            std::printf("stream requests this frame %zu\n", lists.streamRequests.size());
            for (std::size_t e = 0; e < entities.size(); ++e) {
                if (!core.EntityAlive(static_cast<std::int32_t>(e))) continue;
                const auto& r = entities[e];
                const std::string& name = core.Model(r.model)->name;
                if (!filter.empty() && name.find(filter) == std::string::npos) continue;
                const auto& m = core.Renderer().Models()[static_cast<std::size_t>(r.model)];
                std::printf("big %d scan %2d ", r.bigBuilding ? 1 : 0, bigScan[e]);
                std::printf("%-10s %5zu %-16s at %7.1f %7.1f %6.1f dist %6.1f draw %5.0f lod %5d children %d/%d uw %d "
                            "visible %d loaded %d rw %d onscreen %d\n",
                            listed[e] ? listed[e] : "-", e, name.c_str(), r.position.x, r.position.y, r.position.z,
                            Distance(r.position, camera), m.drawDistance, r.lod, r.numLodChildrenRendered,
                            r.numLodChildren, r.underwater ? 1 : 0, r.visible ? 1 : 0, m.loaded ? 1 : 0,
                            r.hasRwObject ? 1 : 0, core.Renderer().IsEntityOnScreen(static_cast<std::int32_t>(e)) ? 1 : 0);
            }
        }
        worstNearLods = std::max(worstNearLods, nearLods);
        worstDrawn = std::min(worstDrawn, drawn);
        sumNearLods += nearLods;
        hdDrawnSum += drawn;
        if (mode == "route" && t <= routeEnd) {
            ++onRoadFrames;
            onRoadPop100 += framePop100;
            onRoadNearLods += nearLods;
            onRoadSwapInstant += frameSwaps;
        }
        totalNearLods += nearLods;
        peakNearLods = std::max(peakNearLods, nearLods);
        if ((f + 1) % intervalFrames == 0) {
            std::printf("%6.2f %8.0f %4d/%-3d %9d %6u %7d %6d %6d %6lld\n", t, std::fmod(yaw * 57.29578f, 360.f), worstNearLods,
                        sumNearLods / intervalFrames, worstDrawn, core.MemoryUsed() / 1024, core.NumModelsRequested(),
                        host.modelsDeleted - deleted0, host.readsStarted - reads0, static_cast<long long>(intervalPop));
            intervalPop = 0;
            worstNearLods = 0;
            worstDrawn = 1 << 30;
            sumNearLods = 0;
            deleted0 = host.modelsDeleted;
            reads0 = host.readsStarted;
        }
    }
    if (stateLog) std::fclose(stateLog);
    if (profiling && !profiles.empty()) {
        // p50 / p99 / max of each part over the steps, then the slowest steps part by part.
        const auto column = [&](auto get) {
            std::vector<double> v;
            for (const auto& p : profiles) v.push_back(static_cast<double>(get(p)));
            return v;
        };
        const auto row = [&](const char* name, const std::vector<double>& v) {
            double sum = 0;
            for (const double x : v) sum += x;
            std::printf("  %-14s p50 %8.3f  p99 %8.3f  max %8.3f  mean %8.3f\n", name, Percentile(v, 0.5), Percentile(v, 0.99),
                        *std::max_element(v.begin(), v.end()), sum / static_cast<double>(v.size()));
        };
        std::printf("step profile (%zu steps, ms):\n", profiles.size());
        row("total", column([](const auto& p) { return p.totalMs; }));
        for (int part = 0; part < sa::StreamingStepProfile::Count; ++part) {
            row(sa::StreamingStepProfile::kNames[part], column([part](const auto& p) { return p.ms[static_cast<std::size_t>(part)]; }));
        }
        std::printf("counts (p50 / p99 / max):\n");
        const auto counts = [&](const char* name, const std::vector<double>& v) {
            std::printf("  %-22s %10.0f %10.0f %10.0f\n", name, Percentile(v, 0.5), Percentile(v, 0.99), *std::max_element(v.begin(), v.end()));
        };
        counts("requestsBeforeLoad", column([](const auto& p) { return p.requestsBeforeLoad; }));
        counts("nextFileOnCdCalls", column([](const auto& p) { return p.nextFileOnCdCalls; }));
        counts("nextFileOnCdVisited", column([](const auto& p) { return p.nextFileOnCdVisited; }));
        counts("sectorEntitiesVisited", column([](const auto& p) { return p.sectorEntitiesVisited; }));
        counts("modelsConverted", column([](const auto& p) { return p.modelsConverted; }));
        counts("modelsRemoved", column([](const auto& p) { return p.modelsRemoved; }));
        counts("iplsLoaded", column([](const auto& p) { return p.iplsLoaded; }));
        counts("iplsRemoved", column([](const auto& p) { return p.iplsRemoved; }));
        counts("entitiesAdded", column([](const auto& p) { return p.entitiesAdded; }));
        counts("entitiesRemoved", column([](const auto& p) { return p.entitiesRemoved; }));
        counts("rwObjectsChanged", column([](const auto& p) { return p.rwObjectsChanged; }));
        std::vector<std::size_t> order(profiles.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return profiles[a].totalMs > profiles[b].totalMs; });
        std::printf("slowest steps:\n");
        for (std::size_t k = 0; k < std::min<std::size_t>(order.size(), 12); ++k) {
            const auto& p = profiles[order[k]];
            std::printf("  step %zu: %.3f ms;", order[k] + 1, p.totalMs);
            for (int part = 0; part < sa::StreamingStepProfile::Count; ++part) {
                if (p.ms[static_cast<std::size_t>(part)] >= 0.05) std::printf(" %s %.2f", sa::StreamingStepProfile::kNames[part], p.ms[static_cast<std::size_t>(part)]);
            }
            std::printf("; reqs %d, cd %d/%lld, scan %lld, conv %d, rm %d, ipl +%d -%d, ent +%d -%d, rw %d\n", p.requestsBeforeLoad,
                        p.nextFileOnCdCalls, static_cast<long long>(p.nextFileOnCdVisited), static_cast<long long>(p.sectorEntitiesVisited),
                        p.modelsConverted, p.modelsRemoved, p.iplsLoaded, p.iplsRemoved, p.entitiesAdded, p.entitiesRemoved,
                        p.rwObjectsChanged);
        }
    }
    std::printf("summary: mode %s, %d frames, near LODs per frame %.2f, peak %d, models evicted %d, reads %d\n",
                mode.c_str(), frames, static_cast<double>(totalNearLods) / frames, peakNearLods, host.modelsDeleted,
                host.readsStarted);
    const double secs = static_cast<double>(frames) / fps;
    std::printf("pop-in: %.2f/s within 50 m, %.2f/s within 100 m, %.2f/s at any distance; HD drawn per frame %.0f\n",
                pop50 / secs, pop100 / secs, popAll / secs, static_cast<double>(hdDrawnSum) / frames);
    std::printf("far: HD beyond 300 m per frame %.1f, LODs drawn per frame %.1f; LOD->HD swaps/s < 150 m %.2f, 150-300 m %.2f, "
                "300-500 m %.2f, >= 500 m %.2f\n", static_cast<double>(hdFarSum) / frames,
                static_cast<double>(lodsDrawnSum) / frames, swaps[0] / secs, swaps[1] / secs, swaps[2] / secs, swaps[3] / secs);
    if (onRoadFrames > 0) {
        std::printf("on the road (%.1f s): pop-in %.2f/s within 100 m, near LODs per frame %.2f\n",
                    static_cast<double>(onRoadFrames) / fps, onRoadPop100 / (static_cast<double>(onRoadFrames) / fps),
                    static_cast<double>(onRoadNearLods) / onRoadFrames);
    }
    {
        // LOD <-> HD swaps without a transition (the HD or the LOD drawn at once at full alpha),
        // with one, and the same entity swapping again within 1 s; < 100 m / < 300 m / any.
        const auto& c = swapMeter.Counts();
        const auto rate = [secs](std::int64_t n) { return static_cast<double>(n) / secs; };
        std::printf("lod swaps instant per s: LOD->HD %.2f / %.2f / %.2f, HD->LOD %.2f / %.2f / %.2f (< 100 m / < 300 m / any); "
                    "with a transition %.2f / %.2f; repeats within 1 s %.2f / %.2f / %.2f; frames with one %.1f%%, worst frame %d\n",
                    rate(c.lodToHdInstant[0]), rate(c.lodToHdInstant[1]), rate(c.lodToHdInstant[2]), rate(c.hdToLodInstant[0]),
                    rate(c.hdToLodInstant[1]), rate(c.hdToLodInstant[2]), rate(c.lodToHdFaded[2]), rate(c.hdToLodFaded[2]),
                    rate(c.repeats[0]), rate(c.repeats[1]), rate(c.repeats[2]),
                    c.frames > 0 ? 100.0 * static_cast<double>(c.framesWithInstant) / static_cast<double>(c.frames) : 0.0,
                    c.worstFrame);
        std::printf("pops per s: appear %.2f / %.2f / %.2f, vanish %.2f / %.2f / %.2f (< 100 m / < 300 m / any); "
                    "frames with one %.1f%%, worst frame %d\n",
                    rate(c.appearInstant[0]), rate(c.appearInstant[1]), rate(c.appearInstant[2]), rate(c.vanishInstant[0]),
                    rate(c.vanishInstant[1]), rate(c.vanishInstant[2]),
                    c.frames > 0 ? 100.0 * static_cast<double>(c.framesWithPop) / static_cast<double>(c.frames) : 0.0,
                    c.worstPopFrame);
        if (onRoadFrames > 0) {
            std::printf("on the road: instant lod swaps %.2f/s\n",
                        static_cast<double>(onRoadSwapInstant) / (static_cast<double>(onRoadFrames) / fps));
        }
    }
    std::printf("re-entries within %.1f s of full HD (< 200 m): %lld, degraded (LOD shows) %lld, of them below half alpha %lld\n", hold,
                static_cast<long long>(reentries), static_cast<long long>(degraded), static_cast<long long>(degradedDeep));
    std::printf("cpu: Update %.3f ms mean %.3f max (%lld steps), ConstructRenderList %.3f ms mean %.3f max; memory %u KB of %u KB\n",
                updates ? updateMs / updates : 0.0, updateMax, static_cast<long long>(updates), listMs / frames, listMax,
                core.MemoryUsed() / 1024, core.MemoryAvailable() / 1024);
    return 0;
}
