// A ped leaving a vehicle put out of the walls (PedOutOfCollision.h, bug 317):
// CTaskSimpleCarSetPedOut::PositionPedOutOfCollision and CPed::PositionPedOutOfCollision, compared
// bit for bit with tools/prepare_ped_out_of_collision_oracle.py, the world tests answered and
// recorded the same way. Without a fixture only the behaviour checks run.
#include "PedOutOfCollision.h"

#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
unsigned failures{}, checks{};
std::string where;
void Check(bool condition, const char* text) {
    ++checks;
    if (!condition && failures++ < 40) std::cerr << where << ": " << text << '\n';
}
float F(std::istream& in) {
    std::uint32_t bits{};
    in >> bits;
    return std::bit_cast<float>(bits);
}
std::uint32_t U(std::istream& in) { std::uint32_t u{}; in >> u; return u; }
int I(std::istream& in) { int i{}; in >> i; return i; }
std::uint32_t B(float f) { return std::bit_cast<std::uint32_t>(f); }
sa::Vector3 V(std::istream& in) { const float x = F(in), y = F(in), z = F(in); return {x, y, z}; }
sa::Matrix M(std::istream& in) {
    float v[16]{};
    for (float& f : v) f = F(in);
    sa::Matrix m;
    m.right = {v[0], v[1], v[2]};
    m.forward = {v[4], v[5], v[6]};
    m.up = {v[8], v[9], v[10]};
    m.position = {v[12], v[13], v[14]};
    return m;
}

constexpr std::int32_t kAttached = 100, kOther = 101, kVehicle = 102;

// The answers of a case, given and recorded as the oracle's host services do.
struct FakeWorld final : sa::OutOfCollisionWorld {
    sa::Vector3 doors[4]{};
    std::vector<int> collides, clear, spheres;
    bool nodeFound[2]{};
    sa::Vector3 nodes[2]{};
    float ground{};
    std::vector<std::vector<std::uint32_t>> asked;

    template <class T> static T Pop(std::vector<T>& v, T fallback) {
        if (v.empty()) return fallback;
        const T t = v.front();
        v.erase(v.begin());
        return t;
    }
    bool CheckCollision(sa::PedPhysicsState& ped) override {
        const sa::Vector3& p = ped.matrix.position;
        asked.push_back({'C', B(p.x), B(p.y), B(p.z), ped.entityFlags & 1u, (ped.physicalFlags >> 16) & 1u});
        return Pop(collides, 1) != 0;
    }
    bool LineOfSightClear(const sa::Vector3& a, const sa::Vector3& b) override {
        asked.push_back({'L', B(a.x), B(a.y), B(a.z), B(b.x), B(b.y), B(b.z)});
        return Pop(clear, 0) != 0;
    }
    sa::Vector3 PositionToOpenCarDoor(std::int32_t door) override {
        asked.push_back({'D', static_cast<std::uint32_t>(door)});
        return doors[door - 8];
    }
    std::int32_t TestSphereAgainstWorld(const sa::Vector3& c, float r) override {
        asked.push_back({'S', B(c.x), B(c.y), B(c.z), B(r)});
        const int answer = Pop(spheres, 0);
        return answer == 0 ? -1 : answer == 1 ? kAttached : answer == 2 ? kOther : kVehicle;
    }
    bool ClosestPathNode(const sa::Vector3& p, bool pedNodes, sa::Vector3& node) override {
        asked.push_back({'N', B(p.x), B(p.y), B(p.z), pedNodes ? 1u : 0u});
        const int i = pedNodes ? 0 : 1;
        node = nodes[i];
        return nodeFound[i];
    }
    void FindZCoorForPed(sa::Vector3& p) override {
        asked.push_back({'Z', B(p.x), B(p.y), B(p.z)});
        p.z = p.z + ground;
    }
};

