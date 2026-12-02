// The game menu's layout, hit testing and drawing (GameMenu.h, docs/notes/game-menu.ru.md). The
// look recalls the original's: its fonts (gothic titles, the menu font, the subtitles font for
// text), its colours (CMenuManager's blue-grey and light blue, the HUD's gold), its background
// art (frontend2.txd) and its pointer (frontend_pc.txd). Sizes follow the screen height (1080
// units), so the menu looks the same at any resolution.
#include "GameMenu.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sa::menu {
namespace {

using ui::GxtChar;
using ui::Rect;
using ui::Rgba;

// CMenuManager's colours (FrontendMenu.cpp) and CHudColours' gold.
constexpr Rgba kTextNormal{74, 90, 107, 255};
constexpr Rgba kTextSelected{172, 203, 241, 255};
constexpr Rgba kTextLight{225, 225, 225, 255};
constexpr Rgba kTextDisabled{96, 104, 112, 255};
constexpr Rgba kBlack{0, 0, 0, 255};

Rgba Alpha(Rgba c, std::uint8_t a) {
    c.a = a;
    return c;
}

bool Inside(const Rect& r, float x, float y) { return x >= r.x1 && x < r.x2 && y >= r.y1 && y < r.y2; }

}

Hit Layout::HitTest(float x, float y) const {
    for (auto it = boxes.rbegin(); it != boxes.rend(); ++it) {
        if (Inside(it->rect, x, y)) {
            return it->hit;
        }
    }
    return {};
}

