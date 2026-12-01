#pragma once

#include "Font.h"
#include "SaCoreExport.h"
#include "UiDraw.h"

#include <cstdint>

// The 2D parts of a cutscene as gta_sa.exe 1.0 US draws them: CCamera's widescreen borders,
// the fade rectangle and CHud::DrawSubtitles (0x58C250, from the disassembly).
namespace sa::ui {

// CCamera::GetScreenRect (0x50AB50) with ProcessWideScreenOn's 30 percent (0x50B890): the part
// of the screen between the borders.
SA_CORE_API Rect WideScreenRect(const Screen& screen);
// CCamera::DrawBordersForWideScreen (0x514860): black bars above and below that rect.
SA_CORE_API void DrawBordersForWideScreen(DrawList& list, const Screen& screen);
// CCamera's fade (CDraw::FadeValue) over the whole screen in the fade colour (black).
SA_CORE_API void DrawFade(DrawList& list, const Screen& screen, std::uint8_t value);

struct SubtitleState {
    bool wideScreen{};         // TheCamera.m_bWideScreenOn
    bool showSubtitles{true};  // FrontEndMenuManager.m_bShowSubtitles (+0x44)
    bool cutsceneRunning{};    // CCutsceneMgr::ms_running
    bool shownInWideScreen{};  // 0xBAB214: the message was put up during widescreen
};
// CHud::DrawSubtitles for CHud::m_Message (the brief message; empty: nothing). Ported: the
// widescreen branch and the default branch of the normal screen; the script-formatted
// (0xA44B66) and vital-stats (0xBAB1DE) positions are not. A message left from widescreen is
// cleared (message[0] = 0) when widescreen ends, as the exe does.
SA_CORE_API void DrawSubtitles(DrawList& list, Font& font, const Screen& screen, GxtChar* message,
                               SubtitleState& state);

}
