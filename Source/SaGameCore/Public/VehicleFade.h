// A vehicle's clump alpha: how a random car fades in after CCarCtrl creates it and fades out
// before CCarCtrl::PossiblyRemoveVehicle takes it away (docs/notes/car-fade.ru.md).
#pragma once

#include "SaCoreExport.h"

#include "TimeCycle.h"

#include <cstdint>

namespace sa {

// CVehicle::UpdateClumpAlpha (0x6D2980), called once a frame by CAutomobile::ProcessControl
// (0x6B19F2), CBike::ProcessControl and CBoat::ProcessControl: a vehicle fading out (bFadeOut,
// +0x42A bit 2) loses 8 down to 0, any other below 255 gains 16 up to 255 (from 0: 16 frames).
// An alpha of 255 or more is left as it is.
SA_CORE_API std::int32_t StepVehicleClumpAlpha(std::int32_t alpha, bool fadeOut);

// The fade state of one ambient car.
struct VehicleFade {
    // CVisibilityPlugins::GetClumpAlpha of the car's clump. CClumpModelInfo::CreateInstance
    // leaves 255; CCarCtrl::GenerateOneRandomCar sets 0 (0x431973).
    std::int32_t alpha{255};
    bool fadeOut{};   // CVehicle::bFadeOut
};

// The alpha the executable draws a car with. Only the "really low detail" atomic reads the clump
// alpha (CVisibilityPlugins::RenderVehicleReallyLowDetailCB, 0x7331E0); the high-detail atomics
// (RenderVehicleHiDetailCB 0x733240, RenderVehicleHiDetailAlphaCB 0x733F80) draw at full alpha
// whatever it is. The high detail is drawn while the squared camera distance is below
// ms_vehicleLod0Dist = (m_fGenerationDistMultiplier * 70)^2 * 2 (SetRenderWareCamera, 0x73291E):
// about 99 m, so in the executable a car fades in only far away. With allDistances (the port's
// default, a deviation) the clump alpha applies at every distance: the port draws the high-detail
// model at all distances and a car must not pop in close by.
SA_CORE_API std::int32_t VehicleDrawnAlpha(std::int32_t clumpAlpha, float cameraDistanceSquared,
                                           float generationDistMultiplier, bool allDistances);

enum class CarRemoval : std::uint8_t {
    Keep,     // nothing to do this frame
    FadeOut,  // set bFadeOut: the car is past the removal distance in view
    Remove,   // CWorld::Remove and delete
};

// The distance part of CCarCtrl::PossiblyRemoveVehicle (0x424F80) for an ambient car that can be
// deleted: one fading out whose alpha reached 0 is removed first (0x424FE7); then, past
// max(extendedRemovalRange, 170) * removalDistance / 170 (0x425113..0x42513D, strictly beyond),
// a car on screen starts fading out and one off screen is removed at once. The distance is 2D
// from FindPlayerCentreOfWorld; removalDistance is CarCtrl::RemovalDistance.
SA_CORE_API CarRemoval PossiblyRemoveVehicle(const VehicleFade& fade, bool onScreen, const Vector3& carPosition,
                                             const Vector3& playerCentre, float removalDistance,
                                             std::int16_t extendedRemovalRange = 0);

}
