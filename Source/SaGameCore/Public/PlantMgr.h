#pragma once

// The procedural plants of gta_sa.exe 1.0 US (docs/notes/plants.ru.md): data/plants.dat
// (CPlantSurfPropMgr), the triangles of nearby buildings whose surface grows plants
// (CPlantMgr's entity cache and CPlantLocTri pool) and the plants CGrassRenderer draws on them.
// The core keeps the pools with indices instead of pointers; the host gives it the world's
// buildings (PlantWorld) and draws the PlantInstance list.

#include "SaCoreExport.h"
#include "ColModel.h"
#include "Collision.h"
#include "SurfaceInfos.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace sa::plants {

constexpr int kLocTris = 256;      // m_LocTrisTab (0xC03A48)
constexpr int kLocTrisMax = 4096;  // the pool a deviation may use (PlantDrawOptions::poolSize)
constexpr int kColEntities = 40;   // m_ColEntCacheTab (0xC08E48)
constexpr int kSlots = 4;
constexpr int kSurfProps = 57;     // AllocSurfProperties stops after 0x38 (0xC39ED4)
constexpr int kSurfaceIds = 178;   // m_SurfPropPtrTab (0xC38070), 0xB2 entries
constexpr std::uint32_t kSkipMaskAll = 0xFAFAFAFAu;

// CPlantSurfPropPlantData (0x28 bytes): one plant cover definition of a surface.
struct PlantData {
    std::uint16_t modelId{0xFFFF};     // +0x00
    std::uint16_t uvOffset{};          // +0x02
    std::uint8_t red{255}, green{255}, blue{255}, alpha{255}; // +0x04
    std::uint8_t intensity{255};       // +0x08
    std::uint8_t intensityVariation{}; // +0x09
    float scaleXY{1.0f};               // +0x0C
    float scaleZ{1.0f};                // +0x10
    float scaleVariationXY{};          // +0x14
    float scaleVariationZ{};           // +0x18
    float density{};                   // +0x1C
    float windBendingScale{};          // +0x20
    float windBendingVariation{};      // +0x24
};

// CPlantSurfProp (0x7C bytes).
struct SurfProp {
    std::uint16_t slotId{};
    std::array<PlantData, 3> plants{};
};

// CPlantSurfPropMgr.
class SA_CORE_API SurfPropMgr {
public:
    // Initialise (0x5DD6C0) and LoadPlantsDat (0x5DD3B0): false where the executable gives up
    // (an unknown surface name, a line with fewer than 18 fields, the table full).
    bool Load(std::string_view text, std::string* error = nullptr);
    // GetSurfProperties (0x6F9DE0).
    const SurfProp* Get(std::uint32_t surface) const;

    std::array<SurfProp, kSurfProps> props{};
    std::array<std::int16_t, kSurfaceIds> index{};   // -1 none
    std::int32_t allocated{};
};

// tColLighting: day in the low nibble, night in the high one.
struct LocTri {
    Vector3 v1{}, v2{}, v3{};          // +0x00
    Vector3 center{};                  // +0x24
    float sphereRadius{};              // +0x30
    std::array<float, 3> seed{};       // +0x34
    std::array<std::uint16_t, 3> maxNumPlants{}; // +0x40
    std::uint8_t lighting{};           // +0x46 (m_nLighting) ... surface below
    std::uint8_t surface{};
    bool createsPlants{}, createsObjects{}, createdObjects{}; // +0x48 bits 0, 1, 2
    std::int16_t next{-1}, prev{-1};
    // Deviation (PlantDrawOptions::fadeIn): the triangle's alpha since it was added, 0..255;
    // the executable has none (255).
    std::uint8_t appear{255};
};

// How far CPlantMgr draws and keeps plants. The defaults are the executable's: plants at full
// alpha up to 60 m (SetCloseFarAlphaDist(3, 60), 0x5DDB3D), fading to 0 over the next 20 m
// (DrawTriPlants 0x5DAD00), triangles taken within 100 m (0x859AA4) into a pool of 256
// (0xC03A48), drawn at once with their distance alpha. The port's default (a deviation the host
// sets, docs/notes/plants.ru.md) draws further with a larger pool and fades a triangle in over
// time when it is added, so that no grass appears at once.
struct PlantDrawOptions {
    float farDist{60.0f};          // full alpha up to here, then 20 m of fade
    float poolDistance{100.0f};    // a triangle is taken when one of its points is closer
    std::int32_t poolSize{kLocTris};
    bool fadeIn{};                 // a triangle added fades in by 16 a 30 FPS frame (StepAppear)
    // Beyond this distance fewer plants are drawn (0: all, as the executable): half of them (the
    // odd ones) fade out over 10 m from here, a quarter more from 30 % of the way to farDist, an
    // eighth more from 60 %; every eighth plant stays to farDist and the triangle's fade. Each
    // plant fades by its own distance, so nothing appears at once (PlantThinAlpha).
    float thinFrom{};
};

// The deviation's thinning for the plant of index j at dist from the camera: 0..1.
SA_CORE_API float PlantThinAlpha(std::uint32_t j, float dist, float thinFrom, float farDist);

