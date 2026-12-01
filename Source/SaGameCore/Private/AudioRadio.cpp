// The radio track manager of gta_sa.exe 1.0 US (the object at 0x8CB6F8, code 0x4E7F80 to
// 0x4EBF09), written from the executable's instructions. Each function cites the address it
// follows; the comparison with the executable is tests/radio_comparison.cpp.
#include "AudioRadio.h"

#include "AudioEngine.h"
#include "AudioUserTracks.h"
#include "SaveBytes.h"
#include "ExeTablesInternal.h"

#include <algorithm>
#include <cmath>

namespace sa {
namespace {

using TrackType = AudioRadioTrackManager::TrackType;
using Mode = AudioRadioTrackManager::Mode;

// The executable's track tables: TrakLkup.dat track numbers (1922 marks none), all int32, read
// from the player's gta_sa.exe at the addresses beside them by exe_tables::LoadAudioRadio.
struct RadioTables {
    std::int32_t numMusicTracks[12];        // 0x8C9010
    std::int32_t musicTracks[12][31];       // 0x8C9040
    std::int32_t musicIntros[12][31][2];    // 0x8C9610, first and last of a range
    std::int32_t musicOutros[12][31][2];    // 0x8CA1B0
    std::int32_t idents[12][2];             // 0x8C8FB0
    std::int32_t adverts[2];                // 0x8C8B88
    std::int32_t restrictedAdverts[13][23]; // 0x8CADD0, adverts a station never plays
    std::int32_t banterBC[12][2];           // 0x8C8BF0
    std::int32_t banterCities[12][2];       // 0x8C8C50
    std::int32_t banterGeneral[12][2];      // 0x8C8CB0
    std::int32_t banterEvening[12][2];      // 0x8C8D70
    std::int32_t banterMorning[12][2];      // 0x8C8DD0
    std::int32_t banterNight[12][2];        // 0x8C8E30
    std::int32_t banterRainSand[12][2];     // 0x8C8E90
    std::int32_t banterSunny[12][2];        // 0x8C8EF0
    std::int32_t banterFog[12][2];          // 0x8C8F50
    std::int32_t banterMissions[12][22];    // 0x8CB280
    std::int32_t talkShowLengths[31];       // 0x8CAD50, ms
};
RadioTables gRadio{};

constexpr std::int32_t kNoTrack = 0x782;

// CClock's month lengths at 0x8CCF24.
constexpr std::uint8_t kMonthLengths[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

// The stats CheckForMissionStatsChanges reads after the cities (181), in its order; the n-th
// one arms mission line n.
constexpr std::uint16_t kMissionStats[22] = {327, 328, 329, 318, 320, 330, 331, 332, 333, 311, 323,
                                             308, 310, 335, 336, 337, 302, 338, 339, 340, 341, 342};

// Game hours from a remembered day and hour until now, the way 0x4E841A, 0x4EAC5F and 0x4EB5DD
// count them: the day byte now less the signed day then; below zero, a month's length is added,
// indexed by the month byte less one (plus 12 while negative as a signed byte), which for the
// months 1..12 is the current month, not the one before; times 24, less the signed hour then,
// plus the hour byte now.
std::int32_t HoursSince(const AudioRadioWorld& w, std::int8_t day, std::int8_t hour) {
    std::int32_t days = static_cast<std::int32_t>(w.gameDays) - day;
    if (days < 0) {
        auto before = static_cast<std::int8_t>(w.gameMonth - 1);
        if (before < 0) {
            before = static_cast<std::int8_t>(before + 12);
        }
        // A month byte outside 1..12 reads past the table in the executable; the port wraps.
        days += kMonthLengths[static_cast<std::uint8_t>(before) % 12];
    }
    return days * 24 - hour + static_cast<std::int32_t>(w.gameHours);
}

// The radio types the vehicle check at 0x4F4ED0 callers accept (0x4E9809): civilian, unknown
// and emergency.
bool CarriesRadio(const AudioVehicleRadioSettings* car) {
    if (car == nullptr) {
        return false;
    }
    switch (car->radioType) {
    case 0:
    case 2:
    case 3:
        return true;
    default:
        return false;
    }
}

// Modes 0..2: a stream is being started or is playing.
bool Streaming(Mode mode) { return mode == Mode::Starting || mode == Mode::WaitingToPlay || mode == Mode::Playing; }

void ClearQueue(AudioRadioTrackManager::Settings& s) {
    s.trackQueue.fill(-1);
    s.trackTypes.fill(TrackType::None);
    s.trackIndices.fill(-1);
}

// The bass the hardware gets: the setting only while bass enhance is on (0x4E8304, 0x4EBAAC).
void SendBass(AudioRadioBackend& backend, bool enhance, std::int8_t setting, float gain) {
    backend.SetBassSetting(enhance ? static_cast<AudioBassSetting>(setting) : AudioBassSetting::Normal, gain);
}

// A history keeps the newest entry first. A value equal to the newest is not added; any other
// moves every entry back by one, the oldest dropping out (0x4E96C0..0x4E97B0).
template <typename T, std::size_t N>
bool PushNewest(std::array<T, N>& history, T value) {
    if (history[0] == value) {
        return false;
    }
    for (std::size_t i = N - 1; i > 0; --i) {
        history[i] = history[i - 1];
    }
    history[0] = value;
    return true;
}

// Whether a value is among the newest `depth` entries of a history.
template <typename T, std::size_t N>
bool Recent(const std::array<T, N>& history, std::int32_t depth, T value) {
    const std::size_t limit = depth <= 0 ? 0 : std::min<std::size_t>(static_cast<std::size_t>(depth), N);
    return std::find(history.begin(), history.begin() + static_cast<std::ptrdiff_t>(limit), value) !=
           history.begin() + static_cast<std::ptrdiff_t>(limit);
}

std::size_t At(std::int32_t index) { return static_cast<std::size_t>(index); }

}

void AudioRadioTrackManager::Settings::SwitchToNextTrack() {
    prevTrackId = trackQueue[0];
    prevTrackType = trackTypes[0];
    prevTrackIdx = trackIndices[0];
    std::copy(trackQueue.begin() + 1, trackQueue.end(), trackQueue.begin());
    std::copy(trackTypes.begin() + 1, trackTypes.end(), trackTypes.begin());
    std::copy(trackIndices.begin() + 1, trackIndices.end(), trackIndices.begin());
    trackQueue.back() = -1;
    trackTypes.back() = TrackType::None;
    trackIndices.back() = -1;
}

std::int32_t AudioRadioTrackManager::Random(std::int32_t min, std::int32_t max) {
    return AudioRandomInt(backend_->Random(), min, max);
}
bool AudioRadioTrackManager::Probability(float p) { return AudioResolveProbability(backend_->Random(), p); }
void AudioRadioTrackManager::Frontend(std::int32_t event) { backend_->ReportFrontendAudioEvent(event); }

float AudioRadioTrackManager::Stat(std::uint16_t id) const {
    return world_ != nullptr && world_->statValue ? world_->statValue(id) : 0.0f;
}

// The engine's timers, rand(), frontend entity and hardware stream, as the executable calls them.
class AudioRadioTrackManager::EngineBackend final : public AudioRadioBackend {
public:
    explicit EngineBackend(AudioEngine& engine) : engine_(engine) {}
    const AudioClock& Clock() override { return engine_.Clock(); }
    CrtRandom& Random() override { return engine_.Random(); }
    void ReportFrontendAudioEvent(std::int32_t event) override { engine_.ReportFrontendAudioEvent(event); }
    void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs, std::uint8_t flags,
                   bool userTrack, bool nextUserTrack) override {
        engine_.Hardware().PlayTrack(trackId, nextTrackId, startOffsetMs, flags, userTrack, nextUserTrack);
    }
    void StartTrackPlayback() override { engine_.Hardware().StartTrackPlayback(); }
    void StopTrack() override { engine_.Hardware().StopTrack(); }
    std::int32_t GetActiveTrackID() override { return engine_.Hardware().GetActiveTrackID(); }
    std::int32_t GetPlayingTrackID() override { return engine_.Hardware().GetPlayingTrackID(); }
    std::int32_t GetTrackLengthMs() override { return engine_.Hardware().GetTrackLengthMs(); }
    std::int32_t GetTrackPlayTime() override { return engine_.Hardware().GetTrackPlayTime(); }
    void ServiceHardware() override { engine_.Hardware().Service(); }
    void SetBassSetting(AudioBassSetting setting, float gain) override { engine_.Hardware().SetBassSetting(setting, gain); }
    void SetChannelVolume(std::int16_t channel, std::uint16_t slot, float volume) override {
        engine_.Hardware().SetChannelVolume(channel, slot, volume);
    }
    void SetChannelFlags(std::int16_t channel, std::uint16_t slot, std::int16_t flags) override {
        engine_.Hardware().SetChannelFlags(channel, slot, flags);
    }
    void SetChannelFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor) override {
        engine_.Hardware().SetChannelFrequencyScalingFactor(channel, slot, factor);
    }
    float GetEffectsMasterScalingFactor() override { return engine_.Hardware().GetEffectsMasterScalingFactor(); }
    float GetMusicMasterScalingFactor() override { return engine_.Hardware().GetMusicMasterScalingFactor(); }
    bool SpeechForceAudible() override { return engine_.Speech().forceAudible; }
    bool IsMissionAudioSampleFinished(std::uint8_t slot) override { return engine_.Script().IsMissionAudioSampleFinished(slot); }
    std::int32_t GetMissionAudioEvent(std::uint8_t slot) override { return engine_.Script().GetMissionAudioEvent(slot); }
    bool GetMissionAudioPositionRelativeToCamera(std::uint8_t slot, Vector3& out) override {
        const std::optional<Vector3> position = engine_.Script().GetMissionAudioPosition(slot);
        if (!position) {
            return false;
        }
        out = AudioEnvironment::GetPositionRelativeToCamera(engine_.Sounds().Listener(), *position);
        return true;
    }

private:
    AudioEngine& engine_;
};

