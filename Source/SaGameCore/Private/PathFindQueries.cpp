#include "PathFind.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float F(std::uint32_t v) { return std::bit_cast<float>(v); }
Vector3 Difference(const Vector3& a, const Vector3& b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
float Heading(const Vector3& v) { return std::atan2(-v.x,v.y) * F(0x42652EE0); }
Vector3 Unit(Vector3 v) {
    const float square = (v.x*v.x + v.y*v.y) + v.z*v.z;
    if (!(square > 0.f)) { return {1,0,0}; }
    const float inverse = 1.f / std::sqrt(square);
    return {v.x*inverse,v.y*inverse,v.z*inverse};
}
float Manhattan(const Vector3& a, const Vector3& b) {
    return (std::abs(a.z-b.z)*3.f + std::abs(a.y-b.y)) + std::abs(a.x-b.x);
}
float SegmentSquare(const Vector3& a, const Vector3& b, const Vector3& p) {
    const auto v = Difference(b,a), d = Difference(p,a);
    const float dot = (d.x*v.x + d.z*v.z) + d.y*v.y;
    const auto square = [](const Vector3& x) { return (x.z*x.z + x.y*x.y) + x.x*x.x; };
    if (dot <= 0.f) { return square(d); }
    const float length = (v.x*v.x + v.z*v.z) + v.y*v.y;
    if (dot >= length) { return square(Difference(p,b)); }
    return std::max(square(d) - dot*dot/length,0.f);
}

}

int PathFind::FindXRegionForCoors(float x) {
    const float scaled = (x - (-3000.f)) * F(0x3AAEC33E);
    if (!(scaled > 0.f)) { return 0; }
    return scaled >= 7.f ? 7 : static_cast<int>(scaled);
}

int PathFind::FindRegionForCoors(const Vector3& p) {
    return FindXRegionForCoors(p.x) + FindXRegionForCoors(p.y)*8;
}

float PathFind::DistanceToLinks(const PathNode& n, const Vector3& p) const {
    float minimum = F(0x497423FE);
    for (unsigned i = 0; i < n.NumLinks(); ++i) {
        const auto* linked = GetPathNode(areas_[n.address.area].links[n.baseLink+i]);
        if (linked) { minimum = std::min(minimum,SegmentSquare(n.Position(),linked->Position(),p)); }
    }
    return std::sqrt(minimum);
}

void PathFind::ClosestInRegion(unsigned area, const Vector3& p, const PathClosestOptions& options,
    PathNodeAddress& closest, float& distance) const {
    if (area >= 64 || !areas_[area].loaded) { return; }
    const auto& data = areas_[area];
    const auto begin = options.type == PathType::Vehicle ? 0u : data.vehicleNodes;
    const auto end = options.type == PathType::Vehicle ? data.vehicleNodes : data.nodes.size();
    for (std::size_t i = begin; i < end; ++i) {
        const auto& n = data.nodes[i];
        if ((options.avoidSwitchedOff && n.SwitchedOff()) || (options.skipMarked && (n.flags & 0x200))
            || n.Water() != options.boatsOnly) { continue; }
        const float initial = Manhattan(n.Position(),p) * F(0x3E99999A);
        if (initial < distance) {
            const float score = DistanceToLinks(n,p) * F(0x3E4CCCCD) + initial;
            if (score < distance) { distance = score; closest = {static_cast<std::uint16_t>(area),static_cast<std::uint16_t>(i)}; }
        }
    }
}

