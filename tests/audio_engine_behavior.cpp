#include "AudioEngine.h"
#include "ExeTablesForTests.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// The audio engine on a synthetic installation (two banks of generated tones), and, with the
// player's game folder as argument, on the real banks and the radio streams (read only).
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

class MemoryFiles final : public sa::AudioFileSystem {
public:
    std::map<std::string, std::vector<std::uint8_t>> files;
    std::int64_t ReadAt(const std::string& path, std::uint64_t offset, void* destination, std::size_t size) override {
        const auto found = files.find(path);
        if (found == files.end()) {
            return -1;
        }
        if (offset >= found->second.size()) {
            return 0;
        }
        const std::size_t n = std::min<std::size_t>(size, found->second.size() - offset);
        std::memcpy(destination, found->second.data() + offset, n);
        return static_cast<std::int64_t>(n);
    }
    std::int64_t FileSize(const std::string& path) override {
        const auto found = files.find(path);
        return found == files.end() ? -1 : static_cast<std::int64_t>(found->second.size());
    }
};

// A bank of sounds: each a 16-bit tone of the given length.
std::vector<std::uint8_t> Bank(const std::vector<std::pair<std::uint32_t, std::int32_t>>& sounds, std::uint32_t& dataBytes) {
    std::vector<std::uint8_t> header;
    Put<std::int16_t>(header, static_cast<std::int16_t>(sounds.size()));
    Put<std::int16_t>(header, 0);
    std::vector<std::uint8_t> data;
    for (std::size_t i = 0; i < 400; ++i) {
        if (i < sounds.size()) {
            Put<std::uint32_t>(header, static_cast<std::uint32_t>(data.size()));
            Put<std::int32_t>(header, sounds[i].second);
            Put<std::uint16_t>(header, 22050);
            Put<std::int16_t>(header, static_cast<std::int16_t>(-100 * static_cast<int>(i))); // headroom
            for (std::uint32_t s = 0; s < sounds[i].first; ++s) {
                Put<std::int16_t>(data, static_cast<std::int16_t>(8000 * std::sin(s * 0.1)));
            }
        } else {
            Put<std::uint32_t>(header, 0);
            Put<std::int32_t>(header, 0);
            Put<std::uint32_t>(header, 0);
        }
    }
    dataBytes = static_cast<std::uint32_t>(data.size());
    header.insert(header.end(), data.begin(), data.end());
    return header;
}

MemoryFiles SyntheticInstall() {
    MemoryFiles fs;
    // 45 slots of 128 KiB; banks 0 (feet generic), 59 (frontend game), 60 (frontend menu) in pack "GENRL".
    std::vector<std::uint8_t> slots;
    Put<std::uint16_t>(slots, 45);
    for (int i = 0; i < 45; ++i) {
        std::vector<std::uint8_t> slot(0x12D4, 0);
        const std::uint32_t size = 0x20000;
        std::memcpy(&slot[4], &size, 4);
        slots.insert(slots.end(), slot.begin(), slot.end());
    }
    fs.files["AUDIO\\CONFIG\\BANKSLOT.DAT"] = slots;
    std::vector<std::uint8_t> pack;
    std::vector<std::uint8_t> lookup(144 * 12, 0);
    const auto addBank = [&](int id, const std::vector<std::pair<std::uint32_t, std::int32_t>>& sounds) {
        std::uint32_t bytes = 0;
        const auto bank = Bank(sounds, bytes);
        const auto offset = static_cast<std::uint32_t>(pack.size());
        pack.insert(pack.end(), bank.begin(), bank.end());
        lookup[static_cast<std::size_t>(id) * 12] = 0;
        std::memcpy(&lookup[static_cast<std::size_t>(id) * 12 + 4], &offset, 4);
        std::memcpy(&lookup[static_cast<std::size_t>(id) * 12 + 8], &bytes, 4);
    };
    addBank(0, {{2205, -1}, {2205, -1}, {2205, -1}, {2205, -1}, {2205, -1}, {2205, -1}, {2205, -1}}); // 100 ms each
    addBank(59, std::vector<std::pair<std::uint32_t, std::int32_t>>(30, {2205, -1}));
    addBank(60, {{2205, -1}, {2205, -1}, {2205, -1}, {2205, -1}, {2205, -1}, {2205, -1}, {4410, -1}, {4410, -1},
                 {22050, 11025}}); // sound 8: 1 s with the loop from 0.5 s
    // Bank 51 (general doors): the garage door loop 0 and the stop 2, 1 s each.
    addBank(51, {{22050, -1}, {22050, -1}, {22050, -1}});
    // Bank 143 (general weapons): sound 28 is the spray paint, 2.5 s.
    std::vector<std::pair<std::uint32_t, std::int32_t>> weapons(28, {10, -1});
    weapons.push_back({55125, -1});
    addBank(143, weapons);
    fs.files["AUDIO\\CONFIG\\BANKLKUP.DAT"] = lookup;
    std::vector<std::uint8_t> paks(52, 0);
    std::memcpy(paks.data(), "GENRL", 5);
    fs.files["AUDIO\\CONFIG\\PAKFILES.DAT"] = paks;
    fs.files["AUDIO\\SFX\\GENRL"] = pack;
    std::vector<std::uint8_t> streams(16, 0);
    std::memcpy(streams.data(), "AA", 2);
    fs.files["AUDIO\\CONFIG\\STRMPAKS.DAT"] = streams;
    fs.files["AUDIO\\CONFIG\\TRAKLKUP.DAT"] = std::vector<std::uint8_t>(12, 0);
    std::vector<std::uint8_t> volumes(45401, 0);
    volumes[sa::audio_event::kFrontendSelect] = static_cast<std::uint8_t>(-6);
    volumes[sa::audio_event::kFrontendWakeupAmplifier] = static_cast<std::uint8_t>(-100);
    fs.files["AUDIO\\CONFIG\\EVENTVOL.DAT"] = volumes;
    return fs;
}