AudioRadioTrackManager::AudioRadioTrackManager() = default;
AudioRadioTrackManager::~AudioRadioTrackManager() { delete engineBackend_; }

bool AudioRadioTrackManager::Initialise(AudioEngine& engine, std::int16_t channel) {
    delete engineBackend_;
    engineBackend_ = new EngineBackend(engine);
    // The radio may start before its first Service (the player placed in a car on the first
    // step), so the world is the engine's from the start, as the executable's globals are.
    return Initialise(*engineBackend_, engine.radioWorld, channel);
}

bool AudioRadioTrackManager::Initialise(AudioRadioBackend& backend, const AudioRadioWorld& world, std::int16_t channel) {
    // 0x5B9390: the channel, the stream stopped, then the state Reset sets as well (with the same
    // random station) and the user track play mode. The bass factors neither writes are those of
    // the zeroed static object.
    backend_ = &backend;
    world_ = &world;
    channel_ = channel;
    mode_ = Mode::Stopped;
    requested_.bassGain = 0.0f;
    active_.bassGain = 0.0f;
    Reset();
    lastRadioMode_ = UserTrackPlayMode();
    return true;
}

void AudioRadioTrackManager::Reset() {
    // 0x4E7F80. The stream mode is left as it is. The executable copies CStats' listen times
    // (GetFullFavoriteRadioStationList); the port's host restores them with RestoreListenTimes.
    initialised_ = false;
    displayStationName_ = false;
    listenTimes_.fill(0);
    for (std::size_t id = 0; id < radio::kCount; ++id) {
        musicHistory_[id].fill(-1);
        identHistory_[id].fill(-1);
        advertHistory_[id].fill(-1);
        djHistory_[id].fill(-1);
        states_[id] = State{};
        tracksInARow_[id] = 0;
    }
    // 0x4E8086: a random station and an empty queue; the bass factor stays what it was.
    const float gain = requested_.bassGain;
    requested_.Reset(static_cast<std::int8_t>(Random(1, 13)));
    requested_.bassGain = gain;
    stationsListed_ = 0;
    stationsListDown_ = 0;
    timeRadioStationRetuned_ = 0;
    timeToDisplayRadioName_ = 0;
    savedTimeMs_ = 0;
    playBeginTime_ = 0;
    retuneStartedTime_ = 0;
    enabledInPauseMode_ = false;
    savedGameClockDays_ = -1;
    savedGameClockHours_ = -1;
    radioAutoSelect_ = true;
    bassEnhance_ = true;
    active_ = requested_;
    savedRadioStationId_ = -1;
    menuRequest_ = -1;
    scriptRequest_ = -1;
    specialDJBanterPending_ = 3;
    specialDJBanterIndex_ = -1;
    pauseMode_ = false;
    retuneJustStarted_ = false;
    duckedVolume_ = 0.0f;
    duckFadeRate_ = 0.0f;
    statsCitiesPassed_ = 0;
    statsMissions_.fill(0);
    statsLastHitGameClockDays_ = -1;
    statsLastHitGameClockHours_ = -1;
    statsLastHitTimeOutHours_ = 0xFF;
}

void AudioRadioTrackManager::SetUserTracks(AudioUserTrackManager* tracks) {
    userTracks_ = tracks;
    lastRadioMode_ = UserTrackPlayMode();
}

std::uint16_t AudioRadioTrackManager::UserTrackCount() const { return userTracks_ ? userTracks_->Count() : 0; }

std::int8_t AudioRadioTrackManager::UserTrackPlayMode() const {
    return userTracks_ ? userTracks_->PlayMode() : user_track_mode::kRadio;
}

std::int32_t AudioRadioTrackManager::SelectUserTrackIndex() {
    // 0x4F3250: -1 without tracks, and then no random number is drawn.
    return userTracks_ ? userTracks_->SelectUserTrackIndex(backend_->Random()) : -1;
}

void AudioRadioTrackManager::QueueUserTrackAt(Settings& s, std::size_t slot) {
    // A user track takes its number as the music index byte too (0x4EA6B4).
    s.trackQueue[slot] = SelectUserTrackIndex();
    s.trackTypes[slot] = TrackType::UserTrack;
    s.trackIndices[slot] = static_cast<std::int8_t>(s.trackQueue[slot]);
}

void AudioRadioTrackManager::CheckForMissionStatsChanges() {
    // 0x4E8410
    const AudioRadioWorld& w = *world_;
    if (specialDJBanterPending_ != 3 &&
        HoursSince(w, statsLastHitGameClockDays_, statsLastHitGameClockHours_) >=
            static_cast<std::int32_t>(statsLastHitTimeOutHours_)) {
        specialDJBanterPending_ = 3; // 0x4E8466: the armed line has lapsed
    }
    // A stat that grew past the byte holding its last value (compared as an int with the float)
    // is stored truncated (_ftol) into the byte; the value it reached may arm a special line.
    const auto grew = [this](std::int8_t& seen, std::uint16_t stat) {
        const float value = Stat(stat);
        if (static_cast<float>(seen) < value) {
            seen = static_cast<std::int8_t>(static_cast<std::int32_t>(value));
            return true;
        }
        return false;
    };
    const auto arm = [this, &w](std::uint8_t kind, std::int8_t which, std::uint8_t hours) {
        specialDJBanterIndex_ = which;
        statsLastHitGameClockDays_ = static_cast<std::int8_t>(w.gameDays);
        statsLastHitGameClockHours_ = static_cast<std::int8_t>(w.gameHours);
        statsLastHitTimeOutHours_ = hours;
        specialDJBanterPending_ = kind;
    };
    if (grew(statsCitiesPassed_, 181)) {
        const std::int8_t cities = statsCitiesPassed_;
        if (cities == 1 || cities == 2) {
            arm(1, static_cast<std::int8_t>(cities - 1), 24); // a city line for a day
        }
    }
    for (std::size_t m = 0; m < std::size(kMissionStats); ++m) {
        if (grew(statsMissions_[m], kMissionStats[m]) && statsMissions_[m] == 1) {
            arm(2, static_cast<std::int8_t>(m), 168); // a mission line for a week
        }
    }
}

bool AudioRadioTrackManager::IsRadioOn() const {
    // 0x4E8350
    if (mode_ != Mode::Stopped || initialised_) {
        return true;
    }
    return stationsListed_ != 0 || stationsListDown_ != 0;
}

std::int8_t AudioRadioTrackManager::GetCurrentRadioStationID() const {
    // 0x4E83F0: a station in the middle of a retune (-1) reads as off.
    const std::int8_t station = active_.stationId;
    return station == radio::kInvalid ? radio::kOff : station;
}

void AudioRadioTrackManager::SetBassSetting(std::int8_t setting, float gain) {
    // 0x4E82F0
    requested_.bassGain = gain;
    active_.bassGain = gain;
    requested_.bassSetting = setting;
    active_.bassSetting = setting;
    SendBass(*backend_, bassEnhance_, setting, gain);
}

void AudioRadioTrackManager::SetBassEnhanceOnOff(bool enable) {
    // 0x4E9DB0: only a playing station passes the change on.
    bassEnhance_ = enable;
    if (mode_ != Mode::Playing) {
        return;
    }
    requested_.bassGain = active_.bassGain;
    requested_.bassSetting = active_.bassSetting;
    SendBass(*backend_, enable, active_.bassSetting, active_.bassGain);
}

