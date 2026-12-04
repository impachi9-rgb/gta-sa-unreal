#pragma once
#include "SaCoreExport.h"
#include <cstdint>
#include <functional>
namespace sa {
// Command state; the caller synchronizes access across threads.
struct AudioStreamLifecycle {
    std::uint8_t initialized{}, active{}, stopRequested{};
    std::uint32_t thread{}, mutex{}, loader{}; // opaque host resources, zero loader is null
    std::int32_t length{}, activeTrack{}, playingTrack{};
};
enum class AudioStreamOperation { Resume = 1, Suspend, Wait, ReleaseLoader, DeleteMutex };
// Services observe state at entry. They must not throw or mutate this state. ReleaseLoader
// destroys and deallocates the host loader; handles and state are owned by the caller.
using AudioStreamService = std::function<void(AudioStreamOperation, std::uint32_t, std::uint32_t)>;
SA_CORE_API void DestroyAudioStream(AudioStreamLifecycle&, const AudioStreamService&); // 0x4F11E0
SA_CORE_API void StartAudioStream(AudioStreamLifecycle&, const AudioStreamService&); // 0x4F11F0
SA_CORE_API void PauseAudioStream(const AudioStreamLifecycle&, const AudioStreamService&); // 0x4F1200
SA_CORE_API void ResumeAudioStream(const AudioStreamLifecycle&, const AudioStreamService&); // 0x4F1210
SA_CORE_API void WaitForAudioStreamExit(const AudioStreamLifecycle&, const AudioStreamService&); // 0x4F1220
SA_CORE_API std::int32_t AudioStreamTrackLength(const AudioStreamLifecycle&); // 0x4F1550
SA_CORE_API std::int32_t AudioStreamActiveTrack(const AudioStreamLifecycle&); // 0x4F1560
SA_CORE_API std::int32_t AudioStreamPlayingTrack(const AudioStreamLifecycle&); // 0x4F1570
SA_CORE_API void StopAudioStreamTrack(AudioStreamLifecycle&); // 0x4F1580
SA_CORE_API void StopAudioStream(AudioStreamLifecycle&, const AudioStreamService&); // 0x4F1590
}