void GameMenu::BuildLayout(const ui::Screen& screen) {
    Layout l;
    const float W = screen.Width(), H = screen.Height();
    const float u = H / 1080.0f;
    l.unit = u;
    const float m = std::min(64.0f * u, W * 0.04f);
    l.header = {0.0f, 0.0f, W, 84.0f * u};
    l.footer = {0.0f, H - 84.0f * u, W, H};
    const auto add = [&](const Rect& r, HitKind kind, std::int32_t index = -1) { l.boxes.push_back({r, {kind, index}}); };

    // Tabs: equal cells across the header.
    const std::vector<Tab> tabs = Tabs();
    const float tabCell = std::min(250.0f * u, (W - 2.0f * m) / static_cast<float>(std::max<std::size_t>(tabs.size(), 1)));
    const float tabsWidth = tabCell * static_cast<float>(tabs.size());
    l.tabs = {(W - tabsWidth) * 0.5f, 16.0f * u, (W + tabsWidth) * 0.5f, 72.0f * u};
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        add({l.tabs.x1 + tabCell * static_cast<float>(i), l.tabs.y1, l.tabs.x1 + tabCell * static_cast<float>(i + 1), l.tabs.y2},
            HitKind::Tab, static_cast<std::int32_t>(i));
    }
    // Back, bottom left.
    add({m, H - 70.0f * u, m + 230.0f * u, H - 22.0f * u}, HitKind::Back);

    // The list and the side panel.
    const bool stats = view_ == View::Stats;
    const bool listed = view_ != View::Map && view_ != View::Brief;
    l.title = {m, 100.0f * u, W * 0.56f, 168.0f * u};
    float top = 184.0f * u;
    if (view_ == View::Graphics) {
        // The graphics categories (sa::gfx::Category) as a second row of tabs.
        const float x2 = W * 0.56f;
        const float cell = (x2 - m) / static_cast<float>(sa::gfx::kCategoryCount);
        for (std::int32_t i = 0; i < sa::gfx::kCategoryCount; ++i) {
            add({m + cell * static_cast<float>(i), top, m + cell * static_cast<float>(i + 1), top + 44.0f * u}, HitKind::SubTab, i);
        }
        top += 56.0f * u;
        // Apply, Revert, Defaults: bottom right.
        for (std::int32_t i = 0; i < 3; ++i) {
            const float x1 = W - m - 220.0f * u * static_cast<float>(3 - i);
            add({x1 + 8.0f * u, H - 70.0f * u, x1 + 212.0f * u, H - 22.0f * u}, HitKind::Footer, i);
        }
    }
    l.rowHeight = 50.0f * u;
    const float bottom = H - 96.0f * u;
    l.list = {m, top, stats ? W * 0.40f : W * 0.56f, bottom};
    l.panel = {W * 0.60f, 184.0f * u, W - m, bottom};
    if (listed) {
        const std::vector<Row> rows = Rows();
        const std::int32_t count = static_cast<std::int32_t>(rows.size());
        l.visibleRows = std::max(1, static_cast<std::int32_t>((bottom - top) / l.rowHeight));
        const std::int32_t first = std::clamp(scroll_, 0, std::max(0, count - l.visibleRows));
        for (std::int32_t i = first; i < count && i < first + l.visibleRows; ++i) {
            const float y1 = top + static_cast<float>(i - first) * l.rowHeight;
            const Rect r{l.list.x1, y1, l.list.x2, y1 + l.rowHeight};
            const Row& row = rows[static_cast<std::size_t>(i)];
            if (row.kind == RowKind::Header) {
                l.headers.push_back({r, {HitKind::None, i}});
                continue;
            }
            add(r, HitKind::Row, i);
            if (row.kind == RowKind::Toggle || row.kind == RowKind::Choice) {
                add({r.x2 - 380.0f * u, r.y1, r.x2 - 330.0f * u, r.y2}, HitKind::RowLeftArrow, i);
                add({r.x2 - 50.0f * u, r.y1, r.x2, r.y2}, HitKind::RowRightArrow, i);
            } else if (row.kind == RowKind::Slider) {
                add({r.x2 - 360.0f * u, r.y1 + 8.0f * u, r.x2 - 24.0f * u, r.y2 - 8.0f * u}, HitKind::RowSlider, i);
            }
        }
        if (count > l.visibleRows) {
            add({l.list.x2 + 6.0f * u, top, l.list.x2 + 40.0f * u, top + 34.0f * u}, HitKind::ScrollUp);
            add({l.list.x2 + 6.0f * u, bottom - 34.0f * u, l.list.x2 + 40.0f * u, bottom}, HitKind::ScrollDown);
        }
    }
    if (dialog_) {
        // Modal: everything under the dialog is out of reach.
        add({0.0f, 0.0f, W, H}, HitKind::None);
        const float half = std::min(560.0f * u, W * 0.45f);
        l.dialog = {W * 0.5f - half, H * 0.5f - 230.0f * u, W * 0.5f + half, H * 0.5f + 230.0f * u};
        const std::int32_t n = static_cast<std::int32_t>(dialog_->buttons.size());
        const float bw = 240.0f * u, gap = 24.0f * u;
        const float total = static_cast<float>(n) * bw + static_cast<float>(n - 1) * gap;
        for (std::int32_t i = 0; i < n; ++i) {
            const float x1 = W * 0.5f - total * 0.5f + static_cast<float>(i) * (bw + gap);
            add({x1, l.dialog.y2 - 96.0f * u, x1 + bw, l.dialog.y2 - 36.0f * u}, HitKind::DialogButton, i);
        }
    }
    layout_ = std::move(l);
}

