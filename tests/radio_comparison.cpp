#include "AudioRadio.h"
#include "AudioUserTracks.h"
#include "Hud.h"
#include "Weather.h"
#include "ExeTablesForTests.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The radio's decisions (docs/notes/radio.ru.md) against the gta_sa.exe 1.0 US run of
// tools/prepare_radio_oracle.py: the station name key, the queue a station starts with and plays
// on (StartRadio, ChooseTracksForStation, QueueUpTracksForStation, Choose*Index,
// CheckForTrackConcatenation), leaving and resuming a station (StopRadio, TrackRadioStation),
// retuning with the buttons and scripts (CheckForStationRetune, RetuneRadio) and the station name
// on screen (DisplayRadioStationName), the special DJ banter the mission stats arm
// (CheckForMissionStatsChanges) and the user track station (SelectUserTrackIndex and station 12's
// queue), the radio volume ducked under mission audio (UpdateRadioVolumes), StopRadio from
// every mode, StartRadio for a vehicle, WCTR's shows (ChooseTalkRadioShow) and Service starting a
// requested station. Every recorded call and every dump of the manager must be the same, bit for
// bit, in the same order.
namespace sa {

struct AudioRadioTestAccess {
    using M = AudioRadioTrackManager;
    static void SetMode(M& m, M::Mode mode) { m.mode_ = mode; }
    static void SetSpecial(M& m, std::uint8_t pending, std::int8_t index) {
        m.specialDJBanterPending_ = pending;
        m.specialDJBanterIndex_ = index;
    }
    static M::Settings& Requested(M& m) { return m.requested_; }
    static M::Settings& Active(M& m) { return m.active_; }
    static void Concatenate(M& m) { m.CheckForTrackConcatenation(); }
    static void Retune(M& m) { m.CheckForStationRetune(); }
    static void StopRadio(M& m) { m.StopRadio(nullptr, false); }
    static void SetInitialised(M& m, bool value) { m.initialised_ = value; }
    static bool Initialised(const M& m) { return m.initialised_; }
    static void SetPlayBegin(M& m, std::uint32_t time) { m.playBeginTime_ = time; }
    static void SetName(M& m, bool display, std::uint32_t until, std::int32_t listed, std::int32_t down,
                        std::int8_t requested) {
        m.displayStationName_ = display;
        m.timeToDisplayRadioName_ = until;
        m.stationsListed_ = listed;
        m.stationsListDown_ = down;
        m.requested_.stationId = requested;
    }
    static void CheckStats(M& m) { m.CheckForMissionStatsChanges(); }
    static void SetVolumeState(M& m, bool enabledInPause, bool bassEnhance, std::int8_t bass, float ducked, float rate) {
        m.enabledInPauseMode_ = enabledInPause;
        m.bassEnhance_ = bassEnhance;
        m.active_.bassSetting = bass;
        m.duckedVolume_ = ducked;
        m.duckFadeRate_ = rate;
    }
    static void UpdateVolumes(M& m) { m.UpdateRadioVolumes(); }
    static std::string Ducking(const M& m) { return "K:" + Hex(m.duckedVolume_) + "," + Hex(m.duckFadeRate_); }
    // The statics at 0xB62C58..0xB62C73 in the executable's order: timeout, hours, days, the 22
    // missions from the last read to the first, cities, banter index, banter pending.
    static void SetStatics(M& m, const std::vector<int>& b) {
        m.statsLastHitTimeOutHours_ = static_cast<std::uint8_t>(b[0]);
        m.statsLastHitGameClockHours_ = static_cast<std::int8_t>(b[1]);
        m.statsLastHitGameClockDays_ = static_cast<std::int8_t>(b[2]);
        for (std::size_t i = 0; i < 22; ++i) {
            m.statsMissions_[i] = static_cast<std::int8_t>(b[3 + 21 - i]);
        }
        m.statsCitiesPassed_ = static_cast<std::int8_t>(b[25]);
        m.specialDJBanterIndex_ = static_cast<std::int8_t>(b[26]);
        m.specialDJBanterPending_ = static_cast<std::uint8_t>(b[27]);
    }
    static std::string Statics(const M& m) {
        std::vector<int> b(28);
        b[0] = static_cast<std::int8_t>(m.statsLastHitTimeOutHours_);
        b[1] = m.statsLastHitGameClockHours_;
        b[2] = m.statsLastHitGameClockDays_;
        for (std::size_t i = 0; i < 22; ++i) {
            b[3 + 21 - i] = m.statsMissions_[i];
        }
        b[25] = m.statsCitiesPassed_;
        b[26] = m.specialDJBanterIndex_;
        b[27] = static_cast<std::int8_t>(m.specialDJBanterPending_);
        std::string out = "X:";
        for (std::size_t i = 0; i < b.size(); ++i) {
            out += (i ? "," : "") + std::to_string(b[i]);
        }
        return out;
    }
    static std::string NameState(const M& m) {
        return "M:" + std::to_string(m.displayStationName_ ? 1 : 0) + "," + std::to_string(m.timeToDisplayRadioName_);
    }

