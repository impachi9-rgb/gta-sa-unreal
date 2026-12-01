#include "UiDraw.h"

#include <algorithm>

namespace sa::ui {

namespace {

// CRadar::RadarBlipFileNames (0x8D0720), as the exe spells them; content file names may differ
// in case only.
constexpr const char* kBlipNames[64] = {
    nullptr, nullptr, "radar_centre", "arrow", "radar_north", "radar_airYard", "radar_ammugun",
    "radar_barbers", "radar_BIGSMOKE", "radar_boatyard", "radar_burgerShot", "radar_bulldozer",
    "radar_CATALINAPINK", "radar_CESARVIAPANDO", "radar_chicken", "radar_CJ", "radar_CRASH1",
    "radar_diner", "radar_emmetGun", "radar_enemyAttack", "radar_fire", "radar_girlfriend",
    "radar_hostpitaL", "radar_LocoSyndicate", "radar_MADDOG", "radar_mafiaCasino", "radar_MCSTRAP",
    "radar_modGarage", "radar_OGLOC", "radar_pizza", "radar_police", "radar_propertyG",
    "radar_propertyR", "radar_race", "radar_RYDER", "radar_saveGame", "radar_school", "radar_qmark",
    "radar_SWEET", "radar_tattoo", "radar_THETRUTH", "radar_waypoint", "radar_TorenoRanch",
    "radar_triads", "radar_triadsCasino", "radar_tshirt", "radar_WOOZIE", "radar_ZERO",
    "radar_dateDisco", "radar_dateDrink", "radar_dateFood", "radar_truck", "radar_cash", "radar_flag",
    "radar_gym", "radar_impound", "radar_light", "radar_runway", "radar_gangB", "radar_gangP",
    "radar_gangY", "radar_gangN", "radar_gangG", "radar_spray",
};

constexpr std::array<Rgba, kHudColourCount> kHudColours = {{
    {180, 25, 29, 255}, {54, 104, 44, 255}, {50, 60, 127, 255}, {172, 203, 241, 255},
    {225, 225, 225, 255}, {0, 0, 0, 255}, {144, 98, 16, 255}, {168, 110, 252, 255},
    {150, 150, 150, 255}, {104, 15, 17, 255}, {38, 71, 31, 255}, {226, 192, 99, 255},
    {74, 90, 107, 255}, {20, 25, 200, 255}, {255, 255, 0, 255},
}};

}

std::string TexturePath(std::int32_t id) {
    switch (id) {
    case kFont2: return "ui/fonts/font2.png";
    case kFont1: return "ui/fonts/font1.png";
    case kHudFist: return "ui/hud/fist.png";
    case kHudSiteM16: return "ui/hud/siteM16.png";
    case kHudSiteRocket: return "ui/hud/siterocket.png";
    case kHudRadarDisc: return "ui/hud/radardisc.png";
    case kHudRadarRingPlane: return "ui/hud/radarRingPlane.png";
    case kHudSkipIcon: return "ui/hud/skipicon.png";
    case kFrontendArrow: return "ui/frontend1/arrow.png";
    case kFrontendBack2: return "ui/frontend2/back2.png";
    case kFrontendBack3: return "ui/frontend2/back3.png";
    case kFrontendBack4: return "ui/frontend2/back4.png";
    case kFrontendBack5: return "ui/frontend2/back5.png";
    case kFrontendBack6: return "ui/frontend2/back6.png";
    case kFrontendBack7: return "ui/frontend2/back7.png";
    case kFrontendBack8: return "ui/frontend2/back8.png";
    case kFrontendMap: return "ui/frontend2/map.png";
    case kFrontendBack8Top: return "ui/frontend3/back8_top.png";
    case kFrontendBack8Right: return "ui/frontend3/back8_right.png";
    case kFrontendMouse: return "ui/frontend_pc/mouse.png";
    case kFrontendCrosshair: return "ui/frontend_pc/crosshair.png";
    case kLoadingTitle: return "ui/loadscs/title_pc_US.png";
    default: break;
    }
    if (id >= kLoadingSplashFirst && id < kLoadingSplashFirst + 15) {
        return "ui/loadscs/loadsc" + std::to_string(id - kLoadingSplashFirst) + ".png";
    }
    if (id >= kRadarBlipFirst && id < kRadarBlipFirst + 64) {
        const char* name = kBlipNames[id - kRadarBlipFirst];
        return name ? std::string("ui/hud/") + name + ".png" : std::string{};
    }
    if (id >= kRadarTileFirst && id < kTextureCount) {
        // CRadar::Initialise: std::format("radar{:02d}", y * 12 + x).
        const int index = id - kRadarTileFirst;
        std::string name = std::to_string(index);
        if (name.size() < 2) {
            name.insert(name.begin(), '0');
        }
        name = "radar" + name;
        return "ui/radar/" + name + "/" + name + ".png";
    }
    return {};
}

Rgba HudRgb(HudColour colour) { return kHudColours[colour]; }

void DrawList::Sprite(std::int32_t texture, const Rect& rect, Rgba colour) {
    constexpr float offset = 1.0f / 1024.0f;
    Sprite(texture, rect, colour, offset, offset, 1.0f + offset, offset, offset, 1.0f + offset, 1.0f + offset,
           1.0f + offset);
}

void DrawList::Sprite(std::int32_t texture, const Rect& rect, Rgba colour, float u1, float v1, float u2, float v2,
                      float u3, float v3, float u4, float v4) {
    // CSprite2d::SetVertices(RwIm2DVertex*, CRect, ...): (x1, y1) u1v1, (x2, y1) u2v2,
    // (x2, y2) u4v4, (x1, y2) u3v3.
    Primitive p;
    p.texture = texture;
    p.count = 4;
    p.vertices[0] = {rect.x1, rect.y1, u1, v1, colour};
    p.vertices[1] = {rect.x2, rect.y1, u2, v2, colour};
    p.vertices[2] = {rect.x2, rect.y2, u4, v4, colour};
    p.vertices[3] = {rect.x1, rect.y2, u3, v3, colour};
    primitives_.push_back(p);
}

void DrawList::Quad(std::int32_t texture, float x1, float y1, float x2, float y2, float x3, float y3, float x4,
                    float y4, Rgba colour) {
    Primitive p;
    p.texture = texture;
    p.count = 4;
    p.vertices[0] = {x3, y3, 0.0f, 0.0f, colour};
    p.vertices[1] = {x4, y4, 1.0f, 0.0f, colour};
    p.vertices[2] = {x2, y2, 1.0f, 1.0f, colour};
    p.vertices[3] = {x1, y1, 0.0f, 1.0f, colour};
    primitives_.push_back(p);
}

void DrawList::Rectangle(const Rect& rect, Rgba colour) { Sprite(kNoTexture, rect, colour); }

void DrawList::Fan(std::int32_t texture, int count, const float* xy, const float* uv, Rgba colour) {
    if (count < 3) {
        return;
    }
    Primitive p;
    p.texture = texture;
    p.count = static_cast<std::uint8_t>(std::min(count, Primitive::kMaxVertices));
    for (int i = 0; i < p.count; ++i) {
        p.vertices[i] = {xy[2 * i], xy[2 * i + 1], uv ? uv[2 * i] : 0.0f, uv ? uv[2 * i + 1] : 0.0f, colour};
    }
    primitives_.push_back(p);
}

void DrawList::BarChart(const Screen& screen, float x, float y, std::uint16_t width, std::uint8_t height,
                        float progress, bool drawBlackBorder, Rgba colour) {
    // 0x728640: progress is clamped below only; the filled end is x + width * (progress * 0.01)
    // on the x87 stack, then limited to the bar's end.
    if (progress < 0.0f) {
        progress = 0.0f;
    }
    const float endX = x + static_cast<float>(width);
    const float currX = std::min(
        static_cast<float>(static_cast<double>(progress) * static_cast<double>(0.01f) * width + x), endX);
    const float h = static_cast<float>(height);
    Rectangle({x, y, currX, y + h}, colour);
    Rectangle({currX, y, endX, y + h},
              {static_cast<std::uint8_t>(colour.r / 2.0f), static_cast<std::uint8_t>(colour.g / 2.0f),
               static_cast<std::uint8_t>(colour.b / 2.0f), colour.a});
    if (drawBlackBorder) {
        const float bw = screen.StretchX(2.0f);
        const float bh = screen.StretchY(2.0f);
        const Rgba black{0, 0, 0, colour.a};
        Rectangle({x, y, endX, y + bh}, black);
        Rectangle({x, y + h - bh, endX, y + h}, black);
        Rectangle({x, y, x + bw, y + h}, black);
        Rectangle({endX - bw, y, endX, y + h}, black);
    }
}

// CSprite2d::DrawBarChart, the added-progress form used by DrawHelpText (no border/percentage).
void DrawList::BarChartWithProgress(const Screen&,float x,float y,std::uint16_t width,std::uint8_t height,
                                    float progress,std::int8_t added,bool increase,std::uint8_t alpha) {
    const Rgba colour=HudRgba(kHudLightGray,alpha);
    const float end=x+width;
    const float current=std::min(float(double(std::max(progress,0.f))*double(.01f)*width+x),end);
    Rectangle({x,y,current,y+height},colour);
    Rectangle({current,y,end,y+height},{std::uint8_t(colour.r/2),std::uint8_t(colour.g/2),std::uint8_t(colour.b/2),alpha});
    if(added) Rectangle({std::max(current-float(added),x-1.f),y,current,y+height},
        HudRgba(increase ? kHudGreen : kHudRed,alpha));
}

}
