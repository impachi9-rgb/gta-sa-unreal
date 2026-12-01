#include "PathFind.h"

#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {

int failures{};
std::size_t operation{};

void Check(bool condition, const char* message) {
    if (!condition) {
        if (failures++ < 20) { std::cerr << "FAILED at " << operation << ": " << message << '\n'; }
    }
}

void Near(float actual, float expected, const char* message, float tolerance = 3e-5f) {
    if (!(std::abs(actual-expected) <= tolerance) && failures < 20) {
        std::cerr << actual << " != " << expected << ": ";
    }
    Check(std::abs(actual-expected) <= tolerance,message);
}

void Put(std::vector<std::uint8_t>& bytes, std::uint32_t value, unsigned size = 4) {
    for (unsigned i = 0; i < size; ++i) { bytes.push_back(static_cast<std::uint8_t>(value >> (i*8))); }
}

std::vector<std::uint8_t> Synthetic() {
    std::vector<std::uint8_t> b;
    for (const auto value : {5,5,0,1,8}) { Put(b,value); }
    constexpr std::array<std::array<int,3>,5> positions{{{0,0,0},{10,0,0},{20,0,0},{0,10,0},{0,20,0}}};
    constexpr std::array base{0,2,4,5,7};
    constexpr std::array flags{2u,0x22u,0x100001u,2u,0x81u};
    for (unsigned i = 0; i < 5; ++i) {
        Put(b,0); Put(b,0);
        for (auto c : positions[i]) { Put(b,static_cast<std::uint32_t>(c*8),2); }
        Put(b,32766,2); Put(b,base[i],2); Put(b,36,2); Put(b,i,2);
        Put(b,i == 0 ? 16 : 0,1); Put(b,1,1); Put(b,flags[i]);
    }
    Put(b,0,2); Put(b,0,2); Put(b,36,2); Put(b,1,2);
    Put(b,100,1); Put(b,0,1); Put(b,16,1); Put(b,9,1); Put(b,0,2);
    constexpr std::array targets{1,3,0,2,1,0,4,3};
    for (auto target : targets) { Put(b,36,2); Put(b,target,2); }
    for (unsigned i = 0; i < 192; ++i) { Put(b,0); }
    for (unsigned i = 0; i < 8; ++i) { Put(b,36u << 10,2); }
    for (auto length : {10,20,10,10,10,20,20,20}) { Put(b,length,1); }
    for (unsigned i = 0; i < 192; ++i) { Put(b,0,1); }
    for (unsigned i = 0; i < 200; ++i) { Put(b,i == 0 ? 3 : 0,1); }
    return b;
}

void SearchBudget() {
    constexpr unsigned count = 4970, links = 2*count-2;
    std::vector<std::uint8_t> b;
    for (auto value : {count,count,0u,0u,links}) { Put(b,value); }
    for (unsigned i = 0; i < count; ++i) {
        Put(b,0); Put(b,0);
        Put(b,0,2); Put(b,0,2); Put(b,0,2); Put(b,32766,2);
        Put(b,i ? 2*i-1 : 0,2); Put(b,36,2); Put(b,i,2);
        Put(b,0,1); Put(b,1,1); Put(b,i == 0 || i+1 == count ? 1 : 2);
    }
    for (unsigned i = 0; i < count; ++i) {
        if (i > 0) { Put(b,36,2); Put(b,i-1,2); }
        if (i+1 < count) { Put(b,36,2); Put(b,i+1,2); }
    }
    for (unsigned i = 0; i < 192; ++i) { Put(b,0); }
    for (unsigned i = 0; i < links; ++i) { Put(b,0,2); }
    for (unsigned i = 0; i < links+192; ++i) { Put(b,i < links ? 1 : 0,1); }
    for (unsigned i = 0; i < links+192; ++i) { Put(b,0,1); }
    sa::PathFind paths;
    Check(paths.LoadPathFindData(36,b),"large search fixture loads");
    sa::PathSearchInputs search;
    search.originHint = {36,20}; search.targetHint = {36,count-1};
    search.initialDistance = 1234;
    const auto result = paths.DoPathSearch(search);
    Check(!result.found && result.nodes.empty() && result.distance == 1234,
        "4950-visited limit precedes finding the origin even with a large distance budget");
}

