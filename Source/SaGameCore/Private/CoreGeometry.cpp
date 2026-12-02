#include "CoreGeometry.h"

#include <cmath>

namespace sa {

bool RectBounds::IsFlipped() const { // 0x404190
    return left > right || bottom > top;
}

RectBounds& RectBounds::Restrict(const RectBounds& bounds) { // 0x404200
    if (bounds.left < left) left = bounds.left;
    if (bounds.right > right) right = bounds.right;
    if (bounds.bottom < bottom) bottom = bounds.bottom;
    if (bounds.top > top) top = bounds.top;
    return *this;
}

void RectBounds::Resize(float xMargin, float yMargin) { // 0x404260
    left -= xMargin;
    right += xMargin;
    bottom -= yMargin;
    top += yMargin;
}

bool RectBounds::Contains(Point2 point) const { // 0x404290
    // The original rejects ordered comparisons outside each edge.
    return !(point.x < left || point.x > right || point.y < bottom || point.y > top);
}

bool RectBounds::Contains(Point2 point, float margin) const { // 0x4042D0
    auto expanded = *this;
    expanded.Resize(margin, margin);
    return expanded.Contains(point);
}

void RectBounds::SetFromCenter(Point2 point, float halfExtent) { // 0x43E020
    *this = {point.x - halfExtent, point.y - halfExtent, point.x + halfExtent, point.y + halfExtent};
}

Point2 RectBounds::Center() const { // 0x43E050
    return {(right + left) * 0.5f, (bottom + top) * 0.5f};
}

float Magnitude2D(Vector3 value) { // 0x406D50
    return std::sqrt(value.x * value.x + value.y * value.y);
}

Vector3 VectorSum(Vector3 a, Vector3 b) { // 0x40FDD0
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vector3 VectorDifference(Vector3 a, Vector3 b) { // 0x40FE00
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vector3 VectorCross(Vector3 a, Vector3 b) { // 0x70F890
    const float yz = a.y * b.z, zy = a.z * b.y;
    const float zx = a.z * b.x, xz = a.x * b.z;
    const float xy = a.x * b.y, yx = a.y * b.x;
    return {yz - zy, zx - xz, xy - yx};
}

}
