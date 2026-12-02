#include "SaBootstrapGameMode.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaHelpBox,Log,All);

void ASaBootstrapGameMode::PrepareHelpBox()
{
    if (Interface)
    {
        Interface->HelpBlockers.cutsceneRunning=CutscenePlayer && CutscenePlayer->IsRunning();
        Interface->HelpBlockers.cutsceneProcessing=CutscenePlayer && CutscenePlayer->IsProcessing();
        if (!Interface->HelpStatValueOf)
            Interface->HelpStatValueOf=[this](uint16 Id) { return HelpBoxStatValue(Id); };
    }
}

void ASaBootstrapGameMode::FlushHelpBoxAudio()
{
    if (!Interface) return;
    const auto Events=Interface->Help.TakeAudioEvents();
    for (const auto Event:Events)
        UE_LOG(LogSaHelpBox,Display,TEXT("HelpBox: ReportFrontendAudioEvent 0x%02X (%d)."),Event,Event);
    if (Audio && !Events.empty()) Audio->MenuEvents(Events);
}
