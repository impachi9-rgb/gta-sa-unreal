#include "PathFind.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace sa {

struct PathFind::SearchWorkspace {
    const PathFind& graph;
    std::array<std::size_t,65> offsets{};
    std::vector<const PathNode*> nodes;
    std::vector<std::int32_t> next, previous;
    std::vector<std::int16_t> distance;
    std::array<std::int32_t,512> heads;
    std::int32_t active{}, source{}, destination{};
    std::size_t visited{1};

    SearchWorkspace(const PathFind& owner, PathNodeAddress origin, PathNodeAddress target) : graph(owner) {
        for (std::size_t a = 0; a < 64; ++a) {
            offsets[a] = nodes.size();
            for (const auto& node : graph.areas_[a].nodes) { nodes.push_back(&node); }
        }
        offsets[64] = nodes.size();
        next.resize(nodes.size(),-1);
        previous.resize(nodes.size(),-1);
        distance.resize(nodes.size(),32766);
        heads.fill(-1);
        source = Index(origin);
        destination = Index(target);
        Add(destination,0);
    }

    std::int32_t Index(PathNodeAddress address) const {
        return graph.GetPathNode(address)
            ? static_cast<std::int32_t>(offsets[address.area]+address.node) : -1;
    }

    void Add(std::int32_t id, int length) {
        const auto bucket = length & 511;
        next[id] = heads[bucket];
        previous[id] = -bucket-1;
        if (heads[bucket] >= 0) { previous[heads[bucket]] = id; }
        heads[bucket] = id;
        distance[id] = static_cast<std::int16_t>(length);
        ++active;
    }

    void Remove(std::int32_t id) {
        if (previous[id] < 0) { heads[-previous[id]-1] = next[id]; }
        else { next[previous[id]] = next[id]; }
        if (next[id] >= 0) { previous[next[id]] = previous[id]; }
        --active;
    }

    void Expand(std::int32_t id, const PathSearchInputs& in) {
        const auto& node = *nodes[id];
        const auto& area = graph.areas_[node.address.area];
        for (unsigned i = 0; i < node.NumLinks(); ++i) {
            const auto link = node.baseLink+i;
            const auto address = area.links[link];
            const auto other = Index(address);
            if (other < 0 || address == in.forbidden) { continue; }
            const auto& linked = *nodes[other];
            if (node.Water() != linked.Water() && !in.allowWaterTransitions) { continue; }
            if (in.sameLaneOnly) {
                if (const auto* nav = graph.Navigation(node,i)) {
                    const auto lanes = nav->attachedTo == address ? nav->lanes >> 3 : nav->lanes;
                    if (!(lanes & 7)) { continue; }
                }
            }
            const int length = distance[id] + area.linkLengths[link];
            if (length < distance[other]) {
                if (distance[other] != 32766) { Remove(other); }
                else if (visited < 5000) { ++visited; }
                Add(other,length);
            }
        }
    }

    bool Run(const PathSearchInputs& in) {
        std::uint32_t step{};
        bool reached{};
        for (;;) {
            for (auto id = heads[step & 511]; id >= 0; id = next[id]) {
                if (id == source) { reached = true; }
                Expand(id,in);
                Remove(id);
            }
            ++step;
            // The executable tests these limits before testing its reached-origin flag.
            if (!active || static_cast<float>(step) > in.maxSearchDepth || visited >= 4950) { return false; }
            if (reached) { return true; }
        }
    }

    PathSearchResult Result(const PathSearchInputs& in) const {
        PathSearchResult result;
        result.found = true;
        result.distance = static_cast<float>(distance[source]);
        if (in.maxNodes == 0) { return result; }
        auto id = source;
        result.nodes.push_back(nodes[id]->address);
        while (id != destination && result.nodes.size() < std::min(in.maxNodes,32767u)) {
            const auto& node = *nodes[id];
            const auto& area = graph.areas_[node.address.area];
            bool progressed{};
            for (unsigned i = 0; i < node.NumLinks(); ++i) {
                const auto link = node.baseLink+i;
                const auto other = Index(area.links[link]);
                if (other >= 0 && distance[id] - area.linkLengths[link] == distance[other]) {
                    id = other;
                    result.nodes.push_back(nodes[id]->address);
                    progressed = true;
                    break;
                }
            }
            if (!progressed) { break; }
        }
        return result;
    }
};

PathSearchResult PathFind::DoPathSearch(const PathSearchInputs& in) const {
    PathSearchResult result;
    result.distance = in.initialDistance;
    PathClosestOptions options;
    options.type = in.type;
    options.maxDistance = in.maxSearchDistance;
    options.avoidSwitchedOff = false;
    options.boatsOnly = in.forBoats;
    const auto resolve = [&](PathNodeAddress hint, const Vector3& point) {
        return GetPathNode(hint) ? hint : FindNodeClosestToCoors(point,options);
    };
    const auto origin = resolve(in.originHint,in.origin), target = resolve(in.targetHint,in.target);
    const auto* start = GetPathNode(origin);
    const auto* finish = GetPathNode(target);
    if (!start || !finish || start->floodFill != finish->floodFill) {
        result.distance = 100000.f;
        return result;
    }
    if (origin == target) { result.distance = 0; result.found = true; return result; }
    SearchWorkspace workspace(*this,origin,target);
    return workspace.Run(in) ? workspace.Result(in) : result;
}

PathSearchResult PathFind::ComputeRoute(PathType type, const Vector3& origin, const Vector3& target,
    PathNodeAddress hint) const {
    PathSearchInputs in;
    in.type = type;
    in.origin = origin;
    in.target = target;
    in.originHint = hint;
    return DoPathSearch(in);
}

bool PathFind::TestCoorsCloseness(PathType type, const Vector3& origin, const Vector3& target) const {
    PathSearchInputs in;
    in.type = type;
    in.origin = target;
    in.target = origin;
    in.maxNodes = 0;
    in.maxSearchDistance = 50;
    in.maxSearchDepth = 100;
    // The native output distance aliases the incoming path-type argument's stack slot.
    in.initialDistance = std::bit_cast<float>(static_cast<std::uint32_t>(type));
    return DoPathSearch(in).distance < 100.f;
}

}
