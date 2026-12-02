#include "Curves.h"

#include <bit>
#include <cmath>

// The x87 runs at precision control 24, so every sum, product and quotient is a float; fsin and
// fcos leave their results at full width, and the operation that follows rounds once.
namespace sa {
void Curves::TestCurves() {
    // 0x43C600: no gameplay state or calls.
}
namespace {

constexpr float kPi = 3.1415927f;
constexpr float kTwoPi = 6.2831855f;
const float kThird = std::bit_cast<float>(0x3EAAAAAAu);          // 0x8594EC
const float kOverPointSeven = std::bit_cast<float>(0x3FB6DB6Eu); // 0x8594E8: 1 / 0.7
const float kOverTwoPi = std::bit_cast<float>(0x3E22F983u);      // 0x8594F0

}

float DistToMathematicalLine2D(float lineX, float lineY, float dirX, float dirY, float pointX, float pointY) {
    const float px = pointX - lineX, py = pointY - lineY;
    const float dot = px * dirX + py * dirY;
    const float squared = (py * py + px * px) - dot * dot;
    return squared > 0.0f ? std::sqrt(squared) : 0.0f;
}

float Curves::DistForLineToCrossOtherLine(float baseX, float baseY, float dirX, float dirY, float otherBaseX,
                                          float otherBaseY, float otherDirX, float otherDirY) {
    const float cross = dirX * otherDirY - dirY * otherDirX;
    if (cross == 0.0f) {
        return -1.0f;
    }
    const float distance = (baseX - otherBaseX) * otherDirY - (baseY - otherBaseY) * otherDirX;
    return distance * (-1.0f / cross);
}

float Curves::CalcSpeedVariationInBend(const Vector3& start, const Vector3& end, float startDirX, float startDirY,
                                       float endDirX, float endDirY) {
    const float dot = startDirX * endDirX + startDirY * endDirY;
    if (!(dot > 0.0f)) {
        return kThird;
    }
    if (dot > 0.7f) {
        const float toLine = DistToMathematicalLine2D(end.x, end.y, endDirX, endDirY, start.x, start.y);
        const float dx = start.x - end.x, dy = start.y - end.y;
        return toLine / std::sqrt(dx * dx + dy * dy) * kThird;
    }
    return (1.0f - dot * kOverPointSeven) * kThird;
}

float Curves::CalcSpeedScaleFactor(const Vector3& start, const Vector3& end, float startDirX, float startDirY,
                                   float endDirX, float endDirY) {
    const float variation = CalcSpeedVariationInBend(start, end, startDirX, startDirY, endDirX, endDirY);
    const float a = startDirX * endDirY, b = startDirY * endDirX;
    const float cross = a - b;
    const float first = cross == 0.0f
        ? -1.0f : ((start.x - end.x) * endDirY - (start.y - end.y) * endDirX) * (-1.0f / cross);
    const float back = -b - -a;
    const float second = back == 0.0f
        ? -1.0f : ((end.x - start.x) * startDirY - (end.y - start.y) * startDirX) * (-1.0f / back);
    if (first > 0.0f && second > 0.0f) {
        float bend = first < second ? first : second;
        if (5.0f < bend) {
            bend = 5.0f;
        }
        const float straightFirst = first - bend;
        const float straightSecond = second - bend;
        return bend + bend + straightSecond + straightFirst;
    }
    const float dx = start.x - end.x, dy = start.y - end.y;
    return std::sqrt(dx * dx + dy * dy) / (1.0f - variation) + 0.0f + 0.0f;
}

float Curves::CalcCorrectedDist(float current, float total, float speedVariation, float& interpolation) {
    if (total < 0.00001f) {
        interpolation = 0.5f;
        return 0.0f;
    }
    const float ratio = current / total;
    const float half = kPi * ratio;
    interpolation = 0.5f - static_cast<float>(std::cos(static_cast<double>(half)) * 0.5);
    const float turn = ratio * kTwoPi;
    const float wave = static_cast<float>(std::sin(static_cast<double>(turn)) * static_cast<double>(total * kOverTwoPi));
    const float steady = (1.0f - (speedVariation + speedVariation) + 1.0f) * 0.5f * current;
    return wave * speedVariation + steady;
}

void Curves::CalcCurvePoint(const Vector3& start, const Vector3& end, const Vector3& startDir, const Vector3& endDir,
                            float time, std::int32_t traversalTimeInMs, Vector3& position, Vector3& speed) {
    if (!(time > 0.0f)) {
        time = 0.0f;
    } else if (!(time < 1.0f)) {
        time = 1.0f;
    }
    const float variation = CalcSpeedVariationInBend(start, end, startDir.x, startDir.y, endDir.x, endDir.y);
    // Where the ray from the start meets the line of the end, and the ray back from the end the
    // line of the start.
    const float cross = endDir.y * startDir.x - endDir.x * startDir.y;
    const float first = cross == 0.0f
        ? -1.0f : ((start.x - end.x) * endDir.y - (start.y - end.y) * endDir.x) * (-1.0f / cross);
    const float back = -(startDir.y * endDir.x) - -(startDir.x * endDir.y);
    const float second = back == 0.0f
        ? -1.0f : ((end.x - start.x) * startDir.y - (end.y - start.y) * startDir.x) * (-1.0f / back);
    float total;
    if (first > 0.0f && second > 0.0f) {
        float bend = first < second ? first : second;
        if (5.0f < bend) {
            bend = 5.0f;
        }
        const float straightFirst = first - bend;
        const float straightSecond = second - bend;
        const float both = bend + bend;
        total = both + straightSecond + straightFirst;
        const float along = total * time;
        if (along < straightFirst) {
            position = {along * startDir.x + start.x, along * startDir.y + start.y, along * startDir.z + start.z};
        } else if (both + straightFirst <= along) {
            const float past = along - total;
            position = {past * endDir.x + end.x, past * endDir.y + end.y, past * endDir.z + end.z};
        } else {
            const float inBend = (along - straightFirst) / both;
            const float rest = 1.0f - inBend;
            const Vector3 from{inBend * startDir.x * bend + (straightFirst * startDir.x + start.x),
                               inBend * startDir.y * bend + (straightFirst * startDir.y + start.y),
                               inBend * startDir.z * bend + (straightFirst * startDir.z + start.z)};
            const Vector3 to{end.x - straightSecond * endDir.x - rest * endDir.x * bend,
                             end.y - straightSecond * endDir.y - rest * endDir.y * bend,
                             end.z - straightSecond * endDir.z - rest * endDir.z * bend};
            position = {to.x * inBend + from.x * rest, to.y * inBend + from.y * rest, to.z * inBend + from.z * rest};
        }
    } else {
        const float dx = start.x - end.x, dy = start.y - end.y;
        const float distance = std::sqrt(dx * dx + dy * dy);
        const float stretched = distance / (1.0f - variation);
        float interpolation = 0.0f;
        const float current = CalcCorrectedDist(stretched * time, stretched, variation, interpolation);
        const Vector3 onFirst{current * startDir.x + start.x, current * startDir.y + start.y,
                              current * startDir.z + start.z};
        const float behind = current - distance;
        const Vector3 onSecond{behind * endDir.x + end.x, behind * endDir.y + end.y, behind * endDir.z + end.z};
        const float rest = 1.0f - interpolation;
        position = {onSecond.x * interpolation + rest * onFirst.x, onSecond.y * interpolation + onFirst.y * rest,
                    onSecond.z * interpolation + onFirst.z * rest};
        total = distance + 0.0f + 0.0f;
    }
    const float rest = 1.0f - time;
    const float seconds = static_cast<float>(traversalTimeInMs) * 0.001f;
    speed = {(time * endDir.x + rest * startDir.x) * total / seconds,
             (time * endDir.y + rest * startDir.y) * total / seconds, 0.0f};
}

}
