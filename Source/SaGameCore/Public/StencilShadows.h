#pragma once

#include "Collision.h"
#include "CollisionWorld.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <vector>

// CStencilShadows (docs/notes/stencil-shadows.ru.md): the shadow volumes of vehicles, buildings
// and objects whose COL3 record has a shadow mesh. With the menu's visual effects at Medium or
// above (and a 32-bit frame buffer) the executable draws these instead of the blob shadows of
// CShadows::StoreShadowForVehicle and StoreShadowForPole. The core keeps the pool and builds
// the volumes; the host draws them into the stencil buffer and darkens what they cover.
namespace sa::stencil {

// CStencilShadows::GraphicsHighQuality (0x70F9B0), CStencilShadows::Process (0x711D90) and
// RenderStencilShadows (0x7113B0): Fx_c::GetFxQuality() >= 1 and the 32-bit depth test.
SA_CORE_API bool Enabled(std::int32_t fxQuality, std::int32_t frameBufferDepth);

// CGame::Process (0x53C163) passes (2 * CTimeCycle::m_fShadowFrontX, 2 * m_fShadowFrontY, -1.5)
// of the current stored value to CStencilShadows::RenderBuffer (0x710B50), which normalises it
// (CVector::Normalise 0x59C910) into the light direction 0x8D5244.
SA_CORE_API Vector3 LightDirection(float shadowFrontX, float shadowFrontY);

// FUN_00711160 / FUN_007111F0: the bounding sphere's centre through the entity matrix
// (CEntity::TransformFromObjectSpace), d its distance to `camera`, and (d - r)^2 with the
// sign of d - r. A shadow is kept while this is at most 2500 (0x8598B0).
SA_CORE_API float SphereDistanceMeasure(const Matrix& entity, const Vector3& sphereCentre, float sphereRadius,
    const Vector3& camera);
constexpr float kRegisterDistance = 2500.0f;

// RenderStencilShadows: the full-screen darkening is CRGBA(0, 0, 0, 50) with its alpha scaled by
// the 32 bits at m_CurrentColours.m_nShadowStrength (the strength and the following int16):
// (alpha * value) >> 8, stored as a byte. Blend source alpha over inverse source alpha where the
// stencil is at least 1.
SA_CORE_API std::uint8_t DarkeningAlpha(std::int16_t shadowStrength, std::int16_t lightShadowStrength);

// The two kinds of CStencilShadowObject (+6).
enum class Kind : std::uint8_t { Object = 1, Vehicle = 2 };

// RenderForObject extrudes by 60 m (0x858B34); RenderForVehicle by 40 m when the vehicle's
// subtype (+0x594) is a helicopter (3) or a plane (4), otherwise by 5 m.
constexpr float kObjectExtrusion = 60.0f;
SA_CORE_API float VehicleExtrusion(std::int32_t vehicleSubType);

// What a volume is built from: the shadow mesh of the entity's CColModel.
struct ShadowMesh {
    const std::vector<ColVertex>* vertices{};
    const std::vector<ColTriangle>* triangles{};
};

// CStencilShadows::RenderForObject (0x710310) / RenderForVehicle (0x70FAE0) after the pool entry
// was checked: the shadow vertices (CCollisionData::GetShadTrianglePoint 0x40F640) through the
// entity matrix (FUN_0054EEF0: CMatrix::CopyToRwMatrix and RwV3dTransformPoint 0x7ED730); the
// light direction into object space (CMatrix::Invert 0x59B920, operator* 0x59C890 of the light
// minus that of the origin). A triangle whose normal (b - a) x (c - a) has a negative dot product
// with it goes to the far cap, moved by light * extrusion; any other stays where it is and its
// three edges (a, b), (b, c), (c, a) are toggled in the edge list (FUN_0070FA70: an edge met
// twice in either direction is removed by moving the last edge into its place). Both caps are
// written a, c, b. Then each edge (e0, e1) left becomes e0, e1, e0 + L, e1, e1 + L, e0 + L.
// The buffer holds 15 vertices per triangle; a triangle or quad that would not fit with room
// to spare (count + 3 or + 6 not below the capacity) ends the build.
// `reach`, when given, gets one value per vertex of `out` (not in the executable; the port's soft
// shadows, ADR 0173): how far along the light the vertex lies from the shadow mesh, 0 on the near
// cap and the near end of a side, `extrusion` on the far cap and the far end.
SA_CORE_API void BuildVolume(const ShadowMesh& mesh, const Matrix& entity, const Vector3& light, float extrusion,
    std::vector<Vector3>& out, std::vector<float>* reach = nullptr);

// Not in the executable (bug 289, a deviation, docs/adr/0035): closes the holes of an open shadow
// mesh. BuildVolume makes a closed volume only from a closed mesh; an open one (cunte_roads23W of
// the original COL has two slits of 8 edges) leaves faces whose z-fail counts do not cancel, and
// wherever the volume lies behind the scene the slit shows as thin dark lines that move with the
// view. Each loop of boundary edges (an edge whose reverse no triangle has) gets a fan of
// triangles wound against it, so every edge then has its reverse. Returns how many triangles
// were added; a mesh whose boundary does not form simple loops is left as it is (0).
SA_CORE_API std::int32_t CloseShadowMeshHoles(std::vector<ColTriangle>& triangles);

// One entry of the pool of 64 CStencilShadowObject (CStencilShadows::Init 0x70F9E0), with the
// host's handle for its entity.
struct ShadowObject {
    std::uint64_t entity{};
    Kind kind{Kind::Object};
    std::int16_t triangleCount{};   // CCollisionData::m_nNumShadowTriangles when registered
    std::vector<Vector3> volume;    // the last volume built (+0x10, +0xC)
    std::vector<float> reach;       // BuildVolume's reach of each vertex (the port's, ADR 0173)
};

// What RegisterStencilShadows asks of an entity that has a pool entry, or of a candidate.
struct EntityState {
    bool exists{};             // the entity reference was not cleared
    bool isObject{};           // ENTITY_TYPE_OBJECT
    bool objectHidden{};       // a CObject that is not bIsVisible, or bIsExploded, or bIsBroken
    bool inArea{};             // m_nAreaCode is CGame::currArea or 13
    std::int16_t shadowTriangles{};  // 0 when the col model has no shadow mesh
    float measure{};           // SphereDistanceMeasure from the camera
};

// A vehicle of the pool (stride 0xA18) or an entity of the sector lists, in the order the
// executable walks them. The host fills `state`; for sector entities `eligible` is the rest of
// the test: not bIsProcObject, the model info is CAtomicModelInfo (GetModelType() == 1), and
// for a vehicle the pool slot is used and it has an RwObject.
struct Candidate {
    std::uint64_t entity{};
    bool eligible{};
    EntityState state{};
};

// RegisterStencilShadows' walk (0x7119CA): the sectors from (camera - 50 m) to (camera + 50 m)
// (CollisionWorld::SectorX: x * 0.02 + 60, floor; clamped to 0..119), y outer, x inner; in each
// the CSector building list (clamped indices), then the CRepeatSector object list (indices & 15).
// Each entity once (a new scan code). The host tests the rest of the conditions per entity.
SA_CORE_API std::vector<std::int32_t> SectorEntities(CollisionWorld& world, const Vector3& camera);

// The pool and its list in the order of CStencilShadows' linked list: a new entry goes to the
// head (CStencilShadows::UpdateHierarchy 0x710BC0), a destroyed one returns to the free list's
// head (CStencilShadowObject::Destroy).
class SA_CORE_API Pool {
public:
    static constexpr int kSize = 64;

