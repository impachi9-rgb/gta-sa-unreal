#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <span>

namespace sa {
class CrtRandom;
}

// CCustomCarPlateMgr of gta_sa.exe 1.0 US (docs/notes/car-plates.ru.md, bug 292): the number
// plate text of a vehicle model, drawn from vehicle.txd's platecharset into a 64 x 16 texture
// that replaces the "carplate" texture of the model's materials, and the city plate back
// (plateback1..3) that replaces "carpback".
namespace sa::carplates {

constexpr std::int32_t kPlateTextLength = 8;    // CVehicleModelInfo::SetCarCustomPlate (0x4C9450)
constexpr std::int32_t kPlateWidth = 64;        // CreatePlateTexture (0x6FDEA0): RwRasterCreate(64, 16, 32)
constexpr std::int32_t kPlateHeight = 16;
constexpr std::int32_t kCharWidth = 8;          // RenderLicenseplateTextToRaster: 0x20 bytes of 32-bit pixels
constexpr std::int32_t kCharHeight = 16;
constexpr std::int32_t kCharsetWidth = 32;      // platecharset: four columns of characters
constexpr std::int32_t kCharsetHeight = 256;    // sixteen rows

struct CharPosition {
    std::int32_t column{};
    std::int32_t row{};
};

// GetCharacterPositionInCharSet (0x6FD7C0): A..Z at (0,0)..(1,6) row by row, 0..9 at (2,6)..(3,8),
// lower case as upper case; every other byte, the space among them, at the blank cell (0,9).
SA_CORE_API CharPosition CharacterPositionInCharSet(std::uint8_t character);

// GeneratePlateText (0x6FD5B0): false for a length below 4. Otherwise two letters, two digits,
// then groups of a space, a digit and two letters while the length allows (8: "AB12 3CD").
// A letter is 'A' - ftol(rand() & 0xFFFF) / 32768 x -23) (A..W), a digit the same with -9 (0..8).
SA_CORE_API bool GeneratePlateText(char* text, std::int32_t length, CrtRandom& random);

// The plate back SetupMaterialPlatebackTexture (0x6FDE50) and CreatePlateTexture take for a
// design (CVehicleModelInfo +0x31): 0xFF picks by CGame::currLevel (0xC81314): 1 (Los Santos)
// -> 2, 3 and 4 (Las Venturas) -> 1, any other -> 0. Returns 0..2: plateback1 (San Fierro),
// plateback2 (Las Venturas), plateback3 (Los Santos).
SA_CORE_API std::int32_t PlateDesign(std::uint8_t design, std::int32_t currLevel);

// RenderLicenseplateTextToRaster (0x6FDD70): character i of the eight goes to x 8i..8i+7, its
// 8 x 16 cell of the charset copied pixel for pixel (32-bit pixels, any channel order). The
// charset is 32 x 256 pixels, the plate 64 x 16; false when a span is too short.
SA_CORE_API bool RenderPlateText(const char* text, std::span<const std::uint32_t> charset,
                                 std::span<std::uint32_t> plate);

}
