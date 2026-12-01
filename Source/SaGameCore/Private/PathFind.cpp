#include "PathFind.h"
#include "SaveBytes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <tuple>
#include <utility>

namespace sa {
namespace {

struct Reader {
    std::span<const std::uint8_t> bytes;
    std::size_t position{};
    std::uint32_t Read(unsigned count) {
        std::uint32_t value{};
        for (unsigned i = 0; i < count; ++i) { value |= std::uint32_t{bytes[position++]} << (i*8); }
        return value;
    }
    std::int16_t Short() { return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(Read(2))); }
    PathNodeAddress Address() {
        const auto area = static_cast<std::uint16_t>(Read(2));
        return {area,static_cast<std::uint16_t>(Read(2))};
    }
};

bool Contains(const PathRoadSwitch& box, const Vector3& p) {
    return p.x >= box.minX && p.x <= box.maxX && p.y >= box.minY && p.y <= box.maxY
        && p.z >= box.minZ && p.z <= box.maxZ;
}

}

bool PathFind::LoadPathFindData(std::uint16_t area, std::span<const std::uint8_t> bytes,
    std::string* error) {
    const auto fail = [&](const char* message) { if (error) { *error = message; } return false; };
    if (error) { error->clear(); }
    if (area >= 64 || bytes.size() < 20) { return fail("Invalid path area or truncated header"); }
    Reader r{bytes};
    const auto total = r.Read(4), vehicles = r.Read(4), peds = r.Read(4);
    const auto navigation = r.Read(4), addresses = r.Read(4);
    if (total > 65535 || vehicles > total || peds != total - vehicles
        || navigation > 65535 || addresses > 65535) { return fail("Invalid path counts"); }
    const std::size_t links = addresses ? addresses + 192u : 0u;
    const auto required = 20 + std::size_t{total} * 28 + std::size_t{navigation} * 14
        + links * 6 + std::size_t{addresses} * 2;
    if (bytes.size() < required) { return fail("Truncated path arrays"); }
    PathArea pending;
    pending.loaded = true;
    pending.vehicleNodes = vehicles;
    pending.pedestrianNodes = peds;
    pending.numAddresses = addresses;
    for (std::uint32_t i = 0; i < total; ++i) {
        PathNode n;
        r.position += 8;
        for (auto& c : n.position) { c = r.Short(); }
        n.searchDistance = r.Short();
        n.baseLink = r.Short();
        n.address = r.Address();
        n.width = static_cast<std::uint8_t>(r.Read(1));
        n.floodFill = static_cast<std::uint8_t>(r.Read(1));
        n.flags = r.Read(4);
        n.flags = (n.flags & ~0x100u) | ((n.flags & 0x20u) << 3);
        if (n.address != PathNodeAddress{area,static_cast<std::uint16_t>(i)}
            || n.searchDistance != 32766 || (n.NumLinks() && (n.baseLink < 0
            || static_cast<std::size_t>(n.baseLink) + n.NumLinks() > links))) {
            return fail("Invalid path node address, distance or link range");
        }
        pending.nodes.push_back(n);
    }
    for (std::uint32_t i = 0; i < navigation; ++i) {
        PathNavigationNode n;
        for (auto& c : n.position) { c = r.Short(); }
        n.attachedTo = r.Address();
        for (auto& c : n.direction) {
            c = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(r.Read(1)));
        }
        n.width = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(r.Read(1)));
        n.lanes = static_cast<std::uint8_t>(r.Read(1));
        n.flags = static_cast<std::uint16_t>(r.Read(2));
        pending.navigation.push_back(n);
    }
    for (std::size_t i = 0; i < links; ++i) { pending.links.push_back(r.Address()); }
    for (std::uint32_t i = 0; i < addresses; ++i) {
        pending.navigationLinks.push_back(static_cast<std::uint16_t>(r.Read(2)));
    }
    for (std::size_t i = 0; i < links; ++i) {
        pending.linkLengths.push_back(static_cast<std::uint8_t>(r.Read(1)));
    }
    for (std::size_t i = 0; i < links; ++i) {
        pending.intersectionFlags.push_back(static_cast<std::uint8_t>(r.Read(1)));
    }
    pending.dynamicLinkBaseIds.fill(-1);
    pending.dynamicLinkIds.fill(-1);
    areas_[area] = std::move(pending);
    for (const auto& box : switches_) { SwitchRegion(area,box,false); }
    return true;
}

