// Behaviour of sa::LodSwapMeter, the stage 0 measurement of docs/plan-streaming.ru.md: which
// changes between two drawn frames count as LOD <-> HD swaps, instant or with a transition, in
// which distance class, and when a swap is a repeat within one second.
#include "LodSwapMeter.h"

#include <cstdio>
#include <vector>

namespace {
int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

// Entity 0 is a LOD; 1 and 2 are its HD children at 50 m and 200 m; 3 is a LOD at 500 m with
// its child 4; 5 has no LOD.
std::vector<sa::RenderEntity> Scene() {
    std::vector<sa::RenderEntity> entities(6);
    entities[0].numLodChildren = 2;
    entities[1].lod = 0;
    entities[1].position = {50.f, 0.f, 0.f};
    entities[2].lod = 0;
    entities[2].position = {0.f, 200.f, 0.f};
    entities[3].numLodChildren = 1;
    entities[3].position = {500.f, 0.f, 0.f};
    entities[4].lod = 3;
    entities[4].position = {500.f, 0.f, 0.f};
    entities[5].position = {10.f, 0.f, 0.f};
    return entities;
}
} // namespace

int main() {
    const auto entities = Scene();
    const sa::Vector3 camera{};
    {
        sa::LodSwapMeter meter;
        // Frame 0: the LODs are drawn. Frame 1: both children replace LOD 0 at full alpha, the
        // child of LOD 3 starts fading in (its LOD stays), entity 5 appears (no LOD: no swap).
        const float f0[6] = {1.f, 0.f, 0.f, 1.f, 0.f, 0.f};
        const float f1[6] = {0.f, 1.f, 1.f, 1.f, 0.25f, 1.f};
        Check(meter.Frame(entities, f0, 6, camera, 0.0) == 0, "the first frame counts nothing");
        Check(meter.Frame(entities, f1, 6, camera, 0.1) == 2, "two instant LOD -> HD swaps");
        const auto& c = meter.Counts();
        Check(c.lodToHdInstant[0] == 1 && c.lodToHdInstant[1] == 2 && c.lodToHdInstant[2] == 2,
              "instant LOD -> HD by distance: 1 within 100 m, 2 within 300 m, 2 in all");
        Check(c.lodToHdFaded[0] == 0 && c.lodToHdFaded[1] == 0 && c.lodToHdFaded[2] == 1,
              "the fading child at 500 m is a swap with a transition");
        Check(c.frames == 1 && c.framesWithInstant == 1 && c.worstFrame == 2, "frame totals");
        // Frame 2 (0.5 s): LOD 0 comes back at full alpha, its children go: instant HD -> LOD,
        // both repeats within a second of their first swap.
        const float f2[6] = {1.f, 0.f, 0.f, 1.f, 0.5f, 1.f};
        Check(meter.Frame(entities, f2, 6, camera, 0.5) == 2, "two instant HD -> LOD swaps");
        Check(c.hdToLodInstant[2] == 2 && c.repeats[0] == 1 && c.repeats[2] == 2, "HD -> LOD repeats within 1 s");
        // Frame 3 (2 s): LOD 0 faded in again after its children: the children's swap is with
        // a transition and no repeat (more than a second since 0.5 s).
        const float f3[6] = {0.f, 1.f, 1.f, 1.f, 1.f, 1.f};
        meter.Frame(entities, f3, 6, camera, 2.0);
        const float f4[6] = {0.5f, 0.f, 0.f, 1.f, 1.f, 1.f};
        meter.Frame(entities, f4, 6, camera, 4.0);
        Check(c.hdToLodFaded[2] == 2 && c.hdToLodInstant[2] == 2, "HD -> LOD with the LOD fading in");
        Check(c.repeats[2] == 2, "no repeat after more than a second");
    }
    {
        sa::LodSwapMeter meter;
        // A pair that comes into view together (the LOD was not drawn before) is no swap, nor
        // does an HD entity that goes out of view with its LOD.
        const float f0[6] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        const float f1[6] = {0.f, 1.f, 1.f, 0.f, 0.f, 0.f};
        const float f2[6] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        meter.Frame(entities, f0, 6, camera, 0.0);
        meter.Frame(entities, f1, 6, camera, 0.1);
        meter.Frame(entities, f2, 6, camera, 0.2);
        const auto& c = meter.Counts();
        Check(c.lodToHdInstant[2] == 0 && c.hdToLodInstant[2] == 0 && c.lodToHdFaded[2] == 0 && c.hdToLodFaded[2] == 0,
              "coming into or leaving view is no swap");
    }
    {
        // Pops (stage 1): entity 5 (no LOD, 10 m) appears at full alpha in view; LOD 3 at 500 m
        // vanishes in view while no child of it is drawn; the children of LOD 0 appear with LOD 0
        // (a pair in view, no swap) and are pops, LOD 0 is not (its children are drawn).
        sa::LodSwapMeter meter;
        const auto inView = [](std::int32_t, bool) { return true; };
        const float f0[6] = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f};
        const float f1[6] = {1.f, 1.f, 0.3f, 0.f, 0.f, 1.f};
        meter.Frame(entities, f0, 6, camera, 0.0, inView);
        meter.Frame(entities, f1, 6, camera, 0.1, inView);
        const auto& c = meter.Counts();
        Check(c.appearInstant[0] == 2 && c.appearInstant[1] == 2 && c.appearInstant[2] == 2,
              "entity 5 and child 1 appear at once within 100 m; child 2 at 0.3 alpha is no pop; LOD 0 is no pop");
        Check(c.vanishInstant[0] == 0 && c.vanishInstant[2] == 1, "LOD 3 vanishes at 500 m");
        Check(c.framesWithPop == 1 && c.worstPopFrame == 3, "pop frame totals");
        // Out of the previous view nothing pops; nor in a frame whose camera jumped 50 m.
        sa::LodSwapMeter out;
        const auto outOfView = [](std::int32_t, bool) { return false; };
        out.Frame(entities, f0, 6, camera, 0.0, outOfView);
        out.Frame(entities, f1, 6, camera, 0.1, outOfView);
        Check(out.Counts().appearInstant[2] == 0 && out.Counts().vanishInstant[2] == 0, "out of view no pops");
        // A swap whose entity drawn before was out of the previous view is not counted (the host
        // keeps the fade of an instance out of view): LOD 0 off screen, its children replace it.
        sa::LodSwapMeter hidden;
        const auto lodHidden = [](std::int32_t e, bool previous) { return !(previous && e == 0); };
        const float h0[6] = {1.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        const float h1[6] = {0.f, 1.f, 1.f, 0.f, 0.f, 0.f};
        hidden.Frame(entities, h0, 6, camera, 0.0, lodHidden);
        hidden.Frame(entities, h1, 6, camera, 0.1, lodHidden);
        Check(hidden.Counts().lodToHdInstant[2] == 0, "a swap of a LOD out of the previous view is not counted");
        sa::LodSwapMeter seen;
        seen.Frame(entities, h0, 6, camera, 0.0, inView);
        seen.Frame(entities, h1, 6, camera, 0.1, inView);
        Check(seen.Counts().lodToHdInstant[2] == 2, "the same swap in view is counted");
        sa::LodSwapMeter jump;
        jump.Frame(entities, f0, 6, camera, 0.0, inView);
        jump.Frame(entities, f1, 6, {50.f, 0.f, 0.f}, 0.1, inView);
        Check(jump.Counts().appearInstant[2] == 0 && jump.Counts().teleportFrames == 1, "a 50 m camera jump counts no pops");
        // Without inView pops are not counted.
        sa::LodSwapMeter none;
        none.Frame(entities, f0, 6, camera, 0.0);
        none.Frame(entities, f1, 6, camera, 0.1);
        Check(none.Counts().appearInstant[2] == 0 && none.Counts().teleportFrames == 0, "without inView no pops");
    }
    if (failures == 0) {
        std::printf("lod_swap_meter_behavior: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
