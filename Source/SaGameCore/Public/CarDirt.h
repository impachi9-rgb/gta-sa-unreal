#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <span>

// The dirt of vehicles in gta_sa.exe 1.0 US (docs/notes/point-lights.ru.md, "Грязь"): sixteen
// copies of vehicle.txd's vehiclegrunge256, from white (clean) to nearly the texture itself
// (CCarFXRenderer::InitialiseDirtTexture 0x5D5BC0), one of which every material carrying
// vehiclegrunge256 takes when the vehicle is drawn (CVehicle::Render 0x6D0E60 ->
// CVehicleModelInfo::SetDirtTextures 0x5D5DB0) by CVehicle::m_fDirtLevel (+0x4B0).
namespace sa::cardirt {

constexpr std::int32_t kDirtLevels = 16;

// 0x5D5CA2: one channel of level `level` (0..15): (source * level >> 4) + (255 * (16 - level) >> 4),
// added in a byte (the sum never exceeds 255).
SA_CORE_API std::uint8_t DirtTexel(std::uint8_t source, std::int32_t level);

// The whole texture of a level from vehiclegrunge256's 32-bit pixels: the first three bytes of
// every four (blue, green, red of the locked raster) change, the fourth stays.
SA_CORE_API void MakeDirtTexture(std::span<std::uint8_t> pixels, std::int32_t level);

// CVehicle::Render (0x6D0E63): _ftol(m_fDirtLevel) & 15.
SA_CORE_API std::int32_t DirtTextureIndex(float dirtLevel);

// CVehicle::CVehicle (0x6D621F): m_fDirtLevel = (float)(rand() % 15).
SA_CORE_API float InitialDirtLevel(std::int32_t randomNumber);

}