double Energy(const std::vector<float>& buffer, int channel) {
    double e = 0;
    for (std::size_t i = static_cast<std::size_t>(channel); i < buffer.size(); i += 2) {
        e += buffer[i] * buffer[i];
    }
    return e;
}

void UtilityChecks() {
    // CAEAudioUtility on the CRT rand(): seed 1 gives 41, 18467, 6334, 26500.
    sa::CrtRandom random(1);
    Check(sa::AudioRandomInt(random, 0, 3) == 0, "41 * 2^-15 * 4 truncates to 0");
    Check(sa::AudioRandomInt(random, -3, 3) == 0, "18467 * 2^-15 * 7 - 3 = 0");
    const float f = sa::AudioRandomFloat(random, -1.f, 1.f);
    Check(std::fabs(f - (6334 / 32767.0f * 2.f - 1.f)) < 1e-6f, "float range uses 1/32767");
    Check(!sa::AudioResolveProbability(random, 0.5f), "26500/32767 is not under 0.5");

    Check(sa::AudioEnvironment::GetDistanceAttenuation(4.99f) == 0.f, "no attenuation below 5 m");
    Check(std::fabs(sa::AudioEnvironment::GetDistanceAttenuation(5.0f) + 0.38f) < 1e-6f, "5 m is -0.38 dB");
    Check(sa::AudioEnvironment::GetDistanceAttenuation(128.f) == -100.f, "beyond the table is silence");
    Check(sa::AudioEnvironment::GetDirectionalMikeAttenuation({0, 1, 0}) == 0.f, "in front: no mike attenuation");
    Check(sa::AudioEnvironment::GetDirectionalMikeAttenuation({0, -1, 0}) == -6.f, "behind: -6 dB");
    const float doppler = sa::AudioEnvironment::GetDopplerRelativeFrequency(10.f, 9.f, 1000, 1100, 1.f, false);
    Check(std::fabs(doppler - 340.f / 330.f) < 1e-5f, "approaching at 10 m/s raises the pitch by 340/330");

    // Camera space: the camera looks north (+y) from the origin; right points left as in RenderWare.
    sa::AudioListener l;
    l.position = {0, 0, 0};
    l.forward = {0, 1, 0};
    l.right = {-1, 0, 0};
    l.up = {0, 0, 1};
    l.hasPlayer = true;
    l.playerPosition = {0, 0, 0};
    const sa::Vector3 east = sa::AudioEnvironment::GetPositionRelativeToCamera(l, {5, 0, 0});
    Check(east.x > 4.9f && std::fabs(east.y) < 1e-4f, "a sound east of a north-facing camera is on its right");
    float left = 0, right = 0;
    sa::AudioPanGains(east, left, right);
    Check(right > 0.99f && left < 0.01f, "it pans right");

    // 0x4D80B0: modes 7, 8 and 16 hear from 2 m behind the camera, the rest from up to 0.5 m
    // ahead of it towards the player; MODE_CAMERA (46) alone skips the slow-motion pitch.
    for (std::int16_t mode = -1; mode < 70; ++mode) {
        sa::AudioListener m = l;
        sa::SetAudioListenerCameraMode(m, mode);
        Check(m.firstPersonMode == (mode == 7 || mode == 8 || mode == 16), "first-person listener modes 7, 8, 16");
        Check(m.cameraMode == (mode == 46), "the photo camera mode is 46");
    }
    {
        sa::AudioListener m = l;
        m.playerPosition = {0, -10, 0}; // far behind: the listener moves 0.5 m ahead
        const sa::Vector3 ahead = sa::AudioEnvironment::GetPositionRelativeToCamera(m, {0, 5, 0});
        Check(std::fabs(ahead.y - 4.5f) < 1e-4f, "third person: 0.5 m ahead of the camera");
        sa::SetAudioListenerCameraMode(m, 16);
        const sa::Vector3 behind = sa::AudioEnvironment::GetPositionRelativeToCamera(m, {0, 5, 0});
        Check(std::fabs(behind.y - 7.f) < 1e-4f, "first person: 2 m behind the camera");
        m.playerPosition = {0, -0.7f, 0};
        sa::SetAudioListenerCameraMode(m, 56); // the cinematic heli chase: an ordinary camera mode
        const sa::Vector3 near = sa::AudioEnvironment::GetPositionRelativeToCamera(m, {0, 5, 0});
        Check(std::fabs(near.y - 4.8f) < 1e-4f, "heli chase: (distance - 0.5) ahead, at most 0.5");
    }

    const auto step = [](float now, float stepTime, int move) {
        sa::AudioFootstepInputs in;
        in.isStanding = true;
        in.hasWalkAnim = true;
        in.walkBlend = 1.f;
        in.walkTotalTime = 1.5f;
        in.walkCurrentTime = now;
        in.walkTimeStep = stepTime;
        in.moveState = move;
        return sa::AudioPlayFootSteps(in);
    };
    Check(step(0.11f, 0.02f, 4).event == sa::audio_event::kPedFootstepLeft, "left foot at total/15");
    Check(step(0.13f, 0.02f, 4).event == 0, "only once");
    const auto right2 = step(0.86f, 0.02f, 6);
    Check(right2.event == sa::audio_event::kPedFootstepRight && right2.volume == -6.f && right2.speed == 1.1f,
          "right foot at total/2 + total/15 while running: -6 dB, 1.1");
}

