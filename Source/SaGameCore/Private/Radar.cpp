#include "Radar.h"

#include <algorithm>
#include <cmath>

namespace sa::ui {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kHalfPi = kPi / 2.0f;
constexpr float kQuarterPi = kPi / 4.0f;
constexpr int kTiles = 12;               // MAX_RADAR_WIDTH_TILES / HEIGHT
constexpr float kWorldBoundRange = 3000.0f;

// The radar disc that CRadar::DrawRadarMask leaves open: four fans from the square's corners
// to seven points on the unit circle each (0, 15 .. 90 degrees) mask the rest in the z
// buffer, so tiles show inside the 24-gon through those points. The port clips the tile
// polygons to that 24-gon instead of masking; it covers the same pixels.
std::array<Vec2, 24> MaskPolygon() {
    std::array<Vec2, 24> polygon{};
    for (int i = 0; i < 24; ++i) {
        // Counterclockwise in radar space; the quarter points use cos/sin(j * (pi/2) / 6).
        const int quarter = i / 6, j = i % 6;
        const float a = static_cast<float>(j) * (kHalfPi / 6.0f);
        const float c = std::cos(a), s = std::sin(a);
        switch (quarter) {
        case 0: polygon[i] = {c, s}; break;    // corner (1, 1)
        case 1: polygon[i] = {-s, c}; break;   // corner (-1, 1), as (-cos(90-a), sin(90-a))
        case 2: polygon[i] = {-c, -s}; break;  // corner (-1, -1)
        default: polygon[i] = {s, -c}; break;  // corner (1, -1)
        }
    }
    return polygon;
}

template <std::size_t N>
std::vector<Vec2> ClipToConvex(const std::vector<Vec2>& subject, const std::array<Vec2, N>& clip) {
    std::vector<Vec2> output = subject;
    for (std::size_t e = 0; e < clip.size() && !output.empty(); ++e) {
        const Vec2 a = clip[e], b = clip[(e + 1) % clip.size()];
        const auto inside = [&](Vec2 p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= 0.0f; };
        const auto cross = [&](Vec2 p, Vec2 q) {
            const float dpx = q.x - p.x, dpy = q.y - p.y;
            const float ex = b.x - a.x, ey = b.y - a.y;
            const float t = (ex * (a.y - p.y) - ey * (a.x - p.x)) / (ex * dpy - ey * dpx);
            return Vec2{p.x + t * dpx, p.y + t * dpy};
        };
        std::vector<Vec2> input;
        input.swap(output);
        for (std::size_t i = 0; i < input.size(); ++i) {
            const Vec2 current = input[i], previous = input[(i + input.size() - 1) % input.size()];
            if (inside(current)) {
                if (!inside(previous)) {
                    output.push_back(cross(previous, current));
                }
                output.push_back(current);
            } else if (inside(previous)) {
                output.push_back(cross(previous, current));
            }
        }
    }
    return output;
}

const char* BlipNameKey(std::int32_t sprite) {
    switch (sprite) {
    case kRadarSpriteMapHere: return "LG_01";
    case kRadarSpriteWaypoint: return "LG_64";
    case -1: return "LG_49"; // RADAR_SPRITE_DESTINATION
    default: return "";
    }
}


// The game's x87 runs at 24-bit precision, so each operation rounds to float as here.
// SCREEN_STRETCH_X/Y as the radar code computes them: (width * 0.0015625f) * a.
float StretchX(const Screen& screen, float a) { return static_cast<float>(screen.width) * Screen::kInv640 * a; }
float StretchY(const Screen& screen, float a) { return static_cast<float>(screen.height) * Screen::kInv448 * a; }
// The horizontal stretch of blip and trace sizes; RoundHud::blips gives them the vertical one.
float BlipStretchX(const Screen& screen, float a) { return screen.round.blips ? StretchY(screen, a) : StretchX(screen, a); }
float BlipFactorX(const Screen& screen) {
    return screen.round.blips ? static_cast<float>(screen.height) * Screen::kInv448
                              : static_cast<float>(screen.width) * Screen::kInv640;
}

// _ftol (0x821B40): truncation to a 64-bit integer.
std::int64_t Ftol64(float value) { return static_cast<std::int64_t>(value); }

// fild of an unsigned 32-bit value (fadd 2^32 when the sign bit is set, rounded to float).
float UnsignedToFloat(std::uint32_t value) {
    const auto signedValue = static_cast<std::int32_t>(value);
    return signedValue >= 0 ? static_cast<float>(signedValue)
                            : static_cast<float>(static_cast<double>(signedValue) + 4294967296.0);
}

// fsin/fcos on a float argument, rounded to float when the next operation stores it.
float Sin(float a) { return static_cast<float>(std::sin(static_cast<double>(a))); }
float Cos(float a) { return static_cast<float>(std::cos(static_cast<double>(a))); }

std::uint32_t IntColour(HudColour colour) {
    // CHudColours::GetIntColour (0x58FD50) adds three terms that each carry 0xFF in the low byte:
    // (g << 16 | 0xFF) + (b << 8 | 0xFF) + (r << 24 | 0xFF). The alpha comes out as 0xFD and the
    // carry adds 2 to blue (wrapping into green at 254 and 255); the stored alpha is not read.
    const Rgba c = HudRgb(colour);
    const std::uint32_t g = static_cast<std::uint32_t>(c.g) << 16 | 0xFF;
    const std::uint32_t b = static_cast<std::uint32_t>(c.b) << 8 | 0xFF;
    const std::uint32_t r = static_cast<std::uint32_t>(c.r) << 24 | 0xFF;
    return g + b + r;
}

Rgba FromInt(std::uint32_t colour, std::uint8_t alpha) {
    return {static_cast<std::uint8_t>(colour >> 24), static_cast<std::uint8_t>(colour >> 16),
            static_cast<std::uint8_t>(colour >> 8), alpha};
}

// The sprite classes of CRadar::DisplayThisBlip (0x583B40) in the world: its jump table at
// 0x583BE4. 0 always, 1 a location (priority 1), 2 a contact (priority 3), 3 other (priority 2).
constexpr std::uint8_t kBlipClass[64] = {
    0, 0, 0, 0, 0, 1, 1, 1, 2, 1, 1, 1, 2, 2, 1, 2, 2, 1, 2, 3, 3, 2, 1, 2, 2, 2, 2, 1, 2, 1, 1, 3,
    3, 1, 2, 1, 1, 2, 2, 1, 2, 3, 2, 2, 2, 1, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 3, 3, 2, 2, 2, 2, 2, 1,
};

// The sprites an interior shows (the table at 0x583C2C).
bool ShownInInterior(std::uint32_t sprite) {
    switch (sprite) {
    case 0: case 1: case 2: case 3: case 4: case 25: case 36: case 41: case 44: case 52:
        return true;
    default:
        return false;
    }
}

// The height of a trace against the player (DrawCoordBlip 0x586F67, DrawEntityBlip 0x587B16):
// 0 the blip is above (RADAR_TRACE_LOW), 1 below (HIGH), 2 about level (NORMAL).
std::uint8_t TraceHeight(float blipZ, float playerZ) {
    if (blipZ - 2.0f > playerZ) {
        return 0;
    }
    if (blipZ + 4.0f < playerZ) {
        return 1;
    }
    return 2;
}

}

