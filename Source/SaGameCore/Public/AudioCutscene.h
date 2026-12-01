#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <string_view>

namespace sa {

// The CAEAudioHardware calls CAECutsceneTrackManager makes on the background stream channel.
// AudioEngine passes the real hardware; tests record the calls.
class SA_CORE_API AudioTrackHardware {
public:
    virtual ~AudioTrackHardware() = default;
    virtual std::int32_t GetTrackPlayTime() = 0;                                         // 0x4D8F60
    virtual void Service() = 0;                                                          // 0x4D9870
    virtual void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs,
                           std::uint8_t flags, bool bassActive, bool bassGrouped) = 0;   // 0x4D8F10
    virtual void StartTrackPlayback() = 0;                                               // 0x4D8F30
    virtual void StopTrack() = 0;                                                        // 0x4D8F50
    virtual void StopSound(std::int16_t channel, std::uint16_t slot) = 0;                // 0x4D88E0
    virtual void DisableBassEq() = 0;                                                    // 0x4D94D0
    virtual void SetChannelFlags(std::int16_t channel, std::uint16_t slot, std::int16_t flags) = 0; // 0x4D9500
    virtual void SetChannelVolume(std::int16_t channel, std::uint16_t slot, float volume) = 0;      // 0x4D8870
    virtual void SetChannelFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor) = 0; // 0x4D8960
};

// FindCutsceneAudioTrackId (0x5AFA50): the stream track of a cutscene, case-insensitive (table 0x8D0AA8), or -1.
SA_CORE_API std::int16_t FindCutsceneAudioTrackId(std::string_view cutsceneName);
// gBeatTrackLookup (0x8AE538): the stream track of a dance/lowrider beat track index (0..13).
SA_CORE_API std::int16_t BeatTrackId(std::int32_t index);

// CAECutsceneTrackManager (0x5B9630, 0x4DBE70..0x4DC130): cutscene and beat tracks on the
// background stream channel the radio also uses.
class SA_CORE_API AudioCutsceneTrackManager {
public:
    enum Status : std::int32_t { Preloading = 0, WaitingReady = 1, Ready = 2, Playing = 3, StopRequested = 4,
                                 StopSound = 5, Stop = 6, WaitingStop = 7, Off = 8 };
    // The executable spins on a waiting preload until the stream is ready; the port gives up after
    // this many services (a missing stream would otherwise hang the game).
    static constexpr std::int32_t kMaxWaitServices = 1000;

    bool Initialise(AudioTrackHardware& hardware, std::int16_t channel); // 0x5B9630
    // 0x4DC0E0: with wait, services until Ready (GetTrackPlayTime, Service, hardware Service).
    void PreloadCutsceneTrack(std::int16_t trackId, bool wait);
    void PlayPreloadedCutsceneTrack() { playRequest_ = true; paused_ = false; } // 0x4DBE70
    void StopCutsceneTrack();                                                    // 0x4DBE80
    void PauseTrack(bool pause) { paused_ = pause; }                             // 0x4DBF00
    bool IsCutsceneTrackActive() const { return status_ != Off; }                // 0x4DBEB0
    // GetCutsceneTrackStatus (0x4DBEC0): 0 none, 1 loading, 2 ready, 3 playing, 4 stopping.
    std::uint8_t GetCutsceneTrackStatus() const;
    // 0x4DBFB0. paused: CTimer::m_UserPause || m_CodePause, which CheckForPause (0x4DBF60) reads.
    void Service(std::int32_t trackPlayTime, bool paused);
    Status State() const { return status_; }
    std::int16_t TrackId() const { return static_cast<std::int16_t>(trackId_); }

private:
    void StartTrackPlayback();

    AudioTrackHardware* hardware_{};
    std::int16_t channel_{};
    bool playRequest_{};
    bool paused_{};
    Status status_{Off};
    std::int32_t trackId_{-1};      // m_nAudioTrackId (+0xC), sign-extended from the preload's int16
    std::uint32_t startOffsetMs_{}; // +0x14, always 0
    std::uint8_t trackFlags_{};     // +0x1C, always 0
};

}