void SyntheticEngineChecks() {
    MemoryFiles fs = SyntheticInstall();
    sa::CrtRandom random(1);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    sa::AudioHardware& hw = engine.Hardware();
    sa::AudioFrameInputs in;
    in.clock.timeMs = 1000;
    in.clock.timeMsPauseMode = 1000;
    in.listener.hasPlayer = true;
    const auto frame = [&] {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        in.clock.timeMsPauseMode += 33;
        engine.Service(in);
    };

    // The frontend entity requested menu, game and bullet-pass banks; one CdStream read per service.
    Check(!hw.IsSoundBankLoaded(sa::audio_bank::kFrontendMenu, sa::audio_slot::kFrontendMenu), "not loaded yet");
    frame(); // first request issues its read
    Check(!hw.IsSoundBankLoaded(sa::audio_bank::kFrontendMenu, sa::audio_slot::kFrontendMenu), "read pending");
    frame(); // menu bank done, game bank read issued
    Check(hw.IsSoundBankLoaded(sa::audio_bank::kFrontendMenu, sa::audio_slot::kFrontendMenu), "menu bank after two services");
    Check(!hw.IsSoundBankLoaded(sa::audio_bank::kFrontendGame, sa::audio_slot::kFrontendGame), "second bank a frame later");
    for (int i = 0; i < 8; ++i) {
        frame();
    }
    Check(hw.IsSoundBankLoaded(sa::audio_bank::kFrontendGame, sa::audio_slot::kFrontendGame), "game bank");
    Check(hw.IsSoundBankLoaded(sa::audio_bank::kFeetGeneric, sa::audio_slot::kFootstepsGeneric), "generic footsteps");
    Check(std::fabs(hw.GetSoundHeadroom(3, sa::audio_slot::kFrontendMenu) + 3.f) < 1e-6f, "headroom in hundredths");

    // AE_FRONTEND_SELECT plays menu sounds 6 (left) and 7 (right) at the event volume.
    // The amplifier wake-up loop (AE_FRONTEND_WAKEUP_AMPLIFIER, every frame) holds one sound.
    const std::int32_t base = engine.Sounds().ActiveSounds();
    const std::int32_t baseChannels = hw.PlayingStaticChannels();
    std::cout << "amplifier sounds " << base << " channels " << baseChannels << '\n';
    engine.ReportFrontendAudioEvent(sa::audio_event::kFrontendSelect);
    Check(engine.Sounds().ActiveSounds() == base + 2, "two sounds requested");
    frame();
    Check(engine.Sounds().PhysicalSounds() == base + 2, "both play physically");
    Check(hw.PlayingStaticChannels() == baseChannels + 2, "on two channels");
    std::vector<float> out(48000 / 10 * 2, 0.f);
    hw.Mix(out.data(), 4800, 48000);
    Check(Energy(out, 0) > 1.0 && Energy(out, 1) > 1.0, "both ears hear the pair");
    // 200 ms tone at 22050 Hz: after enough mixing and services the sounds finish and free their channels.
    for (int i = 0; i < 12; ++i) {
        std::vector<float> chunk(4800 * 2, 0.f);
        hw.Mix(chunk.data(), 4800, 48000);
        frame();
    }
    Check(hw.PlayingStaticChannels() == baseChannels, "finished sounds release their channels");
    Check(engine.Sounds().ActiveSounds() == base, "and their virtual sounds");

    // A front-end sound at x = -1 is in the left ear only.
    sa::AudioPlayParams p;
    p.bankSlot = sa::audio_slot::kFrontendMenu;
    p.soundId = 6;
    p.position = {-1, 0, 0};
    p.flags = sa::kSoundFrontEnd | sa::kSoundPlayPhysically;
    engine.Sounds().PlaySound(p);
    frame();
    std::fill(out.begin(), out.end(), 0.f);
    hw.Mix(out.data(), 2400, 48000);
    Check(Energy(out, 0) > 1.0 && Energy(out, 1) < 1e-6, "hard left");

    // A looped sound with an intro keeps playing past its length and reports the buffer position.
    p.soundId = 8;
    p.position = {0, 1, 0};
    sa::AudioSound* loop = engine.Sounds().PlaySound(p);
    for (int i = 0; i < 40; ++i) {
        std::vector<float> chunk(1600 * 2, 0.f);
        hw.Mix(chunk.data(), 1600, 48000);
        frame();
        if (i < 3) {
            std::cout << "loop " << loop->inUse << loop->physicallyPlaying << loop->requestedStop << " ch "
                      << hw.PlayingStaticChannels() << " t " << loop->playTime << " len "
                      << loop->length << '\n';
        }
    }
    Check(loop && loop->inUse && loop->physicallyPlaying, "the looped sound still plays after 1.3 s");
    loop->StopSoundAndForget();
    for (int i = 0; i < 3; ++i) {
        std::vector<float> chunk(1600 * 2, 0.f);
        hw.Mix(chunk.data(), 1600, 48000);
        frame();
    }
    Check(!loop->inUse, "stopped");

    // Distance: a 3D sound 40 m away is quieter than at 2 m.
    p.flags = sa::kSoundPlayPhysically;
    p.soundId = 6;
    p.position = {0, 2, 0};
    sa::AudioSound* nearSound = engine.Sounds().PlaySound(p);
    p.position = {0, 40, 0};
    sa::AudioSound* farSound = engine.Sounds().PlaySound(p);
    frame();
    Check(nearSound && farSound && farSound->listenerVolume < nearSound->listenerVolume - 20.f,
          "40 m attenuates by the table");
    Check(hw.ChannelVolume(1) <= 0.f, "rescaled channel volumes are attenuations");

    // sfx volume 0 silences effects; the master scale follows gta_sa.set's 0..64.
    engine.SetEffectsMasterVolume(0);
    frame();
    std::fill(out.begin(), out.end(), 0.f);
    hw.Mix(out.data(), 2400, 48000); // the 30 ms fade of a drop over 60 dB
    std::fill(out.begin(), out.end(), 0.f);
    hw.Mix(out.data(), 2400, 48000);
    Check(Energy(out, 0) < 1e-6 && Energy(out, 1) < 1e-6, "sfx volume 0 is silent");
}

