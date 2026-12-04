#pragma once
#include "SaCoreExport.h"
#include <cstdint>

namespace sa::common {
constexpr std::uint8_t UppercaseAscii(std::uint8_t value) {
    return value >= 'a' && value <= 'z' ? static_cast<std::uint8_t>(value - 32) : value;
}
SA_CORE_API std::uint8_t* MakeUpperCase(std::uint8_t* destination, const std::uint8_t* source);
SA_CORE_API void MakeUpperCase(std::uint8_t* text);
SA_CORE_API bool IsPointInsideLine(float baseX, float baseY, float deltaX, float deltaY,
    float pointX, float pointY, float radius);
SA_CORE_API void LittleTest(std::uint32_t& counter);
struct Raster {
    std::uint32_t handle{};
    std::int32_t width{}, height{}, depth{};
};
class SA_CORE_API RasterWriter {
public:
    virtual ~RasterWriter() = default;
    virtual std::uint32_t CreateImage(std::int32_t width, std::int32_t height, std::int32_t depth) = 0;
    virtual std::uint32_t AllocatePixels(std::uint32_t image) = 0;
    virtual std::uint32_t SetFromRaster(std::uint32_t image, std::uint32_t raster) = 0;
    virtual std::uint32_t WritePng(std::uint32_t image, const char* filename) = 0;
    virtual bool DestroyImage(std::uint32_t image) = 0;
};
SA_CORE_API void WriteRaster(const Raster& raster, const char* filename, RasterWriter& writer);
}
