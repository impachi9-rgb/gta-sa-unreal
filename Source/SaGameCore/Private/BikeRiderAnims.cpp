#include "BikeRiderAnims.h"

#include <algorithm>
#include <cmath>

namespace sa {
int BikeRideGroupFromBlock(int group, bool bmx) {
    if (bmx) return group >= 7 && group <= 9 ? group : 7; // 0x6BF87C
    return group >= 2 && group <= 6 ? group : 2; // 0x6BF4B5
}
int BikeDoorAnimationGroup(const VehicleAnimationGroup& group, bool entering) {
    return group.animationFlags & (1u << (entering ? 3 : 9)) ? group.secondGroup : group.firstGroup;
}
Vector3 CorrectedBikeDoorPosition(const Matrix& m, const ColModel& collision, Vector3 offset, Vector3 seat) {
    return CorrectedBikeDoorPosition(m, collision.boxMax, offset, seat);
}
Vector3 CorrectedBikeDoorPosition(const Matrix& m, const Vector3& boxMax, Vector3 offset, Vector3 seat) {
    const Vector3 side{m.forward.y, -m.forward.x, 0.f};
    const Vector3 up{side.y * m.forward.z - side.z * m.forward.y,
                     side.z * m.forward.x - side.x * m.forward.z,
                     side.x * m.forward.y - side.y * m.forward.x};
    const float dot = (side.y * m.up.y + side.z * m.up.z) + side.x * m.up.x;
    // 0x6BF2AE reads box max.z (+0x14) and max.x (+0x0C), not min.z.
    const float height = boxMax.z > boxMax.x ? boxMax.z - boxMax.x : 0.f;
    const float dy = seat.y - offset.y;
    Vector3 p{m.forward.x * dy + 0.f, m.forward.y * dy + 0.f, m.forward.z * dy + 0.f};
    const float dx = (seat.x - offset.x) + height * dot;
    p = {p.x + side.x * dx, p.y + side.y * dx, p.z + side.z * dx};
    const float dz = seat.z - offset.z;
    p = {p.x + up.x * dz, p.y + up.y * dz, p.z + up.z * dz};
    return {p.x + m.position.x, p.y + m.position.y, p.z + m.position.z};
}
Vector3 BikeDriverSeat(const VehiclePhysicsState& bike) {
    Vector3 seat = bike.bike.frontSeat;
    if (bike.kind == VehicleKind::Bmx) seat.z -= 0.001f * std::fabs(bike.bike.controlJump);
    return seat;
}
float BmxPlayerRider::ControlButtonSprint() { return player_.ControlButtonSprint(pad_, inputs_, SprintType::Bmx); }
float BmxPlayerRider::GetButtonSprintResults() { return player_.GetButtonSprintResults(SprintType::Bmx); }
void BmxPlayerRider::HandleSprintEnergy(bool sprint, float rate) { player_.HandleSprintEnergy(sprint, rate, inputs_); }
float BmxPlayerRider::TimeCanRun() { return player_.State().timeCanRun; }
void BmxPlayerRider::SetMoveSpeed(float value) { player_.State().moveSpeed = value; }
float BmxPlayerRider::MoveSpeed() { return player_.State().moveSpeed; }
namespace {
bool Settled(const AnimAssociationState* a) {
    return a && (a->blendAmount >= 1.f || a->blendDelta > 0.f);
}
void Fade(AnimAssociationState* a, float delta) {
    if (a && a->blendDelta >= 0.f) a->blendDelta = delta;
}
AnimAssociationState* Ensure(PlayerMoveAnims& anims, int group, int id) {
    auto* a = anims.GetAssociation(id);
    return a ? a : anims.AddAnimation(group, id);
}
float Forecast(const AnimAssociationState* a, float ts) {
    return a->blendAmount + ts * 0.02f * a->blendDelta;
}
bool Wheelie(VehiclePhysicsState& v) {
    const auto& w = v.wheelCounts;
    if (w[0] == 0.f && w[1] == 0.f && v.matrix.forward.z > 0.f &&
        (w[2] > 0.f || w[3] > 0.f)) {
        const float d = v.bike.handling.wheelieAngle - v.matrix.forward.z;
        if (d < v.bike.handling.wheelieAngle * 0.5f) v.bike.flags |= 0x80;
        if (d < 0.15f) return true;
    }
    return false;
}
void CameraWheelie(VehiclePhysicsState& v) {
    const auto& w = v.wheelCounts;
    if (w[2] == 0.f && w[3] == 0.f && v.matrix.forward.z < 0.f &&
        (w[0] > 0.f || w[1] > 0.f)) {
        const float d = v.bike.handling.stoppieAngle - v.matrix.forward.z;
        if (d > v.bike.handling.stoppieAngle * 0.6f) v.bike.flags |= 0x80;
    }
}
float ForwardLean(VehiclePhysicsState& v, float speed, float lean, float lateral,
                  const BikeRiderInputs& in) {
    auto& b = v.bike;
    if (!in.isPlayer || in.hasPassenger) {
        b.flags &= ~0x80;
        return 0.f;
    }
    if (lean == -1.f) return lean;
    b.flags &= ~0x80;
    const bool wheelie = Wheelie(v);
    if (!wheelie) CameraWheelie(v);
    if (wheelie) lean = std::max(lean, 0.25f);
    else if (v.brakePedal > 0.5f && speed > 0.01f) lean = std::max(lean, 0.1f);
    // 0x6B7BCD..0x6B7BDC: TEST AH,0x41 / JP takes lean <= 0 (C0 or C3), so a zero lean too.
    else if (v.gasPedal > 0.5f && lean <= 0.f &&
             speed < v.handling.transmission.maxFlatVelocity * 0.3f)
        lean = std::min(lean, -0.3f);
    if (std::fabs(lateral) > 0.3f) {
        const float amount = 1.f - (std::fabs(lateral) - 0.3f) / (0.56f - 0.3f);
        lean = std::max(0.f, amount) * lean;
    }
    return lean;
}
void PosePair(PlayerMoveAnims& anims, int group, int negative, int positive,
              float value, float amount, bool positiveFirst) {
    auto* first = Ensure(anims, group, positiveFirst ? positive : negative);
    auto* second = Ensure(anims, group, positiveFirst ? negative : positive);
    auto* minus = positiveFirst ? second : first;
    auto* plus = positiveFirst ? first : second;
    auto* active = value >= 0.f ? plus : minus;
    auto* inactive = value >= 0.f ? minus : plus;
    active->blendAmount = amount;
    const float time = active->totalTime * value;
    anims.SetCurrentTime(*active, value >= 0.f ? time : -time);
    active->flags &= ~anim_flag::Playing;
    inactive->blendAmount = 0.f;
}
float BlendBudget(PlayerMoveAnims& anims, float ts) {
    float amount = 1.f;
    if (const auto* a = anims.GetAssociation(195)) amount -= std::min(1.f, Forecast(a, ts));
    auto* shooting = anims.GetAssociation(202);
    if (!shooting) shooting = anims.GetAssociation(203);
    if (!shooting) shooting = anims.GetAssociation(204);
    if (shooting) amount -= std::min(amount, Forecast(shooting, ts));
    if (const auto* a = anims.GetAssociation(200)) amount -= std::min(amount, Forecast(a, ts));
    return amount;
}
void StandingOrRide(VehiclePhysicsState& v, BikeRiderAnimsState& s,
                    const BikeRiderInputs& in, PlayerMoveAnims& anims,
                    float speed, bool shooting, float& forward) {
    if (!shooting && std::fabs(speed) < 0.02f) {
        if (!Settled(anims.GetAssociation(195))) anims.BlendAnimation(v.bike.animGroup, 195, 2.f);
        return;
    }
    if (speed <= 0.f) {
        const float threshold = (in.ridingSkill + 1.f) * 3.5f * v.handling.transmission.maxReverseVelocity;
        if (speed < threshold && (v.numContactWheels > 0 ||
            (v.matrix.up.z <= -0.5f && in.timeInMilliseconds - v.lastCollisionTime < 100))) {
            s.knockOffRider = true;
            s.knockOffPassenger = in.hasPassenger;
            s.knockOffEvents += 1 + int(in.hasPassenger);
            return;
        }
        if (v.gasPedal < 0.f && speed > v.handling.transmission.maxReverseVelocity * 1.5f) {
            if (!Settled(anims.GetAssociation(200))) anims.BlendAnimation(v.bike.animGroup, 200, 4.f);
            return;
        }
        if (in.isPlayer && speed < v.handling.transmission.maxReverseVelocity * 1.5f) forward = -1.f;
    }
    Fade(anims.GetAssociation(195), -4.f);
    Fade(anims.GetAssociation(200), -4.f);
}
}

void ProcessBikeRiderAnims(VehiclePhysicsState& v, BikeRiderAnimsState& s,
                          const BikeRiderInputs& in, PlayerMoveAnims& anims, CrtRandom& random) {
    s.knockOffRider = s.knockOffPassenger = s.torsoShake = false;
    s.knockOffEvents = 0;
    auto& b = v.bike;
    auto* shoot = anims.GetAssociation(202);
    if (!shoot) shoot = anims.GetAssociation(203);
    if (!shoot) shoot = anims.GetAssociation(204);
    if (v.kind == VehicleKind::Bmx && (anims.GetAssociation(200) || shoot)) s.fixRightHand = false;
    const float speed = (v.moveSpeed.z * v.matrix.forward.z + v.moveSpeed.y * v.matrix.forward.y) +
                        v.moveSpeed.x * v.matrix.forward.x;
    const float angular = (v.turnSpeed.x * v.turnSpeed.x + v.turnSpeed.y * v.turnSpeed.y) +
                          v.turnSpeed.z * v.turnSpeed.z;
    const float angularLimit = (in.ridingSkill + 1.f) * 0.3f;
    if (angularLimit * angularLimit < angular) {
        s.knockOffRider = true;
        s.knockOffPassenger = in.hasPassenger;
        s.knockOffEvents += 1 + int(in.hasPassenger);
    }
    float forward{};
    StandingOrRide(v, s, in, anims, speed, shoot != nullptr, forward);
    const float amount = BlendBudget(anims, in.timeStep);
    const float lateral = forward == -1.f ? 0.f : std::clamp(b.leanAngle / b.handling.fullAnimationLean, -1.f, 1.f);
    const float leftDecay = std::pow(0.86f, in.timeStepNonClipped);
    b.animLeanLeft = (1.f - leftDecay) * lateral + leftDecay * b.animLeanLeft;
    forward = ForwardLean(v, speed, forward == -1.f ? -1.f : b.leanForward, lateral, in);
    if (in.isPlayer) {
        const float decay = std::pow(0.89f, in.timeStepNonClipped);
        b.animLeanForward = (1.f - decay) * forward + decay * b.animLeanForward;
    } else b.animLeanForward = 0.f;
    float fwdWeight{}, sideWeight{};
    if (std::fabs(b.animLeanLeft) > 0.56f || !in.isPlayer) {
        sideWeight = 1.f;
    } else if (std::fabs(b.animLeanForward) > 0.56f) {
        fwdWeight = 1.f;
    } else {
        const float length = std::sqrt(b.animLeanLeft * b.animLeanLeft +
                                       b.animLeanForward * b.animLeanForward);
        if (length > 0.01f) {
            const float reciprocal = 1.f / length;
            sideWeight = std::fabs(reciprocal * b.animLeanLeft);
            fwdWeight = std::fabs(b.animLeanForward * reciprocal);
        } else {
            sideWeight = std::fabs(b.animLeanLeft);
            fwdWeight = std::fabs(b.animLeanForward);
        }
    }
    fwdWeight *= amount;
    sideWeight *= amount;
    if (in.isPlayer)
        PosePair(anims, b.animGroup, 198, 199, b.animLeanForward, fwdWeight, true);
    PosePair(anims, b.animGroup, 196, 197, b.animLeanLeft, sideWeight, false);
    if (speed > 0.3f) {
        const float extent = 6.f * speed;
        const auto angle = [&] {
            const float ratio = float(random.Next()) * (1.f / 32767.f);
            return (extent - -extent) * ratio + -extent;
        };
        s.torsoX = angle();
        s.torsoY = angle();
        s.torsoShake = true;
    }
}
}
