// The loading screens (LoadingScreen.h, docs/notes/loading-screen.ru.md): CLoadingScreen as
// WinMain runs it around the front end. The exe draws each screen frame itself while it loads
// on the same thread and waits for the vertical blank after each one (Ps::psCameraShowRaster
// 0x745240 asks for it while m_bActive is set); here the frames are queued and shown one per
// refresh of -SaLoadingScreenHz (60 by default), the game paused until the last one is shown.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "LoadingScreen.h"
#include "SaShaderWarmup.h"
#include "SaWorldStreamer.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SaAudio.h"
#include "SaInterface.h"
#include "SaLoadingWarmup.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaLoadingScreen, Log, All);

namespace {

// RsTimer (0x619410): the milliseconds of the platform's clock.
std::uint32_t RsTimerMs()
{
    return static_cast<std::uint32_t>(FPlatformTime::Cycles64() * FPlatformTime::GetSecondsPerCycle64() * 1000.0);
}

}

double ASaBootstrapGameMode::LoadingScreenFramePeriod() const
{
    // The exe shows each loading screen frame at the monitor's next vertical blank: the display's
    // refresh rate (60 when the platform cannot tell), or -SaLoadingScreenHz=.
    static TSaPerRunOnce<double> HzOnce;
    const double Hz = HzOnce.Get([] {
        double Rate = FPlatformMisc::GetMaxRefreshRate();
        Rate = Rate >= 24.0 ? Rate : 60.0;
        FParse::Value(SaCommandLine(), TEXT("SaLoadingScreenHz="), Rate);
        Rate = FMath::Clamp(Rate, 1.0, 1000.0);
        UE_LOG(LogSaLoadingScreen, Display, TEXT("Loading screen: %.0f frames a second (the display's refresh rate or -SaLoadingScreenHz)."), Rate);
        return Rate;
    });
    return 1.0 / Hz;
}

std::uint32_t ASaBootstrapGameMode::LoadingScreenClockAfterQueue() const
{
    // The exe's RsTimer when the next call runs: after the queued frames have been shown.
    return RsTimerMs() + static_cast<std::uint32_t>(LoadingFrames.Num() * LoadingScreenFramePeriod() * 1000.0);
}

void ASaBootstrapGameMode::QueueLoadingFrames(const std::vector<sa::LoadingScreenFrame>& Frames)
{
    for (const sa::LoadingScreenFrame& Frame : Frames)
    {
        LoadingFrames.Add(Frame);
    }
}

void ASaBootstrapGameMode::StartLoadingScreen()
{
    // The world's meshes load from the title on, behind the main menu
    // (FSaWorldStreamer::StartPreload); the loading screen after the menu waits for the rest.
    if (Streamer && !SaRunParam(TEXT("SaNoPreload")))
    {
        Streamer->StartPreload();
    }
    if (!Interface || FParse::Param(SaCommandLine(), TEXT("SaNoLoadingScreen")))
    {
        return;
    }
    // WinMain's state 5 after the logo videos (0x748C21): CLoadingScreen::Init(true, false) with
    // LoadSplashes - srand(QueryPerformanceCounter's low part) reseeds the game's rand(), as in
    // the exe - then DoPCTitleFadeIn. State 6 (0x748C65) asks for the menu next frame and runs
    // DoPCTitleFadeOut (0x748C9A) first: the title is shown once, before the main menu opens;
    // leaving the menu goes straight to the chunks (LoadingScreenAfterFrontend).
    const std::uint32_t Seed = static_cast<std::uint32_t>(FPlatformTime::Cycles64());
    Loading.Init(true, false, Seed, Random, RsTimerMs());
    std::vector<sa::LoadingScreenFrame> Frames;
    Loading.DoPCTitleFadeIn(RsTimerMs(), Frames);
    QueueLoadingFrames(Frames);
    const std::int32_t FadeInFrames = static_cast<std::int32_t>(Frames.size());
    Frames.clear();
    Loading.DoPCTitleFadeOut(LoadingScreenClockAfterQueue(), Frames);
    QueueLoadingFrames(Frames);
    const std::int32_t FadeOutFrames = static_cast<std::int32_t>(Frames.size());
    for (std::size_t Slot = 0; Slot < Interface->LoadingTextures.size(); ++Slot)
    {
        const std::int32_t Splash = Loading.Splashes()[Slot];
        Interface->LoadingTextures[Slot] = Splash == -2 ? sa::ui::kLoadingTitle
            : Splash >= 0 ? sa::ui::kLoadingSplashFirst + Splash : sa::ui::kNoTexture;
    }
    FString Names;
    for (const std::int32_t Splash : Loading.Splashes())
    {
        Names += Splash == -2 ? TEXT(" title_pc_US") : FString::Printf(TEXT(" loadsc%d"), Splash);
    }
    UE_LOG(LogSaLoadingScreen, Display,
        TEXT("Loading screen: init (rand seed %u), splashes%s; title fade in %d frames, title fade out %d frames before the menu."),
        Seed, *Names, FadeInFrames, FadeOutFrames);
    // The exe draws the title at once (state 5); Unreal draws a frame before the first Tick.
    TickLoadingScreen(0.f);
}