void RoutesAndSwitches(sa::PathFind& paths, const std::vector<std::uint8_t>& bytes,
    sa::PathClosestOptions options);

void Behavior() {
    sa::PathFind paths;
    std::vector<std::uint8_t> empty(20);
    for (std::uint16_t area = 0; area < 64; ++area) {
        Check(paths.LoadPathFindData(area,empty),"empty area remains loaded like native dummy allocation");
    }
    const auto bytes = Synthetic();
    std::string error;
    Check(paths.LoadPathFindData(36,bytes,&error) && paths.ValidateLoadedGraph(&error),error.c_str());
    Check(paths.Areas()[36].links.size() == 200 && paths.Areas()[36].navigationLinks.size() == 8,
        "file has 192 reserved slots in link/length/intersection arrays, not navi-link array");
    Check((paths.GetPathNode({36,1})->flags & 0x120) == 0x120,"loader copies off flag to original bit");
    Check(!paths.LoadPathFindData(36,std::span(bytes).first(21),&error)
        && paths.Areas()[36].nodes.size() == 5,"truncated replacement is transactional");
    Check(!paths.LoadPathFindData(64,empty),"only 64 exterior areas accepted");
    Check(sa::PathFind::FindRegionForCoors({0,0,0}) == 36
        && sa::PathFind::FindRegionForCoors({3000,3000,0}) == 63
        && sa::PathFind::FindRegionForCoors({-4000,-4000,0}) == 0,"750 metre region clipping");
    sa::PathClosestOptions options;
    options.type = sa::PathType::Vehicle;
    Check(paths.FindNodeClosestToCoors({0,0,0},options) == sa::PathNodeAddress{36,0},"closest at exact vertex");
    options.avoidSwitchedOff = true;
    Check(paths.FindNodeClosestToCoors({10,0,0},options) != sa::PathNodeAddress{36,1},"off flag filter");
    options.avoidSwitchedOff = false;
    sa::PathNodeAddress skipped;
    Check(paths.FindNthNodeClosestToCoors({0,0,0},options,1,&skipped) == sa::PathNodeAddress{36,1}
        && skipped == sa::PathNodeAddress{36,0},"nth is zero based and returns last skipped separately");
    options.skipMarked = true;
    Check(paths.FindNodeClosestToCoors({0,0,0},options) != sa::PathNodeAddress{36,0},"nth marks persist in explicit node state");
    Check(paths.IsWaterNodeNearby({0,20,9999},.01f) && !paths.IsWaterNodeNearby({0,20,0},0),
        "water query ignores Z and uses strict radius");
    Check(paths.These2NodesAreAdjacent({36,0},{36,1})
        && paths.TestCrossesRoad({36,0},{36,1}) && paths.TestForPedTrafficLight({36,0},{36,1}),"intersection flags");
    const auto single = paths.FindNodeCoorsForScript({36,0});
    const auto pair = paths.FindNodeCoorsForScript({36,0},{36,1});
    Near(single.position.y,3.7f,"single-node script canonical left offset");
    Near(pair.position.y,-3.7f,"two-node script opposite perpendicular");
    Near(pair.heading,-90,"script heading degrees");
    Near(paths.FindNodeOrientationForCarPlacement({36,0}),-90,"placement navi lane direction");
    Check(!paths.FindNodeCoorsForScript({}).found,"invalid script address is safe");

    RoutesAndSwitches(paths,bytes,options);
}

