// A ped in water from the gta_sa.exe 1.0 US disassembly: CPed::ProcessBuoyancy (0x5E1FA0) with the
// ped branch of cBuoyancy::ProcessBuoyancy (0x6C3EF0, PreCalcSetup 0x6C2B90, CalcBuoyancyForce
// 0x6C2750), the breath of CPlayerPed (HandlePlayerBreath 0x60A8D0 and the refill of
// CPlayerPed::ProcessControl) and CStats::GetFatAndMuscleModifier for the lungs and health.
#include "PedPhysicsInternal.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr std::uint32_t kTouchingWater = 0x8000000;        // physicalFlags bTouchingWater
constexpr std::uint32_t kIsDrowning = 0x80000;             // m_nSecondPedFlags bIsDrowning
constexpr std::uint32_t kDrownsInWater = 0x100000;         // m_nSecondPedFlags bDrownsInWater

// CPhysical::ApplyMoveForce (0x5429F0).
void ApplyMoveForce(PedPhysicsState& ped, Vector3 force) {
    if ((ped.physicalFlags & (PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass)) != 0) {
        return;
    }
    if ((ped.physicalFlags & PedPhysicalFlag::kDisableZ) != 0) {
        force.z = 0.0f;
    }
    const float inverse = 1.0f / ped.mass;
    ped.moveSpeed = {ped.moveSpeed.x + force.x * inverse, ped.moveSpeed.y + force.y * inverse,
                     ped.moveSpeed.z + force.z * inverse};
}

}

float AirInLungModifier(std::int32_t lungCapacity, float stamina) {
    // 0x559DE4: (fild STAT_AIR_IN_LUNG + STAT_STAMINA) * 0.0005 * 3000 + 1000, each at PC 24.
    float v = static_cast<float>(lungCapacity) + stamina;
    v = v * std::bit_cast<float>(0x3A03126Fu); // 0.0005
    v = v * 3000.0f;
    return v + 1000.0f;
}

float MaxHealthModifier(float maxHealthStat) {
    // 0x559E05: STAT_MAX_HEALTH * 0.001 * 176.
    float v = maxHealthStat * std::bit_cast<float>(0x3A83126Fu); // 0.001
    return v * 176.0f;
}

void HandlePlayerBreath(PedPhysicsState& ped, PedPhysicsWorld& world, float timeStep, bool decrease,
                        float multiplier, float airInLung, bool infiniteOxygen) {
    if (!decrease || infiniteOxygen) {
        if (airInLung > ped.breath) {
            const float amount = timeStep * multiplier;
            ped.breath = amount + amount + ped.breath;
        }
    } else {
        const float amount = timeStep * multiplier;
        if (ped.breath > 0.0f && (ped.pedFlags[1] & kDrownsInWater) != 0) {
            float left = ped.breath - amount;
            if (0.0f > left) {
                left = 0.0f;
            }
            ped.breath = left;
        } else {
            // CWeapon::GenerateDamageEvent(this, this, WEAPON_DROWNING, _ftol(amount * 3), TORSO, 0).
            // Sim-rate: the 30 FPS frame's truncated damage, once per such frame (HighFpsFixes
            // drowningDamage; truncating a step's share would round it away).
            if (!world.stepRate.scaled) {
                world.drowningDamage.push_back(static_cast<std::int32_t>(static_cast<std::int64_t>(amount * 3.0f)));
            } else if (world.stepRate.frameTick) {
                const float frameAmount = amount / world.stepRate.frames;
                world.drowningDamage.push_back(static_cast<std::int32_t>(static_cast<std::int64_t>(frameAmount * 3.0f)));
            }
        }
    }
    ped.requireHandleBreath = false; // CPlayerPedData +0x34 &= ~0x80
}

void ResetPlayerBreath(PedPhysicsState& ped, float airInLung) {
    ped.breath = airInLung;
    ped.requireHandleBreath = false; // CPlayerPedData +0x34 &= ~0x80
}

void RefillPlayerBreath(PedPhysicsState& ped, float timeStep, float airInLung) {
    if (ped.requireHandleBreath && airInLung > ped.breath) {
        ped.breath = timeStep + timeStep + ped.breath;
    }
    ped.requireHandleBreath = true;
}

