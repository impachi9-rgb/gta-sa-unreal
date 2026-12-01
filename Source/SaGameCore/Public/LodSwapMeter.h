#pragma once

#include "SaCoreExport.h"
#include "WorldRenderer.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace sa {

// A measurement of the streamed world, not a port of the executable (docs/plan-streaming.ru.md,
// stage 0; docs/notes/streaming.ru.md): how often an HD entity and its LOD swap between two drawn
// frames, and how many of those swaps happen in one frame, without a transition.
//
// The executable keeps the fade alpha per model (CBaseModelInfo::m_nAlpha), not per entity: an
// entity whose model is already loaded is drawn at once with alpha 255, and its LOD is dropped
// in the same frame. With most models resident (the generous streaming of bug 151) almost every
// LOD <-> HD change is such a one-frame swap.
//
// Per entity e with a LOD parent p, between the previous drawn frame and this one (fades 0..1):
// - LOD -> HD: e was not drawn, now is, and p was drawn. Instant when e is drawn at full alpha.
// - HD -> LOD: e was drawn, now is not, p was not drawn and now is. Instant when p is drawn at
//   full alpha.
// - Repeat: a swap of either kind (instant or with a transition) of an entity that swapped less
//   than one second before (flicker at the edge of the draw distance).
// A pair that first comes into view together is no swap (p was not drawn before).
//
// Pops (stage 1): an entity of any kind that is no part of such a swap and
// - appears: was not drawn, now is at more than half alpha, and was in the previous frame's view;
// - vanishes: was drawn at more than half alpha, now is not, and is in both frames' views.
// With inView a swap also counts only when the entity drawn before (the LOD for LOD -> HD, the HD
// for HD -> LOD) was in the previous frame's view.
// A LOD whose child was drawn in either frame is part of a swap and no pop. A frame whose camera
// moved more than 20 m from the previous one (a teleport, CStreaming::LoadScene) counts no pops.
struct LodSwapCounts {
    // Distance classes of the entity from the camera: [0] nearer than 100 m, [1] nearer than
    // 300 m, [2] at any distance (each includes the nearer ones).
    static constexpr std::size_t kClasses = 3;
    std::int64_t frames{};
    std::int64_t lodToHdInstant[kClasses]{};
    std::int64_t hdToLodInstant[kClasses]{};
    std::int64_t lodToHdFaded[kClasses]{};
    std::int64_t hdToLodFaded[kClasses]{};
    std::int64_t repeats[kClasses]{};
    std::int64_t framesWithInstant{}; // frames with at least one instant swap at any distance
    std::int32_t worstFrame{};        // the most instant swaps (any distance) in one frame
    std::int64_t appearInstant[kClasses]{};
    std::int64_t vanishInstant[kClasses]{};
    std::int64_t framesWithPop{};     // frames with at least one pop at any distance
    std::int32_t worstPopFrame{};
    std::int64_t teleportFrames{};    // frames skipped for pops
};

// Whether entity's bounding sphere lies in the previous frame's view (previous) or in this one's.
using LodSwapInView = std::function<bool(std::int32_t entity, bool previous)>;

class SA_CORE_API LodSwapMeter {
public:
    // One drawn frame: fades[e] is the alpha (0..1) entity e is drawn with this frame, 0 when it
    // is not drawn; seconds is the time of the frame (game or host time, for the repeat window).
    // Returns the instant swaps of this frame at any distance.
    // Without inView no pops are counted.
    std::int32_t Frame(const std::vector<RenderEntity>& entities, const float* fades, std::size_t count,
                       const Vector3& camera, double seconds, const LodSwapInView& inView = {});
    const LodSwapCounts& Counts() const { return counts_; }
    // The next frame counts no pops (the scene changed at once, CStreaming::LoadScene).
    void SkipPopsOnce() { skipPops_ = true; }
    // The entities of the last frame's instant swaps (the HD entity) and pops, for diagnostics.
    const std::vector<std::int32_t>& LastInstant() const { return lastInstant_; }
    void Reset();

private:
    std::vector<float> previous_;
    std::vector<double> lastSwap_;
    std::vector<std::int32_t> lastInstant_;
    std::vector<std::uint8_t> childDrawn_; // bit 0: a child was drawn in the previous frame, bit 1: now
    bool hasPrevious_{};
    bool skipPops_{};
    Vector3 previousCamera_{};
    LodSwapCounts counts_;
};

// The alpha (0..1) each entity is drawn with from one ConstructRenderList, as
// FSaWorldStreamer::Draw takes it: 1 in the opaque and LOD lists and for an alpha-list entry
// without distance fade, CVisibilityPlugins::CalculateFadingAtomicAlpha / 255 for one with it,
// 0 for the rest.
SA_CORE_API void ListedFades(const WorldRenderer& renderer, const RenderLists& lists, std::vector<float>& fades);

} // namespace sa