void Radar::CalculateCachedSinCos(const RadarInputs& in) {
    if (DrawingMap()) {
        cachedSin = std::sin(0.0f);
        cachedCos = std::cos(0.0f);
        return;
    }
    // Looking forward: TheCamera.GetHeading(). Look-behind and first person are not ported.
    orientation_ = in.cameraHeading;
    cachedSin = std::sin(orientation_);
    cachedCos = std::cos(orientation_);
}

Vec2 Radar::TransformRealWorldPointToRadarSpace(Vec2 in) const {
    // 0x583530: the offset is scaled by 1 / m_radarRange, then rotated.
    const float dx = in.x - origin_.x;
    const float dy = in.y - origin_.y;
    const float k = 1.0f / radarRange_;
    const float a = k * dx;
    const float b = k * dy;
    return {cachedSin * b + cachedCos * a, cachedCos * b - cachedSin * a};
}

float Radar::LimitRadarPoint(Vec2& point) const {
    // 0x5832F0: outside the map page a point beyond the disc is scaled by 1 / |p| onto it.
    const float magnitude = std::sqrt(point.x * point.x + point.y * point.y);
    if (DrawingMap()) {
        return magnitude;
    }
    if (magnitude > 1.0f) {
        const float k = 1.0f / magnitude;
        point.x = k * point.x;
        point.y = k * point.y;
    }
    return magnitude;
}

Vec2 Radar::TransformRadarPointToScreenSpace(Vec2 in, const Screen& screen) const {
    // 0x583480.
    if (DrawingMap()) {
        return {map_->zoom * in.x + map_->origin.x, map_->origin.y - map_->zoom * in.y};
    }
    if (screen.round.radar) {
        // Deviation (RoundHud::radar): one scale, height / 448, on both axes; the diameter and
        // margins of sa-aspect-ratio-fixes (left 40, top = bottom margin + diameter).
        const float h = static_cast<float>(screen.height);
        const float s = Screen::kInv448 * h;
        const float d = screen.round.radarDiameter * s;
        const float x = (0.5f * d + s * screen.round.radarMarginLeft) + d * in.x * 0.5f;
        const float top = screen.round.radarMarginBottom + screen.round.radarDiameter;
        const float y = ((h - s * top) + d * 0.5f) - d * in.y * 0.5f;
        return {x, y};
    }
    const float sx = static_cast<float>(screen.width) * Screen::kInv640;
    const float w94 = 94.0f * sx;
    const float x = (0.5f * w94 + sx * 40.0f) + w94 * in.x * 0.5f;
    const float h = static_cast<float>(screen.height);
    const float sy = Screen::kInv448 * h;
    const float h76 = 76.0f * sy;
    const float y = ((h - sy * 104.0f) + h76 * 0.5f) - h76 * in.y * 0.5f;
    return {x, y};
}

void Radar::LimitToMap(float& x, float& y, const Screen& screen) const {
    // 0x583350: the zoom is taken as a 16-bit integer.
    const auto zoomInt = static_cast<std::int16_t>(map_ && map_->mapLoaded ? Ftol64(map_->zoom) : 140);
    const float zoom = static_cast<float>(zoomInt);
    const Vec2 origin = map_ ? map_->origin : Vec2{};
    const float sx = static_cast<float>(screen.width) * Screen::kInv640;
    const float sy = static_cast<float>(screen.height) * Screen::kInv448;
    const float minX = (origin.x - zoom) * sx;
    if (minX > x) {
        x = minX;
    }
    const float maxX = (zoom + origin.x) * sx;
    if (maxX < x) {
        x = maxX;
    }
    const float minY = (origin.y - zoom) * sy;
    if (minY > y) {
        y = minY;
    }
    const float maxY = (zoom + origin.y) * sy;
    if (maxY < y) {
        y = maxY;
    }
}

void Radar::Limit(float& x, float& y, const Screen& screen) const {
    if (DrawingMap()) {
        x = StretchX(screen, x);
        y = StretchY(screen, y);
        LimitToMap(x, y, screen);
    }
}


float RadarRangeFor(const RadarInputs& in) {
    // 0x586B08..0x586C9F. The game's x87 runs at 24-bit precision: every step is a float.
    if (!in.inVehicle || in.remoteMode) {
        // 0x586C72: 180, or 180 - CTheScripts::RadarZoomValue as an integer.
        return in.radarZoomValue == 0 ? 180.0f : static_cast<float>(180 - static_cast<std::int32_t>(in.radarZoomValue));
    }
    if (in.vehicleSubType == 4 && in.vehicleModel != 539) {
        // 0x586B9E: a plane other than the Vortex zooms by altitude, z * 0.005.
        const float height = in.vehicleZ * 0.005f;
        if (height < 0.3f) {
            return 340.0f;
        }
        if (height < 0.9f) {
            return (height - 0.3f) * 16.666668f + 340.0f;
        }
        return 350.0f;
    }
    // 0x586C08: FindPlayerSpeed().Magnitude(), (x*x + y*y) + z*z.
    const float* v = in.playerMoveSpeed;
    const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (speed < 0.3f) {
        return 180.0f;
    }
    if (speed < 0.9f) {
        return (speed - 0.3f) * 283.33334f + 180.0f;
    }
    return 350.0f;
}

void Radar::DrawMap(DrawList& list, const Screen& screen, const RadarInputs& in, std::int32_t radarMode) {
    const bool mapShouldBeDrawn = in.normalWorld && radarMode != 1;
    CalculateCachedSinCos(in);
    radarRange_ = RadarRangeFor(in);
    origin_ = in.playerCentre;
    gangAreas_ = in.gangAreas;
    if (mapShouldBeDrawn) {
        DrawRadarMap(list, screen);
    }
}