    static void AddHistory(M& m, std::int8_t station) {
        // Service's Playing branch for the track at the head of the active queue.
        M::Settings& a = m.active_;
        m.RecordHeardTrack(station, a.trackTypes[0], a.trackIndices[0], a.trackQueue[0]);
        a.currTrackType = a.trackTypes[0];
        a.currTrackIdx = a.trackIndices[0];
    }
    static void SetStopState(M& m, int mode, bool initialised, std::int32_t listed, std::int32_t down,
                             std::int32_t script, std::int32_t menu, std::uint32_t started, bool display, bool just,
                             bool enabled, std::int8_t active) {
        m.mode_ = static_cast<M::Mode>(mode);
        m.initialised_ = initialised;
        m.stationsListed_ = listed;
        m.stationsListDown_ = down;
        m.scriptRequest_ = script;
        m.menuRequest_ = menu;
        m.retuneStartedTime_ = started;
        m.displayStationName_ = display;
        m.retuneJustStarted_ = just;
        m.enabledInPauseMode_ = enabled;
        m.active_.stationId = active;
    }
    static void SetCarMemory(M& m, bool autoRetune, std::int32_t station, std::uint32_t time, std::int8_t days,
                             std::int8_t hours) {
        m.radioAutoSelect_ = autoRetune;
        m.savedRadioStationId_ = station;
        m.savedTimeMs_ = time;
        m.savedGameClockDays_ = days;
        m.savedGameClockHours_ = hours;
    }
    static void SetBassEnhance(M& m, bool on) { m.bassEnhance_ = on; }
    static std::int8_t ChooseMusic(M& m, std::int8_t station) { return m.ChooseMusicTrackIndex(station); }
    static void AddMusic(M& m, std::int8_t station, std::int8_t index) { m.AddMusicTrackIndexToHistory(station, index); }

    static std::string Hex(float value) {
        std::uint32_t bits;
        std::memcpy(&bits, &value, 4);
        std::ostringstream out;
        out << std::hex << std::setfill('0') << std::setw(8) << bits;
        return out.str();
    }

    static std::string Settings(const M::Settings& s) {
        std::ostringstream out;
        for (auto v : s.trackQueue) out << v << ',';
        out << s.currTrackId << ',' << s.prevTrackId << ',' << s.playTime << ',' << s.trackLengthMs << ','
            << int(s.trackFlags) << ',' << int(s.stationId) << ',' << int(s.bassSetting) << ',' << Hex(s.bassGain) << ',';
        for (auto v : s.trackTypes) out << int(v) << ',';
        out << int(s.currTrackType) << ',' << int(s.prevTrackType) << ',';
        for (auto v : s.trackIndices) out << int(v) << ',';
        out << int(s.currTrackIdx) << ',' << int(s.prevTrackIdx);
        return out.str();
    }

    static std::string Dump(const M& m, std::int32_t station) {
        std::ostringstream out;
        out << "D:" << int(m.initialised_) << ',' << int(m.displayStationName_) << ',' << int(m.enabledInPauseMode_) << ','
            << int(m.bassEnhance_) << ',' << int(m.pauseMode_) << ',' << int(m.retuneJustStarted_) << ','
            << int(m.radioAutoSelect_) << ',' << m.timeRadioStationRetuned_ << ',' << m.timeToDisplayRadioName_ << ','
            << m.savedTimeMs_ << ',' << m.retuneStartedTime_ << ',' << m.playBeginTime_ << ','
            << static_cast<std::int32_t>(m.mode_) << ',' << m.stationsListed_ << ',' << m.stationsListDown_ << ','
            << m.savedRadioStationId_ << ',' << m.menuRequest_ << ',' << m.scriptRequest_ << ','
            << int(m.savedGameClockDays_) << ',' << int(m.savedGameClockHours_) << '|' << Settings(m.requested_) << '|'
            << Settings(m.active_) << '|';
        if (station < 0 || station >= radio::kCount) {
            out << '-';
            return out.str();
        }
        const auto i = static_cast<std::size_t>(station);
        const M::State& s = m.states_[i];
        for (auto v : s.elapsed) out << v << ',';
        out << s.timeInPauseModeMs << ',' << s.timeMs << ',' << s.trackPlayTime << ',';
        for (auto v : s.trackQueue) out << v << ',';
        for (auto v : s.trackTypes) out << int(v) << ',';
        out << int(s.gameClockDays) << ',' << int(s.gameClockHours) << ',' << int(m.tracksInARow_[i]) << ','
            << m.listenTimes_[i];
        for (auto v : m.musicHistory_[i]) out << ',' << int(v);
        for (auto v : m.identHistory_[i]) out << ',' << v;
        for (auto v : m.advertHistory_[i]) out << ',' << v;
        for (auto v : m.djHistory_[i]) out << ',' << v;
        return out.str();
    }
};

}