struct ColEntEntry {
    std::int32_t entity{-1};
    std::uint16_t numTriangles{};
    std::vector<std::int16_t> objects;  // the loc tri of each triangle, -1 none
    std::int16_t next{-1}, prev{-1};
};

// The world CPlantMgr reads: CWorld's sectors and the entities in them.
class PlantWorld {
public:
    virtual ~PlantWorld() = default;
    // CSector::m_buildings of sector (x, y), 0..119, list order.
    virtual const std::vector<std::int32_t>& SectorBuildings(std::int32_t x, std::int32_t y) const = 0;
    // The entity still exists (the reference CPlantColEntEntry registers is not cleared).
    virtual bool Exists(std::int32_t entity) const = 0;
    virtual const ColModel* Col(std::int32_t entity) const = 0;
    virtual Matrix EntityMatrix(std::int32_t entity) const = 0;
    virtual std::int32_t AreaCode(std::int32_t entity) const = 0;
    virtual bool IsProcObject(std::int32_t entity) const = 0;
    // GetModelType() == MODEL_INFO_ATOMIC and bAtomicFlag0x200 (SetPlantFriendlyFlagInAtomicMI).
    virtual bool PlantFriendlyAtomic(std::int32_t entity) const = 0;
};

// SurfaceInfos_c::CreatesPlants / CreatesObjects (0x55E9D0, 0x55E9F0) of every surface.
struct SA_CORE_API PlantSurfaces {
    std::array<bool, 256> plants{}, objects{};
    static PlantSurfaces From(const SurfaceInfos& infos);
};

// CPlantMgr::SetPlantFriendlyFlagInAtomicMI (0x5DB650): a triangle of the model's collision
// grows plants or objects.
SA_CORE_API bool PlantFriendly(const ColModel& model, const PlantSurfaces& surfaces);

// PPTriPlant (0x5C bytes) as CPlantMgr::Render hands it to CGrassRenderer::AddTriPlant.
struct TriPlant {
    Vector3 v1{}, v2{}, v3{}, center{};
    std::uint16_t modelId{};
    std::uint16_t numPlants{};
    float scaleXY{}, scaleZ{};
    std::int32_t slot{};               // the texture set: grassTexturesPtr[slot] (txgrass0/1)
    std::uint16_t uvOffset{};          // the texture in it
    std::uint8_t red{}, green{}, blue{}, alpha{};
    std::uint8_t baseAlpha{};          // plants.dat's alpha before the fade-in deviation (evidence)
    std::uint8_t intensity{}, intensityVariation{};
    float seed{};
    float scaleVariationXY{}, scaleVariationZ{};
    float windBendingScale{}, windBendingVariation{};
    // The port's own: the CPlantLocTri index the triangle came from (the host's identity of a
    // patch of plants; the executable's PPTriPlant has none).
    std::int16_t locTri{-1};
};

// One RpAtomicRender of CGrassRenderer::DrawTriPlants: the plant model's frame matrix
// (RenderWare rows right, up, at, pos) and the material colour SetGrassMaterialCB sets.
struct PlantInstance {
    std::int32_t slot{};
    std::uint16_t modelId{};
    std::uint16_t uvOffset{};
    Vector3 position{};
    float scaleXY{}, scaleZ{};         // right.x = up.y = scaleXY, at.z = scaleZ
    float bend{};                      // at.x = at.y
    float bendFactor{};                // (rand * windBendingVariation + 1) * windBendingScale
    std::uint8_t red{}, green{}, blue{}, alpha{};
};

struct RenderInputs {
    std::int32_t fxQuality{2};         // Fx_c::GetFxQuality: 0 draws nothing, < 2 halves the far distance
    float dnBalance{};                 // CCustomBuildingDNPipeline::m_fDNBalanceParam (0x8D12C0)
    // TheCamera.IsSphereVisible(centre, radius) or the mirror's.
    std::function<bool(const Vector3&, float)> sphereVisible;
};

class SA_CORE_API PlantMgr {
public:
    PlantMgr() { ReloadConfig(); }
    // Deviation: other distances, pool size and fade-in (PlantDrawOptions); empties the pools.
    void Configure(const PlantDrawOptions& options);
    // Deviation (PlantDrawOptions::fadeIn): one 30 FPS frame of the triangles' fade-in, +16.
    void StepAppear();
    const PlantDrawOptions& Options() const { return options_; }
    // Triangles in use, for the host's evidence: those that are not on the unused list.
    std::int32_t UsedLocTris() const;
    // ReloadConfig (0x5DD780) with the surface properties: empty pools.
    void ReloadConfig();
    // CPlantMgr::Update (0x5DCFA0). timeInMilliseconds and wind feed CalculateWindBending.
    void Update(const Vector3& camera, const PlantWorld& world, const PlantSurfaces& surfaces,
                std::uint32_t timeInMilliseconds, float wind, std::int32_t currArea, CrtRandom& random);
    // CPlantMgr::Render (0x5DBAE0) with CGrassRenderer::AddTriPlant (0x5DB1D0) and
    // CPPTriPlantBuffer::Flush (0x5DB0C0): batches of up to 32 triangles of one slot, each drawn
    // by DrawTriPlants (0x5DAD00) between r = rand() and srand(r) on the game's generator.
    void Render(const RenderInputs& in, std::vector<PlantInstance>& out, CrtRandom& random) const;
    // Render's batches over triangles TriPlants returned, each triangle's plants appended to the
    // list target(index) returns, or not generated when it returns null. The batches' rand and
    // srand(r) run as in Render for every triangle, so the generator ends where Render leaves it
    // whatever is skipped; a triangle's plants do not depend on the others (srand(ftol(seed))).
    // With every triangle sent to one list this is Render.
    void RenderTris(const RenderInputs& in, const std::vector<TriPlant>& tris, CrtRandom& random,
                    const std::function<std::vector<PlantInstance>*(std::size_t)>& target) const;
    // CPlantMgr::Render alone: the PPTriPlants of slot 0..3.
    void TriPlants(const RenderInputs& in, std::vector<TriPlant>& out) const;

