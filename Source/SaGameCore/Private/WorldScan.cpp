// CWorldScan::ScanWorld (0x72CAE0), ported from the gta_sa.exe 1.0 US disassembly. gta-reversed
// has no source for it; CGeneral::GetATanOfXY follows CarAI.cpp.
#include "WorldScan.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace sa {
namespace {

constexpr float kPi = 3.1415927f;
constexpr float kTwoPi = 6.2831855f;     // 0x858CBC
constexpr float kHalfPi = 1.5707964f;
constexpr float kThreeHalfPi = 4.712389f;

// CGeneral::GetATanOfXY (0x53CC70) as the caller sees it on the x87 stack (see CarAI.cpp).
double GetATanOfXYWide(float x, float y) {
    if (x == 0.0f && y == 0.0f) {
        return 0.0;
    }
    const auto arc = [](float ratio) { return std::atan(static_cast<double>(ratio)); };
    const auto rounded = [](double value) { return static_cast<double>(static_cast<float>(value)); };
    const float ax = x < 0.0f ? -x : x, ay = y < 0.0f ? -y : y;
    if (ax < ay) {
        if (y > 0.0f) {
            return rounded(x > 0.0f ? double{kHalfPi} - arc(x / y) : arc(-1.0f / y * x) + double{kHalfPi});
        }
        return rounded(x > 0.0f ? arc(-1.0f / y * x) + double{kThreeHalfPi} : double{kThreeHalfPi} - arc(x / y));
    }
    if (y > 0.0f) {
        return x > 0.0f ? arc(y / x) : rounded(double{kPi} - arc(-1.0f / x * y));
    }
    return rounded(x > 0.0f ? double{kTwoPi} - arc(-1.0f / x * y) : arc(y / x) + double{kPi});
}

// floor (0x8219F0) on the double of a float, then _ftol (0x821B40).
std::int32_t FloorInt(float value) {
    return static_cast<std::int32_t>(static_cast<std::int64_t>(std::floor(static_cast<double>(value))));
}

// (ceil(y) - y) * slope + x, each x87 step rounded to float (precision control 24 bits).
float EdgeStart(float x, float y, float slope) {
    const float above = static_cast<float>(std::ceil(static_cast<double>(y))) - y;
    return above * slope + x;
}

}

