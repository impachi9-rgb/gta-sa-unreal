#include "Markers3d.h"

#include <bit>
#include <cmath>
#include <initializer_list>
#include <limits>

// gta_sa.exe 1.0 US runs its x87 at 24-bit precision: every product and sum below is a float.
// FSIN/FCOS are not narrowed by the precision control; the port computes them in double.
namespace sa::markers3d {
namespace {

constexpr float kDegToRad = 0.0174532924f;  // 0x8595EC
constexpr float kTubeRangeScale = 0.25f;    // 0x858C84
constexpr float kFullSizeRange = 25.0f;     // 0x858FE8
constexpr float kNearRange = 5.0f;          // 0x858C80
constexpr float kNearShrink = 0.3f;         // 0x858C24
// 0x8717A8 holds 0x3C75C290, one ulp above 0.015f.
constexpr float kShrinkPerMetre = std::bit_cast<float>(0x3C75C290u);
constexpr float kAlphaRange = 12.0f;        // 0x858CCC
constexpr float kAlphaPerMetre = 0.0318181850f; // 0x8729E4
constexpr float kInsideAlpha = 0.65f;       // 0x858F50
constexpr float kNoRoof = 65535.0f;         // 0x8729E8
constexpr float kRenderRange = 150.0f;      // 0x858A28

// _ftol (0x821B40): truncation; NaN and values outside int32 give 0x80000000.
std::int32_t Ftol(float value)
{
    if (!(value > -2147483904.0f && value < 2147483648.0f))
    {
        return std::numeric_limits<std::int32_t>::min();
    }
    return static_cast<std::int32_t>(value);
}

std::int16_t Ftol16(float value) { return static_cast<std::int16_t>(Ftol(value)); }

std::uint8_t FtolByte(float value) { return static_cast<std::uint8_t>(Ftol(value)); }

// FLD a; FMUL k; FSIN; FMUL m: the sine of a float product, scaled and rounded once.
float SinTimes(float angle, float scale)
{
    return static_cast<float>(std::sin(static_cast<double>(angle)) * static_cast<double>(scale));
}

bool IsArrowOrCone(std::uint16_t type) { return type == kArrow || type == kArrow2 || type == kCone || type == kConeNoCollision; }

// CMatrix::RotateZ (0x59B390): every row, translation included, about world z.
void RotateZ(Matrix& m, float angle)
{
    const double c = std::cos(static_cast<double>(angle));
    const float s = static_cast<float>(std::sin(static_cast<double>(angle)));
    const auto rotate = [c, s](Vector3& v) {
        const float x = static_cast<float>(c * v.x) - s * v.y;
        const float y = static_cast<float>(c * v.y) + s * v.x;
        v.x = x;
        v.y = y;
    };
    rotate(m.right);
    rotate(m.forward);
    rotate(m.up);
    rotate(m.pos);
}

void FreeMarker(Marker& m)
{
    m.identifier = 0;
    m.startTime = 0;
    m.isUsed = false;
    m.mustBeRenderedThisFrame = false;
    m.type = kNone;
    m.model = MarkerModel::None; // RpAtomicDestroy and RwFrameDestroy
}

// C3dMarker::AddMarker (0x722230). The clone's new frame is the identity, and CMatrix::Attach
// copies it into m_mat: the translation PlaceMarker set just before is lost.
void AddMarker(Marker& m, std::uint32_t now, std::uint32_t id, std::uint16_t type, float size, std::uint8_t r,
               std::uint8_t g, std::uint8_t b, std::uint8_t a, std::uint16_t pulsePeriod, float pulseFraction,
               std::int16_t rotateRate)
{
    m.identifier = id;
    m.matrix = Matrix{};
    m.model = ModelOfType(type);
    m.size = size;
    m.stdSize = size;
    m.r = r;
    m.g = g;
    m.b = b;
    m.a = a;
    m.pulsePeriod = pulsePeriod;
    m.pulseFraction = pulseFraction;
    m.rotateRate = rotateRate;
    m.startTime = now;
    m.lastPosition = {};
    m.type = type;
    m.roofHeight = kNoRoof;
    m.onScreenTestTime = now;
}

// C3dMarker::UpdateZCoordinate (0x724D40).
void UpdateZCoordinate(Marker& m, const MarkerWorld& world, float x, float y, float size)
{
    Vector3& pos = m.matrix.pos;
    if (m.lastMapReadX == Ftol16(pos.x) && m.lastMapReadY == Ftol16(pos.y))
    {
        return;
    }
    const float dy = y - pos.y;
    const float dx = x - pos.x;
    if (dy * dy + dx * dx < 10000.0f && world.collisionLoaded && world.collisionLoaded(pos))
    {
        bool found = false;
        const float ground = world.groundZFor3DCoord ? world.groundZFor3DCoord(pos.x, pos.y, pos.z + 1.0f, found) : 0.0f;
        if (found)
        {
            pos.z = ground - size * 0.05f;
        }
        m.lastMapReadX = Ftol16(pos.x);
        m.lastMapReadY = Ftol16(pos.y);
    }
}

bool Water(const MarkerWorld& world, const Vector3& pos, float& level)
{
    return world.waterLevelNoWaves && world.waterLevelNoWaves(pos.x, pos.y, pos.z, level);
}

void SetStdSize(Marker& m, std::uint16_t type, float range, float size)
{
    if (!IsArrowOrCone(type))
    {
        return;
    }
    if (range >= kFullSizeRange)
    {
        m.stdSize = size;
    }
    else if (range <= kNearRange)
    {
        m.stdSize = size - size * kNearShrink;
    }
    else
    {
        m.stdSize = size - (kFullSizeRange - range) * size * kShrinkPerMetre;
    }
}

void SetAlpha(Marker& m, std::uint16_t type, float range, float size, std::uint8_t a)
{
    if (type == kArrow2)
    {
        return;
    }
    const float far = size + kAlphaRange;
    if (range >= far)
    {
        m.a = a;
    }
    else if (size + 1.0f >= range)
    {
        m.a = FtolByte(static_cast<float>(a) * kInsideAlpha);
    }
    else
    {
        m.a = FtolByte((1.0f - (far - range) * kAlphaPerMetre) * static_cast<float>(a));
    }
}

} // namespace

MarkerModel ModelOfType(std::uint16_t type)
{
    switch (type)
    {
    case kArrow:
    case kArrow2:
    case kCone:
    case kConeNoCollision:
        return MarkerModel::Diamond;
    case kCylinder:
    case kTube:
        return MarkerModel::Cylinder;
    case kTorus:
        return MarkerModel::Hoop;
    default:
        return MarkerModel::None;
    }
}

const char* ModelName(MarkerModel model)
{
    switch (model)
    {
    case MarkerModel::Diamond:
        return "diamond_3";
    case MarkerModel::Cylinder:
        return "cylinder";
    case MarkerModel::Hoop:
        return "hoop";
    default:
        return "";
    }
}

void Init(Markers3d& state)
{
    state = Markers3d{};
}

std::int32_t PlaceMarker(Markers3d& state, const MarkerWorld& world, std::uint32_t id, std::uint16_t type,
                         Vector3& p, float size, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a,
                         std::uint16_t pulsePeriod, float pulseFraction, std::int16_t rotateRate, Vector3 normal,
                         bool zCheck)
{
    const Vector3 centre = world.playerCentre;
    const float dy = p.y - centre.y;
    const float dx = p.x - centre.x;
    float range = std::sqrt(dy * dy + dx * dx);
    if (type == kTube)
    {
        range *= kTubeRangeScale;
    }
    else if (type > kConeNoCollision)
    {
        return -1;
    }

    std::int32_t index = -1;
    for (std::int32_t i = 0; i < kMaxMarkers; ++i)
    {
        if (!state.markers[i].isUsed && state.markers[i].identifier == id)
        {
            index = i;
            break;
        }
    }
    if (index < 0)
    {
        for (std::int32_t i = 0; i < kMaxMarkers; ++i)
        {
            if (state.markers[i].type == kNone)
            {
                index = i;
                break;
            }
        }
    }
    if (index < 0)
    {
        if (!IsArrowOrCone(type))
        {
            return -1;
        }
        // The farthest arrow or cone that is farther than this one gives up its slot.
        for (std::int32_t i = 0; i < kMaxMarkers; ++i)
        {
            const Marker& other = state.markers[i];
            if (range < other.cameraRange && IsArrowOrCone(other.type) &&
                (index < 0 || state.markers[index].cameraRange < other.cameraRange))
            {
                index = i;
            }
        }
        if (index < 0)
        {
            return -1;
        }
        state.markers[index].type = kNone;
    }

    Marker& m = state.markers[index];
    m.cameraRange = range;
    if (m.identifier != id || m.type != type)
    {
        if (m.identifier != 0)
        {
            FreeMarker(m);
        }
        m.lastMapReadX = 30000;
        if (type == kCone || type == kConeNoCollision)
        {
            p.z = p.z + SinTimes(state.pulseAngle * kDegToRad, kNearShrink);
        }
        AddMarker(m, world.timeInMilliseconds, id, type, size, r, g, b, a, pulsePeriod, pulseFraction, rotateRate);
        if (type == kCylinder)
        {
            float level = 0.0f;
            if (!Water(world, m.matrix.pos, level) || level < m.matrix.pos.z)
            {
                UpdateZCoordinate(m, world, centre.x, centre.y, size);
            }
            else
            {
                m.matrix.pos.z = level;
            }
        }
        SetStdSize(m, type, range, size);
        SetAlpha(m, type, range, size, a);
        m.normal = normal;
        m.isUsed = true;
        return index;
    }

    if (type == kArrow || type == kCone)
    {
        const float radius = world.modelRadius ? world.modelRadius(m.model) : 0.0f;
        const Vector3& last = m.lastPosition;
        const float length = (last.x * last.x + last.y * last.y) + last.z * last.z;
        if (length < 0.0001f || world.timeInMilliseconds - m.onScreenTestTime >= 2000)
        {
            m.onScreenTestTime = world.timeInMilliseconds;
            if (last.x != p.x || last.y != p.y || last.z != p.z)
            {
                m.lastPosition = p;
                const Vector3 from{p.x, p.y, p.z - 1.5f};
                float hit = 0.0f;
                if (world.lineOfSightBuildings && world.lineOfSightBuildings(from, p, hit))
                {
                    m.roofHeight = hit;
                }
                else
                {
                    m.roofHeight = kNoRoof;
                }
            }
        }
        if (m.roofHeight < kNoRoof)
        {
            size = size * 0.5f;
            p.z = m.roofHeight - radius * 0.1f;
        }
    }
    if (type == kCone || type == kConeNoCollision)
    {
        const float bob = m.roofHeight < kNoRoof ? 0.15f : kNearShrink;
        p.z = p.z + SinTimes(state.pulseAngle * kDegToRad, bob);
    }
    SetStdSize(m, type, range, size);
    SetAlpha(m, type, range, size, a);
    // The pulse of 1.0 US: the sine of the constant 0.0 (0x859EF8), so the size stays stdSize.
    m.size = m.stdSize - static_cast<float>(std::sin(0.0)) * m.stdSize * pulseFraction;
    if (m.rotateRate != 0)
    {
        const Vector3 saved = m.matrix.pos;
        RotateZ(m.matrix, static_cast<float>(m.rotateRate) * world.timeStep * kDegToRad);
        m.matrix.pos.x = saved.x;
        m.matrix.pos.y = saved.y;
        if (m.lastMapReadX != Ftol16(saved.x) || m.lastMapReadY != Ftol16(saved.y))
        {
            m.matrix.pos.z = saved.z;
        }
    }
    if (type == kArrow || type == kCylinder || type == kCone || type == kConeNoCollision)
    {
        m.matrix.pos.x = p.x;
        m.matrix.pos.y = p.y;
        if (m.lastMapReadX != Ftol16(p.x) || m.lastMapReadY != Ftol16(p.y))
        {
            m.matrix.pos.z = p.z;
        }
    }
    if (type == kTorus || type == kTube)
    {
        m.matrix.pos.x = p.x;
        m.matrix.pos.y = p.y;
        if (type == kTube && zCheck)
        {
            if (m.lastMapReadX != Ftol16(p.x) || m.lastMapReadY != Ftol16(p.y))
            {
                m.matrix.pos.z = p.z;
            }
            UpdateZCoordinate(m, world, p.x, p.y, 10.0f);
        }
        else
        {
            m.matrix.pos.z = p.z;
        }
    }
    else if (type == kCylinder)
    {
        float level = 0.0f;
        if (Water(world, m.matrix.pos, level) && level >= m.matrix.pos.z)
        {
            m.matrix.pos.z = level;
        }
        else
        {
            UpdateZCoordinate(m, world, centre.x, centre.y, size);
        }
    }
    m.normal = normal;
    m.isUsed = true;
    return index;
}

void PlaceMarkerSet(Markers3d& state, const MarkerWorld& world, std::uint32_t id, std::uint16_t type,
                    Vector3& position, float size, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a,
                    std::uint16_t pulsePeriod, float pulseFraction, std::int16_t)
{
    // FILD a; FMUL 1/3 (0x859040); _ftol. The caller's rotate rate is not passed on.
    const std::uint8_t third = FtolByte(static_cast<float>(a) * 0.333333343f);
    PlaceMarker(state, world, id, type, position, size, r, g, b, third, pulsePeriod, pulseFraction, 1, {}, false);
}

void PlaceMarkerCone(Markers3d& state, const MarkerWorld& world, std::uint32_t id, Vector3& position, float size,
                     std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t, std::uint16_t pulsePeriod,
                     float pulseFraction, std::int16_t, bool trueCone)
{
    const Vector3& camera = world.cameraPosition;
    const float dy = position.y - camera.y;
    const float dx = position.x - camera.x;
    const float dz = position.z - camera.z;
    if (std::sqrt(dy * dy + dx * dx + dz * dz) >= 1.6f) // 0x858FA8
    {
        // The alpha is the byte at 0x8D5D8B (255); the caller's alpha and rotate rate are unused.
        PlaceMarker(state, world, id, trueCone ? kCone : kConeNoCollision, position, size, r, g, b, 0xFF, pulsePeriod,
                    pulseFraction, 0, {}, false);
    }
}

void Update(Markers3d& state, float timeStep)
{
    state.pulseAngle = timeStep * 5.0f + state.pulseAngle;
    for (Marker& m : state.markers)
    {
        if (m.isUsed)
        {
            m.mustBeRenderedThisFrame = true;
        }
    }
}

Matrix MatrixBetweenSteps(const Matrix& previous, const Matrix& current, float alpha)
{
    const auto dot = [](const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    const auto turned = [&](const Vector3& a, const Vector3& b) {
        const float lengths = std::sqrt(dot(a, a) * dot(b, b));
        return lengths <= 0.0f || dot(a, b) < 0.866025404f * lengths; // cos 30 degrees
    };
    const Vector3 moved{current.pos.x - previous.pos.x, current.pos.y - previous.pos.y, current.pos.z - previous.pos.z};
    if (turned(previous.right, current.right) || turned(previous.forward, current.forward) ||
        turned(previous.up, current.up) || dot(moved, moved) > 25.0f)
    {
        return current;
    }
    const auto lerp = [alpha](const Vector3& a, const Vector3& b) {
        return Vector3{a.x + (b.x - a.x) * alpha, a.y + (b.y - a.y) * alpha, a.z + (b.z - a.z) * alpha};
    };
    return {lerp(previous.right, current.right), lerp(previous.forward, current.forward), lerp(previous.up, current.up),
            lerp(previous.pos, current.pos)};
}

std::vector<MarkerDraw> Render(Markers3d& state, const std::function<bool(const Vector3&)>& sphereVisible)
{
    std::vector<MarkerDraw> draws;
    state.renderedCount = 0;
    for (std::int32_t i = 0; i < kMaxMarkers; ++i)
    {
        Marker& m = state.markers[i];
        if (!m.mustBeRenderedThisFrame)
        {
            if (m.model != MarkerModel::None)
            {
                FreeMarker(m);
            }
            continue;
        }
        if ((m.cameraRange < kRenderRange || state.forceRender || m.type == kTorus) &&
            (!sphereVisible || sphereVisible(m.matrix.pos)) && m.model != MarkerModel::None)
        {
            // C3dMarker::Render (0x7223D0).
            MarkerDraw draw;
            draw.index = i;
            draw.type = m.type;
            draw.model = m.model;
            draw.cullNone = m.type == kCylinder || m.type == kArrow2;
            Matrix shown = m.matrix;
            const Vector3 n = m.normal;
            if ((m.type == kTorus || m.type == kArrow2) && (n.x != 0.0f || n.y != 0.0f || n.z != 1.0f))
            {
                // transform *= a matrix whose up is m_vecNormal (CVector::CrossProduct 0x59C730,
                // CVector::Normalise 0x59C910; the product 0x411A80).
                const auto cross = [](const Vector3& a, const Vector3& b) {
                    return Vector3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
                };
                const auto normalise = [](Vector3 v) {
                    const float length2 = v.x * v.x + v.y * v.y + v.z * v.z;
                    if (length2 > 0.0f)
                    {
                        const float inverse = 1.0f / std::sqrt(length2);
                        v = {v.x * inverse, v.y * inverse, v.z * inverse};
                    }
                    else
                    {
                        v.x = 1.0f;
                    }
                    return v;
                };
                const Vector3 right = normalise(cross(Vector3{0.0f, 0.0f, 1.0f}, n));
                const Vector3 forward = normalise(cross(n, right));
                const auto times = [&shown](const Vector3& column) {
                    return Vector3{shown.right.x * column.x + shown.forward.x * column.y + shown.up.x * column.z,
                                   shown.right.y * column.x + shown.forward.y * column.y + shown.up.y * column.z,
                                   shown.right.z * column.x + shown.forward.z * column.y + shown.up.z * column.z};
                };
                const Vector3 newRight = times(right);
                const Vector3 newForward = times(forward);
                const Vector3 newUp = times(n);
                shown.right = newRight;
                shown.forward = newForward;
                shown.up = newUp;
            }
            // CMatrix::Scale (0x459350); the tube then scales the z component of each row by 20
            // (0x5A2E60 with 1, 1, 20).
            const float s = m.size;
            for (Vector3* row : {&shown.right, &shown.forward, &shown.up})
            {
                row->x = s * row->x;
                row->y = s * row->y;
                row->z = s * row->z;
                if (m.type == kTube)
                {
                    row->z = 20.0f * row->z;
                }
            }
            draw.matrix = shown;
            if (m.type == kArrow || m.type == kCone || m.type == kConeNoCollision)
            {
                m.a = 0xFF;
            }
            if (m.a == state.lastRenderedAlpha)
            {
                m.a = m.a < 0x80 ? static_cast<std::uint8_t>(m.a + 1) : static_cast<std::uint8_t>(m.a - 1);
            }
            state.lastRenderedAlpha = m.a;
            draw.r = m.r;
            draw.g = m.g;
            draw.b = m.b;
            draw.a = m.a;
            draws.push_back(draw);
        }
        ++state.renderedCount;
        m.isUsed = false;
        m.mustBeRenderedThisFrame = false;
    }
    return draws;
}

void RenderIndicatorShadow(Markers3d& state, const MarkerWorld& world, std::uint32_t id, const Vector3& position,
                           float frontX, float sideY)
{
    const float side = -sideY;
    const float larger = frontX <= side ? side : frontX;
    Vector3 p = position;
    PlaceMarkerSet(state, world, id, kCylinder, p, larger * 0.8f, 0xFF, 0, 0, 0xFF, 0x800, 0.2f, 0);
    PlaceMarkerSet(state, world, id, kCylinder, p, larger * 0.9f, 0xFF, 0, 0, 0xFF, 0x800, 0.2f, 0);
    PlaceMarkerSet(state, world, id, kCylinder, p, larger, 0xFF, 0, 0, 0xFF, 0x800, 0.2f, 0);
}

void HighlightImportantArea(Markers3d& state, const MarkerWorld& world, std::uint32_t id, float x1, float y1, float x2,
                            float y2, float z, const std::function<float(float, float)>& groundZ)
{
    const float minX = x1 <= x2 ? x1 : x2;
    const float maxX = x1 <= x2 ? x2 : x1;
    const float minY = y1 <= y2 ? y1 : y2;
    const float maxY = y1 <= y2 ? y2 : y1;
    Vector3 centre{(maxX + minX) * 0.5f, (maxY + minY) * 0.5f, z};
    if (z <= -100.0f) // 0x859014
    {
        centre.z = (groundZ ? groundZ(centre.x, centre.y) : 0.0f) + 2.0f;
    }
    RenderIndicatorShadow(state, world, id, centre, maxX - centre.x, centre.y - maxY);
}

void Draw3dMarkers(Markers3d& state, const MarkerWorld& world, const std::array<ui::RadarTrace, ui::kMaxRadarTraces>& traces,
                   const BlipMarkerWorld& blips)
{
    for (std::int32_t index = 0; index < ui::kMaxRadarTraces; ++index)
    {
        const ui::RadarTrace& trace = traces[index];
        if (!trace.Tracking())
        {
            continue;
        }
        const std::uint32_t colour = ui::Radar::GetRadarTraceColour(trace.colour, trace.Bright(), trace.Friendly());
        const std::uint8_t r = static_cast<std::uint8_t>(colour >> 24);
        const std::uint8_t g = static_cast<std::uint8_t>(colour >> 16);
        const std::uint8_t b = static_cast<std::uint8_t>(colour >> 8);
        const std::uint32_t id = static_cast<std::uint32_t>(trace.counter) << 16 | static_cast<std::uint32_t>(index);
        const std::uint8_t display = trace.Display();
        const bool marker = display == ui::kBlipDisplayBoth || display == ui::kBlipDisplayMarkerOnly;
        switch (trace.Type())
        {
        case ui::kBlipCar:
            if (marker)
            {
                const BlipEntity car = blips.entity ? blips.entity(ui::kBlipCar, trace.entityHandle) : BlipEntity{};
                const float scale = car.modelIndex == 0x229 ? 0.6f : 1.2f;
                Vector3 p{car.position.x, car.position.y, car.colModelMaxZ * scale + car.position.z + 2.0f};
                PlaceMarkerCone(state, world, id, p, 2.0f, r, g, b, 0xFF, 0x400, 0.2f, 5, true);
            }
            break;
        case ui::kBlipChar:
            if (marker)
            {
                const BlipEntity ped = blips.entity ? blips.entity(ui::kBlipChar, trace.entityHandle) : BlipEntity{};
                Vector3 p{ped.position.x, ped.position.y, ped.position.z + 2.7f};
                PlaceMarkerCone(state, world, id, p, 1.2f, r, g, b, 0xFF, 0x400, 0.2f, 5, true);
            }
            break;
        case ui::kBlipObject:
        case ui::kBlipPickup:
            if (marker)
            {
                Vector3 p{};
                float height = 2.0f;
                const BlipEntity e = blips.entity ? blips.entity(trace.Type(), trace.entityHandle) : BlipEntity{};
                if (trace.Type() == ui::kBlipObject)
                {
                    height = e.colModelMaxZ;
                    p = e.position;
                }
                else if (e.exists)
                {
                    p = e.position;
                }
                const bool outside = blips.currentArea == 0 && blips.playerAreaCode == 0;
                p.z = p.z + height + (outside ? 1.8f : 1.6f);
                PlaceMarkerCone(state, world, id, p, 0.8f, r, g, b, 0xFF, 0x400, 0.2f, 5, true);
            }
            break;
        case ui::kBlipContactPoint:
            if (!blips.playerOnMission && marker && blips.playerExists &&
                (trace.entryExit ? blips.playerAreaCode != 0 : blips.playerAreaCode == 0))
            {
                Vector3 p{trace.position.x, trace.position.y, trace.position.z};
                PlaceMarkerSet(state, world, id, kCylinder, p, 2.0f, 0xFF, 0, 0, 0xE4, 0x800, 0.2f, 0);
            }
            break;
        default:
            break;
        }
    }
}

} // namespace sa::markers3d
