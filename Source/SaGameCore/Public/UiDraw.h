#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sa::ui {

// Deviation, off by default (the executable): sa-aspect-ratio-fixes (the user's plugin,
// src/radar.cpp and crosshair.cpp) draws these at one scale on both axes, the horizontal
// SCREEN_STRETCH_X(a) = a * width / 640 replaced by a * height / 448, so a circle stays round
// on any screen. radar: the frame, map and corner masks (TransformRadarPointToScreenSpace,
// CHud::DrawRadar) with its own diameter and margins in units of screen height; blips: the
// blip and trace sizes; crosshair: the gun reticle (siteM16) and the rocket sight; scope: the
// sniper scope (210 x 210), the camera viewfinder ring (256 x 192 drawn 192 x 192) and the
// black surround out to the screen edges.
struct RoundHud {
    bool radar{false};
    bool blips{false};
    bool crosshair{false};
    bool scope{false};
    float radarDiameter{86.0f};     // AspectRatioFixes.ini [radar] diameter
    float radarMarginLeft{40.0f};   // marginLeft
    float radarMarginBottom{28.0f}; // marginBottom
};

// RsGlobal.maximumWidth / maximumHeight: the window the 640x448 interface is stretched across.
struct Screen {
    std::int32_t width{640};
    std::int32_t height{448};
    RoundHud round{};
    float Width() const { return static_cast<float>(width); }
    float Height() const { return static_cast<float>(height); }
    // SCREEN_STRETCH_X / Y as the exe computes them: the size times the stored 1/640 or 1/448
    // constant times the value on the x87 stack (kept in double here), stored as a float.
    float StretchX(float a) const { return static_cast<float>(width * static_cast<double>(kInv640) * a); }
    float StretchY(float a) const { return static_cast<float>(height * static_cast<double>(kInv448) * a); }
    static constexpr float kInv640 = 1.0f / 640.0f; // 0x859520
    static constexpr float kInv448 = 1.0f / 448.0f; // 0x859524
    float FromRight(float a) const { return Width() - StretchX(a); }
    float FromBottom(float a) const { return Height() - StretchY(a); }
};

struct Rgba {
    std::uint8_t r{}, g{}, b{}, a{};
    bool operator==(const Rgba&) const = default;
};

// CRect as CSprite2d uses it: (x1, y1) is the corner with texture coordinate (0, 0), (x2, y2)
// the one with (1, 1); a reversed rect mirrors the sprite.
struct Rect {
    float x1{}, y1{}, x2{}, y2{};
};

struct Vertex {
    float x{}, y{}, u{}, v{};
    Rgba colour;
};

// Interface textures, read from the player's converted content (ui/<dictionary>/<name>.png).
// Radar blips and map tiles are ranges.
enum TextureId : std::int32_t {
    kNoTexture = -1,
    kFont2 = 0,          // fonts.txd: gothic and menu
    kFont1,              // fonts.txd: subtitles and pricedown
    kHudFist,            // CHud::Sprites (hud.txd)
    kHudSiteM16,
    kHudSiteRocket,
    kHudRadarDisc,
    kHudRadarRingPlane,
    kHudSkipIcon,
    kFrontendArrow,      // CMenuManager::m_aFrontEndSprites[0] (frontend1.txd)
    kFrontendBack2,      // frontend2.txd, FRONTEND_SPRITE_BACK2..
    kFrontendBack3,
    kFrontendBack4,
    kFrontendBack5,
    kFrontendBack6,
    kFrontendBack7,
    kFrontendBack8,
    kFrontendMap,
    kFrontendBack8Top,   // frontend3.txd
    kFrontendBack8Right,
    kFrontendMouse,      // frontend_pc.txd
    kFrontendCrosshair,
    kLoadingTitle,       // CLoadingScreen::m_aSplashes: loadscs.txd title_pc_US
    kLoadingSplashFirst, // loadsc0..loadsc14
    kRadarBlipFirst = 100,  // CRadar::RadarBlipSprites[0..63]
    kRadarTileFirst = 200,  // radar00..radar143
    kTextureCount = kRadarTileFirst + 144,
    // The active weapon model's "<model>icon" (its own dictionary, not ui/): the host binds it.
    kWeaponIcon = kTextureCount,
    // The active weapon model's "<model>CROSSHAIR" (the sniper scope, the camera frame).
    kWeaponCrosshair = kTextureCount + 1,
    // CTheScripts::ScriptSprites[0..127] (the "script" dictionary): the host binds them.
    kScriptSpriteFirst = kTextureCount + 2,
    kScriptSpriteEnd = kScriptSpriteFirst + 128,
};