namespace {

using sa::AudioRadioTestAccess;
using Access = sa::AudioRadioTestAccess;
using Manager = sa::AudioRadioTrackManager;

int failures{};

std::uint32_t ParseHex(const std::string& text) { return static_cast<std::uint32_t>(std::stoul(text, nullptr, 16)); }

float Float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

class Recorder final : public sa::AudioRadioBackend {
public:
    sa::AudioClock clock;
    sa::CrtRandom random;
    std::vector<std::string>* calls{};
    std::int32_t activeTrack{-1};
    std::int32_t playingTrack{-1};

    const sa::AudioClock& Clock() override { return clock; }
    sa::CrtRandom& Random() override { return random; }
    void ReportFrontendAudioEvent(std::int32_t event) override { calls->push_back("E:" + std::to_string(event)); }
    void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs, std::uint8_t flags,
                   bool userTrack, bool nextUserTrack) override {
        std::ostringstream out;
        out << "P:" << trackId << ',' << nextTrackId << ',' << startOffsetMs << ',' << int(flags) << ','
            << int(userTrack) << ',' << int(nextUserTrack);
        calls->push_back(out.str());
    }
    void StartTrackPlayback() override { calls->push_back("start"); }
    void StopTrack() override { calls->push_back("S:"); }
    std::int32_t GetActiveTrackID() override { return activeTrack; }
    std::int32_t GetPlayingTrackID() override { return playingTrack; }
    std::int32_t GetTrackLengthMs() override { return 0; }
    std::int32_t GetTrackPlayTime() override { return -6; }
    void ServiceHardware() override {}
    void SetBassSetting(sa::AudioBassSetting setting, float gain) override {
        calls->push_back("B:" + std::to_string(int(setting)) + "," + Access::Hex(gain));
    }
    void SetChannelVolume(std::int16_t, std::uint16_t, float volume) override {
        if (recordVolume) {
            calls->push_back("V:" + Access::Hex(volume));
        }
    }
    void SetChannelFlags(std::int16_t, std::uint16_t, std::int16_t) override {}
    void SetChannelFrequencyScalingFactor(std::int16_t, std::uint16_t, float) override {}
    float GetEffectsMasterScalingFactor() override { return effects; }
    float GetMusicMasterScalingFactor() override { return music; }

    // The duck cases: mission audio slots 0 and 1 of this frame.
    struct Slot {
        bool playing{};
        std::int32_t event{-1};
        bool hasPosition{};
        sa::Vector3 relative{};
    };
    bool recordVolume{};
    bool forceAudible{};
    float effects{1.f}, music{1.f};
    Slot slots[2]{};
    bool SpeechForceAudible() override { return forceAudible; }
    bool IsMissionAudioSampleFinished(std::uint8_t slot) override { return slot >= 2 || !slots[slot].playing; }
    std::int32_t GetMissionAudioEvent(std::uint8_t slot) override {
        return slot < 2 && slots[slot].playing ? slots[slot].event : -1;
    }
    bool GetMissionAudioPositionRelativeToCamera(std::uint8_t slot, sa::Vector3& out) override {
        if (slot >= 2 || !slots[slot].playing || !slots[slot].hasPosition) {
            return false;
        }
        out = slots[slot].relative;
        return true;
    }
};

constexpr std::int16_t kForecastWeathers[] = {16, 8, 0, 2, 13, 6, 11, 17, 9};

struct Harness {
    Recorder backend;
    sa::AudioRadioWorld world;
    sa::AudioVehicleRadioSettings car;
    Manager manager;
    std::vector<std::string> calls;
    std::uint32_t forecastMask{};
    sa::AudioUserTrackManager userTracks;
    int userCount{}, userMode{}, userIndex{}; // what the next Begin gives the user track manager