void AudioRadioTrackManager::RetuneRadio(std::int8_t id) {
    // 0x4E8290: the menu (while paused) and the script ask through different requests. The user
    // track station without tracks is radio off.
    std::int8_t target = id;
    if (target == radio::kUserTracks && UserTrackCount() == 0) {
        target = radio::kOff;
    }
    const AudioClock& clock = backend_->Clock();
    if (!clock.paused) {
        scriptRequest_ = target;
        return;
    }
    menuRequest_ = target;
    retuneStartedTime_ = clock.timeMsPauseMode;
}

bool AudioRadioTrackManager::IsVehicleRadioActive() const {
    // 0x4E9800
    return world_ != nullptr && CarriesRadio(world_->playerVehicle);
}

std::string AudioRadioTrackManager::GetRadioStationNameKey(std::int8_t id) {
    // 0x4E8380
    switch (id) {
    case radio::kOff:
        return "FEA_NON";
    case radio::kUserTracks:
        return "FEA_MP3";
    default:
        return "FEA_R" + std::to_string(static_cast<std::int32_t>(id) - 1);
    }
}

AudioRadioNameDisplay AudioRadioTrackManager::DisplayRadioStationName(bool userPause, bool codePause, bool widescreen,
                                                                      bool inVehicle, bool replay) {
    // 0x4E9E50 up to the drawing.
    AudioRadioNameDisplay result;
    if (userPause || codePause || widescreen || !inVehicle || replay) {
        return result;
    }
    const std::uint32_t now = backend_->Clock().timeMs;
    if (displayStationName_ && IsVehicleRadioActive()) {
        displayStationName_ = false;
        timeToDisplayRadioName_ = now + 2500; // 0x9C4
    }
    if (!(now < timeToDisplayRadioName_)) { // 0x4E9EB5: unsigned
        return result;
    }
    std::int32_t shown = static_cast<std::int32_t>(requested_.stationId) + stationsListed_;
    if (shown == 0) {
        return result;
    }
    if (shown < 1) {
        shown += 13;
    } else if (shown > 13) {
        shown -= 13;
    }
    result.station = static_cast<std::int8_t>(shown);
    result.retuning = stationsListed_ != 0 || stationsListDown_ != 0;
    result.shown = true;
    return result;
}

void AudioRadioTrackManager::StartTrackPlayback() {
    // 0x4EA640
    backend_->SetChannelFlags(channel_, 0, 0x37);
    backend_->StartTrackPlayback();
    UpdateRadioVolumes();
}

void AudioRadioTrackManager::PlayQueueHead(std::uint32_t startOffsetMs) {
    // CAEAudioHardware::PlayTrack with the first two queued tracks, as 0x4EBAD1, 0x4EA9E3 and
    // 0x4EABF0 pass them.
    const Settings& a = active_;
    backend_->PlayTrack(static_cast<std::uint32_t>(a.trackQueue[0]), a.trackQueue[1], startOffsetMs,
                        static_cast<std::uint8_t>(a.trackFlags), a.trackTypes[0] == TrackType::UserTrack,
                        a.trackTypes[1] == TrackType::UserTrack);
}

void AudioRadioTrackManager::UpdateRadioVolumes() {
    // 0x4EA010. The ambience track manager is not ported: the 20 dB an active ambience radio
    // takes off (0x4EA15C) never applies.
    const AudioClock& clock = backend_->Clock();
    float volume = -4.0f;
    // 0x4EA030: while paused the pause menu's own radio keeps the plain level.
    const bool pauseMenuRadio = clock.paused && enabledInPauseMode_;
    if (!pauseMenuRadio) {
        if (clock.slowMotion) {
            volume = -100.0f;
        } else if (world_ != nullptr && world_->widescreen) {
            volume = -16.0f;
        } else if (backend_->GetEffectsMasterScalingFactor() > 0.0f && backend_->GetMusicMasterScalingFactor() > 0.0f) {
            // 0x4EA09D: dialogue over the radio is speech forced audible (checked first) or a
            // mission audio slot (0, then 1) playing a sample without a position or within 15 m
            // of the camera. The event is compared with 0xFFFF as a dword (0x4EA0CA), so a
            // cleared slot's -1 does not count as none.
            const auto missionAudioNear = [this](std::uint8_t slot) {
                if (backend_->IsMissionAudioSampleFinished(slot) || backend_->GetMissionAudioEvent(slot) == 0xFFFF) {
                    return false;
                }
                Vector3 offset;
                if (!backend_->GetMissionAudioPositionRelativeToCamera(slot, offset)) {
                    return true;
                }
                // CVector::Magnitude (0x4082C0): (x*x + y*y) + z*z in single precision.
                const float lengthSquared = offset.x * offset.x + offset.y * offset.y + offset.z * offset.z;
                return std::sqrt(lengthSquared) <= 15.0f;
            };
            if (backend_->SpeechForceAudible() || missionAudioNear(0) || missionAudioNear(1)) {
                // 0x4EA1AB: the music sinks to 20 * log10(effects / music) - 9 dB, never above 0.
                // The quotient, the product and the difference round to single precision (x87
                // precision control 24 bits); FYL2X's logarithm does not.
                const float ratio = backend_->GetEffectsMasterScalingFactor() / backend_->GetMusicMasterScalingFactor();
                const float decibels = static_cast<float>(std::log10(static_cast<double>(ratio)) * 20.0) - 9.0f;
                duckedVolume_ = decibels < 0.0f ? decibels : 0.0f;
                duckFadeRate_ = -0.02f * duckedVolume_; // 0x4EA222: it comes back in 50 calls
                volume = duckedVolume_ - 4.0f;
            } else if (duckedVolume_ < 0.0f) {
                // 0x4EA125: one step back up, not past 0.
                const float raised = duckFadeRate_ + duckedVolume_;
                duckedVolume_ = raised < 0.0f ? raised : 0.0f;
                volume = duckedVolume_ - 4.0f;
            }
        }
    }
    // 0x4EA173: bass boost costs 2 dB, the other setting gives 1.5 dB.
    if (bassEnhance_) {
        switch (active_.bassSetting) {
        case 1:
            volume -= 2.0f;
            break;
        case 2:
            volume += 1.5f;
            break;
        default:
            break;
        }
    }
    backend_->SetChannelVolume(channel_, 0, volume);
}

void AudioRadioTrackManager::StartRadio(const AudioVehicleRadioSettings& car) {
    // 0x4EB550: an emergency vehicle plays the scanner; a civilian one its own station, unless
    // within a minute and five game hours of leaving another car that played something else,
    // which carries over (radio auto retune). Other radio types stay silent.
    if (car.radioType == 3) {
        StartRadio(radio::kEmergency, car.bassSetting, car.bassFactor, false);
        return;
    }
    if (car.radioType != 0) {
        return;
    }
    const std::int32_t left = savedRadioStationId_;
    bool carryOver = radioAutoSelect_ && left >= 0 && left != car.radioStation && left != radio::kOff &&
                     left != radio::kEmergency && backend_->Clock().timeMs <= savedTimeMs_ + 60000u &&
                     savedGameClockHours_ >= 0 && savedGameClockDays_ >= 0 && world_ != nullptr;
    if (carryOver) {
        carryOver = HoursSince(*world_, savedGameClockDays_, savedGameClockHours_) <= 5;
    }
    std::int8_t station = car.radioStation;
    if (carryOver) {
        Frontend(audio_event::kFrontendRadioRetuneStart);
        station = static_cast<std::int8_t>(left);
    }
    StartRadio(station, car.bassSetting, car.bassFactor, false);
}

void AudioRadioTrackManager::StartRadio(std::int8_t id, std::int8_t bassSetting, float bassGain, bool skipTrack) {
    // 0x4EB3C0. The ambience track's hold on the radio (0x4EB41B) is not ported.
    if (id > radio::kOff) {
        id = radio::kOff;
    }
    const AudioClock& clock = backend_->Clock();
    if (clock.paused) {
        // The pause menu wants the radio while paused; the station already on only restarts its
        // listening time.
        enabledInPauseMode_ = true;
        if (IsRadioOn() && id == active_.stationId) {
            if (id >= 0) {
                states_[At(id)].timeInPauseModeMs = static_cast<std::int32_t>(clock.timeMsPauseMode);
            }
            return;
        }
    }
    requested_.stationId = id;
    requested_.bassSetting = bassSetting;
    requested_.bassGain = bassGain;
    if (id == radio::kOff) {
        ClearQueue(requested_); // 0x4EB498: the rest of the requested settings stay
    } else {
        const bool resumed = states_[At(id)].timeMs >= 0 && TrackRadioStation(id, skipTrack);
        if (!resumed) {
            ChooseTracksForStation(requested_.stationId);
            requested_.playTime = Random(0, 300000); // somewhere in the first five minutes
        }
    }
    initialised_ = true;
    if (Streaming(mode_)) {
        mode_ = Mode::Stopping;
    }
    if (requested_.stationId >= 0) {
        states_[At(requested_.stationId)].timeInPauseModeMs = -1;
    }
}

