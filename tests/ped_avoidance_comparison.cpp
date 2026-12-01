// Peds walking round cars: headless behaviour checks, and with a fixture from
// tools/prepare_ped_avoidance_oracle.py a bit-for-bit comparison with the executable.
#include "CarJack.h"
#include "PedGeometry.h"
#include "PedWalkRoundCar.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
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

void Check(bool ok, const std::string& what) {
    if (!ok && failures++ < 40) {
        std::cerr << "line " << line << ": " << what << '\n';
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
    std::int32_t I() { std::int32_t v{}; in >> v; return v; }
    float F() { return std::bit_cast<float>(U()); }
    Vector3 V() { Vector3 v; v.x = F(); v.y = F(); v.z = F(); return v; }
};

void SameVector(const Vector3& port, Reader& r, const std::string& what) {
    const std::uint32_t x = r.U(), y = r.U(), z = r.U();
    Check(Same(port.x, x) && Same(port.y, y) && Same(port.z, z),
          what + ": port " + std::to_string(port.x) + " " + std::to_string(port.y) + " " + std::to_string(port.z) +
              " exe " + std::to_string(std::bit_cast<float>(x)) + " " + std::to_string(std::bit_cast<float>(y)) + " " +
              std::to_string(std::bit_cast<float>(z)));
}

struct Blocker {
    std::int32_t type{}, move{};
    Vector3 forward{};
    float bound{};
};

// Replays the executable's CWorld::ProcessLineOfSight answers, checking each line asked.
struct Replay {
    std::vector<std::array<std::uint32_t, 6>> lines;
    std::vector<std::int32_t> kinds;
    const std::vector<Blocker>* blockers{};
    std::size_t next{};
    bool mismatch{};

    void Read(Reader& r) {
        const std::uint32_t n = r.U();
        for (std::uint32_t i = 0; i < n; ++i) {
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
            const auto& l = lines[next];
            if (Bits(a.x) != l[0] || Bits(a.y) != l[1] || Bits(a.z) != l[2] || Bits(b.x) != l[3] || Bits(b.y) != l[4] ||
                Bits(b.z) != l[5]) {
                mismatch = true;
            }
            const std::int32_t kind = kinds[next++];
            if (kind == 0) return hit;
            hit.hit = true;
            if (kind <= 2) {
                hit.selfOrEntity = true;
                return hit;
            }
            const Blocker& bl = (*blockers)[static_cast<std::size_t>(kind - 3)];
            hit.id = kind;
            hit.ped = bl.type == 3;
            hit.moveState = bl.move;
            hit.forward = bl.forward;
            hit.boundRadius = bl.bound;
            return hit;
        };
    }
    bool Done() const { return !mismatch && next == lines.size(); }
};

// A tall object none of whose boxes or spheres lies within a metre of z leaves the box at
// +-FLT_MAX. The executable keeps the next sums in x87 registers, whose exponent does not
// overflow; in floats they become infinities. Such lines are counted, not compared
// (docs/notes/ped-avoidance.ru.md; cars never take this branch).
int x87Range{};

bool OutOfFloatRange(const Corners& corners) {
    for (const Vector3& c : corners) {
        if (!std::isfinite(c.x) || !std::isfinite(c.y)) {
            return true;
        }
    }
    return false;
}

int Fixture(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "no fixture " << path << '\n';
        return 1;
    }
    std::vector<Blocker> blockers;
    ColModel model;
    Entity entity;
    entity.model = &model;
    std::map<char, int> counts;
    std::string text;
    while (std::getline(in, text)) {
        ++line;
        Reader r(text.substr(2));
        const char kind = text[0];
        ++counts[kind];
        if (kind == 'B') {
            for (int i = 0; i < 4; ++i) {
                Blocker b;
                b.type = r.I();
                b.move = r.I();
                b.forward = r.V();
                b.bound = r.F();
                blockers.push_back(b);
            }
        } else if (kind == 'E') {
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
        } else if (kind == 'C') {
            const float z = r.F(), radius = r.F();
            const Corners corners = BoundingBoxCorners(z, entity, radius);
            if (OutOfFloatRange(corners)) {
                ++x87Range;
                continue;
            }
            for (int i = 0; i < 4; ++i) SameVector(corners[static_cast<std::size_t>(i)], r, "corner " + std::to_string(i));
        } else if (kind == 'H') {
            const Vector3 point = r.V();
            if (OutOfFloatRange(BoundingBoxCorners(point.z, entity))) {
                ++x87Range;
                continue;
            }
            Check(HitSide(point, entity) == r.I(), "hit side");
            Vector3 surface{};
            const bool found = ClosestSurfacePoint(point, entity, surface);
            Check(found == (r.U() != 0), "closest point found");
            SameVector(surface, r, "closest point");
            const ColSphere sphere = BoundingSphere(point.z, entity);
            SameVector(sphere.centre, r, "sphere centre");
            Check(Same(sphere.radius, r.U()), "sphere radius");
        } else if (kind == 'R') {
            ColSphere sphere;
            sphere.centre = r.V();
            sphere.radius = r.F();
            const Vector3 origin = r.V(), dir = r.V();
            Vector3 a{}, b{};
            const bool hit = IntersectRay(sphere, origin, dir, a, b);
            Check(hit == (r.U() != 0), "ray hit");
            SameVector(a, r, "ray first");
            SameVector(b, r, "ray second");
        } else if (kind == 'L') {
            const Vector3 ped = r.V(), target = r.V();
            float length = 12345.0f;
            const bool clear = IsLineOfSightClear(ped, target, entity, length);
            Check(clear == (r.U() != 0), "line of sight clear");
            Check(Same(length, r.U()), "line of sight length " + std::to_string(length));
        } else if (kind == 'P') {
            const Vector3 ped = r.V(), to = r.V();
            const std::int32_t force = r.I(), side = r.I(), count = r.I();
            std::vector<Vector3> exeRoute;
            for (std::int32_t i = 0; i < count; ++i) exeRoute.push_back(r.V());
            Replay replay;
            replay.blockers = &blockers;
            replay.Read(r);
            PointRoute route;
            route.count = 7;
            const std::int32_t portSide = RouteRoundEntityBoundingBox(ped, ped, entity, to, route, force, replay.Callback());
            Check(portSide == side, "route side " + std::to_string(portSide) + " exe " + std::to_string(side));
            Check(route.count == count, "route count " + std::to_string(route.count) + " exe " + std::to_string(count));
            for (std::int32_t i = 0; i < count && i < route.count; ++i) {
                const Vector3& e = exeRoute[static_cast<std::size_t>(i)];
                Check(Bits(route.points[static_cast<std::size_t>(i)].x) == Bits(e.x) &&
                          Bits(route.points[static_cast<std::size_t>(i)].y) == Bits(e.y) &&
                          Bits(route.points[static_cast<std::size_t>(i)].z) == Bits(e.z),
                      "route point " + std::to_string(i));
            }
            Check(replay.Done(), "route lines of sight");
        } else if (kind == 'D') {
            // CTaskComplexGoToCarDoorAndStandStill::ComputeRouteToDoor (CarJack.h).
            const Vector3 ped = r.V(), door = r.V();
            const std::int32_t count = r.I();
            std::vector<Vector3> exeRoute;
            for (std::int32_t i = 0; i < count; ++i) exeRoute.push_back(r.V());
            Replay replay;
            replay.blockers = &blockers;
            replay.Read(r);
            const PointRoute route = ComputeRouteToDoor(ped, entity, door, replay.Callback());
            Check(route.count == count, "door route count " + std::to_string(route.count) + " exe " + std::to_string(count));
            for (std::int32_t i = 0; i < count && i < route.count; ++i) {
                const Vector3& e = exeRoute[static_cast<std::size_t>(i)];
                const Vector3& g = route.points[static_cast<std::size_t>(i)];
                Check(Bits(g.x) == Bits(e.x) && Bits(g.y) == Bits(e.y) && Bits(g.z) == Bits(e.z),
                      "door route point " + std::to_string(i));
            }
            Check(replay.Done(), "door route lines of sight");
        } else if (kind == 'W') {
            const bool big = r.U() != 0;
            const Vector3 ped = r.V(), target = r.V();
            WalkRoundCar task;
            task.goingForDoor = r.U() != 0;
            task.forceDirection = r.I();
            task.target = target;
            const std::uint32_t result = r.U(), flags = r.U();
            const Vector3 exeTarget = r.V();
            const std::int32_t count = r.I();
            std::vector<Vector3> exeRoute;
            for (std::int32_t i = 0; i < count; ++i) exeRoute.push_back(r.V());
            Replay replay;
            replay.blockers = &blockers;
            replay.Read(r);
            const float port = big ? task.ComputeRouteRoundBigCar(ped, entity, replay.Callback())
                                   : task.ComputeRouteRoundSmallCar(ped, entity, replay.Callback());
            Check(Same(port, result), "walk round result");
            Check(static_cast<std::uint32_t>(task.routeSide) == ((flags >> 2) & 0xF), "walk round side");
            Check(Bits(task.target.x) == Bits(exeTarget.x) && Bits(task.target.y) == Bits(exeTarget.y) &&
                      Bits(task.target.z) == Bits(exeTarget.z),
                  "walk round target");
            Check(task.route.count == count, "walk round count " + std::to_string(task.route.count) + " exe " +
                                                 std::to_string(count));
            for (std::int32_t i = 0; i < count && i < task.route.count; ++i) {
                const Vector3& e = exeRoute[static_cast<std::size_t>(i)];
                const Vector3& p = task.route.points[static_cast<std::size_t>(i)];
                Check(Bits(p.x) == Bits(e.x) && Bits(p.y) == Bits(e.y) && Bits(p.z) == Bits(e.z),
                      "walk round point " + std::to_string(i));
            }
            Check(replay.Done(), "walk round lines of sight");
        }
    }
    std::cout << "ped avoidance fixture:";
    for (const auto& [k, n] : counts) std::cout << ' ' << k << '=' << n;
    std::cout << " (x87 exponent range, not compared: " << x87Range << ')';
    std::cout << (failures ? " FAILED " + std::to_string(failures) : std::string(" all equal")) << '\n';
    return failures;
}