bool PathFind::AllAreasLoaded() const {
    return std::all_of(areas_.begin(),areas_.end(),[](const auto& a) { return a.loaded; });
}

bool PathFind::ValidateLoadedGraph(std::string* error) const {
    if (error) { error->clear(); }
    if (!AllAreasLoaded()) {
        if (error) { *error = "All 64 path areas must be loaded"; }
        return false;
    }
    for (const auto& area : areas_) {
        for (const auto& node : area.nodes) {
            for (unsigned i = 0; i < node.NumLinks(); ++i) {
                if (!GetPathNode(area.links[node.baseLink+i])) {
                    if (error) { *error = "Path link targets an invalid node"; }
                    return false;
                }
            }
        }
    }
    return true;
}

const PathNode* PathFind::GetPathNode(PathNodeAddress address) const {
    if (address.area >= 64 || !areas_[address.area].loaded
        || address.node >= areas_[address.area].nodes.size()) { return nullptr; }
    return &areas_[address.area].nodes[address.node];
}

PathNode* PathFind::MutableNode(PathNodeAddress address) {
    return const_cast<PathNode*>(std::as_const(*this).GetPathNode(address));
}

unsigned PathFind::CountSwitchableNeighbours(const PathNode& node) const {
    unsigned count{};
    for (unsigned i = 0; i < node.NumLinks(); ++i) {
        const auto* other = GetPathNode(areas_[node.address.area].links[node.baseLink+i]);
        if (other && other->CanSwitch()) { ++count; }
    }
    return count;
}

std::array<PathNodeAddress,2> PathFind::SwitchNode(PathNode& node, bool off, bool original) {
    const bool desired = original ? (node.flags & 0x100) != 0 : off;
    node.flags = (node.flags & ~0x20u) | (desired ? 0x20u : 0u);
    std::array<PathNodeAddress,2> next;
    if (CountSwitchableNeighbours(node) >= 3) { return next; }
    for (unsigned i = 0; i < node.NumLinks(); ++i) {
        auto* other = MutableNode(areas_[node.address.area].links[node.baseLink+i]);
        if (other && other->CanSwitch()
            && other->SwitchedOff() != (original ? (other->flags & 0x100) != 0 : off)
            && CountSwitchableNeighbours(*other) < 3) {
            if (!next[0].IsValid()) { next[0] = other->address; }
            else { next[1] = other->address; }
        }
    }
    return next;
}

void PathFind::SwitchRegion(unsigned region, const PathRoadSwitch& box, bool original) {
    auto& area = areas_[region];
    const auto begin = box.cars ? 0u : area.vehicleNodes;
    const auto end = box.cars ? area.vehicleNodes : static_cast<unsigned>(area.nodes.size());
    for (auto i = begin; i < end; ++i) {
        auto& node = area.nodes[i];
        if (!Contains(box,node.Position()) || !node.CanSwitch()
            || node.SwitchedOff() == (original ? (node.flags & 0x100) != 0 : box.off)) { continue; }
        const auto next = SwitchNode(node,box.off,original);
        for (auto address : next) {
            std::size_t guard{};
            while (auto* other = MutableNode(address)) {
                address = SwitchNode(*other,box.off,original)[0];
                if (++guard > 65536) { break; }
            }
        }
    }
}