// Bug 294: CAEFrontendAudioEntity's garage events (0x4DD4A0 cases 0xE..0x11) and the respray stop
// in UpdateParameters (0x4DEDA0).
// Bug 335 (ADR 0185): the bank loader's reads run as CdStream reads do, on another thread. A file
// system that holds each read until the test lets it finish: the channel stays busy, no request
// moves on, and the read lands on the first Service after it ended, with the same bytes.
class DeferredFiles final : public sa::AudioFileSystem {
public:
    explicit DeferredFiles(MemoryFiles& inner) : inner_(inner) {}
    std::int64_t ReadAt(const std::string& path, std::uint64_t offset, void* destination, std::size_t size) override {
        return inner_.ReadAt(path, offset, destination, size);
    }
    std::int64_t FileSize(const std::string& path) override { return inner_.FileSize(path); }
    void ReadAsync(const std::string& path, std::uint64_t offset, std::shared_ptr<sa::AudioAsyncRead> read) override {
        std::lock_guard lock(mutex);
        pending.push_back({path, offset, std::move(read)});
    }
    std::size_t PendingReads() {
        std::lock_guard lock(mutex);
        return pending.size();
    }
    void FinishAll() {
        std::lock_guard lock(mutex);
        for (Pending& p : pending) {
            p.read->Finish(inner_.ReadAt(p.path, p.offset, p.read->data.data(), p.read->data.size()));
        }
        pending.clear();
    }
    struct Pending {
        std::string path;
        std::uint64_t offset;
        std::shared_ptr<sa::AudioAsyncRead> read;
    };
    std::mutex mutex;
    std::vector<Pending> pending;

private:
    MemoryFiles& inner_;
};

void AsyncBankReadChecks() {
    MemoryFiles memory = SyntheticInstall();
    DeferredFiles fs(memory);
    sa::CrtRandom random(1);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    sa::AudioHardware& hw = engine.Hardware();
    const auto menuLoaded = [&] { return hw.IsSoundBankLoaded(sa::audio_bank::kFrontendMenu, sa::audio_slot::kFrontendMenu); };
    hw.Service(); // the first request's read starts
    Check(fs.PendingReads() == 1 && hw.BankLoader().ChannelBusy(), "async: one read on the channel");
    for (int i = 0; i < 5; ++i) {
        hw.Service();
    }
    Check(fs.PendingReads() == 1, "async: no second read while the channel is busy");
    Check(!menuLoaded(), "async: the bank waits for its read");
    fs.FinishAll();
    Check(!hw.BankLoader().ChannelBusy(), "async: the channel is idle once the read ends");
    hw.Service(); // the bank is taken, the next request's read starts
    Check(menuLoaded(), "async: the bank lands on the first service after its read");
    Check(fs.PendingReads() == 1, "async: the next read starts in the same pass");
    Check(std::fabs(hw.GetSoundHeadroom(3, sa::audio_slot::kFrontendMenu) + 3.f) < 1e-6f, "async: the header is read");

    // A wait without frames (InitialisePostLoading, the loading tune) blocks on the channel instead
    // of running out of passes: here another thread ends every read 2 ms after it starts.
    std::thread finisher([&] {
        for (int i = 0; i < 400; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            fs.FinishAll();
        }
    });
    for (int i = 0; i < 200 && hw.BankLoader().PendingRequests() > 0; ++i) {
        hw.WaitForBankReads();
        hw.Service();
    }
    Check(hw.BankLoader().PendingRequests() == 0, "async: a bounded wait loads every requested bank");
    finisher.join();
}

