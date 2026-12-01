#pragma once

#include "ColModel.h"
#include "SaCoreExport.h"

#include <array>
#include <bitset>
#include <cstdint>

namespace sa {

// CMatrix rows: the model's x, y and z axes and position in world space.
struct Matrix {
    Vector3 right{1, 0, 0};
    Vector3 forward{0, 1, 0};
    Vector3 up{0, 0, 1};
    Vector3 position{};
};

// Invert (0x59B920): transposed rotation and -(position . axis), for orthonormal matrices.
SA_CORE_API Matrix Invert(const Matrix& m);
// operator*(CMatrix, CVector) (0x59C890) and Multiply3x3 (0x59C790).
SA_CORE_API Vector3 TransformPoint(const Matrix& m, const Vector3& v);
SA_CORE_API Vector3 Multiply3x3(const Matrix& m, const Vector3& v);
// operator*(CMatrix, CMatrix) (0x59BE30): a * b, b applied first.
SA_CORE_API Matrix Multiply(const Matrix& a, const Matrix& b);

struct LineSegment {
    Vector3 start{};
    Vector3 end{};
};

// CColPoint without its unused padding. lightingA is left as the caller set it, as the
// line tests do not write it.
struct ColPoint {
    Vector3 point{};
    Vector3 normal{};
    std::uint8_t surfaceA{}, pieceA{}, lightingA{};
    std::uint8_t surfaceB{}, pieceB{}, lightingB{};
    float depth{};
};

// CStoredCollPoly: the world-space triangle a vertical line hit.
struct StoredCollPoly {
    std::array<Vector3, 3> vertices{};
    bool valid{};
    std::uint8_t light{};
};

// The see-through and shoot-through bits of SurfaceInfos_c (surfinfo.dat), per material.
struct SurfaceFilters {
    std::bitset<256> seeThrough;
    std::bitset<256> shootThrough;
};

// CColTrianglePlane::Set (0x411660).
SA_CORE_API ColTrianglePlane MakeTrianglePlane(const std::vector<ColVertex>& vertices, const ColTriangle& triangle);
// CCollision::CalculateTrianglePlanes (0x416330), without the LRU cache of planes.
SA_CORE_API void CalculateTrianglePlanes(ColModel& model);

// CCollision line primitives, in model space.
SA_CORE_API bool TestLineBox(const LineSegment& line, const Vector3& min, const Vector3& max);            // 0x412C70
SA_CORE_API bool ProcessLineSphere(const LineSegment& line, const ColSphere& sphere, ColPoint& point,
                                   float& maxTouchDistance);                                           // 0x412AA0
SA_CORE_API bool ProcessLineBox(const LineSegment& line, const ColBox& box, ColPoint& point,
                                float& maxTouchDistance);                                              // 0x413100
SA_CORE_API bool ProcessLineTriangle(const LineSegment& line, const std::vector<ColVertex>& vertices,
                                     const ColTriangle& triangle, const ColTrianglePlane& plane,
                                     ColPoint& point, float& maxTouchDistance,
                                     StoredCollPoly* poly = nullptr);                                  // 0x4140F0

// CCollision sphere primitives, in one space.
SA_CORE_API bool TestSphereBox(const ColSphere& sphere, const Vector3& min, const Vector3& max);           // 0x4120C0
SA_CORE_API bool TestSphereSphere(const ColSphere& a, const ColSphere& b);                                // 0x411E70
// 0x416450: maxTouchDistance holds the squared touch distance of the nearest hit so far.
SA_CORE_API bool ProcessSphereSphere(const ColSphere& a, const ColSphere& b, ColPoint& point,
                                     float& maxTouchDistance);

// 0x412130: maxTouchDistance holds the squared distance; a centre inside the box sets it to 0.
SA_CORE_API bool ProcessSphereBox(const ColSphere& sphere, const ColBox& box, ColPoint& point,
                                  float& maxTouchDistance);

// 0x4165B0: does the sphere reach the triangle?
SA_CORE_API bool TestSphereTriangle(const ColSphere& sphere, const std::vector<ColVertex>& vertices,
                                    const ColTriangle& triangle, const ColTrianglePlane& plane);

// 0x416BA0: maxTouchDistance holds the squared distance to the nearest point. lightingB
// is left as the caller set it, as in the original.
SA_CORE_API bool ProcessSphereTriangle(const ColSphere& sphere, const std::vector<ColVertex>& vertices,
                                       const ColTriangle& triangle, const ColTrianglePlane& plane,
                                       ColPoint& point, float& maxTouchDistance);

// CCollision::ProcessColModels (0x4185C0): model A (placed by transformA) against model B.
// Writes up to 31 sphere contact points (world space) and returns their count; for each of
// A's lines writes lineContacts[i] and lowers lineTouch[i] (line fractions). A's disks are
// not supported (no COL file uses them).
SA_CORE_API int ProcessColModels(const Matrix& transformA, ColModel& modelA, const Matrix& transformB,
                                 ColModel& modelB, std::array<ColPoint, 32>& sphereContacts,
                                 ColPoint* lineContacts, float* lineTouch, bool returnAllCollisions);

// CCollision::ProcessLineOfSight (0x417950) and ProcessVerticalLine (0x417BF0): a world
// line against a model placed by transform. maxTouchDistance is the line fraction of the
// nearest hit so far; on a nearer hit it is lowered and point is set in world space.
SA_CORE_API bool ProcessLineOfSight(const LineSegment& line, const Matrix& transform, ColModel& model,
                                    ColPoint& point, float& maxTouchDistance, bool seeThroughCheck = false,
                                    bool shootThroughCheck = false, const SurfaceFilters* surfaces = nullptr);
SA_CORE_API bool ProcessVerticalLine(const LineSegment& line, const Matrix& transform, ColModel& model,
                                     ColPoint& point, float& maxTouchDistance, bool seeThroughCheck = false,
                                     StoredCollPoly* poly = nullptr, const SurfaceFilters* surfaces = nullptr);

}
