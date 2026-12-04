// Peds avoiding peds: headless behaviour checks, and with a fixture from
// tools/prepare_ped_avoid_ped_oracle.py a bit-for-bit comparison with the executable.
#include "PedAvoidOtherPed.h"
#include "PedGeometry.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace sa;
using namespace sa::pedgeometry;

namespace {

int failures{};
std::size_t line{};
std::size_t compared{};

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
    std::int32_t I() { std::int64_t v{}; in >> v; return static_cast<std::int32_t>(v); }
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

Vector3 Sentinel() {
    const float nan = std::bit_cast<float>(0x7FC00001u);
    return {nan, nan, nan};
}

struct FixturePed {
    Vector3 position, forward, speed, target, last;
    bool collides{}, alive{}, group{}, hasTask{}, isGoTo{}, damage{};
    std::int32_t move{}, gotoMove{}, another{};
    std::uint32_t counter{};
    void Read(Reader& r) {
        position = r.V(); forward = r.V(); speed = r.V(); target = r.V();
        collides = r.U(); alive = r.U(); group = r.U(); hasTask = r.U(); isGoTo = r.U();
        move = r.I(); gotoMove = r.I(); damage = r.U(); another = r.I(); counter = r.U(); last = r.V();
    }
    bool GoingTo() const { return hasTask && isGoTo; }
    AvoidPed Avoid(std::int32_t id) const {
        AvoidPed p;
        p.id = id;
        p.position = position;
        p.forward = forward;
        p.moveSpeed = speed;
        p.alive = alive;
        p.usesCollision = collides;
        p.goingTo = GoingTo();
        p.sameGroup = group;
        return p;
    }
};

void Primitives(Reader& r) {
    ColSphere sphere{r.V(), r.F()};
    const Vector3 s = r.V(), e = r.V();
    const ColSphere other{r.V(), r.F()};
    Vector3 out1 = Sentinel(), out2 = Sentinel();
    const bool hit = SphereIntersectEdge(sphere, s, e, out1, out2);
    Check(hit == (r.U() != 0), "IntersectEdge");
    Check(SphereIntersectPoint(sphere, s) == (r.U() != 0), "IntersectPoint");
    Check(SphereIntersectSphere(sphere, other) == (r.U() != 0), "IntersectSphere");
    SameVector(out1, r, "IntersectEdge out1");
    SameVector(out2, r, "IntersectEdge out2");
}

void Route(Reader& r) {
    const Vector3 ped = r.V();
    const ColSphere sphere{r.V(), r.F()};
    const Vector3 start = r.V(), target = r.V();
    Vector3 newTarget{11, 12, 13}, detour{14, 15, 16};
    const bool ok = RouteRoundSphere(ped, sphere, start, target, newTarget, detour);
    Check(ok == (r.U() != 0), "ComputeRouteRoundSphere result");
    SameVector(newTarget, r, "newTarget");
    SameVector(detour, r, "detour");
}

void Crowd(Reader& r, std::ifstream& in) {
    std::array<FixturePed, 17> peds;
    for (FixturePed& p : peds) p.Read(r);
    std::array<std::int32_t, 16> slots{};
    for (std::int32_t& s : slots) s = r.I();
    const bool closest = r.U() != 0;
    const FixturePed& me = peds[0];
    const auto list = [&] {
        AvoidPedList l;
        for (std::size_t k = 0; k < 16; ++k) {
            if (slots[k]) l[k] = peds[static_cast<std::size_t>(slots[k])].Avoid(slots[k]);
        }
        return l;
    };
    AvoidSelf self;
    self.position = me.position;
    self.forward = me.forward;
    self.moveSpeed = me.speed;
    self.usesCollision = me.collides;
    self.goingTo = me.GoingTo();
    self.moveState = me.move;
    self.goToTarget = me.target;
    AvoidPedList scanner = list();
    const std::int32_t slot = ScanForPedPotentialCollision(self, scanner, closest);
    const std::int32_t eventPed = r.I();
    const Vector3 eventTarget = r.V();
    const std::int32_t eventMove = r.I();
    Check((slot < 0 ? -1 : scanner[static_cast<std::size_t>(slot)].id) == eventPed,
          "scanner: port " + std::to_string(slot < 0 ? -1 : scanner[static_cast<std::size_t>(slot)].id) + " exe " +
              std::to_string(eventPed));
    if (eventPed >= 0) {
        Check(Bits(eventTarget.x) == Bits(self.goToTarget.x) && eventMove == self.moveState, "event fields");
    }
    StaticCounter counter{me.counter, me.another, me.last};
    counter.Process(me.GoingTo() ? me.gotoMove : -1, me.damage, me.position);
    Check(counter.anotherCounter == r.I() && counter.counter == r.U(), "static counters");
    SameVector(counter.lastPosition, r, "static counter position");

    const std::int32_t avoided = r.I();
    std::uint32_t now = r.U();
    const AvoidPed avoidedPed = peds[static_cast<std::size_t>(avoided)].Avoid(avoided);
    const ColSphere sphere = AvoidOtherPedWhileWandering::ComputeAvoidSphere(avoidedPed, scanner);
    SameVector(sphere.centre, r, "avoid sphere centre");
    Check(Same(sphere.radius, r.U()), "avoid sphere radius");
    // Its move state is not in the line: CreateFirstSubTask passes it on to the go-to.
    AvoidOtherPedWhileWandering task(avoided, me.target, 4);
    const auto sub = task.CreateFirstSubTask(me.position, &avoidedPed, scanner, now);
    Check((sub == AvoidOtherPedWhileWandering::SubTask::GoToPoint) == (r.U() != 0), "CreateFirstSubTask");
    SameVector(task.start, r, "start");
    SameVector(task.target, r, "target");
    SameVector(task.detour, r, "detour");
    SameVector(task.newTarget, r, "newTarget");
    const std::uint32_t tStart = r.U(), tInterval = r.U(), tStarted = r.U();
    Check(task.dontQuitYet.started == (tStarted != 0) &&
              (!task.dontQuitYet.started || (task.dontQuitYet.start == tStart && task.dontQuitYet.interval == tInterval)),
          "dontQuitYet timer");
    const std::uint32_t flags = r.U();
    Check(((flags & 0x40) != 0) == (sub == AvoidOtherPedWhileWandering::SubTask::GoToPoint), "bIgnoreHeightCheck");
    const std::int32_t goMove = r.I();
    const Vector3 goPoint = r.V();
    const std::uint32_t goRadius = r.U();
    if (sub == AvoidOtherPedWhileWandering::SubTask::GoToPoint) {
        Check(Bits(goPoint.x) == Bits(task.detour.x) && Bits(goPoint.y) == Bits(task.detour.y) &&
                  goRadius == Bits(0.5f) && goMove != 0,
              "go-to point");
    }
    ++compared;

    // ControlSubTask lines.
    while (in.peek() == 'C') {
        std::string text;
        std::getline(in, text);
        ++line;
        Reader c(text.substr(2));
        now = c.U();
        const std::int32_t subtype = c.I();
        const std::int32_t staticCounter = c.I();
        peds[static_cast<std::size_t>(avoided)].position = c.V();
        scanner = list();
        const bool present = c.U() != 0;
        const std::int32_t random = c.I();
        const std::uint32_t bStart = c.U(), bInterval = c.U(), bStarted = c.U();
        task.timer.start = bStart;
        task.timer.interval = bInterval;
        task.timer.started = bStarted != 0;
        task.subTask = subtype == 203 ? AvoidOtherPedWhileWandering::SubTask::StandStill
                                      : AvoidOtherPedWhileWandering::SubTask::GoToPoint;
        const AvoidPed current = peds[static_cast<std::size_t>(avoided)].Avoid(avoided);
        const auto control = task.ControlSubTask(self, present ? &current : nullptr, scanner, staticCounter, now, random);
        const std::int32_t kind = c.I();
        const bool updated = c.U() != 0;
        const Vector3 point = c.V();
        c.U();
        const std::uint32_t stand = c.U();
        using Control = AvoidOtherPedWhileWandering::Control;
        const std::int32_t portKind = control == Control::Quit ? 0 : control == Control::StandStill ? 2 : 1;
        Check(portKind == kind, "ControlSubTask: port " + std::to_string(portKind) + " exe " + std::to_string(kind));
        Check((control == Control::UpdatePoint) == updated, "UpdatePoint");
        if (updated) {
            Check(Bits(point.x) == Bits(task.detour.x) && Bits(point.y) == Bits(task.detour.y), "updated point");
        }
        if (control == Control::StandStill) {
            Check(task.standStillMs == stand, "stand still time");
        }
        SameVector(task.start, c, "C start");
        SameVector(task.target, c, "C target");
        SameVector(task.detour, c, "C detour");
        SameVector(task.newTarget, c, "C newTarget");
        const std::uint32_t aStart = c.U(), aInterval = c.U(), aStarted = c.U();
        Check(task.timer.started == (aStarted != 0) && task.timer.start == aStart && task.timer.interval == aInterval,
              "200 ms timer");
        c.U();
        ++compared;
        if (control == Control::Quit) {
            break;
        }
    }
}

int Compare(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "cannot open " << path << '\n';
        return 1;
    }
    std::string text;
    while (std::getline(in, text)) {
        ++line;
        if (text.size() < 2) continue;
        Reader r(text.substr(2));
        switch (text[0]) {
        case 'E': Primitives(r); break;
        case 'G': Route(r); break;
        case 'N': Crowd(r, in); break;
        default: break;
        }
        ++compared;
    }
    std::cout << compared << " cases compared, " << failures << " differ\n";
    return failures ? 1 : 0;
}