void Behaviour() {
    // A car along y at the origin: a ped south of it walking north must go round.
    ColModel model;
    model.boxMin = {-1.0f, -2.5f, -0.8f};
    model.boxMax = {1.0f, 2.5f, 0.8f};
    model.sphereRadius = 2.8f;
    Entity car;
    car.model = &model;
    car.matrix.position = {0.0f, 0.0f, 0.0f};
    const Corners c = BoundingBoxCorners(0.0f, car);
    // The box grown by 0.35 on each side.
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    for (const Vector3& p : c) {
        minX = std::min(minX, p.x), maxX = std::max(maxX, p.x), minY = std::min(minY, p.y), maxY = std::max(maxY, p.y);
    }
    Check(std::fabs(maxX - 1.35f) < 1e-5f && std::fabs(minX + 1.35f) < 1e-5f, "grown box x");
    Check(std::fabs(maxY - 2.85f) < 1e-5f && std::fabs(minY + 2.85f) < 1e-5f, "grown box y");
    const Vector3 from{0.0f, -6.0f, 0.0f}, to{0.0f, 6.0f, 0.0f};
    float length = 0.0f;
    Check(!IsLineOfSightClear(from, to, car, length) && length > 5.0f, "the car blocks the way north");
    PointRoute route;
    const auto clear = [](const Vector3&, const Vector3&) { return LineHit{}; };
    const std::int32_t side = RouteRoundEntityBoundingBox(from, from, car, to, route, 0, clear);
    Check(side == 1 || side == 2, "a side is taken");
    Check(route.count >= 1, "the route has corners");
    for (std::int32_t i = 0; i < route.count; ++i) {
        Check(std::fabs(route.points[static_cast<std::size_t>(i)].x) > 1.3f, "the corners are beside the car");
    }
    // A target beside the ped on the same side: no route.
    route = {};
    Check(RouteRoundEntityBoundingBox(from, from, car, {3.0f, -6.0f, 0.0f}, route, 0, clear) == 0 && route.count == 0,
          "no route when nothing is in the way");
    // The scanner fires once per 500 ms.
    VehiclePotentialCollisionScanner scanner;
    Check(!scanner.Due(1000), "first scan waits");
    Check(!scanner.Due(1499), "before 500 ms");
    Check(scanner.Due(1500), "after 500 ms");
    Check(ScanForVehiclePotentialCollision({0.0f, -4.0f, 0.0f}, false, to, car, 0), "event for a ped walking into it");
    Check(!ScanForVehiclePotentialCollision({0.0f, -4.0f, 0.0f}, false, {3.0f, -4.0f, 0.0f}, car, 0), "no event aside");
    Check(!ScanForVehiclePotentialCollision({0.0f, -8.0f, 0.0f}, false, to, car, 0), "no event beyond 5 m");
    // The task: a route, then the car moving away ends it.
    WalkRoundCar task;
    task.target = to;
    const auto sub = task.CreateFirstSubTask({0.0f, -4.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, car, false, 0, clear);
    Check(sub != WalkRoundCar::SubTask::None, "the task makes a subtask");
    Check(task.ControlSubTask(&car.matrix, 100), "the car still there");
    Matrix moved = car.matrix;
    moved.position.x += 1.0f;
    Check(!task.ControlSubTask(&moved, 100), "the car moved away");
    task.subTask = WalkRoundCar::SubTask::FollowRoute;
    Check(!task.ControlSubTask(&car.matrix, 20001), "out of time");
}

} // namespace

int main(int argc, char** argv) {
    Behaviour();
    const int behaviour = failures;
    if (behaviour) {
        std::cerr << "ped avoidance behaviour: " << behaviour << " failures\n";
    } else {
        std::cout << "ped avoidance behaviour: all checks passed\n";
    }
    if (argc > 1) {
        failures = 0;
        return Fixture(argv[1]) != 0 || behaviour != 0 ? 1 : 0;
    }
    return behaviour == 0 ? 0 : 1;
}
