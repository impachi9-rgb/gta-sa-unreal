// Behaviour of sa::WorldSlod (the SLOD levels of the LOD chain, docs/notes/world-slod.ru.md): the
// registry tools/ue_world_slod.py writes, the fade of each level by distance, which LOD and SLOD
// cells an opaque parent covers, and how a covered LOD cell hides its entities through WorldHlod.
#include "WorldSlod.h"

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

// Four LOD cells of 250 m: (0,0), (1,0), (0,1) and (2,0). The first three lie in the SLOD1 cell
// (0,0) of 500 m, (2,0) in the SLOD1 cell (1,0); both SLOD1 cells lie in the SLOD2 cell (0,0).
const char* kLodRegistry =
    "0\t0\t/Game/World/Hlod/SM_Cell_0_0.SM_Cell_0_0\t1\t1\t1\t10\t0,0,250,250\t125,125,0\tk1\t100@10.0,10.0,0.0\n"
    "1\t0\t/Game/World/Hlod/SM_Cell_1_0.SM_Cell_1_0\t1\t1\t1\t10\t250,0,500,250\t375,125,0\tk2\t101@300.0,10.0,0.0\n"
    "0\t1\t/Game/World/Hlod/SM_Cell_0_1.SM_Cell_0_1\t1\t1\t1\t10\t0,250,250,500\t125,375,0\tk3\t102@10.0,300.0,0.0\n"
    "2\t0\t/Game/World/Hlod/SM_Cell_2_0.SM_Cell_2_0\t1\t1\t1\t10\t500,0,750,250\t625,125,0\tk4\t103@600.0,10.0,0.0\n";

const char* kSlodRegistry =
    "# header\n"
    "1\t0\t0\t/Game/World/Slod/SM_Slod_1_0_0.SM_Slod_1_0_0\t/Game/World/Slod/SM_SlodCut_1_0_0.SM_SlodCut_1_0_0\t"
    "0,0,500,500\t250,250,0\t3\t2000\t300\t4\t1280\t61.5\r\n"
    "1\t1\t0\t/Game/World/Slod/SM_Slod_1_1_0.SM_Slod_1_1_0\t-\t500,0,1000,500\t750,250,0\t1\t500\t0\t0\t1280\t20\n"
    "2\t0\t0\t/Game/World/Slod/SM_Slod_2_0_0.SM_Slod_2_0_0\t-\t0,0,1000,1000\t500,500,0\t4\t900\t0\t0\t1088\t40\n";
} // namespace