void Radar::DrawRadarMap(DrawList& list, const Screen& screen) {
    const int x = static_cast<int>(std::floor((origin_.x + 3000.0f) / 500.0f));
    const int y = static_cast<int>(std::ceil(11.0f - (origin_.y + 3000.0f) / 500.0f));
    // SetupRadarRect (0x584A80): the world rectangle of the 3x3 tiles.
    radarRect_ = {static_cast<float>(500 * (x - 6) - 500), static_cast<float>(500 * (5 - y) - 500),
                  static_cast<float>(500 * (x - 6 + 2)), static_cast<float>(500 * (5 - y + 2))};
    // StreamRadarSections: every tile texture is resident in the port.
    DrawRadarSection(list, screen, x - 1, y - 1);
    DrawRadarSection(list, screen, x, y - 1);
    DrawRadarSection(list, screen, x + 1, y - 1);
    DrawRadarSection(list, screen, x - 1, y);
    DrawRadarSection(list, screen, x, y);
    DrawRadarSection(list, screen, x + 1, y);
    DrawRadarSection(list, screen, x - 1, y + 1);
    DrawRadarSection(list, screen, x, y + 1);
    DrawRadarSection(list, screen, x + 1, y + 1);
    DrawRadarGangOverlay(list, screen, gangAreas_, false);
    // The plane overlay needs vehicles.
}

// 0x5853D0. Outside the map page an area that misses the 3x3 tiles' rectangle is skipped.
// ClipRadarPoly (0x585040) clips to the square [-1, 1]; on the HUD the port clips to the radar
// disc's 24-gon as the tiles do (the executable's stencil mask covers the rest).
void Radar::DrawAreaOnRadar(DrawList& list, const Screen& screen, const RadarArea& area, bool inMenu) const {
    if (!inMenu && !(area.minX <= radarRect_[2] && radarRect_[0] <= area.maxX && area.minY <= radarRect_[3] &&
                     radarRect_[1] <= area.maxY)) {
        return;
    }
    const std::vector<Vec2> corners{TransformRealWorldPointToRadarSpace({area.minX, area.minY}),
                                    TransformRealWorldPointToRadarSpace({area.maxX, area.minY}),
                                    TransformRealWorldPointToRadarSpace({area.maxX, area.maxY}),
                                    TransformRealWorldPointToRadarSpace({area.minX, area.maxY})};
    static const auto mask = MaskPolygon();
    static constexpr std::array<Vec2, 4> square{Vec2{1.0f, -1.0f}, Vec2{1.0f, 1.0f}, Vec2{-1.0f, 1.0f}, Vec2{-1.0f, -1.0f}};
    const std::vector<Vec2> clipped = DrawingMap() ? ClipToConvex(corners, square) : ClipToConvex(corners, mask);
    const int count = static_cast<int>(std::min<std::size_t>(clipped.size(), Primitive::kMaxVertices));
    if (count <= 2) {
        return;
    }
    float xy[2 * Primitive::kMaxVertices]{}, uv[2 * Primitive::kMaxVertices]{};
    for (int i = 0; i < count; ++i) {
        Vec2 at = TransformRadarPointToScreenSpace(clipped[i], screen);
        if (DrawingMap()) {
            // FrontEndMenuManager.m_bMenuActive: the map page's 640x448 points are stretched.
            at.x = static_cast<float>(screen.width) * Screen::kInv640 * at.x;
            at.y = static_cast<float>(screen.height) * Screen::kInv448 * at.y;
        }
        xy[2 * i] = at.x;
        xy[2 * i + 1] = at.y;
    }
    list.Fan(kNoTexture, count, xy, uv, area.colour);
}

// 0x586650 with the areas GangWars::RadarGangAreas chose (zones, colours, the blink).
void Radar::DrawRadarGangOverlay(DrawList& list, const Screen& screen, std::span<const RadarArea> areas, bool inMenu) const {
    for (const RadarArea& area : areas) {
        DrawAreaOnRadar(list, screen, area, inMenu);
    }
}

void Radar::DrawRadarSection(DrawList& list, const Screen& screen, int x, int y) {
    // GetTextureCorners (0x584D90).
    const Vec2 corners[4] = {
        {500.0f * static_cast<float>(x - 6), 500.0f * static_cast<float>(5 - y)},
        {500.0f * static_cast<float>(x - 5), 500.0f * static_cast<float>(5 - y)},
        {500.0f * static_cast<float>(x - 5), 500.0f * static_cast<float>(6 - y)},
        {500.0f * static_cast<float>(x - 6), 500.0f * static_cast<float>(6 - y)},
    };
    std::vector<Vec2> rotated;
    for (const Vec2& corner : corners) {
        rotated.push_back(RotateClockwise({(corner.x - origin_.x) / radarRange_, (corner.y - origin_.y) / radarRange_}));
    }
    static const auto mask = MaskPolygon();
    const std::vector<Vec2> clipped = ClipToConvex(rotated, mask);
    const int count = static_cast<int>(std::min<std::size_t>(clipped.size(), Primitive::kMaxVertices));
    if (count <= 2) {
        return;
    }
    float xy[2 * Primitive::kMaxVertices]{}, uv[2 * Primitive::kMaxVertices]{};
    for (int i = 0; i < count; ++i) {
        // TransformRealWorldToTexCoordSpace (0x583600).
        const Vec2 back = RotateCounterclockwise(clipped[i]);
        const Vec2 world{origin_.x + back.x * radarRange_, origin_.y + back.y * radarRange_};
        uv[2 * i] = (world.x - (static_cast<float>(500 * x) - 3000.0f)) / 500.0f;
        uv[2 * i + 1] = -(world.y - (500.0f * static_cast<float>(kTiles - y) - 3000.0f)) / 500.0f;
        const Vec2 s = TransformRadarPointToScreenSpace(clipped[i], screen);
        xy[2 * i] = s.x;
        xy[2 * i + 1] = s.y;
    }
    if (x < 0 || x >= kTiles || y < 0 || y >= kTiles) {
        list.Fan(kNoTexture, count, xy, uv, {111, 137, 170, 255}); // the sea
    } else {
        list.Fan(kRadarTileFirst + y * kTiles + x, count, xy, uv, {255, 255, 255, 255});
    }
}

void Radar::DrawRadarSectionMap(DrawList& list, int x, int y, const Rect& rect) const {
    if (x < 0 || x >= kTiles || y < 0 || y >= kTiles) {
        return;
    }
    list.Sprite(kRadarTileFirst + y * kTiles + x, rect, {255, 255, 255, 255});
}

bool Radar::DisplayThisBlip(std::int32_t sprite, int priority) const {
    // 0x583B40. The sprite is compared unsigned against the tables' 64 (world) and 53 entries.
    const auto index = static_cast<std::uint32_t>(sprite);
    if (!normalWorld_) {
        return index <= 0x34 && ShownInInterior(index);
    }
    const std::uint8_t kind = index > 0x3F ? 3 : kBlipClass[index];
    const bool locations = map_ ? map_->showLocationsBlips : true;
    const bool contacts = map_ ? map_->showContactsBlips : true;
    const bool other = map_ ? map_->showOtherBlips : true;
    switch (kind) {
    case 0: return true;
    case 1: return (locations && priority < 0) || priority == 1;
    case 2: return (contacts && priority < 0) || priority == 3;
    default: return (other && priority < 0) || priority == 2;
    }
}

