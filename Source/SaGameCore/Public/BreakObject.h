#pragma once

#include "AnimBlendClump.h"
#include "Collision.h"
#include "SaCoreExport.h"
#include "StepRate.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// The pieces of a broken object: BreakManager_c (0xBB4240, 64 BreakObject_c of 0x20 bytes) and
// BreakObject_c, from the gta_sa.exe 1.0 US disassembly with gta-reversed as the map of names.
// CObject::ObjectDamage calls BreakManager_c::Add for the damage effects 200 and 202 (lamp posts,
// traffic lights, glass); CGame::Process steps the pieces with CTimer::ms_fTimeStep. A piece is
// a group of triangles of the model's breakable geometry: it flies with the break velocity,
// spins for five frames, then turns its thinnest side to the ground, bounces on the plane below
// the object and fades out. docs/notes/break-objects.ru.md.
namespace sa {

// BreakInfo_t, the breakable plugin's extension of the atomic's geometry (BreakablePlugin,
// 0x59CEC0). Only the arrays BreakObject_c reads; textures are the host's, by material index.
struct BreakableGeometry {
    std::uint32_t positionRule{};                      // +0x00
    std::vector<Vector3> vertices;                     // +0x08
    std::vector<std::array<float, 2>> texCoords;       // +0x0C
    std::vector<std::array<std::uint8_t, 4>> colours;  // +0x10 (RwRGBA)
    std::vector<std::array<std::uint16_t, 3>> triangles;  // +0x18 (RpTriangle vertIndex)
    std::vector<std::uint16_t> triangleMaterials;      // +0x1C
    std::uint16_t materialCount{};                     // +0x20
    // +0x30, RwSurfaceProperties per material: ambient, specular, diffuse.
    std::vector<std::array<float, 3>> surfaceProperties;
};

// What BreakObject_c::Init reads of the object besides the breakable geometry.
struct BreakObjectSource {
    AnimRwMatrix ltm;             // RwFrameGetLTM of the atomic's frame (SetGroupData copies it)
    Matrix matrix;                // CEntity::m_matrix (position rule 1)
    Vector3 boundingMin, boundingMax;  // the model's CColModel bounding box
    bool produceSparks{};         // CObjectInfo::m_bSparksOnImpact (+0x4C)
    bool drawLast{};              // CEntity::bDrawLast (m_nFlags bit 14)
    std::int32_t modelId{-1};     // for the host: the textures of the pieces
    // CTimeCycle::m_fCurrentAmbientRed/Green/Blue (0xC886D4..0xC886DC) and
    // CPostEffects::IsVisionFXActive (0x7034F0): the vertex colours.
    Vector3 ambient{};
    bool visionFx{};
};

// One triangle of a piece (0x48 bytes): vertices relative to the group's centre.
struct BreakTriangle {
    std::array<Vector3, 3> vertices{};
    std::array<std::array<float, 2>, 3> texCoords{};
    std::array<std::array<std::uint8_t, 3>, 3> colours{};
};

// BreakGroup_t (0x74 bytes).
struct BreakGroup {
    AnimRwMatrix matrix;          // +0x00
    Vector3 velocity{};           // +0x40
    bool atRest{};                // +0x4C
    std::vector<BreakTriangle> triangles;  // +0x4E count, +0x50
    std::uint32_t material{};     // +0x54 m_pTexture: the material it was taken from
    std::uint8_t restAxis{};      // +0x58: 0 right, 1 up, 2 at; the thinnest side
    float restOffset{};           // +0x5C: half of that side
    float spinSpeed{};            // +0x60, degrees per time step
    Vector3 spinAxis{};           // +0x64
    std::int32_t timer{};         // +0x70, frames left
};

// BreakObject_c (0x20 bytes).
struct BreakObject {
    bool smashed{};               // +0x00: just the faces, one group per triangle
    bool active{};                // +0x01
    bool produceSparks{};         // +0x02
    bool drawLast{};              // +0x03
    std::int32_t age{};           // +0x0C, frames
    float groundZ{};              // +0x10
    Vector3 groundNormal{};       // +0x14
    std::vector<BreakGroup> groups;  // +0x04 count, +0x08
    std::int32_t modelId{-1};
};

// The effects BreakObject_c::DoCollisionResponse adds when a piece hits the ground: four
// particles of g_fxMan's system 0xA9AE24 (FxSystem_c::AddParticle) and, with sparks on impact,
// the sparks of 0x49F040. The host draws them; their random values are already drawn.
struct BreakImpact {
    struct Particle {
        Vector3 position;
        Vector3 velocity;
    };
    std::array<Particle, 4> particles{};
    bool sparks{};               // 0x49F040 on g_fx: the position, up, 2.0, the count
    Vector3 sparksPosition;
    std::int32_t sparksCount{};  // _ftol(RwV3dLength(velocity) * 100)
};

class SA_CORE_API BreakManager {
public:
    static constexpr int kSlots = 64;

    // The executable's rand() (0x821B1E), shared with the rest of the game; and
    // CWorld::ProcessVerticalLine (0x5674E0) over the buildings only, down to z = -1000.
    std::function<std::int32_t()> rand;
    std::function<bool(const Vector3& origin, float& groundZ, Vector3& normal)> groundBelow;

    // BreakManager_c::Add (0x59E9B0): the first free slot, BreakObject_c::Init. False without a
    // free slot or breakable geometry (the slot stays free).
    bool Add(const BreakObjectSource& source, const BreakableGeometry* geometry, const Vector3* velocity,
             float velocityRand, bool smashed);
    // BreakManager_c::Update (0x59E670): every active object, in slot order.
    // rate: not in the exe (docs/notes/sim-rate.ru.md): the pieces' frame counters (lifetime,
    // age) count 30 FPS frames.
    void Update(float timeStep, const StepRate& rate = {});
    // BreakManager_c::ResetAll (0x59E720).
    void ResetAll();

    std::array<BreakObject, kSlots> objects{};
    std::vector<BreakImpact> impacts;  // appended by Update; the host clears them
    // 0x8D0A0C, 0x8D0A08, 0x8D0A04: the ambient colour times 255 SetBreakInfo keeps between
    // calls (left alone while a vision effect is on); 32 in the image.
    Vector3 ambientScaled{32.0f, 32.0f, 32.0f};
};

// BreakObject_c::CalcGroupCenter (0x59D190), exposed for the tests.
SA_CORE_API void BreakCalcGroupCenter(BreakGroup& group);
// RwMatrixRotate (0x7F1FD0) with _rwMatrixRotate (0x7F1D00): the axis scaled by RenderWare's
// table reciprocal square root, combine 0 replace, 1 pre-concatenate, 2 post-concatenate.
SA_CORE_API void BreakRwMatrixRotate(AnimRwMatrix& m, const Vector3& axis, float degrees, int combine);

}
