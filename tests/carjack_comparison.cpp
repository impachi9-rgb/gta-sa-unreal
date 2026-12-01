#include "CarEnterExit.h"
#include "CarJack.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

// Taking an occupied car against gta_sa.exe 1.0 US: with a fixture from
// tools/prepare_carjack_oracle.py every line is replayed and compared exactly, the world queries
// included (arguments and order). Without one only the behaviour checks below run.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition && ++failures <= 40) {
        std::cerr << "FAILED: " << what << '\n';
    }
}

float F(std::int32_t bits) { return std::bit_cast<float>(bits); }
std::int32_t B(float value) { return std::bit_cast<std::int32_t>(value); }

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& line) : in(line) {}
    std::int32_t I() { std::int64_t v = 0; in >> v; return static_cast<std::int32_t>(v); }
    float Fl() { return F(I()); }
    sa::Vector3 V() { const float x = Fl(), y = Fl(), z = Fl(); return {x, y, z}; }
};

sa::CarDoorVehicle ReadVehicle(Reader& r) {
    sa::CarDoorVehicle v;
    v.matrix.right = r.V();
    v.matrix.forward = r.V();
    v.matrix.up = r.V();
    v.matrix.position = r.V();
    v.modelIndex = r.I();
    v.vehicleType = r.I();
    v.vehicleSubType = r.I();
    v.modelInfoType = r.I();
    v.frontSeat = r.V();
    v.backSeat = r.V();
    v.modelFlags = static_cast<std::uint32_t>(r.I());
    v.animGroup = static_cast<std::uint8_t>(r.I());
    v.seatOffsetDistance = r.Fl();
    for (auto& o : v.doorOffsets) {
        o = r.V();
    }
    v.heightAboveRoad = r.Fl();
    v.isBus = r.I() != 0;
    v.isLowVehicle = r.I() != 0;
    v.gettingInFlags = static_cast<std::uint8_t>(r.I());
    v.gettingOutFlags = static_cast<std::uint8_t>(r.I());
    v.createdBy = r.I();
    v.towing = r.I() != 0;
    v.hasLeftFrontDoorNode = r.I() != 0;
    v.hasRightFrontDoorNode = r.I() != 0;
    v.passengerSeats = static_cast<std::uint8_t>(r.I());
    for (int seat = 0; seat < 9; ++seat) {
        sa::CarSeatOccupant& o = seat == 0 ? v.driver : v.passengers[static_cast<std::size_t>(seat - 1)];
        o.present = r.I() != 0;
        o.dontDragMeOutCar = r.I() != 0;
        o.inSameGroupAsPed = r.I() != 0;
        o.getOutOfCarAnimFlag = r.I() != 0;
    }
    v.boxMax = r.V();
    return v;
}

// The case's script and what the port asked of the world, in the oracle's notation.
struct ScriptedWorld {
    std::vector<int> los;
    std::vector<std::pair<int, int>> sphere;
    std::vector<std::pair<int, float>> vertical;
    std::vector<int> path;
    std::vector<std::vector<std::int32_t>> calls;
    sa::CarDoorWorld world;

    explicit ScriptedWorld(Reader& r) {
        for (int i = 0; i < 12; ++i) los.push_back(r.I());
        for (int i = 0; i < 12; ++i) { const int k = r.I(); const int m = r.I(); sphere.push_back({k, m}); }
        for (int i = 0; i < 12; ++i) { const int h = r.I(); const float z = r.Fl(); vertical.push_back({h, z}); }
        for (int i = 0; i < 12; ++i) path.push_back(r.I());
        world.lineOfSightClear = [this](const sa::Vector3& a, const sa::Vector3& b) {
            calls.push_back({1, B(a.x), B(a.y), B(a.z), B(b.x), B(b.y), B(b.z), 1, 0, 0, 1, 0, 0, 0});
            if (los.empty()) return true;
            const int v = los.front(); los.erase(los.begin()); return v != 0;
        };
        world.testSphere = [this](const sa::Vector3& c, float radius, bool buildings) {
            calls.push_back({2, B(c.x), B(c.y), B(c.z), B(radius), 1, buildings ? 1 : 0, 1, 0, 1, 0, 0});
            sa::CarDoorSphereHit hit;
            if (sphere.empty()) return hit;
            const auto [kind, model] = sphere.front(); sphere.erase(sphere.begin());
            hit.hit = kind != 0;
            hit.modelIndex = kind == 1 ? model : 400;
            hit.isVehiclesAttachedEntity = kind == 2;
            return hit;
        };
        world.verticalLine = [this](const sa::Vector3& p, float z, float& colZ) {
            calls.push_back({3, B(p.x), B(p.y), B(p.z), B(z), 1, 0, 0, 1, 0, 0, 0});
            int hit = 1; float at = 0.0f;
            if (!vertical.empty()) { hit = vertical.front().first; at = vertical.front().second; vertical.erase(vertical.begin()); }
            if (hit) colZ = at;
            return hit != 0;
        };
        world.pathToDoorBlocked = [this](const sa::Vector3& d) {
            calls.push_back({4, B(d.x), B(d.y), B(d.z)});
            if (path.empty()) return false;
            const int v = path.front(); path.erase(path.begin()); return v != 0;
        };
    }
};