void ASaBootstrapGameMode::LoadingScreenAfterFrontend()
{
    if (!Loading.Active())
    {
        return;
    }
    // WinMain's state 7 as the front end closes (0x748CE1), state 8: the game's initialisation
    // behind the screen, whose LoadingScreen calls (CGame::Init1..3, CFileLoader::LoadLevel,
    // Game::TheGame's "Starting Game") each count a chunk. The title faded out before the menu
    // (StartLoadingScreen), and m_bFadeInNextSplashFromBlack stays set, so the first splash
    // change brings loadsc<n> in from black. The port has loaded the world behind the menu, so
    // its chunks come as fast as the screen takes them; the exe counts 140 before it fades to
    // black and shuts the screen down.
    LoadingAfterFrontendStart = FPlatformTime::Seconds();
    LoadingWarmupHeldFrames = 0;
    if (!SaRunParam(TEXT("SaNoLoadingWarmup")))
    {
        // The exe's chunks come as its loading goes; the port's warm-up is the preload and the
        // PSO compiles (docs/notes/loading-warmup.ru.md), and the chunks follow its progress: the
        // bar shows it, a splash changes every 5 s as in the exe, and the game's first frame comes
        // when the warm-up is done (or after -SaLoadingWarmupMax= seconds).
        LoadingWarmupMax = 120.0;
        FParse::Value(SaCommandLine(), TEXT("SaLoadingWarmupMax="), LoadingWarmupMax);
        LoadingWarmupMax = FMath::Max(LoadingWarmupMax, 0.0);
        bLoadingWarmupPaced = true;
        bLoadingPreloadDone = false;
        bLoadingWarmupDone = false;
        LoadingChunksAtFrontend = Loading.ChunksLoaded();
        const SaLoadingWarmup::FWorkLeft Left = SaLoadingWarmup::Sample(Streamer.Get());
        UE_LOG(LogSaLoadingScreen, Display,
            TEXT("Loading screen: after the front end, the chunks follow the warm-up (at most %.0f s; -SaNoLoadingWarmup for all at once); %s."),
            LoadingWarmupMax, *Left.Describe());
        PaceLoadingChunks();
        return;
    }
    std::vector<sa::LoadingScreenFrame> Frames;
    int32 Chunks = 0;
    int32 TitleFrames = 0;
    while (Loading.Active() && Chunks < 1000)
    {
        Frames.clear();
        Loading.Chunk(LoadingScreenClockAfterQueue(), Frames);
        for (const sa::LoadingScreenFrame& Frame : Frames)
        {
            // A chunk sooner than 5.5 s after Init redraws the faded title (DisplayPCScreen).
            TitleFrames += Frame.splash == 0 ? 1 : 0;
        }
        QueueLoadingFrames(Frames);
        ++Chunks;
    }
    UE_LOG(LogSaLoadingScreen, Display,
        TEXT("Loading screen: after the front end, %d chunks, %d frames queued, %d of them the faded title."),
        Chunks, LoadingFrames.Num(), TitleFrames);
    bLoadingHoldsForPreload = true;
}

