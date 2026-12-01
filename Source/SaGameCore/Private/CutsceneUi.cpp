#include "CutsceneUi.h"

namespace sa::ui {

Rect WideScreenRect(const Screen& screen) {
    // top = (maximumHeight / 2) * 30 / 100 - SCREEN_SCALE_Y(22),
    // bottom = SCREEN_HEIGHT - (maximumHeight / 2) * 30 / 100 - SCREEN_SCALE_Y(14).
    const float half = static_cast<float>(screen.height / 2) * 30.0f / 100.0f;
    return {0.0f, half - screen.StretchY(22.0f), screen.Width(), screen.Height() - half - screen.StretchY(14.0f)};
}

void DrawBordersForWideScreen(DrawList& list, const Screen& screen) {
    const Rect rect = WideScreenRect(screen);
    list.Rectangle({-5.0f, -5.0f, screen.Width() + 5.0f, rect.y1}, {0, 0, 0, 255});
    list.Rectangle({-5.0f, rect.y2, screen.Width() + 5.0f, screen.Height() + 5.0f}, {0, 0, 0, 255});
}

void DrawFade(DrawList& list, const Screen& screen, std::uint8_t value) {
    if (value) {
        list.Rectangle({-5.0f, -5.0f, screen.Width() + 5.0f, screen.Height() + 5.0f}, {0, 0, 0, value});
    }
}

void DrawSubtitles(DrawList& list, Font& font, const Screen& screen, GxtChar* message, SubtitleState& state) {
    if (!message || !message[0]) {
        return;
    }
    font.SetBackground(false, false);
    font.SetBackgroundColor({0, 0, 0, 0x80});
    font.SetOrientation(FontAlign::Center);
    font.SetProportional(true);
    font.SetDropShadowPosition(0);
    font.SetFontStyle(FontStyle::Subtitles);
    font.SetColor({225, 225, 225, 255});
    font.SetDropShadowPosition(2);
    font.SetDropColor({0, 0, 0, 255});
    const float w = screen.Width(), h = screen.Height();
    if (state.wideScreen) {
        state.shownInWideScreen = true;
        if (!state.showSubtitles && state.cutsceneRunning) {
            font.SetDropShadowPosition(0);
            return;
        }
        font.SetCentreSize(w - w * Screen::kInv640 * 60.0f);
        font.SetScale(w * Screen::kInv640 * 0.58f, h * Screen::kInv448 * 1.2f);
        const float x = static_cast<float>(screen.width / 2);
        font.PrintString(list, x, h - h * Screen::kInv448 * 80.0f, message);
    } else {
        if (state.shownInWideScreen) {
            message[0] = 0;
        }
        state.shownInWideScreen = false;
        font.SetScaleForCurrentLanguage(w * Screen::kInv640 * 0.58f, h * Screen::kInv448 * 1.22f);
        // The default position (0x58C5CB): between the radar's right edge and the screen's.
        const float k = w * Screen::kInv640;
        const float k8 = k * 8.0f;
        const float left = k * 140.0f + k8;
        font.SetCentreSize(w - k * 20.0f - k8 - left);
        const float hk = h * Screen::kInv448;
        const float y = h - 105.0f * hk - (hk + hk);
        const float x = (w - k * 20.0f - k8 - left) * 0.5f + left;
        font.PrintString(list, x, y, message);
    }
    font.SetDropShadowPosition(0);
}

}
