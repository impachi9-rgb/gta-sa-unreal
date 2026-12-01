// CVehicle::UpdateClumpAlpha and the fade part of CCarCtrl::PossiblyRemoveVehicle, read in the
// gta_sa.exe 1.0 US disassembly (docs/notes/car-fade.ru.md).
#include "VehicleFade.h"

#include <bit>
#include <cmath>

namespace sa {

// 0x6D2980.
std::int32_t StepVehicleClumpAlpha(std::int32_t alpha, bool fadeOut) {
    if (fadeOut) {
        // 0x6D299A: sub eax, 8; jns, else 0.
        alpha -= 8;
        return alpha < 0 ? 0 : alpha;
    }
    // 0x6D29B0: cmp eax, 0xff; jge (kept); add 16, clamp to 255.
    if (alpha < 255) {
        alpha += 16;
        if (alpha > 255) {
            alpha = 255;
        }
    }
    return alpha;
}

std::int32_t VehicleDrawnAlpha(std::int32_t clumpAlpha, float cameraDistanceSquared, float generationDistMultiplier,
                               bool allDistances) {
    if (allDistances) {
        return clumpAlpha;
    }
    // 0x73291E: fld; fmul 70 (0x858CE0); fld st0; fmul st1; fadd st0, st0; fstp.
    const float lod0 = generationDistMultiplier * 70.0f;
    const float lod0Squared = lod0 * lod0 + lod0 * lod0;
    // 0x7331E0 / 0x733240: the high detail while the distance is below it.
    return cameraDistanceSquared < lod0Squared ? 255 : clumpAlpha;
}

// 0x424F80.
CarRemoval PossiblyRemoveVehicle(const VehicleFade& fade, bool onScreen, const Vector3& carPosition,
                                 const Vector3& playerCentre, float removalDistance, std::int16_t extendedRemovalRange) {
    if (fade.fadeOut && fade.alpha == 0) {
        return CarRemoval::Remove;
    }
    // 0x42502A: the 2D distance, stored as a float.
    const float dx = carPosition.x - playerCentre.x, dy = carPosition.y - playerCentre.y;
    const float distance = std::sqrt(dx * dx + dy * dy);
    // 0x425113: FUN_00420800(float(extendedRemovalRange), 170) * removal * (1 / 170) (0x858F94).
    const float extended = static_cast<float>(static_cast<std::int32_t>(extendedRemovalRange));
    const float larger = 170.0f < extended ? extended : 170.0f;
    const float limit = larger * removalDistance * std::bit_cast<float>(0x3BC0C0C1u);
    if (!(limit < distance)) {
        return CarRemoval::Keep;
    }
    // 0x4251A0: GetIsOnScreen -> bFadeOut (0x4251A9), else CWorld::Remove (0x425220).
    return onScreen ? CarRemoval::FadeOut : CarRemoval::Remove;
}
}