std::vector<std::vector<std::int32_t>> ReadCalls(Reader& r) {
    std::vector<std::vector<std::int32_t>> out;
    const int count = r.I();
    for (int i = 0; i < count; ++i) {
        std::string kind;
        r.in >> kind;
        std::vector<std::int32_t> call;
        int fields = 0;
        if (kind == "los") { call.push_back(1); fields = 13; }
        else if (kind == "sph") { call.push_back(2); fields = 11; }
        else if (kind == "ver") { call.push_back(3); fields = 11; }
        else if (kind == "path") { call.push_back(4); fields = 3; }
        for (int f = 0; f < fields; ++f) call.push_back(r.I());
        out.push_back(call);
    }
    return out;
}

std::string Line(std::size_t number) { return "line " + std::to_string(number); }

// The first world query that differs, for the failure message.
std::string FirstDifference(const std::vector<std::vector<std::int32_t>>& port,
                            const std::vector<std::vector<std::int32_t>>& exe) {
    const auto text = [](const std::vector<std::int32_t>& call) {
        std::string out;
        for (std::size_t i = 0; i < call.size(); ++i) {
            out += (i ? " " : "") + (i >= 1 && i <= 5 && call[0] != 4 ? std::to_string(F(call[i])) : std::to_string(call[i]));
        }
        return out;
    };
    for (std::size_t i = 0; i < port.size() || i < exe.size(); ++i) {
        const std::string a = i < port.size() ? text(port[i]) : "none";
        const std::string b = i < exe.size() ? text(exe[i]) : "none";
        if (a != b || (i < port.size() && i < exe.size() && port[i] != exe[i])) {
            return " (query " + std::to_string(i) + ": port " + a + ", exe " + b + ")";
        }
    }
    return {};
}