void Case(std::istringstream& in, std::istream& file) {
    const int task = I(in), vtype = I(in), door = I(in), findNode = I(in), done = I(in), attached = I(in);
    const std::uint32_t flags1c = U(in), flags40 = U(in);
    sa::OutOfCollisionVehicle v;
    v.matrix = M(in);
    sa::PedPhysicsState ped;
    ped.matrix = M(in);
    v.boxMin = V(in);
    v.boxMax = V(in);
    v.moveSpeed = V(in);
    v.turnSpeed = V(in);
    ped.moveSpeed = V(in);
    ped.turnSpeed = V(in);
    FakeWorld world;
    for (auto& d : world.doors) d = V(in);
    for (int i = 0; i < 16; ++i) world.collides.push_back(I(in));
    for (int i = 0; i < 18; ++i) world.clear.push_back(I(in));
    for (int i = 0; i < 2; ++i) world.spheres.push_back(I(in));
    world.nodeFound[0] = I(in) != 0;
    world.nodeFound[1] = I(in) != 0;
    world.nodes[0] = V(in);
    world.nodes[1] = V(in);
    world.ground = F(in);
    v.vehicleType = vtype;
    v.onItsSide = sa::VehicleIsOnItsSide(v.matrix);
    v.attachedTo = attached ? kAttached : -1;
    ped.entityFlags = flags1c;
    ped.physicalFlags = flags40;
    ped.pedFlags = {0, 0, 0x100u | static_cast<std::uint32_t>(done), 0};
    ped.currentRotation = ped.aimingRotation = 0.0f;
    bool result = false;
    if (task) {
        result = sa::CarSetPedOutPositionPedOutOfCollision(ped, v, door, world);
    } else {
        result = sa::PositionPedOutOfCollision(ped, v, door, findNode != 0, world);
    }
    std::string line;
    std::getline(file, line);
    std::istringstream out(line);
    char tag{};
    out >> tag;
    Check(tag == 'p', "result line");
    // 0x6479B0 returns nothing (EAX is whatever its last call left): only CPed's result is compared.
    const int returned = I(out);
    if (!task) Check(returned == (result ? 1 : 0), "return value");
    const sa::Matrix& m = ped.matrix;
    const float got[16] = {m.right.x, m.right.y, m.right.z, 0, m.forward.x, m.forward.y, m.forward.z, 0,
                           m.up.x, m.up.y, m.up.z, 0, m.position.x, m.position.y, m.position.z, 0};
    bool matrix = true;
    for (int i = 0; i < 16; ++i) {
        const std::uint32_t want = U(out);
        if (i % 4 != 3 && want != B(got[i])) matrix = false;
    }
    Check(matrix, "ped matrix");
    Check(U(out) == ped.entityFlags, "ped entity flags");
    Check(U(out) == ped.physicalFlags, "ped physical flags");
    Check(U(out) == ped.pedFlags[2], "ped flags +0x474");
    bool speeds = true;
    for (float f : {ped.moveSpeed.x, ped.moveSpeed.y, ped.moveSpeed.z, ped.turnSpeed.x, ped.turnSpeed.y, ped.turnSpeed.z})
        speeds = (U(out) == B(f)) && speeds;
    Check(speeds, "ped speeds");
    if (task) {
        Check(U(out) == B(ped.currentRotation), "current rotation");
        Check(U(out) == B(ped.aimingRotation), "heading goal");
    } else {
        U(out);
        U(out);
    }
    bool vehicle = true;
    for (float f : {v.moveSpeed.x, v.moveSpeed.y, v.moveSpeed.z, v.turnSpeed.x, v.turnSpeed.y, v.turnSpeed.z})
        vehicle = (U(out) == B(f)) && vehicle;
    Check(vehicle, "vehicle speeds");
    const std::size_t count = U(out);
    Check(count == world.asked.size(), "number of world tests");
    for (std::size_t i = 0; i < count; ++i) {
        std::getline(file, line);
        std::istringstream a(line);
        a >> tag;
        std::string kind;
        a >> kind;
        if (i >= world.asked.size()) continue;
        const auto& mine = world.asked[i];
        bool same = kind.size() == 1 && static_cast<std::uint32_t>(kind[0]) == mine[0];
        for (std::size_t k = 1; k < mine.size(); ++k) same = (U(a) == mine[k]) && same;
        Check(same, "world test");
    }
}

// Behaviour: a bike whose left door is inside a wall puts the ped on its right (bug 317).
void Behaviour() {
    where = "behaviour";
    sa::OutOfCollisionVehicle bike;
    bike.matrix.position = {970.0f, -1106.8f, 23.9f};
    bike.boxMin = {-0.4f, -1.0f, -0.5f};
    bike.boxMax = {0.4f, 1.0f, 0.6f};
    bike.vehicleType = 9;
    sa::PedPhysicsState ped;
    ped.matrix.position = {969.0f, -1106.8f, 24.4f}; // the left door, in the wall
    FakeWorld world;
    world.doors[0] = {971.0f, -1106.8f, 24.4f}; // 8, the right side
    world.doors[2] = ped.matrix.position;       // 10
    world.spheres = {2, 2};                     // the wall
    world.clear = {0, 1};                       // the line to the ped blocked; to door 8 clear
    world.collides = {1, 0};                    // in the wall at door 10, free at 8
    Check(sa::CarSetPedOutPositionPedOutOfCollision(ped, bike, 10, world), "the task ran");
    Check(ped.matrix.position.x == 971.0f && ped.matrix.position.z == 24.4f, "the ped is at the right door, not higher");
    Check((ped.pedFlags[2] & sa::kPedDonePositionOutOfCollision) != 0, "bDonePositionOutOfCollision");
    Check((ped.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0, "bUsesCollision restored");

    // Nothing in the way: the ped stays where the line-up left it.
    sa::PedPhysicsState free;
    free.matrix.position = {971.0f, -1106.8f, 24.4f};
    FakeWorld open;
    open.clear = {1};
    sa::CarSetPedOutPositionPedOutOfCollision(free, bike, 10, open);
    Check(free.matrix.position.x == 971.0f && open.asked.size() == 3, "a free place is kept");

    // A boat is left to its own branch (not ported).
    sa::OutOfCollisionVehicle boat = bike;
    boat.vehicleType = 5;
    Check(!sa::CarSetPedOutPositionPedOutOfCollision(free, boat, 10, open), "boat branch not run");

    Check(sa::VehicleIsOnItsSide({{0, 0, 0.8f}, {0, 1, 0}, {0, 0, 1}, {}}), "on its side at 0.8");
    Check(!sa::VehicleIsOnItsSide({{0, 0, 0.79f}, {0, 1, 0}, {0, 0, 1}, {}}), "upright below 0.8");
    Check(sa::VehicleIsOnItsSide({{0, 0, -0.8f}, {0, 1, 0}, {0, 0, 1}, {}}), "on its side at -0.8");
}

}

int main(int argc, char** argv) {
    Behaviour();
    unsigned cases = 0;
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::cerr << "no fixture " << argv[1] << '\n';
            return 1;
        }
        std::string line;
        while (std::getline(file, line)) {
            std::istringstream in(line);
            char tag{};
            in >> tag;
            if (tag == 'P') {
                where = "case " + std::to_string(++cases);
                Case(in, file);
            }
        }
        if (cases == 0) ++failures;
    }
    std::cout << "ped out of collision: " << cases << " executable cases, " << checks << " checks, " << failures
              << " failures\n";
    return failures == 0 ? 0 : 1;
}