void RoutesAndSwitches(sa::PathFind& paths, const std::vector<std::uint8_t>& bytes,
    sa::PathClosestOptions options) {
    sa::PathSearchInputs search;
    search.type = sa::PathType::Vehicle;
    search.originHint = {36,0}; search.targetHint = {36,2};
    search.allowWaterTransitions = true;
    search.initialDistance = 1234;
    auto route = paths.DoPathSearch(search);
    Check(route.found && route.distance == 20 && route.nodes == std::vector<sa::PathNodeAddress>{{36,0},{36,1},{36,2}},
        "reverse integer link-distance search reconstructs origin to destination using base links");
    search.maxSearchDepth = 20;
    Check(!paths.DoPathSearch(search).found && paths.DoPathSearch(search).distance == 1234,
        "budget check runs before reached test; failed expansion retains distance input");
    search.maxSearchDepth = 21; search.maxNodes = 1;
    Check(paths.DoPathSearch(search).nodes.size() == 1,"route output capacity includes origin");
    search.targetHint = search.originHint;
    Check(paths.DoPathSearch(search).found && paths.DoPathSearch(search).nodes.empty()
        && paths.DoPathSearch(search).distance == 0,"same node returns no path nodes and zero distance");
    auto isolatedBytes = bytes;
    isolatedBytes[20+24] = 1;
    isolatedBytes[20+28+24] = 0x21;
    sa::PathFind isolated;
    Check(isolated.LoadPathFindData(36,isolatedBytes),"isolated fixture loads");
    search.originHint = {36,0}; search.targetHint = {36,1};
    Check(!isolated.DoPathSearch(search).found,"empty queue fails even after the origin was reached");
    isolatedBytes[20+2*28+24] = 0;
    Check(isolated.LoadPathFindData(36,isolatedBytes),"unlinked fixture loads");
    options.maxDistance = .1f; options.skipMarked = false;
    Check(!isolated.FindNodeClosestToCoors({20,0,0},options).IsValid(),"unlinked vertex gets native segment-distance penalty");
    paths.SwitchRoadsOffInArea({-.1f,.1f,-.1f,.1f,-1,1,true,true});
    Check(paths.GetPathNode({36,0})->SwitchedOff() && paths.GetPathNode({36,3})->SwitchedOff()
        && paths.GetPathNode({36,4})->SwitchedOff() && !paths.GetPathNode({36,2})->SwitchedOff(),
        "road switch propagates along degree-two switchable neighbours beyond bounds");
    paths.SwitchRoadsOffInArea({-.1f,.1f,-.1f,.1f,-1,1,false,true},true);
    Check(!paths.GetPathNode({36,0})->SwitchedOff() && paths.GetPathNode({36,1})->SwitchedOff()
        && !paths.GetPathNode({36,4})->SwitchedOff(),"back-to-original restores per-node saved flags");
    paths.SwitchRoadsOffInArea({19.9f,20.1f,-.1f,.1f,-1,1,true,true});
    Check(!paths.GetPathNode({36,2})->SwitchedOff(),"behaviour 1 node is exempt even when explicitly inside switch bounds");
    search.originHint = {36,0}; search.targetHint = {36,4}; search.maxSearchDepth = 1000;
    search.maxNodes = 8; search.allowWaterTransitions = false;
    Check(!paths.DoPathSearch(search).found,"land/water transition denied without explicit flag");
    search.allowWaterTransitions = true;
    Check(paths.DoPathSearch(search).found,"water transition explicitly allowed");
    Check(paths.TestCoorsCloseness(sa::PathType::Vehicle,{0,0,0},{10,0,0}),"closeness wrapper");
    for (unsigned i = 0; i < 64; ++i) {
        const float x = 10000.f + static_cast<float>(i)*2.f;
        paths.SwitchRoadsOffInArea({x,x+1,0,1,0,1,true,true});
    }
    paths.TidyUpNodeSwitchesAfterMission();
    Check(paths.RoadSwitches().size() == 54,"mission cleanup truncates cache to 54, not zero");
}

struct Hash {
    std::uint32_t value{2166136261u};
    void Add(std::uint32_t n, unsigned bytes) {
        for (unsigned i = 0; i < bytes; ++i) { value = (value ^ ((n >> (i*8)) & 255)) * 16777619u; }
    }
    void Address(sa::PathNodeAddress a) { Add(a.area,2); Add(a.node,2); }
};

