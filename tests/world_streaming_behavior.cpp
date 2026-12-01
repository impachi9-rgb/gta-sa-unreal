#include "MapData.h"
#include "WorldStreaming.h"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <set>
#include <string>
#include <vector>

// Expectations from the gta_sa.exe 1.0 US CFileLoader, CStreaming and CIplStore code paths
// (gta-reversed as the map, LinkLods read in the disassembly).
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Has(const std::vector<std::int32_t>& list, std::int32_t value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

std::vector<std::uint8_t> Bytes(const std::string& text) { return {text.begin(), text.end()}; }

// Reads complete when the test says so; created and deleted models are recorded.
class Host : public sa::StreamingHost {
public:
    std::vector<std::int32_t> reads[2];
    bool done[2]{};
    bool autoComplete{true};
    std::set<std::int32_t> models;
    std::vector<std::int32_t> added, removed;
    std::set<std::int32_t> failing;
    std::vector<std::int32_t> readOrder; // every model read, in the order the reads started
    void StartRead(std::int32_t channel, std::span<const std::int32_t> list) override {
        reads[channel].assign(list.begin(), list.end());
        readOrder.insert(readOrder.end(), list.begin(), list.end());
        done[channel] = autoComplete;
    }
    bool IsReadDone(std::int32_t channel) override { return done[channel]; }
    void SyncRead(std::int32_t channel) override { done[channel] = true; }
    bool CreateModel(std::int32_t model) override {
        if (failing.count(model)) {
            return false;
        }
        models.insert(model);
        return true;
    }
    void DeleteModel(std::int32_t model) override { models.erase(model); }
    void EntityAdded(std::int32_t entity) override { added.push_back(entity); }
    void EntityRemoved(std::int32_t entity) override { removed.push_back(entity); }
};

void Parsing() {
    std::vector<sa::IdeModel> models;
    sa::ParseIde("objs\n"
                 "100, hd_a, tex, 120, 0\n"
                 "101, hd_b, tex, 1, 3.5, 4\n"       // draw distance below 4: the mesh-count form
                 "102, hd_c, tex, 2, 80, 90, 0\n"
                 "# comment\n"
                 "bad line\n"
                 "end\n"
                 "tobj\n"
                 "110, lamp_nt, tex, 50, 0, 20, 6\n"
                 "111, lamp_dy, tex, 50, 0, 6, 20\n"
                 "end\n"
                 "anim\n"
                 "120, door, tex, doorAnim, 60, 0\n"
                 "end\n"
                 "2dfx\n"
                 "1, 2, 3\n"
                 "end\n",
                 models);
    Check(models.size() == 6, "IDE: five objects and one anim, malformed and 2dfx lines skipped");
    Check(models[0].id == 100 && models[0].drawDistance == 120.0f, "objs 5-field form");
    Check(models[1].id == 101 && models[1].drawDistance == 3.5f && models[1].flags == 4, "objs mesh count 1");
    Check(models[2].id == 102 && models[2].drawDistance == 80.0f, "objs mesh count 2 keeps the first distance");
    Check(models[3].kind == sa::IdeKind::TimeObject && models[3].timeOn == 20 && models[3].timeOff == 6, "tobj times");
    Check(models[5].kind == sa::IdeKind::AnimatedObject && models[5].anim == "doorAnim", "anim line");
    sa::LinkTimeModels(models);
    Check(models[3].otherTimeModel == 111 && models[4].otherTimeModel == 110, "_nt/_dy pair point at each other");

    sa::IplFile file;
    sa::ParseIpl(Bytes("inst\n"
                       "100, hd_a, 3, 1.5, 2, 3, 0, 0, 0.7071068, 0.7071068, -1\n"
                       "end\n"
                       "enex\n"
                       "10, 20, 30, 90, 2, 2, 8, 40, 50, 60, 180, 3, 4, \"BARBERS\", 0, 2, 0, 24\n"
                       "end\n"
                       "cars\n"
                       "1, 2, 3, 45, 400, -1, -1, 0, 0, 0, 0, 10000\n"
                       "end\n"),
                 file);
    Check(file.instances.size() == 1 && file.instances[0].AreaCode() == 3 && file.instances[0].lodIndex == -1,
          "text inst line");
    Check(file.entryExits.size() == 1 && file.entryExits[0].name == "BARBERS" && file.entryExits[0].area == 3 &&
              file.entryExits[0].exit.y == 50.0f,
          "enex line with the quoted name");
    Check(file.carGenerators.size() == 1 && file.carGenerators[0].model == 400 && file.carGenerators[0].maxDelay == 10000,
          "cars line");

    // A binary IPL: one instance and one car generator.
    std::vector<std::uint8_t> binary(0x4C + 40 + 48, 0);
    std::memcpy(binary.data(), "bnry", 4);
    const std::uint32_t one = 1, instOffset = 0x4C, carOffset = 0x4C + 40;
    std::memcpy(binary.data() + 4, &one, 4);
    std::memcpy(binary.data() + 20, &one, 4);
    std::memcpy(binary.data() + 28, &instOffset, 4);
    std::memcpy(binary.data() + 60, &carOffset, 4);
    const float x = 7.0f, w = 1.0f;
    const std::int32_t model = 100, lod = 5;
    const std::uint32_t flags = 0x400 | 2;
    std::memcpy(binary.data() + instOffset, &x, 4);
    std::memcpy(binary.data() + instOffset + 24, &w, 4);
    std::memcpy(binary.data() + instOffset + 28, &model, 4);
    std::memcpy(binary.data() + instOffset + 32, &flags, 4);
    std::memcpy(binary.data() + instOffset + 36, &lod, 4);
    const std::int32_t car = 411;
    std::memcpy(binary.data() + carOffset + 16, &car, 4);
    sa::IplFile parsed;
    Check(sa::ParseIpl(binary, parsed), "binary IPL parses");
    Check(parsed.binary && parsed.instances.size() == 1 && parsed.instances[0].position.x == 7.0f &&
              parsed.instances[0].lodIndex == 5 && parsed.instances[0].Underwater() && parsed.instances[0].AreaCode() == 2,
          "binary instance fields");
    Check(parsed.carGenerators.size() == 1 && parsed.carGenerators[0].model == 411, "binary car generator");
    binary.resize(0x4C + 10);
    Check(!sa::ParseIpl(binary, parsed), "a truncated binary IPL is rejected");

    const auto level = sa::ParseLevelFile("# x\nIDE maps/a.ide\r\nCOLFILE 0 maps/coll/x.col\nIPL maps/la/LAe.ipl\n");
    Check(level.size() == 3 && level[1].keyword == "COLFILE" && level[1].path == "maps/coll/x.col" &&
              level[2].path == "maps/la/LAe.ipl",
          "level file directives");
    Check(sa::IsIplInterior("GEN_INT1") && !sa::IsIplInterior("lae"), "interior IPL names");
    Check(sa::IplBaseName("maps\\LA\\LAe.IPL") == "lae", "IPL base name");
}

sa::StreamingModelData Box(float half, std::uint32_t size = 4096) {
    sa::StreamingModelData data;
    data.boxMin = {-half, -half, 0.0f};
    data.boxMax = {half, half, 2.0f * half};
    data.sphereCentre = {0.0f, 0.0f, half};
    data.sphereRadius = half * 1.8f;
    data.hasCollision = true;
    data.hasCollisionVolumes = true;
    data.sizeBytes = size;
    return data;
}

sa::IplInstance Inst(std::int32_t model, float x, float y, std::int32_t lod = -1, std::uint32_t flags = 0) {
    sa::IplInstance instance;
    instance.model = model;
    instance.position = {x, y, 0.0f};
    instance.lodIndex = lod;
    instance.flags = flags;
    return instance;
}

// Models: 1 = HD (draw 100), 2 = its LOD (draw 1000), 3 = another HD near the start,
// 4 = a far-drawing building (draw 400, a big building at load).
struct World {
    Host host;
    sa::WorldStreaming streaming;
    std::int32_t lod{-1};
    explicit World(std::uint32_t memory = 50u * 1024u * 1024u) {
        std::vector<sa::IdeModel> models;
        sa::ParseIde("objs\n1, hd, t, 100, 0\n2, lod, t, 1000, 0\n3, near, t, 100, 0\n4, tower, t, 400, 0\nend\n",
                     models);
        streaming.SetHost(&host);
        streaming.RegisterModels(models);
        streaming.SetModelData(1, Box(5));
        streaming.SetModelData(2, Box(20));
        streaming.SetModelData(3, Box(2));
        streaming.SetModelData(4, Box(10));
        sa::IplFile stream;
        stream.instances = {Inst(1, 500, 500, 0)};
        streaming.AddIplSlot("lae_stream0.ipl", stream);
        sa::IplFile base;
        base.instances = {Inst(2, 500, 500), Inst(3, 10, 10), Inst(4, -500, 0)};
        streaming.LoadSceneIpl("maps/la/LAe.ipl", base, 1.0f);
        streaming.SetCdLayout();
        streaming.SetMemoryAvailable(memory);
        lod = 0;
    }
    sa::StreamingUpdateInputs At(float x, float y) const {
        sa::StreamingUpdateInputs in;
        in.camera = {x, y, 10.0f};
        in.player = {x, y, 0.0f};
        in.clockHours = 12;
        return in;
    }
};

void SceneLoad() {
    World world;
    auto& renderer = world.streaming.Renderer();
    Check(renderer.Entities()[0].bigBuilding, "a LOD with a stream IPL child is a big building (LinkLods)");
    Check(renderer.Entities()[0].numLodChildren == 0, "the stream child is counted out again (RemoveRelatedIpls)");
    Check(!renderer.Entities()[1].bigBuilding, "a 100 m building is not big");
    Check(renderer.Entities()[2].bigBuilding, "draw distance x multiplier over 300 makes a big building");
    const auto& slot = world.streaming.IplSlots()[1];
    Check(slot.staticIdx == 0 && !slot.disableDynamicStreaming && !slot.isInterior, "stream IPL linked to its base");
    Check(slot.left == 495.0f - 200.0f && slot.right == 505.0f + 200.0f, "IPL box: instance bound rect grown by 200");
    Check(!slot.loaded, "the stream IPL is unloaded after scene setup");
    Check(world.streaming.SectorBuildings(60, 60).size() == 1, "the near building is in sector (60, 60)");
    Check(world.streaming.LodList(17, 17).size() == 1, "the LOD is in LOD sector (17, 17)");
    Check(world.streaming.Info(1).cdOffset == 0 && world.streaming.Info(1).nextOnCd == 2, "virtual CD order by model id");
}

void IplStreaming() {
    World world;
    auto& s = world.streaming;
    s.Update(world.At(500, 500));
    // LoadIpls requests the IPL as a priority request; EnsureIplsAreInMemory loads it at once.
    Check(s.IplSlots()[1].loaded, "the stream IPL near the player is loaded");
    Check(s.Renderer().Entities()[0].numLodChildren == 1, "the loaded HD is a LOD child again");
    Check(world.host.added.size() == 4, "the IPL's entity was added to the world");
    const auto hd = world.host.added.back();
    Check(s.EntityIpl(hd) == 1 && s.Renderer().Entities()[static_cast<std::size_t>(hd)].lod == 0, "HD links to its LOD");
    // Far away, LoadIpls removes it and the HD leaves the world.
    s.Update(world.At(-2000, -2000));
    Check(!s.IplSlots()[1].loaded, "the far stream IPL is removed");
    Check(!s.EntityAlive(hd) && Has(world.host.removed, hd), "its entity is destroyed");
    Check(s.Renderer().Entities()[0].numLodChildren == 0, "the LOD lost the child");
}

void ModelRequests() {
    World world;
    auto& s = world.streaming;
    world.host.autoComplete = false;
    s.Update(world.At(10, 10));
    // AddModelsToRequestList asks for model 3 (the building in the camera's sector) and its
    // texture dictionary; the dictionary is read first, and the model, not read this frame, is
    // purged until the next frame requests it again.
    const std::int32_t txd = sa::kResourceTxd + s.TxdSlot(3);
    Check(s.Info(txd).state == sa::StreamLoadState::Reading, "the near model's texture dictionary is being read");
    Check(Has(world.host.reads[0], txd) || Has(world.host.reads[1], txd), "the host was asked to read it");
    Check(s.Info(1).state == sa::StreamLoadState::NotLoaded, "models outside 80 m are not requested");
    world.host.done[0] = world.host.done[1] = true;
    world.host.autoComplete = true;
    for (int frame = 0; frame < 4; ++frame) {
        s.Update(world.At(10, 10));
    }
    world.host.autoComplete = false;
    Check(s.IsModelLoaded(3) && world.host.models.count(3), "the model loads once the read completes");
    Check(Has(s.LoadedList(), 3), "a loaded map model enters the loaded list");
    Check(s.Renderer().Models()[3].alpha == 0, "a streamed atomic model starts at alpha 0 (fades in)");
    Check(s.MemoryUsed() == (s.Info(3).cdSize + s.Info(sa::kResourceTxd + s.TxdSlot(3)).cdSize) * 2048u,
          "memory used counts the model's sectors and its texture dictionary's");

    sa::RendererInputs in;
    in.camera = sa::CameraFrustum::Make({10, -20, 10}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 70.0f, 640, 480, 0.1f, 800.0f);
    in.farClipPlane = 800.0f;
    in.clockHours = 12;
    s.ConstructRenderList(in);
    Check(s.Renderer().Entities()[1].hasRwObject && s.ModelRefCount(3) == 1, "rendering instances the entity");
    Check(s.RwObjectInstances().size() == 1 && s.NumRwObjects() == 1, "the entity enters ms_rwObjectInstances");

    // Purge: a plain request that is not read this frame is dropped again.
    world.host.autoComplete = false;
    world.host.done[0] = world.host.done[1] = false;
    s.RequestModel(1, 0);
    Check(s.Info(1).state == sa::StreamLoadState::Requested, "request list entry");
    s.PurgeRequestList();
    Check(s.Info(1).state == sa::StreamLoadState::NotLoaded && s.NumModelsRequested() == 0,
          "PurgeRequestList drops non-priority requests");
    s.RequestModel(1, sa::kStreamKeepInMemory);
    s.PurgeRequestList();
    Check(s.Info(1).state == sa::StreamLoadState::Requested, "keep-in-memory requests survive the purge");
    s.RemoveModel(1);

    // Priority: with one priority request the plain one waits.
    s.RequestModel(4, 0);
    s.RequestModel(1, sa::kStreamPriorityRequest);
    Check(s.NumPriorityRequests() == 1, "priority request counted");
    s.LoadRequestedModels();
    Check(s.Info(1).state == sa::StreamLoadState::Reading && s.Info(4).state == sa::StreamLoadState::Requested,
          "only the priority request goes to a channel");
    Check(s.NumPriorityRequests() == 0, "the read clears its priority flag");
}

void MemoryPressure() {
    // Room for one model only: loading the second removes the unreferenced first one.
    World world(4096 + 2048);
    auto& s = world.streaming;
    s.RequestModel(3, 0);
    s.LoadAllRequestedModels(false);
    Check(s.IsModelLoaded(3), "first model loaded");
    s.RequestModel(1, 0);
    s.LoadAllRequestedModels(false);
    Check(s.IsModelLoaded(1) && !s.IsModelLoaded(3), "MakeSpaceFor removes the least used model");

    // A model a failed conversion leaves is requested again (ConvertBufferToObject).
    World retry;
    retry.host.failing.insert(3);
    retry.streaming.RequestModel(3, 0);
    retry.streaming.LoadRequestedModels();
    retry.streaming.LoadRequestedModels();
    Check(retry.streaming.Info(3).state != sa::StreamLoadState::Loaded, "a failed model is not loaded");
    Check(retry.streaming.NumModelsRequested() <= 1, "and waits in the request list for another read");
}

void TextureDictionaries() {
    // Models 1 and 2 share dictionary "shared", model 3 has its own; no world entities needed.
    std::vector<sa::IdeModel> models;
    sa::ParseIde("objs\n1, a, Shared, 100, 0\n2, b, shared, 100, 0\n3, c, own, 100, 0\nend\n", models);
    Host host;
    sa::WorldStreaming s;
    s.SetHost(&host);
    s.RegisterModels(models);
    for (std::int32_t model = 1; model <= 3; ++model) {
        s.SetModelData(model, Box(5, 4096));
    }
    s.SetTxdSize("SHARED", 3 * 2048);
    s.SetTxdSize("own", 2048);
    s.SetCdLayout();
    const std::int32_t shared = sa::kResourceTxd + s.TxdSlot(1);
    const std::int32_t own = sa::kResourceTxd + s.TxdSlot(3);
    Check(s.TxdSlot(1) == s.TxdSlot(2) && s.TxdSlot(1) != s.TxdSlot(3), "one CTxdStore slot per dictionary name, any case");
    Check(s.Info(shared).cdSize == 3 && s.Info(own).cdSize == 1, "the dictionaries' own sizes");

    // RequestModel requests the dictionary with the model's flags.
    host.autoComplete = false;
    s.RequestModel(1, sa::kStreamKeepInMemory);
    Check(s.Info(shared).state == sa::StreamLoadState::Requested && (s.Info(shared).flags & sa::kStreamKeepInMemory),
          "a DFF request requests its texture dictionary with the same flags");
    Check(s.NumModelsRequested() == 2, "both are on the request list");
    // The dictionary is read before the model: GetNextFileOnCd skips a DFF whose dictionary is
    // neither loaded nor being read.
    s.LoadRequestedModels();
    Check((Has(host.reads[0], shared) || Has(host.reads[1], shared)) && s.Info(1).state == sa::StreamLoadState::Requested,
          "the dictionary is read first; the model waits until it is being read");
    host.done[0] = host.done[1] = true;
    host.autoComplete = true;
    s.LoadAllRequestedModels(false);
    Check(s.IsModelLoaded(1) && s.Info(shared).state == sa::StreamLoadState::Loaded, "model and dictionary loaded");
    Check(s.TxdRefs(s.TxdSlot(1)) == 1, "the loaded model holds a reference to its dictionary");
    s.RequestModel(2, 0);
    s.LoadAllRequestedModels(false);
    Check(s.MemoryUsed() == (2 + 2 + 3) * 2048u, "a shared dictionary is counted once");
    Check(s.TxdRefs(s.TxdSlot(1)) == 2, "two models reference it");

    // A model whose dictionary is gone is removed and requested again (ConvertBufferToObject).
    s.RequestModel(3, 0);
    s.RemoveModel(own);
    s.LoadAllRequestedModels(false);
    Check(s.IsModelLoaded(3) && s.Info(own).state == sa::StreamLoadState::Loaded,
          "a model requests its dictionary again before it loads");

    // RemoveLeastUsedModel: a referenced dictionary stays; once its models are gone it goes.
    s.RemoveModel(1);
    s.RemoveModel(2);
    Check(s.TxdRefs(s.TxdSlot(1)) == 0 && s.Info(shared).state == sa::StreamLoadState::Loaded,
          "removing the models drops the references, not the dictionary");
    s.RemoveModel(3);
    bool removed = false;
    while (s.RemoveLeastUsedModel(0)) {
        removed = true;
    }
    Check(removed && s.Info(shared).state == sa::StreamLoadState::NotLoaded && s.Info(own).state == sa::StreamLoadState::NotLoaded,
          "unreferenced dictionaries are removed by RemoveLeastUsedModel");
    Check(s.MemoryUsed() == 0, "and their memory is freed");

    // A dictionary a requested model still needs is not removed.
    host.autoComplete = false;
    s.RequestModel(own, 0);
    host.autoComplete = true;
    s.LoadAllRequestedModels(false);
    host.autoComplete = false;
    host.done[0] = host.done[1] = false;
    s.RequestModel(3, 0);
    while (s.RemoveLeastUsedModel(0)) {
    }
    Check(s.Info(own).state == sa::StreamLoadState::Loaded, "AreTexturesUsedByRequestedModels keeps it");
}

void TimeAndArea() {
    World world;
    auto& s = world.streaming;
    auto in = world.At(10, 10);
    in.currArea = 5;
    s.Update(in);
    Check(s.Info(3).state == sa::StreamLoadState::NotLoaded, "entities of another area are not requested");
}


}

