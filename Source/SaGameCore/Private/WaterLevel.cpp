#include "WaterLevel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <utility>

namespace sa {
namespace {

constexpr float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }

std::int32_t Truncate(float value) {
    if (!std::isfinite(value) || value >= 0x1p63f || value < -0x1p63f) {
        return 0;
    }
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(
        static_cast<std::int64_t>(value)));
}

std::int8_t Flow(float value) {
    return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(Truncate(value * 64.f)));
}

std::uint8_t PolygonFlags(std::uint32_t flags) {
    return static_cast<std::uint8_t>(((flags & 1) ? 0 : 2) | ((flags & 2) ? 4 : 0));
}

const std::array<float, 256>& SineTable() {
    static const auto table = [] {
        std::array<float, 256> values{};
        for (std::size_t i = 0; i < values.size(); ++i) {
            values[i] = std::sin(static_cast<float>(i) * F(0x3CC90FDB));
        }
        return values;
    }();
    return table;
}

float SineIndex(float index) {
    return SineTable()[static_cast<std::uint32_t>(Truncate(index)) & 255];
}

Vector3 Normalise(Vector3 v) {
    const float inverse = 1.f / std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

struct WavePhases {
    std::array<float, 3> indices;
    float multiplier;
};

WavePhases Phases(std::int32_t x, std::int32_t y, const WaterWaveInputs& in) {
    const auto ax = x < 0 ? 0u - static_cast<std::uint32_t>(x) : static_cast<std::uint32_t>(x);
    const auto ay = y < 0 ? 0u - static_cast<std::uint32_t>(y) : static_cast<std::uint32_t>(y);
    constexpr std::array mx{1.f, .85f, .73f, .77f, .75f, .8f, .73f, .8f};
    constexpr std::array my{.75f, .9f, .95f, .82f, .7f, .75f, .9f, 1.f};
    // NEG wraps INT_MIN in the original, so its FILD input remains negative.
    const float fx = static_cast<float>(std::bit_cast<std::int32_t>(ax));
    const float fy = static_cast<float>(std::bit_cast<std::int32_t>(ay));
    const auto time = in.timeInMilliseconds - in.waterTimeOffset;
    const float a = static_cast<float>(time % 5000u) * F(0x3AA4B5BE)
        + (fx + fy) * F(0x3DC90FDB);
    const float b = (static_cast<float>(time % 3500u) * F(0x3AEB4CC7)
        + fy * F(0x3DF775FA)) + fx * F(0x3E7775FA);
    const float c = static_cast<float>(time % 3000u) * F(0x3B09421F)
        + fy * F(0x3EA0D97C);
    return {{a * F(0x4222F983), b * F(0x4222F983), c * F(0x4222F983)},
        (mx[(ax / 2) & 7] * my[(ay / 2) & 7]) * in.wavyness};
}

float WaveHeight(std::int32_t x, std::int32_t y, float big, float small,
    const WaterWaveInputs& in, float height = 0.f) {
    const auto phase = Phases(x, y, in);
    height += ((SineIndex(phase.indices[0]) * 2.f) * phase.multiplier) * big;
    height += (SineIndex(phase.indices[1]) * phase.multiplier) * small;
    height += ((SineIndex(phase.indices[2]) * .5f) * phase.multiplier) * small;
    return height;
}

bool Vertical(float height, float z, std::uint8_t flags) {
    return !((flags & 4) && height - 6.f > z) && !(height + 20.f < z);
}

float Interpolate(float origin, float a, float b, float u, float v) {
    return ((a - origin) * u + (b - origin) * v) + origin;
}

}

