// The drawing half of CGarages::PrintMessages (0x447790); the message itself is Garages.cpp's
// (TriggerMessage, MessageShowing). docs/notes/garages.ru.md.
#include "Hud.h"

namespace sa::ui {

void DrawGarageMessage(DrawList& list, Font& font, const Screen& screen, const GxtChar* text, std::int32_t a,
                       std::int32_t b) {
    // 0x4477AE: the scale width * 1/640 * 0.5 (0x858B8C) and height * 1/448 * 1.4 (0x859994); the
    // x87 runs at single precision, so each product is a float.
    const float width = static_cast<float>(screen.width);
    const float height = static_cast<float>(screen.height);
    font.SetScale(width * Screen::kInv640 * 0.5f, height * Screen::kInv448 * 1.4f);
    font.SetProportional(true);
    font.SetBackground(false, false);
    // 0x4477F1: width - 1/640 * width * 230 (0x858F80).
    font.SetCentreSize(width - Screen::kInv640 * width * 230.0f);
    font.SetOrientation(FontAlign::Center);
    font.SetFontStyle(FontStyle::Menu);
    font.SetColor(HudRgb(kHudLightBlue));
    font.SetEdge(2);
    font.SetDropColor({0, 0, 0, 255});
    // x = width / 2 as an int, y = height * 1/448 * 155 (0x859990).
    const float x = static_cast<float>(screen.width / 2);
    const float y = height * Screen::kInv448 * 155.0f;
    if (b >= 0) {
        const std::vector<GxtChar> shown = InsertNumberInString(text, {a, b, -1, -1, -1, -1});
        font.PrintString(list, x, y, shown.data());
    } else if (a < 0) {
        font.PrintString(list, x, y, text);
    } else {
        const std::vector<GxtChar> shown = InsertNumberInString(text, {a, -1, -1, -1, -1, -1});
        font.PrintString(list, x, y, shown.data());
    }
    font.DrawFonts(list);
}

} // namespace sa::ui