void ASaBootstrapGameMode::PaceLoadingChunks()
{
    if (!bLoadingWarmupPaced || !Loading.Active())
    {
        return;
    }
    // Each wait is logged with its measured time once it ends; the whole is bounded.
    const double Elapsed = FPlatformTime::Seconds() - LoadingAfterFrontendStart;
    const SaLoadingWarmup::FWorkLeft Left = SaLoadingWarmup::Sample(Streamer.Get());
    if (!bLoadingPreloadDone && !Left.bPreloadPending)
    {
        bLoadingPreloadDone = true;
        UE_LOG(LogSaLoadingScreen, Display, TEXT("Loading warm-up: the preload (%d of %d) done %.2f s after the front end."),
            Left.PreloadLoaded, Left.PreloadRequested, Elapsed);
    }
    if (!bLoadingWarmupDone && bLoadingPreloadDone && !Left.PsoPending())
    {
        bLoadingWarmupDone = true;
        UE_LOG(LogSaLoadingScreen, Display, TEXT("Loading warm-up: the PSO compiles done %.2f s after the front end; %s."),
            Elapsed, *Left.Describe());
    }
    if (!bLoadingWarmupDone && Elapsed > LoadingWarmupMax)
    {
        bLoadingWarmupDone = true;
        UE_LOG(LogSaLoadingScreen, Warning, TEXT("Loading warm-up: not done after %.0f s (-SaLoadingWarmupMax), the game goes on; left: %s."),
            LoadingWarmupMax, *Left.Describe());
    }
    // The exe's 140th chunk fades the screen out and shuts it down; until the warm-up is done the
    // chunks stop one short of it. The preload is 95 % of the bar, the PSO compiles the rest.
    constexpr int32 kLastBeforeEnd = sa::LoadingScreen::kChunks - 1;
    int32 Target = kLastBeforeEnd;
    if (!bLoadingWarmupDone)
    {
        const double Preload = Left.PreloadRequested > 0 ? static_cast<double>(Left.PreloadLoaded) / Left.PreloadRequested : 1.0;
        const double Progress = bLoadingPreloadDone ? 0.95 : 0.95 * FMath::Clamp(Preload, 0.0, 1.0);
        Target = FMath::Min(kLastBeforeEnd, FMath::FloorToInt32(Progress * kLastBeforeEnd));
    }
    std::vector<sa::LoadingScreenFrame> Frames;
    for (int32 Guard = 0; Loading.Active() && Guard < 1000 && (bLoadingWarmupDone || Loading.ChunksLoaded() < Target); ++Guard)
    {
        Frames.clear();
        Loading.Chunk(LoadingScreenClockAfterQueue(), Frames);
        QueueLoadingFrames(Frames);
    }
    if (!Loading.Active())
    {
        // The exe's 140th chunk shut the screen down: the same count of LoadingScreen calls after
        // the front end as the unpaced path logs.
        UE_LOG(LogSaLoadingScreen, Display,
            TEXT("Loading screen: after the front end, %d chunks, paced by the warm-up over %.2f s."),
            Loading.ChunksLoaded() - LoadingChunksAtFrontend, Elapsed);
    }
}

