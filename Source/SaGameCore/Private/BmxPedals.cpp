#include "BmxPedals.h"

#include "CarDamage.h"

namespace sa {

// CBmx::PreRender 0x6C12F2..0x6C143F. Each block: CMatrix::Attach to the frame's modelling
// matrix, save its position, SetRotate(angle, 0, 0) (which zeroes the position), add the
// saved position back, UpdateRW. SetFrameRotation is that sequence.
BmxPedalFrames BmxPedalFrameMatrices(const BikeFields& bike, const BmxPedalFrames& frames) {
    BmxPedalFrames out = frames;
    SetFrameRotation(out.chainset, bike.crankAngle, 0.0f, 0.0f);         // node 7, +0x5BC; +0x820
    SetFrameRotation(out.pedalRight, bike.pedalAngleLeft, 0.0f, 0.0f);  // node 8, +0x5C0; +0x824
    SetFrameRotation(out.pedalLeft, bike.pedalAngleRight, 0.0f, 0.0f);   // node 9, +0x5C4; +0x828
    return out;
}

}