bool Radar::HasThisBlipBeenRevealed(std::int32_t index, const RadarInputs& in) const {
    // 0x583AF0: short-range blips on the map page show only in unlocked zones until 80 zones
    // are revealed.
    const RadarTrace& trace = traces_[index];
    if (!DrawingMap() || !trace.ShortRange() || in.zonesRevealed >= 80) {
        return true;
    }
    return world_ && world_->ZoneUnlocked(trace.position.x, trace.position.y);
}

std::uint8_t Radar::CalculateBlipAlpha(float distance) const {
    // 0x583420: 255 - distance / 6 * 255 as an unsigned integer, at least 70, truncated to a
    // byte. A distance beyond 6 wraps the unsigned value to above 2^31.
    if (DrawingMap()) {
        return 255;
    }
    const auto faded = static_cast<std::uint32_t>(255 - static_cast<std::int32_t>(Ftol64(distance * 0.16666667f * 255.0f)));
    float value = UnsignedToFloat(faded);
    if (!(70.0f <= value)) {
        value = 70.0f;
    }
    return static_cast<std::uint8_t>(Ftol64(value));
}

std::uint32_t Radar::GetRadarTraceColour(std::uint32_t colour, bool bright, bool friendly) {
    // 0x584770.
    switch (colour) {
    case 0: case 5: return IntColour(bright ? kHudRed : kHudDarkRed);
    case 1: return IntColour(bright ? kHudGreen : kHudDarkGreen);
    case 2: case 6: return IntColour(bright ? kHudLightBlue : kHudBlue);
    case 3: return IntColour(bright ? kHudLightGray : kHudDarkGray);
    case 4: return IntColour(bright ? kHudCream : kHudGold);
    case 7: return IntColour(friendly ? kHudBlue : kHudRed);
    case 8: return IntColour(kHudCream);
    default: return colour;
    }
}

void Radar::DrawRadarSprite(DrawList& list, const Screen& screen, std::int32_t sprite, float x, float y,
                            std::uint8_t alpha) {
    // 0x585FF0: the half sizes are whole pixels; the sprite arrives as a 16-bit value.
    Limit(x, y, screen);
    const auto width = static_cast<std::uint32_t>(Ftol64(BlipStretchX(screen, 8.0f)));
    const auto height = static_cast<std::uint32_t>(Ftol64(StretchY(screen, 8.0f)));
    const auto index = static_cast<std::uint16_t>(sprite);
    if (DisplayThisBlip(index, -99)) {
        const float w = UnsignedToFloat(width), h = UnsignedToFloat(height);
        list.Sprite(kRadarBlipFirst + index, {x - w, y - h, w + x, h + y}, {255, 255, 255, alpha});
        AddBlipToLegendList(false, index);
    }
}

void Radar::DrawRotatingRadarSprite(DrawList& list, const Screen& screen, std::int32_t sprite, float x, float y,
                                    float angle, std::uint32_t width, std::uint32_t height, Rgba colour) const {
    // 0x584850: corner i at angle i * pi/2 + (angle - pi/4); x = (0 * cos + sin) * width + x,
    // y = (cos - 0 * sin) * height + y.
    Limit(x, y, screen);
    const float start = angle - 0.78539819f;
    const float w = UnsignedToFloat(width), h = UnsignedToFloat(height);
    Vec2 v[4];
    for (int i = 0; i < 4; ++i) {
        const float theta = static_cast<float>(i) * 1.57079637f + start;
        const float s = Sin(theta), c = Cos(theta);
        v[i] = {(0.0f * c + s) * w + x, (c - 0.0f * s) * h + y};
    }
    list.Quad(kRadarBlipFirst + sprite, v[3].x, v[3].y, v[2].x, v[2].y, v[0].x, v[0].y, v[1].x, v[1].y, colour);
}

void Radar::DrawYouAreHereSprite(DrawList& list, const Screen& screen, const RadarInputs& in, float x, float y) {
    // 0x584960: shown for 500 ms, hidden for 200 ms.
    bool draw = false;
    if (youAreHereDisplay_) {
        if (in.timeInMsPauseMode - youAreHereTimer_ > 500) {
            youAreHereTimer_ = in.timeInMsPauseMode;
            youAreHereDisplay_ = false;
        } else {
            draw = true;
        }
    } else if (in.timeInMsPauseMode - youAreHereTimer_ > 200) {
        youAreHereTimer_ = in.timeInMsPauseMode;
        youAreHereDisplay_ = true;
        draw = true;
    }
    if (draw) {
        const float angle = in.playerHeading + 3.14159274f;
        const float circleAngle = angle + 1.57079637f;
        const auto height = static_cast<std::uint32_t>(Ftol64(StretchY(screen, 25.0f)));
        const auto width = static_cast<std::uint32_t>(Ftol64(StretchX(screen, 25.0f)));
        // The fsin/fcos results are multiplied before rounding.
        const auto drawY = static_cast<float>(static_cast<double>(y) -
                                              static_cast<double>(static_cast<float>(std::sin(static_cast<double>(circleAngle)) * 17.0)));
        const auto drawX = static_cast<float>(static_cast<double>(static_cast<float>(std::cos(static_cast<double>(circleAngle)) * 17.0)) +
                                              static_cast<double>(x));
        DrawRotatingRadarSprite(list, screen, kRadarSpriteMapHere, drawX, drawY, angle, width, height,
                                {255, 255, 255, 255});
    }
    legend_.push_back(kRadarSpriteMapHere);
}

