#include "PedCombat.h"

#include "FollowCameraMath.h"

#include <bit>
#include <cmath>

// The decision and the melee AI of the ped's fight (PedCombat.h), from the gta_sa.exe 1.0 US
// disassembly. docs/notes/ped-combat.ru.md.
namespace sa {
namespace {

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90) and (int, int) (0x407180).
float RandomFloat(CrtRandom& random, float low, float high) {
    const float roll = static_cast<float>(random.Next()) * 3.0518509e-05f; // 1 / 32767
    return roll * (high - low) + low;
}
std::int32_t RandomInt(CrtRandom& random, std::int32_t low, std::int32_t high) {
    const float roll = static_cast<float>(random.Next()) * 3.0517578e-05f; // 1 / 32768
    return static_cast<std::int32_t>(roll * static_cast<float>(high - low)) + low;
}

// _ftol (0x821B40): truncation to the low 32 bits of the 64-bit integer.
std::int32_t Ftol(float v) {
    if (!(std::fabs(v) < 9223372036854775808.f)) {
        return 0;
    }
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(v)));
}

// CTimer::GetTimeStepInMS truncated: ms_fTimeStep * 0.02 * 1000.
std::uint32_t TimeStepMs(float timeStep) {
    return static_cast<std::uint32_t>(Ftol(timeStep * 0.02f * 1000.0f));
}

PedResponse NotPorted(std::int32_t task) {
    PedResponse out;
    out.kind = PedResponse::Kind::NotPorted;
    out.task = task;
    return out;
}

// CTaskComplexSmartFleeEntity(source, false, DAT_00C18CEC, DAT_0086F674, DAT_0086F678,
// DAT_00C18CF0): the globals ComputeShotFiredResponse reads too (60 m, 1000000 ms, 1000 ms, 1 m).
PedResponse SmartFlee(const PedDamagePersonality& in, std::int32_t task) {
    PedResponse out;
    out.kind = PedResponse::Kind::SmartFleeEntity;
    out.task = task;
    out.source = in.source;
    out.scream = false;
    out.safeDistance = 60.0f;
    out.time = 1000000;
    out.positionCheckPeriod = 1000;
    out.positionChangeTolerance = 1.0f;
    return out;
}

PedResponse Kill(const PedDamagePersonality& in, std::int32_t task) {
    PedResponse out;
    out.kind = PedResponse::Kind::KillPedOnFoot;
    out.task = task;
    out.source = in.source;
    return out;
}

} // namespace

bool IsKillTaskAppropriate(bool pedCreatedByMission, bool pedWeaponMelee, bool sourceWeaponMelee) { // 0x4BC3E0
    if (pedCreatedByMission) {
        return true;
    }
    // Both CWeapon pointers are addresses inside the peds and never null.
    return !(pedWeaponMelee && !sourceWeaponMelee);
}

PedResponse ComputePersonalityResponseToDamage(const PedDamagePersonality& in, CrtRandom& random,
                                               std::int32_t& said) { // 0x4BF9B0
    said = -1;
    const bool appropriate = IsKillTaskAppropriate(in.createdByMission, in.pedWeaponMelee, in.sourceWeaponMelee);
    const bool copWantsPed = in.wantedByPolice && in.sourcePedType == 6;
    switch (in.taskId) {
    case ped_task::KillPedOnFoot: // 0x4BFF..: the kill when it is appropriate
        if (appropriate) {
            return Kill(in, ped_task::KillPedOnFoot);
        }
        if (copWantsPed) {
            return NotPorted(ped_task::FleeAnyMeans); // CTaskComplexFleeAnyMeans
        }
        if (!in.inVehicle || !in.hasVehicle || !in.vehicleDriver) {
            return SmartFlee(in, ped_task::SmartFleeEntity);
        }
        return NotPorted(ped_task::CarFleeScene); // 0x4B8920: the driver flees in the vehicle
    case ped_task::KillPedOnFootStealth:
        return NotPorted(ped_task::KillPedOnFootStealth);
    case ped_task::KillCriminal: // 0x451
        if (in.sourceIsPlayer) {
            return {};
        }
        return appropriate ? NotPorted(ped_task::KillCriminal) : SmartFlee(in, ped_task::SmartFleeEntity);
    case ped_task::FleeAnyMeans: // 0x39F
        said = 0xB2;
        return NotPorted(ped_task::FleeAnyMeans);
    case ped_task::KillPedOnFootOrCar: // 0x2D9
        if (in.inVehicle && in.hasVehicle) {
            return NotPorted(ped_task::KillPedOnFootOrCar); // 0x4B8A00, the vehicle's attack
        }
        return Kill(in, ped_task::KillPedOnFoot);
    case ped_task::FleeEntity: // 0x38D
        said = 0xB2;
        return NotPorted(in.wantedByPolice ? ped_task::FleeAnyMeans : ped_task::FleeEntity);
    case ped_task::SmartFleeEntity: // 0x38F
        said = 0xB2;
        if (copWantsPed) {
            return NotPorted(ped_task::FleeAnyMeans);
        }
        return SmartFlee(in, ped_task::SmartFleeEntity);
    case ped_task::CarFleeScene: // 0x2D6: m_pVehicle is read, not bInVehicle
        if (in.hasVehicle && in.vehicleDriver) {
            return NotPorted(ped_task::CarFleeScene);
        }
        if (copWantsPed) {
            return NotPorted(ped_task::FleeAnyMeans);
        }
        return SmartFlee(in, ped_task::SmartFleeEntity);
    case ped_task::ComplexUseAttractor:
    case ped_task::ComplexUseAttractorRun:
    case ped_task::ComplexUseAttractorSprint:
        return NotPorted(in.taskId);
    case ped_task::Duck: // 0x19F: CTaskSimpleDuck(0, GetRandomNumberInRange(2000, 5000))
        if (in.hasDuckTask) {
            return {};
        }
        RandomInt(random, 2000, 5000);
        return NotPorted(ped_task::Duck);
    case ped_task::DuckForever: // 0x1AB
        return NotPorted(ped_task::DuckForever);
    case ped_task::Unknown513: // 0x201: the task built at 0x492E20
        return NotPorted(ped_task::Unknown513);
    default: // 200, 251 and every other task: no response
        return {};
    }
}

