#pragma once

// The car radio of gta_sa.exe 1.0 US: the station track manager at 0x8CB6F8 (code 0x4E7F80 to
// 0x4EBF09), written from the executable's instructions.

#include "AudioHardware.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sa {

class AudioEngine;
class AudioUserTrackManager;
class CrtRandom;

// Station numbers as the executable uses them (0 the police scanner, 12 the player's own music,
// 13 the radio switched off).
namespace radio {
constexpr std::int8_t kInvalid = -1, kEmergency = 0, kPlaybackFm = 1, kKRose = 2, kKDst = 3, kBounceFm = 4,
                      kSfUr = 5, kRadioLosSantos = 6, kRadioX = 7, kCsr = 8, kKJah = 9, kMasterSounds = 10,
                      kTalk = 11, kUserTracks = 12, kOff = 13, kCount = 14;
}

// The radio bytes of a vehicle's audio settings (byte 0x1B the radio type, 0x1A the station,
// 0x06 the bass setting, dword 0x08 the bass factor). StopRadio writes the station back.
struct AudioVehicleRadioSettings {
    std::int8_t radioType{-1}; // -1 none, 0 civilian, 1 special, 2 unknown, 3 emergency
    std::int8_t radioStation{radio::kOff};
    std::int8_t bassSetting{};
    float bassFactor{};
};

// The globals of the rest of the game the radio reads.
struct AudioRadioWorld {
    std::uint8_t gameHours{};   // 0xB70153
    std::uint8_t gameDays{};    // 0xB70154
    std::uint8_t gameMonth{1};  // 0xB70155, 1..12
    std::int32_t currArea{};    // 0xB72914, the interior
    bool laRiotsActiveHere{};   // CGameLogic::LaRiotsActiveHere
    float cameraAverageSpeed{}; // 0xB6F14C
    bool widescreen{};          // 0xB6F065
    bool nextStationJustUp{};   // CPad::NextStationJustUp (0x5405B0)
    bool lastStationJustUp{};   // CPad::LastStationJustUp (0x5405E0)
    // Mouse wheel notches on the station buttons since the last frame, positive towards the next
    // station (bug 274). The executable holds the button down for the frame the wheel turned and
    // lets it go the frame after (CPad::UpdateMouse 0x53F3C0), so every notch reached
    // CheckForStationRetune as a release of its own at the frame rates the game was played at.
    // Service retunes once per notch; the wheel is not part of the two flags above. Deviation at
    // the port's own rate: docs/notes/audio.ru.md.
    std::int32_t stationWheelNotches{};
    bool trackSkipJustDown{};   // 0x4E7F20: the skip key pressed this frame and not the last
    bool cutsceneTrackActive{}; // CAudioEngine::GetCutsceneTrackStatus (0x507160) != 0
    AudioVehicleRadioSettings* playerVehicle{}; // 0x4F4ED0, null without a vehicle
    std::function<bool(std::int16_t weather, std::int32_t hours)> forecastWeather; // CWeather::ForecastWeather
    // CStats::GetStatValue (0x558E40); without it every stat reads as zero (a new game).
    std::function<float(std::uint16_t stat)> statValue;
};

// The engine services the radio calls. AudioEngine forwards them to its hardware; the
// comparison with the executable (tests/radio_comparison.cpp) records them instead.
class SA_CORE_API AudioRadioBackend {
public:
    virtual ~AudioRadioBackend() = default;
    virtual const AudioClock& Clock() = 0;
    virtual CrtRandom& Random() = 0;
    virtual void ReportFrontendAudioEvent(std::int32_t event) = 0;
    virtual void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs, std::uint8_t flags,
                           bool userTrack, bool nextUserTrack) = 0;
    virtual void StartTrackPlayback() = 0;
    virtual void StopTrack() = 0;
    virtual std::int32_t GetActiveTrackID() = 0;
    virtual std::int32_t GetPlayingTrackID() = 0;
    virtual std::int32_t GetTrackLengthMs() = 0;
    // The track skip on the user track station (0x4EBD9F) runs Service and the hardware's own
    // Service until the stream has stopped, reading the play time in between.
    virtual std::int32_t GetTrackPlayTime() = 0;
    virtual void ServiceHardware() = 0;
    virtual void SetBassSetting(AudioBassSetting setting, float gain) = 0;
    virtual void SetChannelVolume(std::int16_t channel, std::uint16_t slot, float volume) = 0;
    virtual void SetChannelFlags(std::int16_t channel, std::uint16_t slot, std::int16_t flags) = 0;
    virtual void SetChannelFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor) = 0;
    virtual float GetEffectsMasterScalingFactor() = 0;
    virtual float GetMusicMasterScalingFactor() = 0;
    // What UpdateRadioVolumes (0x4EA010) lowers the radio for (bug 236): the speech flag at
    // 0xB613E4 and the two mission audio slots. Without overrides there is no mission audio.
    virtual bool SpeechForceAudible() { return false; }
    virtual bool IsMissionAudioSampleFinished(std::uint8_t) { return true; }
    virtual std::int32_t GetMissionAudioEvent(std::uint8_t) { return -1; }
    // false for a slot without a position (GetMissionAudioPosition 0x5072E0 returned null).
    virtual bool GetMissionAudioPositionRelativeToCamera(std::uint8_t, Vector3&) { return false; }
};

