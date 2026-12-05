// Behaviour of sa::WorldHlod (bug 188 stage B, docs/notes/world-hlod.ru.md): the proxy fade by
// distance, which entities an opaque proxy replaces (its HD instances, SA LODs whose children are
// all in proxies) and the parsing of the registry tools/ue_world_hlod.py writes.
#include "WorldHlod.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

// Two cells of 250 m: (0, 0) holds model 100 at (10.5, 20.25, 3) and model 101 at (200, 200, 0);
// (1, 0) holds model 102 at (300, 10, 1). Model 900 at (100, 100, 0) is the LOD of 100 and 101
// (both proxied, cell 0,0); model 901 at (300, 50, 0) is a LOD whose child is not in a proxy, so
// HlodLods.txt does not list it.
const char* kRegistry =
    "# header\n"
    "0\t0\t/Game/World/Hlod/SM_Cell_0_0.SM_Cell_0_0\t2\t2\t3\t100\t0.0,0.0,250.0,250.0\t125.0,125.0,0\tk1,k2\t"
    "100@10.5,20.25,3.0;101@200.0,200.0,0.0\r\n"
    "1\t0\t/Game/World/Hlod/SM_Cell_1_0.SM_Cell_1_0\t1\t1\t1\t50\t250.0,0.0,500.0,250.0\t375.0,125.0,0\tk3\t"
    "102@300.0,10.0,1.0\n";
const char* kLods = "# lods\n900@100.0,100.0,0.0\t0,0\n";

std::vector<sa::RenderEntity> Entities() {
    std::vector<sa::RenderEntity> e(6);
    e[0].model = 100; e[0].position = {10.5f, 20.25f, 3.f}; e[0].lod = 3;
    e[1].model = 101; e[1].position = {200.f, 200.f, 0.f}; e[1].lod = 3;
    e[2].model = 102; e[2].position = {300.f, 10.f, 1.f};
    e[3].model = 900; e[3].position = {100.f, 100.f, 0.f}; // numLodChildren 0: children not loaded yet
    e[4].model = 901; e[4].position = {300.f, 50.f, 0.f}; e[4].numLodChildren = 1;
    e[5].model = 100; e[5].position = {10.5f, 20.26f, 3.f}; // same model, 1 cm away: not proxied
    return e;
}
} // namespace

