#include "Cutscene.h"

#include "FollowCameraMath.h"

#include <cmath>
#include <cstdint>

// CCam::Process_FlyBy (0x5B25F0) and its spline evaluators (0x5B2090, 0x5B2330) from the
// gta_sa.exe 1.0 US disassembly. gta-reversed has no body for them. Float operations are
// rounded like x87 with the precision control at 24 bits; fsin/fcos are rounded once when
// stored.
namespace sa {

namespace {

constexpr float kThousand = 1000.0f;             // 0x858C4C
constexpr float kThreshold = 32.0f;              // 0x8D0F80: a segment this short (ms) is a cut
constexpr float kStepToSeconds = 0.02f;          // 0x858B38
constexpr float kDegToRad = std::bit_cast<float>(0x3C8EFA35u); // 0x8595EC
constexpr float kHalfPi = follow_camera::kHalfPi;               // 0x858FE4

// _ftol2 (0x821B40): truncate through 64 bits, keep the low word.
std::uint32_t Ftol(float value) {
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
}

// The exe reads past an array where the data runs out; the port reads 0 there.
float At(const std::vector<float>& a, std::int64_t index) {
    return index >= 0 && index < static_cast<std::int64_t>(a.size()) ? a[static_cast<std::size_t>(index)] : 0.0f;
}

std::uint32_t Count(const std::vector<float>& a) { return Ftol(At(a, 0)); }

// The index loops of Process_FlyBy: step on while the key's time since the first key is
// not after `time`. The exe has no bound; the port stops at the last key.
void Advance(const std::vector<float>& a, float time, std::int32_t& index, std::int32_t stride, bool& cut) {
    const std::int64_t last = 1 + static_cast<std::int64_t>(stride) * (static_cast<std::int64_t>(Count(a)) - 1);
    while (index < last && !((At(a, index) - At(a, 1)) * kThousand > time)) {
        // The port's cut flag: the key passed comes at most 32 ms after the one before it.
        if ((At(a, index) - At(a, index - stride)) * kThousand <= kThreshold) {
            cut = true;
        }
        index += stride;
    }
}

}

void SplineScalar(Vector3& out, const std::vector<float>& a, float time, std::int32_t& index) {
    const std::uint32_t n = Count(a);
    const float lastTime = At(a, 4 * static_cast<std::int64_t>(n) - 3) * kThousand;
    if (time < lastTime) {
        const float segment = (At(a, index) - At(a, index - 4)) * kThousand;
        bool inRange = true;
        if (static_cast<std::uint32_t>(index - 1) >> 2 > n) {
            index = static_cast<std::int32_t>(n * 4 - 3);
            inRange = false;
        }
        if (segment <= kThreshold && inRange) {
            index += 4;
            if (static_cast<std::uint32_t>(index - 1) >> 2 > n) {
                index = static_cast<std::int32_t>(n * 4 - 3);
            }
        }
    }
    float u = (time - At(a, index - 4) * kThousand) / ((At(a, index) - At(a, index - 4)) * kThousand);
    if (u > 1.0f) {
        u = 1.0f;
    } else if (u < 0.0f) {
        u = 0.0f;
    }
    if (time > lastTime) {
        u = 1.0f;
    }
    const float a1 = 1.0f - u;
    const float a2 = a1 * a1;
    const float a3 = a2 * a1;
    const float p0 = At(a, index - 3), p1 = At(a, index - 1), p2 = At(a, index + 2), p3 = At(a, index + 1);
    if (p1 == p0) {
        out.x = (p3 - p0) * u + p0;
        return;
    }
    const float x = p3 * u + p2 * a1 * 3.0f;
    const float y = x * u + p1 * a2 * 3.0f;
    out.x = y * u + a3 * p0;
}

void SplinePoint(Vector3& out, const std::vector<float>& a, float time, std::int32_t& index, const Vector3& offset) {
    const std::uint32_t n = Count(a);
    // The segment length before any index change stays on the x87 stack and divides below.
    const float segment = (At(a, index) - At(a, index - 10)) * kThousand;
    const float lastTime = At(a, 10 * static_cast<std::int64_t>(n) - 9) * kThousand;
    if (time < lastTime) {
        bool inRange = true;
        if (static_cast<std::uint32_t>(index - 1) / 10 > n) {
            index = static_cast<std::int32_t>(2 * (5 * n - 5) + 1);
            inRange = false;
        }
        if (segment <= kThreshold && inRange) {
            index += 10;
            if (static_cast<std::uint32_t>(index - 1) / 10 > n) {
                index = static_cast<std::int32_t>(2 * (5 * n - 5) + 1);
            }
        }
    }
    float u = (time - At(a, index - 10) * kThousand) / segment;
    if (u > 1.0f) {
        u = 1.0f;
    } else if (u < 0.0f) {
        u = 0.0f;
    }
    if (time > lastTime) {
        u = 1.0f;
    }
    const Vector3 p0{At(a, index - 9), At(a, index - 8), At(a, index - 7)};
    const Vector3 p3{At(a, index + 1), At(a, index + 2), At(a, index + 3)};
    const Vector3 c{At(a, index - 3), At(a, index - 2), At(a, index - 1)};
    const Vector3 d{At(a, index + 4), At(a, index + 5), At(a, index + 6)};
    if (c.x == p0.x && c.y == p0.y && c.z == p0.z) {
        out = {(p3.x - p0.x) * u + p0.x, (p3.y - p0.y) * u + p0.y, (p3.z - p0.z) * u + p0.z};
    } else {
        const float u2 = u * u;
        const float u3 = u2 * u;
        const float a1 = 1.0f - u;
        const float a2 = a1 * a1;
        const float a3 = a2 * a1;
        const float au2 = a1 * u2;
        const float ua2 = u * a2;
        out.x = (au2 * d.x + ua2 * c.x) * 3.0f + u3 * p3.x + a3 * p0.x;
        out.y = (au2 * d.y + ua2 * c.y) * 3.0f + u3 * p3.y + a3 * p0.y;
        out.z = (ua2 * c.z + au2 * d.z) * 3.0f + u3 * p3.z + a3 * p0.z;
    }
    out.x = offset.x + out.x;
    out.y = offset.y + out.y;
    out.z = offset.z + out.z;
}

void FlyByCamera::Start(const Vector3& offset) {
    cutsceneOffset = offset;
    cutsceneFinished = false;
    startingSpline = false;
    positionAlongSpline = 0.0f;
}

void FlyByCamera::Process(const CutscenePathSplines& splines, float timeStepNonClipped) {
    if (cutsceneFinished) {
        return;
    }
    const auto& fovArray = splines.arrays[0];
    const auto& rollArray = splines.arrays[1];
    const auto& positionArray = splines.arrays[2];
    const auto& targetArray = splines.arrays[3];
    up = {0.0f, 0.0f, 1.0f};
    cut = !startingSpline;
    if (!startingSpline) {
        timeElapsedFloat = 0.0f;
        const std::uint32_t n = Count(positionArray);
        finishTime = Ftol(At(positionArray, 10 * static_cast<std::int64_t>(n) - 9) * kThousand);
        fovIndex = rollIndex = 5;
        targetIndex = positionIndex = 11;
        startingSpline = true;
        fovValue.x = fovValue.y = At(fovArray, 2);
    } else {
        timeElapsedFloat = timeStepNonClipped * kStepToSeconds * kThousand + timeElapsedFloat;
    }
    // ftol, then the unsigned value as a float; the finish time the same way.
    const float time = static_cast<float>(Ftol(timeElapsedFloat));
    const float finish = static_cast<float>(finishTime);
    Vector3 roll;
    if (time < finish) {
        positionAlongSpline = time / finish;
        // The evaluators step over a segment of at most 32 ms themselves: a moved index is a cut.
        Advance(positionArray, time, positionIndex, 10, cut);
        std::int32_t evaluated = positionIndex;
        SplinePoint(source, positionArray, time, positionIndex, cutsceneOffset);
        cut = cut || positionIndex != evaluated;
        Advance(targetArray, time, targetIndex, 10, cut);
        evaluated = targetIndex;
        SplinePoint(front, targetArray, time, targetIndex, cutsceneOffset);
        cut = cut || targetIndex != evaluated;
        Advance(rollArray, time, rollIndex, 4, cut);
        SplineScalar(roll, rollArray, time, rollIndex);
        const double angle = roll.x * kDegToRad + kHalfPi;
        up.x = static_cast<float>(std::cos(angle));
        up.z = static_cast<float>(std::sin(angle));
        Advance(fovArray, time, fovIndex, 4, cut);
        SplineScalar(fovValue, fovArray, time, fovIndex);
    } else {
        positionIndex = static_cast<std::int32_t>(2 * (5 * (Count(positionArray) - 1)) + 1);
        targetIndex = static_cast<std::int32_t>(2 * (5 * (Count(targetArray) - 1)) + 1);
        rollIndex = static_cast<std::int32_t>(Count(rollArray) * 4 - 3);
        fovIndex = static_cast<std::int32_t>(Count(fovArray) * 4 - 3);
        SplinePoint(source, positionArray, time, positionIndex, cutsceneOffset);
        SplinePoint(front, targetArray, time, targetIndex, cutsceneOffset);
        SplineScalar(roll, rollArray, time, rollIndex);
        const double angle = roll.x * kDegToRad + kHalfPi;
        up.x = static_cast<float>(std::cos(angle));
        up.z = static_cast<float>(std::sin(angle));
        SplineScalar(fovValue, fovArray, time, fovIndex);
        positionAlongSpline = 1.0f;
        positionIndex = targetIndex = rollIndex = fovIndex = 0;
    }
    lookAt = front;
    front = {front.x - source.x, front.y - source.y, front.z - source.z};
    follow_camera::Normalise(front);
    const Vector3 side = follow_camera::Cross(up, front);
    up = follow_camera::Cross(front, side);
    follow_camera::Normalise(up);
    fov = fovValue.x;
}

void FlyByCamera::Finish() {
    timeElapsedFloat = static_cast<float>(finishTime) * 100.0f / 100.0f;
    positionAlongSpline = 1.0f;
    cutsceneFinished = true;
}

}