    // CPlantMgr::CalculateWindBending (0x5DB3D0).
    float CalculateWindBending(std::uint32_t timeInMilliseconds, float wind, CrtRandom& random);

    // The parts of Update, for the oracle.
    void ColEntityCacheUpdate(const Vector3& camera, bool fast, const PlantWorld& world, std::int32_t currArea);
    void ProcessEntryCollisionDataSections(std::int16_t entry, const Vector3& camera, std::uint32_t skipMask,
                                           const PlantWorld& world, const PlantSurfaces& surfaces, CrtRandom& random);
    // CPlantLocTri::Add (0x5DC290): the triangle is taken from the unused list; false when the
    // executable returns null (no plants and no objects).
    bool AddLocTri(std::int16_t tri, const Vector3& p1, const Vector3& p2, const Vector3& p3, std::uint8_t surface,
                   std::uint8_t lighting, bool createsPlants, bool createsObjects, CrtRandom& random);
    void ReleaseLocTri(std::int16_t tri);             // CPlantLocTri::Release (0x5DB6D0)
    bool AddEntry(std::int16_t entry, std::int32_t entity, const PlantWorld& world); // 0x5DB7D0
    void ReleaseEntry(std::int16_t entry);            // 0x5DB8A0

    SurfPropMgr surfProps;
    std::array<LocTri, kLocTrisMax> locTris{};
    std::array<ColEntEntry, kColEntities> entries{};
    std::int16_t unusedLocTri{0};                     // 0xC03984
    std::array<std::int16_t, kSlots> closeLocTri{};   // 0xC03988
    std::int16_t unusedEntry{0};                      // 0xC03998
    std::int16_t closeEntry{-1};                      // 0xC0399C
    std::int16_t scanCode{};                          // 0xC03980
    std::uint8_t updateEntCache{};                    // 0xC09171
    std::uint8_t locTriSkipCounter{};                 // 0xC09170
    bool windSeeded{};                                // 0xC0916C bit 0
    std::uint16_t windSeed{};                         // 0xC09168
    float windBending{};                              // CGrassRenderer::m_windBending (0xC02DB8)
    Vector3 cameraPosition{};                         // CGrassRenderer::m_vecCameraPos (0xC02DDC)
    float closeDist{3.0f}, farDist{60.0f};            // SetCloseFarAlphaDist(3, 60) (0xC02DBC, 0x8D132C)

private:
    PlantDrawOptions options_;
    float poolDistanceSq_{10000.0f}; // PLANTS_MAX_DISTANCE squared (0x859AA4)
    void MoveLocTri(std::int16_t& fromHead, std::int16_t& toHead, std::int16_t tri);
    std::int16_t& LocTriHead(const LocTri& tri);
    void AddLocTris(std::int16_t entry, const Vector3& camera, std::uint32_t skipMask, std::int32_t first,
                    std::int32_t last, const PlantWorld& world, const PlantSurfaces& surfaces, CrtRandom& random);
    void RemoveLocTris(std::int16_t entry, const Vector3& camera, std::uint32_t skipMask, std::int32_t first,
                       std::int32_t last);
};

// The alpha DrawTriPlants (0x5DAD00) gives a triangle's plants at its centre's distance from the
// camera; -1 when it is beyond the fade and draws nothing.
SA_CORE_API std::int32_t TriPlantAlpha(const TriPlant& plant, std::int32_t fxQuality, const Vector3& camera,
                                       float farDist);

// CGrassRenderer::DrawTriPlants (0x5DAD00) for one triangle: srand(ftol(seed)) and the plants.
SA_CORE_API void DrawTriPlant(const TriPlant& plant, std::int32_t fxQuality, const Vector3& camera, float closeDist,
                              float farDist, float windBending, std::vector<PlantInstance>& out, float thinFrom = 0.0f);

// CGrassRenderer::GenPointInTriangle (0x5DAB00).
SA_CORE_API Vector3 GenPointInTriangle(const Vector3& v1, const Vector3& v2, const Vector3& v3, float a, float b);

// GetPlantDensity (0x5DC210): half the cross product's length.
SA_CORE_API float PlantDensity(const Vector3& v1, const Vector3& v2, const Vector3& v3);

}
