// CRoadBlocks of gta_sa.exe 1.0 US, read from the executable (addresses below; Init and the
// script road block functions run in the protected section, read there). gta-reversed
// (RoadBlocks.cpp) is a name map only.
#include "RoadBlocks.h"

#include "Weather.h"  // CrtRandom

#include <cmath>
#include <cstring>

namespace sa {
namespace {

Vector3 Scale(float s, const Vector3& v) { return {s * v.x, s * v.y, s * v.z}; }  // 0x40FE90
Vector3 Add(const Vector3& a, const Vector3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }  // 0x40FE30
Vector3 Sub(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }  // 0x40FE60

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v)
{
    const float squared = (v.x * v.x + v.y * v.y) + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

PathNodeAddress Address(std::uint32_t packed)
{
    return {static_cast<std::uint16_t>(packed & 0xFFFF), static_cast<std::uint16_t>(packed >> 16)};
}

}  // namespace

// 0x1568D90
bool RoadBlocks::Init(std::span<const std::uint8_t> roadblox)
{
    inOrder.fill(1);
    generateDynamicRoadBlocks = false;
    numRoadBlockNodes = 0;
    nodes.fill(0);
    for (ScriptRoadBlock& s : scriptRoadBlocks)
        s.inUse = false;
    if (roadblox.size() < 4)
        return false;
    std::int32_t count = 0;
    std::memcpy(&count, roadblox.data(), 4);
    // CFileMgr::Read of 0x514 bytes whatever the count.
    const std::size_t bytes = std::min<std::size_t>(roadblox.size() - 4, kMaxNodes * 4);
    std::memcpy(nodes.data(), roadblox.data() + 4, bytes);
    numRoadBlockNodes = count;
    return count >= 0 && static_cast<std::size_t>(count) * 4 <= bytes;
}

// 0x156EF70
void RoadBlocks::ClearScriptRoadBlocks()
{
    for (ScriptRoadBlock& s : scriptRoadBlocks)
        s.inUse = false;
}

// 0x156AB70: the first free slot, in use and armed; nothing when all 16 are taken.
void RoadBlocks::RegisterScriptRoadBlock(const Vector3& a, const Vector3& b, std::uint32_t type)
{
    for (ScriptRoadBlock& s : scriptRoadBlocks) {
        if (!s.inUse) {
            s.inUse = true;
            s.armed = true;
            s.a = a;
            s.b = b;
            s.type = type & 0xFF;
            return;
        }
    }
}

// 0x460EE0
bool RoadBlocks::GetRoadBlockNodeInfo(const PathFind& paths, PathNodeAddress address, float& width, Vector3& across)
{
    const PathNode* node = paths.GetPathNode(address);
    if (!node)
        return false;
    // The node's first two link points (CPathFind::m_pNaviLinks at its base link).
    auto navi = [&](unsigned k) -> const PathNavigationNode* {
        const PathArea& area = paths.Areas()[node->address.area];
        const unsigned index = static_cast<unsigned>(node->baseLink) + k;
        if (index >= area.navigationLinks.size())
            return nullptr;
        const unsigned encoded = area.navigationLinks[index];
        const PathArea& target = paths.Areas()[encoded >> 10];
        return target.loaded && (encoded & 1023) < target.navigation.size() ? &target.navigation[encoded & 1023] : nullptr;
    };
    const PathNavigationNode* first = navi(0);
    const PathNavigationNode* second = navi(1);
    if (!first || !second)
        return false;  // the exe tests only that both links' areas are loaded
    auto lanes = [](const PathNavigationNode& n) { return (n.lanes & 7) + ((n.lanes >> 3) & 7); };
    const int a = lanes(*first), b = lanes(*second);
    width = (static_cast<float>(a > b ? a : b) + 1.0f) * 5.0f;  // 0x858C80
    const float x1 = static_cast<float>(second->position[0]) * 0.125f, y1 = static_cast<float>(second->position[1]) * 0.125f;
    const float x0 = static_cast<float>(first->position[0]) * 0.125f, y0 = static_cast<float>(first->position[1]) * 0.125f;
    across = {y1 - y0, -(x1 - x0), 0.0f};
    Normalise(across);
    return true;
}

// 0x4629E0
std::vector<RoadBlockSpan> RoadBlocks::GenerateRoadBlocks(const PathFind& paths, const Inputs& in, CrtRandom& random)
{
    std::vector<RoadBlockSpan> out;
    if (in.chanceOnRoadBlock == 0 || !in.playerInVehicle) {
        generateDynamicRoadBlocks = false;
    } else {
        if (!generateDynamicRoadBlocks)
            inOrder.fill(1);
        generateDynamicRoadBlocks = true;
        const std::int32_t slot = static_cast<std::int32_t>(in.frameCounter & 15) * 325;
        std::int32_t i = slot / 16;
        std::int32_t end = (slot + 325) / 16;
        if (numRoadBlockNodes < end)
            end = numRoadBlockNodes;  // the count read through the stub at 0x402033
        while (i < end) {
            const PathNodeAddress address = Address(nodes[static_cast<std::size_t>(i)]);
            const PathNode* node = paths.GetPathNode(address);
            if (!node) {
                ++i;
                continue;
            }
            const float dx = in.playerCoors.x - static_cast<float>(node->position[0]) * 0.125f;
            const float dy = in.playerCoors.y - static_cast<float>(node->position[1]) * 0.125f;
            // 0x462B1D..0x462BBB: within the +-90 m box and 90 m.
            if (!(dx > -90.0f) || !(dx < 90.0f) || !(dy > -90.0f) || !(dy < 90.0f) ||
                !(std::sqrt(dy * dy + dx * dx) < 90.0f)) {
                inOrder[static_cast<std::size_t>(i)] = 0;
                ++i;
                continue;
            }
            if (inOrder[static_cast<std::size_t>(i)] != 0) {
                ++i;
                continue;
            }
            inOrder[static_cast<std::size_t>(i)] = 1;
            float width = 0.0f;
            Vector3 across{};
            if (!(static_cast<std::int32_t>(random.Next() & 0x7F) < in.chanceOnRoadBlock) ||
                !GetRoadBlockNodeInfo(paths, address, width, across)) {
                ++i;
                continue;
            }
            const Vector3 position = node->Position();
            if (node->width == 0) {
                std::int32_t j = 0;
                for (; j < numRoadBlockNodes; ++j) {
                    if (j == i || inOrder[static_cast<std::size_t>(j)] != 0)
                        continue;
                    const PathNodeAddress otherAddress = Address(nodes[static_cast<std::size_t>(j)]);
                    const PathNode* other = paths.GetPathNode(otherAddress);
                    if (!other)
                        continue;
                    const Vector3 otherPosition = other->Position();
                    const float ox = position.x - otherPosition.x;
                    const float oy = position.y - otherPosition.y;
                    float otherWidth = 0.0f;
                    Vector3 otherAcross{};
                    if (!(-30.0f < ox && ox < 30.0f && -30.0f < oy && oy < 30.0f))
                        continue;
                    if (!GetRoadBlockNodeInfo(paths, otherAddress, otherWidth, otherAcross) || !(width == otherWidth))
                        continue;
                    const float dot = (otherAcross.y * across.y + otherAcross.z * across.z) + otherAcross.x * across.x;
                    if (!(std::fabs(dot) > 0.7f))  // 0x858CB0
                        continue;
                    const Vector3 up{0.0f, 0.0f, 1.0f};
                    if (in.lineOfSightClear && !in.lineOfSightClear(Add(position, up), Add(otherPosition, up)))
                        continue;
                    // Across both nodes, half a road beyond each.
                    Vector3 direction = Sub(otherPosition, position);
                    Normalise(direction);
                    const float half = width * 0.5f;
                    out.push_back({Add(otherPosition, Scale(half, direction)), Sub(position, Scale(half, direction)), 0});
                    inOrder[static_cast<std::size_t>(j)] = 1;
                    break;
                }
                if (j != numRoadBlockNodes) {
                    ++i;
                    continue;
                }
                const float half = width * 0.5f;
                out.push_back({Add(position, Scale(half, across)), Sub(position, Scale(half, across)), 0});
                ++i;
            } else {
                // 0x46315F: a median of node width / 16 m, a road on each side of it.
                const float median = static_cast<float>(node->width) * 0.0625f;
                const float outer = width * 0.5f + median;
                out.push_back({Add(position, Scale(outer, across)), Add(position, Scale(median, across)), 0});
                out.push_back({Sub(position, Scale(median, across)), Sub(position, Scale(outer, across)), 0});
                ++i;
            }
        }
    }
    // 0x463300: the frame's script road block.
    ScriptRoadBlock& s = scriptRoadBlocks[in.frameCounter & 15];
    if (s.inUse) {
        const float cz = (s.a.z + s.b.z) * 0.5f, cy = (s.a.y + s.b.y) * 0.5f, cx = (s.b.x + s.a.x) * 0.5f;
        const float dz = cz - in.playerCoors.z, dy = cy - in.playerCoors.y, dx = cx - in.playerCoors.x;
        if (90.0f <= std::sqrt((dz * dz + dy * dy) + dx * dx)) {
            s.armed = true;
        } else if (s.armed) {
            out.push_back({s.a, s.b, s.type});
            s.armed = false;
        }
    }
    return out;
}

}  // namespace sa
