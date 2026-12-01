#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>

namespace sa {

// CGamma::SetGamma (0x747200) as CMenuManager::LoadSettings (0x57CBEB), SetDefaultPreferences
// and CheckSliderMovement call it: SetGamma(m_PrefsBrightness * (1/512), true).
//   g        = float(brightness / 512) * 0.7f                      (stored as float)
//   exponent = float(1.0 - g + 0.2)                                 (x87, stored as float)
//   ramp[i]  = trunc(pow((i + 1) / 256.0, exponent) * 65535.0)      (_ftol, i = 0..255)
// The same ramp goes to red, green and blue through RwD3D9 (device vtable +0x54,
// IDirect3DDevice9::SetGammaRamp). Entry i is (i + 1) / 256, so entry 0 is not black.
SA_CORE_API float GammaExponent(std::int32_t brightness);
SA_CORE_API std::array<std::uint16_t, 256> GammaRamp(std::int32_t brightness);

} // namespace sa
