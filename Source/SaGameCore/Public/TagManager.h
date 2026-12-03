#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <array>
#include <functional>
#include <vector>

namespace sa {

// CTagManager (0x49CC50..0x49D160): the gang tags of the map. A tag is a building whose model
// has the IDE flag IS_TAG (0x100000); CEntity::SetModelIndex adds it at load (AddTag, 0x49CC90)
// in load order. Its alpha (the atomic's user value) goes up while the spray can paints it; above
// 228 it counts as tagged. The exe keeps CEntity pointers; the port keeps the entity's position
// and forward axis, and the host's own id for drawing.
constexpr std::uint32_t kIdeIsTag = 0x100000;

struct TagDesc {
    Vector3 position{}; // entity->GetPosition()
    Vector3 forward{};  // entity->GetMatrix().GetForward()
    std::uint8_t alpha{};
    std::int32_t hostId{-1};
};

// Host-owned atomic state, not a RenderWare memory layout. Pipeline IDs are explicit handles.
struct TagAtomicState {
    std::uint16_t userValue{};
    std::uint32_t geometryFlags{};
    std::array<std::uint32_t, 2> materialPipelineIds{};
};
using TagPositionQuery = std::function<const Vector3&(std::int32_t hostId)>;

// CRect as the script commands build it (cases 0x0702 and 0x0703 of 0x496E00): left and right
// are the smaller and larger x, top the larger y and bottom the smaller.
struct TagRect {
    float left{}, top{}, right{}, bottom{};
};
SA_CORE_API TagRect ScriptTagRect(float x1, float y1, float x2, float y2);

// CGarages::TriggerMessage of SetAlpha: TAG_ALL (-1, 5000, -1) or TAG_ONE (tagged, 5000, total).
struct TagMessage {
    bool show{};
    bool all{};
    std::int32_t tagged{};
    std::int32_t total{};
};

class SA_CORE_API TagManager {
public:
    static constexpr std::uint8_t kAlphaTagged = 0xE4; // tagged: alpha > 228
    static constexpr std::int32_t kMaxTags = 150;      // ms_tagDesc[150]

    void Init(); // ms_numTags = ms_numTagged = 0 (0x49CC50)
    void ShutdownForRestart(); // 0x49CC60: clear descriptor alphas, retain tags/atomic state.
    std::int32_t FindTagDesc(std::int32_t hostId) const; // 0x49CCB0: LAST match, -1 if absent.
    static bool IsTagModel(std::int32_t rwType, std::uint16_t flags, bool disabled); // 0x49CCE0
    static void SetAlpha(TagAtomicState& atomic, std::uint8_t alpha); // 0x49CD30
    static std::uint8_t GetAlpha(const TagAtomicState& atomic); // 0x49CD40
    std::uint8_t GetAlpha(std::int32_t hostId, const TagAtomicState* atomic) const; // 0x49CF90
    std::int32_t GetPercentageTagged() const; // 0x49CDA0: uses cached numTagged, not a recount.
    static void SetupAtomic(TagAtomicState& atomic, std::uint32_t tagPipelineId); // 0x49CE10
    // 0x49CEA0: resolve live entity position; duplicate descriptors share the host reference.
    const Vector3& GetTagPos(std::size_t index, const TagPositionQuery& position) const;
    // AddTag (0x49CC90): no bounds check in the exe; the port ignores tags past 150 and says so.
    bool AddTag(const Vector3& position, const Vector3& forward, std::int32_t hostId);
    // SetAlpha(CEntity&, alpha) (0x49CEC0): a tag that goes over 228 shows a message unless
    // the widescreen borders are on.
    TagMessage SetAlpha(std::size_t index, std::uint8_t alpha, bool wideScreen);
    // SetAlphaInArea (0x49CFE0): every tag in the rectangle (borders included).
    void SetAlphaInArea(const TagRect& area, std::uint8_t alpha);
    // GetPercentageTaggedInArea (0x49D0B0): FILD tagged, FIDIV total, FMUL 100.0f, _ftol, with
    // the precision control at 24 bits. No tag in the area divides 0 by 0: _ftol of that NaN
    // returns 0.
    std::int32_t GetPercentageTaggedInArea(const TagRect& area) const;
    // GetNearestTag (0x49D160): the closest tag in 2D, the later one of equal distance kept;
    // -1 when there are none (the exe reads before the array).
    std::int32_t GetNearestTag(float x, float y) const;
    // CWorld::SprayPaintWorld(posn, outDir, radius, true) (0x565B70) over the tags: the tags
    // whose position lies within radius (CWorld::FindObjectsInRange, 3D, at most 15) gain 8 alpha
    // each, capped at 255; outDir becomes the last one's forward. 0 none found, 1 found, 2 one
    // reached 255.
    std::int32_t SprayPaintWorld(const Vector3& position, Vector3& outDir, float radius, bool wideScreen,
                                 TagMessage& message);
    void UpdateNumTagged(); // 0x49CDE0
    // CTagManager::Save (0x5D3D60), block 20 of a saved game: ms_numTags as u32, then each tag's
    // alpha byte.
    std::vector<std::uint8_t> Save() const;
    // CTagManager::Load (0x5D3DA0). The executable passes ms_numTags to SaveDataToWorkBuffer
    // instead of reading it, so the file's count is stepped over and the alphas of the tags the
    // map has now are read. Returns the bytes used, or 0 when the block is shorter than that.
    // ms_numTagged is left as it was; DoGameSpecificStuffAfterSucessLoad calls UpdateNumTagged.
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    std::vector<TagDesc> tags;
    std::int32_t numTagged{};
};

} // namespace sa