void ScanWorld(std::span<const ScanPoint> input, const std::function<void(std::int32_t, std::int32_t)>& visit) {
    std::array<ScanPoint, 8> p{};
    std::int32_t n = static_cast<std::int32_t>(input.size() < p.size() ? input.size() : p.size());
    for (std::int32_t i = 0; i < n; ++i) {
        p[static_cast<std::size_t>(i)] = input[static_cast<std::size_t>(i)];
    }
    // Removes the later copy of each repeated point.
    for (std::int32_t i = 0; i < n - 1; ++i) {
        for (std::int32_t j = i + 1; j < n; ++j) {
            if (p[i].x == p[j].x && p[i].y == p[j].y) {
                for (std::int32_t k = j; k < n - 1; ++k) {
                    p[k] = p[k + 1];
                }
                --n;
                --j;
            }
        }
    }
    if (n < 2) {
        // The executable reads its flag bytes as the next index here; one point covers no hull.
        return;
    }
    // Gift wrapping from the lowest point, turning by the smallest angle each step.
    std::int32_t current = 0;
    for (std::int32_t i = 1; i < n; ++i) {
        if (p[i].y < p[current].y) {
            current = i;
        }
    }
    std::array<bool, 8> used{};
    std::array<ScanPoint, 8> hull{};
    std::int32_t count = 1;
    hull[0] = p[current];
    used[current] = true;
    float heading = 0.0f;
    std::int32_t next = 0;
    for (;;) {
        float best = 99999.9f;
        for (std::int32_t i = 0; i < n; ++i) {
            if (i == current) {
                continue;
            }
            float angle = static_cast<float>(GetATanOfXYWide(p[i].x - p[current].x, p[i].y - p[current].y)
                - static_cast<double>(heading));
            while (angle < 0.0f) {
                angle += kTwoPi;
            }
            while (kTwoPi <= angle) {
                angle -= kTwoPi;
            }
            if (angle < best) {
                best = angle;
                next = i;
            }
        }
        if (used[next]) {
            break;
        }
        heading = best + heading;
        hull[count++] = p[next];
        used[next] = true;
        current = next;
    }
    if (count <= 2) {
        return;
    }
    const auto wrapDown = [count](std::int32_t i) { return i - 1 < 0 ? count - 1 : i - 1; };
    const auto wrapUp = [count](std::int32_t i) { return i + 1 == count ? 0 : i + 1; };
    float minY = hull[0].y, maxY = hull[0].y;
    std::int32_t bottom = 0;
    for (std::int32_t i = 1; i < count; ++i) {
        if (minY <= hull[i].y) {
            if (maxY < hull[i].y) {
                maxY = hull[i].y;
            }
        } else {
            minY = hull[i].y;
            bottom = i;
        }
    }
    std::int32_t y = FloorInt(minY);
    const std::int32_t lastRow = FloorInt(maxY);
    std::int32_t xMin = 9999, xMax = -9999;
    // The left chain walks down the indices, the right chain up, past edges inside one row.
    std::int32_t leftEnd = bottom, leftStart = bottom;
    for (std::int32_t k = 0;;) {
        leftStart = leftEnd;
        ++k;
        leftEnd = wrapDown(leftStart);
        if (hull[leftStart].x < static_cast<float>(xMin)) {
            xMin = FloorInt(hull[leftStart].x);
        }
        if (!(FloorInt(hull[leftEnd].y) == FloorInt(hull[leftStart].y) && k < count)) {
            break;
        }
    }
    std::int32_t rightEnd = bottom, rightStart = bottom;
    for (std::int32_t k = 0;;) {
        rightStart = rightEnd;
        ++k;
        rightEnd = wrapUp(rightStart);
        if (static_cast<float>(xMax) < hull[rightStart].x) {
            xMax = FloorInt(hull[rightStart].x);
        }
        if (!(FloorInt(hull[rightEnd].y) == FloorInt(hull[rightStart].y) && k < count)) {
            break;
        }
    }
    float rightSlope = (hull[rightEnd].x - hull[rightStart].x) / (hull[rightEnd].y - hull[rightStart].y);
    float rightX = EdgeStart(hull[rightStart].x, hull[rightStart].y, rightSlope);
    float leftSlope = (hull[leftEnd].x - hull[leftStart].x) / (hull[leftEnd].y - hull[leftStart].y);
    float leftX = EdgeStart(hull[leftStart].x, hull[leftStart].y, leftSlope);
    if (y != lastRow) {
        if (leftSlope < 0.0f && FloorInt(leftX) < xMin) {
            xMin = FloorInt(leftX);
        }
        if (0.0f <= rightSlope && xMax < FloorInt(rightX)) {
            xMax = FloorInt(rightX);
        }
    }
    while (y <= lastRow) {
        for (std::int32_t x = xMin; x <= xMax; ++x) {
            visit(x, y);
        }
        rightX = rightSlope + rightX;
        ++y;
        leftX = leftSlope + leftX;
        if (y == FloorInt(hull[leftEnd].y)) {
            if (y == lastRow) {
                if (0.0f <= leftSlope) {
                    xMin = FloorInt(leftX - leftSlope);
                } else {
                    std::int32_t following;
                    do {
                        xMin = FloorInt(hull[leftEnd].x);
                        leftEnd = wrapDown(leftEnd);
                        following = FloorInt(hull[leftEnd].x);
                    } while (following < xMin);
                }
            } else {
                xMin = FloorInt(0.0f <= leftSlope ? leftX - leftSlope : hull[leftEnd].x);
                float startX;
                do {
                    leftStart = leftEnd;
                    leftEnd = wrapDown(leftStart);
                    startX = hull[leftStart].x;
                    if (FloorInt(startX) < xMin) {
                        xMin = FloorInt(startX);
                    }
                } while (y == FloorInt(hull[leftEnd].y));
                leftSlope = (hull[leftEnd].x - hull[leftStart].x) / (hull[leftEnd].y - hull[leftStart].y);
                leftX = EdgeStart(startX, hull[leftStart].y, leftSlope);
                if (leftSlope < 0.0f && FloorInt(leftX) < xMin) {
                    xMin = FloorInt(leftX);
                }
            }
        } else {
            xMin = FloorInt(0.0f <= leftSlope ? leftX - leftSlope : leftX);
        }
        if (y == FloorInt(hull[rightEnd].y)) {
            if (y == lastRow) {
                if (rightSlope < 0.0f) {
                    xMax = FloorInt(rightX - rightSlope);
                } else {
                    std::int32_t following;
                    do {
                        xMax = FloorInt(hull[rightEnd].x);
                        rightEnd = wrapUp(rightEnd);
                        following = FloorInt(hull[rightEnd].x);
                    } while (xMax < following);
                }
            } else {
                xMax = FloorInt(rightSlope < 0.0f ? rightX - rightSlope : hull[rightEnd].x);
                float startX;
                do {
                    rightStart = rightEnd;
                    rightEnd = wrapUp(rightStart);
                    startX = hull[rightStart].x;
                    if (xMax < FloorInt(startX)) {
                        xMax = FloorInt(startX);
                    }
                } while (y == FloorInt(hull[rightEnd].y));
                rightSlope = (hull[rightEnd].x - hull[rightStart].x) / (hull[rightEnd].y - hull[rightStart].y);
                rightX = EdgeStart(startX, hull[rightStart].y, rightSlope);
                if (0.0f <= rightSlope && xMax < FloorInt(rightX)) {
                    xMax = FloorInt(rightX);
                }
            }
        } else {
            xMax = FloorInt(rightSlope < 0.0f ? rightX - rightSlope : rightX);
        }
    }
}

}
