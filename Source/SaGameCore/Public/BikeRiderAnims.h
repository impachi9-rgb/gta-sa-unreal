#pragma once

#include "AnimBlendClump.h"
#include "PlayerControl.h"
#include "VehiclePhysics.h"
#include "Weather.h"

#include <span>

namespace sa {

// The constructors clamp the animation block's first group, independently of handling.
SA_CORE_API int BikeRideGroupFromBlock(int blockGroup, bool bmx);
// CVehicleAnimGroup::GetGroup (0x6E3B00), front driver entry/exit.
SA_CORE_API int BikeDoorAnimationGroup(const VehicleAnimationGroup& group, bool entering);
// CBike::GetCorrectedWorldDoorPosition (0x6BF230), used for bike entry/exit.
SA_CORE_API Vector3 CorrectedBikeDoorPosition(const Matrix& bike, const ColModel& collision,
    Vector3 doorOffset, Vector3 seat);
// The same with the collision box's max corner, the only part of the col model it reads.
SA_CORE_API Vector3 CorrectedBikeDoorPosition(const Matrix& bike, const Vector3& boxMax,
    Vector3 doorOffset, Vector3 seat);
// Driver branch of CPed::SetPedPositionInCar (0x5DF98B..0x5DF9E4).
SA_CORE_API Vector3 BikeDriverSeat(const VehiclePhysicsState& bike);

class SA_CORE_API BmxPlayerRider final : public BmxRider {
public:
    BmxPlayerRider(PlayerControl& player, const PadInput& pad, const PlayerControlInputs& inputs)
        : player_(player), pad_(pad), inputs_(inputs) {}
    float ControlButtonSprint() override;
    float GetButtonSprintResults() override;
    void HandleSprintEnergy(bool sprint, float rate) override;
    float TimeCanRun() override;
    void SetMoveSpeed(float value) override;
    float MoveSpeed() override;
private:
    PlayerControl& player_;
    const PadInput& pad_;
    const PlayerControlInputs& inputs_;
};

struct BikeRiderInputs {
    float timeStep{1.f}, timeStepNonClipped{1.f};
    std::uint32_t timeInMilliseconds{};
    float ridingSkill{1.f};
    bool isPlayer{true}, hasPassenger{}, offscreen{};
};

struct BikeRiderAnimsState {
    bool fixLeftHand{true}, fixRightHand{true};
    bool knockOffRider{}, knockOffPassenger{};
    std::uint8_t knockOffEvents{};
    bool torsoShake{};
    float torsoX{}, torsoY{};
};

// CBike::ProcessRiderAnims (0x6B7280); events and torso rotations are explicit outputs.
SA_CORE_API void ProcessBikeRiderAnims(VehiclePhysicsState& bike, BikeRiderAnimsState& state,
    const BikeRiderInputs& in, PlayerMoveAnims& anims, CrtRandom& random);
// CBmx::ProcessDrivingAnims (0x6BFB50), including its CBike::ProcessRiderAnims branch.
SA_CORE_API void ProcessBmxDrivingAnims(VehiclePhysicsState& bike, BikeRiderAnimsState& state,
    const BikeRiderInputs& in, PlayerMoveAnims& anims, CrtRandom& random);

// CBike::FixHandsToBars (0x6B7F90). Bone matrices and BIKE_CHASSIS (node 1) are world-space.
// handDummy is CVehicleModelInfo's dummy at m_avDummyPos[6] (+0x78).
SA_CORE_API void FixHandsToBars(int modelId, bool player, BikeRiderAnimsState& state,
    const Matrix& chassis, Vector3 handDummy, std::span<const int> boneIds,
    std::span<Matrix> bones);

}
