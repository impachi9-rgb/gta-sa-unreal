#pragma once

#include "Font.h"
#include "GxtText.h"
#include "SaCoreExport.h"
#include "UiDraw.h"

#include <array>
#include <cstdint>

// The big messages of a mission as CHud draws them (docs/notes/mission-text.ru.md): CHud::
// SetBigMessage keeps a copy per style while it is shown, DrawSuccessFailedMessage draws style 0
// ("MISSION PASSED!", PRINT_BIG style 1) and DrawMissionTitle style 1 (the title, PRINT_BIG style
// 2). Styles 3..6 (CHud::DrawOddJobMessage, 0x58CC80) are not ported; style 2 is the busted/wasted
// text of Hud::DrawBustedWastedMessage.
namespace sa::ui {

enum BigMessageStyle : std::uint16_t {
    kStyleMiddle = 0,             // STYLE_MIDDLE: success / failed
    kStyleBottomRight = 1,        // STYLE_BOTTOM_RIGHT: mission title
    kStyleWhiteMiddle = 2,        // busted / wasted
    kStyleMiddleSmaller = 3,
    kStyleMiddleSmallerHigher = 4,
    kStyleWhiteMiddleSmaller = 5,
    kStyleLightBlueTop = 6,
};

struct BigMessageHud {
    // CHud::m_BigMessage (0xBAACC0, 7 x 128 bytes); m_LastBigMessage (0xBAA940) is not kept.
    std::array<std::array<GxtChar, 128>, 7> text{};
    std::array<float, 7> inUse{}; // BigMessageInUse (0xBAA3DC)
    std::array<float, 7> alpha{}; // BigMessageAlpha (0xBAA3A4)
    std::array<float, 7> x{};     // BigMessageX (0xBAA3C0)
    float successY{};             // 0xBAB218, first set under the guard bit 0xBAB21C
    bool successYSet{};
    // The side effects of DrawMissionTitle's first frame: m_ZoneState and m_ZoneFadeTimer
    // (0xBAA930, 0xBAA934) are zeroed and CHud::SetHelpMessage(null, quick) clears the help box.
    bool clearHelpRequested{};
    bool resetZoneNameRequested{};
};

// CHud::SetBigMessage (0x588FC0): copies `message` (zero terminated, at most 128 characters) when
// the style is not in use. Style 5 also keeps m_LastBigMessage; the timers it resets
// (0xBAA398, 0xBAB1E0) belong to the odd-job text and are not ported.
SA_CORE_API void SetBigMessage(BigMessageHud& hud, const GxtChar* message, std::uint16_t style);

// CHud::DrawSuccessFailedMessage (0x58C6A0).
SA_CORE_API void DrawSuccessFailedMessage(DrawList& list, Font& font, const Screen& screen, BigMessageHud& hud,
                                          float timeStep);
// CHud::DrawMissionTitle (0x58D240).
SA_CORE_API void DrawMissionTitle(DrawList& list, Font& font, const Screen& screen, BigMessageHud& hud,
                                  float timeStep);

} // namespace sa::ui
