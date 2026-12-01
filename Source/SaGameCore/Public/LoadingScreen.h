#pragma once

#include "SaCoreExport.h"
#include "UiDraw.h"

#include <array>
#include <cstdint>
#include <vector>

// The loading screens, from the gta_sa.exe 1.0 US disassembly (gta-reversed as the map of names):
// CLoadingScreen (0x58FF10..0x590D00) and LoadingScreen (0x53DED0). The exe draws them itself,
// one frame per call, while the game loads on the same thread: a chunk that arrives redraws the
// screen, a splash change draws 71 frames in a row. This class keeps the exe's statics and turns
// each of those calls into the frames it draws; the host shows them. docs/notes/loading-screen.ru.md.
namespace sa {

class CrtRandom;

// One DisplayPCScreen (0x590570): RenderSplash and, from the first loading splash on,
// RenderLoadingBar, with the statics as that frame saw them.
struct LoadingScreenFrame {
    std::int32_t splash{};              // m_currDisplayedSplash (0x8D093C): 0 the title, 1..6 loadsc
    bool fading{};                      // m_bFading (0xBAB31C)
    bool fadeInFromBlack{};             // m_bFadeInNextSplashFromBlack (0xBAB31E)
    bool fadeOutToBlack{};              // m_bFadeOutCurrSplashToBlack (0xBAB31F)
    bool readyToDelete{};               // m_bReadyToDelete (0xBAB33D)
    std::uint8_t fadeAlpha{};           // m_FadeAlpha (0xBAB320)
    float percentLoaded{};              // m_PercentLoaded (0xBAB330)
    bool legalScreen{};                 // m_bLegalScreen (0xBAB31D)
    // CAudioEngine::ServiceLoadingTune(volume) before this frame, when the exe calls it (< 0: no call).
    float loadingTuneVolume{-1.0f};
};

class SA_CORE_API LoadingScreen {
public:
    // CLoadingScreen::Init (0x5902B0) as WinMain's state 8 calls it (0x748C23): unless it is
    // already active, LoadSplashes (0x5900B0, srand(seed) with seed = QueryPerformanceCounter's
    // low part, then the splash order from rand()), m_currDisplayedSplash = 0 and the time of
    // the last screen. clockMs is RsTimer() (milliseconds).
    void Init(bool legalScreen, bool reloadDisabled, std::uint32_t seed, CrtRandom& random, std::uint32_t clockMs);
    // DoPCTitleFadeIn (0x590860, after Init at start-up) and DoPCTitleFadeOut (0x590990, as the
    // front end is left, WinMain's state 7): the title from black, the title to black.
    void DoPCTitleFadeIn(std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames);
    void DoPCTitleFadeOut(std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames);
    // LoadingScreen(msg1, msg2, msg3) (0x53DED0): the bar's messages (kept, the exe draws none)
    // and NewChunkLoaded (0x590D00). The frames it draws are appended.
    void Chunk(std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames);
    // CLoadingScreen::Shutdown (0x58FF10).
    void Shutdown();

    bool Active() const { return active_; }                       // m_bActive (0xBAB318)
    // The splash textures LoadSplashes set: -2 title_pc_US (slot 0), n for loadsc<n>; -1 none.
    const std::array<std::int32_t, 7>& Splashes() const { return splashes_; }
    std::int32_t ChunksLoaded() const { return numChunksLoaded_; }
    // The count of chunks at which the exe ends the screens (0x590D33): 140.
    static constexpr std::int32_t kChunks = 140;

    // Statics for tests and hosts.
    std::int32_t currentSplash{};
    std::int32_t chunkBarAppeared{-1};      // 0x8D0944
    float timeSinceLastScreen{};            // 0xBAB340, seconds
    float percentLoaded{};
    float timeBarAppeared{};                // 0xBAB338
    float pauseTime{};                      // 0xBAB32C
    bool fading{}, fadeInFromBlack{}, fadeOutToBlack{}, legalScreen{}, readyToDelete{};
    std::uint8_t fadeAlpha{};

private:
    void DoPCScreenChange(bool lastOne, std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames);
    void Display(std::vector<LoadingScreenFrame>& frames, std::uint32_t clockMs, float tune = -1.0f);
    bool active_{};
    std::int32_t numChunksLoaded_{-1};      // 0x8D0940
    std::array<std::int32_t, 7> splashes_{-1, -1, -1, -1, -1, -1, -1};
};

// DisplayPCScreen's condition for RenderLoadingBar: from the first loading splash on, not while
// the first fades in.
SA_CORE_API bool LoadingBarCalled(const LoadingScreenFrame& frame);
// RenderLoadingBar (0x590370): whether it draws the bar, and where (CSprite2d::DrawBarChart's
// x, y, width and height, HUD_COLOUR_LIGHT_GRAY, black border).
struct LoadingBarGeometry {
    float x{}, y{};
    std::uint16_t width{};
    std::uint8_t height{};
};
SA_CORE_API bool LoadingBarDrawn(const LoadingScreenFrame& frame);
SA_CORE_API LoadingBarGeometry LoadingBar(const ui::Screen& screen);

// RenderSplash (0x58FF60) and RenderLoadingBar (0x590370) of one frame into a draw list, for a
// screen of the given size. splashTextures are the sprites of Splashes() by slot.
SA_CORE_API void DrawLoadingScreenFrame(const LoadingScreenFrame& frame, const ui::Screen& screen,
    const std::array<std::int32_t, 7>& splashTextures, ui::DrawList& list);

}