    void Begin(std::uint32_t seed, std::uint32_t time, int hours, int days, int month, int area, bool riots,
               std::uint32_t forecast, int pending, int special, float camera, int vehicleType, int station) {
        calls.clear();
        backend.calls = &calls;
        backend.random.Seed(seed);
        backend.clock = {};
        backend.clock.timeMs = backend.clock.timeMsPauseMode = time;
        backend.activeTrack = -1;
        backend.playingTrack = -1;
        world = {};
        world.gameHours = static_cast<std::uint8_t>(hours);
        world.gameDays = static_cast<std::uint8_t>(days);
        world.gameMonth = static_cast<std::uint8_t>(month);
        world.currArea = area;
        world.laRiotsActiveHere = riots;
        world.cameraAverageSpeed = camera;
        forecastMask = forecast;
        world.forecastWeather = [this](std::int16_t weather, std::int32_t hoursAhead) {
            calls.push_back("F:" + std::to_string(weather) + "," + std::to_string(hoursAhead));
            for (std::size_t i = 0; i < std::size(kForecastWeathers); ++i) {
                if (kForecastWeathers[i] == weather) {
                    return ((forecastMask >> i) & 1) != 0;
                }
            }
            return false;
        };
        car = {};
        car.radioType = static_cast<std::int8_t>(vehicleType);
        car.radioStation = static_cast<std::int8_t>(station);
        world.playerVehicle = vehicleType >= -1 && vehicleType != -2 ? &car : nullptr;
        manager.Initialise(backend, world, 0);
        // The harness zeroes the manager before Reset, so the play mode it last saw is 0.
        userTracks.InitialiseForTests(std::vector<sa::AudioUserTrackManager::Track>(static_cast<std::size_t>(userCount)),
                                      nullptr);
        userTracks.SetPlayMode(0);
        manager.SetUserTracks(&userTracks);
        userTracks.SetPlayMode(static_cast<std::int8_t>(userMode));
        userTracks.RestoreTrackIndex(userIndex);
        Access::SetSpecial(manager, static_cast<std::uint8_t>(pending), static_cast<std::int8_t>(special));
    }

    void SetTime(std::uint32_t time) { backend.clock.timeMs = backend.clock.timeMsPauseMode = time; }

    void Activate(std::uint32_t time) {
        Access::Active(manager) = Access::Requested(manager);
        Access::SetInitialised(manager, false);
        Access::SetMode(manager, Manager::Mode::Playing);
        Access::SetPlayBegin(manager, time);
    }

    // Service with the radio stopped and a station requested: radio off only takes the settings;
    // another station starts (and the stream reports it playing).
    void StartRequested(std::uint32_t time) {
        if (Access::Requested(manager).stationId == sa::radio::kOff) {
            Access::Active(manager) = Access::Requested(manager);
            Access::SetInitialised(manager, false);
        } else {
            Activate(time);
        }
    }

    void Dump(int station) { calls.push_back(Access::Dump(manager, station)); }
    std::string NextRand() {
        sa::CrtRandom copy = backend.random;
        return "N:" + std::to_string(copy.Next());
    }
};

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) {
        parts.push_back(part);
    }
    return parts;
}

void Compare(const std::string& line, const std::vector<std::string>& expected, const std::vector<std::string>& actual) {
    if (expected == actual) {
        return;
    }
    if (++failures <= 8) {
        std::cerr << "mismatch: " << line.substr(0, 200) << '\n';
        const std::size_t n = std::max(expected.size(), actual.size());
        for (std::size_t i = 0; i < n; ++i) {
            const std::string e = i < expected.size() ? expected[i] : "(none)";
            const std::string a = i < actual.size() ? actual[i] : "(none)";
            if (e != a) {
                std::cerr << "  at " << i << "\n    exe:  " << e.substr(0, 400) << "\n    port: " << a.substr(0, 400) << '\n';
                break;
            }
        }
    }
}

int Int(const std::string& s) { return s == "-" ? -2 : std::stoi(s); }