namespace {

// A text as the game's characters: the GXT string when the text has a key the file holds, else
// the port's English text; "~1~" takes the number.
std::vector<GxtChar> Resolve(const Text& t, const ui::GxtText& gxt) {
    std::vector<GxtChar> out;
    if (!t.chars.empty()) {
        out = t.chars;
    } else {
        const GxtChar* s = t.gxt.empty() ? nullptr : gxt.Get(t.gxt.c_str());
        if (s && *s) {
            for (; *s; ++s) out.push_back(*s);
        } else {
            const std::string& ascii = t.english.empty() ? t.gxt : t.english;
            out.assign(ascii.begin(), ascii.end());
        }
    }
    while (!out.empty() && out.back() == 0) out.pop_back();
    if (t.number >= 0) {
        // CMessages::InsertNumberInString with one number.
        for (std::size_t i = 0; i + 2 < out.size(); ++i) {
            if (out[i] == '~' && out[i + 1] == '1' && out[i + 2] == '~') {
                const std::string digits = std::to_string(t.number);
                out.erase(out.begin() + static_cast<std::ptrdiff_t>(i), out.begin() + static_cast<std::ptrdiff_t>(i) + 3);
                out.insert(out.begin() + static_cast<std::ptrdiff_t>(i), digits.begin(), digits.end());
                break;
            }
        }
    }
    out.push_back(0);
    return out;
}

std::vector<GxtChar> Ascii(const std::string& text) { return ui::AsciiToGxt(text); }

// The font for a kind of text, sized in 1080 units: the gothic titles, the menu font of the rows
// and buttons, the subtitles font of the descriptions.
void Style(ui::Font& font, ui::FontStyle style, float height, float u, Rgba colour, ui::FontAlign align = ui::FontAlign::Left) {
    font.SetFontStyle(style);
    // Font::GetHeight is 18 * scaleY; the width keeps the original menu's proportion.
    const float scaleY = height * u / 18.0f;
    const float ratio = style == ui::FontStyle::Gothic ? 0.78f : style == ui::FontStyle::Subtitles ? 0.62f : 0.82f;
    font.SetScale(scaleY * ratio, scaleY);
    font.SetColor(colour);
    font.SetOrientation(align);
    font.SetProportional(true);
    font.SetJustify(false);
    font.SetBackground(false, false);
    font.SetEdge(0);
    font.SetDropShadowPosition(style == ui::FontStyle::Subtitles ? 0 : 1);
    font.SetDropColor(kBlack);
}

// Prints at most one line: the scale shrinks until the text fits the width.
void Fit(ui::Font& font, ui::DrawList& list, float x, float y, float width, const std::vector<GxtChar>& text) {
    const float w = font.GetStringWidth(text.data(), true);
    if (w > width && w > 0.0f) {
        const float k = width / w;
        font.SetScale(font.ScaleX() * k, font.ScaleY());
    }
    font.PrintString(list, x, y, text.data());
}

std::int32_t BackgroundArt(Tab tab) {
    // The art of the original pages (DrawBackground's table, FrontendMenu.cpp).
    switch (tab) {
    case Tab::Game: return ui::kFrontendBack3;
    case Tab::Stats: return ui::kFrontendBack4;
    case Tab::Brief: return ui::kFrontendBack2;
    case Tab::Audio: return ui::kFrontendBack5;
    case Tab::Display: return ui::kFrontendBack7;
    case Tab::Graphics: return ui::kFrontendBack7;
    case Tab::Controls: return ui::kFrontendBack6;
    case Tab::Language: return ui::kFrontendBack4;
    case Tab::Map: return ui::kNoTexture;
    }
    return ui::kNoTexture;
}

Text TabText(Tab tab, bool mainMenu) {
    switch (tab) {
    case Tab::Game: return Gxt(mainMenu ? "FEP_STG" : "FET_PAU");
    case Tab::Map: return Gxt("FEH_MAP");
    case Tab::Stats: return Gxt("FEP_STA");
    case Tab::Brief: return Gxt("FEH_BRI");
    case Tab::Controls: return Gxt("FEO_CON");
    case Tab::Audio: return Gxt("FEO_AUD");
    case Tab::Display: return Gxt("FEO_DIS");
    case Tab::Graphics: return English("Graphics");
    case Tab::Language: return Gxt("FEH_LAN");
    }
    return {};
}

}

void GameMenu::DrawBackground(ui::DrawList& list, const ui::Screen& screen) {
    if (!active_) {
        return;
    }
    const float W = screen.Width(), H = screen.Height();
    // The original covers the game with black (DrawBackground's kMenuBg); the art sits top right.
    list.Rectangle({-5.0f, -5.0f, W + 5.0f, H + 5.0f}, {6, 9, 14, 255});
    const std::int32_t art = BackgroundArt(tab_);
    if (art != ui::kNoTexture && view_ != View::Map) {
        const float size = H * 0.62f;
        list.Sprite(art, {W - size, H * 0.08f, W, H * 0.08f + size}, {255, 255, 255, 120});
    }
}