    Pool();

    // CStencilShadows::Process (0x711D90) up to the volumes: increments the frame byte 0xC6A899
    // and runs RegisterStencilShadows (0x711760) in full every eighth call ((frame & 7) == 0),
    // otherwise only the check of existing entries. `state` is read for each pool entry;
    // `vehicles` and `sectorEntities` (CWorld::ms_aSectors buildings, then the repeat sector's
    // object list, sector by sector over y then x within 50 m of the camera, each entity once) are
    // read only in the full pass. Returns the entries whose volumes this call rebuilds, in list
    // order: every vehicle and one object in four (the object's index & 3 equal to the counter
    // 0xC6A898, which then advances).
    template <typename StateFn>
    std::vector<int> Process(StateFn&& state, const std::vector<Candidate>& vehicles,
        const std::vector<Candidate>& sectorEntities);

    // Whether this call of Process runs the full registration (for the host, which only walks
    // the sectors then).
    bool NextIsFull() const { return ((static_cast<std::uint8_t>(frame_ + 1)) & 7) == 0; }

    // The list from the head, as CStencilShadows::Render (0x710D50) walks it.
    std::vector<int> List() const;
    ShadowObject& Entry(int index) { return entries_[static_cast<std::size_t>(index)]; }
    const ShadowObject& Entry(int index) const { return entries_[static_cast<std::size_t>(index)]; }
    bool Has(std::uint64_t entity) const;
    void Clear();

private:
    struct Node {
        int next{-1};
        int prev{-1};
    };
    void Unlink(int& head, int index);
    void PushFront(int& head, int index);
    bool Create(const Candidate& c, Kind kind);
    void Destroy(int index);
    std::vector<int> RebuildList();

