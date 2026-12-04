// Adapted from Almamu/gtasa-pc-matching, src/Game/Audio/AEStreamThread.cpp/.h
// (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b. Also consulted
// gta-reversed@7beed6d04dc4a113dcce06e096c1d432882896de,
// source/game_sa/Audio/AEStreamThread.cpp. docs/notes/audio_stream_lifecycle.ru.md.
#include "AudioStreamLifecycle.h"
namespace sa {
void DestroyAudioStream(AudioStreamLifecycle& s, const AudioStreamService& service) {
    service(AudioStreamOperation::DeleteMutex, s.mutex, 0);
}
void StartAudioStream(AudioStreamLifecycle& s, const AudioStreamService& service) {
    s.active = 1;
    service(AudioStreamOperation::Resume, s.thread, 0);
}
void PauseAudioStream(const AudioStreamLifecycle& s, const AudioStreamService& service) {
    service(AudioStreamOperation::Suspend, s.thread, 0);
}
void ResumeAudioStream(const AudioStreamLifecycle& s, const AudioStreamService& service) {
    service(AudioStreamOperation::Resume, s.thread, 0);
}
void WaitForAudioStreamExit(const AudioStreamLifecycle& s, const AudioStreamService& service) {
    service(AudioStreamOperation::Wait, s.thread, 0xFFFFFFFFu);
}
std::int32_t AudioStreamTrackLength(const AudioStreamLifecycle& s) { return s.length; }
std::int32_t AudioStreamActiveTrack(const AudioStreamLifecycle& s) { return s.activeTrack; }
std::int32_t AudioStreamPlayingTrack(const AudioStreamLifecycle& s) { return s.playingTrack; }
void StopAudioStreamTrack(AudioStreamLifecycle& s) { s.stopRequested = 1; }
void StopAudioStream(AudioStreamLifecycle& s, const AudioStreamService& service) {
    s.active = 0;
    if (s.initialized && s.loader) service(AudioStreamOperation::ReleaseLoader, s.loader, 0);
    s.initialized = 0;
}
}
