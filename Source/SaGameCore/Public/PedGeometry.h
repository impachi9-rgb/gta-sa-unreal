#pragma once

// CPedGeometryAnalyser as a ped walking round a car or an object uses it (gta_sa.exe 1.0 US;
// docs/notes/ped-avoidance.ru.md). Ported from the executable's instructions; gta-reversed
// (source/game_sa/PedGeometryAnalyser.cpp) served as a name map only: its corner, closest
// point and route code is rewritten and does not compute what the executable does.

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>

namespace sa::pedgeometry {

// CPedGeometryAnalyser::ms_fPedNominalRadius (0x8D22B0): the box is grown by it. The callers
// below set 0.175 (0x5F3DE6) or 0.7 (CTaskComplexWalkRoundCar::ComputeRouteRoundBigCar) for a
// while and put it back.
constexpr float kPedNominalRadius = 0.35f;

// What the geometry reads of a CEntity: its matrix, the type, and its model's CColModel
// (bounding box, bounding sphere radius, and for an object over 6 m tall its boxes and spheres).
struct Entity {
    Matrix matrix;
    const ColModel* model{};
    bool object{};           // m_nType == ENTITY_TYPE_OBJECT
};

using Corners = std::array<Vector3, 4>;

struct Planes {
    std::array<Vector3, 4> normals{};
    std::array<float, 4> d{};
};

// CPointRoute: at most 8 points.
struct PointRoute {
    std::int32_t count{};
    std::array<Vector3, 8> points{};
    void Add(const Vector3& p) {
        if (count < 8) points[static_cast<std::size_t>(count++)] = p;
    }
};

// CVector::FromMultiply (0x59C670): the matrix times the point, plus its position.
SA_CORE_API Vector3 FromMultiply(const Matrix& m, const Vector3& v);
// CVector::NormaliseAndMag (0x59C970): the length as 1 / (1 / sqrt).
SA_CORE_API float NormaliseAndMag(Vector3& v);

// ComputeEntityBoundingBoxCornersUncached (0x5F1FA6, entered through 0x5F1FA0): the box of
// the model around z, grown by radius, its four corners in the xy plane at height z. The
// interior manager's boxes of temporary buildings (InteriorManager_c::GetBoundingBox) are
// not ported: such entities are never passed here.
SA_CORE_API Corners BoundingBoxCorners(float z, const Entity& entity, float radius = kPedNominalRadius);
// The public entry 0x5F3650 delegates to the same corner body above.
// 0x5F3640: physical velocity passed explicitly; ped pose is already resolved by the caller.
SA_CORE_API std::int32_t PedHitSide(const Matrix& ped, const Vector3& physicalVelocity);
SA_CORE_API Planes BoundingBoxSegmentPlanes(float z, const Entity& entity, float radius = kPedNominalRadius); // 0x5F36A0
SA_CORE_API Vector3 BoundingBoxCentre(float z, const Entity& entity, float radius = kPedNominalRadius); // 0x5F3B40
SA_CORE_API bool LiesInsideBoundingBox(const Vector3& pedPosition, const Vector3& point,
    const Entity& entity, float radius = kPedNominalRadius); // 0x5F3880
SA_CORE_API bool IsEntityBlockingTarget(const Entity& entity, const Vector3& point, float targetRadius,
    float radius = kPedNominalRadius); // 0x5F3970
// ComputeEntityBoundingBoxCentreUncached (0x5F1600).
SA_CORE_API Vector3 BoundingBoxCentre(float z, const Corners& corners);
// ComputeEntityBoundingBoxPlanesUncached (0x5F1670): the four side planes, normals outwards.
SA_CORE_API Planes BoundingBoxPlanes(const Corners& corners);
// ComputeEntityBoundingBoxSegmentPlanesUncached (0x5F1750): the planes through the centre and
// each corner.
SA_CORE_API Planes BoundingBoxSegmentPlanes(const Corners& corners, const Vector3& centre);
// ComputeEntityHitSide (0x5F1450): the side between the segment planes the point lies in.
SA_CORE_API std::int32_t HitSide(const Vector3& point, const Planes& segmentPlanes);
// ComputeEntityHitSide (0x5F3AC0): of an entity, at the point's height.
SA_CORE_API std::int32_t HitSide(const Vector3& point, const Entity& entity, float radius = kPedNominalRadius);
// 0x5F3BC0 resolves the ped's position and delegates to the same HitSide(point, entity).
// ComputeClosestSurfacePoint (0x5F2C10): the nearest point of the corners' edges, else of the
// corners themselves. Returns false when no point is nearer than FLT_MAX.
SA_CORE_API bool ClosestSurfacePoint(const Vector3& point, const Corners& corners, Vector3& out);
// ComputeClosestSurfacePoint (0x5F36F0 and, at the ped's position, 0x5F3B70).
SA_CORE_API bool ClosestSurfacePoint(const Vector3& point, const Entity& entity, Vector3& out,
                                     float radius = kPedNominalRadius);
// ComputeEntityBoundingSphere (0x5F3C20): around the box centre at the ped's height, the
// farthest corner times 1.1.
SA_CORE_API ColSphere BoundingSphere(float pedZ, const Entity& entity, float radius = kPedNominalRadius);
// CGeneral::SolveQuadratic (0x53CE30).
SA_CORE_API bool SolveQuadratic(float a, float b, float c, float& out1, float& out2);
// CColSphere::IntersectRay (0x40FF20).
SA_CORE_API bool IntersectRay(const ColSphere& sphere, const Vector3& origin, const Vector3& dir, Vector3& out1,
                              Vector3& out2);

// GetIsLineOfSightClear (0x5F5A36, entered through 0x5F5A30): whether the way from the ped to
// the target misses the entity's box; when not, the length of the way inside it.
SA_CORE_API bool IsLineOfSightClear(const Vector3& pedPosition, const Vector3& target, const Entity& entity,
                                    float& outLength);

// What CWorld::ProcessLineOfSight(start, end, ..., buildings, vehicles, peds, objects) of the
// route check found (0x5F5045): nothing, the ped or the entity itself (ignored), or another
// entity, described as far as the route reads it.
struct LineHit {
    bool hit{};
    bool selfOrEntity{};        // the hit is the ped or the entity the route goes round
    std::int32_t id{-1};        // identity, compared between the two sides' blockers
    bool ped{};                 // m_nType == ENTITY_TYPE_PED
    std::int32_t moveState{};   // CPed::m_nMoveState (PEDMOVE_STILL is 1)
    Vector3 forward{};          // the hit ped's matrix forward
    float boundRadius{};        // the hit entity's CColModel bounding sphere radius
};
using LineOfSight = std::function<LineHit(const Vector3& start, const Vector3& end)>;

// ComputeRouteRoundEntityBoundingBox (0x5F3DD0): the corner points from `from` to `to` round
// the entity's box. forceDirection 0 picks the side whose lines are clear (or the shorter), 1
// the left list, 2 the right. Returns 0 when no route is needed or found, else the side taken.
// The route holds the corners only: `to` is dropped at the end, as in the executable.
// `radius` is ms_fPedNominalRadius as the caller set it (0.7 for CTaskComplexWalkRoundObject,
// 0x6551E0); the first test runs at 0.175 whatever it is.
SA_CORE_API std::int32_t RouteRoundEntityBoundingBox(const Vector3& pedPosition, const Vector3& from,
                                                     const Entity& entity, const Vector3& to, PointRoute& route,
                                                     std::int32_t forceDirection, const LineOfSight& lineOfSight,
                                                     float radius = kPedNominalRadius);
// 0x5F6110: start at the ped's resolved current position.
SA_CORE_API std::int32_t RouteRoundEntityBoundingBox(const Vector3& pedPosition, const Entity& entity,
    const Vector3& to, PointRoute& route, std::int32_t forceDirection, const LineOfSight& lineOfSight,
    float radius = kPedNominalRadius);

} // namespace sa::pedgeometry