int main() {
    sa::WorldHlod hlod;
    std::string error;
    Check(hlod.Load(kRegistry, kLods, &error), "the registry loads");
    Check(hlod.Cells().size() == 2, "two cells");
    Check(hlod.Cells()[0].sections == 3 && hlod.Cells()[1].pivot.x == 375.f, "cell columns");
    Check(hlod.Cells()[0].triangles == 100 && hlod.Cells()[1].triangles == 50, "cell triangles");
    hlod.SetReach(800.f, 50.f);
    const auto entities = Entities();

    // Camera inside cell (0, 0): no proxy draws, nothing is hidden.
    hlod.UpdateFades({100.f, 100.f, 0.f});
    Check(hlod.CellFade(0) == 0.f && hlod.CellFade(1) == 0.f, "near: proxies hidden");
    std::vector<float> fade(entities.size(), 1.f);
    Check(hlod.Hide(entities, fade.data(), fade.size()) == 0, "near: nothing hidden");
    Check(hlod.MatchedInstances() == 3 && hlod.MatchedLods() == 1, "matches: 3 instances, 1 LOD");

    // 825 m beyond cell (0, 0)'s edge in x: half faded in, the instances still drawn.
    hlod.UpdateFades({250.f + 825.f, 100.f, 0.f});
    Check(hlod.CellFade(0) > 0.49f && hlod.CellFade(0) < 0.51f, "band: half fade of cell 0");
    Check(hlod.CellFade(1) == 0.f, "band: cell 1 still within the reach");
    fade.assign(entities.size(), 1.f);
    Check(hlod.Hide(entities, fade.data(), fade.size()) == 0, "band: nothing hidden while the proxy fades in");

    // Far away: every proxy opaque; its instances and the covered LOD are hidden, the LOD with a
    // child outside the proxies and the entity 1 cm off stay.
    hlod.UpdateFades({5000.f, 5000.f, 0.f});
    Check(hlod.CellFade(0) == 1.f && hlod.CellFade(1) == 1.f, "far: proxies opaque");
    fade.assign(entities.size(), 1.f);
    fade[2] = 0.f; // not listed by the renderer: stays 0 and is not counted
    Check(hlod.Hide(entities, fade.data(), fade.size()) == 3, "far: three entities hidden");
    Check(fade[0] == 0.f && fade[1] == 0.f && fade[3] == 0.f, "far: instances and covered LOD hidden");
    Check(fade[4] == 1.f && fade[5] == 1.f, "far: uncovered LOD and unmatched entity kept");

    // A cell wholly beyond the far clip plane draws no proxy; one that reaches into it does.
    hlod.UpdateFades({5000.f, 100.f, 0.f}, 4600.f);
    Check(hlod.CellFade(0) == 0.f, "far clip: cell 0 (4750 m) not drawn");
    Check(hlod.CellFade(1) == 1.f, "far clip: cell 1 (4500 m) drawn");

    // A LOD hides only when all its children's cells are opaque.
    {
        const char* lods = "900@100.0,100.0,0.0\t0,0;1,0\n";
        sa::WorldHlod two;
        Check(two.Load(kRegistry, lods), "two-cell LOD loads");
        two.SetReach(800.f, 50.f);
        // Near cell (1, 0)'s far side, far from cell (0, 0)? Both cells are adjacent, so pick a
        // camera 1000 m from cell 0 and 840 m from cell 1 (in the band).
        two.UpdateFades({500.f + 840.f, 125.f, 0.f});
        Check(two.CellFade(0) == 1.f && two.CellFade(1) < 1.f, "two-cell: cell 0 opaque, cell 1 fading");
        std::vector<float> f(entities.size(), 1.f);
        two.Hide(entities, f.data(), f.size());
        Check(f[3] == 1.f, "two-cell: LOD kept while a child's cell fades in");
    }

    // A slot that gets another entity is matched again after Forget.
    {
        auto changed = entities;
        changed[5].position = {10.5f, 20.25f, 3.f};
        hlod.UpdateFades({5000.f, 5000.f, 0.f});
        std::vector<float> f(changed.size(), 1.f);
        hlod.Hide(changed, f.data(), f.size());
        Check(f[5] == 1.f, "cached: the old match stays without Forget");
        hlod.Forget(5);
        hlod.Hide(changed, f.data(), f.size());
        Check(f[5] == 0.f, "Forget: the slot is matched again");
    }

    // Bug 291: an HD instance without an SA LOD whose cell is not opaque is drawn by the renderer
    // up to reach + band + the distance to its cell's farthest corner; nothing else is extended.
    {
        sa::WorldHlod r;
        Check(r.Load(kRegistry, kLods), "reach: loads");
        r.SetReach(400.f, 50.f);
        const auto es = Entities();
        std::vector<float> f(es.size(), 1.f);
        r.UpdateFades({375.f, 125.f, 0.f}); // inside cell 1: both cells fade 0
        r.Hide(es, f.data(), f.size());
        Check(r.Reaches() != nullptr && r.ReachCount() == es.size(), "reach: one per entity slot");
        // Entity 2 at (300, 10) in cell 1 (250..500, 0..250): farthest corner (500, 250).
        const float corner2 = std::sqrt(200.f * 200.f + 240.f * 240.f);
        Check(std::fabs(r.Reaches()[2] - (450.f + corner2)) < 1e-3f, "reach: no-LOD instance gets reach + band + corner");
        Check(r.Reaches()[0] == 0.f && r.Reaches()[1] == 0.f, "reach: instances with an SA LOD keep their own");
        Check(r.Reaches()[3] == 0.f && r.Reaches()[4] == 0.f && r.Reaches()[5] == 0.f, "reach: LODs and unmatched keep their own");
        Check(r.Extended() == 1, "reach: one entity extended");
        // Cell 1 opaque: entity 2 is hidden and keeps its own reach.
        r.UpdateFades({375.f + 125.f + 460.f, 125.f, 0.f});
        Check(r.CellFade(1) == 1.f, "reach: cell 1 opaque");
        f.assign(es.size(), 1.f);
        r.Hide(es, f.data(), f.size());
        Check(f[2] == 0.f && r.Reaches()[2] == 0.f && r.Extended() == 0, "reach: opaque cell, own reach");
        // Fading cell: extended again.
        r.UpdateFades({375.f + 125.f + 425.f, 125.f, 0.f});
        f.assign(es.size(), 1.f);
        r.Hide(es, f.data(), f.size());
        Check(f[2] == 1.f && r.Reaches()[2] > 0.f, "reach: fading cell, extended");
        // Off: nothing extended; Forget clears a slot.
        r.Forget(2);
        Check(r.Reaches()[2] == 0.f, "reach: Forget clears the slot");
        r.SetExtendReach(false);
        r.Hide(es, f.data(), f.size());
        Check(r.Reaches()[2] == 0.f && r.Extended() == 0, "reach: off keeps every own reach");
    }

    // The LOD chain: SA LODs are hidden at any distance, instances with an SA LOD are extended
    // too, and a covered cell (an opaque SLOD over it) hides its instances like an opaque one.
    {
        sa::WorldHlod c;
        Check(c.Load(kRegistry, kLods), "chain: loads");
        c.SetReach(300.f, 50.f);
        c.SetChain(true);
        const auto es = Entities();
        std::vector<float> f(es.size(), 1.f);
        c.UpdateFades({125.f, 125.f, 0.f}); // inside cell 0: nothing opaque
        c.Hide(es, f.data(), f.size());
        Check(f[3] == 0.f, "chain: the covered SA LOD is hidden near its cells");
        Check(c.ChainHiddenLods() == 1, "chain: counted as hidden by the chain");
        Check(f[4] == 1.f, "chain: an SA LOD with a child outside the cells stays");
        // Entity 0 at (10.5, 20.25) has an SA LOD; farthest corner of cell 0 is (250, 250).
        const float corner0 = std::sqrt(239.5f * 239.5f + 229.75f * 229.75f);
        Check(std::fabs(c.Reaches()[0] - (350.f + corner0)) < 1e-2f, "chain: an instance with an SA LOD is extended");
        Check(c.Extended() == 3, "chain: all three instances extended");
        c.UpdateFades({125.f, 125.f, 0.f});
        Check(!c.Covered(1), "chain: UpdateFades resets the cover");
        c.SetCovered(1, true);
        f.assign(es.size(), 1.f);
        c.Hide(es, f.data(), f.size());
        Check(f[2] == 0.f && c.Reaches()[2] == 0.f, "chain: a covered cell hides its instance and keeps its own reach");
        Check(f[0] == 1.f && f[1] == 1.f, "chain: the uncovered cell's instances stay");
        c.SetChain(false);
        for (std::int32_t e = 0; e < static_cast<std::int32_t>(es.size()); ++e) {
            c.Forget(e);
        }
        c.UpdateFades({125.f, 125.f, 0.f});
        f.assign(es.size(), 1.f);
        c.Hide(es, f.data(), f.size());
        Check(f[3] == 1.f && c.Reaches()[0] == 0.f && c.ChainHiddenLods() == 0, "chain off: as before");
    }

    // Gaps of the chain: an HD instance with an SA LOD in no cell is reported once per match.
    {
        sa::WorldHlod g;
        Check(g.Load(kRegistry, kLods), "gaps: loads");
        auto es = Entities();
        es[5].lod = 3; // 1 cm off its cell's instance: in no cell
        std::vector<float> f(es.size(), 1.f);
        g.UpdateFades({125.f, 125.f, 0.f});
        g.Hide(es, f.data(), f.size());
        Check(g.TakeUncovered().empty(), "gaps: none reported without the chain");
        g.SetChain(true);
        for (std::int32_t e = 0; e < static_cast<std::int32_t>(es.size()); ++e) {
            g.Forget(e);
        }
        g.Hide(es, f.data(), f.size());
        const auto gaps = g.TakeUncovered();
        Check(gaps.size() == 1 && gaps[0] == 5, "gaps: the uncovered instance with an SA LOD");
        g.Hide(es, f.data(), f.size());
        Check(g.TakeUncovered().empty(), "gaps: taken once, not again while matched");
        g.Forget(5);
        g.Hide(es, f.data(), f.size());
        Check(g.TakeUncovered().size() == 1, "gaps: reported again after Forget");
    }

    // Malformed rows are refused.
    {
        sa::WorldHlod bad;
        Check(!bad.Load("0\t0\tmesh\t1\t1\t1\t1\t0,0,1\t0,0,0\tk\t1@0,0,0\n", "", &error), "bad box refused");
        Check(!bad.Load(kRegistry, "900@1,2\t0,0\n", &error), "bad LOD instance refused");
        Check(bad.Load(kRegistry, "900@100.0,100.0,0.0\t7,7\n", &error), "LOD of a lost cell is dropped, not an error");
    }

    if (failures == 0) {
        std::printf("world_hlod_behavior: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
