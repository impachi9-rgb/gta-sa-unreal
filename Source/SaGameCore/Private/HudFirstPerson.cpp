#include "Hud.h"

#include <utility>

// CHud::DrawCrossHairs (0x58E020), the branch for the first-person weapon cameras: the scope of
// the sniper rifle and the camera ("<model>CROSSHAIR" of the weapon model's dictionary) and the
// rocket sight (siterocket), four mirrored quarters around the screen centre drawn with
// CSprite::RenderOneXLUSprite (a quad of half sizes w, h around (x, y), u/v flipped per quarter).
// The stretch products are taken in double like the rest of Hud.cpp (not compared with the exe).
namespace sa::ui {

namespace {

bool FirstPersonMode(std::int16_t mode) {
    return mode == 7 || mode == 8 || mode == 51 || mode == 34 || mode == 45 || mode == 46;
}

void Quarter(DrawList& list, std::int32_t texture, float x, float y, float w, float h, bool flipU, bool flipV) {
    Rect rect{x - w, y - h, x + w, y + h};
    if (flipU) {
        std::swap(rect.x1, rect.x2);
    }
    if (flipV) {
        std::swap(rect.y1, rect.y2);
    }
    list.Sprite(texture, rect, Rgba{255, 255, 255, 255});
}

}

void DrawOuterZoomBox(DrawList& list, const Screen& screen, std::int16_t cameraMode, std::int32_t weaponType) {
    // 0x53E2DF: the modes are the camera's (TheCamera.m_aCams[ActiveCam].m_nMode); the weapon the
    // player's active slot. Type 19 is WEAPONTYPE_ROCKET, the projectile, which no ped holds: the
    // rocket launchers (35, 36) get no box, as in the exe.
    const bool mode = cameraMode == 7 || cameraMode == 0x27 || cameraMode == 8 || cameraMode == 0x28 ||
                      cameraMode == 0x2E || cameraMode == 0x2D;
    if (!mode || (weaponType != 34 && weaponType != 19)) {
        return;
    }
    const Rgba black{0, 0, 0, 255};
    const double width = screen.width, height = screen.height;
    // SCREEN_HEIGHT / 2 and SCREEN_WIDTH / 2 are integer halves (SAR); the stretch is taken in
    // double like the rest of the port's HUD.
    const float halfH = static_cast<float>(screen.height / 2);
    const float halfW = static_cast<float>(screen.width / 2);
    const double above = weaponType == 19 ? 180.0 : 210.0; // 0x85A994, 0x863B34
    const double below = weaponType == 19 ? 170.0 : 210.0; // 0x858F98
    list.Rectangle({0.0f, 0.0f, static_cast<float>(width), static_cast<float>(halfH - height * Screen::kInv448 * above)},
                   black);
    list.Rectangle({0.0f, static_cast<float>(height * Screen::kInv448 * below + halfH), static_cast<float>(width),
                    static_cast<float>(height)},
                   black);
    if (screen.round.scope && weaponType == 34) {
        // Deviation (RoundHud::scope): the scope is 210 units of screen height wide, so the
        // surround reaches in to it from the screen edges, one pixel over its edge
        // (sa-aspect-ratio-fixes crosshair.cpp DrawSniperSideFill).
        const float halfScope = 210.0f * static_cast<float>(screen.height) * Screen::kInv448;
        const float centre = static_cast<float>(screen.width) * 0.5f;
        list.Rectangle({0.0f, 0.0f, centre - halfScope + 1.0f, static_cast<float>(height)}, black);
        list.Rectangle({centre + halfScope - 1.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)}, black);
        return;
    }
    list.Rectangle({0.0f, 0.0f, static_cast<float>(halfW - width * Screen::kInv640 * 210.0), static_cast<float>(height)},
                   black);
    list.Rectangle({static_cast<float>(width * Screen::kInv640 * 210.0 + halfW), 0.0f, static_cast<float>(width),
                    static_cast<float>(height)},
                   black);
}

bool Hud::DrawFirstPersonCrossHairs(DrawList& list, const Screen& screen, const HudInputs& in) const {
    const std::int16_t mode = in.cameraMode;
    // 0x58E04F: the first-person flag (mode 16, a heli cannon in the Hunter or Seasparrow, is
    // not ported) needs the player's weapon not to be melee.
    if (!FirstPersonMode(mode) || in.weaponMelee) {
        return false;
    }
    if (in.scriptCrossHair != 2 && (mode == 34 || mode == 45)) {
        // 0x58E8C9: the siteM16 cross of MODE_M16_1STPERSON / MODE_HELICANNON_1STPERSON is not
        // ported (no on-foot weapon of the stock weapon.dat asks for those modes).
        return true;
    }
    const double height = screen.height;
    // Deviation (RoundHud::scope, ::crosshair): the horizontal sizes at the vertical scale, and
    // the camera viewfinder ring 192 wide like it is tall (sa-aspect-ratio-fixes crosshair.cpp).
    const double scopeWidth = screen.round.scope ? screen.height * (640.0 / 448.0) : screen.width;
    const double sightWidth = screen.round.crosshair ? screen.height * (640.0 / 448.0) : screen.width;
    float w = 0.0f, h = 0.0f, offsetX = 0.0f, offsetY = 0.0f;
    std::int32_t texture = kNoTexture;
    if (in.weaponType == 43 || in.weaponType == 34 || in.scriptCrossHair == 2) {
        if (in.weaponType == 43 || in.scriptCrossHair == 2) {
            w = static_cast<float>(screen.round.scope ? height * Screen::kInv448 * 192.0 : static_cast<double>(screen.width) * Screen::kInv640 * 256.0);
            h = static_cast<float>(height * Screen::kInv448 * 192.0);
        } else {
            w = static_cast<float>(scopeWidth * Screen::kInv640 * 210.0);
            h = static_cast<float>(height * Screen::kInv448 * 210.0);
        }
        texture = in.weaponCrosshair;
    } else if (mode == 8 || mode == 51) {
        w = static_cast<float>(24.0 * sightWidth * Screen::kInv640);
        h = static_cast<float>(24.0 * height * Screen::kInv448);
        offsetX = static_cast<float>(sightWidth * Screen::kInv640 * 20.0);
        offsetY = static_cast<float>(height * Screen::kInv448 * 20.0);
        texture = kHudSiteRocket;
    }
    if (texture == kNoTexture) {
        return true;
    }
    w = w * 0.5f;
    h = h * 0.5f;
    const float cx = static_cast<float>(screen.width / 2);
    const float cy = static_cast<float>(screen.height / 2);
    Quarter(list, texture, (cx - w) - offsetX, (cy - h) - offsetY, w, h, false, false);
    Quarter(list, texture, cx + w + offsetX, (cy - h) - offsetY, w, h, true, false);
    Quarter(list, texture, (cx - w) - offsetX, cy + h + offsetY, w, h, false, true);
    Quarter(list, texture, cx + w + offsetX, cy + h + offsetY, w, h, true, true);
    return true;
}

}