bool AudioRadioTrackManager::TrackRadioStation(std::int8_t id, bool skipTrack) {
    // 0x4EAC30: a station left less than six game hours ago goes on from where it would be by
    // now. The real time away (at least 7 s) walks through the three periods StopRadio noted;
    // beyond them a fresh song starts with its intro up to 7 s later, plays to 155 s, ends with
    // its outro and a break to 160 s; after that the station is chosen afresh (false).
    const State& left = states_[At(id)];
    if (left.gameClockHours >= 0 && left.gameClockDays >= 0 && world_ != nullptr &&
        HoursSince(*world_, left.gameClockDays, left.gameClockHours) > 5) {
        return false;
    }
    std::int32_t away = static_cast<std::int32_t>(backend_->Clock().timeMs) - left.timeMs;
    if (away <= 7000) {
        away = 7000;
    }
    if (skipTrack && away <= left.elapsed[0] + 1) {
        away = left.elapsed[0] + 1; // the track skip: just past the track that was on
    }
    Settings& q = requested_;
    ClearQueue(q);
    std::int8_t n = 0;
    std::int32_t covered = 0;
    for (std::size_t period = 0; period < 3; ++period) {
        covered += left.elapsed[period];
        if (away > covered) {
            continue;
        }
        q.playTime = period == 0 ? left.trackPlayTime + away : left.elapsed[period] - covered + away;
        const TrackType type = left.trackTypes[period];
        std::size_t carried = 0;
        switch (type) {
        case TrackType::Ident:
        case TrackType::Advert:
        case TrackType::DjBanter:
            q.trackQueue[0] = left.trackQueue[period];
            q.trackTypes[0] = type;
            n = 1;
            // 0x4EADF3: a song after it, a user track on the station of user tracks.
            QueueUpTracksForStation(id, n, id == radio::kUserTracks ? TrackType::Track : TrackType::Intro, q);
            return true;
        case TrackType::Outro:
            q.trackQueue[0] = left.trackQueue[period];
            q.trackTypes[0] = type;
            n = 1;
            if (id == radio::kEmergency) {
                QueueUpTracksForStation(radio::kEmergency, n, TrackType::DjBanter, q);
            } else {
                QueueStationBreak(id, n, q);
            }
            return true;
        case TrackType::Intro:
            carried = 3;
            break;
        case TrackType::Track:
        case TrackType::UserTrack:
            carried = 2;
            break;
        default:
            return false;
        }
        // The rest of the song as it was queued; StopRadio only leaves an intro in the first
        // period and a song in the first two, so the copy stays within the three.
        for (std::size_t k = 0; k < carried && period + k < 3; ++k) {
            q.trackQueue[k] = left.trackQueue[period + k];
            q.trackTypes[k] = left.trackTypes[period + k];
        }
        if (type == TrackType::UserTrack && q.trackQueue[1] == -1) {
            QueueUserTrackAt(q, 1); // 0x4EAF50: the next user track behind it
        }
        return true;
    }
    const std::int32_t past = away - covered;
    if (past <= 7000) {
        // 0x4EAD6B: a song from its start (two user tracks on the station of user tracks).
        if (id == radio::kUserTracks) {
            QueueUpTracksForStation(id, n, TrackType::Track, q);
            QueueUpTracksForStation(id, n, TrackType::Track, q);
        } else {
            QueueUpTracksForStation(id, n, TrackType::Intro, q);
        }
        q.playTime = past > 4999 ? 5000 : past;
        return true;
    }
    if (past <= 155000) {
        QueueUpTracksForStation(id, n, TrackType::Track, q);
        q.playTime = past - 5000;
        return true;
    }
    if (past > 160000) {
        return false;
    }
    if (id == radio::kUserTracks) {
        // 0x4EB03D: a user track, then an advert with probability 0.17 in radio play mode.
        QueueUpTracksForStation(id, n, TrackType::Track, q);
        if (UserTrackPlayMode() == user_track_mode::kRadio && Probability(0.17f)) {
            QueueUpTracksForStation(id, n, TrackType::Advert, q);
        }
    } else {
        QueueUpTracksForStation(id, n, TrackType::Outro, q);
        AddMusicTrackIndexToHistory(id, q.trackIndices[At(n - 1)]);
        if (id == radio::kEmergency) {
            QueueUpTracksForStation(radio::kEmergency, n, TrackType::DjBanter, q);
        } else if (Probability(0.5f)) {
            QueueIdentAndIntro(id, n, q);
        } else {
            QueueStationBreak(id, n, q);
        }
    }
    q.playTime = past - 155000;
    return true;
}

void AudioRadioTrackManager::StopRadio(AudioVehicleRadioSettings* car, bool duringPause) {
    // 0x4E9820
    const AudioClock& clock = backend_->Clock();
    if (Streaming(mode_)) {
        if (!clock.paused || duringPause) {
            mode_ = Mode::Stopping;
        }
        const std::int8_t id = active_.stationId;
        if (id >= 0) {
            // Where the station was, for TrackRadioStation: the time left of the track on, then
            // the lengths of what follows it in the queue.
            State& st = states_[At(id)];
            st.elapsed.fill(0);
            st.trackPlayTime = -1;
            st.trackQueue.fill(-1);
            st.trackTypes.fill(TrackType::None);
            st.timeMs = static_cast<std::int32_t>(clock.timeMs);
            if (world_ != nullptr) {
                st.gameClockDays = static_cast<std::int8_t>(world_->gameDays);
                st.gameClockHours = static_cast<std::int8_t>(world_->gameHours);
            }
            if (st.timeInPauseModeMs >= 0 && id != radio::kEmergency && id != radio::kOff) {
                listenTimes_[At(id)] += static_cast<std::int32_t>(clock.timeMsPauseMode) - st.timeInPauseModeMs;
            }
            if (id != radio::kOff) {
                st.elapsed[0] = active_.trackLengthMs - active_.playTime - 100;
                const TrackType playing = active_.currTrackType;
                std::size_t carried = 0;
                switch (playing) {
                case TrackType::Ident:
                case TrackType::Advert:
                case TrackType::DjBanter:
                case TrackType::Outro:
                    st.trackPlayTime = active_.playTime;
                    st.trackQueue[0] = active_.currTrackId;
                    st.trackTypes[0] = playing;
                    break;
                case TrackType::Intro: {
                    // The talk station's shows have their own lengths (0x8CAD50; the index is
                    // kept inside the table, which the executable does not check).
                    const std::int32_t show = std::clamp<std::int32_t>(active_.trackIndices[0], 0, 30);
                    st.elapsed[1] = id == radio::kTalk ? gRadio.talkShowLengths[show] : 150000;
                    st.elapsed[2] = 5000;
                    carried = 3;
                    break;
                }
                case TrackType::Track:
                case TrackType::UserTrack:
                    st.elapsed[1] = 5000;
                    carried = 2;
                    break;
                default:
                    break;
                }
                if (carried != 0) {
                    st.trackPlayTime = active_.playTime;
                    // The queue from the track on: the active queue when its head is that track,
                    // otherwise that track followed by the queue.
                    const bool headPlays = active_.trackQueue[0] == active_.currTrackId;
                    for (std::size_t k = 0; k < carried; ++k) {
                        if (headPlays) {
                            st.trackQueue[k] = active_.trackQueue[k];
                            st.trackTypes[k] = active_.trackTypes[k];
                        } else if (k == 0) {
                            st.trackQueue[0] = active_.currTrackId;
                            st.trackTypes[0] = playing;
                        } else {
                            st.trackQueue[k] = active_.trackQueue[k - 1];
                            st.trackTypes[k] = active_.trackTypes[k - 1];
                        }
                    }
                }
            }
        }
    }
    // 0x4E9C9F: with or without a stream.
    initialised_ = false;
    enabledInPauseMode_ = false;
    if (clock.paused && !duringPause) {
        menuRequest_ = -1;
        retuneStartedTime_ = 0;
    }
    if (car == nullptr) {
        // 0x4E9D72
        if (duringPause) {
            stationsListed_ = 0;
            stationsListDown_ = 0;
            retuneJustStarted_ = false;
        }
        return;
    }
    // Leaving the car: retunes are dropped and the car keeps the station and bass.
    stationsListed_ = 0;
    stationsListDown_ = 0;
    scriptRequest_ = -1;
    displayStationName_ = false;
    retuneJustStarted_ = false;
    Frontend(audio_event::kFrontendRadioRetuneStop);
    if (active_.stationId == radio::kInvalid) {
        active_.stationId = radio::kOff;
    }
    car->radioStation = active_.stationId;
    car->bassSetting = active_.bassSetting;
    if (IsRadioOn()) {
        // 0x4E9D2B: what StartRadio(car) may carry over into the next car.
        savedTimeMs_ = clock.timeMs;
        if (world_ != nullptr) {
            savedGameClockDays_ = static_cast<std::int8_t>(world_->gameDays);
            savedGameClockHours_ = static_cast<std::int8_t>(world_->gameHours);
        }
        savedRadioStationId_ = active_.stationId;
    }
    if (active_.stationId == radio::kEmergency) {
        active_.stationId = static_cast<std::int8_t>(Random(1, 13)); // out of the police car, a random station
    }
}