// Two buildings: model 5 ahead of a camera at (10, -20) looking north, model 6 behind it.
struct ScanWorldFixture {
    Host host;
    sa::WorldStreaming streaming;
    explicit ScanWorldFixture(bool nearVisibleFirst = false) {
        std::vector<sa::IdeModel> models;
        sa::ParseIde("objs\n5, ahead, ta, 100, 0\n6, behind, tb, 100, 0\nend\n", models);
        streaming.SetHost(&host);
        streaming.RegisterModels(models);
        streaming.SetModelData(5, Box(2));
        streaming.SetModelData(6, Box(2));
        sa::IplFile base;
        base.instances = {Inst(5, 10, 10), Inst(6, 10, -50)};
        streaming.LoadSceneIpl("maps/la/LAe.ipl", base, 1.0f);
        streaming.SetCdLayout();
        sa::StreamingOptions options;
        options.nearVisibleFirst = nearVisibleFirst;
        streaming.SetOptions(options);
    }
    static sa::RendererInputs Camera(float y, float forwardY) {
        sa::RendererInputs in;
        in.camera = sa::CameraFrustum::Make({10, y, 2}, {forwardY, 0, 0}, {0, forwardY, 0}, {0, 0, 1}, 70.0f, 640, 480,
                                            0.1f, 800.0f);
        in.farClipPlane = 800.0f;
        in.clockHours = 12;
        return in;
    }
    static sa::StreamingUpdateInputs Step(float y) {
        sa::StreamingUpdateInputs in;
        in.camera = {10, y, 2};
        in.player = {10, y, 0};
        in.clockHours = 12;
        return in;
    }
};

