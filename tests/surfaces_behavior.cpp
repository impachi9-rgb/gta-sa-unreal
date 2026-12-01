#include "SurfaceInfos.h"
#include "Collision.h"

#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <vector>

namespace {

int failures{};
void Check(bool ok, const char* message) {
    if (!ok && failures++ < 20) { std::cerr << message << '\n'; }
}
std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary);
    Check(file.good(),"input opens");
    return {std::istreambuf_iterator<char>(file),{}};
}
std::string Record(std::string_view name, int value = 1, int seeThrough = -999) {
    std::ostringstream line;
    line << name << " SAND 1.29 -0.29 SANDY SPARKS";
    for (unsigned i = 0; i < 29; ++i) {
        const auto flag = i == 1 && seeThrough != -999 ? seeThrough : i == 12 ? 7 : i == 13 ? 6 : value;
        line << ' ' << flag;
    }
    return line.str()+" WOOD";
}

void Behavior() {
    sa::SurfaceInfos s;
    Check(s.LoadSurfaceInfos(Record("TARMAC")),"synthetic surface loads");
    Check(s.GetAdhesionGroup(1) == sa::AdhesionGroup::Sand && s.GetSkidmarkType(1) == 2
        && s.GetFrictionEffect(1) == 1 && s.GetBulletFx(1) == 3,"categorical columns");
    Check(s.Surfaces()[1].tyreGrip == 12 && s.Surfaces()[1].wetGrip == -29,"signed grip bytes truncate");
    Check(s.GetRoughness(1) == 3 && s.GetFlammability(1) == 2,"two-bit fields truncate");
    Check(s.IsSeeThrough(1) && s.IsShootThrough(1) && s.CanClimb(1),"flags span two words");
    Check(s.LoadSurfaceInfos(Record("TARMAC",2)) && !s.IsSeeThrough(1) && !s.CanClimb(1),
        "exe copies low bit instead of converting integers to bool");
    Check(s.LoadSurfaceInfos(Record("not_a_surface")) && s.IsWater(0),"unknown names alias default");
    Check(s.GetSurfaceIdFromName("tarmac") == 0 && s.GetSurfaceIdFromName("RAILTRACK") == 178,
        "surface name mapping is case sensitive");
    Check(s.LoadSurfaceInfos(Record("TARMAC",-1)),"negative bit columns load");
    const auto filters = s.MakeCollisionFilters();
    Check(filters.seeThrough[1] && filters.shootThrough[1] && !filters.seeThrough[255],
        "all 256 collision-filter entries are initialized");
    Check(s.LoadSurfaceAudioInfos("TARMAC 1 2 3 4 5 6 7 8 9\n")
        && s.IsAudioConcrete(1) && !s.IsAudioGrass(1) && s.IsAudioTile(1),"audio bits use low bit");
    Check(s.IsAudioGravelConcreteOrTile(1),"combined audio getter");
    Check(s.LoadAdhesiveLimits("Rubber 2\nHard -4 3\nRoad 4 5 6\nLoose 1 2 3 4\nSand 1 2 3 4 5\nWet 1 2 3 4 5 6\n"),
        "lower triangle loads");
    Check(s.AdhesiveLimits()[1][0] == 0 && s.AdhesiveLimits()[0][2] == 4,"minus token means zero, upper half mirrors");
    Check(s.GetAdhesiveLimit(1,1) == 5,"adhesion groups select pair limit");
    const auto old = s.Surfaces()[1].flags1;
    Check(!s.LoadSurfaceInfos(Record("TARMAC",0)+"\nBAD RECORD") && s.Surfaces()[1].flags1 == old,
        "malformed loads roll back");
    Check(!s.LoadAdhesiveLimits("x 1\ny") && s.AdhesiveLimits()[0][0] == 2,"adhesion rollback");
    Check(!s.LoadSurfaceAudioInfos("TARMAC 1") && s.IsAudioConcrete(1),"audio rollback");
    Check(s.GetTyreGrip(1) == 12*.1f && s.GetWetMultiplier(1,.5f) == ((-29*.01f)*.5f)+1.f,
        "grip getters preserve float order and explicit wet roads");
    Check(s.LoadSurfaceInfos(Record("GRAVEL",0,1)),"surface with independent collision flags loads");
    const auto separate = s.MakeCollisionFilters();
    Check(separate.seeThrough[6] && !separate.shootThrough[6],"collision filter bits remain independent");
}

