#include "LoadingScreen.h"

#include "Weather.h"

#include <bit>

namespace sa {
namespace {

// RsTimer() (milliseconds, unsigned through a signed fild with 2^32 added) times 0.001 (0x858CDC).
float Seconds(std::uint32_t clockMs) {
    float value = static_cast<float>(static_cast<std::int32_t>(clockMs));
    if (static_cast<std::int32_t>(clockMs) < 0) {
        value = value + 4294967296.0f; // 0x858C54
    }
    return value * std::bit_cast<float>(0x3A83126Fu);
}

}

void LoadingScreen::Display(std::vector<LoadingScreenFrame>& frames, std::uint32_t, float tune) {
    LoadingScreenFrame f;
    f.splash = currentSplash;
    f.fading = fading;
    f.fadeInFromBlack = fadeInFromBlack;
    f.fadeOutToBlack = fadeOutToBlack;
    f.readyToDelete = readyToDelete;
    f.fadeAlpha = fadeAlpha;
    f.percentLoaded = percentLoaded;
    f.legalScreen = legalScreen;
    f.loadingTuneVolume = tune;
    frames.push_back(f);
}

void LoadingScreen::Init(bool, bool reloadDisabled, std::uint32_t seed, CrtRandom& random, std::uint32_t clockMs) {
    if (active_) {
        return;
    }
    if (!reloadDisabled) {
        // CLoadingScreen::LoadSplashes(false, 0) (0x5900B0): srand(QueryPerformanceCounter's low
        // part), then the order of loadsc0..14: slot 0 keeps index 0, every later slot takes
        // ftol((rand() & 0xFFFF) * (1 / 32768) * (count left)) of the indices left.
        random.Seed(seed);
        std::array<std::int32_t, 15> left{};
        for (std::int32_t i = 0; i < 15; ++i) {
            left[static_cast<std::size_t>(i)] = i;
        }
        std::array<std::int32_t, 15> order{};
        std::int32_t last = 14;
        for (std::int32_t slot = 0; slot < 15; ++slot) {
            std::int32_t index = 0;
            if (slot != 0) {
                const float r = static_cast<float>(random.Next() & 0xFFFF) * std::bit_cast<float>(0x38000000u);
                index = static_cast<std::int32_t>(r * static_cast<float>(last + 1));
            }
            order[static_cast<std::size_t>(slot)] = left[static_cast<std::size_t>(index)];
            for (std::int32_t i = index; i < last; ++i) {
                left[static_cast<std::size_t>(i)] = left[static_cast<std::size_t>(i) + 1];
            }
            last = last - 1;
        }
        // 0x590179: the last slot takes the first index left; slots 0..6 are used.
        order[14] = left[0];
        splashes_[0] = -2; // title_pc_US
        for (std::size_t slot = 1; slot < splashes_.size(); ++slot) {
            splashes_[slot] = order[slot];
        }
    }
    currentSplash = -1;
    timeSinceLastScreen = Seconds(clockMs);
    active_ = true;
}

void LoadingScreen::DoPCTitleFadeIn(std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames) {
    // 0x590860: the title from black over 50 frames, then opaque.
    fadeInFromBlack = true;
    currentSplash = 0;
    fading = true;
    for (std::uint32_t i = 0; i < 50; ++i) {
        fadeAlpha = static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<float>(i) * 5.0f));
        Display(frames, clockMs);
    }
    fadeAlpha = 0xFF;
    Display(frames, clockMs);
    fading = false;
}

void LoadingScreen::DoPCTitleFadeOut(std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames) {
    // 0x590990: 200 frames of the title, then 50 to black; m_bFading stays set.
    fadeInFromBlack = true;
    currentSplash = 0;
    fading = true;
    for (std::int32_t i = 200; i != 0; --i) {
        fadeAlpha = 0xFF;
        Display(frames, clockMs);
    }
    for (std::int32_t i = 50; i != 0; --i) {
        fadeAlpha = static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<float>(i) * 5.0f));
        Display(frames, clockMs);
    }
    fadeInFromBlack = true;
}

void LoadingScreen::DoPCScreenChange(bool lastOne, std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames) {
    // 0x590AC0.
    fading = true;
    if (!lastOne) {
        currentSplash = currentSplash + 1;
    } else {
        fadeOutToBlack = true;
    }
    for (std::int32_t i = 20; i != 0; --i) {
        fadeAlpha = 0;
        Display(frames, clockMs);
    }
    for (std::uint32_t i = 0; i < 50; ++i) {
        fadeAlpha = static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<float>(i) * 5.0f));
        float tune = -1.0f;
        if (lastOne || fadeInFromBlack) {
            // CAudioEngine::ServiceLoadingTune: (255 - alpha) / 255 while it fades to black.
            tune = fadeOutToBlack ? (255.0f - static_cast<float>(fadeAlpha)) * std::bit_cast<float>(0x3B808081u)
                                  : 1.0f;
        }
        Display(frames, clockMs, tune);
    }
    fadeAlpha = 0xFF;
    Display(frames, clockMs);
    fadeInFromBlack = false;
    fading = false;
    if (lastOne) {
        Shutdown();
    }
}

