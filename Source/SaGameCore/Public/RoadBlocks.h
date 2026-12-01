#pragma once

// CRoadBlocks of gta_sa.exe 1.0 US: the road block nodes of data\paths\roadblox.dat, the choice
// of where a police road block goes up while the player is wanted in a vehicle, and the script's
// road blocks. docs/notes/police.ru.md. Building the block (CreateRoadBlockBetween2Points 0x4619C0:
// the cars, the cops, the stingers) is the host's.

#include "PathFind.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace sa {

class CrtRandom;

// One CreateRoadBlockBetween2Points(a, b, type) call.
struct RoadBlockSpan {
    Vector3 a{}, b{};
    std::uint32_t type = 0;
};

class SA_CORE_API RoadBlocks {
public:
    static constexpr std::size_t kMaxNodes = 325;        // 0x514 bytes of addresses
    static constexpr std::size_t kMaxScriptRoadBlocks = 16;

    // CRoadBlocks::Init (0x461100, body 0x1568D90): an int32 count, then up to 325 node addresses
    // (area | node << 16). False when the file is too short for its count.
    bool Init(std::span<const std::uint8_t> roadblox);
    void ClearScriptRoadBlocks();                                          // 0x460EC0
    // 0x460DF0: a script road block from a to b (ADD_ROADBLOCK / CREATE_SCRIPT_ROADBLOCK).
    void RegisterScriptRoadBlock(const Vector3& a, const Vector3& b, std::uint32_t type);

    // CRoadBlocks::GetRoadBlockNodeInfo (0x460EE0): the road's width ((the larger lane count of
    // the node's first two links + 1) * 5) and its direction across, normalised.
    static bool GetRoadBlockNodeInfo(const PathFind& paths, PathNodeAddress node, float& width, Vector3& across);

    struct Inputs {
        std::uint16_t chanceOnRoadBlock = 0;   // CWanted::m_nChanceOnRoadBlock
        bool playerInVehicle = false;
        Vector3 playerCoors{};
        std::uint32_t frameCounter = 0;
        // CWorld::ProcessLineOfSight(a, b, buildings only) found nothing in the way.
        std::function<bool(const Vector3&, const Vector3&)> lineOfSightClear;
    };
    // CRoadBlocks::GenerateRoadBlocks (0x4629E0): a sixteenth of the nodes per frame; a node that
    // comes within 90 m (and the +-90 m box) rolls (rand() & 0x7F) < chance once. A node without
    // width pairs with another free node within 30 m of the same width and direction across and in
    // sight, else blocks its own road; a node with width blocks both sides of the median. Then
    // the frame's script road block is armed beyond 90 m and goes up within it.
    std::vector<RoadBlockSpan> GenerateRoadBlocks(const PathFind& paths, const Inputs& in, CrtRandom& random);

    std::int32_t numRoadBlockNodes = 0;                          // 0xA43580
    std::array<std::uint32_t, kMaxNodes> nodes{};                // 0xA435A0
    std::array<std::uint8_t, kMaxNodes + 1> inOrder{};           // 0xA43438: 1 = no roll until out of range
    bool generateDynamicRoadBlocks = false;                      // 0xA43584
    struct ScriptRoadBlock {
        Vector3 a{}, b{};
        bool inUse = false;
        bool armed = false;    // +0x19: beyond 90 m since the last time
        std::uint32_t type = 0;
    };
    std::array<ScriptRoadBlock, kMaxScriptRoadBlocks> scriptRoadBlocks{};  // 0xA43AB8, 0x1C each
};

}  // namespace sa