void RendererRequests() {
    // CRenderer::ScanWorld / ScanSectorList: only the sectors in the view polygon are visited and
    // a StreamMe entity requests its model only on screen.
    {
        ScanWorldFixture world;
        auto& s = world.streaming;
        world.host.autoComplete = false;
        s.ConstructRenderList(ScanWorldFixture::Camera(-20, 1));
        Check(s.Info(5).state == sa::StreamLoadState::Requested, "the building on screen requests its model");
        Check(s.Info(6).state == sa::StreamLoadState::NotLoaded, "the building behind the camera is not visited");
        const auto& scanned = s.LastScanSectors();
        Check(std::any_of(scanned.begin(), scanned.end(), [](const sa::ScanEntry& e) { return e.nearCamera; }),
              "a sector 30 m ahead is near the camera");
        // ms_loadingPriority: the unloaded model near the camera keeps CStreaming::Update from
        // adding the models around the camera (0x40E6C9).
        s.Update(ScanWorldFixture::Step(-20));
        Check(s.Info(6).state == sa::StreamLoadState::NotLoaded &&
                  s.Info(sa::kResourceTxd + s.TxdSlot(6)).state == sa::StreamLoadState::NotLoaded,
              "with ms_loadingPriority the 80 m request pass is skipped");
    }
    {
        ScanWorldFixture world;
        auto& s = world.streaming;
        world.host.autoComplete = false;
        // Looking south from (10, -20): model 6 is ahead, model 5 behind.
        s.ConstructRenderList(ScanWorldFixture::Camera(-20, -1));
        Check(s.Info(5).state == sa::StreamLoadState::NotLoaded && s.Info(6).state == sa::StreamLoadState::Requested,
              "looking the other way the other building is the request");
        s.RequestModel(6, 0);
        s.LoadAllRequestedModels(false);
        Check(s.IsModelLoaded(6), "the building ahead loads");
        // Nothing unloaded is on screen now: ms_loadingPriority stays clear and Update's 80 m pass
        // requests the building behind the camera.
        s.ConstructRenderList(ScanWorldFixture::Camera(-20, -1));
        s.Update(ScanWorldFixture::Step(-20));
        const bool asked5 = s.Info(5).state != sa::StreamLoadState::NotLoaded ||
                            s.Info(sa::kResourceTxd + s.TxdSlot(5)).state != sa::StreamLoadState::NotLoaded;
        Check(asked5, "without ms_loadingPriority the 80 m pass requests around the camera");
    }
    // StreamingOptions::nearVisibleFirst (a deviation): the nearer request is read first, where
    // the exe's CD order reads model 5 first.
    for (const bool nearFirst : {false, true}) {
        ScanWorldFixture world(nearFirst);
        auto& s = world.streaming;
        for (int step = 0; step < 6; ++step) {
            s.Update(ScanWorldFixture::Step(-45));
        }
        const auto& order = world.host.readOrder;
        const auto at = [&](std::int32_t model) { return std::find(order.begin(), order.end(), model) - order.begin(); };
        Check(s.IsModelLoaded(5) && s.IsModelLoaded(6), "both buildings load");
        Check(nearFirst ? at(6) < at(5) : at(5) < at(6),
              nearFirst ? "near first: the building 5 m away is read before the one 55 m away"
                        : "CD order: model 5 is read before model 6");
    }
}