void AudioRadioTrackManager::CheckForStationRetune() {
    // 0x4EB660. The police scanner is not retuned.
    if (active_.stationId == radio::kEmergency) {
        return;
    }
    retuneJustStarted_ = false;
    const std::uint32_t now = backend_->Clock().timeMs;
    const AudioRadioWorld& w = *world_;
    const bool tunable = Streaming(mode_) || initialised_ || stationsListed_ != 0 || stationsListDown_ != 0 ||
                         active_.stationId == radio::kOff;
    // Replays are not ported, so the playback check at 0x4EB6E6 always passes.
    if (tunable && !w.cutsceneTrackActive && CarriesRadio(w.playerVehicle)) {
        if (w.playerVehicle->radioType != 0) {
            return; // 0x4EB6FC: only a civilian radio is tuned by hand
        }
        bool pressed = true;
        if (scriptRequest_ >= 0) {
            stationsListDown_ = stationsListed_;
            stationsListed_ = scriptRequest_ - requested_.stationId;
            scriptRequest_ = -1;
        } else if (w.nextStationJustUp) {
            stationsListDown_ = stationsListed_;
            stationsListed_ += 1;
        } else if (w.lastStationJustUp) {
            stationsListDown_ = stationsListed_;
            stationsListed_ -= 1;
        } else {
            pressed = false;
        }
        if (pressed) {
            timeRadioStationRetuned_ = now;
            displayStationName_ = true;
            retuneJustStarted_ = true;
        }
    }
    if (stationsListed_ == 0 && stationsListDown_ == 0) {
        return;
    }
    // 0x4EB783: the station that many steps away, added as bytes and wrapped over 1..13.
    auto target = static_cast<std::int8_t>(requested_.stationId + stationsListed_);
    if (target <= 0) {
        target = static_cast<std::int8_t>(target + 13);
    } else if (target >= 14) {
        target = static_cast<std::int8_t>(target - 13);
    }
    if (target == radio::kOff || (target == radio::kUserTracks && UserTrackCount() == 0)) {
        StopRadio(nullptr, false);
        Frontend(audio_event::kFrontendRadioClickOff);
        Frontend(audio_event::kFrontendRadioRetuneStop);
    } else {
        if (active_.stationId == radio::kOff) {
            Frontend(audio_event::kFrontendRadioClickOn);
            active_.stationId = radio::kInvalid;
        } else {
            StopRadio(nullptr, false);
        }
        Frontend(audio_event::kFrontendRadioRetuneStart);
        // 0x4EB7F6: the new station waits 1.5 s after the last press and 2 s after the stream
        // last began (4 s while the camera moves faster than 0.9), all unsigned.
        const std::uint32_t settle = w.cameraAverageSpeed > 0.9f ? 4000u : 2000u;
        if (now <= timeRadioStationRetuned_ + 1500u || now <= playBeginTime_ + settle) {
            return;
        }
    }
    StartRadio(target, active_.bassSetting, active_.bassGain, false);
    stationsListed_ = 0;
    stationsListDown_ = 0;
}

void AudioRadioTrackManager::CheckForStationRetuneDuringPause() {
    // 0x4EB890: the station chosen in the pause menu.
    if (active_.stationId == radio::kEmergency && IsRadioOn()) {
        return;
    }
    if (menuRequest_ == radio::kOff) {
        Frontend(audio_event::kFrontendRadioClickOff);
        Frontend(audio_event::kFrontendRadioRetuneStop);
        StartRadio(radio::kOff, active_.bassSetting, active_.bassGain, false);
        menuRequest_ = -1;
        return;
    }
    if (menuRequest_ < 0) {
        return;
    }
    if (active_.stationId == radio::kOff) {
        Frontend(audio_event::kFrontendRadioClickOn);
        active_.stationId = radio::kInvalid;
    } else {
        StopRadio(nullptr, true); // through CAudioEngine::StopRadio (0x506F70)
    }
    Frontend(audio_event::kFrontendRadioRetuneStart);
    if (backend_->Clock().timeMsPauseMode > retuneStartedTime_ + 700u) {
        StartRadio(static_cast<std::int8_t>(menuRequest_), active_.bassSetting, active_.bassGain, false);
        menuRequest_ = -1;
    }
}

void AudioRadioTrackManager::CheckForPause() {
    // 0x4EA590. The ambience radio, which would keep the stream going outside a car, is not
    // ported.
    if (backend_->Clock().paused) {
        pauseMode_ = true;
        backend_->SetChannelFrequencyScalingFactor(channel_, 0, enabledInPauseMode_ ? 1.0f : 0.0f);
        return;
    }
    if (CarriesRadio(world_->playerVehicle)) {
        pauseMode_ = false;
        backend_->SetChannelFrequencyScalingFactor(channel_, 0, 1.0f);
        return;
    }
    StopRadio(nullptr, false);
    Frontend(audio_event::kFrontendRadioRetuneStop);
    pauseMode_ = false;
}

void AudioRadioTrackManager::AddMusicTrackIndexToHistory(std::int8_t id, std::int8_t index) {
    // 0x4E96C0: a new song counts towards the songs since the last advert or DJ line.
    if (index < 0) {
        return;
    }
    if (PushNewest(musicHistory_[At(id)], index)) {
        tracksInARow_[At(id)] = static_cast<std::int8_t>(tracksInARow_[At(id)] + 1);
    }
}

void AudioRadioTrackManager::AddIdentIndexToHistory(std::int8_t id, std::int32_t index) {
    // 0x4E9720
    PushNewest(identHistory_[At(id)], index);
}

void AudioRadioTrackManager::AddAdvertIndexToHistory(std::int8_t id, std::int32_t index) {
    // 0x4E9760
    if (PushNewest(advertHistory_[At(id)], index)) {
        tracksInARow_[At(id)] = 0;
    }
}

void AudioRadioTrackManager::AddDJBanterIndexToHistory(std::int8_t id, std::int32_t index) {
    // 0x4E97B0
    if (PushNewest(djHistory_[At(id)], index)) {
        tracksInARow_[At(id)] = 0;
    }
}

void AudioRadioTrackManager::RecordHeardTrack(std::int8_t station, TrackType type, std::int8_t musicIndex,
                                              std::int32_t trackId) {
    // 0x4EBC5D: idents, adverts and DJ lines are remembered by track number, songs (user tracks
    // too) by their music index.
    if (type == TrackType::Ident) {
        AddIdentIndexToHistory(station, trackId);
    } else if (type == TrackType::Advert) {
        AddAdvertIndexToHistory(station, trackId);
    } else if (type == TrackType::DjBanter) {
        AddDJBanterIndexToHistory(station, trackId);
    } else if (type != TrackType::None) {
        AddMusicTrackIndexToHistory(station, musicIndex);
    }
}

std::int32_t AudioRadioTrackManager::ChooseIdentIndex(std::int8_t id) {
    // 0x4E94C0: a random ident not among the last few (up to 8, one less than the range).
    const std::int32_t first = gRadio.idents[id][0];
    const std::int32_t last = gRadio.idents[id][1];
    if (first == kNoTrack) {
        return -1;
    }
    const std::int32_t remembered = std::min(last - first - 1, 8);
    for (;;) {
        const std::int32_t pick = Random(first, last);
        // 0x4E94F9: Radio Los Santos' ident 1100 waits until stat 338 is not zero.
        if (id == radio::kRadioLosSantos && pick == 1100 && Stat(338) == 0.0f) {
            continue;
        }
        if (!Recent(identHistory_[At(id)], remembered, pick)) {
            return pick;
        }
    }
}