int main() {
    sa::WorldHlod lod;
    std::string error;
    Check(lod.Load(kLodRegistry, "", &error), "LOD cells load");
    sa::WorldSlod slod;
    Check(slod.Load(kSlodRegistry, &error), "the SLOD registry loads");
    Check(slod.Cells().size() == 3, "three SLOD cells");
    Check(slod.Cells()[0].level == 1 && slod.Cells()[0].cutoutSections == 4 && slod.Cells()[0].textureKb == 1280,
          "SLOD columns");
    Check(slod.Cells()[1].cutouts.empty() && !slod.Cells()[1].shell.empty(), "'-' is no mesh");
    Check(slod.Cells()[2].pivot.x == 500.f && slod.Cells()[2].maxY == 1000.f, "SLOD2 box and pivot");
    slod.Bind(lod.Cells());
    Check(slod.LodChildren(0).size() == 3 && slod.LodChildren(1).size() == 1 && slod.LodChildren(2).size() == 4,
          "LOD cells under each SLOD cell");
    Check(slod.SlodChildren(2).size() == 2 && slod.SlodChildren(0).empty(), "SLOD1 cells under the SLOD2 cell");

    slod.SetReach(1, 650.f, 50.f);
    slod.SetReach(2, 1300.f, 100.f);
    lod.SetReach(300.f, 50.f);
    lod.SetChain(true);

    // Inside the block: nothing of the SLOD levels draws.
    slod.UpdateFades({100.f, 100.f, 0.f});
    slod.Resolve(lod.Cells().size());
    Check(slod.CellFade(0) == 0.f && slod.CellFade(2) == 0.f, "near: no SLOD");
    Check(slod.CoveredLodCells() == 0, "near: nothing covered");

    // 675 m from SLOD1 (0,0) in -x (and 1175 m from SLOD1 (1,0)): (0,0) half faded in, nothing covered yet.
    slod.UpdateFades({-675.f, 100.f, 0.f});
    Check(slod.CellFade(0) == 0.5f, "band: half fade");
    Check(slod.CellFade(1) == 1.f, "band: the farther SLOD1 cell opaque");
    slod.Resolve(lod.Cells().size());
    Check(!slod.LodCovered(0) && !slod.LodCovered(1) && !slod.LodCovered(2), "band: the fading cell covers nothing");
    Check(slod.LodCovered(3), "band: the opaque cell covers its LOD cell");
    Check(slod.DrawnFade(0) == 0.5f && !slod.Covered(0), "band: drawn with its fade");

    // The host passes the cover to the LOD cells; the covered cell's entity is hidden.
    lod.UpdateFades({-675.f, 100.f, 0.f});
    for (std::size_t c = 0; c < lod.Cells().size(); ++c) {
        lod.SetCovered(c, slod.LodCovered(c));
    }
    std::vector<sa::RenderEntity> es(4);
    es[0].model = 100; es[0].position = {10.f, 10.f, 0.f};
    es[1].model = 101; es[1].position = {300.f, 10.f, 0.f};
    es[2].model = 102; es[2].position = {10.f, 300.f, 0.f};
    es[3].model = 103; es[3].position = {600.f, 10.f, 0.f};
    std::vector<float> f(es.size(), 1.f);
    lod.Hide(es, f.data(), f.size());
    Check(f[3] == 0.f, "cover: the entity of a covered LOD cell is hidden");
    Check(f[0] == 1.f || lod.CellFade(0) >= 1.f, "cover: the others follow their own cells");

    // Far away: SLOD2 opaque covers both SLOD1 cells and every LOD cell.
    slod.UpdateFades({-1500.f, 100.f, 0.f});
    Check(slod.CellFade(2) == 1.f, "far: SLOD2 opaque");
    slod.Resolve(lod.Cells().size());
    Check(slod.Covered(0) && slod.Covered(1) && slod.DrawnFade(0) == 0.f, "far: SLOD1 cells covered, not drawn");
    Check(slod.CoveredLodCells() == 4, "far: all LOD cells covered");

    // A SLOD2 cell whose mesh is not loaded covers nothing; the SLOD1 cells take over.
    slod.ClearFade(2);
    slod.Resolve(lod.Cells().size());
    Check(!slod.Covered(0) && slod.DrawnFade(0) == 1.f && slod.CoveredLodCells() == 4,
          "not loaded: the SLOD1 cells draw and cover");

    // Beyond the far clip plane nothing draws.
    slod.UpdateFades({-1500.f, 100.f, 0.f}, 1400.f);
    Check(slod.CellFade(0) == 0.f && slod.CellFade(2) == 0.f, "far clip: nothing");

    // Malformed registries are refused.
    {
        sa::WorldSlod bad;
        Check(!bad.Load("3\t0\t0\tm\t-\t0,0,1,1\t0,0,0\t1\t1\t0\t0\t0\t0\n", &error), "level 3 refused");
        Check(!bad.Load("1\t0\t0\t-\t-\t0,0,1,1\t0,0,0\t1\t1\t0\t0\t0\t0\n", &error), "no mesh refused");
        Check(!bad.Load("1\t0\t0\tm\t-\t0,0,0,1\t0,0,0\t1\t1\t0\t0\t0\t0\n", &error), "empty box refused");
        Check(!bad.Load("1\t0\t0\tm\t-\t0,0,1,1\t0,0,0\t1\t1\t0\t0\n", &error), "short row refused");
        const std::string twice = std::string("1\t0\t0\tm\t-\t0,0,1,1\t0,0,0\t1\t1\t0\t0\t0\t0\n") +
            "1\t0\t0\tn\t-\t0,0,1,1\t0,0,0\t1\t1\t0\t0\t0\t0\n";
        Check(!bad.Load(twice, &error), "repeated cell refused");
        Check(bad.Empty(), "a refused registry leaves nothing");
    }

    if (failures == 0) {
        std::printf("world_slod_behavior: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