WaterWaveResult CalculateWaterWaves(std::int32_t x, std::int32_t y, float big,
    float small, const WaterWaveInputs& in, float initialHeight) {
    const auto phase = Phases(x, y, in);
    const float a = -(((SineIndex(phase.indices[0] + 64.f) * 2.f)
        * phase.multiplier) * big) * F(0x3DC90FDB);
    const float b = ((SineIndex(phase.indices[1] + 64.f) * phase.multiplier)
        * small) * F(0x3E7775FA);
    const float c = (((SineIndex(phase.indices[2] + 64.f) * .5f)
        * phase.multiplier) * small) * F(0x3EA0D97C);
    WaterWaveResult result;
    result.height = WaveHeight(x, y, big, small, in, initialHeight);
    result.normal = Normalise({(a + b) + c, a + b, 1.f});
    const auto n = result.normal;
    const float brightness = ((n.z + n.y) + n.x) * F(0x3F13B646);
    result.colorMultiplier = std::max(brightness, 0.f) * F(0x3F266666) + F(0x3E8A3D71);
    const float glare = ((n.z * F(0x3F13B646) + n.y * F(0x3F13B646))
        + n.x * F(0x3F13B646)) * 8.f - 5.f;
    result.glare = std::clamp(glare, 0.f, F(0x3F7D70A4)) * in.sunGlare;
    return result;
}

std::uint16_t WaterLevel::AddWaterLevelVertex(WaterVertexInput vertex) {
    if (vertex.x <= -3000 || vertex.x >= 3000 || vertex.y <= -3000 || vertex.y >= 3000) {
        vertex.x = std::clamp(vertex.x, -3000, 3000);
        vertex.y = std::clamp(vertex.y, -3000, 3000);
        vertex.parameters = {0,1,0,0,0};
    }
    for (std::size_t i = 0; i < vertices_.size(); ++i) {
        const auto& old = vertices_[i];
        if (old.x == vertex.x && old.y == vertex.y && old.parameters.z == vertex.parameters.z) {
            return static_cast<std::uint16_t>(i);
        }
    }
    if (vertices_.size() >= 0x8000) {
        return 0xFFFF;
    }
    vertices_.push_back({static_cast<std::int16_t>(vertex.x),
        static_cast<std::int16_t>(vertex.y), vertex.parameters});
    return static_cast<std::uint16_t>(vertices_.size() - 1);
}

bool WaterLevel::AddWaterLevelQuad(const std::array<WaterVertexInput, 4>& input,
    std::uint32_t flags) {
    if (std::all_of(input.begin(), input.end(), [&](auto v) { return v.x == input[0].x; })
        || std::all_of(input.begin(), input.end(), [&](auto v) { return v.y == input[0].y; })) {
        return true;
    }
    WaterQuad quad;
    for (std::size_t i = 0; i < 4; ++i) {
        quad.vertices[i] = AddWaterLevelVertex(input[i]);
        if (quad.vertices[i] == 0xFFFF) { return false; }
    }
    std::stable_sort(quad.vertices.begin(), quad.vertices.end(), [&](auto a, auto b) {
        const auto& va = vertices_[a];
        const auto& vb = vertices_[b];
        return va.y == vb.y ? va.x < vb.x : va.y < vb.y;
    });
    const auto& a = vertices_[quad.vertices[0]];
    const auto& b = vertices_[quad.vertices[1]];
    const auto& c = vertices_[quad.vertices[2]];
    const auto& d = vertices_[quad.vertices[3]];
    if (a.y != b.y || c.y != d.y || a.x != c.x || b.x != d.x
        || a.x == b.x || a.y == c.y || quads_.size() >= 0x4000) {
        return false;
    }
    quad.flags = PolygonFlags(flags);
    quads_.push_back(quad);
    return true;
}

bool WaterLevel::AddWaterLevelTriangle(const std::array<WaterVertexInput, 3>& input,
    std::uint32_t flags) {
    if ((input[0].x == input[1].x && input[0].x == input[2].x)
        || (input[0].y == input[1].y && input[0].y == input[2].y)) {
        return true;
    }
    WaterTriangle triangle;
    for (std::size_t i = 0; i < 3; ++i) {
        triangle.vertices[i] = AddWaterLevelVertex(input[i]);
        if (triangle.vertices[i] == 0xFFFF) { return false; }
    }
    auto& v = triangle.vertices;
    if (vertices_[v[0]].y == vertices_[v[2]].y) {
        std::swap(v[1], v[2]);
    } else if (vertices_[v[0]].y != vertices_[v[1]].y) {
        std::rotate(v.begin(), v.begin() + 1, v.end());
    }
    if (vertices_[v[0]].x >= vertices_[v[1]].x) {
        std::swap(v[0], v[1]);
    }
    const auto& a = vertices_[v[0]];
    const auto& b = vertices_[v[1]];
    const auto& c = vertices_[v[2]];
    if (a.y != b.y || a.y == c.y || a.x == b.x || (c.x != a.x && c.x != b.x)
        || triangles_.size() >= 0x4000) {
        return false;
    }
    triangle.flags = PolygonFlags(flags);
    triangles_.push_back(triangle);
    return true;
}