std::vector<unsigned> Getters(const sa::SurfaceInfos& s, unsigned i) {
    return {static_cast<unsigned>(s.GetAdhesionGroup(i)),s.GetSkidmarkType(i),s.GetFrictionEffect(i),s.GetBulletFx(i),
        s.IsSoftLanding(i),s.IsSeeThrough(i),s.IsShootThrough(i),s.IsSand(i),s.IsWater(i),s.IsShallowWater(i),
        s.IsBeach(i),s.IsSteepSlope(i),s.IsGlass(i),s.IsStairs(i),s.IsSkateable(i),s.IsPavement(i),
        s.GetRoughness(i),s.GetFlammability(i),s.CreatesSparks(i),s.CantSprintOn(i),s.LeavesFootsteps(i),
        s.ProducesFootDust(i),s.MakesCarDirty(i),s.MakesCarClean(i),s.CreatesWheelGrass(i),s.CreatesWheelGravel(i),
        s.CreatesWheelMud(i),s.CreatesWheelDust(i),s.CreatesWheelSand(i),s.CreatesWheelSpray(i),s.CreatesPlants(i),
        s.CreatesObjects(i),s.CanClimb(i),s.IsAudioConcrete(i),s.IsAudioGrass(i),s.IsAudioSand(i),s.IsAudioGravel(i),
        s.IsAudioWood(i),s.IsAudioWater(i),s.IsAudioMetal(i),s.IsAudioLongGrass(i),s.IsAudioTile(i)};
}

void Comparison(const char* fixture, const char* data) {
    sa::SurfaceInfos surfaces;
    const auto root = std::filesystem::path(data);
    Check(surfaces.LoadAdhesiveLimits(Read(root/"surface.dat")),"local adhesion table loads");
    Check(surfaces.LoadSurfaceInfos(Read(root/"surfinfo.dat")),"local surface table loads");
    Check(surfaces.LoadSurfaceAudioInfos(Read(root/"surfaud.dat")),"local audio table loads");
    std::ifstream input(fixture);
    char kind{};
    unsigned operations{};
    bool parsed = true;
    while (input >> kind) {
        ++operations;
        if (kind == 'N') {
            std::string name; unsigned id{}; input >> name >> id;
            Check(surfaces.GetSurfaceIdFromName(name) == id,"exe surface name mapping");
            continue;
        }
        if (kind == 'L') {
            std::string line; std::getline(input,line);
            Check(surfaces.LoadSurfaceInfos(line),"exe synthetic surface record loads");
            continue;
        }
        unsigned i{}; input >> i;
        if (kind == 'S') {
            int tyre{},wet{}; unsigned a{},b{}; input >> tyre >> wet >> a >> b;
            const auto& s = surfaces.Surfaces().at(i);
            Check(s.tyreGrip == tyre && s.wetGrip == wet && s.flags1 == a && s.flags2 == b,"exe surface fields");
        } else if (kind == 'T' || kind == 'A') {
            unsigned j{},expected{}; input >> j >> expected;
            const float actual = kind == 'T' ? surfaces.AdhesiveLimits().at(i).at(j) : surfaces.GetAdhesiveLimit(i,j);
            Check(std::bit_cast<unsigned>(actual) == expected,"exe adhesive limit");
        } else if (kind == 'Q') {
            unsigned wet{},tyre{},multiplier{}; input >> wet >> tyre >> multiplier;
            Check(std::bit_cast<unsigned>(surfaces.GetTyreGrip(i)) == tyre,"exe tyre grip");
            Check(std::bit_cast<unsigned>(surfaces.GetWetMultiplier(i,std::bit_cast<float>(wet))) == multiplier,
                "exe wet multiplier");
            for (auto actual : Getters(surfaces,i)) {
                unsigned expected{}; input >> expected; Check(actual == expected,"exe surface getter");
            }
        } else { Check(false,"unknown oracle operation"); }
        if (input.fail()) { parsed = false; break; }
    }
    Check(parsed && input.eof() && operations > 3000,"surface oracle fully consumed");
    std::cout << operations << " executable surface operations.\n";
}

}

int main(int argc, char** argv) {
    if (argc == 3) { Comparison(argv[1],argv[2]); } else { Behavior(); }
    return failures ? 1 : 0;
}