PathNodeAddress PathFind::FindNodeClosestToCoors(const Vector3& p, const PathClosestOptions& options) const {
    PathNodeAddress closest;
    float distance = options.maxDistance;
    const int x = FindXRegionForCoors(p.x), y = FindXRegionForCoors(p.y);
    const auto visit = [&](int a, int b) {
        if (a >= 0 && a < 8 && b >= 0 && b < 8) {
            ClosestInRegion(static_cast<unsigned>(a+b*8),p,options,closest,distance);
        }
    };
    float boundary = std::min(p.x - (static_cast<float>(x)*750.f - 3000.f),
        (static_cast<float>(x+1)*750.f - 3000.f) - p.x);
    boundary = std::min(boundary,p.y - (static_cast<float>(y)*750.f - 3000.f));
    boundary = std::min(boundary,(static_cast<float>(y+1)*750.f - 3000.f) - p.y);
    visit(x,y);
    if (distance <= boundary) { return closest; }
    for (int r = 1; r < 5; ++r) {
        for (int b = y-r; b <= y+r; ++b) { visit(x-r,b); }
        for (int b = y-r; b <= y+r; ++b) { visit(x+r,b); }
        for (int a = x-r+1; a < x+r; ++a) { visit(a,y-r); }
        for (int a = x-r+1; a < x+r; ++a) { visit(a,y+r); }
        boundary += 750.f;
        if (distance < boundary) { break; }
    }
    return closest;
}

PathNodeAddress PathFind::FindNthNodeClosestToCoors(const Vector3& p, const PathClosestOptions& options,
    int nth, PathNodeAddress* lastSkipped) {
    for (auto& a : areas_) {
        const auto begin = options.type == PathType::Vehicle ? 0u : a.vehicleNodes;
        const auto end = options.type == PathType::Vehicle ? a.vehicleNodes : a.nodes.size();
        for (std::size_t i = begin; i < end; ++i) { a.nodes[i].flags &= ~0x200u; }
    }
    auto marked = options;
    marked.skipMarked = true;
    for (int i = 0; i < nth; ++i) {
        const auto address = FindNodeClosestToCoors(p,marked);
        if (lastSkipped) { *lastSkipped = address; }
        auto* node = MutableNode(address);
        if (!node) { return address; }
        node->flags |= 0x200;
    }
    return FindNodeClosestToCoors(p,marked);
}

PathPairResult PathFind::FindNodePairClosestToCoors(const Vector3& p, PathType type,
    float minLinkLength, float maxDistance, bool avoidOff, bool boats) const {
    PathPairResult result;
    float best = 10000.f;
    for (const auto& a : areas_) {
        const auto begin = type == PathType::Vehicle ? 0u : a.vehicleNodes;
        const auto end = type == PathType::Vehicle ? a.vehicleNodes : a.nodes.size();
        for (std::size_t i = begin; i < end; ++i) {
            const auto& n = a.nodes[i];
            if ((avoidOff && n.SwitchedOff()) || n.Water() != boats) { continue; }
            const float score = Manhattan(n.Position(),p);
            if (!(score < best)) { continue; }
            for (unsigned j = 0; j < n.NumLinks(); ++j) {
                const auto* other = GetPathNode(a.links[n.baseLink+j]);
                if (!other || (avoidOff && other->SwitchedOff()) || other->Water() != boats) { continue; }
                const auto delta = Difference(other->Position(),n.Position());
                if (std::sqrt((delta.z*delta.z + delta.y*delta.y) + delta.x*delta.x) > minLinkLength) {
                    best = score;
                    result.first = n.address;
                    result.second = other->address;
                }
            }
        }
    }
    if (!(best < maxDistance)) { return {}; }
    if (const auto* a = GetPathNode(result.first)) {
        if (const auto* b = GetPathNode(result.second)) { result.heading = Heading(Difference(a->Position(),b->Position())); }
    }
    return result;
}

const PathNavigationNode* PathFind::Navigation(const PathNode& from, unsigned link) const {
    const auto& area = areas_[from.address.area];
    const auto index = static_cast<unsigned>(from.baseLink) + link;
    if (index >= area.navigationLinks.size()) { return nullptr; }
    const auto encoded = area.navigationLinks[index];
    const auto id = encoded & 1023;
    const auto target = encoded >> 10;
    return areas_[target].loaded && id < areas_[target].navigation.size()
        ? &areas_[target].navigation[id] : nullptr;
}