bool WaterLevel::AddToBlock(int x, int y, std::uint16_t polygon) {
    auto& block = blocks_[x * 12 + y];
    if ((block >> 14) == 0) {
        block = polygon;
    } else if ((block >> 14) != 3) {
        if (blockList_.size() + 3 > 0x4000) {
            return false;
        }
        const auto offset = static_cast<std::uint16_t>(blockList_.size());
        blockList_.insert(blockList_.end(), {block, polygon, 0});
        block = static_cast<std::uint16_t>(0xC000 | offset);
    } else {
        if (blockList_.size() == 0x4000) { return false; }
        // Fill iterates one block at a time, so its terminator is always last.
        blockList_.back() = polygon;
        blockList_.push_back(0);
    }
    return true;
}

bool WaterLevel::FillQuadsAndTrianglesList() {
    blocks_.fill(0);
    blockList_.clear();
    for (int x = 0; x < 12; ++x) {
        for (int y = 0; y < 12; ++y) {
            const int minX = x * 500 - 3000, minY = y * 500 - 3000;
            for (std::size_t i = 0; i < quads_.size(); ++i) {
                const auto& v = quads_[i].vertices;
                if (vertices_[v[1]].x > minX && vertices_[v[0]].x < minX + 500
                    && vertices_[v[2]].y > minY && vertices_[v[0]].y < minY + 500) {
                    if (!AddToBlock(x, y, static_cast<std::uint16_t>(0x4000 | i))) { return false; }
                }
            }
            for (std::size_t i = 0; i < triangles_.size(); ++i) {
                const auto& v = triangles_[i].vertices;
                const int a = vertices_[v[0]].y, b = vertices_[v[2]].y;
                if (vertices_[v[1]].x > minX && vertices_[v[0]].x < minX + 500
                    && std::max(a, b) > minY && std::min(a, b) < minY + 500) {
                    if (!AddToBlock(x, y, static_cast<std::uint16_t>(0x8000 | i))) { return false; }
                }
            }
        }
    }
    return true;
}

bool WaterLevel::TestPolygon(std::uint16_t encoded, const Vector3& p, float& level,
    float* big, float* small) const {
    const bool quad = (encoded >> 14) == 1;
    const auto id = encoded & 0x3FFF;
    const auto indices = quad ? std::span<const std::uint16_t>(quads_[id].vertices)
        : std::span<const std::uint16_t>(triangles_[id].vertices);
    const auto& a = vertices_[indices[0]];
    const auto& b = vertices_[indices[1]];
    const auto& c = vertices_[indices[2]];
    const float minY = quad ? static_cast<float>(a.y) : static_cast<float>(std::min(a.y,c.y));
    const float maxY = quad ? static_cast<float>(c.y) : static_cast<float>(std::max(a.y,c.y));
    if (!(p.x >= a.x && p.x <= b.x && p.y >= minY && p.y <= maxY)) {
        return false;
    }
    const float u = (p.x - static_cast<float>(a.x)) / static_cast<float>(b.x - a.x);
    const float v = (p.y - static_cast<float>(a.y)) / static_cast<float>(c.y - a.y);
    float z{}, bw{}, sw{};
    if (quad && u + v > 1.f) {
        const auto& d = vertices_[indices[3]].parameters;
        z = Interpolate(d.z, c.parameters.z, b.parameters.z, 1.f-u, 1.f-v);
        bw = Interpolate(d.bigWaves, b.parameters.bigWaves, c.parameters.bigWaves, 1.f-v, 1.f-u);
        sw = Interpolate(d.smallWaves, b.parameters.smallWaves, c.parameters.smallWaves, 1.f-v, 1.f-u);
    } else if (!quad && a.x != c.x) {
        if (!(u >= v)) {
            return false;
        }
        z = Interpolate(b.parameters.z, c.parameters.z, a.parameters.z, v, 1.f-u);
        bw = Interpolate(b.parameters.bigWaves, a.parameters.bigWaves, c.parameters.bigWaves, 1.f-u, v);
        sw = Interpolate(b.parameters.smallWaves, a.parameters.smallWaves, c.parameters.smallWaves, 1.f-u, v);
    } else {
        if (!quad && u + v > 1.f) {
            return false;
        }
        z = Interpolate(a.parameters.z, c.parameters.z, b.parameters.z, v, u);
        bw = quad ? Interpolate(a.parameters.bigWaves, c.parameters.bigWaves, b.parameters.bigWaves, v, u)
            : Interpolate(a.parameters.bigWaves, b.parameters.bigWaves, c.parameters.bigWaves, u, v);
        sw = Interpolate(a.parameters.smallWaves, c.parameters.smallWaves, b.parameters.smallWaves, v, u);
    }
    level = z;
    if (big) {
        *big = bw;
        if (small) {
            *small = sw;
        }
    }
    const auto flags = quad ? quads_[id].flags : triangles_[id].flags;
    return (quad && !big) || Vertical(level, p.z, flags);
}

