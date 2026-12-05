#pragma once

// Far proxies of the world (bug 188 stage B, docs/notes/world-hlod.ru.md). Not in the executable:
// a deviation of the generous streaming, off with -SaStreamExe or -SaNoHlod.
//
// tools/ue_world_hlod.py merges the HD instances of each grid cell into one mesh and lists them in
// Content/World/Hlod/HlodRegistry.txt (and HlodLods.txt: SA's LOD instances whose children are all
// in proxies). This class decides, per drawn frame, how opaque each cell's proxy is and which
// entities of the streamer it replaces: a proxy fades in by distance from reach to reach + band
// (the camera's distance to the cell's box in x and y), and once it is opaque the HD instances it
// holds and the SA LODs of those instances are not drawn. Nearer than reach nothing changes.
// The fade follows the camera position only, so it does not depend on the frame rate.

#include "SaCoreExport.h"
#include "WorldRenderer.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace sa {

struct HlodCell {
    std::int32_t x{};
    std::int32_t y{};
    std::string mesh;      // Unreal object path of the merged mesh
    float minX{}, minY{}, maxX{}, maxY{}; // the cell's box, GTA metres
    Vector3 pivot{};       // the mesh origin, GTA metres
    std::int32_t instances{};
    std::int32_t sections{};
    std::int32_t triangles{}; // of the merged mesh (bug 278: LOD0 sources give ~2x a LOD3 merge)
};

class SA_CORE_API WorldHlod {
public:
    // Parses the two files' text. Returns false (and the reason) on a malformed row.
    bool Load(std::string_view registry, std::string_view lods, std::string* error = nullptr);
    const std::vector<HlodCell>& Cells() const { return cells_; }
    bool Empty() const { return cells_.empty(); }

    void SetReach(float reach, float band) {
        reach_ = reach;
        band_ = band > 0.f ? band : 1.f;
    }
    float Reach() const { return reach_; }
    float Band() const { return band_; }

    // The fade of every cell for this camera: 0 nearer than reach, 1 from reach + band, linear
    // between; 0 again when the whole cell lies beyond the far clip plane (the world materials
    // clip every pixel there, and the renderer lists no entity there to replace).
    void UpdateFades(const Vector3& camera, float farClip = 1.0e9f);
    float CellFade(std::size_t cell) const { return fades_[cell]; }
    // A cell whose proxy the host cannot draw (its mesh still loading) keeps its entities.
    void ClearFade(std::size_t cell) { fades_[cell] = 0.f; }
    // The camera's distance to the cell's box in x and y (0 inside it).
    float CellDistance(std::size_t cell, const Vector3& camera) const;

    // Sets fade[e] to 0 for every entity an opaque proxy replaces; returns how many it hid.
    // Matches are cached per entity slot: Forget(e) when the slot gets another entity.
    std::int32_t Hide(const std::vector<RenderEntity>& entities, float* fade, std::size_t count);
    void Forget(std::int32_t entity);

    // Bug 291: the proxies merge every HD instance, also those whose own draw radius ends long
    // before the proxy appears (palms: 150 m x 1.8 + 20 m against 400-450 m). Such an entity was
    // drawn by the proxy from afar, vanished when the proxy faded out as the camera came near and
    // appeared again at its own draw distance. With extended reach (on by default), Hide also
    // gives every HD instance without an SA LOD whose cell is not opaque the distance up to which
    // the renderer draws it (RendererInputs::entityReach): reach + band + the distance from the
    // entity to its cell's farthest corner, beyond which the cell is opaque again, so the entity
    // is drawn until the proxy replaces it. 0 for every other entity (its own draw radius).
    void SetExtendReach(bool on) { extendReach_ = on; }
    bool ExtendReach() const { return extendReach_; }
    const float* Reaches() const { return reaches_.empty() ? nullptr : reaches_.data(); }
    std::size_t ReachCount() const { return reaches_.size(); }
    // How many entities the last Hide gave an extended reach (diagnostics).
    std::int32_t Extended() const { return extended_; }

    // The LOD chain (docs/notes/world-slod.ru.md; on by default, -SaOriginalLods for off). SA's LOD
    // models are not drawn: an SA LOD whose children are all in LOD cells is hidden at any
    // distance, and every HD instance of a cell, also one with an SA LOD, gets the extended reach
    // above, so that the HD model is drawn until the LOD cell replaces it. Off: the SA LOD is
    // hidden only where all its children's cells are opaque, and only instances without an SA LOD
    // are extended (bug 291), as before. Takes effect for an entity at its next match (Forget).
    void SetChain(bool on) { chain_ = on; }
    bool Chain() const { return chain_; }
    // A cell an opaque SLOD cell covers (sa::WorldSlod::LodCovered): its entities are hidden as if
    // it were opaque, and the host does not draw it. Reset by UpdateFades.
    void SetCovered(std::size_t cell, bool covered) { covered_[cell] = covered ? 1 : 0; }
    bool Covered(std::size_t cell) const { return covered_[cell] != 0; }
    // How many SA LODs the last Hide hid in chain mode where not all their cells were opaque: the
    // places where SA drew an LOD and the chain draws the HD models (or nothing while they stream).
    std::int32_t ChainHiddenLods() const { return chainHiddenLods_; }
    // Chain mode: the entities matched since the last call that are HD instances with an SA LOD
    // but in no LOD cell (a gap of the chain: without SA's LOD models, nothing draws them beyond
    // their own draw distance). Each entity slot is reported at its match (again after Forget).
    std::vector<std::int32_t> TakeUncovered() { return std::exchange(uncovered_, {}); }

    // How many entities of the last Hide matched a proxy instance / a covered LOD (diagnostics).
    std::int32_t MatchedInstances() const { return matchedInstances_; }
    std::int32_t MatchedLods() const { return matchedLods_; }

private:
    // Model id and position in centimetres: the IPL's float32 values, as both sides read them.
    using Key = std::tuple<std::int32_t, std::int32_t, std::int32_t, std::int32_t>;
    static bool ParseInstance(std::string_view text, Key& key);
    static Key KeyOf(const RenderEntity& entity);
    void Match(std::int32_t entity, const RenderEntity& data);

    std::vector<HlodCell> cells_;
    std::vector<float> fades_;
    std::vector<std::uint8_t> covered_;
    std::map<Key, std::int32_t> instanceCell_;        // proxy instance -> cell
    std::map<Key, std::int32_t> lodGroup_;            // covered SA LOD -> its cells (lodCells_)
    std::vector<std::vector<std::int32_t>> lodCells_;
    // Per entity slot: -2 not matched yet, -1 nothing, >= 0 a cell; a covered LOD is -3 - group.
    std::vector<std::int32_t> match_;
    // Per entity slot: the XY distance from a matched HD instance without an SA LOD to its cell's
    // farthest corner, -1 otherwise; and the reach Hide gave it (0: its own).
    std::vector<float> corner_;
    std::vector<float> reaches_;
    bool extendReach_{true};
    bool chain_{};
    std::int32_t chainHiddenLods_{};
    std::vector<std::int32_t> uncovered_;
    std::int32_t extended_{};
    float reach_{800.f};
    float band_{50.f};
    std::int32_t matchedInstances_{};
    std::int32_t matchedLods_{};
};

} // namespace sa