void Radar::ShowRadarTraceWithHeight(DrawList& list, const Screen& screen, float x, float y, std::uint32_t size,
                                     Rgba colour, std::uint8_t height) const {
    // 0x584070: a black shape one pixel larger, then the coloured one; a box at the player's
    // level, a triangle pointing down (the blip is below) or up (above).
    Limit(x, y, screen);
    const Rgba black{0, 0, 0, colour.a};
    const float sx = BlipFactorX(screen);
    const float sy = static_cast<float>(screen.height) * Screen::kInv448;
    switch (height) {
    case 2: {
        for (std::uint32_t grow : {1u, 0u}) {
            const float s = UnsignedToFloat(size + grow);
            const float a = sx * s;
            const float b = sy * s;
            list.Rectangle({x - a, y - b, a + x, b + y}, grow ? black : colour);
        }
        break;
    }
    case 1: {
        // RADAR_TRACE_HIGH, the blip below the player: a triangle pointing down.
        const float s2 = UnsignedToFloat(size + 2), s3 = UnsignedToFloat(size + 3);
        const float top = y - sy * s2;
        const float x3 = sx * s3;
        const float bottom = sy * s3 + y;
        list.Quad(kNoTexture, x, bottom, x, bottom, x + x3, top, x - x3, top, black);
        const float s1 = UnsignedToFloat(size + 1);
        const float top1 = y - sy * s1;
        const float x1 = sx * s1;
        const float bottom1 = sy * s1 + y;
        list.Quad(kNoTexture, x, bottom1, x, bottom1, x + x1, top1, x - x1, top1, colour);
        break;
    }
    case 0: {
        // RADAR_TRACE_LOW, the blip above the player: a triangle pointing up.
        const float s2 = UnsignedToFloat(size + 2), s3 = UnsignedToFloat(size + 3);
        const float sy3 = sy * s3;
        const float top = y - sy3;
        const float bottom = sy * s2 + y;
        const float x3 = sx * s3;
        list.Quad(kNoTexture, x3 + x, bottom, x - x3, bottom, x, top, x, top, black);
        const float s1 = UnsignedToFloat(size + 1);
        const float top1 = y - sy * s1;
        const float bottom1 = sy * s1 + y;
        const float x1 = sx * s1;
        list.Quad(kNoTexture, x1 + x, bottom1, x - x1, bottom1, x, top1, x, top1, colour);
        break;
    }
    default:
        break;
    }
}

void Radar::AddBlipToLegendList(bool noSprite, std::int32_t index) {
    // 0x5859F0: a trace adds the arrow kind of its type, a sprite itself; once each.
    if (!DrawingMap()) {
        return;
    }
    std::int8_t sprite = static_cast<std::int8_t>(index);
    if (noSprite) {
        const RadarTrace& trace = traces_[index];
        switch (trace.Type()) {
        case kBlipCar:
        case kBlipChar: sprite = static_cast<std::int8_t>(trace.Friendly() ? -3 : -4); break;
        case kBlipObject: sprite = -2; break;
        case kBlipCoord: sprite = -1; break;
        default: sprite = -5; break;
        }
    }
    // The list is 175 shorts that start as zeros, so 0 is always "present".
    if (sprite == 0 || std::find(legend_.begin(), legend_.end(), sprite) != legend_.end()) {
        return;
    }
    legend_.push_back(sprite);
    if (noSprite) {
        const RadarTrace& trace = traces_[index];
        arrowBlipColour_[-sprite] = FromInt(GetRadarTraceColour(trace.colour, trace.Bright(), trace.Friendly()), 255);
    }
}

void Radar::DrawCoordBlip(DrawList& list, const Screen& screen, const RadarInputs& in, std::int32_t index,
                          bool isSprite) {
    // 0x586D60.
    RadarTrace& trace = traces_[index];
    if (trace.Type() == kBlipContactPoint && in.playerOnMission) {
        return;
    }
    std::uint32_t colour;
    switch (trace.CoordAppearance()) {
    case 0: colour = GetRadarTraceColour(trace.colour, trace.Bright(), false); break;
    case 1: colour = IntColour(kHudBlue); break;
    default: colour = IntColour(kHudRed); break;
    }
    // The script debug markers (ShowRadarMarker) are behind a flag that is 0 (0x859CF8).
    if (isSprite == (trace.sprite == 0)) {
        return;
    }
    if (trace.Display() != kBlipDisplayBoth && trace.Display() != kBlipDisplayBlipOnly) {
        return;
    }
    // GetPositionRelativeToOutsideWorld: entry-exit blips are not ported (entryExit is false).
    Vec2 radar = TransformRealWorldPointToRadarSpace({trace.position.x, trace.position.y});
    float distance = LimitRadarPoint(radar);
    const std::uint8_t fadeAlpha = CalculateBlipAlpha(distance);
    if (radarZoomValue_ != 0) {
        distance = 255.0f;
    }
    const std::uint8_t alpha = trace.Fade() ? fadeAlpha : static_cast<std::uint8_t>(colour);
    const Vec2 at = TransformRadarPointToScreenSpace(radar, screen);
    if (isSprite) {
        if (trace.sprite == 0) {
            return;
        }
        if (trace.ShortRange() && !(distance <= 1.0f) && !DrawingMap()) {
            return;
        }
        if (HasThisBlipBeenRevealed(index, in)) {
            DrawRadarSprite(list, screen, trace.sprite, at.x, at.y, 255);
        }
        return;
    }
    if (trace.sprite != 0) {
        return;
    }
    const std::uint8_t height = TraceHeight(trace.position.z, in.playerZ);
    if (DrawingMap() && !map_->showMissionBlips) {
        return;
    }
    ShowRadarTraceWithHeight(list, screen, at.x, at.y, static_cast<std::uint32_t>(static_cast<std::int16_t>(trace.size)),
                             FromInt(colour, alpha), height);
    AddBlipToLegendList(true, index);
}

