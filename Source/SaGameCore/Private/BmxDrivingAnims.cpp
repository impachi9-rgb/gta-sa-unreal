#include "BikeRiderAnims.h"

#include <cmath>
#include <utility>

namespace sa {
namespace {
bool Settled(const AnimAssociationState* a) {
    return a && (a->blendAmount >= 1.f || a->blendDelta > 0.f);
}
AnimAssociationState* Blend(PlayerMoveAnims& anims, int group, int id, bool& created) {
    auto* a = anims.GetAssociation(id);
    if (!Settled(a)) {
        a = anims.BlendAnimation(group, id, 4.f);
        created = true;
    }
    return a;
}
void DampenLean(VehiclePhysicsState& v) {
    v.bike.animLeanLeft *= 0.95f;
    v.bike.animLeanForward *= 0.95f;
}
bool FadingPedals(const AnimAssociationState* a) {
    return a && a->blendDelta >= 0.f && a->blendAmount > 0.f;
}
void SetCranks(VehiclePhysicsState& v, AnimAssociationState* pedal,
               AnimAssociationState* left, AnimAssociationState* right,
               AnimAssociationState* forward, const BikeRiderInputs& in) {
    auto& b = v.bike;
    if (!pedal) b.crankAngle = 0.f;
    else b.crankAngle = (0.f - pedal->currentTime / pedal->totalTime * 6.2831854820251465f);
    for (const auto& entry : {std::pair{left, 3.1415927410125732f},
                              std::pair{right, 0.f},
                              std::pair{forward, 1.5707963705062866f}}) {
        if (entry.first && entry.first->blendAmount > 0.1f) {
            const float blend = entry.first->blendAmount;
            b.crankAngle = (1.f - blend) * b.crankAngle + entry.second * blend;
            if (entry.first != forward) b.freewheeling = true;
            return;
        }
    }
    b.crankAngle = std::pow(0.97f, in.timeStepNonClipped) * b.crankAngle;
}
void CameraWheelie(VehiclePhysicsState& v) {
    auto& b = v.bike;
    b.flags &= ~0x80;
    const auto& w = v.wheelCounts;
    if (w[0] == 0.f && w[1] == 0.f && v.matrix.forward.z > 0.f &&
        (w[2] > 0.f || w[3] > 0.f)) {
        const float d = b.handling.wheelieAngle - v.matrix.forward.z;
        if (d < b.handling.wheelieAngle * 0.5f) b.flags |= 0x80;
    } else if (w[2] == 0.f && w[3] == 0.f && v.matrix.forward.z < 0.f &&
               (w[0] > 0.f || w[1] > 0.f)) {
        const float d = b.handling.stoppieAngle - v.matrix.forward.z;
        if (d > b.handling.stoppieAngle * 0.6f) b.flags |= 0x80;
    }
}
void Pedalling(VehiclePhysicsState& v, PlayerMoveAnims& anims,
               AnimAssociationState*& pedal, AnimAssociationState*& sprint,
               float speed, AnimAssociationState* left, AnimAssociationState* right,
               AnimAssociationState* forward, const BikeRiderInputs&) {
    auto& b = v.bike;
    float rate = speed * 3.f;
    float maxRate = 2.5f;
    if (v.modelId == 510) {
        rate = v.currentGear < 1 ? 0.f : speed * 5.f /
            (float(v.currentGear) * v.handling.transmission.maxFlatVelocity - 0.25f);
        maxRate = 2.f;
    }
    bool created{};
    if (b.controlPedaling > 5.f && rate < maxRate) {
        sprint = Blend(anims, b.animGroup, 208, created);
        sprint->flags |= anim_flag::Playing;
        // With BMX_pedal present the sprint branch joins 0x6BFF27 (m_fSpeed = rate): it plays on at the rate.
        if (pedal) { pedal->flags |= anim_flag::Playing; pedal->speed = rate; }
        else { sprint->speed = rate; pedal = sprint; }
    } else if (v.gasPedal == 0.f && b.controlPedaling <= 0.f && v.status != 2) {
        pedal = Blend(anims, b.animGroup, 207, created);
        pedal->flags &= ~anim_flag::Playing;
        if (!v.IsHandbrakeOn()) {
            for (float compression : v.wheelsSuspensionCompression)
                if (compression < 1.f) b.freewheeling = true;
        }
    } else {
        pedal = Blend(anims, b.animGroup, 207, created);
        pedal->flags |= anim_flag::Playing;
        pedal->speed = rate;
    }
    if (created) {
        float angle = -1000.f;
        if (left && left->blendAmount > 0.5f) angle = 3.1415927410125732f;
        else if (right && right->blendAmount > 0.5f) angle = 0.f;
        else if (forward && forward->blendAmount > 0.5f) angle = 1.5707963705062866f;
        if (angle > -1000.f) {
            float phase = (0.f - angle) * 0.15915493667125702f;
            if (phase < 0.f) phase += 1.f;
            anims.SetCurrentTime(*pedal, pedal->totalTime * phase);
            b.crankAngle = phase;
        } else b.crankAngle = (0.f - pedal->currentTime / pedal->totalTime * 6.2831854820251465f);
    } else b.crankAngle = (0.f - pedal->currentTime / pedal->totalTime * 6.2831854820251465f);
    if (std::fabs(b.animLeanLeft) > 0.05f || std::fabs(b.animLeanForward) > 0.05f) DampenLean(v);
}
}

void ProcessBmxDrivingAnims(VehiclePhysicsState& v, BikeRiderAnimsState& s,
                           const BikeRiderInputs& in, PlayerMoveAnims& anims, CrtRandom& random) {
    if (in.offscreen && !in.isPlayer) return;
    s.fixLeftHand = s.fixRightHand = true;
    auto& b = v.bike;
    if (auto* hop = anims.GetAssociation(206)) {
        b.crankAngle = (1.f - hop->blendAmount) * b.crankAngle +
                        1.5707963705062866f * hop->blendAmount;
    } else {
        const float speed = (v.moveSpeed.z * v.matrix.forward.z + v.moveSpeed.y * v.matrix.forward.y) +
                            v.moveSpeed.x * v.matrix.forward.x;
        auto* pedal = anims.GetAssociation(207);
        auto* sprint = anims.GetAssociation(208);
        auto* left = anims.GetAssociation(196);
        auto* right = anims.GetAssociation(197);
        auto* forward = anims.GetAssociation(199);
        auto* shoot = anims.GetAssociation(202);
        if (!shoot) shoot = anims.GetAssociation(203);
        if (!shoot) shoot = anims.GetAssociation(204);
        const float maxLean = b.controlPedaling > 5.f ? 0.7f : 0.4f;
        if (std::fabs(b.leanAngle) < maxLean && maxLean > b.leanForward && speed > 0.01f && !shoot) {
            Pedalling(v, anims, pedal, sprint, speed, left, right, forward, in);
        } else {
            if (FadingPedals(pedal) || FadingPedals(sprint)) {
                for (auto* a : {pedal, sprint}) {
                    if (a) { a->flags &= ~anim_flag::Playing; a->blendDelta = -8.f; }
                }
                DampenLean(v);
            } else ProcessBikeRiderAnims(v, s, in, anims, random);
            SetCranks(v, pedal ? pedal : sprint, left, right, forward, in);
            if (shoot) { s.fixRightHand = false; b.freewheeling = true; }
        }
        if (in.isPlayer) CameraWheelie(v);
    }
    b.pedalAngleLeft = -b.crankAngle;
    b.pedalAngleRight = -b.crankAngle;
}
}