// WorldStreaming::SetInstantScene (a deviation, bug 235): during a cutscene the render list loads
// what it requests at once and draws it opaque in the same frame; outside it the list only
// requests and an entity fades in by 16 per list.
void InstantScene() {
    const auto drawn = [](const sa::RenderLists& lists, std::int32_t entity) {
        return Has(lists.visibleEntities, entity) ||
               std::any_of(lists.alphaEntities.begin(), lists.alphaEntities.end(),
                           [&](const sa::RenderListEntry& e) { return e.entity == entity; });
    };
    const auto camera = [](float forwardY) {
        sa::RendererInputs in = ScanWorldFixture::Camera(-20, forwardY);
        return in;
    };
    sa::StreamingOptions options;
    options.entityFade = true;
    {
        ScanWorldFixture world;
        world.streaming.SetOptions(options);
        world.host.autoComplete = false;
        const auto& lists = world.streaming.ConstructRenderList(camera(1));
        Check(world.streaming.Info(5).state == sa::StreamLoadState::Requested && !drawn(lists, 0),
              "normal: the building on screen is only requested");
    }
    ScanWorldFixture world;
    auto& s = world.streaming;
    s.SetOptions(options);
    world.host.autoComplete = false;
    s.SetInstantScene(true);
    {
        const auto& lists = s.ConstructRenderList(camera(1));
        Check(s.IsModelLoaded(5), "instant: the building on screen loads within the list");
        Check(drawn(lists, 0) && s.Renderer().EntityAlpha(0) == 255, "instant: it is drawn opaque in that list");
        Check(s.InstantSceneLoads() == 1, "instant: one LoadAllRequestedModels for the list");
    }
    {
        const auto& lists = s.ConstructRenderList(camera(-1));
        Check(s.IsModelLoaded(6) && drawn(lists, 1) && s.Renderer().EntityAlpha(1) == 255,
              "instant: after a cut the other building is loaded and opaque at once");
        Check(!drawn(lists, 0) && s.Renderer().EntityAlpha(0) == 0, "instant: the building behind is cut, not faded out");
    }
    {
        const auto loads = s.InstantSceneLoads();
        s.ConstructRenderList(camera(-1));
        Check(s.InstantSceneLoads() == loads, "instant: a list with nothing to request loads nothing");
    }
    s.SetInstantScene(false);
    {
        const auto& lists = s.ConstructRenderList(camera(1));
        Check(drawn(lists, 0) && s.Renderer().EntityAlpha(0) == 16, "after the cutscene an entity coming into view fades in again");
    }
}

