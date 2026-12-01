#include "AudioRadio.h"
#include "AudioSoundManager.h"
#include "AudioUserTracks.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

// The user track player (CAEUserRadioTrackManager 0x4F2FB0..0x4F4BA0, CAEWaveDecoder 0x503250) and
// the station-12 paths of CAERadioTrackManager::Service (0x4EB9A0) the executable comparison does
// not run: the end of a user track (-6) and the track skip key. docs/notes/radio.ru.md.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

template <typename T>
void Put(std::vector<std::uint8_t>& out, T value) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

// A canonical RIFF header and `dataBytes` of silence.
std::vector<std::uint8_t> Wave(std::uint16_t channels, std::uint16_t bits, std::uint32_t rate, std::uint32_t dataBytes) {
    std::vector<std::uint8_t> w;
    w.insert(w.end(), {'R', 'I', 'F', 'F'});
    Put<std::uint32_t>(w, 36 + dataBytes);
    w.insert(w.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    Put<std::uint32_t>(w, 16);
    Put<std::uint16_t>(w, 1);
    Put(w, channels);
    Put(w, rate);
    Put<std::uint32_t>(w, rate * channels * bits / 8);
    Put<std::uint16_t>(w, static_cast<std::uint16_t>(channels * bits / 8));
    Put(w, bits);
    w.insert(w.end(), {'d', 'a', 't', 'a'});
    Put(w, dataBytes);
    w.resize(w.size() + dataBytes, 0);
    return w;
}

void WriteFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

class Backend final : public sa::AudioRadioBackend {
public:
    sa::AudioClock clock;
    sa::CrtRandom random;
    std::int32_t activeTrack{-1}, playingTrack{-1}, trackPlayTime{-6};
    int plays{}, stops{}, hardwareServices{};
    std::uint32_t lastTrack{};
    std::int32_t lastNext{};
    bool lastUser{}, lastNextUser{};

    const sa::AudioClock& Clock() override { return clock; }
    sa::CrtRandom& Random() override { return random; }
    void ReportFrontendAudioEvent(std::int32_t) override {}
    void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t, std::uint8_t, bool user,
                   bool nextUser) override {
        ++plays;
        lastTrack = trackId;
        lastNext = nextTrackId;
        lastUser = user;
        lastNextUser = nextUser;
    }
    void StartTrackPlayback() override {}
    void StopTrack() override { ++stops; }
    std::int32_t GetActiveTrackID() override { return activeTrack; }
    std::int32_t GetPlayingTrackID() override { return playingTrack; }
    std::int32_t GetTrackLengthMs() override { return 200000; }
    std::int32_t GetTrackPlayTime() override { return trackPlayTime; }
    void ServiceHardware() override { ++hardwareServices; }
    void SetBassSetting(sa::AudioBassSetting, float) override {}
    void SetChannelVolume(std::int16_t, std::uint16_t, float) override {}
    void SetChannelFlags(std::int16_t, std::uint16_t, std::int16_t) override {}
    void SetChannelFrequencyScalingFactor(std::int16_t, std::uint16_t, float) override {}
    float GetEffectsMasterScalingFactor() override { return 1.f; }
    float GetMusicMasterScalingFactor() override { return 1.f; }
};

void UserTrackFiles(const std::filesystem::path& dir) {
    // Three entries: a wave file, a WMA file (no decoder) and a wave file that is too short.
    const std::string paths[] = {(dir / "a.wav").string(), (dir / "b.wma").string(), (dir / "c.wav").string()};
    std::vector<std::uint8_t> ufiles, utrax;
    const std::int32_t types[] = {sa::user_track_type::kWave, sa::user_track_type::kWma, sa::user_track_type::kWave};
    for (int i = 0; i < 3; ++i) {
        Put<std::uint32_t>(utrax, static_cast<std::uint32_t>(ufiles.size()));
        Put<std::uint32_t>(utrax, static_cast<std::uint32_t>(paths[i].size()));
        Put<std::int32_t>(utrax, types[i]);
        ufiles.insert(ufiles.end(), paths[i].begin(), paths[i].end());
    }
    WriteFile(dir / "sa-utrax.dat", utrax);
    WriteFile(dir / "sa-ufiles.dat", ufiles);
    WriteFile(dir / "a.wav", Wave(2, 16, 44100, 44100 * 4 * 8)); // 8 s
    WriteFile(dir / "b.wma", {1, 2, 3});
    WriteFile(dir / "c.wav", Wave(2, 16, 44100, 44100 * 4 * 6)); // 6 s
}