void GarageFrontendChecks() {
    MemoryFiles fs = SyntheticInstall();
    sa::CrtRandom random(1);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    sa::AudioHardware& hw = engine.Hardware();
    sa::AudioFrameInputs in;
    in.clock.timeMs = 1000;
    in.clock.timeMsPauseMode = 1000;
    in.listener.hasPlayer = true;
    const auto frame = [&] {
        std::vector<float> chunk(1600 * 2, 0.f);
        hw.Mix(chunk.data(), 1600, 48000);
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        in.clock.timeMsPauseMode += 33;
        engine.Service(in);
    };
    for (int i = 0; i < 12; ++i) {
        frame();
    }
    hw.LoadSoundBank(sa::audio_bank::kWeapons, sa::audio_slot::kWeaponGen);
    for (int i = 0; i < 40 && !hw.IsSoundBankLoaded(sa::audio_bank::kWeapons, sa::audio_slot::kWeaponGen); ++i) {
        frame();
    }
    Check(hw.IsSoundBankLoaded(sa::audio_bank::kWeapons, sa::audio_slot::kWeaponGen), "weapon bank in slot 5");
    const sa::AudioFrontendEntity* fe = &engine.Frontend();
    const std::int32_t base = engine.Sounds().ActiveSounds();
    engine.ReportFrontendAudioEvent(16);
    Check(engine.Sounds().ActiveSounds() == base + 2, "the respray plays two sounds");
    Check(engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(16, fe) == 1, "requested with event 16");
    frame();
    Check(engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(16, fe) == 2, "and playing physically");
    // Before 1.9 s they play; past it UpdateParameters stops both (the sound is 2.5 s long).
    for (int i = 0; i < 50; ++i) {
        frame();
    }
    Check(engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(16, fe) == 2, "still spraying at 1.65 s");
    for (int i = 0; i < 12; ++i) {
        frame();
    }
    Check(engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(16, fe) == 0, "stopped after 1.9 s");

    // 0xE (no money): front-end game sounds 27 and 28, then 5 frames before the next general pair.
    const std::int32_t before = engine.Sounds().ActiveSounds();
    engine.ReportFrontendAudioEvent(14);
    Check(engine.Sounds().ActiveSounds() == before + 2, "no money: a pair");
    engine.ReportFrontendAudioEvent(15);
    Check(engine.Sounds().ActiveSounds() == before + 2, "the general sounds wait 5 frames");
    // 0xC (part complete) has its own frame guard.
    engine.ReportFrontendAudioEvent(12);
    Check(engine.Sounds().ActiveSounds() == before + 4, "the part complete jingle plays at once");

    // CAEDoorAudioEntity (0x4DC860): the opening door plays the motor (sound 0) and, 300 ms after
    // the entity's last event, the start knock (sound 2); the opened event stops both for sound 2.
    for (int i = 0; i < 40 && !hw.IsSoundBankLoaded(sa::audio_bank::kDoors, sa::audio_slot::kDoors); ++i) {
        frame();
    }
    Check(hw.IsSoundBankLoaded(sa::audio_bank::kDoors, sa::audio_slot::kDoors), "door bank in slot 31");
    sa::AudioDoorEntity& door = engine.GarageDoor(0);
    const sa::Vector3 at{10.f, 0.f, 0.f};
    door.AddAudioEvent(sa::audio_event::kGarageDoorOpening, at);
    Check(engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(sa::audio_event::kGarageDoorOpening, &door) != 0,
          "opening plays");
    const std::int32_t opening = engine.Sounds().ActiveSounds();
    door.AddAudioEvent(sa::audio_event::kGarageDoorOpening, at);
    Check(engine.Sounds().ActiveSounds() == opening, "the next frames' opening events only keep the time");
    frame();
    door.AddAudioEvent(sa::audio_event::kGarageDoorOpened, at);
    Check(engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(sa::audio_event::kGarageDoorOpening, &door) == 0 &&
              engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(sa::audio_event::kGarageDoorOpened, &door) != 0,
          "opened: the stop sound replaces the motor");
    // Closing within 300 ms of the last event: the motor without the knock.
    const std::int32_t beforeClosing = engine.Sounds().ActiveSounds();
    door.AddAudioEvent(sa::audio_event::kGarageDoorClosing, at);
    Check(engine.Sounds().ActiveSounds() == beforeClosing + 1, "closing at once: one sound");
}

