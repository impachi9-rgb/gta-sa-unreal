#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <functional>
#include <cstdint>
#include <vector>

namespace sa {

// CWorld's 120 x 120 grid of 50 m sectors over -3000..3000 and the collision queries that
// walk it. Buildings are kept per sector like CSector::m_buildings: an entity is added to
// every sector its CEntity::GetBoundRect overlaps, at the head of each list.
class SA_CORE_API CollisionWorld {
public:
    static constexpr int kSectors = 120;

    struct Building {
        std::int32_t model{};
        Matrix matrix;
        bool usesCollision{true};
    };

    // Models are referenced by index; the world keeps its own copies (planes are cached
    // on first use).
    std::int32_t AddModel(ColModel model);
    // CWorld::Add for a building (CEntity::Add with GetBoundRect). Big buildings live in
    // the LOD lists, which the collision queries do not scan, so callers leave them out.
    std::int32_t AddBuilding(const Building& building);

    // CWorld::ProcessVerticalLine: from origin down (or up) to z = distance, in the sector
    // containing origin.
    bool ProcessVerticalLine(const Vector3& origin, float distance, ColPoint& point, std::int32_t& entity,
                             bool seeThroughCheck = false, StoredCollPoly* poly = nullptr);
    // CWorld::ProcessLineOfSight (0x56BA00): the nearest hit along origin..target over the
    // sectors the line crosses, each entity tested once per query.
    bool ProcessLineOfSight(const Vector3& origin, const Vector3& target, ColPoint& point, std::int32_t& entity,
                            bool seeThroughCheck = false, bool shootThroughCheck = false);
    // The sectors ProcessLineOfSight visits, in its order (exposed for tests).
    static void ForEachLineSector(const Vector3& origin, const Vector3& target,
                                  const std::function<void(std::int32_t, std::int32_t)>& visit);

    // CWorld::FindGroundZFor3DCoord: the first surface below coord, down to z = -1000.
    float FindGroundZFor3DCoord(const Vector3& coord, bool* found = nullptr, std::int32_t* entity = nullptr);

    static std::int32_t SectorX(float x);
    static std::int32_t SectorY(float y);
    const std::vector<std::int32_t>& SectorBuildings(std::int32_t x, std::int32_t y) const;
    const Building& BuildingAt(std::int32_t index) const { return buildings_[static_cast<std::size_t>(index)]; }
    ColModel& Model(std::int32_t index) { return models_[static_cast<std::size_t>(index)]; }

    SurfaceFilters surfaces;

    // --- CWorld queries over every list (CollisionWorldQueries.cpp) ---

    // The entity type, which picks the list CEntity::Add / CPhysical::Add uses.
    enum class EntityKind : std::uint8_t { Building, Dummy, Object, Vehicle };

    // What CWorld::CameraToIgnoreThisObject (0x563F40) reads for a CObject.
    struct ObjectCamera {
        bool door{};               // CGarages::IsModelIndexADoor: model flags & 0x7800 == 0x3800
        std::uint8_t avoid{};      // CObjectInfo::m_nCameraAvoidObject (object.dat column K)
    };

    // The switches of the CWorld line, sphere and vertical queries. The queries do not walk
    // the vehicle lists (their ped, biker and tyre branches are not ported) and the world
    // holds no peds, so those switches do nothing.
    struct Query {
        bool buildings{true};
        bool vehicles{};
        bool peds{};
        bool objects{};
        bool dummies{};
        bool seeThroughCheck{};
        bool cameraIgnoreCheck{};  // CameraToIgnoreThisObject, on the object lists only
        bool shootThroughCheck{};
    };

    // CEntity::Add (0x5347D0) for a CDummyObject: the CSector dummy list, with the
    // rectangle clamped to the map as for buildings.
    std::int32_t AddDummy(const Building& dummy, ObjectCamera camera = {});
    // CPhysical::Add (0x544A30) for a CObject: the CRepeatSector object lists (16 x 16,
    // index & 15) over the unclamped GetBoundRect sectors.
    std::int32_t AddObject(const Building& object, ObjectCamera camera = {});
    // CPhysical::Add (0x544A30) for a CVehicle: the CRepeatSector vehicle lists (+0, 16 x 16,
    // index & 15) over the sectors of CPhysical::GetBoundRect (0x5449B0, the bounding sphere's
    // rectangle), y outer, x inner. The model is the vehicle's own CColModel (AddModel); the
    // host moves it with MutableMatrix and RemoveAndAddVehicle after each step of its physics.
    std::int32_t AddVehicle(const Building& vehicle);
    // A vehicle entity that CWorld::Remove took out (RemoveEntity) taken again by a new vehicle:
    // the slot is reused so the host's coming and going traffic does not grow the world.
    void ReplaceVehicle(std::int32_t index, const Building& vehicle);
    EntityKind KindAt(std::int32_t index) const;
    const std::vector<std::int32_t>& SectorDummies(std::int32_t x, std::int32_t y) const;
    const std::vector<std::int32_t>& RepeatSectorObjects(std::int32_t x, std::int32_t y) const;
    const std::vector<std::int32_t>& RepeatSectorVehicles(std::int32_t x, std::int32_t y) const;

