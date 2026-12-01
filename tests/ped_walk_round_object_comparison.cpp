// Peds walking round objects, the ped's own response to touching a car or an object, and the
// wander's blocked-node check (bug 247): headless behaviour checks, and with a fixture from
// tools/prepare_ped_walk_round_object_oracle.py a bit-for-bit comparison with the executable.
#include "PedWalkRoundObject.h"
#include "PedWander.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;
using namespace sa::pedgeometry;

namespace {

int failures{};
std::size_t line{};
char kind{};
std::map<char, int> failedByKind;

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failedByKind[kind];
    }
    if (!ok && failures++ < 60) {
        std::cerr << "line " << line << " (" << kind << "): " << what << '\n';
    }
}

std::uint32_t Bits(float f) { return std::bit_cast<std::uint32_t>(f); }

bool Same(float port, std::uint32_t exe) {
    const float e = std::bit_cast<float>(exe);
    return Bits(port) == exe || (std::isnan(port) && std::isnan(e));
}

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& text) : in(text) {}
    std::uint32_t U() { std::uint32_t v{}; in >> v; return v; }
    std::int32_t I() { std::int64_t v{}; in >> v; return static_cast<std::int32_t>(v); }
    float F() { return std::bit_cast<float>(U()); }
    Vector3 V() { Vector3 v; v.x = F(); v.y = F(); v.z = F(); return v; }
    std::string S() { std::string s; in >> s; return s; }
};

void SameVector(const Vector3& port, const std::array<std::uint32_t, 3>& exe, const std::string& what) {
    Check(Same(port.x, exe[0]) && Same(port.y, exe[1]) && Same(port.z, exe[2]),
          what + ": port " + std::to_string(port.x) + " " + std::to_string(port.y) + " " + std::to_string(port.z) +
              " exe " + std::to_string(std::bit_cast<float>(exe[0])) + " " + std::to_string(std::bit_cast<float>(exe[1])) +
              " " + std::to_string(std::bit_cast<float>(exe[2])));
}

std::array<std::uint32_t, 3> U3(Reader& r) { return {r.U(), r.U(), r.U()}; }

struct Record {
    std::string name;
    std::vector<std::uint32_t> values;
};
std::vector<Record> ReadRecord(Reader& r) {
    std::vector<Record> out;
    for (std::uint32_t n = r.U(); n > 0; --n) {
        Record rec;
        rec.name = r.S();
        for (std::uint32_t k = r.U(); k > 0; --k) rec.values.push_back(r.U());
        out.push_back(rec);
    }
    return out;
}
const Record* Find(const std::vector<Record>& rs, const std::string& name) {
    for (const Record& r : rs) {
        if (r.name == name) return &r;
    }
    return nullptr;
}

// Replays the executable's CWorld::ProcessLineOfSight answers (the avoidance oracle's table: 0
// nothing, 1 the entity, 2 the ped, 3..6 its four blockers), checking each line asked.
struct Replay {
    std::vector<std::array<std::uint32_t, 6>> lines;
    std::vector<std::int32_t> kinds;
    std::size_t next{};
    bool mismatch{};