    std::array<ShadowObject, kSize> entries_{};
    std::array<Node, kSize> nodes_{};
    int free_{0};
    int active_{-1};
    std::uint8_t frame_{};    // 0xC6A899
    std::uint8_t counter_{};  // 0xC6A898
};

template <typename StateFn>
std::vector<int> Pool::Process(StateFn&& state, const std::vector<Candidate>& vehicles,
    const std::vector<Candidate>& sectorEntities) {
    frame_ = static_cast<std::uint8_t>(frame_ + 1);
    const bool full = (frame_ & 7) == 0;
    // Existing entries: in the quick pass only a lost entity or a hidden, exploded or broken
    // object; in the full pass also the distance (and the area of objects).
    for (int i = active_; i != -1;) {
        const int next = nodes_[static_cast<std::size_t>(i)].next;
        const EntityState s = state(entries_[static_cast<std::size_t>(i)].entity);
        bool destroy = !s.exists || (s.isObject && s.objectHidden);
        if (!destroy && full) {
            if (entries_[static_cast<std::size_t>(i)].kind == Kind::Object) {
                destroy = s.measure > kRegisterDistance || !s.inArea;
            } else {
                destroy = s.measure > kRegisterDistance;
            }
        }
        if (destroy) {
            Destroy(i);
        }
        i = next;
    }
    if (full && free_ != -1) {
        bool stop = false;
        for (const Candidate& c : vehicles) {
            if (!c.eligible || c.state.shadowTriangles <= 0 || Has(c.entity)) {
                continue;
            }
            if (c.state.measure < kRegisterDistance) {
                if (free_ == -1 || (Create(c, Kind::Vehicle), free_ == -1)) {
                    stop = true;
                    break;
                }
            }
        }
        if (!stop && free_ != -1) {
            for (const Candidate& c : sectorEntities) {
                if (!c.eligible || c.state.shadowTriangles <= 0 || !c.state.inArea || Has(c.entity)) {
                    continue;
                }
                if (c.state.isObject && c.state.objectHidden) {
                    continue;
                }
                if (c.state.measure < kRegisterDistance) {
                    if (free_ == -1 || (Create(c, Kind::Object), free_ == -1)) {
                        break;
                    }
                }
            }
        }
    }
    return RebuildList();
}

}  // namespace sa::stencil