std::int32_t AudioRadioTrackManager::ChooseAdvertIndex(std::int8_t id) {
    // 0x4E9570: a random advert the station may play and has not played in its last 40.
    const std::int32_t* banned = gRadio.restrictedAdverts[id];
    for (;;) {
        const std::int32_t pick = Random(gRadio.adverts[0], gRadio.adverts[1]);
        if (std::find(banned, banned + 23, pick) != banned + 23) {
            continue;
        }
        if (!Recent(advertHistory_[At(id)], 40, pick)) {
            return pick;
        }
    }
}

std::int32_t AudioRadioTrackManager::ChooseDJBanterIndexFromList(std::int8_t id, const std::int32_t (*list)[2]) {
    // 0x4E95E0: from a random place in the station's range, the first line not heard recently.
    // How many recent lines count follows the size of the general range (0x4E9623) whatever
    // the range searched.
    const std::int32_t first = list[id][0];
    if (first == kNoTrack) {
        return -1;
    }
    const std::int32_t size = list[id][1] - first + 1;
    const std::int32_t offset = Random(0, size - 1);
    const std::int32_t remembered = std::min(gRadio.banterGeneral[id][1] - gRadio.banterGeneral[id][0] - 1, 15);
    for (std::int32_t step = 0; step < size; ++step) {
        const std::int32_t pick = first + (offset + step) % size;
        if (!Recent(djHistory_[At(id)], remembered, pick)) {
            return pick;
        }
    }
    return -1;
}

std::int32_t AudioRadioTrackManager::ChooseDJBanterIndex(std::int8_t id) {
    // 0x4EA2D0. A special line comes first when one is armed and has a track that was not among
    // the station's last 15 lines.
    std::int32_t special = -1;
    if (specialDJBanterPending_ == 0) {
        special = gRadio.banterBC[id][0];
    } else if (specialDJBanterPending_ == 1) {
        const std::int32_t* cities = gRadio.banterCities[id];
        if (specialDJBanterIndex_ == 0 || (specialDJBanterIndex_ == 1 && cities[0] != cities[1])) {
            special = cities[specialDJBanterIndex_];
        }
    } else if (specialDJBanterPending_ == 2) {
        // The index stays inside the 22 missions here; the executable does not check it.
        special = gRadio.banterMissions[id][std::clamp<std::int32_t>(specialDJBanterIndex_, 0, 21)];
    }
    const bool heard = special >= 0 && Recent(djHistory_[At(id)], 15, special);
    if (special != -1 && special != kNoTrack && !heard) {
        return special;
    }
    // The scanner's chatter: the riot lines (in the night table) during the riots.
    if (id == radio::kEmergency) {
        return ChooseDJBanterIndexFromList(0, world_->laRiotsActiveHere ? gRadio.banterNight : gRadio.banterGeneral);
    }
    // 0x4EA39C: other stations talk with probability 0.6, and only outside interiors.
    if (!Probability(0.6f) || world_->currArea != 0) {
        return -1;
    }
    const std::int32_t hour = world_->gameHours;
    const auto forecast = [this](std::int16_t weather) {
        return world_->forecastWeather && world_->forecastWeather(weather, 3);
    };
    std::int32_t pick = -1;
    if (forecast(16) || forecast(8)) {
        if (Probability(0.5f)) {
            pick = ChooseDJBanterIndexFromList(id, gRadio.banterRainSand);
        }
    } else {
        // 0x4EA3F5: the six sunny weathers are asked in this order, but the sunny line also
        // needs an hour from 8 up to 5 (0x4EA46D), so the fog line is tried in its place.
        const bool sunny = forecast(0) || forecast(2) || forecast(13) || forecast(6) || forecast(11) || forecast(17);
        if (sunny && hour >= 8 && hour <= 5) {
            if (Probability(0.5f)) {
                pick = ChooseDJBanterIndexFromList(id, gRadio.banterSunny);
            }
        } else if (forecast(9) && Probability(0.5f)) {
            pick = ChooseDJBanterIndexFromList(id, gRadio.banterFog);
        }
    }
    if (pick != -1) {
        return pick;
    }
    // 0x4EA4F0: a time of day line with probability 0.3 in the morning (6-8), evening (18-20)
    // and night (22-2).
    const std::int32_t (*daytime)[2] = nullptr;
    if (hour >= 6 && hour <= 8) {
        daytime = gRadio.banterMorning;
    } else if (hour >= 18 && hour <= 20) {
        daytime = gRadio.banterEvening;
    } else if (hour >= 22 || hour <= 2) {
        daytime = gRadio.banterNight;
    }
    if (daytime != nullptr && Probability(0.3f)) {
        pick = ChooseDJBanterIndexFromList(id, daytime);
        if (pick != -1) {
            return pick;
        }
    }
    return ChooseDJBanterIndexFromList(id, gRadio.banterGeneral);
}

std::int8_t AudioRadioTrackManager::ChooseTalkRadioShow() {
    // 0x4E8E40: WCTR's shows follow the story. The mission stats decide which of the shows
    // (music indices of station 11) are on; one of them is drawn at random until it is not among
    // the station's last shows (as many as the shows on, less one). A stat counts as done when
    // it is not zero; 181 is the cities passed.
    const auto done = [this](std::uint16_t stat) { return Stat(stat) != 0.0f; };
    std::array<std::int8_t, 32> shows;
    shows.fill(-1);
    std::int32_t count = 0;
    const auto offer = [&](std::int8_t show) { shows[At(count++)] = show; };
    if (done(310) && !done(311)) {
        offer(14);
    } else if (done(312)) {
        offer(15);
    }
    if (!done(313)) {
        offer(12);
    } else if (!done(312)) {
        offer(13);
    }
    if (done(315) && !done(316)) {
        offer(6);
    }
    if (done(302) && !done(314)) {
        offer(3);
    } else if (done(316) && !done(317)) {
        offer(4);
    } else if (done(317)) {
        offer(5);
    }
    offer(done(318) ? 8 : 7);
    if (!done(319)) {
        offer(9);
    } else if (!done(304) && !done(320)) {
        offer(10);
    } else if (done(320)) {
        offer(11);
    }
    offer(done(321) ? 28 : 27);
    offer(done(322) ? 30 : 29);
    if (!done(323)) {
        offer(0);
    } else if (done(324) && !done(325)) {
        offer(1);
    } else if (done(326)) {
        offer(2);
    }
    // 0x4E91F9: the show of the furthest story mission not passed yet, in story order.
    static constexpr std::uint16_t kStory[] = {302, 303, 323, 304, 305, 306, 307, 308, 309};
    std::int8_t story = -1;
    for (std::size_t s = 0; s < std::size(kStory) && story < 0; ++s) {
        if (!done(kStory[s])) {
            story = static_cast<std::int8_t>(16 + s);
        }
    }
    offer(story >= 0 ? story : (Stat(181) == 4.0f ? 26 : 25));
    const std::int32_t last = count - 1;
    for (;;) {
        const std::int8_t show = shows[At(Random(0, last))];
        if (last < 1 || !Recent(musicHistory_[radio::kTalk], last, show)) {
            return show;
        }
    }
}

std::int8_t AudioRadioTrackManager::ChooseMusicTrackIndex(std::int8_t id) {
    // 0x4EA270: a random song not among the station's last (up to 20, two less than its songs).
    if (id == radio::kTalk) {
        return ChooseTalkRadioShow();
    }
    const std::int32_t songs = gRadio.numMusicTracks[id];
    const std::int32_t remembered = std::min(songs - 2, 20);
    for (;;) {
        const auto pick = static_cast<std::int8_t>(Random(0, songs - 1));
        if (!Recent(musicHistory_[At(id)], remembered, pick)) {
            return pick;
        }
    }
}

