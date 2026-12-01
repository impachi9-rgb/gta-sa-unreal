#include "AreaName.h"

#include <cstdint>

// gta_sa.exe 1.0 US: CHud::SetZoneName (0x588BB0), CHud::DrawAreaName (0x58AA50) and
// CPlaceName::Process (0x571F20). The x87 runs at PC=24: every product is rounded to a float.
namespace sa::ui {
namespace {

// FLD ms_fTimeStep; FMUL 0.02 (0x858B38); FMUL 1000 (0x858C4C) or -1000 (0x859948); _ftol.
std::int32_t StepMs(float timeStep, float scale) { return Ftol(timeStep * 0.02f * scale); }

// CCamera::GetScreenFadeStatus (0x50AE20): 0 clear, 2 fully faded, 1 between.
std::int32_t ScreenFadeStatus(float alpha)
{
    if (alpha == 0.0f)
    {
        return 0;
    }
    return alpha != 255.0f ? 1 : 2;
}

// FILD m_ZoneFadeTimer; FMUL 0.001 (0x858CDC); FMUL 255 (0x859AAC).
float FadeAlpha(std::int32_t fadeTimer) { return static_cast<float>(fadeTimer) * 0.001f * 255.0f; }

} // namespace

void SetZoneName(AreaNameHud& hud, const GxtChar* name, bool displayImmediately, std::int32_t currArea)
{
    if (displayImmediately || (currArea == 0 && hud.state == AreaNameHud::DontShow))
    {
        hud.zoneName = name;
    }
}

AreaNameDrawn DrawAreaName(DrawList& list, Font& font, const Screen& screen, AreaNameHud& hud,
                           const AreaNameInputs& in)
{
    AreaNameDrawn drawn;
    if (!hud.zoneName)
    {
        return drawn;
    }
    if (hud.zoneName != hud.lastZoneName)
    {
        switch (hud.state)
        {
        case AreaNameHud::DontShow:
            if ((!in.playerIsOffTheMap && in.displayHud) || in.exitEnterState == 1 || in.exitEnterState == 2)
            {
                hud.state = AreaNameHud::FadeIn;
                hud.nameTimer = 0;
                hud.fadeTimer = 0;
                hud.zoneToPrint = hud.zoneName;
                // CHud::m_VehicleState (0xBAA448) 1 or 2 becomes 3: the vehicle name is not ported.
            }
            break;
        case AreaNameHud::Show:
        case AreaNameHud::FadeIn:
        case AreaNameHud::FadeOut:
            hud.state = AreaNameHud::Switch;
            [[fallthrough]];
        case AreaNameHud::Switch:
            hud.nameTimer = 0;
            break;
        default:
            break;
        }
        hud.lastZoneName = hud.zoneName;
    }
    if (hud.state == AreaNameHud::DontShow)
    {
        return drawn;
    }
    float alpha = 255.0f;
    const std::int32_t fadeStatus = ScreenFadeStatus(in.fadeAlpha);
    bool toFadeOut = false; // 0x58ACA0: state 3, fade timer 1000
    switch (hud.state)
    {
    case AreaNameHud::Show:
        // 0x58AC7A.
        alpha = 255.0f;
        hud.fadeTimer = 1000;
        // FILD reads the timer as a signed integer.
        if (static_cast<float>(static_cast<std::int32_t>(hud.nameTimer)) > 3000.0f)
        {
            toFadeOut = true;
        }
        break;
    case AreaNameHud::FadeIn:
        // 0x58AB13.
        if (!in.fading && fadeStatus != 2)
        {
            hud.fadeTimer += StepMs(in.timeStep, 1000.0f);
        }
        if (static_cast<float>(hud.fadeTimer) > 1000.0f)
        {
            hud.fadeTimer = 1000;
            hud.state = AreaNameHud::Show;
        }
        if (fadeStatus != 2)
        {
            alpha = FadeAlpha(hud.fadeTimer);
        }
        else
        {
            alpha = 255.0f;
            toFadeOut = true;
        }
        break;
    case AreaNameHud::FadeOut:
        // 0x58AB95.
        if (!in.fading && fadeStatus != 2)
        {
            hud.fadeTimer += StepMs(in.timeStep, -1000.0f);
        }
        if (static_cast<float>(hud.fadeTimer) < 0.0f)
        {
            hud.fadeTimer = 0;
            hud.state = AreaNameHud::DontShow;
        }
        if (fadeStatus != 2)
        {
            alpha = FadeAlpha(hud.fadeTimer);
        }
        else
        {
            hud.fadeTimer = 1000;
            alpha = 255.0f;
        }
        break;
    case AreaNameHud::Switch:
        // 0x58AC14.
        hud.fadeTimer += StepMs(in.timeStep, -1000.0f);
        if (static_cast<float>(hud.fadeTimer) < 0.0f)
        {
            hud.fadeTimer = 0;
            hud.state = AreaNameHud::FadeIn;
            hud.zoneToPrint = hud.lastZoneName;
        }
        alpha = FadeAlpha(hud.fadeTimer);
        break;
    default:
        break;
    }
    if (toFadeOut)
    {
        hud.state = AreaNameHud::FadeOut;
        hud.fadeTimer = 1000;
    }
    // 0x58ACAC: a subtitle, the mission title or busted / wasted send the name away undrawn.
    if (in.hudMessage || in.bigMessageInUse1 != 0.0f || in.bigMessageInUse2 != 0.0f)
    {
        hud.state = AreaNameHud::FadeOut;
        return drawn;
    }
    hud.nameTimer += static_cast<std::uint32_t>(StepMs(in.timeStep, 1000.0f));
    const float w = static_cast<float>(screen.width);
    const float h = static_cast<float>(screen.height);
    font.SetProportional(true);
    font.SetBackground(false, false);
    font.SetScaleForCurrentLanguage(w * Screen::kInv640 * 1.2f, h * Screen::kInv448 * 1.9f);
    font.SetEdge(2);
    font.SetOrientation(FontAlign::Right);
    font.SetRightJustifyWrap(w * Screen::kInv640 * 180.0f);
    const std::uint8_t a = static_cast<std::uint8_t>(Ftol(alpha));
    font.SetDropColor({0, 0, 0, a});
    font.SetFontStyle(FontStyle::Gothic);
    if (in.gangWarColour && in.zoneColour.r != 0 && in.zoneColour.g != 0 && in.zoneColour.b != 0)
    {
        font.SetColor({in.zoneColour.r, in.zoneColour.g, in.zoneColour.b, a});
    }
    else
    {
        font.SetColor(HudRgba(kHudLightBlue, a));
    }
    // 0x58AE07: H * (1/448) once, then (H - 104 f) + 76 f; W - W * (1/640) * 32.
    const float f = h * Screen::kInv448;
    const float y = (h - 104.0f * f) + f * 76.0f;
    const float x = w - w * Screen::kInv640 * 32.0f;
    font.PrintStringFromBottom(list, x, y, hud.zoneToPrint);
    font.SetSlant(0.0f);
    drawn.printed = true;
    drawn.alpha = a;
    return drawn;
}

const Zone* ProcessPlaceName(PlaceName& place, const Zone* smallest, std::int32_t currArea)
{
    if (!smallest)
    {
        // CPlaceName::Init (0x571F10).
        place.zone = nullptr;
        place.additionalTimer = 0;
    }
    const Zone* current = place.zone;
    const bool same = ((smallest == current || currArea != 0) && current) ||
                      (smallest && current && smallest->textLabel == current->textLabel);
    if (same)
    {
        if (place.additionalTimer != 0)
        {
            place.additionalTimer = static_cast<std::uint16_t>(place.additionalTimer - 1);
        }
    }
    else
    {
        place.zone = smallest;
        place.additionalTimer = 250;
    }
    return place.zone;
}

} // namespace sa::ui