std::array<std::uint32_t,8> HashArea(const sa::PathArea& a) {
    std::array<Hash,8> h;
    for (const auto& n : a.nodes) {
        for (auto p : n.position) { h[0].Add(static_cast<std::uint16_t>(p),2); }
        h[0].Add(static_cast<std::uint16_t>(n.searchDistance),2);
        h[0].Add(static_cast<std::uint16_t>(n.baseLink),2);
        h[0].Address(n.address); h[0].Add(n.width,1); h[0].Add(n.floodFill,1); h[0].Add(n.flags,4);
    }
    for (const auto& n : a.navigation) {
        for (auto p : n.position) { h[1].Add(static_cast<std::uint16_t>(p),2); }
        h[1].Address(n.attachedTo);
        for (auto d : n.direction) { h[1].Add(static_cast<std::uint8_t>(d),1); }
        h[1].Add(static_cast<std::uint8_t>(n.width),1); h[1].Add(n.lanes,1); h[1].Add(n.flags,2);
    }
    for (auto n : a.links) { h[2].Address(n); }
    for (auto n : a.navigationLinks) { h[3].Add(n,2); }
    for (auto n : a.linkLengths) { h[4].Add(n,1); }
    for (auto n : a.intersectionFlags) { h[5].Add(n,1); }
    for (auto n : a.dynamicLinkBaseIds) { h[6].Add(static_cast<std::uint32_t>(n),4); }
    for (auto n : a.dynamicLinkIds) { h[7].Add(static_cast<std::uint32_t>(n),4); }
    return {h[0].value,h[1].value,h[2].value,h[3].value,h[4].value,h[5].value,h[6].value,h[7].value};
}

std::uint32_t Flags(const sa::PathFind& p) {
    Hash h;
    for (const auto& a : p.Areas()) { for (const auto& n : a.nodes) { h.Add(n.flags,4); } }
    return h.value;
}

float Float(std::istream& s) { std::uint32_t bits{}; s >> bits; return std::bit_cast<float>(bits); }
sa::Vector3 Point(std::istream& s) { return {Float(s),Float(s),Float(s)}; }
sa::PathNodeAddress Address(std::istream& s) {
    std::uint32_t p{}; s >> p;
    return {static_cast<std::uint16_t>(p),static_cast<std::uint16_t>(p >> 16)};
}
bool Same(sa::PathNodeAddress a, sa::PathNodeAddress b) { return a == b || (a.area == 65535 && b.area == 65535); }

void Closest(std::istream& s, sa::PathFind& p, char kind) {
    const auto point = Point(s);
    int type{}; s >> type;
    sa::PathClosestOptions options;
    options.type = static_cast<sa::PathType>(type);
    if (kind == 'C') {
        options.maxDistance = Float(s);
        s >> options.avoidSwitchedOff >> options.skipMarked >> options.boatsOnly;
        Check(Same(p.FindNodeClosestToCoors(point,options),Address(s)),"exe closest node");
    } else {
        int nth{}; s >> nth;
        options.avoidSwitchedOff = true;
        const auto expected = Address(s), skipped = Address(s);
        sa::PathNodeAddress actualSkipped;
        Check(Same(p.FindNthNodeClosestToCoors(point,options,nth,&actualSkipped),expected)
            && Same(actualSkipped,skipped),"exe nth node and marking");
    }
}

