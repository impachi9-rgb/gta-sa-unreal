#pragma once

#include "SaCoreExport.h"
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace sa {
struct ColourOctreeNode {
    std::int32_t count{};
    bool leaf{};
    std::array<std::int16_t,8> children{-1,-1,-1,-1,-1,-1,-1,-1};
    std::uint32_t red{},green{},blue{};
};
using OctreeColour = std::array<std::uint8_t,4>;

// Per-context state replaces the EXE's globals. -1 identifies root; -2 means no reducer.
// Native pool byte sizing is the host adapter's job; capacity is an explicit node count.
class SA_CORE_API ColourOctree {
public:
    ColourOctreeNode root;
    std::vector<ColourOctreeNode> nodes;
    std::vector<std::uint8_t> flags;
    std::vector<std::uint8_t> initialized;
    std::int32_t cursor{-1};
    std::int32_t level{};
    bool failed{};
    std::int32_t reducible{-2};
    std::int32_t number{};
    std::int32_t coloursLeft{};
    bool includeAlpha{};
    void InitColours(std::int32_t colours); // 0x5A7260
    // Palette must hold all leaves plus the optional transparent entry.
    void FillBasePalette(std::span<OctreeColour> palette); // 0x5A7280
    bool InsertBaseTree(std::uint8_t r, std::uint8_t g, std::uint8_t b); // 0x5A7710
    // Budget/pool exhaustion requires a reducible branch, as in the executable.
    bool InsertColour(std::uint8_t r, std::uint8_t g, std::uint8_t b); // 0x5A7750
    // Requires a reducible branch on every iteration, as the native routine does.
    void ReduceBranches(std::int32_t target); // 0x5A7840

    void InitPool(std::size_t capacity); // 0x5A7460; 0..32767 nodes
    void ShutdownPool(); // 0x5A6F70; no node destruction, root/context remain intact
    void Construct(std::int32_t node = -1); // 0x5A6DB0
    std::int32_t NoOfChildren(std::int32_t node = -1) const; // 0x5A6DE0
    void Empty(std::int32_t node = -1); // 0x5A6FC0
    void Destroy(std::int32_t node, bool releaseSlot); // 0x5A7490
    void RemoveChildren(std::int32_t node = -1); // 0x5A74F0
    void ReduceTree(std::int32_t node = -1); // 0x5A7040; caller initializes reducer/number
    bool InsertTree(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::int32_t node = -1); // 0x5A75B0
    void FillPalette(std::span<OctreeColour> palette, std::int32_t node = -1); // 0x5A70F0; consumes count
    std::int32_t FindNearestColour(std::uint8_t r, std::uint8_t g, std::uint8_t b) const; // 0x5A71E0
    // Pool allocation is also needed to exercise standalone node construction/destruction.
    std::int32_t AllocateNode();
    ColourOctreeNode& Node(std::int32_t node);
    const ColourOctreeNode& Node(std::int32_t node) const;
};
}