void Radar::DrawEntityBlip(DrawList& list, const Screen& screen, const RadarInputs& in, std::int32_t index,
                           bool isSprite) {
    // 0x587000.
    RadarTrace& trace = traces_[index];
    const std::uint8_t type = trace.Type();
    Vec3 position{};
    float heading = 0.0f;
    bool entity = false; // the blip names a placeable (cars, chars, objects), not a pickup
    switch (type) {
    case kBlipCar:
    case kBlipChar:
    case kBlipObject:
    case kBlipPickup:
        if (!world_ || !world_->Entity(type, trace.entityHandle, position, heading)) {
            return;
        }
        entity = type != kBlipPickup;
        break;
    case kBlipSpotlight:
    case kBlipAirstrip:
        // CTheScripts::ScriptSearchLightArray and the airstrip blips (SetupAirstripBlips) are not
        // ported.
        unportedSeen_ = true;
        return;
    default:
        return;
    }
    const std::uint32_t colour = GetRadarTraceColour(trace.colour, trace.Bright(), trace.Friendly());
    // The debug markers (0x859CF8) and entry-exit positions are not ported, as in DrawCoordBlip.
    if (trace.Display() != kBlipDisplayBoth && trace.Display() != kBlipDisplayBlipOnly) {
        return;
    }
    Vec2 radar = TransformRealWorldPointToRadarSpace({position.x, position.y});
    const float distance = LimitRadarPoint(radar);
    const Vec2 at = TransformRadarPointToScreenSpace(radar, screen);
    if (trace.ShortRange() && !(distance <= 1.0f) && !DrawingMap()) {
        return;
    }
    const Rgba traceColour = FromInt(colour, static_cast<std::uint8_t>(colour));
    if (radarZoomValue_ != 0 && !in.inVehicle && type != kBlipObject && type != kBlipPickup) {
        // 0x5872A0: with a script zoom, chars and cars at the player's level are arrows.
        if (isSprite) {
            return;
        }
        if ((trace.flags & 0x10) == 0) {
            const float magnitude = std::sqrt(radar.y * radar.y + radar.x * radar.x);
            if (magnitude > 1.0f) {
                return;
            }
        }
        const float entityHeading = entity ? heading : 0.0f;
        if (DrawingMap() && !map_->showMissionBlips) {
            return;
        }
        if (position.z - 2.0f > in.playerZ) {
            if (in.showBlipsOnAllLevels) {
                ShowRadarTraceWithHeight(list, screen, at.x, at.y,
                                         static_cast<std::uint32_t>(static_cast<std::int16_t>(trace.size)), traceColour, 0);
            }
            return;
        }
        if (position.z + 4.0f < in.playerZ) {
            if (in.showBlipsOnAllLevels) {
                ShowRadarTraceWithHeight(list, screen, at.x, at.y,
                                         static_cast<std::uint32_t>(static_cast<std::int16_t>(trace.size)), traceColour, 1);
            }
            return;
        }
        const auto width = static_cast<std::uint32_t>(Ftol64(BlipStretchX(screen, 8.0f)));
        const auto height = static_cast<std::uint32_t>(Ftol64(StretchY(screen, 8.0f)));
        const float angle = in.cameraTopDown ? entityHeading + 3.14159274f
                                             : entityHeading - (orientation_ + 3.14159274f);
        DrawRotatingRadarSprite(list, screen, kRadarSpriteCentre, at.x, at.y, angle, width, height,
                                FromInt(colour, 255));
        return;
    }
    if (isSprite) {
        if (trace.sprite != 0 && HasThisBlipBeenRevealed(index, in)) {
            DrawRadarSprite(list, screen, trace.sprite, at.x, at.y, 255);
        }
        return;
    }
    if (trace.sprite != 0) {
        return;
    }
    if (DrawingMap() && !map_->showMissionBlips) {
        return;
    }
    ShowRadarTraceWithHeight(list, screen, at.x, at.y, static_cast<std::uint32_t>(static_cast<std::int16_t>(trace.size)),
                             traceColour, TraceHeight(position.z, in.playerZ));
    if (DrawingMap()) {
        AddBlipToLegendList(true, index);
    }
}

Vec2 Radar::PlayerMarkerPosition(const RadarInputs& in, const Screen& screen) const {
    // DrawBlips 0x588589 (and 0x588453 on the map page): the player's centre in radar space,
    // limited to the disc, on screen.
    Vec2 radar = TransformRealWorldPointToRadarSpace(in.playerCentre);
    LimitRadarPoint(radar);
    return TransformRadarPointToScreenSpace(radar, screen);
}

void Radar::DrawBlips(DrawList& list, const Screen& screen, const RadarInputs& in) {
    // 0x588050. SetupAirstripBlips (planes) is not ported.
    normalWorld_ = in.normalWorld;
    radarZoomValue_ = in.radarZoomValue;
    const auto toBlipSpace = [&](Vec2 world) {
        Vec2 radar = TransformRealWorldPointToRadarSpace(world);
        LimitRadarPoint(radar);
        return TransformRadarPointToScreenSpace(radar, screen);
    };
    if (DrawingMap()) {
        if (map_->mapLoaded) {
            const bool inMap = map_->mouseX > screen.StretchX(60.0f) && map_->mouseX < screen.FromRight(60.0f) &&
                               map_->mouseY > screen.StretchY(60.0f) && map_->mouseY < screen.FromBottom(60.0f);
            if ((!map_->mouseLeftButton && inMap) || !map_->displayMouse) {
                Vec2 draw = toBlipSpace(map_->mousePos);
                LimitToMap(draw.x, draw.y, screen);
                const Rgba gold = HudRgb(kHudGold);
                list.Rectangle({screen.StretchX(draw.x) - 1.0f, 0.0f, screen.StretchX(draw.x) + 1.0f, screen.Height()}, gold);
                list.Rectangle({0.0f, screen.StretchY(draw.y) - 1.0f, screen.Width(), screen.StretchY(draw.y) + 1.0f}, gold);
            }
        }
    } else {
        // The north: (origin.x, m_radarRange * sqrt(2) + origin.y).
        const Vec2 north = toBlipSpace({origin_.x, radarRange_ * 1.41421354f + origin_.y});
        DrawRadarSprite(list, screen, kRadarSpriteNorth, north.x, north.y, 255);
    }
    // The sprites first, then the traces over them; within each, priorities 1 to 3, then the
    // waypoint (drawn by its own loop in either pass, so only the sprite pass shows it).
    for (const bool isSprite : {true, false}) {
        for (int priority = 1; priority < 4; ++priority) {
            for (std::int32_t i = 0; i < kMaxRadarTraces; ++i) {
                const RadarTrace& trace = traces_[i];
                if (!trace.Tracking()) {
                    continue;
                }
                switch (trace.Type()) {
                case kBlipCar:
                case kBlipChar:
                case kBlipObject:
                case kBlipPickup:
                    if (DisplayThisBlip(trace.sprite, priority)) {
                        DrawEntityBlip(list, screen, in, i, isSprite);
                    }
                    break;
                case kBlipCoord:
                case kBlipContactPoint:
                    if (trace.sprite != kRadarSpriteWaypoint && DisplayThisBlip(trace.sprite, priority)) {
                        DrawCoordBlip(list, screen, in, i, isSprite);
                    }
                    break;
                case kBlipSpotlight:
                case kBlipAirstrip:
                    // CTheScripts::bPlayerIsOffTheMap is not ported (false).
                    if (priority == 3) {
                        DrawEntityBlip(list, screen, in, i, isSprite);
                    }
                    break;
                default:
                    break;
                }
            }
        }
        for (std::int32_t i = 0; i < kMaxRadarTraces; ++i) {
            const RadarTrace& trace = traces_[i];
            const std::uint8_t type = trace.Type();
            if (trace.Tracking() && (type == kBlipCoord || type == kBlipContactPoint) &&
                trace.sprite == kRadarSpriteWaypoint) {
                // DisplayThisBlip(RADAR_SPRITE_WAYPOINT) is inlined and true in both tables.
                DrawCoordBlip(list, screen, in, i, isSprite);
            }
        }
    }
    const Vec2 position = PlayerMarkerPosition(in, screen);
    if (DrawingMap()) {
        DrawYouAreHereSprite(list, screen, in, position.x, position.y);
        return;
    }
    // The player's arrow, hidden in a plane other than the Vortex. The second player is not
    // ported.
    if (in.inVehicle && in.vehicleSubType == 4 && in.vehicleModel != 539) {
        return;
    }
    const Rgba colour = in.playerHidden ? Rgba{50, 50, 80, 255} : Rgba{255, 255, 255, 255};
    // The exe sizes both sides with SCREEN_STRETCH_X(8).
    const auto size = static_cast<std::uint32_t>(Ftol64(StretchX(screen, 8.0f)));
    const float angle = in.cameraTopDown ? in.playerHeading + 3.14159274f
                                         : in.playerHeading - (orientation_ + 3.14159274f);
    DrawRotatingRadarSprite(list, screen, kRadarSpriteCentre, position.x, position.y, angle, size, size, colour);
}