    // CWorld::ProcessLineOfSight (0x56BA00) with ProcessLineOfSightSector (0x56B5E0) and
    // ProcessLineOfSightSectorList (0x566EE0). Reads and updates weaponSpreadRate as the
    // original does CWorld::fWeaponSpreadRate.
    bool ProcessLineOfSight(const Vector3& origin, const Vector3& target, ColPoint& point, std::int32_t& entity,
                            const Query& query);
    // CWorld::GetIsLineOfSightClear (0x56A490): true when nothing is hit along origin..target.
    bool GetIsLineOfSightClear(const Vector3& origin, const Vector3& target, const Query& query);
    // The sectors GetIsLineOfSightClear visits, in its order, until visit returns false.
    static bool ForEachClearSector(const Vector3& origin, const Vector3& target,
                                   const std::function<bool(std::int32_t, std::int32_t)>& visit);
    // CWorld::ProcessVerticalLine (0x5674E0): every chosen list of the origin's sector.
    bool ProcessVerticalLine(const Vector3& origin, float distance, ColPoint& point, std::int32_t& entity,
                             const Query& query, StoredCollPoly* poly = nullptr);
    // CWorld::ProcessVerticalLine_FillGlobeColPoints (0x567620): fills points (the original
    // gaTempSphereColPoints, at most 32) and count. Like the original it reports no entity.
    bool ProcessVerticalLineFillGlobeColPoints(const Vector3& origin, float distance, const Query& query,
                                               std::array<ColPoint, 32>& points, std::int32_t& count);
    // CWorld::FindGroundZForCoord (0x569660): from z = 1000 down to -1000 over buildings and
    // dummies; 20 without a hit.
    float FindGroundZForCoord(float x, float y);
    // CWorld::FindRoofZFor3DCoord (0x569750): up to z = 1000 over buildings and dummies; 20
    // without a hit.
    float FindRoofZFor3DCoord(float x, float y, float z, bool* found = nullptr);
    // CWorld::TestSphereAgainstWorld (0x569E20): the first entity the sphere touches, or -1.
    std::int32_t TestSphereAgainstWorld(const Vector3& centre, float radius, std::int32_t ignore,
                                        const Query& query);

    std::int32_t ignoreEntity{-1};          // CWorld::pIgnoreEntity
    std::uint8_t cameraCollisionVars{};     // gCurCamColVars
    float weaponSpreadRate{};               // CWorld::fWeaponSpreadRate

    // --- Scan codes and the camera filter for walks outside this class (CameraCollision) ---

    // CWorld::AdvanceCurrentScanCode: starts a walk in which every entity is seen once.
    void AdvanceScanCode() { ++scanCode_; }
    // The CEntity::m_nScanCode test of the sector walks: false when the entity was already
    // seen in this walk, otherwise marks it seen and returns true.
    bool TakeScan(std::int32_t index) {
        auto& code = scanCodes_[static_cast<std::size_t>(index)];
        if (code == scanCode_) {
            return false;
        }
        code = scanCode_;
        return true;
    }
    // CWorld::CameraToIgnoreThisObject (0x563F40) for an entity of the object lists.
    bool CameraToIgnoreThisObject(std::int32_t index) const { return CameraToIgnore(index); }

    // --- Objects that move (CollisionWorldMoving.cpp) ---