void LoadingScreen::Chunk(std::uint32_t clockMs, std::vector<LoadingScreenFrame>& frames) {
    // CLoadingScreen::NewChunkLoaded (0x590D00).
    if (!active_) {
        return;
    }
    numChunksLoaded_ = numChunksLoaded_ + 1;
    if (chunkBarAppeared != -1) {
        percentLoaded = static_cast<float>(numChunksLoaded_ - chunkBarAppeared) * 100.0f /
                        static_cast<float>(kChunks - chunkBarAppeared);
    }
    const float now = Seconds(clockMs);
    if (numChunksLoaded_ == kChunks) {
        DoPCScreenChange(true, clockMs, frames);
        return;
    }
    const float wait = currentSplash == 0 ? 5.5f : 5.0f; // 0x859B4C, 0x858C80
    if (now - timeSinceLastScreen < wait) {
        Display(frames, clockMs);
        return;
    }
    DoPCScreenChange(false, clockMs, frames);
    timeSinceLastScreen = now;
    if (chunkBarAppeared == -1) {
        chunkBarAppeared = numChunksLoaded_;
    }
}

void LoadingScreen::Shutdown() {
    // 0x58FF10 / the end of DoPCScreenChange(true): the splashes are deleted.
    active_ = false;
    splashes_ = {-1, -1, -1, -1, -1, -1, -1};
}

bool LoadingBarCalled(const LoadingScreenFrame& f) {
    return f.splash > 0 && (!f.fading || f.splash != 1);
}

bool LoadingBarDrawn(const LoadingScreenFrame& f) {
    return !f.legalScreen && f.percentLoaded > 0.0f && f.percentLoaded < 100.0f;
}

LoadingBarGeometry LoadingBar(const ui::Screen& screen) {
    // RenderLoadingBar (0x5903B5): at PC 24 every product rounds to a float.
    const float scaleX = static_cast<float>(screen.width) * std::bit_cast<float>(0x3ACCCCCDu);   // 1/640
    const float scaleY = static_cast<float>(screen.height) * std::bit_cast<float>(0x3B124925u);  // 1/448
    LoadingBarGeometry g;
    g.x = 50.0f * scaleX;
    g.y = static_cast<float>(screen.height) - scaleY * 40.0f;
    g.width = static_cast<std::uint16_t>(static_cast<std::int32_t>(scaleX * 180.0f));
    g.height = static_cast<std::uint8_t>(static_cast<std::int32_t>(scaleY * 10.0f));
    return g;
}

void DrawLoadingScreenFrame(const LoadingScreenFrame& f, const ui::Screen& screen,
                            const std::array<std::int32_t, 7>& textures, ui::DrawList& list) {
    // RenderSplash (0x58FF60): CRect(-5, H + 5, W + 5, -5) in memory order, white.
    const ui::Rect rect{-5.0f, -5.0f, static_cast<float>(screen.width + 5), static_cast<float>(screen.height + 5)};
    const auto texture = [&](std::int32_t slot) {
        // m_aSplashes holds seven sprites; a later slot reads past them (none is drawn here).
        return slot >= 0 && slot < static_cast<std::int32_t>(textures.size()) ? textures[static_cast<std::size_t>(slot)]
                                                                              : ui::kNoTexture;
    };
    const ui::Rgba white{255, 255, 255, 255};
    if (f.fading) {
        list.Sprite(texture(f.splash), rect, white);
        if (!f.fadeInFromBlack && !f.fadeOutToBlack) {
            // The previous splash over it, fading out.
            list.Sprite(texture(f.splash - 1), rect, {255, 255, 255, static_cast<std::uint8_t>(255 - f.fadeAlpha)});
        } else {
            const std::uint8_t a = f.fadeInFromBlack ? static_cast<std::uint8_t>(255 - f.fadeAlpha) : f.fadeAlpha;
            list.Rectangle(rect, {0, 0, 0, a});
        }
    } else if (!f.readyToDelete) {
        list.Sprite(texture(f.splash), rect, white);
    }
    if (LoadingBarCalled(f) && LoadingBarDrawn(f)) {
        const LoadingBarGeometry bar = LoadingBar(screen);
        list.BarChart(screen, bar.x, bar.y, bar.width, bar.height, f.percentLoaded, true,
                      ui::HudRgba(ui::kHudLightGray, 255));
    }
}

}
