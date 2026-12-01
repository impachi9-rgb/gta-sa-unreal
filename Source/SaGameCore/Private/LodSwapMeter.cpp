#include "LodSwapMeter.h"

#include <algorithm>

namespace sa {

namespace {
constexpr double kRepeatWindowSeconds = 1.0;
constexpr float kPopAlpha = 0.5f;
constexpr float kTeleportMetres = 20.0f;
constexpr float kClassLimits[LodSwapCounts::kClasses] = {100.f, 300.f, 1.0e18f};
} // namespace

void LodSwapMeter::Reset() {
    previous_.clear();
    lastSwap_.clear();
    hasPrevious_ = false;
    counts_ = {};
}

std::int32_t LodSwapMeter::Frame(const std::vector<RenderEntity>& entities, const float* fades, std::size_t count,
                                 const Vector3& camera, double seconds, const LodSwapInView& inView) {
    count = std::min(count, entities.size());
    if (previous_.size() < count) {
        previous_.resize(count, 0.f);
        lastSwap_.resize(count, -1.0e9);
    }
    const auto drawnNow = [&](std::int32_t index) {
        return index >= 0 && static_cast<std::size_t>(index) < count ? fades[index] : 0.f;
    };
    const auto drawnBefore = [&](std::int32_t index) {
        return index >= 0 && static_cast<std::size_t>(index) < previous_.size() ? previous_[static_cast<std::size_t>(index)] : 0.f;
    };
    std::int32_t instant = 0;
    lastInstant_.clear();
    if (hasPrevious_) {
        for (std::size_t e = 0; e < count; ++e) {
            const RenderEntity& entity = entities[e];
            const std::int32_t lod = entity.lod;
            if (lod < 0 || entity.removed) {
                continue;
            }
            const float before = previous_[e];
            const float now = fades[e];
            const float lodBefore = drawnBefore(lod);
            const float lodNow = drawnNow(lod);
            const bool lodToHd = before <= 0.f && now > 0.f && lodBefore > 0.f;
            const bool hdToLod = before > 0.f && now <= 0.f && lodBefore <= 0.f && lodNow > 0.f;
            if (!lodToHd && !hdToLod) {
                continue;
            }
            // With inView, a swap counts only where it could be seen: the entity drawn before (the
            // LOD for LOD -> HD, the HD for HD -> LOD) was in the previous frame's view. The host
            // keeps the last fade of an instance out of view, so a pair coming into view would
            // otherwise look like a swap.
            if (inView && !inView(lodToHd ? lod : static_cast<std::int32_t>(e), true)) {
                continue;
            }
            const bool isInstant = lodToHd ? now >= 1.f : lodNow >= 1.f;
            const float dx = entity.position.x - camera.x;
            const float dy = entity.position.y - camera.y;
            const float dz = entity.position.z - camera.z;
            const float distance2 = dx * dx + dy * dy + dz * dz;
            const bool repeat = seconds - lastSwap_[e] < kRepeatWindowSeconds;
            lastSwap_[e] = seconds;
            for (std::size_t c = 0; c < LodSwapCounts::kClasses; ++c) {
                if (distance2 >= kClassLimits[c] * kClassLimits[c]) {
                    continue;
                }
                std::int64_t* bucket = lodToHd ? (isInstant ? counts_.lodToHdInstant : counts_.lodToHdFaded)
                                               : (isInstant ? counts_.hdToLodInstant : counts_.hdToLodFaded);
                ++bucket[c];
                counts_.repeats[c] += repeat ? 1 : 0;
            }
            instant += isInstant ? 1 : 0;
            if (isInstant) {
                lastInstant_.push_back(static_cast<std::int32_t>(e));
            }
        }
        ++counts_.frames;
        counts_.framesWithInstant += instant > 0 ? 1 : 0;
        counts_.worstFrame = std::max(counts_.worstFrame, instant);
        const float mx = camera.x - previousCamera_.x;
        const float my = camera.y - previousCamera_.y;
        const float mz = camera.z - previousCamera_.z;
        const bool teleport = skipPops_ || mx * mx + my * my + mz * mz > kTeleportMetres * kTeleportMetres;
        counts_.teleportFrames += inView && teleport ? 1 : 0;
        if (inView && !teleport) {
            childDrawn_.assign(count, 0);
            for (std::size_t e = 0; e < count; ++e) {
                const std::int32_t lod = entities[e].lod;
                if (lod >= 0 && static_cast<std::size_t>(lod) < count && !entities[e].removed) {
                    childDrawn_[static_cast<std::size_t>(lod)] |= static_cast<std::uint8_t>(
                        (previous_[e] > 0.f ? 1 : 0) | (fades[e] > 0.f ? 2 : 0));
                }
            }
            std::int32_t pops = 0;
            for (std::size_t e = 0; e < count; ++e) {
                const RenderEntity& entity = entities[e];
                const float before = previous_[e];
                const float now = fades[e];
                const bool appear = before <= 0.f && now > kPopAlpha;
                const bool vanish = before > kPopAlpha && now <= 0.f;
                if ((!appear && !vanish) || entity.removed || childDrawn_[e] != 0) {
                    continue;
                }
                // The LOD drawn before (appear) or now (vanish): a swap, counted above.
                if (entity.lod >= 0 && (appear ? drawnBefore(entity.lod) : drawnNow(entity.lod)) > 0.f) {
                    continue;
                }
                // In the previous view (appear) or in both views (vanish: it was seen and still could be).
                if (!inView(static_cast<std::int32_t>(e), true) || (vanish && !inView(static_cast<std::int32_t>(e), false))) {
                    continue;
                }
                const float dx = entity.position.x - camera.x;
                const float dy = entity.position.y - camera.y;
                const float dz = entity.position.z - camera.z;
                const float distance2 = dx * dx + dy * dy + dz * dz;
                for (std::size_t c = 0; c < LodSwapCounts::kClasses; ++c) {
                    if (distance2 < kClassLimits[c] * kClassLimits[c]) {
                        ++(appear ? counts_.appearInstant : counts_.vanishInstant)[c];
                    }
                }
                ++pops;
                lastInstant_.push_back(static_cast<std::int32_t>(e));
            }
            counts_.framesWithPop += pops > 0 ? 1 : 0;
            counts_.worstPopFrame = std::max(counts_.worstPopFrame, pops);
        }
    }
    std::copy(fades, fades + count, previous_.begin());
    std::fill(previous_.begin() + static_cast<std::ptrdiff_t>(count), previous_.end(), 0.f);
    hasPrevious_ = true;
    skipPops_ = false;
    previousCamera_ = camera;
    return instant;
}

void ListedFades(const WorldRenderer& renderer, const RenderLists& lists, std::vector<float>& fades) {
    const auto& entities = renderer.Entities();
    fades.assign(entities.size(), 0.f);
    for (const auto index : lists.visibleEntities) {
        fades[static_cast<std::size_t>(index)] = 1.f;
    }
    for (const auto index : lists.visibleLods) {
        fades[static_cast<std::size_t>(index)] = 1.f;
    }
    for (const auto* list : {&lists.alphaEntities, &lists.alphaUnderwaterEntities}) {
        for (const auto& entry : *list) {
            const auto index = static_cast<std::size_t>(entry.entity);
            fades[index] = entities[index].distanceFade
                               ? static_cast<float>(renderer.FadingAlpha(entry.entity, entry.distance)) / 255.f
                               : 1.f;
        }
    }
}

} // namespace sa
