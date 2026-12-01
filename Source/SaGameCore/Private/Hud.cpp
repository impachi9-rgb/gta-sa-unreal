#include "Hud.h"

#include "FrontendMenu.h"
#include "Stats.h"
#include "WeaponInfo.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace sa::ui {

// 0x5700F5..0x57015B (CPlayerInfo::Process 0x56F8D0, after WorkOutEnergyFromHunger). The
// difference wraps as the exe's `sub`; `neg` of INT_MIN stays negative and takes the 1 branch.
std::int32_t StepDisplayMoney(std::int32_t money, std::int32_t displayMoney)
{
    if (displayMoney == money) {
        return displayMoney;
    }
    const std::uint32_t diffBits = static_cast<std::uint32_t>(money) - static_cast<std::uint32_t>(displayMoney);
    const std::int32_t diff = static_cast<std::int32_t>(diffBits);
    const std::int32_t mag = diff < 0 ? static_cast<std::int32_t>(0u - diffBits) : diff;
    std::int32_t step;
    if (mag > 100000) step = 12345;
    else if (mag > 10000) step = 1234;
    else if (mag > 1000) step = 123;
    else if (mag > 50) step = 42;
    else step = 1;
    const std::uint32_t shown = static_cast<std::uint32_t>(displayMoney);
    return static_cast<std::int32_t>(diff < 0 ? shown - static_cast<std::uint32_t>(step)
                                              : shown + static_cast<std::uint32_t>(step));
}

// 0x57177B..0x5717AB (the end of CPlayerInfo::Process): m_nMoney, then m_nDisplayMoney.
std::int32_t ClampPlayerMoney(std::int32_t money)
{
    return money < 999999999 ? money : 999999999;
}


namespace {

// fld ms_fTimeStep; fmul 0.02; fmul +-1000; _ftol, on the x87 stack.
std::int32_t FadeStepMs(float timeStep, float sign) {
    return static_cast<std::int32_t>(static_cast<double>(timeStep) * static_cast<double>(0.02f) * (1000.0 * sign));
}

// CHud::m_ItemToFlash and EachFrames(8): the item is skipped on frames with bit 3 clear.
bool FlashHidden(std::uint32_t frameCounter) { return (frameCounter & 8) == 0; }

}

bool Hud::FlashHides(std::int32_t item, std::uint32_t frameCounter) const {
    return itemToFlash == item && FlashHidden(frameCounter);
}

float HudFade::Step(bool changed, float timeStep) {
    float alpha = 255.0f;
    if (changed) {
        switch (state) {
        case 0:
            fadeTimer = 0;
            [[fallthrough]];
        case 1:
        case 3:
            timer = 5;
            state = 2;
            break;
        default:
            break;
        }
    }
    if (state != 0 && state != 5) {
        switch (state) {
        case 1:
            fadeTimer = 1000;
            if (static_cast<float>(timer) > 10000.0f) {
                state = 3;
                fadeTimer = 3000;
            }
            break;
        case 2:
            fadeTimer += FadeStepMs(timeStep, 1.0f);
            if (static_cast<float>(fadeTimer) > 1000.0f) {
                fadeTimer = 1000;
                state = 1;
            }
            alpha = static_cast<float>(static_cast<double>(fadeTimer) * static_cast<double>(0.001f) * 255.0);
            break;
        case 3:
            fadeTimer += FadeStepMs(timeStep, -1.0f);
            if (static_cast<float>(fadeTimer) < 0.0f) {
                fadeTimer = 0;
                state = 0;
            }
            alpha = static_cast<float>(static_cast<double>(fadeTimer) * static_cast<double>(0.001f) * 255.0);
            break;
        default:
            break;
        }
        timer += FadeStepMs(timeStep, 1.0f);
    }
    if (alpha < 0.0f) {
        alpha = 0.0f;
    } else if (alpha > 255.0f) {
        alpha = 255.0f;
    }
    return alpha;
}

