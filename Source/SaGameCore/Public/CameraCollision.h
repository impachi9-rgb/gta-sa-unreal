#pragma once

#include "CollisionWorld.h"
#include "FollowCamera.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <vector>

// The camera cone cast of gta_sa.exe 1.0 US over sa::CollisionWorld:
// CCollision::BuildCacheOfCameraCollision (0x41AC40) with CheckCameraCollisionBuildings
// (0x41A820) / Objects (0x41AB20) and SphereCastVsEntity (0x419F00), then
// CCollision::CameraConeCastVsWorldCollision (0x41B000), a search over the cache with
// SphereCastVsCaches (0x4181B0). Names follow gta-reversed; addresses and divergences are
// listed in docs/notes/camera-collision.ru.md.
namespace sa {

// One CColCacheEntry (16 bytes in the original). The first entry of each entity names it;
// the following entries of that entity have entity -1 (nullptr).
struct CameraColCacheEntry {
    enum Type : std::uint8_t { None = 0, Triangle = 1, Sphere = 2, Box = 3 };
    std::uint8_t type{};
    std::int32_t entity{-1};
    // A triangle index of 0x7FFF or more is the back face of triangle 0xFFFF - index.
    std::uint16_t triangle{}, sphere{}, box{};
};

// CCollision helpers of the sphere cast, in one space.
SA_CORE_API ColBox GetBoundingBoxFromTwoSpheres(const ColSphere& a, const ColSphere& b);          // 0x415230
SA_CORE_API bool SphereCastVsBBox(const ColSphere& a, const ColSphere& b, const Vector3& min,
                                  const Vector3& max);                                            // 0x415590
SA_CORE_API bool SphereCastVsSphere(const ColSphere& a, const ColSphere& b, const ColSphere& sphere); // 0x417F20
SA_CORE_API int GetPrincipleAxis(const Vector3& normal);                                          // 0x4156D0
SA_CORE_API bool PointInPoly(const Vector3& point, const Vector3& normal,
                             const std::array<Vector3, 3>& vertices);                             // 0x415730
SA_CORE_API float ClosestSquaredDistanceBetweenFiniteLines(const Vector3& point, const Vector3& a, const Vector3& b,
                                                           const Vector3& velocity,
                                                           float velocitySquared);                // 0x415A40
SA_CORE_API bool SphereCastVersusVsPoly(const ColSphere& a, const ColSphere& b,
                                        const std::vector<ColVertex>& vertices, const ColTriangle& triangle,
                                        const ColTrianglePlane& plane);                           // 0x415CF0

// The CameraCollisionWorld callback of sa::FollowCamera over a CollisionWorld. The two
// caches, the cache count and the other CCollision statics of the original are members,
// so several instances may run side by side (each over its own or a shared world).
class SA_CORE_API CameraCollision final : public CameraCollisionWorld {
public:
    static constexpr std::size_t kCacheSize = 100;  // the original's stack arrays
    using Cache = std::array<CameraColCacheEntry, kCacheSize>;

    explicit CameraCollision(CollisionWorld& world) : world_(world) {}

    // CCollision::bCamCollideWithVehicles / Objects / Buildings / Peds (0x8A5B14..17, all set
    // in the image). The vehicle cameras switch objects and peds off above 0.2 of speed
    // (VehicleModeSpecialCases), the ped cameras on again. The world holds no vehicles; peds
    // are not tested by the cone cast, so collideWithPeds is only kept.
    bool collideWithBuildings{true};
    bool collideWithVehicles{true};
    bool collideWithObjects{true};
    bool collideWithPeds{true};
    // CCollision::relVelCamCollisionVehiclesSqr (0x8A5B18): the relative speed below which
    // CheckCameraCollisionVehicles ignores a vehicle (not ported, the lists are empty).
    float vehicleRelativeSpeed{0.0100000007f};
    // CCamera::m_pExtraEntity[0..m_nExtraEntitiesCount): entities (world indices) the cast
    // ignores, such as the object the player holds (CameraGenericModeSpecialCases 0x50CD30).
    std::vector<std::int32_t> extraEntitiesToIgnore;
    // When set, the cast reads gCurCamColVars from the camera (CameraToIgnoreThisObject
    // depends on it) into CollisionWorld::cameraCollisionVars, and on a hit writes
    // gLastRadiusUsedInCollisionPreventionOfCamera into its state as the original does.
    FollowCamera* camera{};

    // CCollision::CameraConeCastVsWorldCollision (0x41B000).
    bool CameraConeCastVsWorldCollision(const ColSphere& lookAt, const ColSphere& camera, float& distance,
                                        float minDistance) override;
    // CCamera::CameraVehicleModeSpecialCases (0x50CDE0).
    void VehicleModeSpecialCases(const Vector3& moveSpeed, std::int32_t towedEntity) override;
    void PedModeSpecialCases() override;
    void ClearExtraEntities() override { extraEntitiesToIgnore.clear(); }

    // CCollision::BuildCacheOfCameraCollision (0x41AC40): fills Cache() and CacheCount().
    // Returns whether anything was cached.
    bool BuildCacheOfCameraCollision(const ColSphere& a, const ColSphere& b);
    // CCollision::SphereCastVsCaches (0x4181B0): tests the in entries against a sphere moved
    // by velocity and copies the hits (in the same format) to out.
    bool SphereCastVsCaches(const ColSphere& sphere, const Vector3& velocity, std::int32_t inCount,
                            const Cache& in, std::int32_t& outCount, Cache& out);

    const Cache& BuiltCache() const { return caches_[0]; }
    std::int32_t CacheCount() const { return cacheCount_; }     // gColCacheNumEntries 0x9655D8
    float LastRadiusUsed() const { return lastRadiusUsed_; }   // 0xB6EC6C after a hit
    // The sector range of the last BuildCacheOfCameraCollision (gnLeft, gnBottom, gnRight,
    // gnTop: 0x96559C, 0x965598, 0x965594, 0x965590).
    std::int32_t left{}, bottom{}, right{}, top{};

private:
    bool CheckBuildings(std::int32_t x, std::int32_t y, const ColSphere& bound, const ColSphere& a,
                        const ColSphere& b);
    bool CheckObjects(std::int32_t x, std::int32_t y, const ColSphere& bound, const ColSphere& a,
                      const ColSphere& b);
    bool BoundSphereTouches(const ColSphere& bound, std::int32_t index);
    bool SphereCastVsEntity(const ColSphere& a, const ColSphere& b, std::int32_t index);
    bool IsExtraEntityToIgnore(std::int32_t index) const;

    CollisionWorld& world_;
    std::array<Cache, 2> caches_{};
    std::int32_t cacheCount_{};
    bool tryDoubleSidedCollision_{};  // gbTryDoubleSidedCollision 0x9655E4
    float lastRadiusUsed_{};
};

}