float PathFind::FindNodeOrientationForCarPlacement(PathNodeAddress address) const {
    const auto* node = GetPathNode(address);
    if (!node || !node->NumLinks()) { return 0.f; }
    unsigned i{};
    for (; i+1 < node->NumLinks(); ++i) {
        if (const auto* nav = Navigation(*node,i)) {
            if ((nav->attachedTo == address ? (nav->lanes >> 3) : nav->lanes) & 7) { break; }
        }
    }
    const auto* other = GetPathNode(areas_[address.area].links[node->baseLink+i]);
    if (!other) { return 0.f; }
    auto delta = Difference(other->Position(),node->Position());
    delta.z = 0;
    return Heading(Unit(delta));
}

PathScriptResult PathFind::FindNodeCoorsForScript(PathNodeAddress first) const {
    const auto* node = GetPathNode(first);
    if (!node) { return {}; }
    PathScriptResult out{node->Position(),0,true};
    if (node->width && node->NumLinks()) {
        if (const auto* other = GetPathNode(areas_[first.area].links[node->baseLink])) {
            auto v = Difference(other->Position(),out.position);
            v.z = 0;
            v = Unit(v);
            if (v.x < 0.f) { v.x = -v.x; v.y = -v.y; }
            const float width = static_cast<float>(node->width)*.0625f + F(0x402CCCCD);
            out.position.x += -v.y * width;
            out.position.y += v.x * width;
        }
    }
    return out;
}

PathScriptResult PathFind::FindNodeCoorsForScript(PathNodeAddress first, PathNodeAddress second) const {
    const auto* a = GetPathNode(first);
    const auto* b = GetPathNode(second);
    if (!a || !b) { return {}; }
    PathScriptResult out{a->Position(),Heading(Difference(b->Position(),a->Position())),true};
    if (a->width) {
        auto delta = Difference(b->Position(),a->Position());
        // The native 3D normalizer reuses the source position's Z in this temporary.
        delta.z = out.position.z;
        const auto v = Unit(delta);
        const float width = static_cast<float>(a->width)*.0625f + F(0x402CCCCD);
        out.position.x += v.y * width;
        out.position.y += -v.x * width;
    }
    return out;
}

bool PathFind::IsWaterNodeNearby(const Vector3& p, float radius) const {
    for (const auto& a : areas_) {
        for (std::size_t i = 0; i < a.vehicleNodes; ++i) {
            const auto& n = a.nodes[i];
            const auto v = Difference(p,n.Position());
            if (n.Water() && std::sqrt(v.y*v.y + v.x*v.x) < radius) { return true; }
        }
    }
    return false;
}

bool PathFind::These2NodesAreAdjacent(PathNodeAddress first, PathNodeAddress second) const {
    const auto* n = GetPathNode(first);
    if (n) {
        for (unsigned i = 0; i < n->NumLinks(); ++i) {
            if (areas_[first.area].links[n->baseLink+i] == second) { return true; }
        }
    }
    return false;
}

bool PathFind::TestCrossesRoad(PathNodeAddress first, PathNodeAddress second) const {
    const auto* n = GetPathNode(first);
    if (n) {
        for (unsigned i = 0; i < n->NumLinks(); ++i) {
            const auto j = n->baseLink+i;
            if (areas_[first.area].links[j] == second) { return (areas_[first.area].intersectionFlags[j] & 1) != 0; }
        }
    }
    return false;
}

bool PathFind::TestForPedTrafficLight(PathNodeAddress first, PathNodeAddress second) const {
    const auto* n = GetPathNode(first);
    if (n) {
        for (unsigned i = 0; i < n->NumLinks(); ++i) {
            const auto j = n->baseLink+i;
            if (areas_[first.area].links[j] == second) { return (areas_[first.area].intersectionFlags[j] & 2) != 0; }
        }
    }
    return false;
}

}