void PathFind::SwitchRoadsOffInArea(const PathRoadSwitch& box, bool original) {
    for (unsigned area = 0; area < 64; ++area) { SwitchRegion(area,box,original); }
    for (std::size_t i = 0; i < switches_.size();) {
        const auto& old = switches_[i];
        if (old.minX >= box.minX && old.maxX <= box.maxX && old.minY >= box.minY
            && old.maxY <= box.maxY && old.minZ >= box.minZ && old.maxZ <= box.maxZ) {
            // The native removal repeatedly copies i+1 into i, rather than shifting j+1 to j.
            if (i + 1 < switches_.size()) { switches_[i] = switches_[i+1]; }
            switches_.pop_back();
        } else { ++i; }
    }
    if (!original && switches_.size() < 64) { switches_.push_back(box); }
}

PathRoadSwitch ScriptRoadSwitch(const Vector3& first, const Vector3& second, bool off, bool cars) {
    const auto sorted = [](float a, float b) { return a > b ? std::pair{b, a} : std::pair{a, b}; };
    PathRoadSwitch box;
    std::tie(box.minX, box.maxX) = sorted(first.x, second.x);
    std::tie(box.minY, box.maxY) = sorted(first.y, second.y);
    std::tie(box.minZ, box.maxZ) = sorted(first.z, second.z);
    box.off = off;
    box.cars = cars;
    return box;
}

void PathFind::SwitchPedRoadsOffInArea(PathRoadSwitch box, bool original) {
    box.cars = false;
    SwitchRoadsOffInArea(box,original);
}

void PathFind::TidyUpNodeSwitchesAfterMission() {
    if (switches_.size() > 54) { switches_.resize(54); }
}

void PathFind::MarkRoadNodeAsDontWander(const Vector3& point) {
    PathClosestOptions options;
    options.type = PathType::Vehicle;
    options.avoidSwitchedOff = false;
    if (auto* node = MutableNode(FindNodeClosestToCoors(point,options))) { node->flags |= 0x400; }
}

void PathFind::UnMarkAllRoadNodesAsDontWander() {
    for (auto& area : areas_) {
        for (std::size_t i = 0; i < area.vehicleNodes; ++i) { area.nodes[i].flags &= ~0x400u; }
    }
}

void PathFind::SetLinksBridgeLights(float minX, float maxX, float minY, float maxY, bool enabled) {
    for (auto& area : areas_) {
        for (auto& n : area.navigation) {
            const float x = n.position[0] * .125f, y = n.position[1] * .125f;
            if (x >= minX && x <= maxX && y >= minY && y <= maxY) {
                n.flags = static_cast<std::uint16_t>((n.flags & ~4u) | (enabled ? 4u : 0u));
            }
        }
    }
}

std::vector<std::uint8_t> PathFind::SaveSwitches() const {
    savebytes::Out out;
    out.Put(static_cast<std::uint32_t>(switches_.size()));
    for (const PathRoadSwitch& box : switches_) {
        out.Put(box.minX);
        out.Put(box.maxX);
        out.Put(box.minY);
        out.Put(box.maxY);
        out.Put(box.minZ);
        out.Put(box.maxZ);
        out.Put(static_cast<std::uint8_t>(box.off));
        out.Put(static_cast<std::uint8_t>(box.cars));
        out.Put(box.padding);
    }
    return std::move(out.bytes);
}

// The bools are bytes in the exe; one other than 0 or 1 becomes true here.
std::size_t PathFind::LoadSwitches(const std::uint8_t* data, std::size_t size) {
    savebytes::In in{data, size};
    const auto count = in.Get<std::uint32_t>();
    if (!in.ok || count > 64) {
        return 0;
    }
    std::vector<PathRoadSwitch> loaded(count);
    for (PathRoadSwitch& box : loaded) {
        box.minX = in.Get<float>();
        box.maxX = in.Get<float>();
        box.minY = in.Get<float>();
        box.maxY = in.Get<float>();
        box.minZ = in.Get<float>();
        box.maxZ = in.Get<float>();
        box.off = in.Get<std::uint8_t>() != 0;
        box.cars = in.Get<std::uint8_t>() != 0;
        box.padding = in.Get<std::array<std::uint8_t, 2>>();
    }
    if (!in.ok) {
        return 0;
    }
    switches_ = std::move(loaded);
    return in.at;
}

}