void RunSeq(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    const int station = Int(in[1]);
    std::uint32_t time = static_cast<std::uint32_t>(std::stoul(in[2]));
    int hours = Int(in[3]);
    const int days = Int(in[4]), month = Int(in[5]), area = Int(in[6]);
    const bool riots = Int(in[7]) != 0;
    const auto forecast = static_cast<std::uint32_t>(Int(in[8]));
    const int pending = Int(in[9]), special = Int(in[10]), bass = Int(in[11]);
    const float gain = Float(ParseHex(in[12]));
    const int steps = Int(in[13]), stopPlay = Int(in[14]), stopLength = Int(in[15]), away = Int(in[16]),
              awayHours = Int(in[17]);
    const bool skip = Int(in[18]) != 0;
    h.Begin(seed, time, hours, days, month, area, riots, forecast, pending, special, 0.f, -2, station);
    Manager& m = h.manager;
    const auto id = static_cast<std::int8_t>(station);
    h.Dump(station);
    m.StartRadio(id, static_cast<std::int8_t>(bass), gain, false);
    h.Dump(station);
    h.Activate(time);
    for (int step = 0; step < steps; ++step) {
        Access::AddHistory(m, id);
        h.backend.activeTrack = Access::Active(m).trackQueue[1];
        Access::Concatenate(m);
        h.Dump(station);
        time += 1000;
        h.SetTime(time);
    }
    auto& a = Access::Active(m);
    a.currTrackId = a.trackQueue[0];
    a.playTime = stopPlay;
    a.trackLengthMs = stopLength;
    a.currTrackType = a.trackTypes[0];
    Access::SetMode(m, Manager::Mode::Playing);
    Access::StopRadio(m);
    h.Dump(station);
    time += static_cast<std::uint32_t>(away);
    h.SetTime(time);
    hours = (hours + awayHours) % 24;
    h.world.gameHours = static_cast<std::uint8_t>(hours);
    Access::SetMode(m, Manager::Mode::Stopped);
    Access::SetInitialised(m, false);
    m.StartRadio(id, static_cast<std::int8_t>(bass), gain, skip);
    h.Dump(station);
    h.calls.push_back(h.NextRand());
}

void RunRetune(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    const int station = Int(in[1]);
    std::uint32_t time = static_cast<std::uint32_t>(std::stoul(in[2]));
    const float camera = Float(ParseHex(in[7]));
    const int vehicleType = Int(in[8]);
    h.Begin(seed, time, Int(in[3]), Int(in[4]), Int(in[5]), 0, false, static_cast<std::uint32_t>(Int(in[6])), 3, 0,
            camera, vehicleType, station);
    Manager& m = h.manager;
    m.StartRadio(static_cast<std::int8_t>(station), 0, 0.f, false);
    h.StartRequested(time);
    h.Dump(station);
    for (const std::string& frame : Split(in[9], ';')) {
        const auto colon = frame.find(':');
        const std::string press = frame.substr(0, colon);
        time += static_cast<std::uint32_t>(std::stoul(frame.substr(colon + 1)));
        h.SetTime(time);
        h.world.nextStationJustUp = press == "n";
        h.world.lastStationJustUp = press == "l";
        if (press[0] == 's') {
            m.RetuneRadio(static_cast<std::int8_t>(std::stoi(press.substr(1))));
        }
        Access::Retune(m);
        h.Dump(-1);
        if (m.CurrentMode() == Manager::Mode::Stopping) {
            Access::SetMode(m, Manager::Mode::Stopped);
        }
        if (Access::Initialised(m) && m.CurrentMode() == Manager::Mode::Stopped) {
            h.StartRequested(time);
        }
        h.calls.push_back("|");
    }
    h.Dump(-1);
    h.calls.push_back(h.NextRand());
}

// Service of a station waiting for its stream (0x4EB9A0, mode 1), then the Service after it.
void RunWait(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    const int station = Int(in[1]);
    std::uint32_t time = static_cast<std::uint32_t>(std::stoul(in[2]));
    const int code = Int(in[7]);
    const std::string& playing = in[8];
    h.Begin(seed, time, Int(in[3]), Int(in[4]), Int(in[5]), 0, false, static_cast<std::uint32_t>(Int(in[6])), 3, 0,
            0.f, -2, station);
    Manager& m = h.manager;
    m.StartRadio(static_cast<std::int8_t>(station), 0, 0.f, false);
    h.StartRequested(time);
    Access::SetMode(m, Manager::Mode::WaitingToPlay);
    auto& a = Access::Active(m);
    const std::int32_t head = a.trackQueue[0], next = a.trackQueue[1];
    if (playing == "head1") {
        a.trackQueue[1] = -1;
    }
    h.backend.playingTrack = playing == "next" ? next : playing == "head" || playing == "head1" ? head
        : playing == "other" ? 4321 : -1;
    h.Dump(station);
    m.Service(code, h.world);
    h.Dump(station);
    h.SetTime(time + 33);
    m.Service(-1, h.world);
    h.Dump(station);
    h.calls.push_back(h.NextRand());
}

