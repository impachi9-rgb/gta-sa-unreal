// CCopPed and the arrest tasks of gta_sa.exe 1.0 US, read from the executable (addresses below);
// gta-reversed (CopPed.cpp, TaskSimpleArrestPed.cpp, TaskComplexArrestPed.cpp) is a name map only.
#include "CopPed.h"
#include "Weather.h"
#include "WeatherFx.h"

namespace sa::cop {

// 0x5DDC60
CopPedSetup CopPedForType(std::uint32_t copTypeOrModel, std::int32_t defaultCopModel)
{
    CopPedSetup s;
    auto special = [&s](std::int32_t model, std::int32_t gun, float armour, std::uint8_t range, std::uint8_t accuracy) {
        s.model = model;
        s.delayedWeapon = gun;
        s.currentWeapon = gun;
        s.armour = armour;
        s.setArmour = true;
        s.shootingRange = range;
        s.accuracy = accuracy;
    };
    switch (copTypeOrModel) {
    case 2: case 3:  // SWAT: micro Uzi, armour 50
        special(285, weapon::kMicroUzi, 50.0f, 70, 68);
        return s;
    case 4:          // FBI: MP5, armour 100
        special(286, weapon::kMp5, 100.0f, 60, 76);
        return s;
    case 5:          // army: M4, armour 100
        special(287, weapon::kM4, 100.0f, 80, 84);
        return s;
    case 0: s.model = defaultCopModel; break;  // CStreaming::GetDefaultCopModel
    case 1: s.model = 284; break;              // LAPDM1, the bike cop
    case 7: s.model = 283; break;              // CSHER
    default: s.model = static_cast<std::int32_t>(copTypeOrModel); break;
    }
    // 0x5DDCB5: a nightstick in hand, a pistol for later, no armour.
    s.weapon = weapon::kNightstick;
    s.delayedWeapon = weapon::kPistol;
    s.armour = 0.0f;
    s.setArmour = true;
    s.shootingRange = 30;
    s.accuracy = 60;
    return s;
}

// 0x156C9E0
std::int32_t GetDefaultCopModel(std::uint32_t currentLevel, const std::function<bool(std::int32_t)>& loaded)
{
    // The exe indexes the five-entry table with the level unchecked; the port takes levels 0..4.
    if (currentLevel < 5 && loaded(kDefaultCopModels[currentLevel]))
        return kDefaultCopModels[currentLevel];
    for (int i = 0; i < 4; ++i)
        if (loaded(kDefaultCopModels[i]))
            return kDefaultCopModels[i];
    return -1;
}

// 0x613A00 (switch on the vehicle's model).
std::int32_t CopTypeForVehicleModelOrNone(std::int32_t model)
{
    switch (model) {
    case 427: return 2;                                  // Enforcer: COP_TYPE_SWAT1
    case 430: case 497: case 596: case 597: case 598: case 599: return 0;  // CITYCOP
    case 432: case 433: return 5;                        // Rhino, Barracks: ARMY
    case 490: return 4;                                  // FBI Rancher: FBI
    case 523: return 1;                                  // police bike: LAPDM1
    default: return -1;
    }
}

// 0x5DF060
bool CanBeArrested(std::int32_t pedState)
{
    return pedState != 0x36 && pedState != 0x37 && pedState != 0x3F && pedState != 0x3B && pedState != 0x3D;
}

// 0x6907A0
ArrestFirstSubTask CreateArrestFirstSubTask(const ArrestTarget& target, bool copHoldsMelee, bool copHasShotgun,
                                            bool copHasPistol)
{
    ArrestFirstSubTask out;
    if (!target.exists)
        return out;
    if (!target.inVehicle) {
        out.taskType = 1000;
        return out;
    }
    if (target.vehicleIsBikeOrQuad) {
        out.taskType = 703;
        return out;
    }
    if (target.vehicleIsBoat) {
        if (copHoldsMelee) {
            if (copHasShotgun) {
                out.selectWeapon = weapon::kShotgun;
            } else {
                out.givePistol = !copHasPistol;
                out.selectWeapon = weapon::kPistol;
            }
        }
        out.taskType = 1003;
        return out;
    }
    out.taskType = target.vehicleUpsideDownOrOnSide ? 1003 : 722;
    return out;
}

// 0x68B8A0, StartAnim 0x68B7E0.
ArrestPedStep ProcessArrestPed(ArrestPedTask& task, bool copHoldsMelee, bool copIsCop, bool targetIsPlayer,
                               bool targetCanSetPedState, bool officerSlotEmpty)
{
    ArrestPedStep step;
    // 0x68B97C: ProcessPed returns false on every path; the parent (CTaskComplexArrestPed) reads
    // the finished flag.
    if (task.finished)
        return step;
    if (!task.animStarted) {
        step.givePistol = copHoldsMelee;
        step.startAnim = true;
        task.animStarted = true;
        step.targetSaysArrested = targetIsPlayer;
        step.setTargetArrested = targetCanSetPedState;
        step.setArrestingOfficer = copIsCop && targetIsPlayer && officerSlotEmpty;
        step.setCopArrestState = true;
        return step;
    }
    step.faceTarget = true;
    return step;
}

// 0x40A150 -> 0x156C100
CopModelRequest StreamCopModels(CopModelStreamingState& state, const CopModelStreamingInputs& in, CrtRandom& random,
                                const std::function<bool(std::int32_t)>& loaded)
{
    CopModelRequest r;
    if (in.currArea != 0) return r;  // 0x156C100: currArea != 0 returns
    std::uint32_t level = in.level;
    if (in.hasWanted && in.wantedLevel < 3 && level != 0 && !in.disableCopBikes) {
        if (state.nextCopBikeToggle < in.timeInMs) {
            state.copBikeLoaded = !state.copBikeLoaded;
            state.nextCopBikeToggle = in.timeInMs + static_cast<std::uint32_t>(weatherfx::RandomInt(random, 30000, 50000));
        }
        if (state.copBikeLoaded) level = 4;
    } else {
        state.copBikeLoaded = false;  // 0x156C1F1
    }
    if (level > 4) level = 4;  // the exe indexes the tables unchecked; levels are 0..3
    r.request = true;
    r.index = level;
    r.pedModel = kDefaultCopModels[level];
    r.carModel = kDefaultCopCarModels[level];
    r.othersDeletable = loaded(r.pedModel) && loaded(r.carModel);
    return r;
}

}  // namespace sa::cop