// Behaviour without the executable.
int Behaviour() {
    // Two peds walking towards each other along y: the scanner raises the event.
    AvoidSelf self;
    self.position = {0, 0, 0};
    self.forward = {0, 1, 0};
    self.moveSpeed = {0, 0.025f, 0};
    self.goingTo = true;
    self.moveState = 4;
    self.goToTarget = {0, 10, 0};
    AvoidPedList peds;
    peds[3].id = 7;
    peds[3].position = {0.2f, 1.8f, 0};
    peds[3].forward = {0, -1, 0};
    peds[3].moveSpeed = {0, -0.025f, 0};
    peds[3].goingTo = true;
    Check(ScanForPedPotentialCollision(self, peds, true) == 3, "head-on ped raises the event");
    Check(ScanForPedPotentialCollision(self, peds, false) == -1, "no closest entity, no scan");
    // The same ped walking away at the same speed: no event.
    peds[3].forward = {0, 1, 0};
    peds[3].moveSpeed = {0, 0.025f, 0};
    Check(ScanForPedPotentialCollision(self, peds, true) == -1, "a ped walking ahead the same way");
    // Overtaking: the ped is faster.
    self.moveSpeed = {0, 0.06f, 0};
    Check(ScanForPedPotentialCollision(self, peds, true) == 3, "overtaking a slower ped");
    // Behind the ped: never.
    peds[3].position = {0, -1.5f, 0};
    Check(ScanForPedPotentialCollision(self, peds, true) == -1, "a ped behind");
    // The task: the detour lies beside the ped's way, outside 1.05 m of the avoided ped.
    peds[3].position = {0.1f, 2.0f, 0};
    peds[3].forward = {0, -1, 0};
    AvoidOtherPedWhileWandering task(7, self.goToTarget, 4);
    const auto sub = task.CreateFirstSubTask(self.position, &peds[3], peds, 1000);
    Check(sub == AvoidOtherPedWhileWandering::SubTask::GoToPoint, "a detour is made");
    const float dx = task.detour.x - 0.1f, dy = task.detour.y - 2.0f;
    Check(std::fabs(std::sqrt(dx * dx + dy * dy) - 1.05f) < 1e-4f, "the detour is on the 1.05 m sphere");
    Check(task.detour.x < 0.0f, "round the side away from the ped's offset");
    // A second ped beside the first grows the sphere.
    peds[5].id = 9;
    peds[5].position = {-0.9f, 2.0f, 0};
    const ColSphere grown = AvoidOtherPedWhileWandering::ComputeAvoidSphere(peds[3], peds);
    Check(grown.radius > 1.5f, "two peds side by side make one bigger sphere");
    // ControlSubTask: the timer holds the point for 200 ms, then it is recomputed.
    using Control = AvoidOtherPedWhileWandering::Control;
    Check(task.ControlSubTask(self, &peds[3], peds, 0, 1000, 0) == Control::Keep, "200 ms not out");
    Check(task.ControlSubTask(self, &peds[3], peds, 0, 1200, 0) == Control::UpdatePoint, "recomputed after 200 ms");
    Check(task.ControlSubTask(self, &peds[3], peds, 31, 1300, 700) == Control::StandStill && task.standStillMs == 1200,
          "stuck for 30 steps: stands 500..2500 ms");
    Check(task.ControlSubTask(self, &peds[3], peds, 31, 1400, 0) == Control::Keep, "the stand still runs on");
    task.subTask = AvoidOtherPedWhileWandering::SubTask::GoToPoint;
    AvoidPed far = peds[3];
    far.position = {5, 5, 0};
    Check(task.ControlSubTask(self, &far, peds, 0, 1600, 0) == Control::Quit, "the ped is far: the task ends");
    Check(task.ControlSubTask(self, nullptr, peds, 0, 1600, 0) == Control::Quit, "the ped is gone");
    Check(task.CreateNextSubTask(self.position, &peds[3], peds, 1700) == AvoidOtherPedWhileWandering::SubTask::None,
          "the go-to done: the task ends");
    // The static counter: a walking ped not getting anywhere counts up.
    StaticCounter counter;
    for (int i = 0; i < 6; ++i) counter.Process(4, false, {0, 0, 0});
    Check(counter.counter == 6 && counter.anotherCounter == 0, "no damage entity: counter > 4, another 0");
    StaticCounter stuck;
    for (int i = 0; i < 3; ++i) stuck.Process(4, true, {0, 0, 0});
    Check(stuck.anotherCounter == 3, "pushing against something: another counts");
    // SetUpIK (0x66A850): the look 2 m past a target that is off the ped's forward.
    AvoidOtherPedWhileWandering look(7, {10, 10, 0}, 4);
    Check(!look.SetUpIk({0, 0, 0}, {0, 1, 0}, true) && !look.doingIk, "a blocked ped does not look");
    AvoidOtherPedWhileWandering ahead(7, {0, 10, 0}, 4);
    Check(!ahead.SetUpIk({0, 0, 0}, {0, 1, 0}, false) && !ahead.doingIk, "a target straight ahead needs no look");
    AvoidOtherPedWhileWandering near(7, {2, 2, 0}, 4);
    Check(!near.SetUpIk({0, 0, 0}, {0, 1, 0}, false), "a target within 3 m needs no look");
    const auto point = look.SetUpIk({0, 0, 1}, {0, 1, 0}, false);
    const float d = 1.0f / std::sqrt(10.0f * 10.0f + 10.0f * 10.0f + 1.0f);
    Check(point && look.doingIk && point->x == 10.0f + (10.0f * d + 10.0f * d) &&
              point->z == (1.0f + (-1.0f * d + -1.0f * d)) + 0.61f,
        "the point: target + 2 dir, at the ped's height + 0.61");
    Check(!look.SetUpIk({0, 0, 1}, {0, 1, 0}, false), "once a task");
    std::cout << "behaviour: " << failures << " failures\n";
    return failures ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) {
    return argc > 1 ? Compare(argv[1]) : Behaviour();
}
