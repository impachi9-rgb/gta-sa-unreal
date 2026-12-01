// The cutscene's dialogue track: CCutsceneMgr's CAudioEngine calls (Cutscene.h,
// CutsceneManager::Audio) bound to the game mode's audio engine. docs/notes/cutscene-audio.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaCutscene.h"

#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaCutsceneAudio, Log, All);

namespace
{
const TCHAR* TrackStatusName(uint8 Status)
{
    // CAudioEngine::GetCutsceneTrackStatus (0x4DBEC0).
    switch (Status)
    {
    case 1: return TEXT("loading");
    case 2: return TEXT("ready");
    case 3: return TEXT("playing");
    case 4: return TEXT("stopping");
    default: return TEXT("off");
    }
}
}

void ASaBootstrapGameMode::BindCutsceneAudio()
{
    if (!CutscenePlayer)
    {
        return;
    }
    // Audio may be gone when the hooks run (EndPlay shuts it down before the cutscene clears).
    auto Engine = [this]() -> sa::AudioEngine*
    {
        return Audio && Audio->Initialised() ? &Audio->Core() : nullptr;
    };
    auto NoEngine = []
    {
        static TSaPerRun<bool> Logged;
        if (!Logged)
        {
            Logged = true;
            UE_LOG(LogSaCutsceneAudio, Warning, TEXT("Cutscene audio: no audio engine (-SaNoAudio or no AUDIO folder); the cutscene plays silent."));
        }
    };
    sa::CutsceneManager::Audio Hooks;
    Hooks.preloadCutsceneTrack = [this, Engine, NoEngine](std::int16_t TrackId, bool Wait)
    {
        sa::AudioEngine* Core = Engine();
        if (!Core)
        {
            NoEngine();
            return;
        }
        const double Start = FPlatformTime::Seconds();
        Core->PreloadCutsceneTrack(TrackId, Wait);
        const uint8 Status = Core->GetCutsceneTrackStatus();
        CutsceneTrackStatus = Status;
        if (Wait && Status != 2)
        {
            // The executable would spin until the stream is ready; the port gives up after
            // AudioCutsceneTrackManager::kMaxWaitServices services.
            UE_LOG(LogSaCutsceneAudio, Warning, TEXT("Cutscene track %d: not ready after the waiting preload (%s, stream %d)."),
                TrackId, TrackStatusName(Status), Core->Hardware().GetTrackPlayTime());
            return;
        }
        UE_LOG(LogSaCutsceneAudio, Display, TEXT("Cutscene track %d preloaded: %s in %.0f ms."), TrackId,
            TrackStatusName(Status), (FPlatformTime::Seconds() - Start) * 1000.0);
    };
    Hooks.disableEffectsLoading = [Engine]
    {
        if (sa::AudioEngine* Core = Engine())
        {
            Core->Hardware().DisableEffectsLoading(); // CAudioEngine::DisableEffectsLoading (0x506E80)
        }
    };
    Hooks.enableEffectsLoading = [Engine]
    {
        if (sa::AudioEngine* Core = Engine())
        {
            Core->Hardware().EnableEffectsLoading(); // 0x506E90
        }
    };
    Hooks.disableAllPedSpeech = [Engine]
    {
        if (sa::AudioEngine* Core = Engine())
        {
            Core->Speech().allSpeechDisabled = true; // CAEPedSpeechAudioEntity::DisableAllPedSpeech (0x4E3EB0)
        }
    };
    Hooks.enableAllPedSpeech = [Engine]
    {
        if (sa::AudioEngine* Core = Engine())
        {
            Core->Speech().allSpeechDisabled = false; // 0x4E3EC0
        }
    };
    Hooks.playPreloadedCutsceneTrack = [this, Engine]
    {
        if (sa::AudioEngine* Core = Engine())
        {
            Core->PlayPreloadedCutsceneTrack();
            UE_LOG(LogSaCutsceneAudio, Display, TEXT("Cutscene track %d: play requested (%s)."), Core->Cutscene().TrackId(),
                TrackStatusName(Core->GetCutsceneTrackStatus()));
        }
    };
    Hooks.stopCutsceneTrack = [this, Engine](bool Wait)
    {
        sa::AudioEngine* Core = Engine();
        if (!Core)
        {
            return;
        }
        const uint8 Before = Core->GetCutsceneTrackStatus();
        Core->StopCutsceneTrack(Wait);
        CutsceneTrackStatus = Core->GetCutsceneTrackStatus();
        UE_LOG(LogSaCutsceneAudio, Display, TEXT("Cutscene track %d stopped: %s -> %s."), Core->Cutscene().TrackId(),
            TrackStatusName(Before), TrackStatusName(CutsceneTrackStatus));
    };
    CutscenePlayer->SetAudio(MoveTemp(Hooks));
}

void ASaBootstrapGameMode::TickCutsceneAudio()
{
    // After CAudioEngine::Service: the status the cutscene track manager reached this step.
    if (!Audio || !Audio->Initialised())
    {
        return;
    }
    sa::AudioEngine& Core = Audio->Core();
    const uint8 Status = Core.GetCutsceneTrackStatus();
    const int32 CutsceneMs = CutscenePlayer && CutscenePlayer->IsRunning() ? CutscenePlayer->TimeInMilliseconds() : -1;
    if (Status != CutsceneTrackStatus)
    {
        UE_LOG(LogSaCutsceneAudio, Display, TEXT("Cutscene track %d: %s -> %s at cutscene time %d ms."),
            Core.Cutscene().TrackId(), TrackStatusName(CutsceneTrackStatus), TrackStatusName(Status), CutsceneMs);
        CutsceneTrackStatus = Status;
        CutsceneTrackSyncLogAt = 0.0;
    }
    // -SaCutsceneAudioSync: every 5 s of real time while the track plays, the stream's play time
    // against the cutscene clock. The cutscene clock runs on the game's time step and is never
    // set from the track (as in the executable); this measures how far they drift. Reading the
    // play time updates the stream channel's estimate as the next Service would.
    const bool bSyncLog = SaRunParam(TEXT("SaCutsceneAudioSync"));
    if (!bSyncLog || Status != 3 || CutsceneMs < 0)
    {
        return;
    }
    const double Now = FPlatformTime::Seconds();
    if (CutsceneTrackSyncLogAt == 0.0 || Now >= CutsceneTrackSyncLogAt)
    {
        CutsceneTrackSyncLogAt = Now + 5.0;
        const int32 TrackMs = Core.Hardware().GetTrackPlayTime();
        UE_LOG(LogSaCutsceneAudio, Display, TEXT("Cutscene track %d sync: track %d ms, cutscene %d ms, track - cutscene %+d ms."),
            Core.Cutscene().TrackId(), TrackMs, CutsceneMs, TrackMs - CutsceneMs);
    }
}