// StreamingOptions of bug 151 (a deviation): the preload ring, the prefetch ahead of the
// player's car and the LODs all around. The camera stands
// at (10, -20), 2 m up, looking north; nothing is on screen behind it.
void GenerousRequests() {
    struct World {
        Host host;
        sa::WorldStreaming streaming;
        explicit World(const sa::StreamingOptions& options) {
            std::vector<sa::IdeModel> models;
            sa::ParseIde("objs\n"
                         "7, far_behind, t7, 100, 0\n"   // 180 m behind: beyond 100 m + 50 m
                         "8, near_behind, t8, 100, 0\n"  // 120 m behind: within 100 m + 50 m, beyond 80 m
                         "9, far_ahead, t9, 100, 0\n"    // 320 m ahead: only the prefetch reaches it
                         "10, big_lod, t10, 1000, 0\n"   // a big building 580 m behind
                         "end\n",
                         models);
            streaming.SetHost(&host);
            streaming.RegisterModels(models);
            for (std::int32_t m = 7; m <= 10; ++m) streaming.SetModelData(m, Box(2));
            sa::IplFile base;
            base.instances = {Inst(7, 10, -200), Inst(8, 10, -140), Inst(9, 10, 300), Inst(10, 10, -600)};
            streaming.LoadSceneIpl("maps/la/LAe.ipl", base, 1.0f);
            streaming.SetCdLayout();
            streaming.SetOptions(options);
            host.autoComplete = false;
        }
        // The model or its texture dictionary (read first) requested or being read.
        bool Asked(std::int32_t model) const {
            return streaming.Info(model).state != sa::StreamLoadState::NotLoaded ||
                   streaming.Info(sa::kResourceTxd + streaming.TxdSlot(model)).state != sa::StreamLoadState::NotLoaded;
        }
    };
    const auto step = [](float speedNorth) {
        sa::StreamingUpdateInputs in;
        in.camera = {10, -20, 2};
        in.cameraHeightAboveGround = 2.0f;
        in.player = {10, -14, 0};
        in.clockHours = 12;
        in.playerInVehicle = speedNorth > 0.0f;
        in.playerVehicleSpeed = {0, speedNorth / 50.0f, 0};
        return in;
    };
    {
        World exe{sa::StreamingOptions{}};
        exe.streaming.Update(step(0));
        Check(!exe.Asked(8) && !exe.Asked(10), "exe: nothing beyond 80 m behind the camera, no LODs below 50 m");
    }
    {
        sa::StreamingOptions options = sa::GenerousStreamingOptions();
        options.prefetchSeconds = 0;
        World w(options);
        w.streaming.Update(step(0));
        Check(w.Asked(8), "preload: the model 120 m behind, within its draw radius + 50 m, is requested");
        Check(!w.Asked(7), "preload: the model 180 m behind, beyond its draw radius + 50 m, is not");
        Check(!w.Asked(9), "preload: the model 320 m ahead is not (no prefetch)");
        Check(w.Asked(10), "LODs all around: the big building behind the camera at street level is requested");
    }
    {
        sa::StreamingOptions options = sa::GenerousStreamingOptions();
        options.lodsAllAround = false;
        World w(options);
        w.streaming.Update(step(50.0f));
        Check(w.Asked(9), "prefetch: 50 m/s for 4 s reaches the model 320 m ahead");
        Check(!w.Asked(10), "without lodsAllAround the LOD behind is not requested");
    }
}

int main() {
    Parsing();
    GenerousRequests();
    SceneLoad();
    IplStreaming();
    ModelRequests();
    RendererRequests();
    InstantScene();
    MemoryPressure();
    TextureDictionaries();
    TimeAndArea();
    if (failures) {
        std::cerr << failures << " world streaming checks failed\n";
        return 1;
    }
    std::cout << "world streaming behaviour: all checks passed\n";
    return 0;
}