bool WaterLevel::GetWaterLevelNoWaves(const Vector3& p, float& level,
    float* big, float* small) const {
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
        return false;
    }
    const float fx = std::floor(p.x * F(0x3B03126F) + 6.f);
    const float fy = std::floor(p.y * F(0x3B03126F) + 6.f);
    if (fx < 0.f || fx >= 12.f || fy < 0.f || fy >= 12.f) {
        level = 0.f;
        if (big) { *big = 1.f; }
        if (small) { *small = 0.f; }
        return true;
    }
    const auto block = blocks_[static_cast<int>(fx) * 12 + static_cast<int>(fy)];
    if ((block >> 14) == 3) {
        for (std::size_t i = block & 0x3FFF; blockList_[i] != 0; ++i) {
            if (TestPolygon(blockList_[i], p, level, big, small)) {
                return true;
            }
        }
        return false;
    }
    return block != 0 && TestPolygon(block, p, level, big, small);
}

bool WaterLevel::GetWaterLevel(const Vector3& p, float& level, bool touching,
    const WaterWaveInputs& in, Vector3* normal) const {
    float big{}, small{};
    if (!GetWaterLevelNoWaves(p, level, &big, &small)) {
        return false;
    }
    if (level - p.z > 3.f && !touching) {
        level = 0.f;
        return false;
    }
    const float hx = p.x * .5f, hy = p.y * .5f;
    const float tx = hx - std::floor(hx), ty = hy - std::floor(hy);
    const auto x = Truncate(std::floor(hx) * 2.f), y = Truncate(std::floor(hy) * 2.f);
    float origin{}, dx{}, dy{}, u{}, v{};
    if (tx + ty < 1.f) {
        origin = WaveHeight(x,y,big,small,in);
        dx = WaveHeight(x+2,y,big,small,in) - origin;
        dy = WaveHeight(x,y+2,big,small,in) - origin;
        u = tx;
        v = ty;
    } else {
        origin = WaveHeight(x+2,y+2,big,small,in);
        dx = WaveHeight(x,y+2,big,small,in) - origin;
        dy = WaveHeight(x+2,y,big,small,in) - origin;
        u = 1.f - tx;
        v = 1.f - ty;
    }
    level = ((dx * u + dy * v) + level) + origin;
    if (normal) {
        const float direction = tx + ty < 1.f ? -2.f : 2.f;
        *normal = Normalise({dx * direction, dy * direction, 4.f});
    }
    return true;
}

WaterSubmersionResult WaterLevel::CalculateSubmersion(const WaterSubmersionInputs& in) const {
    const Vector3 p{in.cameraPosition.x + in.cameraForward.x * F(0x3ECCCCCD),
        in.cameraPosition.y + in.cameraForward.y * F(0x3ECCCCCD),
        in.cameraPosition.z + in.cameraForward.z * F(0x3ECCCCCD)};
    float level{};
    WaterSubmersionResult result{0, in.previousCameraDepth};
    if (GetWaterLevel(p, level, true, in.waves) && !(p.z - F(0x3F19999A) > level)) {
        result.cameraDepth = std::max(level - p.z, 0.f);
        result.underWaterness = p.z + F(0x3F19999A) < level ? 1.f
            : 1.f - ((p.z - (level - F(0x3F19999A))) * F(0x3F555555));
    }
    return result;
}

