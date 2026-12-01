// CRoadBlocks (RoadBlocks.h): roadblox.dat, the script road blocks and the dynamic ones on the
// player's real path nodes when SA_ROADBLOCKS_CONTENT names the converted content (else skipped).
#include "RoadBlocks.h"
#include "Weather.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace sa;

namespace {
std::vector<std::uint8_t> ReadFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
}  // namespace

int main()
{
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "roadblocks_behavior: " << what << '\n';
            ++failures;
        }
    };
    RoadBlocks blocks;
    std::vector<std::uint8_t> file(4 + 8);
    const std::int32_t count = 2;
    std::memcpy(file.data(), &count, 4);
    expect(blocks.Init(file) && blocks.numRoadBlockNodes == 2, "Init reads the count");
    expect(!blocks.Init(std::vector<std::uint8_t>(4 + 4, 0xFF)), "a short file fails");
    blocks.Init(file);
    blocks.RegisterScriptRoadBlock({100, 0, 0}, {110, 0, 0}, 3);
    PathFind paths;
    CrtRandom random(1);
    RoadBlocks::Inputs in;
    in.playerCoors = {105, 50, 0};
    in.frameCounter = 0;
    // Registered armed: within 90 m it goes up on its frame (slot 0: frames 0, 16, ...).
    in.frameCounter = 1;
    expect(blocks.GenerateRoadBlocks(paths, in, random).empty(), "only the frame's slot is looked at");
    in.frameCounter = 16;
    auto spans = blocks.GenerateRoadBlocks(paths, in, random);
    expect(spans.size() == 1 && spans[0].type == 3 && spans[0].a.x == 100.0f && !blocks.scriptRoadBlocks[0].armed,
           "the script block goes up");
    expect(blocks.GenerateRoadBlocks(paths, in, random).empty(), "once until the player leaves");
    in.playerCoors = {105, 200, 0};
    blocks.GenerateRoadBlocks(paths, in, random);
    expect(blocks.scriptRoadBlocks[0].armed, "armed again beyond 90 m");
    for (int i = 0; i < 17; ++i)
        blocks.RegisterScriptRoadBlock({}, {}, 0);
    blocks.ClearScriptRoadBlocks();
    expect(!blocks.scriptRoadBlocks[15].inUse, "cleared");
    // No chance: no dynamic blocks, no rand().
    in.chanceOnRoadBlock = 0;
    in.playerInVehicle = true;
    const std::uint32_t before = random.State();
    blocks.GenerateRoadBlocks(paths, in, random);
    expect(random.State() == before && !blocks.generateDynamicRoadBlocks, "no chance, no roll");
    if (const char* content = std::getenv("SA_ROADBLOCKS_CONTENT")) {
        const std::vector<std::uint8_t> roadblox = ReadFile(std::string(content) + "/data/paths/ROADBLOX.DAT");
        expect(blocks.Init(roadblox) && blocks.numRoadBlockNodes > 0, "ROADBLOX.DAT");
        std::cout << "roadblocks_behavior: " << blocks.numRoadBlockNodes << " road block nodes\n";
    }
    std::cout << "roadblocks_behavior: " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