void TestFiles() {
    const auto dir = std::filesystem::temp_directory_path() / "sa_radio_user_tracks_behavior";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    UserTrackFiles(dir);
    sa::AudioUserTrackManager tracks;
    std::vector<std::string> logged;
    tracks.notPortedLog = [&](const std::string& what) { logged.push_back(what); };
    Check(tracks.Initialise(dir) && tracks.Loaded() && tracks.Count() == 3, "sa-utrax.dat lists three tracks");
    Check(tracks.GetTrackPath(0) == (dir / "a.wav").string(), "the path comes from sa-ufiles.dat");
    Check(!tracks.GetTrackPath(3) && !tracks.GetTrackPath(-1), "no path past the list");
    auto decoder = tracks.LoadUserTrack(0);
    Check(decoder && decoder->Initialise(), "a 16-bit stereo wave of 8 s opens");
    if (decoder) {
        Check(decoder->GetStreamLengthMs() == 8000 && decoder->GetSampleRate() == 44100, "wave length and rate");
        Check(decoder->GetStreamPlayTimeMs() == 0, "the cursor starts after the header");
        decoder->SetCursor(1001);
        // 1001 * 0.001 * 176400 + 44 = 176620.4 -> 176620 (even); 176576 / 176400 * 1000 =
        // 1000.998 truncates to 1000, as the executable's _ftol does.
        Check(decoder->GetStreamPlayTimeMs() == 1000, "SetCursor and the play time truncate");
        std::vector<std::uint8_t> buffer(4096);
        Check(decoder->FillBuffer(buffer.data(), buffer.size()) == buffer.size(), "the wave fills a buffer");
    }
    Check(!tracks.LoadUserTrack(1) && logged.size() == 1, "a WMA track is refused and logged");
    Check(!tracks.LoadUserTrack(1) && logged.size() == 1, "logged once");
    auto shortTrack = tracks.LoadUserTrack(2);
    Check(shortTrack && !shortTrack->Initialise(), "a user track under 7 s is refused (0x5032E8)");
    sa::WaveStreamDecoder mono(0, Wave(1, 16, 44100, 44100 * 2 * 10));
    Check(!mono.Initialise(), "a mono wave is refused");
    sa::WaveStreamDecoder eightBit(0, Wave(2, 8, 44100, 44100 * 2 * 10));
    Check(!eightBit.Initialise(), "an 8-bit wave is refused");
    sa::AudioUserTrackManager none;
    Check(!none.Initialise(dir / "missing") && none.Count() == 0 && !none.LoadUserTrack(0), "no list, no tracks");
    std::filesystem::remove_all(dir);
}

void TestSelect() {
    sa::CrtRandom random;
    random.Seed(5);
    sa::AudioUserTrackManager tracks;
    tracks.InitialiseForTests(std::vector<sa::AudioUserTrackManager::Track>(4), nullptr);
    tracks.SetPlayMode(sa::user_track_mode::kSequential);
    tracks.RestoreTrackIndex(-1);
    Check(tracks.SelectUserTrackIndex(random) == 0 && tracks.SelectUserTrackIndex(random) == 1, "sequential from -1");
    tracks.RestoreTrackIndex(3);
    Check(tracks.SelectUserTrackIndex(random) == 0, "sequential wraps");
    tracks.SetPlayMode(sa::user_track_mode::kRandom);
    std::int32_t last = tracks.TrackIndex();
    bool repeated = false;
    for (int i = 0; i < 200; ++i) {
        const std::int32_t picked = tracks.SelectUserTrackIndex(random);
        repeated = repeated || picked == last || picked < 0 || picked > 3;
        last = picked;
    }
    Check(!repeated, "random never repeats the last track");
    tracks.SetUserTrackIndex(-1);
    Check(tracks.TrackIndex() == last, "SetUserTrackIndex(-1) keeps the index");
    tracks.SetPlayMode(3);
    Check(tracks.SelectUserTrackIndex(random) == -1, "an unknown mode picks nothing");
}

