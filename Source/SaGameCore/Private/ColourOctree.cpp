#include "ColourOctree.h"
#include "PoolSlots.h"
#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>
#include <stdexcept>

// Adapted from gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Clothes/OctTree.cpp. Preserve counts, traversal order and allocation-failure state.
namespace sa {
namespace {
std::int32_t Add(std::int32_t a, std::int32_t b) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(a)+static_cast<std::uint32_t>(b));
}
std::uint8_t Average(std::uint32_t sum, std::int32_t count) {
    double value = static_cast<double>(std::bit_cast<std::int32_t>(sum));
    if (sum & 0x80000000u) { value = pedphys::Round24(value+4294967296.0); }
    value = pedphys::Round24(value/static_cast<double>(count));
    if (!std::isfinite(value)) { return 0; } // _ftol integer-indefinite has a zero low byte
    return static_cast<std::uint8_t>(static_cast<std::int64_t>(value));
}
}

ColourOctreeNode& ColourOctree::Node(std::int32_t node) { return node == -1 ? root : nodes.at(node); }
const ColourOctreeNode& ColourOctree::Node(std::int32_t node) const { return node == -1 ? root : nodes.at(node); }

void ColourOctree::InitPool(std::size_t capacity) { // 0x5A7460
    if (capacity > 32767) { throw std::invalid_argument("Octree child index exceeds int16"); }
    nodes.assign(capacity,{});
    flags.assign(capacity,0x80);
    initialized.assign(capacity,0);
    cursor = -1;
}
void ColourOctree::InitColours(std::int32_t colours) { // 0x5A7260
    level=0; coloursLeft=colours; includeAlpha=false; Empty();
}
void ColourOctree::FillBasePalette(std::span<OctreeColour> palette) { // 0x5A7280
    level=0;
    if (includeAlpha) { palette[0]={0,0,0,0}; level=1; }
    FillPalette(palette);
}
bool ColourOctree::InsertBaseTree(std::uint8_t r,std::uint8_t g,std::uint8_t b) { // 0x5A7710
    level=0;
    if (InsertTree(r,g,b)) { coloursLeft=Add(coloursLeft,-1); return true; }
    return false;
}
bool ColourOctree::InsertColour(std::uint8_t r,std::uint8_t g,std::uint8_t b) { // 0x5A7750
    do {
        failed=false;
        const bool inserted=InsertBaseTree(r,g,b);
        if (inserted) {
            if (coloursLeft>0) { return true; }
        } else if (!failed) { return false; }
        reducible=-2;
        ReduceTree();
        coloursLeft=Add(coloursLeft,NoOfChildren(reducible)-1);
        Node(reducible).leaf=true; RemoveChildren(reducible);
        if (inserted) { return true; }
    } while (failed);
    return false;
}
void ColourOctree::ReduceBranches(std::int32_t target) { // 0x5A7840
    if (includeAlpha) { target=Add(target,1); }
    while (coloursLeft<target) {
        reducible=-2; ReduceTree();
        coloursLeft=Add(coloursLeft,NoOfChildren(reducible)-1);
        Node(reducible).leaf=true; RemoveChildren(reducible);
    }
}
void ColourOctree::ShutdownPool() { // 0x5A6F70: an empty pool retains its cursor
    if (!nodes.empty()) {
        nodes.clear(); flags.clear(); initialized.clear(); cursor = 0;
    }
}
void ColourOctree::Construct(std::int32_t node) { // 0x5A6DB0
    Node(node) = {};
    if (node >= 0) { initialized.at(node) = 1; }
}
std::int32_t ColourOctree::NoOfChildren(std::int32_t node) const { // 0x5A6DE0
    std::int32_t count{};
    for (const auto child : Node(node).children) { count += child >= 0; }
    return count;
}
std::int32_t ColourOctree::AllocateNode() {
    if (flags.empty()) { return -1; } // allocating from a zero-sized native pool is unsupported
    const auto index = AllocatePoolSlot(flags,cursor);
    if (!index) { return -1; }
    Construct(*index);
    return *index;
}
void ColourOctree::Destroy(std::int32_t node, bool releaseSlot) { // 0x5A7490
    Empty(node);
    if (releaseSlot) {
        flags.at(node) |= 0x80u;
        if (node < cursor) { cursor = node; }
    }
}
void ColourOctree::RemoveChildren(std::int32_t node) { // 0x5A74F0
    for (auto& child : Node(node).children) {
        if (child >= 0) {
            if (!(flags.at(child)&0x80)) { Destroy(child,true); }
            child = -1;
        }
    }
}
void ColourOctree::Empty(std::int32_t node) { // 0x5A6FC0
    auto& n = Node(node);
    n.count = 0; n.red = 0; n.green = 0; n.blue = 0;
    RemoveChildren(node);
    n.leaf = false;
}
void ColourOctree::ReduceTree(std::int32_t node) { // 0x5A7040
    const auto& n = Node(node);
    if (n.leaf) { return; }
    ++level;
    std::int32_t branches{},children{};
    for (const auto child : n.children) {
        if (child >= 0) {
            ++branches;
            ReduceTree(child);
            children = Add(children,Node(child).count);
        }
    }
    if (branches >= 2 && (children < number || reducible == -2)) {
        number = children;
        reducible = node;
    }
    --level;
}
bool ColourOctree::InsertTree(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::int32_t node) { // 0x5A75B0
    const auto branch = (((static_cast<std::uint32_t>(r)<<level)>>5)&4u) |
                        (((static_cast<std::uint32_t>(g)<<level)>>6)&2u) |
                        (((static_cast<std::uint32_t>(b)<<level)>>7)&1u);
    ++level;
    auto& n = Node(node);
    n.red += r; n.green += g; n.blue += b; n.count = Add(n.count,1);
    if (level == 8 || n.leaf) {
        level = 0;
        n.leaf = true;
        RemoveChildren(node);
        return n.count == 1;
    }
    auto& child = n.children[branch];
    if (child < 0) {
        const auto created = AllocateNode();
        if (created < 0) { failed = true; return false; }
        child = static_cast<std::int16_t>(created);
    }
    const bool inserted = InsertTree(r,g,b,child);
    if (failed && Node(child).count < 2) {
        Destroy(child,true);
        child = -1;
        return false;
    }
    return inserted;
}
void ColourOctree::FillPalette(std::span<OctreeColour> palette, std::int32_t node) { // 0x5A70F0
    auto& n = Node(node);
    if (n.leaf) {
        if (level < 0 || static_cast<std::size_t>(level) >= palette.size()) { throw std::out_of_range("Octree palette"); }
        palette[level] = {Average(n.red,n.count),Average(n.green,n.count),Average(n.blue,n.count),128};
        n.count = level++;
    } else {
        for (const auto child : n.children) { if (child >= 0) { FillPalette(palette,child); } }
    }
}
std::int32_t ColourOctree::FindNearestColour(std::uint8_t r, std::uint8_t g, std::uint8_t b) const { // 0x5A71E0
    const ColourOctreeNode* node = &root;
    while (!node->leaf) {
        const auto branch = ((r>>5)&4)|((g>>6)&2)|((b>>7)&1);
        const auto child = node->children[branch];
        if (child < 0 || (flags.at(child)&0x80)) { throw std::out_of_range("Missing octree colour path"); }
        node = &Node(child);
        r = static_cast<std::uint8_t>(r<<1); g = static_cast<std::uint8_t>(g<<1); b = static_cast<std::uint8_t>(b<<1);
    }
    return node->count;
}
}