// CheckForMissionStatsChanges frame by frame: "hours,days,month[,stat=value...]" each.
void RunStats(Harness& h, const std::vector<std::string>& in) {
    h.userCount = h.userMode = h.userIndex = 0;
    h.Begin(1, 1000, 0, 1, 1, 0, false, 0, 3, -1, 0.f, -2, 0);
    h.calls.clear();
    std::vector<int> statics;
    for (const std::string& v : Split(in[0], ',')) {
        statics.push_back(std::stoi(v));
    }
    Access::SetStatics(h.manager, statics);
    std::map<int, int> stats;
    h.world.statValue = [&stats](std::uint16_t id) { return static_cast<float>(stats[id]); };
    for (const std::string& frame : Split(in[1], ';')) {
        const std::vector<std::string> parts = Split(frame, ',');
        h.world.gameHours = static_cast<std::uint8_t>(std::stoi(parts[0]));
        h.world.gameDays = static_cast<std::uint8_t>(std::stoi(parts[1]));
        h.world.gameMonth = static_cast<std::uint8_t>(std::stoi(parts[2]));
        for (std::size_t i = 3; i < parts.size(); ++i) {
            const auto eq = parts[i].find('=');
            stats[std::stoi(parts[i].substr(0, eq))] = std::stoi(parts[i].substr(eq + 1));
        }
        Access::CheckStats(h.manager);
        h.calls.push_back(Access::Statics(h.manager));
    }
    h.world.statValue = nullptr;
}

void RunUser(Harness& h, const std::vector<std::string>& in) {
    h.calls.clear();
    sa::CrtRandom random;
    random.Seed(static_cast<std::uint32_t>(std::stoul(in[0])));
    sa::AudioUserTrackManager tracks;
    tracks.InitialiseForTests(std::vector<sa::AudioUserTrackManager::Track>(static_cast<std::size_t>(Int(in[1]))), nullptr);
    tracks.SetPlayMode(static_cast<std::int8_t>(Int(in[2])));
    tracks.RestoreTrackIndex(Int(in[3]));
    for (int i = 0; i < Int(in[4]); ++i) {
        const std::int32_t picked = tracks.SelectUserTrackIndex(random);
        h.calls.push_back("U:" + std::to_string(picked) + "," + std::to_string(tracks.TrackIndex()));
    }
    sa::CrtRandom copy = random;
    h.calls.push_back("N:" + std::to_string(copy.Next()));
}

// seq for station 12 with user tracks; the play mode of each step is set before it.
void RunUserConcatenation(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    std::uint32_t time = static_cast<std::uint32_t>(std::stoul(in[1]));
    h.userCount = Int(in[5]);
    h.userMode = Int(in[6]);
    h.userIndex = Int(in[7]);
    const bool advance = Int(in[8]) != 0;
    const int stopPlay = Int(in[9]), away = Int(in[10]);
    h.Begin(seed, time, Int(in[2]), Int(in[3]), Int(in[4]), 0, false, 0, 3, 0, 0.f, -2, 12);
    Manager& m = h.manager;
    const std::int8_t id = sa::radio::kUserTracks;
    h.Dump(id);
    m.StartRadio(id, 0, 0.f, false);
    h.Dump(id);
    h.Activate(time);
    for (const std::string& mode : Split(in[11], ',')) {
        h.userTracks.SetPlayMode(static_cast<std::int8_t>(std::stoi(mode)));
        Access::AddHistory(m, id);
        h.backend.activeTrack = advance ? Access::Active(m).trackQueue[1] : -1;
        Access::Concatenate(m);
        h.Dump(id);
        h.calls.push_back("U:" + std::to_string(h.userTracks.TrackIndex()));
        time += 1000;
        h.SetTime(time);
    }
    auto& a = Access::Active(m);
    a.currTrackId = a.trackQueue[0];
    a.playTime = stopPlay;
    a.trackLengthMs = 200000;
    a.currTrackType = a.trackTypes[0];
    Access::SetMode(m, Manager::Mode::Playing);
    Access::StopRadio(m);
    h.Dump(id);
    time += static_cast<std::uint32_t>(away);
    h.SetTime(time);
    Access::SetMode(m, Manager::Mode::Stopped);
    Access::SetInitialised(m, false);
    m.StartRadio(id, 0, 0.f, false);
    h.Dump(id);
    h.calls.push_back(h.NextRand());
    h.userCount = h.userMode = h.userIndex = 0;
}