std::vector<Vec2> Radar::AreaOnRadar(const Rect& rect, const Screen& screen) const {
    // 0x5853D0: the corners (left, top), (right, top), (right, bottom), (left, bottom) in radar
    // space, then CRadar::ClipRadarPoly (0x585040) against the square [-1, 1].
    const float left = rect.x1, bottom = rect.y1, right = rect.x2, top = rect.y2;
    const Vec2 corners[4] = {
        TransformRealWorldPointToRadarSpace({left, top}), TransformRealWorldPointToRadarSpace({right, top}),
        TransformRealWorldPointToRadarSpace({right, bottom}), TransformRealWorldPointToRadarSpace({left, bottom})};
    const auto inside = [](Vec2 p) { return !(p.x < -1.0f || 1.0f < p.x || p.y < -1.0f || 1.0f < p.y); };
    std::vector<Vec2> poly(std::begin(corners), std::end(corners));
    if (!std::all_of(poly.begin(), poly.end(), inside)) {
        // Deviation: ClipRadarPoly walks the square's edges with LineRadarBoxCollision, which is
        // not ported; the same polygon is cut here edge by edge (Sutherland-Hodgman), so the
        // fan may start at another vertex. docs/notes/pause-menu-pages.ru.md.
        for (int edge = 0; edge < 4 && !poly.empty(); ++edge) {
            const auto keep = [edge](Vec2 p) {
                switch (edge) {
                case 0: return p.x >= -1.0f;
                case 1: return p.x <= 1.0f;
                case 2: return p.y >= -1.0f;
                default: return p.y <= 1.0f;
                }
            };
            const auto cut = [edge](Vec2 a, Vec2 b) {
                const float bound = (edge == 0 || edge == 2) ? -1.0f : 1.0f;
                const float t = edge < 2 ? (bound - a.x) / (b.x - a.x) : (bound - a.y) / (b.y - a.y);
                return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            };
            std::vector<Vec2> out;
            for (std::size_t i = 0; i < poly.size(); ++i) {
                const Vec2 current = poly[i], previous = poly[(i + poly.size() - 1) % poly.size()];
                if (keep(current)) {
                    if (!keep(previous)) out.push_back(cut(previous, current));
                    out.push_back(current);
                } else if (keep(previous)) {
                    out.push_back(cut(previous, current));
                }
            }
            poly.swap(out);
        }
    }
    std::vector<Vec2> screenPoints;
    for (const Vec2& p : poly) {
        Vec2 s = TransformRadarPointToScreenSpace(p, screen);
        if (DrawingMap()) {
            // 0x5854F4: the map page's 640 x 448 positions are stretched to the screen.
            s.x = static_cast<float>(static_cast<float>(screen.width) * 0.0015625f) * s.x;
            s.y = static_cast<float>(static_cast<float>(screen.height) * 0.00223214296f) * s.y;
        }
        screenPoints.push_back(s);
    }
    return screenPoints;
}

void Radar::DrawRadarGangOverlay(DrawList& list, const Screen& screen, const GangOverlayInputs& in, bool inMenu) const {
    if (!inMenu || !in.gangWarsActive || !map_ || !map_->showGangAreaBlips || !in.zones) {
        return;
    }
    for (const GangOverlayZone& zone : *in.zones) {
        if (zone.infoIndex == 0 || zone.radarMode == 0 || !zone.canStartGangWar) {
            continue;
        }
        const Rect rect{static_cast<float>(zone.x1), static_cast<float>(zone.y2), static_cast<float>(zone.x2),
                        static_cast<float>(zone.y1)};
        Rgba colour = zone.colour;
        if (zone.radarMode == 2) {
            // 0x58676A: the alpha follows (sin((time & 1023) * 2pi / 1024) + 1) / 2, by the
            // pause-mode clock while the map page draws.
            const std::uint32_t time = (map_->drawingMap ? in.timeInMsPauseMode : in.timeInMilliseconds) & 0x3FFu;
            const float angle = static_cast<float>(time) * 0.00613592332f;
            const float wave = static_cast<float>(std::sin(static_cast<double>(angle)) + 1.0);
            colour.a = static_cast<std::uint8_t>(static_cast<std::int32_t>(wave * 0.5f * static_cast<float>(zone.colour.a)));
        } else if (zone.radarMode != 1) {
            continue;
        }
        const std::vector<Vec2> poly = AreaOnRadar(rect, screen);
        const int count = static_cast<int>(std::min<std::size_t>(poly.size(), Primitive::kMaxVertices));
        if (count <= 2) {
            continue;
        }
        float xy[2 * Primitive::kMaxVertices]{}, uv[2 * Primitive::kMaxVertices]{};
        for (int i = 0; i < count; ++i) {
            xy[2 * i] = poly[i].x;
            xy[2 * i + 1] = poly[i].y;
        }
        list.Fan(kNoTexture, count, xy, uv, colour);
    }
}

void Radar::InitFrontEndMap() {
    legend_.clear();
    origin_ = {0.0f, 0.0f};
    radarRange_ = kWorldBoundRange - 10.0f;
    cachedSin = std::sin(0.0f);
    cachedCos = std::cos(0.0f);
}

void Radar::SetMapCentreToPlayerCoords(const RadarInputs& in) {
    if (!map_) {
        return;
    }
    map_->drawingMap = true;
    InitFrontEndMap();
    const Vec2 real = in.playerCentre;
    Vec2 radar = TransformRealWorldPointToRadarSpace(real);
    LimitRadarPoint(radar);
    map_->mousePos = real;
    map_->origin.x = 640.0f / 2.0f - map_->zoom * radar.x;
    map_->origin.y = 448.0f / 2.0f + map_->zoom * radar.y;
    map_->drawingMap = false;
}

void Radar::DrawLegend(DrawList& list, Font& font, const GxtText& text, const Screen& screen, int x, int y,
                       std::int32_t sprite) const {
    font.PrintString(list, static_cast<float>(x) + screen.StretchX(20.0f), static_cast<float>(y) + screen.StretchY(3.0f),
                     text.Get(BlipNameKey(sprite)));
    if (sprite > -1) {
        // The exe sizes the height with SCREEN_STRETCH_X(16) too.
        list.Sprite(kRadarBlipFirst + sprite,
                    {static_cast<float>(x), static_cast<float>(y), static_cast<float>(x) + screen.StretchX(16.0f),
                     static_cast<float>(y) + screen.StretchX(16.0f)},
                    {255, 255, 255, 255});
    }
}