void Replay(const std::string& path) {
    std::ifstream file(path);
    Check(static_cast<bool>(file), "fixture opens: " + path);
    std::string text;
    std::size_t number = 0, lines = 0;
    while (std::getline(file, text)) {
        ++number;
        if (text.empty() || text[0] == '#') continue;
        ++lines;
        Reader r(text);
        std::string kind;
        r.in >> kind;
        if (kind == "group") {
            sa::VehicleAnimationGroup g;
            g.animationFlags = static_cast<std::uint32_t>(r.I());
            g.firstGroup = static_cast<std::uint8_t>(r.I());
            g.secondGroup = static_cast<std::uint8_t>(r.I());
            const int anim = r.I();
            const int expected = r.I();
            Check(sa::VehicleAnimGroupForAnim(g, anim) == expected, Line(number) + " GetGroup");
            continue;
        }
        if (kind == "pathblock") {
            sa::Matrix m;
            m.right = r.V();
            m.forward = r.V();
            m.up = r.V();
            m.position = r.V();
            const std::int32_t model = r.I();
            std::vector<sa::ColSphere> spheres(static_cast<std::size_t>(r.I()));
            for (auto& sphere : spheres) {
                sphere.centre = r.V();
                sphere.radius = r.Fl();
            }
            const sa::Vector3 ped = r.V();
            const sa::Vector3 door = r.V();
            const bool expected = r.I() != 0;
            Check(sa::IsPathToDoorBlockedByVehicleCollisionModel(ped, m, model, spheres, door) == expected,
                  Line(number) + " IsPathToDoorBlockedByVehicleCollisionModel");
            continue;
        }
        if (kind == "quit") {
            sa::PlayerQuitCarEnterInputs q;
            q.vehicle.right = r.V();
            q.vehicle.forward = r.V();
            q.vehicle.up = r.V();
            q.vehicle.position = r.V();
            q.vehicleOnFire = r.I() != 0;
            q.pedPosition = r.V();
            q.pedCurrentRotation = r.Fl();
            q.subTaskType = r.I();
            q.timeInMs = r.I();
            q.enterStartMs = r.I();
            q.cameraOrientation = r.Fl();
            q.disablePlayerControls = static_cast<std::int16_t>(r.I());
            q.walkUpDown = static_cast<std::int16_t>(r.I());
            q.walkLeftRight = static_cast<std::int16_t>(r.I());
            q.meleeAttackJustDown = static_cast<std::int8_t>(r.I());
            const bool expected = r.I() != 0;
            const bool asked = r.I() != 0;
            Check(sa::IsPlayerToQuitCarEnter(q) == expected, Line(number) + " IsPlayerToQuitCarEnter");
            Check((sa::PlayerQuitCarEnterReadsMelee(q.subTaskType) && !q.vehicleOnFire && q.disablePlayerControls == 0) == asked,
                  Line(number) + " IsPlayerToQuitCarEnter reads MeleeAttackJustDown");
            continue;
        }
        const sa::CarDoorVehicle v = ReadVehicle(r);
        if (kind == "position") {
            const int door = r.I();
            const sa::Vector3 p = sa::GetPositionToOpenCarDoor(v, door);
            const int x = r.I(), y = r.I(), z = r.I();
            Check(B(p.x) == x && B(p.y) == y && B(p.z) == z, Line(number) + " GetPositionToOpenCarDoor door " +
                  std::to_string(door));
        } else if (kind == "room") {
            const int door = r.I();
            const bool offset = r.I() != 0;
            ScriptedWorld world(r);
            const bool expected = r.I() != 0;
            const auto calls = ReadCalls(r);
            const sa::Vector3 quick = sa::PedQuickDraggedOutCarAnimOffset();
            const bool result = sa::IsRoomForPedToLeaveCar(v, door, offset ? &quick : nullptr, world.world);
            Check(result == expected, Line(number) + " IsRoomForPedToLeaveCar result");
            Check(world.calls == calls, Line(number) + " IsRoomForPedToLeaveCar world queries" + FirstDifference(world.calls, calls));
        } else if (kind == "nearest") {
            sa::CarDoorPed ped;
            ped.position = r.V();
            std::int32_t door = r.I();
            ScriptedWorld world(r);
            const bool expected = r.I() != 0;
            const int expectedDoor = r.I();
            const int x = r.I(), y = r.I(), z = r.I();
            const auto calls = ReadCalls(r);
            sa::Vector3 position{};
            const bool result = sa::GetNearestCarDoor(ped, v, world.world, position, door);
            Check(result == expected, Line(number) + " GetNearestCarDoor result");
            Check(door == expectedDoor, Line(number) + " GetNearestCarDoor door");
            if (result) {
                Check(B(position.x) == x && B(position.y) == y && B(position.z) == z,
                      Line(number) + " GetNearestCarDoor position");
            }
            Check(world.calls == calls, Line(number) + " GetNearestCarDoor world queries" + FirstDifference(world.calls, calls));
        } else if (kind == "small") {
            const int d1 = r.I(), d2 = r.I(), seat = r.I();
            const bool inUse = r.I() != 0, slow = r.I() != 0;
            const int jacked = r.I(), index = r.I(), exitDoor = r.I(), drag = r.I(), dragged = r.I();
            Check(sa::IsCarDoorInUse(v.gettingInFlags, v.gettingOutFlags, d1, d2) == inUse, Line(number) + " IsCarDoorInUse");
            Check(sa::IsCarSlowJackRequired(v, d1) == slow, Line(number) + " IsCarSlowJackRequired");
            const int seatOut = sa::ComputeSlowJackedSeat(v, d1);
            const bool occupied = seatOut == -1 ? v.driver.present
                : seatOut >= 0 && v.passengers[static_cast<std::size_t>(seatOut)].present;
            Check((occupied ? seatOut : sa::kNoSeat) == jacked, Line(number) + " ComputeSlowJackedPed");
            Check(sa::ComputePassengerIndexFromCarDoor(v, d1) == index, Line(number) + " ComputePassengerIndexFromCarDoor");
            Check(sa::ComputeTargetDoorToExit(v, seat) == exitDoor, Line(number) + " ComputeTargetDoorToExit");
            Check(sa::SlowDragPedOutAnim(d1) == drag, Line(number) + " slow drag anim");
            Check(sa::SlowBeDraggedOutAnim(d1) == dragged, Line(number) + " slow be dragged anim");
        } else if (kind == "undragged") {
            const int dragged = r.I();
            const int count = r.I();
            std::vector<int> doors;
            for (int i = 0; i < count; ++i) doors.push_back(r.I());
            std::vector<int> port;
            for (const auto& p : sa::MakeUndraggedPassengerPedsLeaveCar(v, dragged)) port.push_back(p.door);
            Check(port == doors, Line(number) + " MakeUndraggedPassengerPedsLeaveCar");
        } else {
            Check(false, Line(number) + " unknown kind " + kind);
        }
    }
    std::cout << lines << " fixture lines compared\n";
}