bool AudioRadioTrackManager::QueueUpTracksForStation(std::int8_t id, std::int8_t& n, TrackType type, Settings& s) {
    // 0x4EA670, entered through 0x4020D0 with the type. Types past Outro add nothing and succeed.
    // The executable never checks that the five slots suffice and its callers never need more;
    // the port refuses instead of writing past them.
    const auto fits = [&n](std::int32_t entries) { return n >= 0 && n + entries <= 5; };
    const auto put = [&](std::int32_t track, TrackType kind, std::int8_t index, bool withIndex) {
        if (withIndex) {
            s.trackIndices[At(n)] = index;
        }
        s.trackQueue[At(n)] = track;
        s.trackTypes[At(n)] = kind;
        ++n;
    };
    switch (type) {
    case TrackType::Ident:
    case TrackType::DjBanter: {
        if (id == radio::kUserTracks || !fits(1)) {
            return false;
        }
        // The choice is stored before it is checked; -1 leaves the slot's type as it was.
        const std::int32_t line = type == TrackType::Ident ? ChooseIdentIndex(id) : ChooseDJBanterIndex(id);
        s.trackQueue[At(n)] = line;
        if (line == -1) {
            return false;
        }
        put(line, type, 0, false);
        return true;
    }
    case TrackType::Advert:
        if (!fits(1)) {
            return false;
        }
        put(ChooseAdvertIndex(id), TrackType::Advert, 0, false);
        return true;
    case TrackType::Intro:
    case TrackType::Track:
    case TrackType::Outro: {
        if (id == radio::kUserTracks) {
            if (type != TrackType::Track || !fits(1)) {
                return false;
            }
            QueueUserTrackAt(s, At(n)); // 0x4EA68C
            ++n;
            return true;
        }
        // An intro brings its song and outro, a song its outro.
        const std::int32_t entries = type == TrackType::Intro ? 3 : type == TrackType::Track ? 2 : 1;
        if (!fits(entries)) {
            return false;
        }
        const std::int8_t song = ChooseMusicTrackIndex(id);
        if (type == TrackType::Intro) {
            const std::int32_t* intro = gRadio.musicIntros[id][song];
            put(Random(intro[0], intro[1]), TrackType::Intro, song, true);
        }
        if (type != TrackType::Outro) {
            put(gRadio.musicTracks[id][song], TrackType::Track, song, true);
        }
        const std::int32_t* outro = gRadio.musicOutros[id][song];
        put(Random(outro[0], outro[1]), TrackType::Outro, song, true);
        return true;
    }
    default:
        return true;
    }
}

void AudioRadioTrackManager::QueueStationBreak(std::int8_t id, std::int8_t& n, Settings& s) {
    // An ident with probability 0.5, then a DJ line or, without one, an advert.
    if (Probability(0.5f)) {
        QueueUpTracksForStation(id, n, TrackType::Ident, s);
    }
    if (!QueueUpTracksForStation(id, n, TrackType::DjBanter, s)) {
        QueueUpTracksForStation(id, n, TrackType::Advert, s);
    }
}

void AudioRadioTrackManager::QueueIdentAndIntro(std::int8_t id, std::int8_t& n, Settings& s) {
    // An ident with probability 0.5, then the next song from its intro.
    if (Probability(0.5f)) {
        QueueUpTracksForStation(id, n, TrackType::Ident, s);
    }
    QueueUpTracksForStation(id, n, TrackType::Intro, s);
}

void AudioRadioTrackManager::ChooseTracksForStation(std::int8_t id) {
    // 0x4EB180: a station tuned afresh.
    Settings& q = requested_;
    ClearQueue(q);
    std::int8_t n = 0;
    if (!Probability(0.95f)) {
        // One time in twenty it opens with a break before the song.
        if (id == radio::kEmergency) {
            QueueUpTracksForStation(radio::kEmergency, n, TrackType::DjBanter, q);
        } else {
            QueueStationBreak(id, n, q);
        }
        QueueUpTracksForStation(id, n, id == radio::kUserTracks ? TrackType::Track : TrackType::Intro, q);
        return;
    }
    if (id == radio::kUserTracks) {
        // 0x4EB1CC: two user tracks, then an advert with probability 0.17 in radio play mode
        // (CMenuManager's radio mode 0xBA67F8).
        QueueUpTracksForStation(id, n, TrackType::Track, q);
        QueueUpTracksForStation(id, n, TrackType::Track, q);
        if (UserTrackPlayMode() == user_track_mode::kRadio && Probability(0.17f)) {
            QueueUpTracksForStation(id, n, TrackType::Advert, q);
        }
        return;
    }
    if (Probability(0.9f)) {
        QueueUpTracksForStation(id, n, TrackType::Track, q); // in the middle of a song
        return;
    }
    if (Probability(0.5f)) {
        QueueIdentAndIntro(id, n, q);
        return;
    }
    // In an outro, which counts as heard.
    QueueUpTracksForStation(id, n, TrackType::Outro, q);
    AddMusicTrackIndexToHistory(id, q.trackIndices[At(n - 1)]);
    if (id == radio::kEmergency) {
        QueueUpTracksForStation(id, n, TrackType::DjBanter, q);
    } else if (Probability(0.5f)) {
        QueueIdentAndIntro(id, n, q);
    } else {
        QueueStationBreak(id, n, q);
    }
}

void AudioRadioTrackManager::CheckForTrackConcatenation() {
    // 0x4EA930
    Settings& a = active_;
    std::int8_t fill = 1; // where the user track station adds to the queue
    if (a.stationId == radio::kUserTracks) {
        const std::int8_t before = lastRadioMode_;
        if (before != UserTrackPlayMode()) {
            // 0x4EA969: moving into or out of sequential play makes the list go on from the
            // track on now, unless the stream is between tracks (-4).
            const bool sequential =
                before == user_track_mode::kSequential || UserTrackPlayMode() == user_track_mode::kSequential;
            if (sequential && a.playTime != -4) {
                if (userTracks_ != nullptr) {
                    userTracks_->SetUserTrackIndex(a.trackQueue[0]);
                }
                QueueUserTrackAt(a, 1);
                fill = 2;
                PlayQueueHead(0);
            }
            lastRadioMode_ = UserTrackPlayMode();
        }
    }
    // The stream moves to the second track by itself; when it has, the queue moves up.
    const std::int32_t second = a.trackQueue[1];
    if (backend_->GetActiveTrackID() != second || second < 0) {
        return;
    }
    a.SwitchToNextTrack();
    if (a.trackQueue[1] == -1) {
        const std::int8_t id = a.stationId;
        const TrackType head = a.trackTypes[0];
        const bool inSong = head == TrackType::Intro || head == TrackType::Track || head == TrackType::Outro;
        if (id == radio::kUserTracks) {
            // 0x4EAA9B: an advert in radio play mode with probability 0.17, then two user
            // tracks, from the slot left by the mode change (the executable does not check it
            // fits; five slots are always enough).
            if (UserTrackPlayMode() == user_track_mode::kRadio && Probability(0.17f)) {
                a.trackQueue[At(fill % 5)] = ChooseAdvertIndex(radio::kUserTracks);
                a.trackTypes[At(fill % 5)] = TrackType::Advert;
                ++fill;
            }
            QueueUserTrackAt(a, At(fill % 5));
            ++fill;
            QueueUserTrackAt(a, At(fill % 5));
        } else {
            std::int8_t n = 1;
            if (!inSong) {
                QueueUpTracksForStation(id, n, TrackType::Intro, a);
            } else if (id == radio::kEmergency) {
                QueueUpTracksForStation(radio::kEmergency, n, TrackType::DjBanter, a);
            } else if (tracksInARow_[At(id)] < 2 && Probability(0.5f)) {
                // 0x4EAB4D: fewer than two songs since the last break (a signed byte).
                QueueIdentAndIntro(id, n, a);
            } else {
                QueueStationBreak(id, n, a);
            }
        }
    }
    PlayQueueHead(0);
}