namespace pedphys {

void ProcessBuoyancy(Context& c, const PedPhysicsFrameInput& input) {
    PedPhysicsState& ped = c.ped;
    PedPhysicsWorld& w = c.world;
    if ((ped.pedFlags[0] & PedFlag::kInVehicle) != 0 || !w.water) {
        return;
    }
    const float ts = c.timeStep();
    const float factor = ped.pedState == 0x37 || ped.pedState == 0x36 ? 1.8f : 1.1f;
    const float buoyancy = factor * ped.mass * 0.008f;
    // cBuoyancy::ProcessBuoyancy: the water under the ped, its immersion and the force.
    const Vector3& p = ped.matrix.position;
    const auto notInWater = [&] {
        ped.physicalFlags &= ~kTouchingWater;
        if (ped.swimming) {
            ped.swimStopTime = 1000.0f;
        }
    };
    float level = 0.0f;
    if (!w.water->GetWaterLevel(p, level, (ped.physicalFlags & kTouchingWater) != 0, w.waterWaves)) {
        notInWater();
        return;
    }
    level = level + 0.0f; // m_fWaterLevel += m_fUnkn2 (0 for peds)
    w.buoyancyWaterLevel = level;
    float immersion = (level - p.z - -1.0f) * std::bit_cast<float>(0x3F06BCA2u); // 1 / 1.9
    bool inWater = true;
    if (immersion > 1.0f) {
        immersion = 1.0f;
    } else if (immersion < 0.0f) {
        immersion = 0.0f;
        inWater = false;
    }
    // Splash particles at a partial immersion are the host's. CalcBuoyancyForce fails out of the
    // water, and so does ProcessBuoyancy.
    if (!inWater) {
        notInWater();
        return;
    }
    const float current = immersion * buoyancy * ts;
    Vector3 force{0.0f, 0.0f, current};
    const float moveForce = ped.mass * ped.moveSpeed.z;
    if (!w.stepRate.scaled) {
        if (moveForce > current * 4.0f) {
            force.z = std::max(0.0f, current - moveForce);
        }
    } else {
        // Sim-rate: a momentum against four frames' impulse, in 30 FPS frame units; the impulse
        // that is left is taken back to this step (HighFpsFixes waterBuoyancy).
        const float frameCurrent = current / w.stepRate.frames;
        if (moveForce > frameCurrent * 4.0f) {
            force.z = std::max(0.0f, frameCurrent - moveForce) * w.stepRate.frames;
        }
    }
    // A boat under the ped (m_pContactEntity, or 3 m down for the player) keeps it dry: no boats yet.
    if ((ped.physicalFlags & kTouchingWater) == 0 && ped.moveSpeed.z < -0.01f) {
        w.waterSplash = true; // g_fx.TriggerWaterSplash and the splash sound (the host's)
    }
    ped.physicalFlags |= kTouchingWater | PedPhysicalFlag::kSubmergedInWater;
    ApplyMoveForce(ped, force);
    const bool deep = ts * 0.008f < force.z / ped.mass || p.z + 0.6f < w.buoyancyWaterLevel;
    if (!deep) {
        if (ped.IsStanding() && ped.swimming) {
            ped.swimStopTime = ped.swimStopTime + ts;
            return;
        }
        if (IsPlayer(ped) && input.headZ < w.buoyancyWaterLevel) {
            HandlePlayerBreath(ped, w, ts, true, 1.0f, input.airInLung, input.infiniteOxygen);
        }
        return;
    }
    bool handled = false;
    if (IsPlayer(ped)) {
        if (ped.swimming) {
            ped.swimStopTime = 0.0f;
            handled = true;
        } else if (ped.climbTaskHeight >= 0) {
            handled = true; // CTaskSimpleClimb is the simplest task
        } else {
            w.inWaterEvents.push_back(force.z / (ts * ped.mass * 0.008f)); // CEventInWater(acceleration)
        }
    } else {
        w.inWaterEvents.push_back(0.75f);
    }
    ped.pedFlags[0] &= ~PedFlag::kIsStanding;
    ped.pedFlags[1] |= kIsDrowning;
    if (handled) {
        return;
    }
    const double damping = std::pow(0.9, static_cast<double>(ts)); // the binary64 0.9 at 0x86C308
    ped.moveSpeed.x = MulPow(damping, ped.moveSpeed.x);
    ped.moveSpeed.y = MulPow(damping, ped.moveSpeed.y);
    if (ped.moveSpeed.z < 0.0f) {
        ped.moveSpeed.z = MulPow(damping, ped.moveSpeed.z);
    }
}

}

}
