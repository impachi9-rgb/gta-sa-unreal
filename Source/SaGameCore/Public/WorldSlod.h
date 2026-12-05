#pragma once

// The SLOD levels of the world's LOD chain (docs/notes/world-slod.ru.md; a deviation from the
// executable, on by default, -SaOriginalLods for SA's LOD models). Not in the executable.
//
// The chain, from near to far: the HD instances (the streamer), the LOD cells (one merged mesh per
// 250 m cell from the HD models, sa::WorldHlod), SLOD1 (one remeshed shell with baked textures per
// 500 m cell) and SLOD2 (per 1000 m cell). tools/ue_world_slod.py builds the SLOD cells and lists
// them in Content/World/Slod/SlodRegistry.txt. A cell of a level fades in by the camera's distance
// to its box in x and y, from the level's reach over its band, as an LOD cell does; once it is
// opaque it covers every finer cell whose centre lies in its box: the SLOD1 cells under an opaque
// SLOD2 cell and the LOD cells under an opaque SLOD1 or SLOD2 cell are not drawn, and the entities
// of a covered LOD cell are hidden as if the cell were opaque (WorldHlod::SetCovered). Each level
// is built from the instances of the LOD cells, so a parent holds what its children hold.
// Everything follows the camera position only: nothing depends on the frame rate.

#include "SaCoreExport.h"
#include "WorldHlod.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

struct SlodCell {
    std::int32_t level{};  // 1 or 2
    std::int32_t x{};
    std::int32_t y{};
    std::string shell;     // Unreal object path of the remeshed shell, empty when the cell has none
    std::string cutouts;   // the merged alpha-tested models, empty when none
    float minX{}, minY{}, maxX{}, maxY{}; // GTA metres
    Vector3 pivot{};       // the meshes' origin, GTA metres
    std::int32_t instances{};
    std::int32_t shellTriangles{};
    std::int32_t cutoutTriangles{};
    std::int32_t cutoutSections{};
    std::int32_t textureKb{};  // thousands of texels (1024) of its maps, not bytes
};

class SA_CORE_API WorldSlod {
public:
    static constexpr std::int32_t kLevels = 2;

    // Parses SlodRegistry.txt. Returns false (and the reason) on a malformed row or a repeated cell.
    bool Load(std::string_view registry, std::string* error = nullptr);
    const std::vector<SlodCell>& Cells() const { return cells_; }
    bool Empty() const { return cells_.empty(); }

    // Which LOD cells (indices into lodCells) and which finer SLOD cells lie under each SLOD cell:
    // those whose box centre is inside its box. Call after Load and whenever the LOD cells change.
    void Bind(const std::vector<HlodCell>& lodCells);
    const std::vector<std::int32_t>& LodChildren(std::size_t cell) const { return lodChildren_[cell]; }
    const std::vector<std::int32_t>& SlodChildren(std::size_t cell) const { return slodChildren_[cell]; }

    // Level 1 or 2: fades in from reach over band metres.
    void SetReach(std::int32_t level, float reach, float band);
    float Reach(std::int32_t level) const;
    float Band(std::int32_t level) const;

    // The fade of every cell for this camera: 0 nearer than its level's reach, 1 from reach + band,
    // linear between; 0 when the whole cell lies beyond the far clip plane.
    void UpdateFades(const Vector3& camera, float farClip = 1.0e9f);
    float CellFade(std::size_t cell) const { return fades_[cell]; }
    // A cell the host cannot draw (a mesh still loading) covers nothing.
    void ClearFade(std::size_t cell) { fades_[cell] = 0.f; }
    float CellDistance(std::size_t cell, const Vector3& camera) const;

    // After the fades (and ClearFade): which cells an opaque parent covers. A covered cell is not
    // drawn (DrawnFade 0); a covered LOD cell is not drawn and hides its entities.
    void Resolve(std::size_t lodCellCount);
    bool Covered(std::size_t cell) const { return covered_[cell] != 0; }
    bool LodCovered(std::size_t lodCell) const { return lodCell < lodCovered_.size() && lodCovered_[lodCell] != 0; }
    float DrawnFade(std::size_t cell) const { return covered_[cell] != 0 ? 0.f : fades_[cell]; }
    // How many LOD cells the last Resolve covered (diagnostics).
    std::int32_t CoveredLodCells() const { return coveredLodCells_; }

private:
    std::vector<SlodCell> cells_;
    std::vector<float> fades_;
    std::vector<std::uint8_t> covered_;
    std::vector<std::uint8_t> lodCovered_;
    std::vector<std::vector<std::int32_t>> lodChildren_;
    std::vector<std::vector<std::int32_t>> slodChildren_;
    float reach_[kLevels]{650.f, 1300.f};
    float band_[kLevels]{75.f, 100.f};
    std::int32_t coveredLodCells_{};
};

} // namespace sa