PedResponse ComputePedThreatResponse(const PedDamagePersonality& in) { // 0x4C19A0
    if (!in.source) {
        return {};
    }
    const bool copWantsPed = in.wantedByPolice && in.sourcePedType == 6;
    const auto appropriate = [&] {
        return IsKillTaskAppropriate(in.createdByMission, in.pedWeaponMelee, in.sourceWeaponMelee);
    };
    // The answer when the kill is not appropriate (1000 at 0x4C1D71, 1023 at 0x4C1E7A).
    const auto fleeInstead = [&] {
        if (copWantsPed) {
            return NotPorted(ped_task::FleeAnyMeans); // CTaskComplexFleeAnyMeans
        }
        if (!in.inVehicle || !in.hasVehicle || !in.vehicleDriver) {
            return SmartFlee(in, ped_task::SmartFleeEntity);
        }
        return NotPorted(ped_task::CarFleeScene); // 0x4B8920
    };
    switch (in.taskId) {
    case ped_task::KillPedOnFoot: // 1000: CTaskComplexKillPedOnFoot(src, -1, 0, 0, 0, 1)
        return appropriate() ? Kill(in, ped_task::KillPedOnFoot) : fleeInstead();
    case 1023: // CTaskComplexKillPedOnFoot(src, 10000, ...): its time limit is not ported
        return appropriate() ? NotPorted(1023) : fleeInstead();
    case 1024: // bStayInSamePlace, then the kill
    case 1029: // bKindaStayInSamePlace, then the kill
        if (appropriate()) {
            return NotPorted(in.taskId);
        }
        return copWantsPed ? NotPorted(ped_task::FleeAnyMeans) : SmartFlee(in, ped_task::SmartFleeEntity);
    case ped_task::SmartFleeEntity: // 0x38F (CEventAcquaintancePedDislike also sets the task's +0x30)
        return copWantsPed ? NotPorted(ped_task::FleeAnyMeans) : SmartFlee(in, ped_task::SmartFleeEntity);
    case ped_task::FleeAnyMeans: // 0x39F
    case ped_task::FleeEntity:   // 0x38D: CTaskComplexFleeEntity
    case 940:                    // CTaskComplexSmartFleeEntity with its +0x30 = 4
    case 933:                    // CTaskComplexSeekEntityAiming(src, 10, 5)
    case 1020:                   // CTaskSimpleGunControl
    case 1022:                   // CTaskSimpleGangDriveBy (a passenger of a driving vehicle)
    case ped_task::KillPedOnFootStealth:
    case 1030:                   // the kill, then CTaskComplexCarDriveWander
    case ped_task::Sequence:
    case ped_task::ComplexUseAttractor:
    case ped_task::ComplexUseAttractorRun:
    case ped_task::ComplexUseAttractorSprint:
    case ped_task::Duck:
    case ped_task::DuckForever:
    case 704:                    // CTaskComplexLeaveCar of a ped in a vehicle
        return NotPorted(in.taskId);
    case ped_task::KillCriminal: // 0x451
        return in.sourceIsPlayer ? PedResponse{} : NotPorted(ped_task::KillCriminal);
    case ped_task::Cower: { // 0x19C: CTaskSimpleCower
        PedResponse out;
        out.kind = PedResponse::Kind::Cower;
        out.task = ped_task::Cower;
        out.source = in.source;
        return out;
    }
    case ped_task::HandsUp: { // 0x19D: CTaskSimpleHandsUp(5000)
        PedResponse out;
        out.kind = PedResponse::Kind::HandsUp;
        out.task = ped_task::HandsUp;
        out.source = in.source;
        out.time = 5000;
        return out;
    }
    default: // 200 and every other task: no response
        return {};
    }
}