void GameMenu::Draw(ui::DrawList& list, ui::Font& font, const ui::GxtText& text, const ui::Screen& screen) {
    if (!active_) {
        return;
    }
    const Layout& l = layout_;
    const float u = l.unit;
    const float W = screen.Width(), H = screen.Height();
    const Rgba gold = ui::HudRgb(ui::kHudGold);
    const Rgba lightBlue = ui::HudRgb(ui::kHudLightBlue);
    const bool listed = view_ != View::Map && view_ != View::Brief;
    const std::vector<Row> rows = listed ? Rows() : std::vector<Row>{};

    // Header strip and footer strip.
    list.Rectangle(l.header, {0, 0, 0, 215});
    list.Rectangle({0.0f, l.header.y2 - 2.0f * u, W, l.header.y2}, Alpha(kTextNormal, 255));
    list.Rectangle(l.footer, {0, 0, 0, 190});

    // Rectangles first; the font's buffer is drawn over them (RenderFontBuffer) after each layer.
    const std::vector<Tab> tabs = Tabs();
    for (const Box& box : l.boxes) {
        if (box.hit.kind == HitKind::Tab) {
            const bool current = tabs[static_cast<std::size_t>(box.hit.index)] == tab_;
            const bool hover = hover_ == box.hit;
            if (current) {
                list.Rectangle({box.rect.x1 + 4.0f * u, box.rect.y2 - 6.0f * u, box.rect.x2 - 4.0f * u, box.rect.y2}, gold);
            }
            if (hover && !current) {
                list.Rectangle(box.rect, {172, 203, 241, 28});
            }
        }
    }
    // The selected row's band, the hover band, sliders and arrows.
    if (listed) {
        list.Rectangle({l.list.x1 - 12.0f * u, l.list.y1 - 8.0f * u, l.list.x2 + 12.0f * u, l.list.y2 + 4.0f * u}, {0, 0, 0, 120});
    }
    if (listed && view_ != View::Map && view_ != View::Brief && view_ != View::Stats) {
        list.Rectangle(l.panel, {0, 0, 0, 150});
        list.Rectangle({l.panel.x1, l.panel.y1, l.panel.x1 + 3.0f * u, l.panel.y2}, Alpha(kTextNormal, 255));
    }
    for (const Box& header : l.headers) {
        list.Rectangle({header.rect.x1 + 8.0f * u, header.rect.y2 - 4.0f * u, header.rect.x2 - 8.0f * u, header.rect.y2 - 2.0f * u},
                       Alpha(gold, 120));
    }
    for (const Box& box : l.boxes) {
        if (box.hit.kind != HitKind::Row) {
            continue;
        }
        const Row& row = rows[static_cast<std::size_t>(box.hit.index)];
        const bool selected = box.hit.index == selected_ && !dialog_;
        if (selected) {
            list.Rectangle(box.rect, {172, 203, 241, 40});
            list.Rectangle({box.rect.x1, box.rect.y1, box.rect.x1 + 5.0f * u, box.rect.y2}, gold);
        } else if (hover_ == box.hit) {
            list.Rectangle(box.rect, {172, 203, 241, 18});
        }
        if (row.kind == RowKind::Slider) {
            // DisplaySlider's sixteen bars, rising to the right, light blue up to the value.
            const float x1 = box.rect.x2 - 360.0f * u, x2 = box.rect.x2 - 24.0f * u;
            const float y2 = box.rect.y2 - 12.0f * u, tall = 26.0f * u, low = 6.0f * u;
            const float step = (x2 - x1) / 16.0f;
            for (int i = 0; i < 16; ++i) {
                const float index = static_cast<float>(i);
                const float h = low + (tall - low) * index / 15.0f;
                const bool on = index * (1.0f / 16.0f) + (1.0f / 32.0f) < row.slider;
                const Rect bar{x1 + index * step, y2 - h, x1 + index * step + step * 0.62f, y2};
                list.Rectangle({bar.x1 + 2.0f * u, bar.y1 + 2.0f * u, bar.x2 + 2.0f * u, bar.y2 + 2.0f * u}, {0, 0, 0, 200});
                list.Rectangle(bar, !row.enabled ? kTextDisabled : on ? kTextSelected : kTextNormal);
            }
        }
    }
    // Scroll arrows and the scroll bar.
    for (const Box& box : l.boxes) {
        if (box.hit.kind == HitKind::ScrollUp || box.hit.kind == HitKind::ScrollDown) {
            const Rect& r = box.rect;
            const float cx = (r.x1 + r.x2) * 0.5f;
            const Rgba c = hover_ == box.hit ? gold : kTextSelected;
            if (box.hit.kind == HitKind::ScrollUp) {
                list.Quad(ui::kNoTexture, cx, r.y1 + 6.0f * u, r.x2 - 6.0f * u, r.y2 - 6.0f * u, r.x1 + 6.0f * u, r.y2 - 6.0f * u,
                          cx, r.y1 + 6.0f * u, c);
            } else {
                list.Quad(ui::kNoTexture, cx, r.y2 - 6.0f * u, r.x2 - 6.0f * u, r.y1 + 6.0f * u, r.x1 + 6.0f * u, r.y1 + 6.0f * u,
                          cx, r.y2 - 6.0f * u, c);
            }
        }
    }
    if (listed && static_cast<std::int32_t>(rows.size()) > l.visibleRows) {
        const float track1 = l.list.y1 + 40.0f * u, track2 = l.list.y2 - 40.0f * u;
        const float total = static_cast<float>(rows.size());
        const float a = track1 + (track2 - track1) * static_cast<float>(scroll_) / total;
        const float b = track1 + (track2 - track1) * static_cast<float>(scroll_ + l.visibleRows) / total;
        const float x = l.list.x2 + 20.0f * u;
        list.Rectangle({x, track1, x + 4.0f * u, track2}, {74, 90, 107, 120});
        list.Rectangle({x - 1.0f * u, a, x + 5.0f * u, std::min(b, track2)}, kTextSelected);
    }
    // Buttons: Back and the graphics footer.
    for (const Box& box : l.boxes) {
        if (box.hit.kind == HitKind::Back || box.hit.kind == HitKind::Footer || box.hit.kind == HitKind::SubTab) {
            const bool hover = hover_ == box.hit;
            const bool current = box.hit.kind == HitKind::SubTab && box.hit.index == graphicsTab_;
            list.Rectangle(box.rect, hover ? Rgba{172, 203, 241, 60} : Rgba{74, 90, 107, 70});
            if (current) {
                list.Rectangle({box.rect.x1, box.rect.y2 - 4.0f * u, box.rect.x2, box.rect.y2}, gold);
            }
        }
    }
    font.RenderFontBuffer(list);

    // Texts of the frame.
    for (const Box& box : l.boxes) {
        const Rect& r = box.rect;
        if (box.hit.kind == HitKind::Tab) {
            const Tab tab = tabs[static_cast<std::size_t>(box.hit.index)];
            const bool current = tab == tab_;
            Style(font, ui::FontStyle::Menu, 30.0f, u, current ? kTextLight : hover_ == box.hit ? kTextSelected : kTextNormal,
                  ui::FontAlign::Center);
            font.SetCentreSize(W);
            const std::vector<GxtChar> label = Resolve(TabText(tab, mainMenu_), text);
            const float width = font.GetStringWidth(label.data(), true);
            if (width > (r.x2 - r.x1) - 16.0f * u && width > 0.0f) {
                font.SetScale(font.ScaleX() * ((r.x2 - r.x1) - 16.0f * u) / width, font.ScaleY());
            }
            font.PrintString(list, (r.x1 + r.x2) * 0.5f, r.y1 + 13.0f * u, label.data());
        } else if (box.hit.kind == HitKind::Back || box.hit.kind == HitKind::Footer || box.hit.kind == HitKind::SubTab) {
            Text label;
            if (box.hit.kind == HitKind::Back) {
                label = Gxt("FEDS_TB");
            } else if (box.hit.kind == HitKind::Footer) {
                static const char* const names[3] = {"Apply", "Revert", "Defaults"};
                label = English(names[box.hit.index]);
            } else {
                label = English(sa::gfx::CategoryName(static_cast<sa::gfx::Category>(box.hit.index)));
            }
            Style(font, ui::FontStyle::Menu, box.hit.kind == HitKind::SubTab ? 22.0f : 26.0f, u,
                  hover_ == box.hit || (box.hit.kind == HitKind::SubTab && box.hit.index == graphicsTab_) ? kTextLight : kTextSelected,
                  ui::FontAlign::Center);
            font.SetCentreSize(W);
            const std::vector<GxtChar> chars = Resolve(label, text);
            const float h = font.GetHeight();
            const float width = font.GetStringWidth(chars.data(), true);
            if (width > (r.x2 - r.x1) - 12.0f * u && width > 0.0f) {
                font.SetScale(font.ScaleX() * ((r.x2 - r.x1) - 12.0f * u) / width, font.ScaleY());
            }
            font.PrintString(list, (r.x1 + r.x2) * 0.5f, (r.y1 + r.y2 - h) * 0.5f, chars.data());
        }
    }
    // The page title in the gothic font (DrawStandardMenus' title style) where there is room.
    if (view_ != View::Map && view_ != View::Brief) {
        Text title = TabText(tab_, mainMenu_);
        switch (view_) {
        case View::LoadList: title = Gxt("FET_LG"); break;
        case View::DeleteList: title = Gxt("FES_DEL"); break;
        case View::SaveList: title = Gxt("FET_SG"); break;
        case View::BindFoot: title = Gxt("FET_CFT"); break;
        case View::BindCar: title = Gxt("FET_CCR"); break;
        case View::Game: title = Gxt(mainMenu_ ? "FEM_MM" : "FET_PAU"); break;
        default: break;
        }
        Style(font, ui::FontStyle::Gothic, 64.0f, u, lightBlue);
        font.SetEdge(1);
        font.SetDropColor(kBlack);
        Fit(font, list, l.title.x1, l.title.y1, l.title.x2 - l.title.x1, Resolve(title, text));
    }
    // Section headers: the original's sub-page titles (FED_ADV, FEC_MOU, ...) in gold.
    for (const Box& header : l.headers) {
        const Row& row = rows[static_cast<std::size_t>(header.hit.index)];
        Style(font, ui::FontStyle::Menu, 22.0f, u, gold);
        font.PrintString(list, header.rect.x1 + 8.0f * u, header.rect.y2 - font.GetHeight() - 8.0f * u,
                         Resolve(row.label, text).data());
    }
    // The rows.
    for (const Box& box : l.boxes) {
        if (box.hit.kind != HitKind::Row) {
            continue;
        }
        const Row& row = rows[static_cast<std::size_t>(box.hit.index)];
        const Rect& r = box.rect;
        const bool selected = box.hit.index == selected_ && !dialog_;
        const Rgba labelColour = !row.enabled ? kTextDisabled : selected ? kTextLight : kTextSelected;
        const float labelHeight = 26.0f;
        Style(font, ui::FontStyle::Menu, labelHeight, u, labelColour);
        const float textY = r.y1 + (l.rowHeight - font.GetHeight()) * 0.5f;
        const float valueX = r.x2 - (row.kind == RowKind::Slider ? 380.0f : row.kind == RowKind::Binding ? 470.0f : 340.0f) * u;
        std::vector<GxtChar> label = Resolve(row.label, text);
        if (row.restart) {
            // The port's mark for an option that applies after a restart.
            label.pop_back();
            const std::string mark = " (restart)";
            label.insert(label.end(), mark.begin(), mark.end());
            label.push_back(0);
        }
        Fit(font, list, r.x1 + 20.0f * u, textY, valueX - r.x1 - 36.0f * u, label);
        if (row.kind == RowKind::Toggle || row.kind == RowKind::Choice || row.kind == RowKind::Slot) {
            const Rgba valueColour = !row.enabled ? kTextDisabled : row.pending ? gold : kTextLight;
            Style(font, ui::FontStyle::Menu, row.kind == RowKind::Slot ? 20.0f : 24.0f, u, valueColour, ui::FontAlign::Center);
            font.SetCentreSize(W);
            std::vector<GxtChar> value = Resolve(row.value, text);
            if (row.kind == RowKind::Slot) {
                font.SetOrientation(ui::FontAlign::Right);
                font.SetRightJustifyWrap(0.0f);
                font.PrintString(list, r.x2 - 20.0f * u, r.y1 + (l.rowHeight - font.GetHeight()) * 0.5f, value.data());
            } else {
                const float cx = r.x2 - 190.0f * u;
                const float width = font.GetStringWidth(value.data(), true);
                if (width > 260.0f * u && width > 0.0f) {
                    font.SetScale(font.ScaleX() * 260.0f * u / width, font.ScaleY());
                }
                font.PrintString(list, cx, r.y1 + (l.rowHeight - font.GetHeight()) * 0.5f, value.data());
                // The arrows a click steps the value with.
                if (row.enabled) {
                    Style(font, ui::FontStyle::Menu, 24.0f, u, selected ? gold : kTextNormal, ui::FontAlign::Center);
                    font.SetCentreSize(W);
                    const std::vector<GxtChar> left = Ascii("<"), right = Ascii(">");
                    font.PrintString(list, r.x2 - 355.0f * u, r.y1 + (l.rowHeight - font.GetHeight()) * 0.5f, left.data());
                    font.PrintString(list, r.x2 - 25.0f * u, r.y1 + (l.rowHeight - font.GetHeight()) * 0.5f, right.data());
                }
            }
        } else if (row.kind == RowKind::Binding) {
            const bool waiting = listening_ == box.hit.index;
            Style(font, ui::FontStyle::Menu, 22.0f, u, waiting ? gold : row.conflict ? Rgba{200, 50, 50, 255} : kTextLight);
            float x = valueX;
            const float y = r.y1 + (l.rowHeight - font.GetHeight()) * 0.5f;
            if (waiting) {
                Fit(font, list, x, y, r.x2 - x - 12.0f * u, Ascii("PRESS A KEY OR BUTTON - ESC CANCELS"));
            } else if (!row.enabled) {
                font.SetColor(kTextDisabled);
                Fit(font, list, x, y, r.x2 - x - 12.0f * u, Resolve(Gxt("FET_EIG"), text));
            } else if (row.bindings.empty()) {
                font.SetColor({200, 50, 50, 255});   // DrawControllerBound's FEC_UNB colour
                font.PrintString(list, x, y, Resolve(Gxt("FEC_UNB"), text).data());
            } else {
                for (std::size_t i = 0; i < row.bindings.size(); ++i) {
                    std::vector<GxtChar> key = Resolve(row.bindings[i], text);
                    if (i + 1 < row.bindings.size()) {
                        key.pop_back();
                        key.push_back(',');
                        key.push_back(0);
                    }
                    font.PrintString(list, x, y, key.data());
                    x += font.GetStringWidth(key.data(), true) + 14.0f * u;
                    if (x > r.x2 - 20.0f * u) {
                        break;
                    }
                }
            }
        }
    }
    // The side panel: the selected row's label, its description and why it is disabled.
    const bool panel = listed && view_ != View::Stats && selected_ >= 0 && selected_ < static_cast<std::int32_t>(rows.size());
    if (panel) {
        const Row& row = rows[static_cast<std::size_t>(selected_)];
        const Rect& p = l.panel;
        Style(font, ui::FontStyle::Menu, 30.0f, u, gold);
        Fit(font, list, p.x1 + 28.0f * u, p.y1 + 24.0f * u, p.x2 - p.x1 - 56.0f * u, Resolve(row.label, text));
        std::string body = row.description;
        if (row.restart) {
            body += "\nApplies after a restart.";
        }
        if (row.pending) {
            body += "\nChanged, not applied yet.";
        }
        if (row.conflict) {
            body += "\nA key of this action is bound to another action of this list too.";
        }
        if (!row.enabled && !row.disabledReason.empty()) {
            body += "\n" + row.disabledReason;
        }
        // "~n~" is the font's new line.
        std::string lines;
        for (const char c : body) {
            if (c == '\n') {
                lines += "~n~";
            } else {
                lines.push_back(c);
            }
        }
        Style(font, ui::FontStyle::Subtitles, 25.0f, u, kTextLight);
        font.SetWrapx(p.x2 - 28.0f * u);
        font.PrintString(list, p.x1 + 28.0f * u, p.y1 + 84.0f * u, Ascii(lines).data());
        font.SetWrapx(W);
        if (view_ == View::Graphics && !context_.frameTime.empty()) {
            Style(font, ui::FontStyle::Menu, 20.0f, u, kTextNormal, ui::FontAlign::Right);
            font.SetRightJustifyWrap(0.0f);
            font.PrintString(list, p.x2 - 24.0f * u, p.y2 - 40.0f * u, Ascii(context_.frameTime).data());
        }
    }
    // Footer hints.
    {
        std::string hints;
        switch (view_) {
        case View::Map:
            hints = "DRAG / ARROWS - SCROLL   WHEEL / PGUP PGDN - ZOOM   RMB / T - WAYPOINT   L - LEGEND   Z - OVERVIEW   Q / E - TABS";
            break;
        case View::Brief:
            hints = "WHEEL / ARROWS - OLDER AND NEWER BRIEFS   Q / E - TABS   ESC / RMB - BACK";
            break;
        case View::Stats:
            hints = "LEFT / RIGHT - SCROLL   Q / E - TABS   ESC / RMB - BACK";
            break;
        case View::BindFoot:
        case View::BindCar:
            hints = "ENTER / CLICK - CHANGE   DELETE - CLEAR   ESC / RMB - BACK";
            break;
        case View::Graphics:
            hints = "PGUP / PGDN - CATEGORY   SPACE - APPLY   BACKSPACE - REVERT   ESC / RMB - BACK";
            break;
        default:
            hints = "ARROWS / CLICK - CHOOSE   ENTER - SELECT   Q / E - TABS   ESC / RMB - BACK";
            break;
        }
        Style(font, ui::FontStyle::Menu, 18.0f, u, kTextNormal, ui::FontAlign::Center);
        font.SetCentreSize(W);
        const float right = view_ == View::Graphics ? W - 64.0f * u - 660.0f * u : W - 64.0f * u;
        const float left = 64.0f * u + 250.0f * u;
        std::vector<GxtChar> chars = Ascii(hints);
        const float width = font.GetStringWidth(chars.data(), true);
        if (width > right - left && width > 0.0f) {
            font.SetScale(font.ScaleX() * (right - left) / width, font.ScaleY());
        }
        font.PrintString(list, (left + right) * 0.5f, H - 56.0f * u, chars.data());
    }
    font.RenderFontBuffer(list);

    // The dialog over everything.
    if (dialog_) {
        list.Rectangle({0.0f, 0.0f, W, H}, {0, 0, 0, 150});
        const Rect& d = l.dialog;
        list.Rectangle(d, {8, 12, 20, 245});
        list.Rectangle({d.x1, d.y1, d.x2, d.y1 + 4.0f * u}, gold);
        for (const Box& box : l.boxes) {
            if (box.hit.kind == HitKind::DialogButton) {
                const bool chosen = box.hit.index == dialog_->selected;
                list.Rectangle(box.rect, chosen ? Rgba{172, 203, 241, 70} : Rgba{74, 90, 107, 70});
                if (chosen) {
                    list.Rectangle({box.rect.x1, box.rect.y2 - 4.0f * u, box.rect.x2, box.rect.y2}, gold);
                }
            }
        }
        font.RenderFontBuffer(list);
        Style(font, ui::FontStyle::Gothic, 48.0f, u, lightBlue);
        font.SetEdge(1);
        Fit(font, list, d.x1 + 40.0f * u, d.y1 + 28.0f * u, d.x2 - d.x1 - 80.0f * u, Resolve(dialog_->title, text));
        Style(font, ui::FontStyle::Subtitles, 30.0f, u, kTextLight);
        font.SetWrapx(d.x2 - 40.0f * u);
        font.PrintString(list, d.x1 + 40.0f * u, d.y1 + 118.0f * u, Resolve(dialog_->message, text).data());
        font.SetWrapx(W);
        for (const Box& box : l.boxes) {
            if (box.hit.kind == HitKind::DialogButton) {
                const bool chosen = box.hit.index == dialog_->selected;
                Style(font, ui::FontStyle::Menu, 28.0f, u, chosen ? kTextLight : kTextSelected, ui::FontAlign::Center);
                font.SetCentreSize(W);
                font.PrintString(list, (box.rect.x1 + box.rect.x2) * 0.5f, (box.rect.y1 + box.rect.y2 - font.GetHeight()) * 0.5f,
                                 Resolve(dialog_->buttons[static_cast<std::size_t>(box.hit.index)], text).data());
            }
        }
        font.RenderFontBuffer(list);
    }
    // The pointer: frontend_pc.txd's mouse, with its shadow (DrawBackground 0x57B9DB).
    if (pointerShown_ && mouseX_ >= 0.0f) {
        const float mx = mouseX_, my = mouseY_, s = 30.0f * u;
        const bool cross = view_ == View::Map && hover_.kind == HitKind::None && !dialog_;
        const std::int32_t sprite = cross ? ui::kFrontendCrosshair : ui::kFrontendMouse;
        list.Sprite(sprite, {mx + 6.0f * u, my + 4.0f * u, mx + s + 6.0f * u, my + s + 4.0f * u}, {100, 100, 100, 50});
        list.Sprite(sprite, {mx, my, mx + s, my + s}, {255, 255, 255, 255});
    }
}

}
