#pragma once

#include "ColModel.h"
#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <vector>

// How CShadows lays a shadow quad onto the buildings under it (gta_sa.exe 1.0 US,
// docs/notes/lights.ru.md): the quad is clipped against every collision triangle of each
// building it covers, in the building's own axes, and each clipped polygon is lifted onto the
// triangle's plane. The light pools of the vehicles' headlights are drawn this way.
namespace sa::shadows {

// What CShadows::CastShadowSectorList (0x70A470, 0x70A630) and CastShadowEntityXY (0x7086B0)
// take of a stored or static shadow.
struct CastShadow {
    float minX{}, minY{}, maxX{}, maxY{};  // the shadow's box (RenderStoredShadows 0x70AA3E)
    Vector3 position{};
    float frontX{}, frontY{}, sideX{}, sideY{};
    std::int16_t intensity{};              // the polygon's alpha (its low byte)
    std::uint8_t red{}, green{}, blue{};
    float zDistance{};                     // how far below the shadow a triangle may lie
    float scale{1.0f};                     // multiplies the texture coordinates
    std::uint8_t type{};                   // eShadowType, for AffectColourWithLighting
    float dnBalance{};                     // CCustomBuildingDNPipeline::m_fDNBalanceParam
};

struct ShadowVertex {
    Vector3 position{};
    float u{}, v{};
};

// One clipped polygon (a fan: 0 1 2, 0 2 3, ...) with the colour CastShadowEntityXY gives it.
struct ShadowPolygon {
    std::vector<ShadowVertex> vertices;
    std::uint8_t red{}, green{}, blue{}, alpha{};
    std::uint8_t lighting{};  // the triangle's CColLighting byte
};

// The box RenderStoredShadows (0x70AA3E) and GeneratePolysForStaticShadow (0x70B790) give a
// shadow: the centre +- (|front| + |side|) on each axis.
SA_CORE_API void ShadowBox(CastShadow& shadow);

// The CWorld sectors of a shadow's box, as RenderStoredShadows walks them: x and y in
// [max(0, floor(min * 0.02 + 60)), min(119, floor(max * 0.02 + 60))].
struct SectorRange {
    std::int32_t x0{}, y0{}, x1{}, y1{};
};
SA_CORE_API SectorRange ShadowSectors(const CastShadow& shadow);

// CEntity::GetBoundRect (0x534120) of a model under a matrix: left, top (largest y), right,
// bottom (smallest y), unclamped.
struct BoundRect {
    float left{}, top{}, right{}, bottom{};
};
SA_CORE_API BoundRect EntityBoundRect(const ColModel& model, const Matrix& matrix);

// The entity test of CastShadowSectorList (0x70A4BD..0x70A5FF) after the scan code: it takes
// collision, stands upright (at.z above 0.97), its bounding rectangle overlaps the box and its
// collision box spans heights within zDistance below the shadow. dontCastShadowsOn is
// CEntity::bDontCastShadowsOn, which only the 0x70A470 list honours (drawOnBuildings shadows
// use 0x70A630, which does not read it); areaMatches is "the entity's area is the current one
// or 13".
SA_CORE_API bool ShadowEntityAccepts(const ColModel& model, const Matrix& matrix, bool usesCollision,
    bool dontCastShadowsOn, bool honourDontCast, bool areaMatches, const CastShadow& shadow);

// CShadows::CastShadowEntityXY (0x7086B0) without a poly bunch (the stored shadows' path):
// the quad clipped against every triangle of the model under it, appended to out. The model's
// triangle planes are calculated when missing (CCollision::CalculateTrianglePlanes).
SA_CORE_API void CastShadowEntityXY(ColModel& model, const Matrix& matrix, const CastShadow& shadow,
    std::vector<ShadowPolygon>& out);

}