void Spatial(std::istream& s, sa::PathFind& p, char kind) {
    if (kind == 'S') {
        bool two{}; s >> two;
        const auto a = Address(s), b = Address(s);
        const auto expected = Point(s);
        const auto heading = Float(s);
        const auto actual = two ? p.FindNodeCoorsForScript(a,b) : p.FindNodeCoorsForScript(a);
        Near(actual.position.x,expected.x,"exe script X");
        Near(actual.position.y,expected.y,"exe script Y");
        Near(actual.position.z,expected.z,"exe script Z");
        if (two) { Near(actual.heading,heading,"exe script heading"); }
    } else if (kind == 'O') {
        const auto a = Address(s);
        Near(p.FindNodeOrientationForCarPlacement(a),Float(s),"exe placement heading");
    } else if (kind == 'W') {
        const auto point = Point(s);
        const auto radius = Float(s);
        bool expected{}; s >> expected;
        Check(p.IsWaterNodeNearby(point,radius) == expected,"exe water nearby");
    } else if (kind == 'A') {
        const auto a = Address(s), b = Address(s);
        bool adjacent{},cross{},light{}; s >> adjacent >> cross >> light;
        Check(p.These2NodesAreAdjacent(a,b) == adjacent && p.TestCrossesRoad(a,b) == cross
            && p.TestForPedTrafficLight(a,b) == light,"exe link/intersection queries");
    } else if (kind == 'P') {
        const auto point = Point(s);
        int type{}; s >> type;
        const auto min = Float(s), max = Float(s);
        bool off{},boats{}; s >> off >> boats;
        const auto a = Address(s), b = Address(s);
        const auto heading = Float(s);
        const auto actual = p.FindNodePairClosestToCoors(point,static_cast<sa::PathType>(type),min,max,off,boats);
        Check(Same(a,actual.first) && Same(b,actual.second),"exe node pair");
        Near(actual.heading,heading,"exe pair heading");
    }
}

void Route(std::istream& s, sa::PathFind& p, char kind) {
    sa::PathSearchInputs in;
    int type{}; s >> type; in.type = static_cast<sa::PathType>(type);
    in.origin = Point(s); in.target = Point(s);
    sa::PathSearchResult actual;
    if (kind == 'H') {
        bool expected{}; s >> expected;
        Check(p.TestCoorsCloseness(in.type,in.origin,in.target) == expected,"exe coors closeness");
        return;
    }
    in.originHint = Address(s);
    if (kind == 'R') {
        in.targetHint = Address(s);
        s >> in.maxNodes;
        in.maxSearchDepth = Float(s);
        s >> in.sameLaneOnly;
        in.forbidden = Address(s);
        s >> in.allowWaterTransitions >> in.forBoats;
        in.initialDistance = 1234;
        const float expected = Float(s);
        actual = p.DoPathSearch(in);
        Near(actual.distance,expected,"exe path distance/output preservation",0);
    } else {
        actual = p.ComputeRoute(in.type,in.origin,in.target,in.originHint);
    }
    std::size_t count{}; s >> count;
    Check(actual.nodes.size() == count,"exe path output count");
    for (std::size_t i = 0; i < count; ++i) {
        const auto address = Address(s);
        Check(i < actual.nodes.size() && Same(actual.nodes[i],address),"exe route node/order/truncation");
    }
}

void Switch(std::istream& s, sa::PathFind& p, char kind) {
    if (kind == 'T') {
        p.TidyUpNodeSwitchesAfterMission();
        std::size_t count{}; s >> count;
        Check(p.RoadSwitches().size() == count,"exe mission switch cleanup");
    } else if (kind == 'L') {
        const auto minX = Float(s), maxX = Float(s), minY = Float(s), maxY = Float(s);
        bool enabled{}; s >> enabled;
        p.SetLinksBridgeLights(minX,maxX,minY,maxY,enabled);
        Hash h;
        for (const auto& a : p.Areas()) { for (const auto& n : a.navigation) { h.Add(n.flags,2); } }
        std::uint32_t expected{}; s >> expected;
        Check(h.value == expected,"exe bridge light state");
    } else if (kind == 'B') {
        sa::PathRoadSwitch box;
        box.minX = Float(s); box.maxX = Float(s); box.minY = Float(s); box.maxY = Float(s);
        box.minZ = Float(s); box.maxZ = Float(s);
        bool original{}; s >> box.off >> box.cars >> original;
        p.SwitchRoadsOffInArea(box,original);
        std::uint32_t flags{}; std::size_t count{}; s >> flags >> count;
        Check(Flags(p) == flags,"exe switched node flags");
        Check(p.RoadSwitches().size() == count,"exe switch cache count");
        for (std::size_t i = 0; i < count; ++i) {
            const auto expected = sa::PathRoadSwitch{Float(s),Float(s),Float(s),Float(s),Float(s),Float(s)};
            bool off{},cars{}; s >> off >> cars;
            if (i >= p.RoadSwitches().size()) { continue; }
            const auto& actual = p.RoadSwitches()[i];
            Check(actual.minX == expected.minX && actual.maxX == expected.maxX && actual.minY == expected.minY
                && actual.maxY == expected.maxY && actual.minZ == expected.minZ && actual.maxZ == expected.maxZ
                && actual.off == off && actual.cars == cars,"exe cached road boxes");
        }
    } else {
        if (kind == 'D') { p.MarkRoadNodeAsDontWander(Point(s)); }
        else { p.UnMarkAllRoadNodesAsDontWander(); }
        std::uint32_t expected{}; s >> expected;
        Check(Flags(p) == expected,"exe dont-wander state");
    }
}

