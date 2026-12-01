#include "MissionText.h"

#include <cstdint>

// The x87 runs at PC=24 in these functions: every product and sum is rounded to a float.
namespace sa::ui {
namespace {

// FLD ms_fTimeStep; FMUL 0.02 (0x858B38); FMUL 1000 (0x858C4C); _ftol; FILD, plus 2^32 when
// negative: the frame's milliseconds as an unsigned number.
float StepMs(float timeStep)
{
    const std::int32_t ms = Ftol(timeStep * 0.02f * 1000.0f);
    return static_cast<float>(static_cast<std::uint32_t>(ms));
}

std::uint8_t AlphaByte(float alpha) { return static_cast<std::uint8_t>(Ftol(alpha)); }

// H / 2 - H * (1/448) * 10: the success text's line (FILD H/2; FILD H; FMUL; FMUL; FSUBP).
float SuccessLine(const Screen& screen)
{
    const float scaled = static_cast<float>(screen.height) * Screen::kInv448;
    return static_cast<float>(screen.height / 2) - scaled * 10.0f;
}

} // namespace

void SetBigMessage(BigMessageHud& hud, const GxtChar* message, std::uint16_t style)
{
    if (style >= hud.text.size() || hud.inUse[style] != 0.0f)
    {
        return;
    }
    std::size_t i = 0;
    for (; message && i < 0x80 && message[i] != 0; ++i)
    {
        hud.text[style][i] = message[i];
    }
    // The 129th byte the exe writes for a full message lands in the next style's first byte.
    if (i < 0x80)
    {
        hud.text[style][i] = 0;
    }
    else if (style + 1u < hud.text.size())
    {
        hud.text[style + 1][0] = 0;
    }
}

void DrawSuccessFailedMessage(DrawList& list, Font& font, const Screen& screen, BigMessageHud& hud, float timeStep)
{
    if (!hud.successYSet)
    {
        hud.successYSet = true;
        hud.successY = SuccessLine(screen);
    }
    GxtChar* text = hud.text[kStyleMiddle].data();
    if (text[0] == 0)
    {
        hud.inUse[kStyleMiddle] = 0.0f;
        return;
    }
    if (hud.inUse[kStyleMiddle] == 0.0f)
    {
        hud.x[kStyleMiddle] = -60.0f;
        hud.inUse[kStyleMiddle] = 1.0f;
        hud.alpha[kStyleMiddle] = 0.0f;
        const float line = SuccessLine(screen);
        const float scaled = static_cast<float>(screen.height) * Screen::kInv448;
        if (hud.text[kStyleMiddleSmaller][0] != 0 || hud.text[kStyleWhiteMiddleSmaller][0] != 0)
        {
            hud.successY = line + scaled * 25.0f;
            return;
        }
        if (hud.text[kStyleWhiteMiddle][0] == 0 &&
            font.GetNumberLines(static_cast<float>(screen.width / 2), line, text) > 1)
        {
            hud.successY = line - scaled * 15.0f;
            return;
        }
        hud.successY = line;
        return;
    }
    font.SetBackground(false, false);
    font.SetScale(static_cast<float>(static_cast<float>(screen.width) * Screen::kInv640 * 1.3),
                  static_cast<float>(static_cast<float>(screen.height) * Screen::kInv448 * 1.8));
    font.SetProportional(true);
    font.SetJustify(false);
    font.SetOrientation(FontAlign::Center);
    font.SetCentreSize(static_cast<float>(screen.width) * Screen::kInv640 * 590.0f);
    font.SetFontStyle(FontStyle::Pricedown);
    font.SetEdge(2);
    font.SetDropColor({0, 0, 0, AlphaByte(hud.alpha[kStyleMiddle])});
    font.SetColor(HudRgba(kHudGold, AlphaByte(hud.alpha[kStyleMiddle])));
    float& x = hud.x[kStyleMiddle];
    float& alpha = hud.alpha[kStyleMiddle];
    float& inUse = hud.inUse[kStyleMiddle];
    if (static_cast<float>(screen.width - 20) <= x)
    {
        inUse = timeStep + inUse;
        if (inUse >= 120.0f)
        {
            inUse = 120.0f;
            alpha = alpha - StepMs(timeStep) * 0.3f;
        }
        if (alpha <= 0.0f)
        {
            alpha = 0.0f;
            text[0] = 0;
        }
    }
    else
    {
        const float step = StepMs(timeStep) * 0.3f;
        x = x + step;
        alpha = step + alpha;
        if (alpha > 255.0f)
        {
            alpha = 255.0f;
        }
    }
    font.PrintString(list, static_cast<float>(screen.width / 2), hud.successY, text);
}

void DrawMissionTitle(DrawList& list, Font& font, const Screen& screen, BigMessageHud& hud, float timeStep)
{
    GxtChar* text = hud.text[kStyleBottomRight].data();
    float& x = hud.x[kStyleBottomRight];
    float& alpha = hud.alpha[kStyleBottomRight];
    float& inUse = hud.inUse[kStyleBottomRight];
    if (text[0] == 0)
    {
        inUse = 0.0f;
        return;
    }
    if (inUse == 0.0f)
    {
        x = -60.0f;
        inUse = 1.0f;
        hud.resetZoneNameRequested = true;
        hud.clearHelpRequested = true;
        return;
    }
    font.SetBackground(false, false);
    font.SetProportional(true);
    font.SetRightJustifyWrap(0.0f);
    font.SetOrientation(FontAlign::Right);
    font.SetFontStyle(FontStyle::Pricedown);
    font.SetScale(static_cast<float>(screen.width) * Screen::kInv640,
                  static_cast<float>(screen.height) * Screen::kInv448 * 1.3f);
    if (static_cast<float>(screen.width - 20) <= x)
    {
        inUse = timeStep + inUse;
        if (inUse >= 120.0f)
        {
            inUse = 120.0f;
            alpha = alpha - StepMs(timeStep);
        }
        if (alpha <= 0.0f)
        {
            alpha = 0.0f;
            text[0] = 0;
            inUse = 0.0f;
        }
    }
    else
    {
        alpha = 255.0f;
        x = StepMs(timeStep) * 0.3f + x;
    }
    font.SetEdge(2);
    font.SetDropColor({0, 0, 0, AlphaByte(alpha)});
    font.SetColor(HudRgba(kHudGold, AlphaByte(alpha)));
    const float h = static_cast<float>(screen.height);
    const float w = static_cast<float>(screen.width);
    font.PrintStringFromBottom(list, w - Screen::kInv640 * w * 20.0f, h - h * Screen::kInv448 * 115.0f, text);
    font.SetEdge(0);
}

} // namespace sa::ui
