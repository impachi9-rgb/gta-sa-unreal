#include "TagManager.h"
#include "SaveBytes.h"

#include <cmath>
#include <limits>

namespace sa {

namespace {

// CWorld::SprayPaintWorld's alpha step (int16 at 0x8CDEF0).
constexpr std::int32_t kSprayAlphaChange = 8;

bool InRect(const TagRect& r, const Vector3& p) {
    return r.left <= p.x && p.x <= r.right && r.bottom <= p.y && p.y <= r.top;
}

}

TagRect ScriptTagRect(float x1, float y1, float x2, float y2) {
    // Cases 0x0702 / 0x0703: the x pair and the y pair are swapped when the first is larger
    // (FCOMP; TEST AH,0x41: the swap happens only for a strictly larger first value).
    TagRect r;
    r.left = x1 > x2 ? x2 : x1;
    r.right = x1 > x2 ? x1 : x2;
    r.bottom = y1 > y2 ? y2 : y1;
    r.top = y1 > y2 ? y1 : y2;
    return r;
}

void TagManager::Init() {
    tags.clear();
    numTagged = 0;
}

bool TagManager::AddTag(const Vector3& position, const Vector3& forward, std::int32_t hostId) {
    if (static_cast<std::int32_t>(tags.size()) >= kMaxTags) {
        return false;
    }
    tags.push_back(TagDesc{position, forward, 0, hostId});
    return true;
}

void TagManager::UpdateNumTagged() {
    numTagged = 0;
    for (const TagDesc& tag : tags) {
        numTagged += tag.alpha > kAlphaTagged ? 1 : 0;
    }
}

TagMessage TagManager::SetAlpha(std::size_t index, std::uint8_t alpha, bool wideScreen) {
    TagMessage message;
    if (index >= tags.size()) {
        return message;
    }
    TagDesc& tag = tags[index];
    const bool justTagged = alpha > kAlphaTagged && tag.alpha <= kAlphaTagged;
    tag.alpha = alpha;
    UpdateNumTagged();
    if (justTagged && !wideScreen) {
        message.show = true;
        message.total = static_cast<std::int32_t>(tags.size());
        message.tagged = numTagged;
        message.all = numTagged == message.total;
    }
    return message;
}

void TagManager::SetAlphaInArea(const TagRect& area, std::uint8_t alpha) {
    for (std::size_t i = tags.size(); i-- > 0;) {
        if (InRect(area, tags[i].position)) {
            tags[i].alpha = alpha;
        }
    }
    UpdateNumTagged();
}

std::int32_t TagManager::GetPercentageTaggedInArea(const TagRect& area) const {
    std::int32_t total = 0;
    std::int32_t tagged = 0;
    for (std::size_t i = tags.size(); i-- > 0;) {
        if (InRect(area, tags[i].position)) {
            ++total;
            tagged += tags[i].alpha > kAlphaTagged ? 1 : 0;
        }
    }
    // FILD, FIDIV and FMUL 100.0f (0x858628) each rounded to 24 bits, then _ftol (0x821B40).
    const float ratio = static_cast<float>(tagged) / static_cast<float>(total);
    const float percent = ratio * 100.0f;
    // _ftol goes through FISTP qword: NaN (no tag in the area, 0 / 0) is the 64-bit integer
    // indefinite 0x8000000000000000, and EAX keeps its low half, 0.
    if (std::isnan(percent)) {
        return 0;
    }
    return static_cast<std::int32_t>(percent);
}

std::int32_t TagManager::GetNearestTag(float x, float y) const {
    float best = std::numeric_limits<float>::max();
    std::int32_t found = -1;
    for (std::size_t i = tags.size(); i-- > 0;) {
        const float dx = x - tags[i].position.x;
        const float dy = y - tags[i].position.y;
        const float d = dx * dx + dy * dy;
        if (d < best) {
            best = d;
            found = static_cast<std::int32_t>(i);
        }
    }
    return found;
}

std::int32_t TagManager::SprayPaintWorld(const Vector3& position, Vector3& outDir, float radius, bool wideScreen,
                                         TagMessage& message) {
    const float radiusSq = radius * radius;
    bool found = false;
    bool finished = false;
    std::int32_t considered = 0;
    for (std::size_t i = 0; i < tags.size() && considered < 15; ++i) {
        const Vector3& p = tags[i].position;
        const float dx = position.x - p.x;
        const float dy = position.y - p.y;
        const float dz = position.z - p.z;
        if (dx * dx + dy * dy + dz * dz > radiusSq) {
            continue;
        }
        ++considered;
        found = true;
        outDir = tags[i].forward;
        const std::uint8_t current = tags[i].alpha;
        const std::int32_t raised = current + kSprayAlphaChange;
        const std::uint8_t next = static_cast<std::uint8_t>(raised < 0x100 ? raised : 0xFF);
        finished = finished || (current < 0xFF && next == 0xFF);
        const TagMessage shown = SetAlpha(i, next, wideScreen);
        message = shown.show ? shown : message;
    }
    return finished ? 2 : found ? 1 : 0;
}

std::vector<std::uint8_t> TagManager::Save() const {
    savebytes::Out out;
    out.Put(static_cast<std::uint32_t>(tags.size()));
    for (const TagDesc& tag : tags) {
        out.Put(tag.alpha);
    }
    return std::move(out.bytes);
}

std::size_t TagManager::Load(const std::uint8_t* data, std::size_t size) {
    savebytes::In in{data, size};
    in.Skip(4); // SaveDataToWorkBuffer(&ms_numTags, 4): the work buffer moves on by four bytes
    for (TagDesc& tag : tags) {
        tag.alpha = in.Get<std::uint8_t>();
    }
    return in.ok ? in.at : 0;
}

} // namespace sa
