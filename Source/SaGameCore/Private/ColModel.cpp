#include "ColModel.h"

#include <algorithm>
#include <cstring>

namespace sa {
namespace {

constexpr std::size_t kFileInfoSize = 8;    // fourcc, size
constexpr std::size_t kFileHeaderSize = 32; // FileInfo, name[22], model id
constexpr std::size_t kV2HeaderSize = 0x4C;
constexpr std::size_t kV3HeaderSize = 88;
constexpr std::size_t kV4HeaderSize = 92;

// Bounds-checked little-endian reader over one record.
class Reader {
public:
    Reader(std::span<const std::uint8_t> data) : data_(data) {}

    bool Has(std::size_t offset, std::size_t size) const {
        return offset <= data_.size() && size <= data_.size() - offset;
    }
    template <typename T> T Get(std::size_t offset) const {
        T value;
        std::memcpy(&value, data_.data() + offset, sizeof(T));
        return value;
    }
    Vector3 Vector(std::size_t offset) const {
        return {Get<float>(offset), Get<float>(offset + 4), Get<float>(offset + 8)};
    }
    ColSurface Surface(std::size_t offset) const {
        return {data_[offset], data_[offset + 1], data_[offset + 2], data_[offset + 3]};
    }
    ColVertex Compressed(std::size_t offset) const {
        return {Get<std::int16_t>(offset), Get<std::int16_t>(offset + 2), Get<std::int16_t>(offset + 4)};
    }
    ColTriangle Triangle(std::size_t offset) const {
        return {Get<std::uint16_t>(offset), Get<std::uint16_t>(offset + 2), Get<std::uint16_t>(offset + 4),
                data_[offset + 6], data_[offset + 7]};
    }

private:
    std::span<const std::uint8_t> data_;
};

int Version(const std::uint8_t* tag) {
    if (std::memcmp(tag, "COLL", 4) == 0) return 1;
    if (std::memcmp(tag, "COL2", 4) == 0) return 2;
    if (std::memcmp(tag, "COL3", 4) == 0) return 3;
    if (std::memcmp(tag, "COL4", 4) == 0) return 4;
    return 0;
}

bool Fail(std::string* error, std::string message) {
    if (error) {
        *error = std::move(message);
    }
    return false;
}

// LoadCollisionModel (0x537580): counted arrays after the version 1 bounds.
bool LoadVersion1(const Reader& r, std::size_t size, ColModel& model, std::string* error) {
    if (!r.Has(kFileHeaderSize, 40)) {
        return Fail(error, "truncated COLL bounds");
    }
    std::size_t at = kFileHeaderSize;
    model.sphereRadius = r.Get<float>(at);
    model.sphereCentre = r.Vector(at + 4);
    model.boxMin = r.Vector(at + 16);
    model.boxMax = r.Vector(at + 28);
    at += 40;
    const auto count = [&](std::uint32_t& value) {
        if (!r.Has(at, 4)) {
            return false;
        }
        value = r.Get<std::uint32_t>(at);
        at += 4;
        return true;
    };
    std::uint32_t n = 0;
    if (!count(n) || !r.Has(at, std::size_t{n} * 20)) return Fail(error, "truncated COLL spheres");
    for (std::uint32_t i = 0; i < n; ++i, at += 20) {
        model.spheres.push_back({r.Vector(at + 4), r.Get<float>(at), r.Surface(at + 16)});
    }
    // The version 1 line count is read and skipped.
    if (!count(n)) return Fail(error, "truncated COLL lines");
    if (!count(n) || !r.Has(at, std::size_t{n} * 28)) return Fail(error, "truncated COLL boxes");
    for (std::uint32_t i = 0; i < n; ++i, at += 28) {
        model.boxes.push_back({r.Vector(at), r.Vector(at + 12), r.Surface(at + 24)});
    }
    if (!count(n) || !r.Has(at, std::size_t{n} * 12)) return Fail(error, "truncated COLL vertices");
    for (std::uint32_t i = 0; i < n; ++i, at += 12) {
        model.floatVertices.push_back(r.Vector(at));
    }
    // LoadCollisionModel compresses version 1 vertices to the int16 / 128 format (not
    // checked against the executable: the converted content has no COLL records).
    for (const auto& v : model.floatVertices) {
        model.vertices.push_back({static_cast<std::int16_t>(v.x * 128.0f), static_cast<std::int16_t>(v.y * 128.0f),
                                  static_cast<std::int16_t>(v.z * 128.0f)});
    }
    if (!count(n) || !r.Has(at, std::size_t{n} * 16)) return Fail(error, "truncated COLL faces");
    for (std::uint32_t i = 0; i < n; ++i, at += 16) {
        const auto surface = r.Surface(at + 12);
        model.triangles.push_back({static_cast<std::uint16_t>(r.Get<std::uint32_t>(at)),
                                   static_cast<std::uint16_t>(r.Get<std::uint32_t>(at + 4)),
                                   static_cast<std::uint16_t>(r.Get<std::uint32_t>(at + 8)),
                                   surface.material, surface.light});
    }
    (void)size;
    return true;
}

std::uint32_t VertexCount(const std::vector<ColTriangle>& triangles) {
    std::uint32_t count = 0;
    for (const auto& t : triangles) {
        count = std::max<std::uint32_t>(count, std::max({t.a, t.b, t.c}) + 1u);
    }
    return count;
}

// LoadCollisionModelVer2/3/4: fixed header, then arrays at offsets measured from the
// record start plus 4 (the fourcc).
bool LoadVersion2Plus(const Reader& r, int version, std::size_t size, ColModel& model, std::string* error) {
    const std::size_t headerSize = version == 2 ? kV2HeaderSize : version == 3 ? kV3HeaderSize : kV4HeaderSize;
    const std::size_t h = kFileHeaderSize;
    if (!r.Has(h, headerSize)) {
        return Fail(error, "truncated COL header");
    }
    model.boxMin = r.Vector(h);
    model.boxMax = r.Vector(h + 12);
    model.sphereCentre = r.Vector(h + 24);
    model.sphereRadius = r.Get<float>(h + 36);
    const auto spheres = r.Get<std::uint16_t>(h + 40);
    const auto boxes = r.Get<std::uint16_t>(h + 42);
    const auto faces = r.Get<std::uint16_t>(h + 44);
    const auto lines = r.Get<std::uint8_t>(h + 46);
    const auto flags = r.Get<std::uint32_t>(h + 48);
    const auto offSpheres = r.Get<std::uint32_t>(h + 52);
    const auto offBoxes = r.Get<std::uint32_t>(h + 56);
    const auto offLines = r.Get<std::uint32_t>(h + 60);
    const auto offVerts = r.Get<std::uint32_t>(h + 64);
    const auto offFaces = r.Get<std::uint32_t>(h + 68);
    model.hasCollisionVolumes = (flags & 2) != 0;
    if (size == kFileHeaderSize + headerSize) {
        return true; // header only
    }
    const auto at = [](std::uint32_t offset) { return std::size_t{offset} + 4; };
    if (offSpheres) {
        if (!r.Has(at(offSpheres), std::size_t{spheres} * 20)) return Fail(error, "COL spheres out of range");
        for (std::size_t i = 0, p = at(offSpheres); i < spheres; ++i, p += 20) {
            model.spheres.push_back({r.Vector(p), r.Get<float>(p + 12), r.Surface(p + 16)});
        }
    }
    if (offBoxes) {
        if (!r.Has(at(offBoxes), std::size_t{boxes} * 28)) return Fail(error, "COL boxes out of range");
        for (std::size_t i = 0, p = at(offBoxes); i < boxes; ++i, p += 28) {
            model.boxes.push_back({r.Vector(p), r.Vector(p + 12), r.Surface(p + 24)});
        }
    }
    if (offLines) {
        if (!r.Has(at(offLines), std::size_t{lines} * 32)) return Fail(error, "COL lines out of range");
        for (std::size_t i = 0, p = at(offLines); i < lines; ++i, p += 32) {
            model.lines.push_back({r.Vector(p), r.Get<float>(p + 12), r.Vector(p + 16), r.Get<float>(p + 28)});
        }
    }
    if (offFaces) {
        if (!r.Has(at(offFaces), std::size_t{faces} * 8)) return Fail(error, "COL faces out of range");
        for (std::size_t i = 0, p = at(offFaces); i < faces; ++i, p += 8) {
            model.triangles.push_back(r.Triangle(p));
        }
        // CCollisionData::GetFaceGroups: a uint32 count right before the faces and the
        // groups before that.
        if (flags & 8) {
            const std::size_t countAt = at(offFaces) - 4;
            if (!r.Has(countAt, 4)) return Fail(error, "COL face group count out of range");
            const auto groups = r.Get<std::uint32_t>(countAt);
            if (std::size_t{groups} * 28 > countAt || !r.Has(countAt - std::size_t{groups} * 28, std::size_t{groups} * 28)) {
                return Fail(error, "COL face groups out of range");
            }
            for (std::size_t i = 0, p = countAt - std::size_t{groups} * 28; i < groups; ++i, p += 28) {
                model.faceGroups.push_back({r.Vector(p), r.Vector(p + 12), r.Get<std::uint16_t>(p + 24),
                                            r.Get<std::uint16_t>(p + 26)});
            }
        }
    }
    if (offVerts) {
        const auto count = VertexCount(model.triangles);
        if (!r.Has(at(offVerts), std::size_t{count} * 6)) return Fail(error, "COL vertices out of range");
        for (std::size_t i = 0, p = at(offVerts); i < count; ++i, p += 6) {
            model.vertices.push_back(r.Compressed(p));
        }
    } else if (!model.triangles.empty()) {
        return Fail(error, "COL faces without vertices");
    }
    if (version >= 3) {
        const auto shadowFaces = r.Get<std::uint32_t>(h + 76);
        const auto offShadowVerts = r.Get<std::uint32_t>(h + 80);
        const auto offShadowFaces = r.Get<std::uint32_t>(h + 84);
        // bHasShadowInfo needs both offsets and a face count.
        if (offShadowFaces && offShadowVerts && shadowFaces) {
            if (!r.Has(at(offShadowFaces), std::size_t{shadowFaces} * 8)) return Fail(error, "COL shadow faces out of range");
            for (std::size_t i = 0, p = at(offShadowFaces); i < shadowFaces; ++i, p += 8) {
                model.shadowTriangles.push_back(r.Triangle(p));
            }
            const auto count = VertexCount(model.shadowTriangles);
            if (!r.Has(at(offShadowVerts), std::size_t{count} * 6)) return Fail(error, "COL shadow vertices out of range");
            for (std::size_t i = 0, p = at(offShadowVerts); i < count; ++i, p += 6) {
                model.shadowVertices.push_back(r.Compressed(p));
            }
        }
    }
    return true;
}

}

bool LoadCollisionFile(std::span<const std::uint8_t> bytes, std::vector<ColFileEntry>& entries, std::string* error) {
    std::size_t position = 0;
    while (bytes.size() - position >= kFileInfoSize) {
        const int version = Version(bytes.data() + position);
        if (!version) {
            break; // padding after the last record
        }
        std::uint32_t declared;
        std::memcpy(&declared, bytes.data() + position + 4, 4);
        const std::size_t total = std::size_t{declared} + kFileInfoSize;
        if (total < kFileHeaderSize || total > bytes.size() - position) {
            return Fail(error, "COL record size out of range at offset " + std::to_string(position));
        }
        const auto record = bytes.subspan(position, total);
        ColFileEntry entry;
        entry.version = version;
        const char* name = reinterpret_cast<const char*>(record.data() + 8);
        entry.name.assign(name, std::find(name, name + 22, char{0}));
        std::memcpy(&entry.modelId, record.data() + 30, 2);
        const Reader reader(record);
        const bool ok = version == 1 ? LoadVersion1(reader, total, entry.model, error)
                                     : LoadVersion2Plus(reader, version, total, entry.model, error);
        if (!ok) {
            if (error) {
                *error = entry.name + ": " + *error;
            }
            return false;
        }
        entries.push_back(std::move(entry));
        position += total;
    }
    return true;
}

}
