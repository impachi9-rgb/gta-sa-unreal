// CAEScriptAudioEntity's mission audio slots (AudioScript.cpp, docs/notes/interiors.ru.md) on a
// synthetic install: loading, playing, the end of a sample, the volume and position rules of
// PlayLoadedMissionAudio (0x4EC270) and the script slot conversion of the command cases.
#include "AudioEngine.h"
#include "AudioScript.h"
#include "ExeTablesForTests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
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

// A bank of 16-bit tones, samples per sound given.
std::vector<std::uint8_t> Bank(const std::vector<std::uint32_t>& sounds, std::uint32_t& dataBytes) {
    std::vector<std::uint8_t> header;
    Put<std::int16_t>(header, static_cast<std::int16_t>(sounds.size()));
    Put<std::int16_t>(header, 0);
    std::vector<std::uint8_t> data;
    for (std::size_t i = 0; i < 400; ++i) {
        if (i < sounds.size()) {
            Put<std::uint32_t>(header, static_cast<std::uint32_t>(data.size()));
            Put<std::int32_t>(header, -1);
            Put<std::uint16_t>(header, 22050);
            Put<std::int16_t>(header, 0);
            for (std::uint32_t s = 0; s < sounds[i]; ++s) {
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
    std::vector<std::uint8_t> lookup(400 * 12, 0);
    const auto addBank = [&](int id, const std::vector<std::uint32_t>& sounds) {
        std::uint32_t bytes = 0;
        const auto bank = Bank(sounds, bytes);
        const auto offset = static_cast<std::uint32_t>(pack.size());
        pack.insert(pack.end(), bank.begin(), bank.end());
        std::memcpy(&lookup[static_cast<std::size_t>(id) * 12 + 4], &offset, 4);
        std::memcpy(&lookup[static_cast<std::size_t>(id) * 12 + 8], &bytes, 4);
    };
    addBank(147, {2205, 4410, 2205}); // ids 2000..2002: 100 ms, 200 ms, 100 ms
    fs.files["AUDIO\\CONFIG\\BANKLKUP.DAT"] = lookup;
    std::vector<std::uint8_t> paks(52, 0);
    std::memcpy(paks.data(), "SPC_GA", 6);
    fs.files["AUDIO\\CONFIG\\PAKFILES.DAT"] = paks;
    fs.files["AUDIO\\SFX\\SPC_GA"] = pack;
    std::vector<std::uint8_t> streams(16, 0);
    std::memcpy(streams.data(), "AA", 2);
    fs.files["AUDIO\\CONFIG\\STRMPAKS.DAT"] = streams;
    fs.files["AUDIO\\CONFIG\\TRAKLKUP.DAT"] = std::vector<std::uint8_t>(12, 0);
    std::vector<std::uint8_t> volumes(45401, 0);
    volumes[2001] = static_cast<std::uint8_t>(-128);
    volumes[2002] = static_cast<std::uint8_t>(-3);
    fs.files["AUDIO\\CONFIG\\EVENTVOL.DAT"] = volumes;
    return fs;
}

const sa::AudioSound* SoundInSlot(sa::AudioEngine& engine, std::int16_t bankSlot) {
    for (const auto& s : engine.Sounds().Sounds()) {
        if (s.inUse && s.bankSlot == bankSlot) {
            return &s;
        }
    }
    return nullptr;
}

void Lookup() {
    const auto first = sa::BankAndSoundFromScriptSlotAudioEvent(1800, 0);
    Check(first && first->bank == 352 && first->sound == -1, "1800 loads the whole bank 352");
    Check(!sa::BankAndSoundFromScriptSlotAudioEvent(1799, 0), "below 1800 nothing");
    const auto speech = sa::BankAndSoundFromScriptSlotAudioEvent(2000 + 200 * 3 + 17, 0);
    Check(speech && speech->bank == 0x93 + 3 && speech->sound == 17, "2000 + 200 n + k: bank 0x93 + n, sound k");
    const auto edge = sa::BankAndSoundFromScriptSlotAudioEvent(2200, 0);
    Check(edge && edge->bank == 0x94 && edge->sound == 0, "200 * 0.005f rounds to 1 at 24 bits");
    const auto custom = sa::BankAndSoundFromScriptSlotAudioEvent(0xFFFF, 3);
    Check(custom && custom->bank == 0x123 && custom->sound == 2, "0xFFFF: SND_BANK_SCRIPT_NULL, 2 * (slot % 2)");
    Check(sa::BankAndSoundFromScriptSlotAudioEvent(0xFFFF, 4)->sound == 0, "0xFFFF beyond slot 3: sound 0");
    Check(sa::MissionAudioSlotFromScript(1) == 0 && sa::MissionAudioSlotFromScript(4) == 3 &&
              sa::MissionAudioSlotFromScript(0) == 255 && sa::MissionAudioSlotFromScript(257) == 0,
          "the cases pass (uint8)(slot) - 1");
}

void ScriptCommands() {
    // PLAY_MISSION_PASSED_TUNE (case 0x4842AF) and SET_RADIO_CHANNEL (case 0x489B74).
    Check(sa::MissionPassedTuneBeatIndex(1) == 11 && sa::MissionPassedTuneBeatIndex(2) == 12,
          "mission passed tunes 1 and 2 are beat tracks 11 and 12");
    Check(!sa::MissionPassedTuneBeatIndex(0) && !sa::MissionPassedTuneBeatIndex(3) && !sa::MissionPassedTuneBeatIndex(-1),
          "other tunes play nothing");
    Check(!sa::RadioStationFromScriptChannel(-1), "channel -1 leaves the radio alone");
    Check(sa::RadioStationFromScriptChannel(0) == 1 && sa::RadioStationFromScriptChannel(3) == 4 &&
              sa::RadioStationFromScriptChannel(10) == 11,
          "channels 0..10 are stations 1..11");
    Check(sa::RadioStationFromScriptChannel(11) == 13, "channel 11 is taken as 12: radio off");
    Check(sa::RadioStationFromScriptChannel(12) == 13 && sa::RadioStationFromScriptChannel(255) == 0 &&
              sa::RadioStationFromScriptChannel(0x1FF) == 0 && sa::RadioStationFromScriptChannel(-2) == -1,
          "the station is the low byte plus one");
}

void Slots() {
    MemoryFiles fs = SyntheticInstall();
    sa::CrtRandom random(1);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    sa::Vector3 pedPosition{10, 20, 30};
    sa::AudioScriptEntity script;
    script.Initialise(engine.Hardware(), engine.Sounds(),
                      [&](std::int32_t event) { return static_cast<std::int8_t>(engine.DefaultVolume(event)); },
                      [&](std::int32_t handle) -> std::optional<sa::Vector3> {
                          return handle == 7 ? std::optional<sa::Vector3>(pedPosition) : std::nullopt;
                      });
    sa::AudioFrameInputs in;
    in.clock.timeMs = 1000;
    in.clock.timeMsPauseMode = 1000;
    in.listener.hasPlayer = true;
    const auto frame = [&] {
        in.clock.frameCounter++;
        in.clock.timeMs += 33;
        in.clock.timeMsPauseMode += 33;
        engine.Service(in);
        std::vector<float> mix(1584 * 2);
        engine.Mix(mix.data(), 1584, 48000);
    };

    Check(script.GetMissionAudioLoadingStatus(0) == 1, "a slot never preloaded reports loaded");
    Check(script.IsMissionAudioSampleFinished(0) && script.IsMissionAudioSampleFinished(255), "free slots are finished");
    script.PreloadMissionAudio(0, 2001);
    Check(script.Slot(0).bank == 147 && script.Slot(0).sound == 1 && script.GetMissionAudioEvent(0) == 2001,
          "the slot keeps the bank, sound and event");
    Check(script.GetMissionAudioLoadingStatus(0) == 0, "loading until the bank loader reads it");
    script.PlayLoadedMissionAudio(0);
    Check(script.IsMissionAudioSampleFinished(0), "playing before the sound has loaded does nothing");
    for (int i = 0; i < 100 && script.GetMissionAudioLoadingStatus(0) != 1; ++i) {
        frame();
    }
    Check(script.GetMissionAudioLoadingStatus(0) == 1, "loaded after the bank loader's reads");
    script.PlayLoadedMissionAudio(0);
    const sa::AudioSound* sound = SoundInSlot(engine, 26);
    Check(sound && sound->soundId == 1 && sound->volume == 6.0f, "slot 0 plays bank slot 26; EventVol -128 becomes 6 dB");
    Check(sound && sound->Has(sa::kSoundFrontEnd) && sound->Has(sa::kSoundUnduckable) && sound->Has(sa::kSoundIncompressible) &&
              sound->Has(sa::kSoundSmoothDucking) && sound->Has(sa::kSoundRequestUpdates) && sound->rollOff == 2.0f,
          "no position: front end; slots 0-1 unduckable, incompressible, smooth ducking; max distance 2");
    Check(!script.IsMissionAudioSampleFinished(0), "slot 0 is busy while its sound plays");
    script.PreloadMissionAudio(0, 2002);
    Check(script.GetMissionAudioEvent(0) == 2001, "a busy slot keeps its sample");
    bool finished = false;
    for (int i = 0; i < 40 && !finished; ++i) {
        frame();
        finished = script.IsMissionAudioSampleFinished(0);
    }
    Check(finished, "the end of the sound (UpdateParameters -1) frees slot 0");

    script.PreloadMissionAudio(2, 2002);
    script.AttachMissionAudioToEntity(2, 7);
    for (int i = 0; i < 100 && script.GetMissionAudioLoadingStatus(2) != 1; ++i) {
        frame();
    }
    script.PlayLoadedMissionAudio(2);
    sound = SoundInSlot(engine, 28);
    Check(sound && sound->volume == -3.0f && !sound->Has(sa::kSoundFrontEnd) && !sound->Has(sa::kSoundUnduckable),
          "slot 2: the event volume as it is, at the attached ped, without the slot 0-1 flags");
    Check(sound && sound->currPos.x == 10.0f && sound->currPos.z == 30.0f, "the sound starts at the ped");
    Check(!script.IsMissionAudioSampleFinished(2), "slots 2-3 are busy while their bank slot plays");
    script.ClearMissionAudio(2);
    Check(!script.IsMissionAudioSampleFinished(2), "the stopped sound stays in the bank slot until the sound manager lets it go");
    for (int i = 0; i < 10 && !script.IsMissionAudioSampleFinished(2); ++i) {
        frame();
    }
    Check(script.IsMissionAudioSampleFinished(2) && script.Slot(2).entity == 0 && script.Slot(2).bank == 147,
          "CLEAR_MISSION_AUDIO stops the bank slot and forgets the entity, the bank stays");
    script.SetMissionAudioPosition(3, {1, 2, 3});
    Check(script.Slot(3).position.y == 2.0f && script.Slot(3).entity == 0, "SET_MISSION_AUDIO_POSITION");

    // GetMissionAudioPosition (0x4EC4D0), what UpdateRadioVolumes measures from the camera.
    const auto set = script.GetMissionAudioPosition(3);
    Check(set && set->x == 1.0f && set->y == 2.0f && set->z == 3.0f, "a set position");
    Check(!script.GetMissionAudioPosition(2), "a cleared slot (-1000, -1000, -1000) has no position");
    script.SetMissionAudioPosition(3, {0, 0, 0});
    Check(!script.GetMissionAudioPosition(3), "a zero position counts as none");
    script.SetMissionAudioPosition(3, {-0.0f, 0, 0});
    Check(!script.GetMissionAudioPosition(3), "the zero test is a float compare (-0 is zero)");
    script.AttachMissionAudioToEntity(3, 7);
    const auto attached = script.GetMissionAudioPosition(3);
    Check(attached && attached->x == 10.0f && attached->z == 30.0f, "an attached ped's position");
    script.AttachMissionAudioToEntity(3, 9);
    Check(!script.GetMissionAudioPosition(3), "an entity that no longer exists: the unset position");
    Check(!script.GetMissionAudioPosition(4) && !script.GetMissionAudioPosition(255), "slots beyond 3 have none");
}

}

int main() {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Lookup();
    ScriptCommands();
    Slots();
    if (failures == 0) {
        std::printf("mission_audio_behavior: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