// Bug 329: menu sounds reported faster than CAESoundManager::Service runs (the menu at the drawn
// frame rate, the service at 30 Hz). Every event's pair must reach a channel and play to its end.
void RapidMenuSoundChecks(sa::AudioFileSystem& fs, const char* what) {
    sa::CrtRandom random(1);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    sa::AudioHardware& hw = engine.Hardware();
    sa::AudioFrameInputs in;
    in.clock.timeMs = 1000;
    in.clock.timeMsPauseMode = 1000;
    in.listener.hasPlayer = true;
    double now = 1000.0, nextService = 1000.0;
    const auto service = [&] {
        in.clock.frameCounter++;
        in.clock.timeMsPauseMode = static_cast<std::uint32_t>(now);
        engine.Service(in);
    };
    for (int i = 0; i < 40 && !hw.IsSoundBankLoaded(sa::audio_bank::kFrontendMenu, sa::audio_slot::kFrontendMenu); ++i) {
        now += 33.0;
        hw.Mix(std::vector<float>(1584 * 2).data(), 1584, 48000);
        service();
    }
    Check(hw.IsSoundBankLoaded(sa::audio_bank::kFrontendMenu, sa::audio_slot::kFrontendMenu), "menu bank");
    // The menu holds the game: the clock is paused, menu sounds are unpausable.
    in.clock.paused = true;
    nextService = now;

    struct Tracked {
        std::size_t slot;
        bool physical = false;
        std::int16_t furthest = -1;
        bool ended = false;
    };
    std::vector<Tracked> tracked;
    const auto inUse = [&] {
        std::vector<bool> used;
        for (const sa::AudioSound& s : engine.Sounds().Sounds()) {
            used.push_back(s.inUse);
        }
        return used;
    };
    const auto observe = [&] {
        const auto& sounds = engine.Sounds().Sounds();
        for (Tracked& t : tracked) {
            if (t.ended) {
                continue;
            }
            const sa::AudioSound& s = sounds[t.slot];
            if (!s.inUse) {
                t.ended = true;
                continue;
            }
            t.physical |= s.physicallyPlaying;
            if (s.physicallyPlaying) {
                t.furthest = std::max(t.furthest, s.playTime);
            }
        }
    };
    const auto report = [&](std::int32_t event) {
        const std::vector<bool> before = inUse();
        engine.ReportFrontendAudioEvent(event);
        const std::vector<bool> after = inUse();
        for (std::size_t i = 0; i < after.size(); ++i) {
            if (after[i] && !before[i]) {
                tracked.push_back({i});
            }
        }
    };
    // Drawn frames at 144 Hz: the mixer takes each frame's samples, the service runs every
    // 33.3 ms. Highlights every 90 ms (a held arrow), then four in consecutive frames (the pointer
    // swept over rows), then a select right after a highlight.
    const double frameMs = 1000.0 / 144.0;
    std::vector<double> times;
    for (int i = 0; i < 12; ++i) {
        times.push_back(now + 10.0 + 90.0 * i);
    }
    const double sweep = times.back() + 200.0;
    for (int i = 0; i < 4; ++i) {
        times.push_back(sweep + frameMs * i);
    }
    times.push_back(sweep + 300.0);
    times.push_back(sweep + 300.0 + frameMs);
    std::size_t next = 0;
    const double end = times.back() + 600.0;
    double mixed = 0.0;
    while (now < end) {
        now += frameMs;
        while (next < times.size() && times[next] <= now) {
            report(next + 1 == times.size() ? sa::audio_event::kFrontendSelect : sa::audio_event::kFrontendHighlight);
            ++next;
        }
        mixed += 48.0 * frameMs;
        const auto frames = static_cast<std::uint32_t>(mixed);
        mixed -= frames;
        std::vector<float> chunk(frames * 2, 0.f);
        hw.Mix(chunk.data(), frames, 48000);
        if (now >= nextService) {
            nextService += 1000.0 / 30.0;
            service();
            observe();
        }
    }
    std::int32_t lost = 0, cut = 0, unfinished = 0;
    for (const Tracked& t : tracked) {
        lost += t.physical ? 0 : 1;
        cut += t.physical && t.furthest < 50 ? 1 : 0;
        unfinished += t.ended ? 0 : 1;
    }
    std::cout << "rapid menu sounds (" << what << "): " << tracked.size() << " sounds, " << lost << " never on a channel, " << cut
              << " cut before 50 ms, " << unfinished << " still held\n";
    Check(tracked.size() == 2 * times.size(), "every event requested its pair");
    Check(lost == 0, "every menu sound reached a channel");
    Check(cut == 0, "no menu sound was cut short");
    Check(unfinished == 0, "every menu sound finished and let go of its channel");
}

