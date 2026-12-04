// Behaviour of PedAttractorUse (docs/notes/ped-attractor-use.ru.md): the seat, step and shelter
// placement, CTaskComplexSitDownThenIdleThenStandUp's sub task order and timers, the dry-weather
// wait, and Population's departure from a shelter. Headless; no executable needed.
#include "AnimBlendClump.h"
#include "Collision.h"
#include "PedAttractorUse.h"
#include "PlayerControl.h"
#include "PedPhysics.h"
#include "Population.h"

#include <cmath>
#include <cstdio>
#include <deque>
#include <vector>

namespace {
int failures = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct Blend {
    sa::AnimBlendHierarchy hierarchy;
    std::deque<sa::AnimBlendAssociation> made;
    std::vector<std::pair<std::int32_t, std::int32_t>> requests;
    std::vector<float> deltas;
    sa::PedSitDownBlend Fn() {
        return [this](std::int32_t group, std::int32_t anim, float delta) -> sa::AnimBlendAssociation& {
            requests.emplace_back(group, anim);
            deltas.push_back(delta);
            return made.emplace_back(std::span<const int>{}, hierarchy);
        };
    }
};

sa::PedAttractorEffect Effect(std::int8_t type) {
    sa::PedAttractorEffect fx;
    fx.position = {1.0f, 2.0f, 0.5f};
    fx.effectType = 3;
    fx.useDir = {0.0f, 1.0f, 0.0f};
    fx.queueDir = {0.0f, -1.0f, 0.0f};
    fx.forwardDir = {1.0f, 0.0f, 0.0f};
    fx.attractorType = type;
    return fx;
}

sa::Matrix Placed() {
    sa::Matrix m;
    sa::SetRotateZOnly(m, 1.5707964f);
    m.position = {100.0f, 200.0f, 10.0f};
    return m;
}

void TestRandom() {
    sa::CrtRandom a(7), b(7);
    const std::int32_t got = sa::AttractorRandomInt(a, 15000, 60000);
    const float roll = static_cast<float>(b.Next()) * 3.0517578e-05f;
    Check(got == static_cast<std::int32_t>(roll * 45000.0f) + 15000, "GetRandomNumberInRange int");
    // A first roll above 40 sits forever; one draw only.
    int forever = 0, ranged = 0;
    for (std::uint32_t i = 1; i < 400; ++i) {
        const std::uint32_t seed = i * 2654435761u;
        sa::CrtRandom r(seed), probe(seed);
        const std::int32_t first = sa::AttractorRandomInt(probe, 0, 100);
        const std::int32_t d = sa::AttractorSitDuration(r);
        if (first > 40) {
            Check(d == sa::attractor_use::kSitForeverTime && r.State() == probe.State(), "sit forever, one draw");
            ++forever;
        } else {
            Check(d >= 15000 && d < 60000, "sit 15..60 s");
            ++ranged;
        }
    }
    Check(forever > 0 && ranged > 0, "both sit branches seen");
}

void TestArrival() {
    const sa::Matrix m = Placed();
    sa::ShelterDisplacements pool;
    sa::CrtRandom random(3);
    int zCalls = 0;
    const auto findZ = [&](sa::Vector3& p) { ++zCalls; p.z = 11.0f; };
    const auto seat = sa::InstantAttractorArrival(Effect(sa::attractor_type::kSeat), m, 0, pool, random, findZ);
    Check(seat.has_value(), "seat arrival");
    const sa::Vector3 at = sa::TransformPoint(m, Effect(1).position);
    Check(seat && seat->position.x == at.x && seat->position.y == at.y && seat->position.z == 11.0f, "seat at m_vPos");
    const sa::Vector3 use = sa::Multiply3x3(m, Effect(1).useDir);
    Check(seat && seat->heading == sa::GetRadianAngleBetweenPoints(use.x, use.y, 0.0f, 0.0f), "seat heading");
    Check(random.State() == 3u && pool.points.empty(), "seat draws nothing");
    Check(!sa::InstantAttractorArrival(Effect(sa::attractor_type::kSeat), m, 1, pool, random, findZ), "seat slot 1");
    Check(!sa::InstantAttractorArrival(Effect(sa::attractor_type::kAtm), m, 0, pool, random, findZ), "ATM not ported");
    Check(sa::InstantAttractorArrival(Effect(sa::attractor_type::kStep), m, 0, pool, random, findZ).has_value(), "step");

    // Shelter: the displacement of the slot, then the heading (one rand).
    sa::CrtRandom r1(11), r2(11);
    sa::ShelterDisplacements p1, p2;
    const auto shelter = sa::InstantAttractorArrival(Effect(sa::attractor_type::kShelter), m, 2, p1, r1, findZ);
    sa::Vector3 expect{};
    sa::ShelterAttractor s;
    s.position = at;
    sa::ShelterAttractPosition(s, p2, 2, expect, r2);
    const float heading = sa::ShelterAttractHeading(r2);
    Check(shelter && shelter->position.x == expect.x && shelter->position.y == expect.y, "shelter position");
    Check(shelter && shelter->heading == heading && r1.State() == r2.State(), "shelter heading and draws");
    Check(p1.points.size() == 5, "shelter pool of five");
    Check(zCalls == 3, "FindZCoorForPed once per arrival (seat, step, shelter)");
}

void TestSitInstantly() {
    Blend blend;
    int idles = 0;
    bool blockLoaded = false;
    sa::PedSitServices services{blend.Fn(), [&](float d) { ++idles; Check(d == 8.0f, "stand still blend 8"); },
                                [&] { return blockLoaded; }};
    sa::CrtRandom random(5);
    sa::PedSitSequence seq(5000, false, true);
    Check(!seq.Process(1000, services, random), "stand still 1");
    Check(idles == 1 && seq.stage() == sa::PedSitSequence::Stage::StandStill, "stand still starts");
    Check(!seq.Process(1099, services, random), "stand still 99 ms");
    Check(seq.stage() == sa::PedSitSequence::Stage::StandStill, "still standing at 99 ms");
    seq.Process(1100, services, random);
    Check(seq.stage() == sa::PedSitSequence::Stage::SitIdle, "instantly: straight to sit idle");
    seq.Process(1200, services, random);
    Check(blend.requests.size() == 1 && blend.requests[0] == std::make_pair(0, 150) && blend.deltas[0] == 256.0f,
          "seat idle clip");
    Check(seq.idleAnimation() && seq.idleAnimation()->speed >= 0.9f && seq.idleAnimation()->speed <= 1.5f, "idle speed");
    seq.Process(6199, services, random);
    Check(seq.stage() == sa::PedSitSequence::Stage::SitIdle, "idle 4999 ms");
    seq.Process(6200, services, random);
    Check(seq.stage() == sa::PedSitSequence::Stage::StandUp && !seq.idleAnimation(), "stand up after the duration");
    seq.Process(6300, services, random);
    Check(blend.requests.size() == 2 && blend.requests[1] == std::make_pair(0, 149), "stand up clip");
    Check(!seq.Process(6400, services, random), "stand up runs until its clip ends");
    // The clip's end: CTaskSimpleStandUp's finish callback.
    sa::AnimBlendAssociation& up = blend.made.back();
    up.callback(up);
    Check(seq.Process(6500, services, random) && seq.stage() == sa::PedSitSequence::Stage::Finished, "finished");
}

void TestSitDownOnStep() {
    Blend blend;
    bool blockLoaded = false;
    sa::PedSitServices services{blend.Fn(), [](float) {}, [&] { return blockLoaded; }};
    sa::CrtRandom random(9);
    sa::PedSitSequence seq(sa::attractor_use::kSitForeverTime, true, false);
    seq.Process(0, services, random);
    seq.Process(100, services, random);
    Check(seq.stage() == sa::PedSitSequence::Stage::StandStill, "step: waits for the attractors block");
    blockLoaded = true;
    seq.Process(150, services, random);
    Check(seq.animsReferenced(), "block referenced");
    seq.Process(250, services, random);
    Check(seq.stage() == sa::PedSitSequence::Stage::SitDown, "then sit down");
    seq.Process(300, services, random);
    Check(blend.requests.size() == 1 && blend.requests[0] == std::make_pair(53, 308), "step sit down clip");
    sa::AnimBlendAssociation& down = blend.made.back();
    down.callback(down);
    seq.Process(400, services, random);
    Check(seq.stage() == sa::PedSitSequence::Stage::SitIdle, "sit idle after sitting down");
    seq.Process(500, services, random);
    Check(blend.requests.size() == 2 && blend.requests[1] == std::make_pair(53, 310), "step idle clip");
    seq.AbortImmediately();
    Check(blend.made.back().blendDelta == -1000.0f && seq.stage() == sa::PedSitSequence::Stage::Finished,
          "immediate abort drops the idle");
}

void TestDryWeather() {
    int idles = 0;
    const auto idle = [&](float) { ++idles; };
    sa::PedDryWeatherWait wait;
    Check(!wait.Process(0, 0.5f, idle), "first stand still");
    Check(!wait.Process(999, 0.5f, idle), "1 s not over");
    Check(!wait.Process(1000, 0.5f, idle), "raining: another stand still");
    // The second stand still's timer starts at its first ProcessPed (1500).
    Check(!wait.Process(1500, 0.0f, idle), "the second one runs");
    Check(!wait.Process(2499, 0.19f, idle), "second second not over");
    Check(wait.Process(2500, 0.19f, idle), "dry below 0.2: the wait ends");
    Check(wait.standStills() == 2 && idles == 2, "two stand stills");
    sa::PedDryWeatherWait edge;
    edge.Process(0, 0.2f, idle);
    Check(!edge.Process(1000, 0.2f, idle), "0.2 is rain");
}

void TestShelterDeparture() {
    sa::Population population;
    sa::CrtRandom random(1);
    population.Peds().push_back({});
    sa::PopulationPed& a = population.Peds().back();
    a.id = 1;
    a.attractorEntity = 4;
    a.attractorEffect = 0;
    a.usingAttractor = true;
    a.attractorType = sa::attractor_type::kShelter;
    const sa::PedAttractorEffect fx = Effect(sa::attractor_type::kShelter);
    population.Attractors().RegisterPed(4, 0, fx, 1);
    population.Attractors().RegisterPed(4, 0, fx, 2);
    Check(population.Attractors().PedsAt(4, 0) == 2, "two at the shelter");
    Check(population.LeaveAttractor(1, random), "leaves");
    Check(population.Attractors().PedsAt(4, 0) == 1 && population.Attractors().Peds(4, 0)[0] == 2, "the other stays");
    Check(!population.Peds()[0].usingAttractor && population.Peds()[0].attractorEntity == -1, "ped released");
    Check(!population.LeaveAttractor(1, random), "only once");
    Check(random.State() == 1u, "nobody on the way: no draws");
}
}

int main() {
    TestRandom();
    TestArrival();
    TestSitInstantly();
    TestSitDownOnStep();
    TestDryWeather();
    TestShelterDeparture();
    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("ped_attractor_use_behavior: ok\n");
    return 0;
}
