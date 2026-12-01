// CCopPed set-up, CStreaming::GetDefaultCopModel, CPed::CanBeArrested and the arrest tasks
// (CopPed.h): headless behaviour checks against the values read in gta_sa.exe 1.0 US.
#include "CopPed.h"
#include "Weather.h"

#include <iostream>

using namespace sa::cop;

int main()
{
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "cop_ped_behavior: " << what << '\n';
            ++failures;
        }
    };
    CopPedSetup c = CopPedForType(0, 280);
    expect(c.model == 280 && c.weapon == 3 && c.delayedWeapon == 22 && c.currentWeapon == -1 && c.armour == 0.0f &&
           c.shootingRange == 30 && c.accuracy == 60, "city cop");
    expect(CopPedForType(1, 280).model == 284 && CopPedForType(7, 280).model == 283, "bike cop and country sheriff");
    c = CopPedForType(3, 280);
    expect(c.model == 285 && c.currentWeapon == 28 && c.armour == 50.0f && c.shootingRange == 70 && c.accuracy == 68, "SWAT");
    c = CopPedForType(4, 280);
    expect(c.model == 286 && c.currentWeapon == 29 && c.armour == 100.0f && c.accuracy == 76, "FBI");
    c = CopPedForType(5, 280);
    expect(c.model == 287 && c.currentWeapon == 31 && c.shootingRange == 80 && c.accuracy == 84, "army");
    expect(CopPedForType(6, 280).model == 6 && CopPedForType(300, 280).model == 300, "a model index as it is");
    auto only = [](std::int32_t model) { return [model](std::int32_t m) { return m == model; }; };
    expect(GetDefaultCopModel(1, only(280)) == 280, "the level's cop");
    expect(GetDefaultCopModel(1, only(282)) == 282, "another level's cop");
    expect(GetDefaultCopModel(4, only(284)) == 284 && GetDefaultCopModel(1, only(284)) == -1, "the bike cop only for level 4");
    expect(CanBeArrested(1) && !CanBeArrested(0x36) && !CanBeArrested(0x3F) && !CanBeArrested(0x3B) && !CanBeArrested(0x3D),
           "CanBeArrested");
    ArrestTarget t;
    expect(CreateArrestFirstSubTask(t, false, false, false).taskType == 1000, "on foot");
    t.inVehicle = true;
    expect(CreateArrestFirstSubTask(t, false, false, false).taskType == 722, "in a car");
    t.vehicleUpsideDownOrOnSide = true;
    expect(CreateArrestFirstSubTask(t, false, false, false).taskType == 1003, "car upside down");
    t.vehicleIsBikeOrQuad = true;
    expect(CreateArrestFirstSubTask(t, false, false, false).taskType == 703, "on a bike");
    t = {};
    t.inVehicle = t.vehicleIsBoat = true;
    const ArrestFirstSubTask b = CreateArrestFirstSubTask(t, true, false, false);
    expect(b.taskType == 1003 && b.givePistol && b.selectWeapon == 22, "boat: pistol");
    expect(CreateArrestFirstSubTask(t, true, true, false).selectWeapon == 25, "boat: shotgun");
    ArrestPedTask task;
    ArrestPedStep s = ProcessArrestPed(task, true, true, true, true, true);
    expect(s.startAnim && s.givePistol && s.setTargetArrested && s.setArrestingOfficer && s.setCopArrestState &&
           s.targetSaysArrested, "the arrest anim starts");
    s = ProcessArrestPed(task, false, true, true, true, true);
    expect(!s.startAnim && s.faceTarget, "the cop faces the target");
    FinishAnimArrestPed(task);
    s = ProcessArrestPed(task, false, true, true, true, true);
    expect(!s.faceTarget && !s.startAnim, "finished");
    {
        // CStreaming::StreamCopModels: the bike toggles while wanted below 3 outside the country.
        sa::CrtRandom random;
        CopModelStreamingState st;
        CopModelStreamingInputs in;
        auto none = [](std::int32_t) { return false; };
        CopModelRequest q = StreamCopModels(st, in, random, none);
        expect(q.request && q.index == 1 && q.pedModel == 280 && q.carModel == 596 && !st.copBikeLoaded, "no player: LS cop");
        in.currArea = 3;
        expect(!StreamCopModels(st, in, random, none).request, "interior: nothing");
        in.currArea = 0; in.hasWanted = true; in.timeInMs = 100;
        q = StreamCopModels(st, in, random, none);
        expect(st.copBikeLoaded && q.index == 4 && q.carModel == 523 && q.pedModel == 284, "first toggle: the bike");
        expect(st.nextCopBikeToggle >= 30100 && st.nextCopBikeToggle <= 50100, "next toggle in 30..50 s");
        in.timeInMs = st.nextCopBikeToggle;
        expect(StreamCopModels(st, in, random, none).index == 4, "not before the time has passed");
        in.timeInMs += 1;
        expect(StreamCopModels(st, in, random, none).index == 1 && !st.copBikeLoaded, "toggled back");
        in.wantedLevel = 3; st.copBikeLoaded = true;
        expect(StreamCopModels(st, in, random, none).index == 1 && !st.copBikeLoaded, "wanted 3: no bike");
        in.wantedLevel = 0; in.level = 0; st.nextCopBikeToggle = 0;
        expect(StreamCopModels(st, in, random, none).carModel == 599 && !st.copBikeLoaded, "country: ranger, no bike");
        in.level = 2; in.disableCopBikes = true;
        q = StreamCopModels(st, in, random, [](std::int32_t m) { return m == 281 || m == 597; });
        expect(q.carModel == 597 && q.othersDeletable, "SF loaded: others deletable");
    }
    std::cout << "cop_ped_behavior: " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
