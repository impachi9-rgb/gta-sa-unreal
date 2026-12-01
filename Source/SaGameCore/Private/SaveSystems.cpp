#include "SaveSystems.h"
#include "SaveBytes.h"

namespace sa {
namespace {

void PutMarker(savebytes::Out& out, const User3dMarker& m) {
    out.Put(m.isUsed);
    out.Put(m.padding);
    out.Put(m.position);
    out.Put(m.red);
    out.Put(m.green);
    out.Put(m.blue);
}

void PutJump(savebytes::Out& out, const StuntJump& j) {
    out.Put(j.startMin);
    out.Put(j.startMax);
    out.Put(j.endMin);
    out.Put(j.endMax);
    out.Put(j.camera);
    out.Put(j.reward);
    out.Put(j.done);
    out.Put(j.found);
    out.Put(j.padding);
}

StuntJump GetJump(savebytes::In& in) {
    StuntJump j;
    j.startMin = in.Get<Vector3>();
    j.startMax = in.Get<Vector3>();
    j.endMin = in.Get<Vector3>();
    j.endMax = in.Get<Vector3>();
    j.camera = in.Get<Vector3>();
    j.reward = in.Get<std::int32_t>();
    j.done = in.Get<std::uint8_t>();
    j.found = in.Get<std::uint8_t>();
    j.padding = in.Get<std::array<std::uint8_t, 2>>();
    return j;
}

}

std::int32_t User3dMarkers::Set(const Vector3& position, std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
    for (std::size_t i = 0; i < kCount; ++i) {
        User3dMarker& m = markers[i];
        if (m.isUsed == 0) {
            m.position = position;
            m.red = red;
            m.green = green;
            m.blue = blue;
            m.isUsed = 1;
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

std::vector<std::uint8_t> User3dMarkers::Save() const {
    savebytes::Out out;
    for (const User3dMarker& m : markers) {
        PutMarker(out, m);
    }
    return std::move(out.bytes);
}

std::size_t User3dMarkers::Load(const std::uint8_t* data, std::size_t size) {
    if (size < kSaveSize) {
        return 0;
    }
    savebytes::In in{data, size};
    for (User3dMarker& m : markers) {
        m.isUsed = in.Get<std::uint8_t>();
        m.padding = in.Get<std::array<std::uint8_t, 3>>();
        m.position = in.Get<Vector3>();
        m.red = in.Get<std::uint32_t>();
        m.green = in.Get<std::uint32_t>();
        m.blue = in.Get<std::uint32_t>();
    }
    return in.at;
}

std::vector<std::uint8_t> StuntJumps::Save() const {
    savebytes::Out out;
    out.Put(numJumps);
    for (std::size_t i = 0; i < kPoolSize; ++i) {
        if (used[i]) {
            PutJump(out, slots[i]);
        }
    }
    return std::move(out.bytes);
}

std::size_t StuntJumps::Load(const std::uint8_t* data, std::size_t size) {
    savebytes::In in{data, size};
    const auto count = in.Get<std::int32_t>();
    if (!in.ok) {
        return 0;
    }
    std::size_t next = 0;
    for (std::int32_t n = 0; n < count; ++n) {
        while (next < kPoolSize && used[next]) {
            ++next;
        }
        if (next == kPoolSize) {
            return 0;
        }
        slots[next] = GetJump(in);
        used[next] = true;
    }
    if (!in.ok) {
        return 0;
    }
    numJumps = count;
    return in.at;
}

std::vector<std::uint8_t> SaveIpls(std::span<const IplSaveSlot> slots) {
    savebytes::Out out;
    out.Put(std::uint32_t{0x100});
    for (std::size_t slot = 1; slot < 0x100; ++slot) {
        const bool saved = slot < slots.size() && slots[slot].used && slots[slot].loaded &&
                           slots[slot].disableDynamicStreaming;
        out.Put(static_cast<std::uint8_t>(saved));
    }
    return std::move(out.bytes);
}

std::vector<IplLoadAction> LoadIpls(std::span<const std::uint8_t> block, std::span<const IplSaveSlot> slots) {
    if (block.size() < 4 + 0xFF) {
        return {};
    }
    std::vector<IplLoadAction> actions(0x100, IplLoadAction::None);
    for (std::size_t slot = 1; slot < 0x100; ++slot) {
        if (slot >= slots.size() || !slots[slot].used) {
            continue;
        }
        if (block[4 + slot - 1] != 0) {
            actions[slot] = IplLoadAction::RequestAndIgnore;
        } else if (slots[slot].loaded && slots[slot].disableDynamicStreaming) {
            actions[slot] = IplLoadAction::RemoveAndIgnore;
        }
    }
    return actions;
}

}