// Without the executable: the door place of the old host function, the anims and the response.
void Behaviour() {
    sa::CarDoorVehicle v;
    sa::SetRotateZOnly(v.matrix, 0.7f);
    v.matrix.position = {10.0f, -20.0f, 5.0f};
    v.frontSeat = {0.45f, 0.1f, 0.2f};
    v.backSeat = {0.45f, -0.9f, 0.2f};
    v.seatOffsetDistance = 0.2f;
    v.doorOffsets[0] = {0.951f, 0.486f, -0.35f};
    for (const bool right : {false, true}) {
        const sa::Vector3 old = sa::GetPositionToOpenCarDoor(v.matrix, v.frontSeat, v.seatOffsetDistance, v.doorOffsets[0], right);
        const sa::Vector3 now = sa::GetPositionToOpenCarDoor(v, right ? sa::car_door::RightFront : sa::car_door::LeftFront);
        Check(B(old.x) == B(now.x) && B(old.y) == B(now.y) && B(old.z) == B(now.z), "front doors as the old host function");
    }
    Check(sa::SlowDragPedOutAnim(sa::car_door::LeftFront) == 364 && sa::SlowBeDraggedOutAnim(sa::car_door::LeftFront) == 378,
          "pull-out anims of the driver's door");
    v.driver.present = true;
    Check(sa::IsCarSlowJackRequired(v, sa::car_door::LeftFront) && !sa::IsCarSlowJackRequired(v, sa::car_door::RightFront),
          "a driver must be pulled out through the left door only");
    sa::CrtRandom random;
    sa::PedReactionEvent e;
    e.type = sa::kDraggedOutCarEvent;
    e.source = {sa::PedThreat::Kind::Ped, 1};
    e.taskId = sa::ped_task::SmartFleeEntity;
    sa::DraggedOutCarInputs in;
    const auto flee = sa::ComputeDraggedOutCarResponse(e, in, random);
    Check(flee.response.kind == sa::PedResponse::Kind::SmartFleeEntity && !flee.response.scream &&
          flee.response.safeDistance == 60.0f && flee.response.source == e.source, "the dragged-out driver flees");
    e.taskId = sa::ped_task::KillPedOnFoot;
    in.killTaskAppropriate = false;
    Check(sa::ComputeDraggedOutCarResponse(e, in, random).task == sa::ped_task::SmartFleeEntity,
          "a kill task that is not appropriate becomes the flee");
    in.killTaskAppropriate = true;
    const auto fight = sa::ComputeDraggedOutCarResponse(e, in, random);
    Check(fight.task == sa::ped_task::KillPedOnFoot && fight.response.kind == sa::PedResponse::Kind::NotPorted &&
          fight.thenGetBackIn && fight.says, "an appropriate kill task is the fight sequence");
    in.vehicleAnimGroup = 0x0F;
    Check(sa::ComputeDraggedOutCarResponse(e, in, random).task == sa::ped_task::SmartFleeEntity,
          "anim group 15 always flees");

    // Bug 200: after the pull-out only a ped with health above 0 gets up (0x6488F0).
    using N = sa::SlowBeDraggedOutNext;
    Check(sa::CarSlowBeDraggedOutNext(1, 100.0f) == N::GetUpAndStandStill, "a living ped gets up");
    Check(sa::CarSlowBeDraggedOutNext(1, 1.0e-30f) == N::GetUpAndStandStill, "the smallest health above 0 gets up");
    Check(sa::CarSlowBeDraggedOutNext(1, 0.0f) == N::Death, "health 0 after the pull-out is CEventDeath");
    Check(sa::CarSlowBeDraggedOutNext(1, -0.0f) == N::Death, "health -0 compares equal to 0");
    Check(sa::CarSlowBeDraggedOutNext(1, -5.0f) == N::Death, "negative health dies");
    Check(sa::CarSlowBeDraggedOutNext(1, std::numeric_limits<float>::quiet_NaN()) == N::GetUpAndStandStill,
          "a NaN health gets up (unordered FCOMP, JNP not taken)");
    Check(sa::CarSlowBeDraggedOutNext(0x36, 100.0f) == N::Death && sa::CarSlowBeDraggedOutNext(0x37, 100.0f) == N::Death,
          "a dying or dead state dies whatever the health");
    Check(sa::SlowBeDraggedOutFloorAnim(0) == 36 && sa::SlowBeDraggedOutFloorAnim(0x800) == 39 &&
              sa::SlowBeDraggedOutFloorAnim(0xF7FF) == 36,
          "the floor anim follows flag 0x800 of the jacked anim");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        Replay(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "carjack checks passed\n";
    return 0;
}
