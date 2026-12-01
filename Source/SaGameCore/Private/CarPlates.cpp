// CCustomCarPlateMgr from the gta_sa.exe 1.0 US disassembly (GetCharacterPositionInCharSet
// 0x6FD7C0, GeneratePlateText 0x6FD5B0, RenderLicenseplateTextToRaster 0x6FDD70,
// CreatePlateTexture 0x6FDEA0, SetupMaterialPlatebackTexture 0x6FDE50); checked by
// tools/prepare_car_plates_oracle.py.
#include "CarPlates.h"

#include "Weather.h"

namespace sa::carplates {

CharPosition CharacterPositionInCharSet(std::uint8_t character) {
    // The switch at 0x6FD7D6 (bytes 0x20..0x7A through the table at 0x6FDB98): letters in reading
    // order four to a row, then the digits; the default case (0x6FDAE9) is the blank cell.
    if (character >= 'a' && character <= 'z') {
        character = static_cast<std::uint8_t>(character - 'a' + 'A');
    }
    std::int32_t index;
    if (character >= 'A' && character <= 'Z') {
        index = character - 'A';
    } else if (character >= '0' && character <= '9') {
        index = 26 + (character - '0');
    } else {
        return {0, 9};
    }
    return {index % 4, index / 4};
}

namespace {

// 0x6FD5C0..0x6FD5E9: rand() & 0xFFFF, FILD, x 1/32768 (0x858B14), x scale, _ftol, subtracted from
// the base character in a byte. The x87 runs at 24-bit precision: each product rounds to float.
char PlateCharacter(char base, float scale, CrtRandom& random) {
    const float value = static_cast<float>(random.Next() & 0xFFFF) * (1.0f / 32768.0f) * scale;
    return static_cast<char>(static_cast<std::uint8_t>(base) - static_cast<std::uint8_t>(static_cast<std::int32_t>(value)));
}

}

bool GeneratePlateText(char* text, std::int32_t length, CrtRandom& random) {
    if (length < 4) {
        return false;
    }
    constexpr float kLetters = -23.0f; // 0x872574
    constexpr float kDigits = -9.0f;   // 0x872570
    text[0] = PlateCharacter('A', kLetters, random);
    text[1] = PlateCharacter('A', kLetters, random);
    text[2] = PlateCharacter('0', kDigits, random);
    text[3] = PlateCharacter('0', kDigits, random);
    // 0x6FD65D: groups of four while i < length; the last group may run past it, as in the exe
    // (SetCarCustomPlate passes 8 into a nine-byte buffer).
    for (std::int32_t i = 4; i < length; i += 4) {
        text[i] = ' ';
        text[i + 1] = PlateCharacter('0', kDigits, random);
        text[i + 2] = PlateCharacter('A', kLetters, random);
        text[i + 3] = PlateCharacter('A', kLetters, random);
    }
    return true;
}

std::int32_t PlateDesign(std::uint8_t design, std::int32_t currLevel) {
    if (design != 0xFF) {
        return design;
    }
    if (currLevel == 1) {
        return 2;
    }
    if (currLevel < 3 || currLevel > 4) {
        return 0;
    }
    return 1;
}

bool RenderPlateText(const char* text, std::span<const std::uint32_t> charset, std::span<std::uint32_t> plate) {
    if (charset.size() < static_cast<std::size_t>(kCharsetWidth * kCharsetHeight) ||
        plate.size() < static_cast<std::size_t>(kPlateWidth * kPlateHeight)) {
        return false;
    }
    for (std::int32_t i = 0; i < kPlateTextLength; ++i) {
        const CharPosition at = CharacterPositionInCharSet(static_cast<std::uint8_t>(text[i]));
        for (std::int32_t y = 0; y < kCharHeight; ++y) {
            for (std::int32_t x = 0; x < kCharWidth; ++x) {
                plate[static_cast<std::size_t>(y * kPlateWidth + i * kCharWidth + x)] =
                    charset[static_cast<std::size_t>((at.row * kCharHeight + y) * kCharsetWidth + at.column * kCharWidth + x)];
            }
        }
    }
    return true;
}

}