// UpdateRadioVolumes frame by frame (bug 236). Each frame: slot 0 and 1 as "-" (finished),
// "event" (no position) or "event@x/y/z" (hex bits of the offset from the camera).
void RunDuck(Harness& h, const std::vector<std::string>& in) {
    h.Begin(1, 1000, 0, 1, 1, 0, false, 0, 3, -1, 0.f, -2, 0);
    h.calls.clear();
    h.backend.effects = Float(ParseHex(in[0]));
    h.backend.music = Float(ParseHex(in[1]));
    h.backend.forceAudible = Int(in[2]) != 0;
    h.backend.clock.paused = Int(in[3]) != 0;
    h.world.widescreen = Int(in[5]) != 0;
    h.backend.clock.slowMotion = Float(ParseHex(in[6])) < 1.0f;
    Access::SetVolumeState(h.manager, Int(in[4]) != 0, Int(in[7]) != 0, static_cast<std::int8_t>(Int(in[8])),
                           Float(ParseHex(in[9])), Float(ParseHex(in[10])));
    h.backend.recordVolume = true;
    for (const std::string& frame : Split(in[11], ';')) {
        const std::vector<std::string> slots = Split(frame, ',');
        for (std::size_t i = 0; i < 2; ++i) {
            Recorder::Slot& slot = h.backend.slots[i];
            slot = {};
            if (slots[i] == "-") {
                continue;
            }
            slot.playing = true;
            const std::size_t at = slots[i].find('@');
            slot.event = std::stoi(slots[i].substr(0, at));
            if (at != std::string::npos) {
                const std::vector<std::string> v = Split(slots[i].substr(at + 1), '/');
                slot.hasPosition = true;
                slot.relative = {Float(ParseHex(v[0])), Float(ParseHex(v[1])), Float(ParseHex(v[2]))};
            }
        }
        Access::UpdateVolumes(h.manager);
        h.calls.push_back(Access::Ducking(h.manager));
    }
    h.backend.recordVolume = false;
    h.backend.forceAudible = false;
    h.backend.effects = h.backend.music = 1.f;
    for (Recorder::Slot& slot : h.backend.slots) {
        slot = {};
    }
}

// StopRadio (0x4E9820) from a given mode and set of pending requests, with or without the car.
void RunStop(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    const auto time = static_cast<std::uint32_t>(std::stoul(in[1]));
    h.Begin(seed, time, Int(in[2]), Int(in[3]), Int(in[4]), 0, false, 0, 3, 0, 0.f, -2, 5);
    Manager& m = h.manager;
    const int active = Int(in[15]);
    Access::SetStopState(m, Int(in[5]), Int(in[6]) != 0, Int(in[7]), Int(in[8]), Int(in[9]), Int(in[10]),
                         static_cast<std::uint32_t>(std::stoul(in[11])), Int(in[12]) != 0, Int(in[13]) != 0,
                         Int(in[14]) != 0, static_cast<std::int8_t>(active));
    auto& a = Access::Active(m);
    a.playTime = 1000;
    a.trackLengthMs = 9000;
    a.currTrackType = Manager::TrackType::Track;
    h.backend.clock.paused = Int(in[16]) != 0;
    h.car = {};
    h.car.radioStation = 7;
    h.car.bassSetting = 0;
    m.StopRadio(Int(in[18]) != 0 ? &h.car : nullptr, Int(in[17]) != 0);
    h.backend.clock.paused = false;
    h.Dump(active);
    h.calls.push_back("R:" + std::to_string(h.car.radioStation) + "," + std::to_string(h.car.bassSetting));
    h.calls.push_back(h.NextRand());
}

// StartRadio for a vehicle (0x4EB550) with what the last car left.
void RunCar(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    const int station = Int(in[1]), vehicleType = Int(in[2]);
    const auto time = static_cast<std::uint32_t>(std::stoul(in[3]));
    h.Begin(seed, time, Int(in[4]), Int(in[5]), Int(in[6]), 0, false, 0, 3, 0, 0.f, vehicleType, station);
    Manager& m = h.manager;
    h.car.bassSetting = static_cast<std::int8_t>(Int(in[7]));
    h.car.bassFactor = Float(ParseHex(in[8]));
    Access::SetCarMemory(m, Int(in[9]) != 0, Int(in[10]), static_cast<std::uint32_t>(std::stoul(in[11])),
                         static_cast<std::int8_t>(Int(in[12])), static_cast<std::int8_t>(Int(in[13])));
    m.StartRadio(h.car);
    h.Dump(-1);
    h.calls.push_back(h.NextRand());
}

// WCTR's show choice over the mission stats, each pick added to the history.
void RunTalk(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    h.Begin(seed, 300000, 12, 5, 6, 0, false, 0, 3, 0, 0.f, -2, 11);
    Manager& m = h.manager;
    std::map<int, int> stats;
    for (const std::string& pair : Split(in[1], ',')) {
        const auto eq = pair.find('=');
        stats[std::stoi(pair.substr(0, eq))] = std::stoi(pair.substr(eq + 1));
    }
    h.world.statValue = [&stats](std::uint16_t id) {
        const auto it = stats.find(id);
        return it == stats.end() ? 0.f : static_cast<float>(it->second);
    };
    for (int i = 0; i < Int(in[2]); ++i) {
        const std::int8_t show = Access::ChooseMusic(m, sa::radio::kTalk);
        h.calls.push_back("W:" + std::to_string(show));
        Access::AddMusic(m, sa::radio::kTalk, show);
    }
    h.world.statValue = nullptr;
    h.Dump(sa::radio::kTalk);
    h.calls.push_back(h.NextRand());
}