void AudioRadioTrackManager::Service(std::int32_t playTime, const AudioRadioWorld& world) {
    // 0x4EB9A0
    world_ = &world;
    active_.playTime = playTime;
    active_.trackLengthMs = backend_->GetTrackLengthMs();
    active_.currTrackId = backend_->GetPlayingTrackID();
    const AudioClock& clock = backend_->Clock();
    if (!clock.paused) {
        CheckForMissionStatsChanges();
        CheckForStationRetune();
        // Bug 274: each wheel notch is a frame of the executable that saw its station button
        // released (AudioRadioWorld::stationWheelNotches); passing radio off on the way stops and
        // restarts as that frame did.
        if (const std::int32_t notches = world.stationWheelNotches; notches != 0) {
            AudioRadioWorld press = world;
            press.nextStationJustUp = notches > 0;
            press.lastStationJustUp = notches < 0;
            world_ = &press;
            for (std::int32_t left = notches > 0 ? notches : -notches; left > 0; --left) {
                CheckForStationRetune();
            }
            world_ = &world;
        }
    } else {
        CheckForStationRetuneDuringPause();
    }
    if (initialised_ && mode_ == Mode::Stopped) {
        // 0x4EBA0E: the requested station becomes the active one, radio off at once, a station
        // through a new stream (an ambience track would hold it back: not ported). A vehicle
        // radio shows the name either way (0x4EBA2B, 0x4EBA6F).
        const bool off = requested_.stationId == radio::kOff;
        active_ = requested_;
        if (!off) {
            mode_ = Mode::Starting;
        }
        if (IsVehicleRadioActive()) {
            displayStationName_ = true;
        }
        initialised_ = false;
    }
    Settings& a = active_;
    switch (mode_) {
    case Mode::Starting:
        // 0x4EBA98
        if (a.playTime < 0) {
            a.playTime = 0;
        }
        SendBass(*backend_, bassEnhance_, a.bassSetting, a.bassGain);
        PlayQueueHead(static_cast<std::uint32_t>(a.playTime));
        mode_ = Mode::WaitingToPlay;
        return;
    case Mode::WaitingToPlay:
        if (a.playTime == -2) {
            // 0x4EBB1F: the stream is ready.
            Frontend(audio_event::kFrontendRadioRetuneStop);
            StartTrackPlayback();
            playBeginTime_ = clock.timeMs;
            if (a.stationId >= 0) {
                states_[At(a.stationId)].timeInPauseModeMs = static_cast<std::int32_t>(clock.timeMsPauseMode);
            }
            mode_ = Mode::Playing;
        } else if (a.playTime == -8) {
            // 0x4EBB73: the stream gave up on the track and the one after it (-8, the last one
            // it tried is the second queued, or the first with none after it): an advert of the
            // user track station and a user track are played instead. Bug 69: without this a
            // station whose files do not open stays silent until the next retune.
            const bool gaveUp = a.currTrackId == a.trackQueue[1] || (a.currTrackId == a.trackQueue[0] && a.trackQueue[1] == -1);
            if (gaveUp) {
                a.trackQueue[0] = ChooseAdvertIndex(radio::kUserTracks);
                a.trackTypes[0] = TrackType::Advert;
                QueueUserTrackAt(a, 1);
                mode_ = Mode::Starting;
            }
        }
        return;
    case Mode::Playing:
        ServicePlaying(world);
        return;
    case Mode::Stopping:
    case Mode::StoppingChannelsStopped:
        backend_->StopTrack();
        mode_ = Mode::WaitingToStop;
        return;
    case Mode::StoppingSilenced:
        mode_ = Mode::StoppingChannelsStopped;
        return;
    case Mode::WaitingToStop:
        // 0x4EBEC4: stopped (-6) or failed (-8) ends it; a stream still starting or playing
        // (-7, -2) is told to stop again.
        if (a.playTime == -6 || a.playTime == -8) {
            mode_ = Mode::Stopped;
        } else if (a.playTime == -7 || a.playTime == -2) {
            backend_->StopTrack();
        }
        return;
    case Mode::Stopped:
        return;
    }
}

void AudioRadioTrackManager::ServicePlaying(const AudioRadioWorld& world) {
    // Service's mode 2 (0x4EBBC0).
    Settings& a = active_;
    if (a.stationId == radio::kUserTracks && a.playTime == -6) {
        // 0x4EBBD2: the user track ended and the stream has nothing after it. The one queued
        // here moves up (or a new one is drawn), another goes behind it, and the stream restarts.
        if (backend_->GetActiveTrackID() == a.trackQueue[0] && a.trackQueue[1] != -1) {
            a.trackQueue[0] = a.trackQueue[1];
            a.trackIndices[0] = a.trackIndices[1];
            a.trackTypes[0] = a.trackTypes[1];
        } else {
            QueueUserTrackAt(a, 0);
        }
        QueueUserTrackAt(a, 1);
        mode_ = Mode::Starting;
    }
    // 0x4EBC4B: the track the stream plays, the head of the queue or the one before it, is
    // heard and becomes the current one.
    const bool headPlays = a.trackQueue[0] == a.currTrackId;
    if (headPlays || a.prevTrackId == a.currTrackId) {
        const TrackType type = headPlays ? a.trackTypes[0] : a.prevTrackType;
        const std::int8_t index = headPlays ? a.trackIndices[0] : a.prevTrackIdx;
        RecordHeardTrack(a.stationId, type, index, a.currTrackId);
        a.currTrackType = type;
        a.currTrackIdx = index;
    }
    // 0x4EBD9F: the track skip key on the user track station (a user track on, or any track in
    // radio play mode) stops the stream, runs Service and the hardware until the radio is off,
    // and starts the station again past the track.
    const bool skippable = a.stationId == radio::kUserTracks &&
                           (a.trackTypes[0] == TrackType::UserTrack || UserTrackPlayMode() == user_track_mode::kRadio);
    if (skippable && world.trackSkipJustDown) {
        StopRadio(nullptr, true);
        while (IsRadioOn()) {
            Service(backend_->GetTrackPlayTime(), world);
            backend_->ServiceHardware();
        }
        StartRadio(a.stationId, a.bassSetting, a.bassGain, true);
    }
    CheckForPause();
    UpdateRadioVolumes();
    CheckForTrackConcatenation();
    Frontend(audio_event::kFrontendRadioRetuneStop);
}

std::vector<std::uint8_t> AudioRadioTrackManager::Save() const {
    // 0x5D3EE0
    savebytes::Out out;
    for (std::size_t id = 0; id < radio::kCount; ++id) {
        out.Put(musicHistory_[id]);
        out.Put(identHistory_[id]);
        out.Put(advertHistory_[id]);
        out.Put(djHistory_[id]);
    }
    out.Put(statsCitiesPassed_);
    out.Put(statsMissions_);
    out.Put(statsLastHitGameClockDays_);
    out.Put(statsLastHitGameClockHours_);
    out.Put(statsLastHitTimeOutHours_);
    out.Put(specialDJBanterPending_);
    out.Put(specialDJBanterIndex_);
    return std::move(out.bytes);
}

std::size_t AudioRadioTrackManager::Load(const std::uint8_t* data, std::size_t size) {
    // 0x5D40E0
    if (size < kSaveSize) {
        return 0;
    }
    savebytes::In in{data, size};
    for (std::size_t id = 0; id < radio::kCount; ++id) {
        musicHistory_[id] = in.Get<std::array<std::int8_t, 20>>();
        identHistory_[id] = in.Get<std::array<std::int32_t, 8>>();
        advertHistory_[id] = in.Get<std::array<std::int32_t, 40>>();
        djHistory_[id] = in.Get<std::array<std::int32_t, 15>>();
    }
    statsCitiesPassed_ = in.Get<std::int8_t>();
    statsMissions_ = in.Get<std::array<std::int8_t, 22>>();
    statsLastHitGameClockDays_ = in.Get<std::int8_t>();
    statsLastHitGameClockHours_ = in.Get<std::int8_t>();
    statsLastHitTimeOutHours_ = in.Get<std::uint8_t>();
    specialDJBanterPending_ = in.Get<std::uint8_t>();
    specialDJBanterIndex_ = in.Get<std::int8_t>();
    return in.at;
}

namespace exe_tables {
namespace {

template <typename Array>
void ReadInt32s(ExeReader& reader, std::uint32_t address, Array& array) {
    std::int32_t* values = reinterpret_cast<std::int32_t*>(&array);
    for (std::uint32_t i = 0; i < sizeof(array) / sizeof(std::int32_t); ++i) {
        values[i] = reader.I32(address + 4 * i);
    }
}

}

bool LoadAudioRadio(ExeReader& reader) {
    RadioTables tables{};
    ReadInt32s(reader, 0x8C9010, tables.numMusicTracks);
    ReadInt32s(reader, 0x8C9040, tables.musicTracks);
    ReadInt32s(reader, 0x8C9610, tables.musicIntros);
    ReadInt32s(reader, 0x8CA1B0, tables.musicOutros);
    ReadInt32s(reader, 0x8C8FB0, tables.idents);
    ReadInt32s(reader, 0x8C8B88, tables.adverts);
    ReadInt32s(reader, 0x8CADD0, tables.restrictedAdverts);
    ReadInt32s(reader, 0x8C8BF0, tables.banterBC);
    ReadInt32s(reader, 0x8C8C50, tables.banterCities);
    ReadInt32s(reader, 0x8C8CB0, tables.banterGeneral);
    ReadInt32s(reader, 0x8C8D70, tables.banterEvening);
    ReadInt32s(reader, 0x8C8DD0, tables.banterMorning);
    ReadInt32s(reader, 0x8C8E30, tables.banterNight);
    ReadInt32s(reader, 0x8C8E90, tables.banterRainSand);
    ReadInt32s(reader, 0x8C8EF0, tables.banterSunny);
    ReadInt32s(reader, 0x8C8F50, tables.banterFog);
    ReadInt32s(reader, 0x8CB280, tables.banterMissions);
    ReadInt32s(reader, 0x8CAD50, tables.talkShowLengths);
    if (!reader.Ok()) {
        return false;
    }
    gRadio = tables;
    return true;
}

}

}