void Radar::Initialise() {
    // 0x587FB0: every trace cleared with its counter at 1; m_radarRange 350.
    for (RadarTrace& trace : traces_) {
        trace.kind &= 0xC0;
        trace.sphereRadius = 1.0f;
        trace.size = 1;
        trace.entryExit = false;
        trace.sprite = 0;
        trace.flags = 1;
        trace.counter = 1;
    }
    radarRange_ = kMaxRange;
}

std::int32_t Radar::FindTraceNotTrackingBlipIndex() const {
    for (std::int32_t i = 0; i < kMaxRadarTraces; ++i) {
        if (!traces_[i].Tracking()) {
            return i;
        }
    }
    return -1;
}

std::int32_t Radar::GetNewUniqueBlipIndex(std::int32_t index) {
    // 0x582820 (inlined in the setters): the counter wraps from 0xFFFE to 1.
    RadarTrace& trace = traces_[index];
    trace.counter = trace.counter >= 0xFFFE ? 1 : static_cast<std::uint16_t>(trace.counter + 1);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(trace.counter) << 16 | static_cast<std::uint32_t>(index));
}

std::int32_t Radar::GetActualBlipArrayIndex(std::int32_t blip) const {
    // 0x582870. An index past the array (a corrupt handle) is refused here; the exe reads past it.
    if (blip == -1) {
        return -1;
    }
    const auto index = static_cast<std::int32_t>(static_cast<std::uint32_t>(blip) & 0xFFFF);
    const auto counter = static_cast<std::uint16_t>(static_cast<std::uint32_t>(blip) >> 16);
    if (index >= kMaxRadarTraces || counter != traces_[index].counter || !traces_[index].Tracking()) {
        return -1;
    }
    return index;
}

std::int32_t Radar::SetCoordBlip(std::uint8_t type, Vec3 position, std::uint32_t, std::uint8_t display) {
    // 0x583820: the colour argument is not used; a coordinate blip starts as the destination
    // colour (8). The appearance bits of +0x26 stay.
    const std::int32_t index = FindTraceNotTrackingBlipIndex();
    if (index == -1) {
        return -1;
    }
    RadarTrace& trace = traces_[index];
    trace.position = position;
    trace.kind = static_cast<std::uint8_t>((trace.kind & 0xC0) | ((type & 0xF) << 2) | (display & 3));
    trace.colour = 8;
    trace.sphereRadius = 1.0f;
    trace.entityHandle = 0;
    trace.size = 1;
    trace.sprite = 0;
    trace.flags = 3;
    trace.entryExit = false;
    return GetNewUniqueBlipIndex(index);
}

std::int32_t Radar::SetShortRangeCoordBlip(std::uint8_t type, Vec3 position, std::uint32_t colour,
                                           std::uint8_t display) {
    // 0x583920.
    const std::int32_t blip = SetCoordBlip(type, position, colour, display);
    if (blip == -1) {
        return -1;
    }
    traces_[GetActualBlipArrayIndex(blip)].flags |= 4;
    return blip;
}

std::int32_t Radar::SetEntityBlip(std::uint8_t type, std::int32_t handle, std::uint32_t, std::uint8_t display) {
    // 0x5839A0: cars and chars start as threats (7), the rest green (1).
    const std::int32_t index = FindTraceNotTrackingBlipIndex();
    if (index == -1) {
        return -1;
    }
    RadarTrace& trace = traces_[index];
    trace.kind = static_cast<std::uint8_t>((trace.kind & ~0x3C) | ((type << 2) & 0x3C));
    trace.colour = type == kBlipChar || type == kBlipCar ? 7 : 1;
    trace.entityHandle = handle;
    trace.kind = static_cast<std::uint8_t>((trace.kind & ~3) | (display & 3));
    trace.sphereRadius = 1.0f;
    trace.size = 1;
    trace.sprite = 0;
    trace.flags = 3;
    trace.entryExit = false;
    return GetNewUniqueBlipIndex(index);
}

void Radar::ChangeBlipColour(std::int32_t blip, std::uint32_t colour) {
    if (const std::int32_t index = GetActualBlipArrayIndex(blip); index != -1) {
        traces_[index].colour = colour;
    }
}

void Radar::ChangeBlipScale(std::int32_t blip, std::int32_t size) {
    // 0x583CC0: on the map page every blip is drawn at scale 1.
    if (const std::int32_t index = GetActualBlipArrayIndex(blip); index != -1) {
        traces_[index].size = static_cast<std::uint16_t>(DrawingMap() ? 1 : size);
    }
}

void Radar::ChangeBlipDisplay(std::int32_t blip, std::uint8_t display) {
    if (const std::int32_t index = GetActualBlipArrayIndex(blip); index != -1) {
        traces_[index].kind = static_cast<std::uint8_t>((traces_[index].kind & ~3) | (display & 3));
    }
}

void Radar::SetBlipSprite(std::int32_t blip, std::int32_t sprite) {
    if (const std::int32_t index = GetActualBlipArrayIndex(blip); index != -1) {
        traces_[index].sprite = static_cast<std::int8_t>(sprite);
    }
}

void Radar::SetBlipFriendly(std::int32_t blip, bool friendly) {
    if (const std::int32_t index = GetActualBlipArrayIndex(blip); index != -1) {
        traces_[index].flags = static_cast<std::uint8_t>((traces_[index].flags & ~8) | (friendly ? 8 : 0));
    }
}

void Radar::ClearActualBlip(std::int32_t index) {
    // 0x587C10: the counter stays, so the old handle no longer matches once reused.
    if (index < 0 || index >= kMaxRadarTraces) {
        return;
    }
    RadarTrace& trace = traces_[index];
    trace.size = 1;
    trace.flags = 1;
    trace.kind &= 0xC0;
    trace.sphereRadius = 1.0f;
    trace.entryExit = false;
    trace.sprite = 0;
}

void Radar::ClearBlip(std::int32_t blip) {
    if (const std::int32_t index = GetActualBlipArrayIndex(blip); index != -1) {
        ClearActualBlip(index);
    }
}

void Radar::ClearBlipForEntity(std::uint8_t type, std::int32_t handle) {
    for (std::int32_t i = 0; i < kMaxRadarTraces; ++i) {
        if (traces_[i].Type() == type && traces_[i].entityHandle == handle) {
            ClearActualBlip(i);
        }
    }
}

std::int32_t Radar::SetWaypoint(Vec2 position) {
    const std::int32_t blip = SetCoordBlip(kBlipCoord, {position.x, position.y, 0.0f}, 0, kBlipDisplayBlipOnly);
    SetBlipSprite(blip, kRadarSpriteWaypoint);
    return blip;
}

}