void GameChecks(const std::string& dir) {
    sa::StdAudioFileSystem fs(dir);
    sa::CrtRandom random(7);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    sa::AudioFrameInputs in;
    in.clock.timeMs = 1000;
    in.listener.hasPlayer = true;
    std::uint64_t realTime = 100000; // the game has been up for a while, as in GetCurrentTimeInMS
    engine.Hardware().SetRealTimeSource([&] { return realTime; });
    for (int i = 0; i < 30; ++i) {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        engine.Service(in);
    }
    Check(engine.Hardware().IsSoundBankLoaded(sa::audio_bank::kFrontendMenu, sa::audio_slot::kFrontendMenu),
          "real frontend menu bank");
    // WinMain's state 8: the loading tune starts before the game's initialisation and stops in
    // InitialisePostLoading (0x507410, 0x5078F0); ServiceLoadingTune limits a rise to 0.005.
    for (int i = 0; i < 200 && engine.Hardware().BankLoader().PendingRequests() > 0; ++i) {
        engine.Hardware().Service();
    }
    engine.StartLoadingTune();
    Check(engine.IsLoadingTuneActive(), "the loading tune plays");
    engine.Hardware().SetEffectsFaderScalingFactor(0.5f);
    engine.ServiceLoadingTune(1.0f);
    Check(engine.Hardware().GetEffectsFaderScalingFactor() == 0.5f + 0.005f, "the tune's fader rises by 0.005");
    engine.ServiceLoadingTune(0.2f);
    Check(engine.Hardware().GetEffectsFaderScalingFactor() == 0.2f, "the tune's fader falls at once");
    engine.ServiceLoadingTune(0.203f);
    Check(engine.Hardware().GetEffectsFaderScalingFactor() == 0.203f, "a rise under 0.005 is taken whole");
    Check(engine.InitialisePostLoading(), "resident banks load");
    Check(!engine.IsLoadingTuneActive(), "InitialisePostLoading stops the loading tune");

    // The radio: CSR 103.9 (station 8) streams from pack 13, the one the reference install keeps whole.
    sa::AudioVehicleRadioSettings car;
    car.radioType = 0;
    car.radioStation = sa::radio::kCsr;
    engine.radioWorld.playerVehicle = &car;
    engine.Radio().StartRadio(car);
    bool playing = false;
    std::vector<float> out(4800 * 2);
    double energy = 0;
    // The stream thread runs inline here, once per frame.
    for (int i = 0; i < 400 && !playing; ++i) {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        realTime += 33;
        engine.Service(in);
        engine.Hardware().ServiceStreamThreadForTests();
        std::fill(out.begin(), out.end(), 0.f);
        engine.Hardware().Mix(out.data(), 1600, 48000);
        playing = engine.Radio().CurrentMode() == sa::AudioRadioTrackManager::Mode::Playing;
    }
    Check(playing, "the radio reaches RADIO_PLAYING");
    for (int i = 0; i < 30; ++i) {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        realTime += 33;
        engine.Service(in);
        engine.Hardware().ServiceStreamThreadForTests();
        std::fill(out.begin(), out.end(), 0.f);
        engine.Hardware().Mix(out.data(), 1600, 48000);
        energy += Energy(out, 0) + Energy(out, 1);
    }
    const auto& active = engine.Radio().Active();
    std::cout << "radio station " << int(active.stationId) << " track " << engine.Hardware().GetPlayingTrackID()
              << " queue " << active.trackQueue[0] << ' ' << active.trackQueue[1] << " energy " << energy << '\n';
    Check(energy > 1.0, "the radio is audible");
    Check(engine.Hardware().GetPlayingTrackID() >= 1360 && engine.Hardware().GetPlayingTrackID() < 1490,
          "a CSR track from pack 13 plays");
    const std::int32_t leftTrack = engine.Hardware().GetPlayingTrackID();
    std::cout << "radio left at " << engine.Radio().Active().playTime << " ms of " << engine.Radio().Active().trackLengthMs << '\n';
    engine.Radio().StopRadio(&car, false);
    for (int i = 0; i < 30 && engine.Radio().IsRadioOn(); ++i) {
        in.clock.timeMs += 33;
        realTime += 33;
        engine.Service(in);
        engine.Hardware().ServiceStreamThreadForTests();
    }
    // TrackRadioStation: back on the station 10 s later, the same track continues further in.
    in.clock.timeMs += 10000;
    engine.Radio().StartRadio(car);
    in.clock.timeMs += 33;
    engine.Service(in);
    std::cout << "radio resumed on " << engine.Radio().Active().trackQueue[0] << " at " << engine.Radio().Active().playTime
              << " ms (left " << leftTrack << ")\n";
    Check(engine.Radio().Active().trackQueue[0] == leftTrack,
          "the station resumes the track it would be playing");
    // CheckForStationRetune: a released next-station button retunes after 1.5 s of hiss, a
    // released last-station button comes back.
    const auto retune = [&](bool next) {
        engine.radioWorld.nextStationJustUp = next;
        engine.radioWorld.lastStationJustUp = !next;
        in.clock.timeMs += 33;
        engine.Service(in);
        engine.radioWorld.nextStationJustUp = engine.radioWorld.lastStationJustUp = false;
        bool hiss = engine.Frontend().IsRadioTuneSoundActive();
        for (int i = 0; i < 120; ++i) {
            in.clock.timeMs += 33;
            realTime += 33;
            engine.Service(in);
            engine.Hardware().ServiceStreamThreadForTests();
            hiss = hiss || engine.Frontend().IsRadioTuneSoundActive();
        }
        return hiss;
    };
    const bool hissUp = retune(true);
    const std::int8_t upStation = engine.Radio().Active().stationId;
    std::cout << "retuned up to station " << int(upStation) << '\n';
    Check(hissUp && upStation == sa::radio::kCsr + 1, "next station retunes from CSR to the following station");
    retune(false);
    Check(engine.Radio().Active().stationId == sa::radio::kCsr, "last station comes back to CSR");
    // Bug 274: three wheel notches in one frame are three released-button frames of the exe:
    // three retunes pending at once (the name shown moves three stations), one retune 1.5 s later.
    engine.radioWorld.stationWheelNotches = 3;
    in.clock.timeMs += 33;
    engine.Service(in);
    engine.radioWorld.stationWheelNotches = 0;
    Check(engine.Radio().RetunesPending() == 3, "three wheel notches in one frame are three retunes pending");
    for (int i = 0; i < 120; ++i) {
        in.clock.timeMs += 33;
        realTime += 33;
        engine.Service(in);
        engine.Hardware().ServiceStreamThreadForTests();
    }
    Check(engine.Radio().Active().stationId == sa::radio::kCsr + 3 && engine.Radio().RetunesPending() == 0,
          "three wheel notches retune three stations on");
    engine.radioWorld.stationWheelNotches = -3;
    in.clock.timeMs += 33;
    engine.Service(in);
    engine.radioWorld.stationWheelNotches = 0;
    Check(engine.Radio().RetunesPending() == -3, "three notches back are three retunes back");
    for (int i = 0; i < 120; ++i) {
        in.clock.timeMs += 33;
        realTime += 33;
        engine.Service(in);
        engine.Hardware().ServiceStreamThreadForTests();
    }
    Check(engine.Radio().Active().stationId == sa::radio::kCsr, "three notches back come back to CSR");
    engine.Radio().StopRadio(&car, false);
    engine.radioWorld.playerVehicle = nullptr;

    // Vehicles: an Infernus (411) the player drives and a traffic Infernus idling 10 m away.
    const sa::AudioVehicleSettings infernus = sa::GetVehicleAudioSettings(411);
    Check(infernus.type == 0 && infernus.playerBank == 38 && infernus.dummyBank == 37, "Infernus audio settings");
    sa::AudioVehicleEntity player, traffic;
    player.Initialise(engine, 411);
    traffic.Initialise(engine, 411);
    sa::AudioVehicleState drive;
    drive.engineOn = true;
    drive.playerDriver = true;
    drive.driveWheelsOnGround = 2;
    drive.maxVelocity = 1.2f;
    drive.numberOfGears = 5;
    for (int g = 0; g < 6; ++g) {
        drive.gears[static_cast<std::size_t>(g)] = {0.25f * g, 0.25f * g + 0.2f, 0.25f * g - 0.05f};
    }
    sa::AudioVehicleState idle = drive;
    idle.playerDriver = false;
    idle.position = {10.f, 0.f, 0.f};
    int maxGear = 0;
    bool accelerated = false, cruised = false;
    for (int i = 0; i < 300; ++i) {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        realTime += 33;
        drive.accelerate = static_cast<std::int16_t>(i >= 30 ? 255 : 0);
        drive.moveSpeed = {0.f, std::min(1.1f, std::max(0.f, (i - 30) * 0.005f)), 0.f};
        drive.currentGear = static_cast<std::uint8_t>(std::min(5, 1 + static_cast<int>(drive.moveSpeed.y / 0.25f)));
        player.Service(drive);
        traffic.Service(idle);
        engine.Service(in);
        std::fill(out.begin(), out.end(), 0.f);
        engine.Hardware().Mix(out.data(), 1600, 48000);
        accelerated = accelerated || player.state == sa::AudioVehicleEntity::EState::PlayerAcFull;
        cruised = cruised || player.state == sa::AudioVehicleEntity::EState::PlayerCrz;
        maxGear = std::max<int>(maxGear, player.AuGear());
    }
    std::cout << "vehicle: player state " << int(player.State()) << " max audio gear " << maxGear << " traffic state "
              << int(traffic.State()) << " sounds " << engine.Sounds().ActiveSounds() << '\n';
    Check(accelerated, "the player's car reaches PLAYER_AC_FULL");
    Check(maxGear >= 2, "the acceleration loop changes audio gears");
    Check(traffic.state == sa::AudioVehicleEntity::EState::DummyId && traffic.EngineSound(2) != nullptr,
          "the traffic car idles on its dummy bank");
    // The traffic car's AI starts its horn counter (CAutomobile::PlayCarHorn): GetHornState picks
    // a pattern and the horn sounds on some of the 44 steps, then stays off.
    sa::VehicleHorn aiHorn;
    aiHorn.hornCounter = 45;
    idle.aiHorn = &aiHorn;
    idle.status = 2;
    int hornSteps = 0;
    for (int i = 0; i < 50; ++i) {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        traffic.Service(idle);
        hornSteps += traffic.HornOn() ? 1 : 0;
        if (aiHorn.hornCounter > 0) {
            --aiHorn.hornCounter; // ReduceHornCounter
        }
        engine.Service(in);
    }
    std::cout << "traffic horn: pattern " << int(aiHorn.hornPattern) << ", on for " << hornSteps << " steps\n";
    Check(hornSteps > 0 && hornSteps < 44 && !traffic.HornOn(), "the traffic car's horn plays its pattern");
    (void)cruised;
    player.Terminate();
    traffic.Terminate();

    // A cutscene track: BCESAR2 is track 626 (CUTSCENE pack); preload with wait, then play.
    Check(sa::FindCutsceneAudioTrackId("bcesar2") == 626 && sa::FindCutsceneAudioTrackId("nope") == -1,
          "cutscene track lookup is case-insensitive");
    Check(sa::BeatTrackId(0) == 180, "beat track table");
    engine.PreloadCutsceneTrack(sa::FindCutsceneAudioTrackId("BCESAR2"), true);
    Check(engine.GetCutsceneTrackStatus() == 2, "the cutscene track is ready after a waiting preload");
    engine.PlayPreloadedCutsceneTrack();
    double cutsceneEnergy = 0;
    for (int i = 0; i < 40; ++i) {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        realTime += 33;
        engine.Service(in);
        engine.Hardware().ServiceStreamThreadForTests();
        std::fill(out.begin(), out.end(), 0.f);
        engine.Hardware().Mix(out.data(), 1600, 48000);
        cutsceneEnergy += Energy(out, 0) + Energy(out, 1);
    }
    std::cout << "cutscene status " << int(engine.GetCutsceneTrackStatus()) << " track "
              << engine.Hardware().GetPlayingTrackID() << " energy " << cutsceneEnergy << '\n';
    Check(engine.GetCutsceneTrackStatus() == 3 && engine.Hardware().GetPlayingTrackID() == 626, "the cutscene track plays");
    Check(cutsceneEnergy > 1.0, "and is audible");
    engine.StopCutsceneTrack(true);
    Check(!engine.Cutscene().IsCutsceneTrackActive(), "a waiting stop ends the track");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    UtilityChecks();
    SyntheticEngineChecks();
    AsyncBankReadChecks();
    GarageFrontendChecks();
    {
        MemoryFiles synthetic = SyntheticInstall();
        RapidMenuSoundChecks(synthetic, "synthetic");
    }
    if (argc > 1) {
        GameChecks(argv[1]);
        sa::StdAudioFileSystem game(argv[1]);
        RapidMenuSoundChecks(game, "game data");
    }
    if (failures == 0) {
        std::cout << "audio_engine_behavior passed\n";
    }
    return failures == 0 ? 0 : 1;
}
