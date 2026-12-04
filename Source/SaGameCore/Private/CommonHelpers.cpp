#include "CommonHelpers.h"
#include "PedPhysicsInternal.h"

namespace sa::common {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// Renderer/font.cpp, Renderer/occlusion.cpp, Core/Pad.cpp, Clothes/ClothesBuilder.cpp (GPL-3.0).
std::uint8_t* MakeUpperCase(std::uint8_t* destination, const std::uint8_t* source) { // 0x7186E0
    auto* result = destination;
    while (*source) { *destination++ = UppercaseAscii(*source++); }
    *destination = 0;
    return result;
}
void MakeUpperCase(std::uint8_t* text) { // 0x718710
    while (*text) { *text = UppercaseAscii(*text); ++text; }
}
bool IsPointInsideLine(float baseX, float baseY, float deltaX, float deltaY,
    float pointX, float pointY, float radius) { // 0x71E050
    using pedphys::Round24;
    const auto x = Round24(static_cast<double>(pointX) - baseX);
    const auto y = Round24(static_cast<double>(pointY) - baseY);
    const auto side = Round24(Round24(x * deltaY) - Round24(y * deltaX));
    return !(side < radius); // unordered comparison is accepted by the original
}
void LittleTest(std::uint32_t& counter) { ++counter; } // 0x541330 -> patched body 0x409B56
void WriteRaster(const Raster& raster, const char* filename, RasterWriter& writer) { // 0x5A4150
    const auto image = writer.CreateImage(raster.width, raster.height, raster.depth);
    writer.AllocatePixels(image);
    writer.SetFromRaster(image, raster.handle);
    writer.WritePng(image, filename);
    writer.DestroyImage(image);
}
}