void BigMessages::AddBigMessage(const GxtChar* text, std::uint32_t time, std::uint16_t style, std::uint32_t now) {
    if (style >= kStyles) {
        return;
    }
    Message& m = messages_[style][0];
    m.text.clear();
    m.time = time;
    m.createdAt = now;
    m.numbers = {-1, -1, -1, -1, -1, -1};
    if (!text) {
        return; // a null text pointer is no message
    }
    {
        for (const GxtChar* c = text; *c; ++c) {
            m.text.push_back(*c);
        }
    }
    m.text.push_back(0);
}

void BigMessages::AddBigMessageWithNumber(const GxtChar* text, std::uint32_t time, std::uint16_t style,
                                          const std::array<std::int32_t, 6>& numbers, std::uint32_t now) {
    AddBigMessage(text, time, style, now);
    if (style < kStyles) {
        messages_[style][0].numbers = numbers;
    }
}

void BigMessages::ClearThisBigPrint(const GxtChar* text, std::uint32_t now) {
    if (!text) {
        return;
    }
    const auto same = [text](const Message& m) {
        if (m.text.empty()) {
            return false;
        }
        std::size_t i = 0;
        for (; text[i] != 0 && m.text[i] != 0; ++i) {
            if (text[i] != m.text[i]) {
                return false;
            }
        }
        return text[i] == 0 && m.text[i] == 0;
    };
    for (;;) {
        bool found = false;
        std::size_t style = 0, index = 0;
        for (style = 0; style < kStyles && !found; ++style) {
            for (index = 0; index < kQueue; ++index) {
                if (same(messages_[style][index])) {
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            return;
        }
        --style;
        auto& queue = messages_[style];
        queue[index].text.clear();
        std::size_t i = index;
        while (i < kQueue - 1 && !queue[i + 1].text.empty()) {
            queue[i] = queue[i + 1];
            ++i;
        }
        queue[i].text.clear();
        if (index == 0) {
            queue[0].createdAt = now;
        }
    }
}

std::vector<GxtChar> BigMessages::DisplayText(std::uint16_t style) const {
    if (style >= kStyles || messages_[style][0].text.empty()) {
        return {};
    }
    return InsertNumberInString(messages_[style][0].text.data(), messages_[style][0].numbers);
}

std::vector<GxtChar> InsertNumberInString(const GxtChar* text, const std::array<std::int32_t, 6>& numbers) {
    std::vector<GxtChar> out;
    if (!text) {
        out.push_back(0);
        return out;
    }
    std::string number = std::to_string(numbers[0]);
    std::size_t used = 0;
    for (std::size_t i = 0; text[i] != 0;) {
        if (text[i] == '~' && text[i + 1] == '1' && text[i + 2] == '~') {
            i += 3;
            for (const char c : number) {
                out.push_back(static_cast<GxtChar>(c));
            }
            ++used;
            if (used < numbers.size()) {
                number = std::to_string(numbers[used]);
            }
        } else {
            out.push_back(text[i++]);
        }
    }
    out.push_back(0);
    return out;
}

void BigMessages::Process(std::uint32_t now) {
    for (auto& queue : messages_) {
        Message& front = queue[0];
        if (front.text.empty() || front.time + front.createdAt >= now) {
            continue;
        }
        front.text.clear();
        std::size_t i = 0;
        while (i < kQueue - 1 && !queue[i + 1].text.empty()) {
            queue[i] = queue[i + 1];
            ++i;
        }
        queue[i].text.clear();
        front.createdAt = now;
    }
}

void BigMessages::Clear() {
    for (auto& queue : messages_) {
        for (Message& m : queue) {
            m.text.clear();
        }
    }
}

const GxtChar* BigMessages::Current(std::uint16_t style) const {
    if (style >= kStyles || messages_[style][0].text.empty()) {
        return nullptr;
    }
    return messages_[style][0].text.data();
}

void Hud::DrawBustedWastedMessage(DrawList& list, Font& font, const Screen& screen, const GxtChar* text,
                                  float timeStep) {
    if (!text || text[0] == 0) {
        bustedWasted.inUse = 0.0f;
        return;
    }
    // FILD H/2; FILD H; FMUL 1/448; FMUL 30; FSUBP; FSTP float, each step rounded to a float.
    const auto y = [&] {
        const float scaled = static_cast<float>(screen.height) * Screen::kInv448 * 30.0f;
        return static_cast<float>(screen.height / 2) - scaled;
    };
    if (!bustedWasted.ySet) {
        bustedWasted.ySet = true;
        bustedWasted.y = y();
    }
    if (bustedWasted.inUse == 0.0f) {
        // The first frame of a message: in use, alpha 0, nothing drawn yet. The odd-job and
        // success texts' timers (0xBAA448, 0xBAA930) are not ported.
        bustedWasted.inUse = 1.0f;
        bustedWasted.alpha = 0.0f;
        bustedWasted.y = y();
        return;
    }
    // FLD ms_fTimeStep; FMUL 0.02; FMUL 1000; _ftol (unsigned), FMUL 0.4, FADD alpha.
    // The x87 runs at PC=24 here: each product is rounded to a float (1.0 * 0.02 * 1000 is 20,
    // not 19.99...), unlike FadeStepMs's double.
    const float ms = timeStep * 0.02f * 1000.0f;
    const auto step = static_cast<std::uint32_t>(static_cast<std::int64_t>(ms));
    bustedWasted.alpha = static_cast<float>(step) * 0.4f + bustedWasted.alpha;
    if (bustedWasted.alpha > 255.0f) {
        bustedWasted.alpha = 255.0f;
    }
    font.SetBackground(false, false);
    font.SetScale(static_cast<float>(screen.width) * Screen::kInv640 * 2.1f,
                  static_cast<float>(screen.height) * Screen::kInv448 * 2.1f);
    font.SetProportional(true);
    font.SetJustify(false);
    font.SetOrientation(FontAlign::Center);
    font.SetFontStyle(FontStyle::Gothic);
    font.SetEdge(3);
    const auto alpha = static_cast<std::uint8_t>(Ftol(bustedWasted.alpha));
    font.SetDropColor({0, 0, 0, alpha});
    font.SetColor(HudRgba(kHudLightGray, alpha));
    font.PrintStringFromBottom(list, static_cast<float>(screen.width / 2), bustedWasted.y, text);
}

void Hud::ResetWastedText() {
    // 0x589070 also clears m_BigMessage[2] and [0]: the host clears the big-message queue's text.
    bustedWasted.inUse = 0.0f;
}

void Hud::ReInitialise(const HudInputs& in) {
    energy_ = {};
    money_ = {};
    weapon_ = {};
    lastTimeEnergyLost_ = in.lastTimeEnergyLost;
    lastDisplayScore_ = in.displayMoney;
    lastWeapon_ = 0;
    lastBreathTime_ = 0;
    drawClock = true;
    itemToFlash = -1;
}

float Hud::GetYPosBasedOnHealth(const Screen& screen, const HudInputs& in, float pos, std::int8_t offset) const {
    return static_cast<float>(in.maxHealth) < 101.0f ? pos - screen.StretchY(static_cast<float>(offset)) : pos;
}

void Hud::DrawPlayerInfo(DrawList& list, Font& font, const Screen& screen, const HudInputs& in) {
    const float W = screen.Width();
    // The exe computes W - W * (1/640) * k on the x87 stack and truncates it.
    const auto fromRight = [&](float k) { return Ftol(static_cast<float>(W - static_cast<double>(W) * Screen::kInv640 * k)); };

    if (drawClock) {
        font.SetBackground(false, false);
        font.SetScale(screen.StretchX(0.55f), screen.StretchY(1.1f));
        font.SetProportional(false);
        font.SetFontStyle(FontStyle::Pricedown);
        font.SetOrientation(FontAlign::Right);
        font.SetRightJustifyWrap(0.0f);
        font.SetEdge(2);
        font.SetDropColor({0, 0, 0, 255});
        char text[16];
        std::snprintf(text, sizeof(text), "%02d:%02d", in.clockHours, in.clockMinutes);
        font.SetColor(HudRgb(kHudLightGray));
        font.PrintString(list, screen.FromRight(32.0f), screen.StretchY(22.0f), std::string(text));
        font.SetEdge(0);
    }

    // Health, armour and breath (m_EnergyLost*).
    energy_.Step(in.lastTimeEnergyLost != lastTimeEnergyLost_, in.timeStep);
    lastTimeEnergyLost_ = in.lastTimeEnergyLost;
    if (energy_.state != 0) {
        // RenderHealthBar (0x589270).
        const int x = fromRight(141.0f);
        const int y = Ftol(GetYPosBasedOnHealth(screen, in, screen.StretchY(77.0f), 10));
        if (!FlashHides(4, in.frameCounter) &&
            !(static_cast<std::int16_t>(Ftol(in.health)) < 10 && FlashHidden(in.frameCounter))) {
            const float x109 = static_cast<float>(W * static_cast<double>(Screen::kInv640) * in.maxHealth * 109.0);
            const auto total = static_cast<std::uint16_t>(Ftol(x109 / in.healthModifier));
            const float barX = static_cast<float>(static_cast<double>(W) * Screen::kInv640 * 109.0 - total + x);
            list.BarChart(screen, barX, static_cast<float>(y), total,
                          static_cast<std::uint8_t>(Ftol(screen.StretchY(9.0f))),
                          static_cast<float>(in.health * 100.0 / in.maxHealth), true, HudRgb(kHudRed));
        }
        // RenderArmorBar (0x5890A0).
        const int ax = fromRight(94.0f);
        const int ay = Ftol(GetYPosBasedOnHealth(screen, in, screen.StretchY(48.0f), 3));
        if (!FlashHides(3, in.frameCounter) && in.armour > 1.0f) {
            list.BarChart(screen, static_cast<float>(ax), static_cast<float>(ay),
                          static_cast<std::uint16_t>(Ftol(screen.StretchX(62.0f))),
                          static_cast<std::uint8_t>(Ftol(screen.StretchY(9.0f))),
                          static_cast<float>(in.armour / static_cast<double>(in.maxArmour) * 100.0), true,
                          HudRgb(kHudLightGray));
        }
        // The breath bar shows while swimming or sitting in a vehicle that is under water and
        // drowning (0x58F078: bInVehicle, the vehicle's bSubmergedInWater and bIsDrowning), and
        // for 500 ms after the last time it showed while the lungs are not full.
        bool showBreath = false;
        if (in.swimming || in.inDrowningVehicle) {
            showBreath = true;
            lastBreathTime_ = in.timeInMilliseconds;
        } else if (in.breathModifier > in.breath && lastBreathTime_ + 500 > in.timeInMilliseconds) {
            showBreath = true;
            lastBreathTime_ = in.timeInMilliseconds;
        }
        // RenderBreathBar compares m_ItemToFlash with ITEM_BREATH = 10 (0x589193).
        if (showBreath && !FlashHides(10, in.frameCounter)) {
            // RenderBreathBar (0x589190).
            const int bx = fromRight(94.0f);
            const int by = Ftol(GetYPosBasedOnHealth(screen, in, screen.StretchY(62.0f), 6));
            list.BarChart(screen, static_cast<float>(bx), static_cast<float>(by),
                          static_cast<std::uint16_t>(Ftol(screen.StretchX(62.0f))),
                          static_cast<std::uint8_t>(Ftol(screen.StretchY(9.0f))),
                          in.breath / in.breathModifier * 100.0f, true, HudRgb(kHudLightBlue));
        }
    }

    // Money (m_DisplayScore*).
    const float moneyAlpha = money_.Step(in.displayMoney != lastDisplayScore_, in.timeStep);
    lastDisplayScore_ = in.displayMoney;
    if (money_.state != 0) {
        const auto alpha = static_cast<std::uint8_t>(Ftol(moneyAlpha));
        char text[16];
        if (in.displayMoney >= 0) {
            font.SetColor(HudRgba(kHudGreen, alpha));
            std::snprintf(text, sizeof(text), "$%08d", std::abs(in.displayMoney));
        } else {
            font.SetColor(HudRgba(kHudRed, alpha));
            std::snprintf(text, sizeof(text), "-$%07d", std::abs(in.displayMoney));
        }
        font.SetProportional(false);
        font.SetBackground(false, false);
        font.SetScale(screen.StretchX(0.55f), screen.StretchY(1.1f));
        font.SetOrientation(FontAlign::Right);
        font.SetRightJustifyWrap(0.0f);
        font.SetFontStyle(FontStyle::Pricedown);
        font.SetDropShadowPosition(0);
        font.SetEdge(2);
        font.SetDropColor({0, 0, 0, alpha});
        font.PrintString(list, screen.FromRight(32.0f), GetYPosBasedOnHealth(screen, in, screen.StretchY(89.0f), 12),
                         std::string(text));
        font.SetEdge(0);
    }

    // Weapon icon and ammo (m_Weapon*).
    const float weaponAlpha = weapon_.Step(in.weaponType != lastWeapon_, in.timeStep);
    lastWeapon_ = in.weaponType;
    if (weapon_.state != 0) {
        const double w = W;
        const int ix = Ftol(static_cast<float>(w - (w * Screen::kInv640 * 32.0 + w * static_cast<double>(0.17343046f))));
        const int iy = Ftol(screen.StretchY(20.0f));
        // DrawWeaponIcon (0x58D7D0): the fist without a weapon model, else the model dictionary's
        // "<name>icon" through CSprite::RenderOneXLUSprite at full alpha (the fade alpha is not
        // passed on), colour 255 × intensity 255 >> 8.
        const float fx = static_cast<float>(ix), fy = static_cast<float>(iy);
        if (in.weaponModel <= 0) {
            list.Sprite(kHudFist, {fx, fy, screen.StretchX(47.0f) + fx, screen.StretchY(58.0f) + fy},
                        {255, 255, 255, static_cast<std::uint8_t>(weaponAlpha)});
        } else if (in.weaponIcon >= 0) {
            const float halfW = static_cast<float>(static_cast<double>(screen.StretchX(47.0f)) * 0.5);
            const float halfH = static_cast<float>(static_cast<double>(screen.StretchY(58.0f)) * 0.5);
            const float cx = fx + halfW, cy = fy + halfH;
            const float xy[] = {cx - halfW, cy - halfH, cx - halfW, cy + halfH, cx + halfW, cy + halfH, cx + halfW, cy - halfH};
            const float uv[] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f};
            list.Fan(in.weaponIcon, 4, xy, uv, {254, 254, 254, 255});
        }
        // DrawAmmo (0x5893B0) at (W - (W·0.17343 + W/640·32) + W/640·47·0.5, H/448·20 + H/448·43).
        char text[24];
        const std::int32_t total = static_cast<std::int32_t>(in.weaponTotalAmmo);
        const std::int32_t clip = static_cast<std::int32_t>(in.weaponAmmoInClip);
        if (in.weaponClipSize <= 1 || in.weaponClipSize >= 1000) {
            std::snprintf(text, sizeof(text), "%d", total);
        } else if (in.weaponType == 37) { // the flamethrower counts tenths
            const std::int32_t rest = (total - clip) / 10;
            std::snprintf(text, sizeof(text), "%d-%d", rest > 9999 ? 9999 : rest, clip / 10);
        } else {
            const std::int32_t rest = total - clip;
            std::snprintf(text, sizeof(text), "%d-%d", rest > 9999 ? 9999 : rest, clip);
        }
        font.SetBackground(false, false);
        font.SetScale(screen.StretchX(0.3f), screen.StretchY(0.7f));
        font.SetOrientation(FontAlign::Center);
        font.SetCentreSize(screen.StretchX(640.0f)); // W/640 * 640 (0x5894E0)
        font.SetProportional(true);
        font.SetEdge(1);
        font.SetDropColor({0, 0, 0, 255});
        font.SetFontStyle(FontStyle::Subtitles);
        const float shown = static_cast<float>(total - clip);
        const std::int32_t type = in.weaponType;
        if (!(shown >= 9999.0f) && !in.weaponAmmoHidden && type != 0 && type != 40 && !(type >= 10 && type < 16) &&
            type != 46 && in.weaponFire != 5 && in.weaponSlot > 1) {
            const double h = screen.Height();
            const int ay = Ftol(static_cast<float>(h * Screen::kInv448 * 20.0 + h * Screen::kInv448 * 43.0));
            const int ax = Ftol(static_cast<float>((w - (w * static_cast<double>(0.17343046f) + w * Screen::kInv640 * 32.0)) +
                                                   w * Screen::kInv640 * 47.0 * 0.5));
            font.SetColor(HudRgba(kHudLightBlue, static_cast<std::uint8_t>(Ftol(weaponAlpha))));
            font.PrintString(list, static_cast<float>(ax), static_cast<float>(ay), std::string(text));
            font.SetEdge(0); // only after drawing: the early returns leave the edge at 1
        }
    }
}

void Hud::DrawRadar(DrawList& list, Radar& radar, const Screen& screen, const HudInputs& in, const RadarInputs& radarIn) {
    // CHud::DrawRadar (0x58A330); the enter/exit fade states are not ported.
    if (in.radarMode == 2 || FlashHides(8, in.frameCounter)) {
        return;
    }
    radar.DrawMap(list, screen, radarIn, in.radarMode);
    if (in.radarMode == 1) {
        radar.DrawBlips(list, screen, radarIn);
        return;
    }
    // The ring plane and altimeter belong to planes, helicopters and the parachute.
    const Rgba black{0, 0, 0, 255};
    if (screen.round.radar) {
        // Deviation (RoundHud::radar): the corner masks around the round radar, at one scale on
        // both axes; their 4-unit reach past the edges scaled with the diameter, as
        // sa-aspect-ratio-fixes does (radar.cpp UpdateGeometry, the stock width is 94).
        const RoundHud& r = screen.round;
        const float pad = 4.0f * (r.radarDiameter / 94.0f);
        const float top = r.radarMarginBottom + r.radarDiameter;
        const float xs[3] = {screen.StretchY(r.radarMarginLeft - pad), screen.StretchY(r.radarMarginLeft + r.radarDiameter * 0.5f),
                             screen.StretchY(r.radarMarginLeft + r.radarDiameter + pad)};
        const float ys[3] = {screen.FromBottom(top + pad), screen.FromBottom(top - r.radarDiameter * 0.5f),
                             screen.FromBottom(top - r.radarDiameter - pad)};
        // As below: the second corner stays at the centre, the first goes round the four corners.
        const float firstX[4] = {xs[0], xs[0], xs[2], xs[2]};
        const float firstY[4] = {ys[0], ys[2], ys[2], ys[0]};
        for (int corner = 0; corner < 4; ++corner) {
            list.Sprite(kHudRadarDisc, {firstX[corner], firstY[corner], xs[1], ys[1]}, black);
        }
        radar.DrawBlips(list, screen, radarIn);
        return;
    }
    Rect rect{screen.StretchX(36.0f), screen.FromBottom(108.0f), screen.StretchX(87.0f), screen.FromBottom(66.0f)};
    list.Sprite(kHudRadarDisc, rect, black);
    rect.y1 = screen.FromBottom(24.0f);
    list.Sprite(kHudRadarDisc, rect, black);
    rect.x1 = screen.StretchX(138.0f);
    rect.y1 = screen.FromBottom(108.0f);
    list.Sprite(kHudRadarDisc, rect, black);
    rect.y1 = screen.FromBottom(24.0f);
    list.Sprite(kHudRadarDisc, rect, black);
    radar.DrawBlips(list, screen, radarIn);
}

void Hud::DrawCrossHairs(DrawList& list, const Screen& screen, const HudInputs& in) const {
    // 0x58E128: the free-aim crosshair of a gun in the third-person aim modes (53, 55, 65).
    // The first-person modes are DrawFirstPersonCrossHairs; the melee target and script
    // crosshairs are not ported.
    if (DrawFirstPersonCrossHairs(list, screen, in)) {
        return;
    }
    const std::int16_t mode = in.cameraMode;
    bool thirdPerson = false;
    if (!in.targetedEntity && in.freeAiming && !in.useGunSkipAim && (mode == 53 || mode == 55 || mode == 65)
        && in.pedState != 0x3B && in.pedState != 0x39) {
        const std::int32_t type = in.weaponType;
        if ((type >= 22 && type <= 31) || type == 32 || type == 33 || type == 38 || type == 37) {
            thirdPerson = !(mode == 53 && in.cameraTransition);
        }
    }
    if (!thirdPerson) {
        return;
    }
    // 0x58E24A: four mirrored quarters of siteM16 around (width, height) * the multipliers, a
    // dot at the smallest radius.
    const float cx = static_cast<float>(screen.width * static_cast<double>(in.crossHairMultX));
    const float cy = static_cast<float>(screen.height * static_cast<double>(in.crossHairMultY));
    const float radius = in.weaponRadiusOnScreen;
    const Rgba white{255, 255, 255, 255};
    if (radius == 0.2f) {
        list.Rectangle({cx - 1.0f, cy + 1.0f, cx + 1.0f, cy - 1.0f}, white);
    }
    // Deviation (RoundHud::crosshair): the reticle's width at the vertical scale, a square.
    const float sizeX = screen.round.crosshair
                            ? static_cast<float>(screen.height * static_cast<double>(Screen::kInv448) * 64.0 * radius)
                            : static_cast<float>(screen.width * static_cast<double>(Screen::kInv640) * 64.0 * radius);
    const float sizeY = static_cast<float>(screen.height * static_cast<double>(Screen::kInv448) * 64.0 * radius);
    const float halfX = sizeX * 0.5f;
    const float halfY = sizeY * 0.5f;
    const float left = halfX + cx - sizeX;
    const float top = halfY + cy - sizeY;
    const float right = left + halfX;
    const float bottom = top + halfY;
    const float farRight = left + sizeX;
    const float farBottom = top + sizeY;
    // The executable fills CRect in memory order (left, bottom, right, top) and
    // CSprite2d::SetVertices (0x727420) puts the texture's v = 0 at the fourth field. Rect here
    // is (x1, y1, x2, y2) with v = 0 at y1, so the second and fourth fields change places.
    list.Sprite(kHudSiteM16, {left, top, right, bottom}, white);
    list.Sprite(kHudSiteM16, {farRight, top, right, bottom}, white);
    list.Sprite(kHudSiteM16, {left, farBottom, right, bottom}, white);
    list.Sprite(kHudSiteM16, {farRight, farBottom, right, bottom}, white);
}

void Hud::DrawVitalStats(DrawList& list, Font& font, const Screen& screen, const HudInputs& in) {
    // 0x589650: not in a replay, not with the widescreen borders.
    if (in.replayPlayback || in.cinematic || !in.stats || !in.text) {
        return;
    }
    const Stats& stats = *in.stats;
    const GxtText& text = *in.text;
    // The active slot's weapon; the TEC-9 shows the micro SMG's skill (0x58968C).
    std::int32_t weapon = in.weaponType;
    if (weapon == 0x20) {
        weapon = 0x1C;
    }
    font.SetBackground(false, false);
    font.SetColor({225, 225, 225, 255});
    // Every factor is a float operation (x87 at PC=24): the screen size times 1/640 or 1/448
    // first, then the constant.
    const float sx = static_cast<float>(screen.width) * Screen::kInv640;
    const float sy = static_cast<float>(screen.height) * Screen::kInv448;
    font.SetWrapx(sx * 640.0f);
    font.SetRightJustifyWrap(0.0f);
    font.SetProportional(true);
    const std::int16_t textXi = static_cast<std::int16_t>(Ftol(10.0f * sx + 40.0f));
    const std::int16_t barXi = static_cast<std::int16_t>(Ftol(sx * 90.0f + 40.0f));
    const std::int16_t barOffset = static_cast<std::int16_t>(Ftol(sy * 5.0f));
    const bool skillRow = weapon >= 0x16 && weapon <= 0x20;
    // 0x589772: the window is a row taller with the lung capacity or a weapon skill row.
    const float h = static_cast<float>(screen.height);
    const float top = h - 140.0f * sy;
    const float right = sx * 170.0f + 40.0f;
    const float bottom = sy * 127.0f + top;
    std::int16_t rowYi;
    if (!in.swimming && !skillRow) {
        DrawMenuWindow(list, font, text, screen, {40.0f, bottom, right, sy * 15.0f + top}, "FEH_STA", {0, 0, 0, 190});
        rowYi = static_cast<std::int16_t>(Ftol(top + (sy * 15.0f + sy * 15.0f)));
    } else {
        DrawMenuWindow(list, font, text, screen, {40.0f, bottom, right, top}, "FEH_STA", {0, 0, 0, 190});
        rowYi = static_cast<std::int16_t>(Ftol(top + sy * 15.0f));
    }
    font.SetFontStyle(FontStyle::Subtitles);
    font.SetOrientation(FontAlign::Left);
    font.SetScale(sx * 0.35f, sy * 0.9f);
    font.SetColor({225, 225, 225, 255});
    font.SetEdge(0);
    const float textX = static_cast<float>(textXi);
    const float barX = static_cast<float>(barXi);
    const Rgba barColour{200, 200, 200, 255};
    // One row: the stat's name, its bar (CSprite2d::DrawBarChart, 70 x 10 at 640 x 448, black
    // border), and the next row's position 15 lines below.
    float rowY = static_cast<float>(rowYi);
    const auto row = [&](const char* key, float progress) {
        rowY = static_cast<float>(rowYi);
        font.PrintString(list, textX, rowY, text.Get(key));
        const auto width = static_cast<std::uint16_t>(Ftol(sx * 70.0f));
        const auto height = static_cast<std::uint8_t>(Ftol(sy * 10.0f));
        list.BarChart(screen, barX, static_cast<float>(static_cast<std::int32_t>(barOffset) + rowYi), width, height,
                      progress, true, barColour);
        rowYi = static_cast<std::int16_t>(Ftol(sy * 15.0f + rowY));
    };
    const auto statBar = [&](std::uint16_t id) { return stats.GetStatValue(id) * 0.001f * 100.0f; };
    row("STAT068", statBar(0x40)); // respect
    if (in.swimming) {
        row("STAT225", statBar(0xE1)); // lung capacity
    } else if (skillRow) {
        // 0x589B90: the skill's progress in whole StatReactionValue steps towards 1000.
        const std::int32_t id = WeaponInfoTable::SkillStatIndex(weapon);
        const std::size_t index = static_cast<std::size_t>(id - 0x45);
        const float gain = stats.reactions[12 + index];
        const float step = stats.reactions[46 + index] * gain;
        const float value = stats.GetStatValue(static_cast<std::uint16_t>(id));
        float progress = 1.0f;
        if (!(value > 999.0f)) {
            const float steps = (gain * 0.1f + value) / step;
            progress = static_cast<float>(std::floor(static_cast<double>(steps)) * step) * 0.001f;
        }
        row("CURWSKL", progress * 100.0f);
    }
    row("STAT022", statBar(0x16)); // stamina
    row("STAT023", statBar(0x17)); // muscle
    row("STAT021", statBar(0x15)); // fat
    row("STAT025", statBar(0x19)); // sex appeal
    // 0x58A03A: the day of the week below, in the pricedown font.
    const std::int16_t dayY = static_cast<std::int16_t>(Ftol((sy * 15.0f + sy * 3.0f) + rowY));
    font.SetFontStyle(FontStyle::Pricedown);
    font.SetOrientation(FontAlign::Right);
    font.SetScale(sx * 0.7f, sy * 0.7f);
    font.SetEdge(1);
    font.SetColor({200, 200, 200, 255});
    font.SetDropColor({0, 0, 0, 255});
    char key[16];
    std::snprintf(key, sizeof(key), "DAY_%d", static_cast<int>(in.currentDay));
    font.PrintString(list, sx * 160.0f + 40.0f, static_cast<float>(dayY), text.Get(key));
}

void Hud::Draw(DrawList& list, Font& font, Radar& radar, const Screen& screen, const HudInputs& hud,
               const RadarInputs& radarIn) {
    if (!hud.cinematic) {
        DrawCrossHairs(list, screen, hud);
        if (hud.hudOn) {
            DrawPlayerInfo(list, font, screen, hud);
            // DrawWanted: no wanted level is ported, and level 0 draws nothing.
        }
        radar.SetMapView(nullptr);
        // 0x58FC00: the vital stats window takes the radar's place while Tab is held on foot.
        if (!hud.displayVitalStats || hud.inVehicle) {
            DrawRadar(list, radar, screen, hud, radarIn);
        } else {
            DrawVitalStats(list, font, screen, hud);
        }
    }
    font.DrawFonts(list);
}

}
