#pragma once

#include "Collision.h"
#include "VehiclePhysics.h"

namespace sa {

// The BMX frames that turn with the rider's pedalling: chainset (node 7) and pedal_r, pedal_l
// (nodes 8 and 9: the BMX frame table in .data, entries 0x8A7414, 0x8A7420, 0x8A742C). Each is a modelling matrix
// in its parent's space: the chainset hangs from the chassis, the pedals from the chainset.
struct BmxPedalFrames {
    Matrix chainset, pedalRight, pedalLeft;
};

// The end of CBmx::PreRender (0x6C12F2..0x6C143F): each frame's rotation is replaced by
// CMatrix::SetRotate(angle, 0, 0) (0x59B120) and its position kept. The chainset turns by
// crankAngle (+0x820); pedal_r (node 8) takes +0x824 and pedal_l (node 9) +0x828.
// ProcessDrivingAnims (0x6BFB50) sets both pedal angles to -crankAngle, so the pedals turn
// back by what the chainset turned and stay level. A frame the model lacks is skipped by the
// exe; the caller does not draw it.
SA_CORE_API BmxPedalFrames BmxPedalFrameMatrices(const BikeFields& bike, const BmxPedalFrames& frames);

}