struct Radio {
    Backend backend;
    sa::AudioRadioWorld world;
    sa::AudioVehicleRadioSettings car;
    sa::AudioRadioTrackManager manager;
    sa::AudioUserTrackManager tracks;

    Radio() {
        backend.random.Seed(7);
        backend.clock.timeMs = backend.clock.timeMsPauseMode = 100000;
        car.radioType = 0;
        car.radioStation = sa::radio::kUserTracks;
        world.playerVehicle = &car;
        manager.Initialise(backend, world, 0);
        tracks.InitialiseForTests(std::vector<sa::AudioUserTrackManager::Track>(5), nullptr);
        tracks.SetPlayMode(sa::user_track_mode::kSequential);
        tracks.RestoreTrackIndex(1);
        manager.SetUserTracks(&tracks);
    }

    // Starts station 12 and services it to Playing.
    void Play() {
        manager.StartRadio(sa::radio::kUserTracks, 0, 0.f, false);
        manager.Service(-1, world);
        manager.Service(-1, world);
        backend.playingTrack = manager.Active().trackQueue[0];
        manager.Service(-2, world);
    }
};

void TestStation() {
    Radio r;
    r.Play();
    Check(r.manager.CurrentMode() == sa::AudioRadioTrackManager::Mode::Playing, "station 12 plays with user tracks");
    Check(r.manager.Active().trackTypes[0] == sa::AudioRadioTrackManager::TrackType::UserTrack ||
              r.manager.Active().trackTypes[0] == sa::AudioRadioTrackManager::TrackType::Advert,
          "it queues user tracks (or an advert first)");
    // The user track ended (-6) while the stream still holds it: the next queued one is moved up and
    // a new one queued, and the station starts again.
    r.backend.activeTrack = r.manager.Active().trackQueue[0];
    const std::int32_t next = r.manager.Active().trackQueue[1];
    const std::int32_t index = r.tracks.TrackIndex();
    r.manager.Service(-6, r.world);
    Check(r.manager.Active().trackQueue[0] == next, "-6: the queued user track comes next");
    Check(r.manager.Active().trackQueue[1] == (index + 1) % 5, "-6: a new user track after it");
    Check(r.manager.CurrentMode() == sa::AudioRadioTrackManager::Mode::Starting, "-6: the station starts again");
    r.manager.Service(-1, r.world);
    Check(r.backend.lastUser && r.backend.lastNextUser, "the hardware is told both are user tracks");

    // The track skip key: the radio stops (serviced with the hardware until stopped) and starts
    // the station again.
    Radio s;
    s.Play();
    s.world.trackSkipJustDown = true;
    s.backend.trackPlayTime = -6;
    s.manager.Service(-1, s.world);
    s.world.trackSkipJustDown = false;
    Check(s.backend.hardwareServices > 0 && s.backend.stops > 0, "the skip stops the track and services the hardware");
    Check(s.manager.IsRadioOn() && s.manager.Requested().stationId == sa::radio::kUserTracks,
          "the skip starts station 12 again");

    // Without tracks station 12 is skipped by RetuneRadio.
    Radio t;
    t.tracks.InitialiseForTests({}, nullptr);
    t.manager.RetuneRadio(sa::radio::kUserTracks);
    t.manager.Service(-1, t.world);
    Check(t.manager.Requested().stationId != sa::radio::kUserTracks, "no user tracks: RetuneRadio(12) is radio off");
}


}

int main() {
    TestFiles();
    TestSelect();
    TestStation();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "radio user tracks: all checks passed\n";
    return 0;
}