void ASaBootstrapGameMode::ShowLoadingFrame(const sa::LoadingScreenFrame& Frame)
{
    // DisplayPCScreen (0x590220) passes the tune's volume to CAudioEngine::ServiceLoadingTune on
    // the frames of a fade from or to black; the others leave the tune alone.
    if (Audio && Frame.loadingTuneVolume >= 0.f)
    {
        Audio->ServiceLoadingTune(Frame.loadingTuneVolume);
    }
    if (Interface)
    {
        Interface->LoadingFrame = Frame;
    }
}

bool ASaBootstrapGameMode::TickLoadingScreen(float DeltaSeconds)
{
    PaceLoadingChunks();
    if (LoadingFrames.Num() == 0)
    {
        if (Interface && Interface->LoadingFrame)
        {
            Interface->LoadingFrame.Reset();
            SaShaderWarmup::LoadingScreenDone();
            UE_LOG(LogSaLoadingScreen, Display,
                TEXT("Loading screen: shown, %d splash changes, %d frames held for the preload, %d for the warm-up; the game goes on (%.2f s after the front end)."),
                LoadingSplashChanges, LoadingPreloadHeldFrames, LoadingWarmupHeldFrames,
                LoadingAfterFrontendStart > 0.0 ? FPlatformTime::Seconds() - LoadingAfterFrontendStart : 0.0);
            bLoadingWarmupPaced = false;
            LoadingAfterFrontendStart = 0.0;
        }
        return false;
    }
    // One frame per refresh; the first frame of a queue shows at once.
    const double Period = LoadingScreenFramePeriod();
    if (Interface && Interface->LoadingFrame)
    {
        LoadingFrameAccumulator += DeltaSeconds;
        while (LoadingFrameAccumulator >= Period && LoadingFrames.Num() > 0)
        {
            // The exe's chunks took the time its loading took; the port's come at once, so the
            // screen stays on a fully shown splash while the preload still runs.
            const sa::LoadingScreenFrame& Front = LoadingFrames[0];
            // Between two chunks the exe's screen keeps its last drawn frame.
            if (bLoadingWarmupPaced && Loading.Active() && LoadingFrames.Num() == 1)
            {
                LoadingFrameAccumulator = 0.0;
                ++LoadingWarmupHeldFrames;
                break;
            }
            if (bLoadingHoldsForPreload && Front.splash > 0 && !Front.fading && Streamer && Streamer->IsPreloadPending())
            {
                LoadingFrameAccumulator = 0.0;
                ++LoadingPreloadHeldFrames;
                break;
            }
            LoadingFrameAccumulator -= Period;
            const sa::LoadingScreenFrame Shown = LoadingFrames[0];
            LoadingFrames.RemoveAt(0, 1, EAllowShrinking::No);
            if (LoadingFrames.Num() > 0)
            {
                ShowLoadingFrame(LoadingFrames[0]);
            }
            if (LoadingFrames.Num() > 0 && LoadingFrames[0].splash != Shown.splash && LoadingFrames[0].splash > 0)
            {
                ++LoadingSplashChanges;
                UE_LOG(LogSaLoadingScreen, Display, TEXT("Loading screen: splash %d, bar %.1f%%."),
                    LoadingFrames[0].splash, LoadingFrames[0].percentLoaded);
            }
        }
    }
    else
    {
        LoadingFrameAccumulator = 0.0;
    }
    if (LoadingFrames.Num() == 0)
    {
        return TickLoadingScreen(0.f);
    }
    if (Interface && !Interface->LoadingFrame)
    {
        ShowLoadingFrame(LoadingFrames[0]);
        // A queue that starts on a splash (the front end took more than 5.5 s, so no chunk redrew
        // the faded title) changes from the title shown before it (bug 303).
        if (LoadingFrames[0].splash > 0)
        {
            ++LoadingSplashChanges;
            UE_LOG(LogSaLoadingScreen, Display, TEXT("Loading screen: splash %d, bar %.1f%%."),
                LoadingFrames[0].splash, LoadingFrames[0].percentLoaded);
        }
    }
    return true;
}