// What DisplayRadioStationName (0x4E9E50) puts on screen this frame.
struct AudioRadioNameDisplay {
    bool shown{};          // nothing is drawn when false
    std::int8_t station{}; // the station whose name is drawn
    bool retuning{};       // HUD colour 8 instead of 6 while retunes are pending
};

// The radio track manager: chooses idents, adverts, DJ lines, intros, songs and outros for the
// station that plays and feeds them to the hardware's track stream.
class SA_CORE_API AudioRadioTrackManager {
public:
    AudioRadioTrackManager();
    ~AudioRadioTrackManager();
    AudioRadioTrackManager(const AudioRadioTrackManager&) = delete;
    AudioRadioTrackManager& operator=(const AudioRadioTrackManager&) = delete;

    // m_nRadioStatus (+0x68).
    enum class Mode : std::int32_t { Starting, WaitingToPlay, Playing, Stopping, StoppingSilenced,
                                     StoppingChannelsStopped, WaitingToStop, Stopped };
    // What a queued track is (+0x2C bytes of the settings).
    enum class TrackType : std::int8_t { Ident, Advert, DjBanter, Intro, Track, Outro, None, UserTrack };

    // The requested (+0x88) and active (+0xC4) settings: a queue of five tracks and the one the
    // stream plays.
    struct Settings {
        std::array<std::int32_t, 5> trackQueue{-1, -1, -1, -1, -1};
        std::int32_t currTrackId{-1};
        std::int32_t prevTrackId{-1};
        std::int32_t playTime{};
        std::int32_t trackLengthMs{};
        std::int8_t trackFlags{2};
        std::int8_t stationId{radio::kOff};
        std::int8_t bassSetting{};
        float bassGain{};
        std::array<TrackType, 5> trackTypes{TrackType::None, TrackType::None, TrackType::None, TrackType::None,
                                            TrackType::None};
        TrackType currTrackType{TrackType::None};
        TrackType prevTrackType{TrackType::None};
        std::array<std::int8_t, 5> trackIndices{-1, -1, -1, -1, -1};
        std::int8_t currTrackIdx{-1};
        std::int8_t prevTrackIdx{-1};
        void Reset(std::int8_t station = radio::kOff) { *this = Settings{}; stationId = station; }
        // The head of the queue becomes the previous track and the rest moves up (0x4EAA1D).
        void SwitchToNextTrack();
    };
    // Where a station was when it was left (+0x100, 0x2C bytes each), so that it can resume.
    struct State {
        std::array<std::int32_t, 3> elapsed{};
        std::int32_t timeInPauseModeMs{-1};
        std::int32_t timeMs{-1};
        std::int32_t trackPlayTime{-1};
        std::array<std::int32_t, 3> trackQueue{-1, -1, -1};
        std::array<TrackType, 3> trackTypes{TrackType::None, TrackType::None, TrackType::None};
        std::int8_t gameClockDays{-1};
        std::int8_t gameClockHours{-1};
    };

