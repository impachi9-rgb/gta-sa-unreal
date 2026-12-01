// The radio station name of CAERadioTrackManager::DisplayRadioStationName (0x4E9E50), the part
// that draws; which station and when is AudioRadioTrackManager::DisplayRadioStationName.
// docs/notes/radio.ru.md.
#include "Hud.h"

namespace sa::ui {

RadioNameLayout GetRadioNameLayout(const Screen& screen) {
    // 0x4E9F11: FILD RsGlobal.maximumHeight, FMUL 1/448 (0x859524), FMUL 0.9 (0x858C20); the width
    // with 1/640 (0x859520) and 0.6 (0x858CC8). 0x4E9FBF: y = height * 1/448 * 22 (0x858F8C),
    // x = width / 2 as an int (CDQ, SAR). The x87 runs at single precision (RenderWare's control
    // word), so every product is rounded to float.
    RadioNameLayout layout;
    const float width = static_cast<float>(screen.width);
    const float height = static_cast<float>(screen.height);
    layout.scaleX = width * Screen::kInv640 * 0.6f;
    layout.scaleY = height * Screen::kInv448 * 0.9f;
    layout.x = static_cast<float>(screen.width / 2);
    layout.y = height * Screen::kInv448 * 22.0f;
    return layout;
}

void DrawRadioStationName(DrawList& list, Font& font, const Screen& screen, const GxtChar* name, bool retuning) {
    // 0x4E9EF8
    if (!name) {
        return;
    }
    const RadioNameLayout layout = GetRadioNameLayout(screen);
    font.SetFontStyle(FontStyle::Menu);
    font.SetJustify(false);
    font.SetBackground(false, false);
    font.SetScale(layout.scaleX, layout.scaleY);
    font.SetProportional(true);
    font.SetOrientation(FontAlign::Center);
    font.SetRightJustifyWrap(0.0f);
    font.SetEdge(1);
    font.SetDropColor({0, 0, 0, 255});
    font.SetColor(HudRgb(retuning ? kHudDarkGray : kHudGold));
    font.PrintString(list, layout.x, layout.y, name);
    font.DrawFonts(list);
}

}