    void Read(Reader& r) {
        for (std::uint32_t n = r.U(); n > 0; --n) {
            std::array<std::uint32_t, 6> l{};
            for (auto& v : l) v = r.U();
            lines.push_back(l);
            kinds.push_back(r.I());
        }
    }
    LineOfSight Callback() {
        return [this](const Vector3& a, const Vector3& b) {
            LineHit hit;
            if (next >= lines.size()) {
                mismatch = true;
                return hit;
            }
            if (std::getenv("SA_WRO_DEBUG")) std::cerr << "  port asks " << a.x << ' ' << a.y << ' ' << a.z << " -> " << b.x << ' ' << b.y << ' ' << b.z << '\n';
            const auto& l = lines[next];
            if (Bits(a.x) != l[0] || Bits(a.y) != l[1] || Bits(a.z) != l[2] || Bits(b.x) != l[3] || Bits(b.y) != l[4] ||
                Bits(b.z) != l[5]) {
                if (std::getenv("SA_WRO_DEBUG")) {
                    std::cerr << "  differs: port " << Bits(a.x) << ' ' << Bits(a.y) << ' ' << Bits(a.z) << ' ' << Bits(b.x) << ' '
                              << Bits(b.y) << ' ' << Bits(b.z) << " exe " << l[0] << ' ' << l[1] << ' ' << l[2] << ' ' << l[3]
                              << ' ' << l[4] << ' ' << l[5] << std::endl;
                }
                mismatch = true;
            }
            const std::int32_t k = kinds[next++];
            if (k == 0) return hit;
            hit.hit = true;
            if (k <= 2) {
                hit.selfOrEntity = true;
                return hit;
            }
            // The avoidance oracle's blockers (prepare_ped_avoidance_oracle.py).
            static const std::array<std::array<float, 5>, 4> blockers{{{3, 4, 0.6f, 0.8f, 1.0f},
                                                                       {3, 1, -0.8f, 0.6f, 1.0f},
                                                                       {2, 0, 0.0f, 1.0f, 3.5f},
                                                                       {4, 0, 1.0f, 0.0f, 0.7f}}};
            const auto& bl = blockers[static_cast<std::size_t>(k - 3)];
            hit.id = k;
            hit.ped = bl[0] == 3;
            hit.moveState = static_cast<std::int32_t>(bl[1]);
            hit.forward = {bl[2], bl[3], 0.0f};
            hit.boundRadius = bl[4];
            return hit;
        };
    }
    bool Done() const {
        if (std::getenv("SA_WRO_DEBUG") && (mismatch || next != lines.size())) std::cerr << "  replay " << mismatch << " next " << next << " of " << lines.size() << std::endl;
        return !mismatch && next == lines.size();
    }
};

WalkRoundObject::SubTask SubOf(std::uint32_t type) {
    switch (type) {
    case 0x389: return WalkRoundObject::SubTask::FollowRoute;
    case 0x386: return WalkRoundObject::SubTask::AchieveHeading;
    case 0xCB: return WalkRoundObject::SubTask::StandStill;
    case 0x387: return WalkRoundObject::SubTask::GoToPointAndStandStill;
    default: return WalkRoundObject::SubTask::None;
    }
}

bool OutOfFloatRange(const Corners& corners) {
    for (const Vector3& c : corners) {
        if (!std::isfinite(c.x) || !std::isfinite(c.y)) return true;
    }
    return false;
}

