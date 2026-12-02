#pragma once

#include "TimeCycle.h" // Vector3

namespace sa {

struct Point2 {
    float x{}, y{};
};

struct SA_CORE_API RectBounds {
    float left{}, bottom{}, right{}, top{};

    bool IsFlipped() const;
    RectBounds& Restrict(const RectBounds& bounds);
    void Resize(float xMargin, float yMargin);
    bool Contains(Point2 point) const;
    bool Contains(Point2 point, float margin) const;
    void SetFromCenter(Point2 point, float halfExtent);
    Point2 Center() const;
};

SA_CORE_API float Magnitude2D(Vector3 value);
SA_CORE_API Vector3 VectorSum(Vector3 a, Vector3 b);
SA_CORE_API Vector3 VectorDifference(Vector3 a, Vector3 b);
SA_CORE_API Vector3 VectorCross(Vector3 a, Vector3 b);

}