WaterFogState CalculateWaterFog(std::uint16_t alpha, WaterFogState previous) {
    const float waterFog = static_cast<float>(alpha) * F(0x3C23D70A);
    if (alpha == 0) {
        previous.fade = 0.f;
    } else if (alpha >= 95) {
        previous.fadingOut = true;
    }
    if (previous.fadingOut) {
        previous.fade = std::min(previous.fade, waterFog);
        if (!(previous.fade > 0.f)) {
            previous.fadingOut = false;
        }
    } else {
        previous.fade = std::max(previous.fade, waterFog);
    }
    previous.control = std::clamp(previous.fade * F(0x3FB33333), 0.f, 1.f);
    return previous;
}

bool WaterLevel::ParseRecord(const std::string& line) {
    std::array<float, 28> numbers{};
    int flags = 1;
#if defined(_MSC_VER)
    const auto scan = sscanf_s;
#else
    const auto scan = std::sscanf;
#endif
    const char* quad = "%f %f %f %f %f %f %f %f %f %f %f %f %f %f "
        "%f %f %f %f %f %f %f %f %f %f %f %f %f %f %d";
    const int count = scan(line.c_str(), quad, &numbers[0],&numbers[1],&numbers[2],&numbers[3],
        &numbers[4],&numbers[5],&numbers[6],&numbers[7],&numbers[8],&numbers[9],&numbers[10],
        &numbers[11],&numbers[12],&numbers[13],&numbers[14],&numbers[15],&numbers[16],&numbers[17],
        &numbers[18],&numbers[19],&numbers[20],&numbers[21],&numbers[22],&numbers[23],&numbers[24],
        &numbers[25],&numbers[26],&numbers[27],&flags);
    const bool isQuad = count >= 28;
    if (!isQuad) {
        if (count < 21) { return false; }
        scan(line.c_str(), "%*f %*f %*f %*f %*f %*f %*f %*f %*f %*f %*f "
            "%*f %*f %*f %*f %*f %*f %*f %*f %*f %*f %d", &flags);
    }
    std::array<WaterVertexInput, 4> vertices{};
    for (std::size_t i = 0; i < (isQuad ? 4u : 3u); ++i) {
        const auto n = numbers.data() + i * 7;
        if (!std::all_of(n, n+7, [](float f) { return std::isfinite(f); })) { return false; }
        vertices[i] = {Truncate(n[0]),Truncate(n[1]),{n[2],n[5],n[6],Flow(n[3]),Flow(n[4])}};
    }
    if (isQuad) {
        // 0x6EB491/0x6EB4F1 copy the second vertex's flowY into the first one.
        vertices[0].parameters.flowY = vertices[1].parameters.flowY;
        return AddWaterLevelQuad(vertices, static_cast<std::uint32_t>(flags));
    }
    return AddWaterLevelTriangle({vertices[0],vertices[1],vertices[2]}, static_cast<std::uint32_t>(flags));
}

bool WaterLevel::ReadWaterLevels(std::string_view text, std::string* error) {
    WaterLevel pending;
    std::size_t position{}, lineNumber{};
    if (error) { error->clear(); }
    while (position < text.size()) {
        std::string line;
        for (std::size_t i = 0; i < 511 && position < text.size(); ++i) {
            const char c = text[position++];
            if (c == '\n') { break; }
            line += c;
        }
        ++lineNumber;
        line.resize(std::min(line.find('\0'), line.size()));
        for (auto& c : line) {
            if (static_cast<unsigned char>(c) < ' ' || c == ',') { c = ' '; }
        }
        line.erase(0, line.find_first_not_of(' '));
        if (line.empty() || line[0] == ';' || line[0] == '*' || line[0] == 'p') { continue; }
        if (!pending.ParseRecord(line)) {
            if (error) { *error = "Invalid water record at line " + std::to_string(lineNumber); }
            return false;
        }
    }
    if (!pending.FillQuadsAndTrianglesList()) {
        if (error) { *error = "Water block list exceeds 14-bit indices"; }
        return false;
    }
    *this = std::move(pending);
    return true;
}

}