int Fixture(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "no fixture " << path << '\n';
        return 1;
    }
    ColModel model;
    Entity entity;
    entity.model = &model;
    std::map<char, int> counts;
    int skipped{};
    std::string text;
    while (std::getline(in, text)) {
        ++line;
        kind = text[0];
        Reader r(text.substr(2));
        ++counts[kind];
        // A tall object none of whose parts is near the ped's height leaves the box at +-FLT_MAX:
        // the x87 sums do not overflow, floats do (ped-avoidance.ru.md). Such lines are counted.
        const auto outOfRange = [&](float z) { return OutOfFloatRange(BoundingBoxCorners(z, entity)); };
        if (kind == 'E') {
            entity.object = r.U() != 0;
            model = ColModel{};
            model.hasCollisionVolumes = r.U() != 0;
            entity.matrix.right = r.V();
            entity.matrix.forward = r.V();
            entity.matrix.up = r.V();
            entity.matrix.position = r.V();
            model.boxMin = r.V();
            model.boxMax = r.V();
            model.sphereRadius = r.F();
            for (std::uint32_t n = r.U(); n > 0; --n) {
                ColBox box;
                box.min = r.V();
                box.max = r.V();
                model.boxes.push_back(box);
            }
            for (std::uint32_t n = r.U(); n > 0; --n) {
                ColSphere sphere;
                sphere.centre = r.V();
                sphere.radius = r.F();
                model.spheres.push_back(sphere);
            }
            model.sphereCentre = r.V();
        } else if (kind == 'O') {
            const Vector3 ped = r.V();
            WalkRoundObject task(4, r.V(), 0);
            const std::uint32_t result = r.U();
            const std::int32_t count = r.I();
            std::vector<std::array<std::uint32_t, 3>> points;
            for (std::int32_t i = 0; i < count; ++i) points.push_back(U3(r));
            Replay replay;
            replay.Read(r);
            if (outOfRange(ped.z)) {
                ++skipped;
                continue;
            }
            const float port = task.ComputeRouteRoundObject(ped, entity, replay.Callback());
            Check(Same(port, result), "outside " + std::to_string(port) + " exe " + std::to_string(std::bit_cast<float>(result)));
            Check(task.route.count == count, "route count " + std::to_string(task.route.count) + " exe " + std::to_string(count));
            for (std::int32_t i = 0; i < count && i < task.route.count; ++i)
                SameVector(task.route.points[static_cast<std::size_t>(i)], points[static_cast<std::size_t>(i)], "route point");
            Check(replay.Done(), "lines asked differ");
        } else if (kind == 'F') {
            const Vector3 ped = r.V(), fwd = r.V(), target = r.V();
            const std::int32_t move = r.I();
            const bool gone = r.U() != 0;
            const std::uint32_t now = r.U();
            const std::uint32_t result = r.U();
            const std::uint32_t start = r.U(), interval = r.U(), started = r.U(), reset = r.U();
            const auto pos = U3(r), f = U3(r), right = U3(r);
            const std::int32_t count = r.I();
            std::vector<std::array<std::uint32_t, 3>> points;
            for (std::int32_t i = 0; i < count; ++i) points.push_back(U3(r));
            const auto rec = ReadRecord(r);
            Replay replay;
            replay.Read(r);
            if (!gone && outOfRange(ped.z)) {
                ++skipped;
                continue;
            }
            WalkRoundObject task(move, target, 1);
            task.route.count = 3;
            const auto sub = task.CreateFirstSubTask(ped, fwd, gone ? nullptr : &entity, now, replay.Callback());
            const Record* heading = Find(rec, "heading");
            const Record* route = Find(rec, "route");
            const auto expected = result == 0 ? WalkRoundObject::SubTask::None
                                  : route     ? WalkRoundObject::SubTask::FollowRoute
                                              : WalkRoundObject::SubTask::AchieveHeading;
            Check(sub == expected, "first subtask " + std::to_string(static_cast<int>(sub)) + " exe " +
                                       std::to_string(static_cast<int>(expected)));
            if (sub == WalkRoundObject::SubTask::AchieveHeading && heading) {
                Check(Same(task.heading, heading->values[0]) && heading->values[1] == Bits(1.0f) &&
                          heading->values[2] == Bits(0.2f),
                      "heading " + std::to_string(task.heading));
            }
            if (route) Check(static_cast<std::int32_t>(route->values[0]) == move, "route move state");
            if (!gone) {
                Check(task.route.count == count, "route count " + std::to_string(task.route.count) + " exe " + std::to_string(count));
                for (std::int32_t i = 0; i < count && i < task.route.count; ++i)
                    SameVector(task.route.points[static_cast<std::size_t>(i)], points[static_cast<std::size_t>(i)], "route point");
            }
            if (count > 0 && !gone) {
                Check(task.timerStart == start && task.timerInterval == interval && task.timerStarted == (started != 0) &&
                          task.timerReset == (reset != 0),
                      "timer");
                SameVector(task.objectPosition, pos, "saved position");
                SameVector(task.objectForward, f, "saved forward");
                SameVector(task.objectRight, right, "saved right");
            }
            Check(replay.Done(), "lines asked differ");
        } else if (kind == 'K') {
            const std::uint32_t sub = r.U(), abortable = r.U(), gone = r.U(), start = r.U(), interval = r.U(),
                                started = r.U(), reset = r.U(), now = r.U();
            const std::int32_t counter = r.I();
            WalkRoundObject task;
            task.objectPosition = r.V();
            task.objectForward = r.V();
            task.objectRight = r.V();
            const std::uint32_t outcome = r.U();
            const std::uint32_t startAfter = r.U(), intervalAfter = r.U(), startedAfter = r.U(), resetAfter = r.U();
            const auto rec = ReadRecord(r);
            task.subTask = SubOf(sub);
            task.timerStart = start;
            task.timerInterval = interval;
            task.timerStarted = started != 0;
            task.timerReset = reset != 0;
            const bool aborted = task.ControlSubTask(gone ? nullptr : &entity.matrix, counter, now, abortable != 0);
            Check(aborted == (outcome == 1), "control " + std::to_string(aborted) + " exe outcome " + std::to_string(outcome));
            if (aborted) {
                const Record* standStill = Find(rec, "subtask");
                Check(standStill && standStill->values[0] == 0xCB && task.subTask == WalkRoundObject::SubTask::StandStill,
                      "stand still");
            }
            Check(task.timerStart == startAfter && task.timerInterval == intervalAfter &&
                      task.timerStarted == (startedAfter != 0) && task.timerReset == (resetAfter != 0),
                  "timer after control");
        } else if (kind == 'N') {
            const std::uint32_t sub = r.U(), gone = r.U();
            const Vector3 ped = r.V(), target = r.V();
            WalkRoundObject task(4, target, 1);
            const std::uint32_t n = r.U();
            for (std::uint32_t i = 0; i < n; ++i) task.route.Add(r.V());
            const std::uint32_t outcome = r.U();
            const std::int32_t count = r.I();
            std::vector<std::array<std::uint32_t, 3>> points;
            for (std::int32_t i = 0; i < count; ++i) points.push_back(U3(r));
            const auto rec = ReadRecord(r);
            if (!gone && outOfRange(ped.z)) {
                ++skipped;
                continue;
            }
            task.subTask = SubOf(sub);
            const auto next = task.CreateNextSubTask(ped, gone ? nullptr : &entity);
            const auto expected = outcome == 0 ? WalkRoundObject::SubTask::None
                                  : outcome == 1 ? WalkRoundObject::SubTask::FollowRoute
                                  : outcome == 2 ? WalkRoundObject::SubTask::GoToPointAndStandStill
                                                 : WalkRoundObject::SubTask::StandStill;
            Check(next == expected, "next subtask " + std::to_string(static_cast<int>(next)) + " exe outcome " +
                                        std::to_string(outcome));
            Check(task.route.count == count, "route count " + std::to_string(task.route.count) + " exe " + std::to_string(count));
            for (std::int32_t i = 0; i < count && i < task.route.count; ++i)
                SameVector(task.route.points[static_cast<std::size_t>(i)], points[static_cast<std::size_t>(i)], "route point");
            if (const Record* go = Find(rec, "gostand")) {
                Check(go->values[0] == 4 && go->values[4] == Bits(0.5f) && go->values[5] == Bits(2.0f), "go and stand args");
                SameVector(task.goToPoint, {go->values[1], go->values[2], go->values[3]}, "go and stand point");
            }
        } else if (kind == 'S') {
            const Vector3 ped = r.V(), target = r.V();
            WalkRoundObjectTarget object;
            object.entity = entity;
            object.objectFlags = r.U();
            object.usesCollision = r.U() != 0;
            const std::int32_t move = r.I();
            const std::uint32_t raised = r.U();
            if (outOfRange(ped.z)) {
                ++skipped;
                continue;
            }
            // The caller's part of 0x606890: a go-to whose move state is not still.
            const bool port = move != pedmove::Still && ScanForObjectPotentialCollision(ped, target, object, model);
            Check(port == (raised != 0), "object scan " + std::to_string(port) + " exe " + std::to_string(raised));
            if (raised) Check(r.I() == move, "event move state");
        } else if (kind == 'A') {
            WalkIntoObjectQuery q;
            q.player = r.U() != 0;
            q.alive = r.U() != 0;
            q.eventMoveState = r.I();
            q.pedAttached = r.U() != 0;
            WalkRoundObjectTarget object;
            object.entity = entity;
            object.attachedToPed = r.U() != 0;
            object.physicalFlags = r.U();
            q.objectValid = r.U() != 0;
            const std::uint32_t task = r.U();
            q.avoidingObject = task == 2;
            q.walkingRoundObject = task == 3;
            const std::uint32_t exe = r.U();
            Check(WalkIntoObjectAffectsPed(q, object) == (exe != 0), "walk into object affects ped, exe " + std::to_string(exe));
        } else if (kind == 'T') {
            ObjectCollisionTouch t;
            t.damageIntensity = r.F();
            t.impactNormal = r.V();
            t.animMovingShiftX = r.F();
            t.animMovingShiftY = r.F();
            t.mass = r.F();
            t.standing = r.U() != 0;
            t.player = r.U() != 0;
            t.objectStatic = r.U() != 0;
            t.objectIsContact = r.U() != 0;
            const std::int32_t move = r.I();
            const std::uint32_t light = r.U(), heavy = r.U();
            const bool port = ObjectCollisionIsLight(t);
            Check(port == (light != 0) && heavy == (light == 0 ? 1u : 0u),
                  "object touch light " + std::to_string(port) + " exe " + std::to_string(light) + "/" + std::to_string(heavy));
            if (light) {
                Check(Same(t.damageIntensity, r.U()), "event intensity (unreduced)");
                Check(r.I() == move, "event move state");
            }
        } else if (kind == 'V') {
            const Vector3 ped = r.V();
            VehicleCollisionQuery q;
            q.pedForward = r.V();
            VehicleCollisionEvent e;
            e.impactNormal = r.V();
            q.goToTarget = r.V();
            e.evadeType = static_cast<std::int16_t>(r.I());
            q.alive = r.U() != 0;
            q.vehicleValid = r.U() != 0;
            q.inVehicle = r.U() != 0;
            q.vehicleType = r.U();
            q.simplestIsGoTo = r.U() != 0;
            const std::uint32_t task = r.U();
            q.activeTaskType = task == 0 ? -1 : task == 1 ? 0x384 : task == 4 ? 0x1F9 : 0x1FC;
            q.activeTaskOnVehicle = task == 2 || task == 4;
            const std::uint32_t exe = r.U();
            Check(VehicleCollisionAffectsPed(e, q, ped, entity) == (exe != 0), "vehicle collision affects ped, exe " + std::to_string(exe));
        } else if (kind == 'R') {
            VehicleCollisionPed p;
            p.vehicleMoveSpeed = r.V();
            VehicleCollisionEvent e;
            e.evadeType = static_cast<std::int16_t>(r.I());
            e.moveState = r.I();
            e.walkRoundDirection = static_cast<std::int8_t>(r.I());
            e.damageIntensity = r.F();
            p.simplestIsGoTo = r.U() != 0;
            p.standingOnVehicle = r.U() != 0;
            p.headingCurrent = r.F();
            p.headingGoal = r.F();
            p.canJumpObstacle = r.U() != 0;
            p.inGroup = r.U() != 0;
            const bool door = r.U() != 0;
            p.ignoresVehicle = r.U() != 0;
            const std::uint32_t pushed = r.U();
            const auto rec = ReadRecord(r);
            const VehicleCollisionResponse res = ComputeVehicleCollisionResponse(e, p);
            using K = VehicleCollisionResponse::Kind;
            const K expected = Find(rec, "evasive") ? K::EvasiveStep : Find(rec, "hitped") ? K::HitPedWithCar
                               : Find(rec, "jump") ? K::Jump : Find(rec, "walkroundcar") ? K::WalkRoundCar : K::None;
            Check(res.kind == expected, "vehicle response " + std::to_string(static_cast<int>(res.kind)) + " exe " +
                                            std::to_string(static_cast<int>(expected)));
            Check(res.pushedAlongByCar == (pushed != 0), "pushed along by car");
            if (const Record* hit = Find(rec, "hitped")) Check(Same(res.intensity, hit->values[1]), "hit intensity");
            if (const Record* walk = Find(rec, "walkroundcar")) {
                Check(static_cast<std::int32_t>(walk->values[0]) == res.moveState, "walk round move state");
                Check((walk->values[3] & 0xFF) == (door ? 1u : 0u), "going for the door");
                Check(static_cast<std::int32_t>(walk->values[4]) == res.forceDirection, "walk round direction");
            }
        } else if (kind == 'Q') {
            const bool passive = r.U() != 0;
            const std::int32_t move = r.I();
            const bool valid = r.U() != 0, inVehicle = r.U() != 0, goTo = r.U() != 0, simplest = r.U() != 0;
            const bool exe = r.U() != 0;
            const bool isGoTo = simplest && goTo;
            const bool port = passive ? ObjectPassiveCollisionStartsWalkRound(isGoTo, move, valid, inVehicle)
                                      : ObjectCollisionStartsWalkRound(isGoTo, move, valid);
            Check(port == exe, "object collision response " + std::to_string(port));
        } else if (kind == 'B') {
            const Vector3 ped = r.V(), node = r.V();
            std::array<WanderBlocker, 2> blockers{};
            std::array<bool, 2> present{};
            for (int i = 0; i < 2; ++i) {
                present[static_cast<std::size_t>(i)] = r.U() != 0;
                blockers[static_cast<std::size_t>(i)].position = r.V();
                blockers[static_cast<std::size_t>(i)].boundRadius = r.F();
            }
            const bool exe = r.U() != 0;
            // 0x671EF0 with TakeWidthIntoAccountForWandering's answer: the node, 1 m up.
            Vector3 point = node;
            point.z += 1.0f;
            const float dx = point.x - ped.x, dy = point.y - ped.y;
            const bool port = !(3.0f * 3.0f < dx * dx + dy * dy) &&
                              (ScanForBlockedNode(point, present[0] ? &blockers[0] : nullptr) ||
                               ScanForBlockedNode(point, present[1] ? &blockers[1] : nullptr));
            Check(port == exe, "blocked node " + std::to_string(port) + " exe " + std::to_string(exe));
        }
    }
    for (const auto& [k, n] : counts) std::cout << k << ' ' << n << " lines, " << failedByKind[k] << " differences\n";
    std::cout << "x87-range lines (counted, not compared): " << skipped << '\n';
    std::cout << (failures ? "FAIL " : "OK ") << failures << " differences\n";
    return failures ? 1 : 0;
}