void Comparison(const char* fixture, const char* data) {
    sa::PathFind paths;
    std::string error;
    for (std::uint16_t area = 0; area < 64; ++area) {
        std::ifstream file(std::filesystem::path(data)/("nodes"+std::to_string(area)+".dat"),std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file),{}};
        Check(file.good() || file.eof(),"local nodes file opens");
        Check(paths.LoadPathFindData(area,bytes,&error),error.c_str());
    }
    Check(paths.ValidateLoadedGraph(&error),error.c_str());
    std::ifstream s(fixture);
    for (const auto& area : paths.Areas()) {
        const std::array<std::uint32_t,5> counts{static_cast<std::uint32_t>(area.nodes.size()),area.vehicleNodes,
            area.pedestrianNodes,static_cast<std::uint32_t>(area.navigation.size()),area.numAddresses};
        for (auto count : counts) { std::uint32_t n{}; s >> n; Check(count == n,"exe loaded count"); }
        for (auto hash : HashArea(area)) { std::uint32_t n{}; s >> n; Check(hash == n,"exe loaded array checksum"); }
    }
    char kind{};
    bool parsed = true;
    while (s >> kind) {
        ++operation;
        if (kind == 'C' || kind == 'N') { Closest(s,paths,kind); }
        else if (kind == 'R' || kind == 'K' || kind == 'H') { Route(s,paths,kind); }
        else if (kind == 'B' || kind == 'D' || kind == 'U' || kind == 'L' || kind == 'T') { Switch(s,paths,kind); }
        else { Spatial(s,paths,kind); }
        if (s.fail()) { parsed = false; break; }
    }
    Check(parsed && s.eof(),"oracle fixture fully consumed");
}

}

// The script road boxes (0x47DC30 and the like): corners swapped only when the first is greater.
void ScriptBoxes() {
    const auto box = sa::ScriptRoadSwitch({10, -5, 3}, {-10, 5, 3}, true, false);
    Check(box.minX == -10 && box.maxX == 10 && box.minY == -5 && box.maxY == 5, "script road box corners are sorted");
    Check(box.minZ == 3 && box.maxZ == 3 && box.off && !box.cars, "equal corners stay; the flags pass through");
    const auto nan = sa::ScriptRoadSwitch({std::nanf(""), 0, 0}, {1, 0, 0}, false, true);
    Check(std::isnan(nan.minX) && nan.maxX == 1, "a NaN corner is not swapped");
    const auto zeros = sa::ScriptRoadSwitch({0.0f, 0, 0}, {-0.0f, 0, 0}, false, true);
    Check(!std::signbit(zeros.minX) && std::signbit(zeros.maxX), "+0 and -0 compare equal and are not swapped");
}

int main(int argc, char** argv) {
    if (argc == 3) { Comparison(argv[1],argv[2]); }
    else { Behavior(); SearchBudget(); ScriptBoxes(); }
    if (failures) { std::cerr << failures << " checks failed.\n"; return 1; }
    std::cout << "Path finding checks passed (" << operation << " executable operations).\n";
}