std::int32_t WeaponAtStartOfFight(bool createdByMission, std::int32_t activeWeapon, std::int32_t pedType,
                                  std::uint16_t randomSeed, bool hasDelayedWeapon) { // 0x5E8AB0
    if (createdByMission || activeWeapon != 0) {
        return 0;
    }
    const std::uint16_t roll = randomSeed & 0x3FF;
    if (pedType >= 7 && pedType <= 16) {
        return roll < 400 && !hasDelayedWeapon ? 22 : 0;
    }
    if (pedType == 17 || pedType == 20 || pedType == 22) {
        // GiveDelayedWeapon sets m_nDelayedWeapon, so the pistol after the knife is not given.
        if (roll < 200 && !hasDelayedWeapon) {
            return 4;
        }
        return roll < 400 && !hasDelayedWeapon ? 22 : 0;
    }
    return 0;
}

std::int16_t FightingControlMoveCommand(const Vector3& pedPosition, float pedCurrentRotation,
                                        const FightControlTarget& target, float attackRange,
                                        std::uint32_t& attackTimer, float timeStep, CrtRandom& random,
                                        const StepRate& stepRate) { // 0x624B50
    if (!target.exists) {
        return -1;
    }
    const float dx = target.position.x - pedPosition.x;
    const float dy = target.position.y - pedPosition.y;
    const float dz = target.position.z - pedPosition.z;
    const float distance = std::sqrt((dz * dz + dx * dx) + dy * dy);
    // fpatan keeps the extended result; the fsub of the rotation rounds to single precision.
    float angle = static_cast<float>(follow_camera::Atan2(-dx, dy) - static_cast<double>(pedCurrentRotation));
    if (angle > 3.1415927f) {
        angle -= 6.2831855f;
    } else if (angle < -3.1415927f) {
        angle += 6.2831855f;
    }
    if (std::fabs(angle) > 0.2617994f) {
        attackTimer += stepRate.FrameMs(TimeStepMs(timeStep)); // sim-rate: the step's share
        return 0;
    }
    if (target.type == 3) {
        const bool roll16 = (random.Next() & 0xF) == 0;
        const float gap = distance - attackRange;
        if (gap > 0.1f) {
            return 3;
        }
        if (!(gap <= -0.1f)) {
            return roll16 ? 7 : -1;
        }
        if (distance < 0.8f) {
            return roll16 ? 9 : -1;
        }
        if ((random.Next() & 0x3F) == 0) {
            return 8;
        }
        if ((random.Next() & 0x3F) == 0) {
            return 10;
        }
        return -1;
    }
    if (target.type == 2) {
        // The vehicle branch (ComputeEntityBoundingBoxPlanes, ComputeEntityHitSide) is not
        // ported: the AI's fights are against peds.
        return -1;
    }
    return distance - attackRange > 0.3f ? 3 : -1;
}

std::int8_t FightingControlCommand(FightingControlState& s, const FightingControlInputs& in,
                                   CrtRandom& random) { // 0x62A0A0 after GiveWeaponAtStartOfFight
    float rate = static_cast<float>(in.shootingRate);
    if (!in.createdByMission && !in.isCop && in.shootingRate == 40) {
        rate = static_cast<float>(in.statFlags); // CPedStats +0x30, read as the rate
    }
    std::int8_t command = 0;
    if (in.fightJustCreated) {
        s.attackTimer = 0; // the new CTaskSimpleFight(target, 0, 60000) went into the slot
    } else if (in.now < s.attackTimer) {
        bool block = false;
        if (in.target.exists && in.target.type == 3 && s.blockTimer == 0) {
            const float roll = RandomFloat(random, 0.0f, 100.0f);
            block = (2.0f * rate) * 0.025f > roll;
        }
        if (block) {
            s.blockTimer = static_cast<std::uint32_t>(RandomInt(random, 500, 2000));
            command = fight_command::Block;
        } else if (s.blockTimer != 0) {
            const std::uint32_t step = in.rate.FrameMs(TimeStepMs(in.timeStep)); // sim-rate: the step's share
            s.blockTimer = s.blockTimer > step ? s.blockTimer - step : 0;
            command = fight_command::Block;
        }
    } else {
        s.attackTimer = 0;
        command = fight_command::Attack;
        if (in.fightingStyle != 4 && in.activeWeapon == 0) {
            command = fight_command::AttackStyle;
        }
    }
    s.attackRange = in.fightRange;
    if (s.attackTimer == 0) {
        // 0x62A2DC: (rand() / 32767 + 0.25) / (rate * m * 0.025 * 0.7 + 0.3) * 2000 ms from now.
        const float roll = static_cast<float>(random.Next()) * 3.0518509e-05f + 0.25f;
        const float pace = rate * s.rateMultiplier * 0.025f * 0.7f + 0.3f;
        const float delay = roll / pace * 2000.0f;
        s.attackTimer = static_cast<std::uint32_t>(Ftol(delay)) + in.now;
    }
    if (in.comboSet <= 1) {
        const std::int16_t move = FightingControlMoveCommand(in.pedPosition, in.pedCurrentRotation, in.target,
                                                             s.attackRange, s.attackTimer, in.timeStep, random, in.rate);
        if (move > -1) {
            command = static_cast<std::int8_t>(move);
        }
    }
    return command;
}

}