    bool Initialise(AudioEngine& engine, std::int16_t channel);
    // With another backend and world (the comparison with the executable).
    bool Initialise(AudioRadioBackend& backend, const AudioRadioWorld& world, std::int16_t channel);
    void Reset();
    void InitialiseRadioStationID(std::int8_t id) { requested_.stationId = active_.stationId = id; }
    void SetUserTracks(AudioUserTrackManager* tracks);
    AudioUserTrackManager* UserTracks() const { return userTracks_; }
    void SetRadioAutoRetuneOnOff(bool enable) { radioAutoSelect_ = enable; }
    void SetBassEnhanceOnOff(bool enable);
    void SetBassSetting(std::int8_t setting, float gain);

    void Service(std::int32_t playTime, const AudioRadioWorld& world);
    void StartRadio(const AudioVehicleRadioSettings& settings);
    void StartRadio(std::int8_t id, std::int8_t bassSetting, float bassGain, bool skipTrack);
    void StopRadio(AudioVehicleRadioSettings* settings, bool duringPause);
    void RetuneRadio(std::int8_t id);
    bool IsRadioOn() const;
    bool IsVehicleRadioActive() const;
    std::int8_t GetCurrentRadioStationID() const;

    // DisplayRadioStationName (0x4E9E50) without the drawing (sa::ui::DrawRadioStationName).
    // userPause and codePause are CTimer's, replay is CReplay::Mode == playback (never in the port).
    AudioRadioNameDisplay DisplayRadioStationName(bool userPause, bool codePause, bool widescreen, bool inVehicle,
                                                  bool replay = false);
    // GetRadioStationNameKey (0x4E8380): the GXT key of a station's name.
    static std::string GetRadioStationNameKey(std::int8_t id);

    const auto& ListenTimes() const { return listenTimes_; }
    void RestoreListenTimes(const std::array<std::int32_t, radio::kCount>& times) { listenTimes_ = times; }
    Mode CurrentMode() const { return mode_; }
    const Settings& Active() const { return active_; }
    const Settings& Requested() const { return requested_; }
    // Retunes not yet carried out (+0x6C): the station shown is Requested plus this.
    std::int32_t RetunesPending() const { return stationsListed_; }

    // Save (0x5D3EE0) and Load (0x5D40E0) of block 26: per station the music (20 bytes), ident
    // (8 ints), advert (40) and DJ (15) histories, then the 28 bytes of CheckForMissionStatsChanges
    // (0xB62C71 down to 0xB62C58, then 0xB62C73 and 0xB62C72). Load returns the bytes it used,
    // 0 when the block is too short.
    static constexpr std::size_t kSaveSize = radio::kCount * (20 + 4 * (8 + 40 + 15)) + 28;
    std::vector<std::uint8_t> Save() const;
    std::size_t Load(const std::uint8_t* data, std::size_t size);

private:
    friend struct AudioRadioTestAccess;
    class EngineBackend;

    // The frame steps of Service.
    void CheckForStationRetune();
    void CheckForStationRetuneDuringPause();
    void CheckForMissionStatsChanges();
    void CheckForPause();
    void CheckForTrackConcatenation();
    void UpdateRadioVolumes();
    void StartTrackPlayback();
    void PlayQueueHead(std::uint32_t startOffsetMs);
    void ServicePlaying(const AudioRadioWorld& world);

    // Building queues.
    bool TrackRadioStation(std::int8_t id, bool skipTrack);
    void ChooseTracksForStation(std::int8_t id);
    void QueueStationBreak(std::int8_t id, std::int8_t& n, Settings& s);
    void QueueIdentAndIntro(std::int8_t id, std::int8_t& n, Settings& s);
    void QueueUserTrackAt(Settings& s, std::size_t slot);
    bool QueueUpTracksForStation(std::int8_t id, std::int8_t& count, TrackType type, Settings& settings);
    std::int32_t ChooseIdentIndex(std::int8_t id);
    std::int32_t ChooseAdvertIndex(std::int8_t id);
    std::int32_t ChooseDJBanterIndex(std::int8_t id);
    std::int32_t ChooseDJBanterIndexFromList(std::int8_t id, const std::int32_t (*list)[2]);
    std::int8_t ChooseMusicTrackIndex(std::int8_t id);
    std::int8_t ChooseTalkRadioShow();