    // The live matrix of an entity, for physics that moves objects. After moving an object
    // call RemoveAndAddObject so the sector lists follow it.
    Matrix& MutableMatrix(std::int32_t index) { return buildings_[static_cast<std::size_t>(index)].matrix; }
    // CPhysical::RemoveAndAdd (0x542560) for an object: it leaves every CRepeatSector object
    // list it is in and goes to the head of the lists over the sectors of
    // CPhysical::GetBoundRect (0x5449B0: the bounding sphere around GetBoundCentre), y outer,
    // x inner, indices & 15. Called right after AddObject it gives CPhysical::Add (0x544A30),
    // which uses the same rectangle (AddObject itself uses the box rectangle of CEntity).
    void RemoveAndAddObject(std::int32_t index);
    // CPhysical::RemoveAndAdd (0x542560) for a vehicle: the same over the vehicle lists.
    void RemoveAndAddVehicle(std::int32_t index);
    // CWorld::Remove (0x563280) of a dummy or object: it leaves its sector lists (an entity no
    // list holds collides with nothing). CPopulation::ConvertToRealObject / ConvertToDummyObject
    // then CWorld::Add the other one: ConvertEntity re-adds the same index as that kind, a dummy
    // by CEntity::Add (0x5347D0, the box rectangle clamped to the map), an object by
    // CPhysical::Add (0x544A30, the bounding sphere's rectangle). The matrix carries over, as
    // CDummyObject::UpdateFromObject and CDummyObject::CreateObject copy it.
    void RemoveEntity(std::int32_t index);
    // CWorld::Remove of a building (CEntity::Remove: the sectors of its bound rect), for
    // buildings CIplStore::RemoveIpl deletes (CollisionWorldStreaming.cpp).
    void RemoveBuilding(std::int32_t index);
    void ConvertEntity(std::int32_t index, EntityKind kind);
    // CEntity::m_bUsesCollision of an entity (an object CObject::ObjectDamage smashed stops
    // colliding; a fresh object from its dummy collides again).
    void SetUsesCollision(std::int32_t index, bool uses) { buildings_[static_cast<std::size_t>(index)].usesCollision = uses; }
    bool InWorld(std::int32_t index) const;

    // CPhysical::GetBoundRect (0x5449B0) of an entity: left, right, bottom, top.
    void PhysicalBoundRect(std::int32_t index, float& left, float& right, float& bottom, float& top) const;

private:
    struct BoundRect {
        float left, right, bottom, top;
    };
    BoundRect GetBoundRect(const Building& entity) const;
    std::int32_t AddEntity(const Building& entity, EntityKind kind, ObjectCamera camera);
    bool CameraToIgnore(std::int32_t index) const;
    void LineOfSightList(const std::vector<std::int32_t>& list, const LineSegment& line, ColPoint& point,
                         float& nearest, std::int32_t& entity, const Query& query, bool cameraCheck);
    void VerticalLineList(const std::vector<std::int32_t>& list, const LineSegment& line, ColPoint& point,
                          float& nearest, std::int32_t& entity, bool seeThroughCheck, StoredCollPoly* poly);
    bool GlobeList(const std::vector<std::int32_t>& list, const LineSegment& line, bool seeThroughCheck,
                   ColPoint& point, std::array<ColPoint, 32>& points, std::int32_t& count);
    bool ClearList(const std::vector<std::int32_t>& list, const LineSegment& line, bool seeThroughCheck,
                   bool cameraCheck);
    std::int32_t SphereList(const std::vector<std::int32_t>& list, const Vector3& centre, float radius,
                            std::int32_t ignore, bool cameraCheck);

    std::vector<ColModel> models_;
    std::vector<Building> buildings_;
    std::vector<std::uint32_t> scanCodes_;
    std::uint32_t scanCode_{};
    // Head-first lists, stored back to front: iterate in reverse.
    std::vector<std::vector<std::int32_t>> sectors_ = std::vector<std::vector<std::int32_t>>(kSectors * kSectors);
    std::vector<std::vector<std::int32_t>> dummySectors_ =
        std::vector<std::vector<std::int32_t>>(kSectors * kSectors);
    std::vector<std::vector<std::int32_t>> objectSectors_ = std::vector<std::vector<std::int32_t>>(16 * 16);
    std::vector<std::vector<std::int32_t>> vehicleSectors_ = std::vector<std::vector<std::int32_t>>(16 * 16);
    void RemoveAndAddPhysical(std::vector<std::vector<std::int32_t>>& lists, std::int32_t index);
    // Bug 280: the clamped sector range (x0, y0, x1, y1) each dummy was last put into
    // dummySectors_ with, so RemoveEntity erases it from those lists only instead of walking
    // all 14400 (the same lists lose the same entries).
    void RecordDummyCells(std::int32_t index, std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1);
    std::vector<std::array<std::int32_t, 4>> dummyCells_;
    // Per entity from the first AddDummy/AddObject on; shorter means Building.
    std::vector<EntityKind> kinds_;
    std::vector<ObjectCamera> cameras_;
};

}