// Service with the stream stopped and a station requested.
void RunBegin(Harness& h, const std::vector<std::string>& in) {
    const auto seed = static_cast<std::uint32_t>(std::stoul(in[0]));
    const int station = Int(in[1]), vehicleType = Int(in[2]);
    const auto time = static_cast<std::uint32_t>(std::stoul(in[3]));
    h.Begin(seed, time, Int(in[4]), Int(in[5]), Int(in[6]), 0, false, static_cast<std::uint32_t>(Int(in[7])), 3, 0,
            0.f, vehicleType, station);
    Manager& m = h.manager;
    Access::SetBassEnhance(m, Int(in[8]) != 0);
    m.StartRadio(static_cast<std::int8_t>(station), static_cast<std::int8_t>(Int(in[9])), Float(ParseHex(in[10])), false);
    h.Dump(-1);
    m.Service(Int(in[11]), h.world);
    h.Dump(-1);
    h.calls.push_back(h.NextRand());
}

void RunName(Harness& h, const std::vector<std::string>& in) {
    const int requested = Int(in[0]), listed = Int(in[1]), down = Int(in[2]), display = Int(in[3]);
    const int vehicleType = Int(in[4]);
    const bool inVehicle = Int(in[5]) != 0;
    const bool userPause = Int(in[6]) != 0, codePause = Int(in[7]) != 0, widescreen = Int(in[8]) != 0,
               replay = Int(in[9]) == 1;
    const sa::ui::Screen screen{Int(in[10]), Int(in[11])};
    const auto time = static_cast<std::uint32_t>(std::stoul(in[12]));
    const auto until = static_cast<std::uint32_t>(std::stoul(in[13]));
    h.Begin(1, time, 0, 1, 1, 0, false, 0, 3, -1, 0.f, vehicleType, 0);
    h.calls.clear();
    Access::SetName(h.manager, display != 0, until, listed, down, static_cast<std::int8_t>(requested));
    const sa::AudioRadioNameDisplay shown = h.manager.DisplayRadioStationName(userPause, codePause, widescreen, inVehicle, replay);
    if (shown.shown) {
        const sa::ui::RadioNameLayout layout = sa::ui::GetRadioNameLayout(screen);
        h.calls.push_back("G:" + std::to_string(shown.station));
        h.calls.push_back("C:" + Access::Hex(layout.scaleX) + "," + Access::Hex(layout.scaleY));
        h.calls.push_back(std::string("H:") + (shown.retuning ? "8" : "6"));
        h.calls.push_back("T:" + Access::Hex(layout.x) + "," + Access::Hex(layout.y));
    }
    h.calls.push_back(Access::NameState(h.manager));
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: radio_comparison <fixture.txt>\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::cerr << "cannot open " << argv[1] << '\n';
        return 2;
    }
    Harness h;
    std::string line;
    std::size_t cases{};
    while (std::getline(file, line)) {
        const std::vector<std::string> tokens = Split(line, ' ');
        if (tokens.empty()) {
            continue;
        }
        std::size_t bar = 1;
        while (bar < tokens.size() && tokens[bar] != "|") {
            ++bar;
        }
        const std::vector<std::string> in(tokens.begin() + 1, tokens.begin() + static_cast<std::ptrdiff_t>(bar));
        const std::vector<std::string> expected(tokens.begin() + static_cast<std::ptrdiff_t>(std::min(bar + 1, tokens.size())),
                                                tokens.end());
        const std::string& kind = tokens[0];
        if (kind == "key") {
            Compare(line, expected, {Manager::GetRadioStationNameKey(static_cast<std::int8_t>(Int(in[0])))});
        } else if (kind == "seq") {
            RunSeq(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "retune") {
            RunRetune(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "uretune") {
            h.userCount = 3;
            RunRetune(h, in);
            h.userCount = 0;
            Compare(line, expected, h.calls);
        } else if (kind == "stats") {
            RunStats(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "user") {
            RunUser(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "ucat") {
            RunUserConcatenation(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "wait") {
            RunWait(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "duck") {
            RunDuck(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "name") {
            RunName(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "stop") {
            RunStop(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "car") {
            RunCar(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "talk") {
            RunTalk(h, in);
            Compare(line, expected, h.calls);
        } else if (kind == "begin") {
            RunBegin(h, in);
            Compare(line, expected, h.calls);
        } else {
            std::cerr << "unknown case " << kind << '\n';
            ++failures;
        }
        ++cases;
    }
    std::cout << cases << " radio cases, " << failures << " mismatches\n";
    return failures == 0 && cases > 0 ? 0 : 1;
}