    // What was heard (Service 0x4EBC4B..0x4EBD5D and the four histories 0x4E96C0..0x4E97B0).
    void RecordHeardTrack(std::int8_t station, TrackType type, std::int8_t musicIndex, std::int32_t trackId);
    void AddMusicTrackIndexToHistory(std::int8_t id, std::int8_t index);
    void AddIdentIndexToHistory(std::int8_t id, std::int32_t index);
    void AddAdvertIndexToHistory(std::int8_t id, std::int32_t index);
    void AddDJBanterIndexToHistory(std::int8_t id, std::int32_t index);

    // The user track player (0xB6B970).
    std::int32_t SelectUserTrackIndex();  // 0x4F3250
    std::uint16_t UserTrackCount() const; // 0xB6B976
    std::int8_t UserTrackPlayMode() const; // 0x4F3330

    float Stat(std::uint16_t id) const;
    std::int32_t Random(std::int32_t min, std::int32_t max);
    bool Probability(float p);
    void Frontend(std::int32_t event);

    // Connections.
    AudioRadioBackend* backend_{};
    AudioRadioBackend* engineBackend_{}; // owned when Initialise(AudioEngine&) made it
    const AudioRadioWorld* world_{};
    AudioUserTrackManager* userTracks_{};
    std::int16_t channel_{};

    // The stream and the settings (+0x68, +0x88, +0xC4, +0x00).
    Mode mode_ = Mode::Stopped;
    Settings requested_;
    Settings active_;
    bool initialised_ = false; // a requested station waits to become active
    bool enabledInPauseMode_ = false;
    bool pauseMode_ = false;
    bool bassEnhance_ = true;
    bool radioAutoSelect_ = true;
    std::uint32_t playBeginTime_ = 0;

    // Retuning (+0x6C, +0x70, +0x50, +0x7C, +0x78, +0x5C, +0x06).
    std::int32_t stationsListed_ = 0;
    std::int32_t stationsListDown_ = 0;
    std::uint32_t timeRadioStationRetuned_ = 0;
    std::int32_t scriptRequest_ = -1;
    std::int32_t menuRequest_ = -1;
    std::uint32_t retuneStartedTime_ = 0;
    bool retuneJustStarted_ = false;

    // The station name (+0x01, +0x54).
    bool displayStationName_ = false;
    std::uint32_t timeToDisplayRadioName_ = 0;

    // Leaving the car (+0x74, +0x58, +0x16, +0x17).
    std::int32_t savedRadioStationId_ = -1;
    std::uint32_t savedTimeMs_ = 0;
    std::int8_t savedGameClockDays_ = -1;
    std::int8_t savedGameClockHours_ = -1;

    // Ducking under dialogue (+0x80, +0x84) and the user track play mode last seen (+0x36C).
    float duckedVolume_ = 0.0f;
    float duckFadeRate_ = 0.0f;
    std::int8_t lastRadioMode_ = 0;

    // Per station: the resume state, listen times, music tracks since the last advert or DJ
    // line (a signed byte, compared signed at 0x4EAB4D) and the four histories.
    std::array<State, radio::kCount> states_;
    std::array<std::int32_t, radio::kCount> listenTimes_{};
    std::array<std::int8_t, radio::kCount> tracksInARow_{};
    std::array<std::array<std::int8_t, 20>, radio::kCount> musicHistory_{};
    std::array<std::array<std::int32_t, 8>, radio::kCount> identHistory_{};
    std::array<std::array<std::int32_t, 40>, radio::kCount> advertHistory_{};
    std::array<std::array<std::int32_t, 15>, radio::kCount> djHistory_{};

    // The globals of CheckForMissionStatsChanges and ChooseDJBanterIndex (0xB62C58..0xB62C73):
    // the special DJ line due (3 none, 0 B.C., 1 a city, 2 a mission) and which, when it was
    // armed and for how many hours, and the stat values last seen (cities, then the 22 missions
    // in the order the function reads them).
    std::uint8_t specialDJBanterPending_ = 3;
    std::int8_t specialDJBanterIndex_ = -1;
    std::int8_t statsLastHitGameClockDays_ = -1;
    std::int8_t statsLastHitGameClockHours_ = -1;
    std::uint8_t statsLastHitTimeOutHours_ = 0xFF;
    std::int8_t statsCitiesPassed_ = 0;
    std::array<std::int8_t, 22> statsMissions_{};
};

}