// Path of a texture under the content root ("ui/hud/radardisc.png"); empty for unused ids
// (blip sprites 0 and 1 have no texture).
SA_CORE_API std::string TexturePath(std::int32_t id);

// One RwIm2DRenderPrimitive triangle fan, textured or not, alpha blended (SRCALPHA /
// INVSRCALPHA as the interface sets it). Fans hold up to 8 vertices in the exe; a radar tile
// clipped to the radar disc here has up to 28 (see Radar::DrawRadarSection).
struct Primitive {
    static constexpr int kMaxVertices = 32;
    std::int32_t texture{kNoTexture};
    std::uint8_t count{};
    std::array<Vertex, kMaxVertices> vertices{};
    Rgba colour() const { return vertices[0].colour; }
};

class SA_CORE_API DrawList {
public:
    void Clear() { primitives_.clear(); }
    const std::vector<Primitive>& Primitives() const { return primitives_; }
    void Add(const Primitive& primitive) { primitives_.push_back(primitive); }

    // CSprite2d::Draw / SetVertices(CRect, ...): the default texture coordinates start at 1/1024.
    void Sprite(std::int32_t texture, const Rect& rect, Rgba colour);
    void Sprite(std::int32_t texture, const Rect& rect, Rgba colour, float u1, float v1, float u2, float v2,
                float u3, float v3, float u4, float v4);
    // CSprite2d::Draw(x1, y1, .. x4, y4, colour): vertex 0 at (x3, y3) with uv (0, 0), 1 at (x4, y4)
    // (1, 0), 2 at (x2, y2) (1, 1), 3 at (x1, y1) (0, 1).
    void Quad(std::int32_t texture, float x1, float y1, float x2, float y2, float x3, float y3, float x4,
              float y4, Rgba colour);
    // CSprite2d::DrawRect.
    void Rectangle(const Rect& rect, Rgba colour);
    // CSprite2d::SetVertices(count, positions, texCoords, colour) + a fan.
    void Fan(std::int32_t texture, int count, const float* xy, const float* uv, Rgba colour);
    // CSprite2d::DrawBarChart (0x728640) as the HUD calls it: no added-progress bar and no
    // percentage text (both off at every HUD call), optional black border.
    void BarChart(const Screen& screen, float x, float y, std::uint16_t width, std::uint8_t height, float progress,
                  bool drawBlackBorder, Rgba colour);

    void BarChartWithProgress(const Screen& screen, float x, float y, std::uint16_t width, std::uint8_t height,
                              float progress, std::int8_t addedProgress, bool increase, std::uint8_t alpha);

private:
    std::vector<Primitive> primitives_;
};

// CHudColours (0x58FDA0).
enum HudColour : std::uint8_t {
    kHudRed, kHudGreen, kHudDarkBlue, kHudLightBlue, kHudLightGray, kHudBlack, kHudGold, kHudPurple,
    kHudDarkGray, kHudDarkRed, kHudDarkGreen, kHudCream, kHudNightBlue, kHudBlue, kHudYellow, kHudColourCount
};
SA_CORE_API Rgba HudRgb(HudColour colour);
inline Rgba HudRgba(HudColour colour, std::uint8_t alpha) { Rgba c = HudRgb(colour); c.a = alpha; return c; }

// The x87 float-to-int truncation the exe calls through _ftol (0x821B40).
inline std::int32_t Ftol(float value) { return static_cast<std::int32_t>(value); }

}