// --- Behaviour without the executable ---

ColModel Box(float hx, float hy, float hz) {
    ColModel m;
    m.boxMin = {-hx, -hy, -hz};
    m.boxMax = {hx, hy, hz};
    m.sphereRadius = std::sqrt(hx * hx + hy * hy + hz * hz);
    ColBox b;
    b.min = m.boxMin;
    b.max = m.boxMax;
    m.boxes.push_back(b);
    return m;
}

Entity At(const ColModel& m, float x, float y, float z) {
    Entity e;
    e.matrix.right = {1, 0, 0};
    e.matrix.forward = {0, 1, 0};
    e.matrix.up = {0, 0, 1};
    e.matrix.position = {x, y, z};
    e.model = &m;
    e.object = true;
    return e;
}

int Behaviour() {
    const LineOfSight clear = [](const Vector3&, const Vector3&) { return LineHit{}; };
    ColModel bench = Box(1.0f, 0.4f, 0.5f);
    const Entity e = At(bench, 0, 0, 0.5f);
    WalkRoundObjectTarget object;
    object.entity = e;
    // A bench across the way is seen; one off to the side is not; a picked-up one is not.
    Check(ScanForObjectPotentialCollision({0, -4, 1}, {0, 6, 1}, object, bench), "bench in the way");
    Check(!ScanForObjectPotentialCollision({3, -4, 1}, {3, 6, 1}, object, bench), "bench beside the way");
    WalkRoundObjectTarget picked = object;
    picked.objectFlags = objectflag::Pickup;
    Check(!ScanForObjectPotentialCollision({0, -4, 1}, {0, 6, 1}, picked, bench), "pickups are ignored");
    Check(!ScanForObjectPotentialCollision({0, -9, 1}, {0, 6, 1}, object, bench), "out of 7.5 m");
    Check(!ScanForObjectPotentialCollision({0, -4, 5}, {0, 6, 5}, object, bench), "a floor above");
    // The route goes round the bench's grown box and ends on the far side.
    WalkRoundObject task(pedmove::Walk, {0, 6, 1}, 7);
    const auto sub = task.CreateFirstSubTask({0, -4, 1}, {0, 1, 0}, &e, 1000, clear);
    Check(sub == WalkRoundObject::SubTask::FollowRoute, "walks straight onto the route");
    Check(task.route.count >= 2, "two corners at least");
    for (std::int32_t i = 0; i < task.route.count; ++i) {
        const Vector3& q = task.route.points[static_cast<std::size_t>(i)];
        Check(std::fabs(q.x) >= 1.0f + 0.7f - 1e-4f || std::fabs(q.y) >= 0.4f + 0.7f - 1e-4f, "corner outside the box + 0.7");
    }
    Check(task.timerInterval == 8000, "8 s walking");
    // Close by it turns first.
    WalkRoundObject near(pedmove::Walk, {0, 6, 1}, 7);
    Check(near.CreateFirstSubTask({0, -1.3f, 1}, {0, 1, 0}, &e, 0, clear) == WalkRoundObject::SubTask::AchieveHeading,
          "turns first when close");
    // Control: the object moved, the time ran out, the ped is stuck.
    Matrix moved = e.matrix;
    moved.position.x += 0.3f;
    Check(!task.ControlSubTask(&e.matrix, 0, 2000), "keeps the route");
    WalkRoundObject t2 = task;
    Check(t2.ControlSubTask(&moved, 0, 2000) && t2.subTask == WalkRoundObject::SubTask::StandStill &&
              t2.standStillMs == 500,
          "object moved: stand still");
    WalkRoundObject t3 = task;
    Check(t3.ControlSubTask(&e.matrix, 0, 1000 + 8000), "out of time");
    WalkRoundObject t4 = task;
    Check(t4.ControlSubTask(&e.matrix, 31, 2000), "stuck");
    Check(t2.CreateNextSubTask({0, -4, 1}, &e) == WalkRoundObject::SubTask::None, "after standing the task ends");
    // A light touch raises the event, a hard one does not.
    ObjectCollisionTouch touch;
    touch.damageIntensity = 0.5f;
    touch.standing = true;
    Check(ObjectCollisionIsLight(touch), "light touch");
    touch.damageIntensity = 50.0f;
    Check(!ObjectCollisionIsLight(touch), "hard touch");
    touch.impactNormal = {0, -1, 0};
    touch.animMovingShiftY = 1.0f;
    Check(ObjectCollisionIsLight(touch), "own push takes it below the limit");
    // The car the ped walked into: a walk round, unless the car moves.
    VehicleCollisionEvent ev;
    VehicleCollisionPed vp;
    vp.simplestIsGoTo = true;
    const VehicleCollisionResponse walk = ComputeVehicleCollisionResponse(ev, vp);
    Check(walk.kind == VehicleCollisionResponse::Kind::WalkRoundCar && walk.moveState == pedmove::Walk, "walks round");
    vp.inGroup = true;
    Check(ComputeVehicleCollisionResponse(ev, vp).moveState == pedmove::Run, "runs round in a group");
    vp.vehicleMoveSpeed = {0.06f, 0, 0};
    Check(ComputeVehicleCollisionResponse(ev, vp).kind == VehicleCollisionResponse::Kind::HitPedWithCar, "moving car");
    // The car facing check: walking away from it (normal along forward) is ignored.
    ColModel carModel = Box(1.0f, 2.5f, 0.8f);
    const Entity car = At(carModel, 0, 0, 0.8f);
    VehicleCollisionQuery q;
    q.pedForward = {0, 1, 0};
    ev.impactNormal = {0, -1, 0};
    q.simplestIsGoTo = true;
    q.goToTarget = {0, 6, 1};
    Check(VehicleCollisionAffectsPed(ev, q, {0, -3, 1}, car), "walking into the car");
    ev.impactNormal = {0, 1, 0};
    Check(!VehicleCollisionAffectsPed(ev, q, {0, -3, 1}, car), "walking away from the car");
    // The wander's blocked node.
    WanderBlocker blocker{{1, 1, 0}, 0.5f};
    Check(ScanForBlockedNode({1.5f, 1.5f, 1}, &blocker), "node by a ped");
    Check(!ScanForBlockedNode({4, 4, 1}, &blocker), "node away from it");
    Check(!ScanForBlockedNode({1, 1, 1}, nullptr), "nothing there");
    std::cout << (failures ? "FAIL " : "OK ") << failures << " behaviour failures\n";
    return failures ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        return Fixture(argv[1]);
    }
    return Behaviour();
}
