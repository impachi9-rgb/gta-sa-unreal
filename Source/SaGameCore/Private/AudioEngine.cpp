#include "AudioEngine.h"

#include <bit>
#include <chrono>
#include <thread>

namespace sa {

namespace {

// The banks InitialisePostLoading (0x5078F0) waits for, in the order of its IsSoundBankLoaded calls.
struct ResidentBank {
    std::int16_t bank;
    std::int16_t slot;
};
constexpr ResidentBank kResidentBanks[] = {
    {0x27, 2}, {0x1B, 3},    {0x8A, 0x13}, {0x00, 0x29}, {0x3B, 0},    {0x34, 4},
    {0x8F, 5}, {0x33, 0x1F}, {0x69, 6},    {0x4A, 0x11}, {0x80, 0x20}, {0x0D, 0x12},
};

// Bounds of the waits the executable runs without one (resident banks, track spins).
constexpr int kResidentWaitPasses = 200;
constexpr int kStreamWaitPasses = 1000;

// CTimer pause flags as Service tests them (0xB7CB49, 0xB7CB48): either one pauses the audio.
bool Paused(const AudioClock& clock) { return clock.paused; }

}

AudioEngine::AudioEngine() = default;
AudioEngine::~AudioEngine() { Shutdown(); }

bool AudioEngine::Initialise(AudioFileSystem& files, CrtRandom& random, std::string* error, bool startStreamThread) {
    // 0x5B9C60. The executable reads EventVol.dat after the sound manager; the port reads all of
    // AUDIO\CONFIG first (LoadAudioConfig), which only changes which missing file is reported.
    random_ = &random;
    const auto failed = [error](const char* what) {
        if (error != nullptr) {
            *error = what;
        }
        return false;
    };
    if (!LoadAudioConfig(files, config_, error)) {
        return false;
    }
    if (!hardware_.Initialise(config_, files, 48, startStreamThread)) {
        return failed("audio hardware");
    }
    // 0x5B9C8D: one channel from the hardware's free list (field +4) carries the radio and the
    // cutscene tracks.
    backgroundChannel_ = hardware_.AllocateChannels(1);
    if (!radio_.Initialise(*this, backgroundChannel_)) {
        return false;
    }
    // 0x5B9CD6: CAECutsceneTrackManager's fields are set inline on the same channel.
    if (!cutscene_.Initialise(trackHardware_, backgroundChannel_)) {
        return false;
    }
    radio_.SetUserTracks(&userTracks_);
    hardware_.SetUserTrackLoader([this](std::int32_t trackId) { return userTracks_.LoadUserTrack(trackId); });
    if (!sounds_.Initialise(hardware_, random)) {
        return failed("sound manager");
    }
    // 0x5B9D8A onwards, in call order.
    frontend_.Initialise(*this);
    hardware_.SetEffectsFaderScalingFactor(0.0f);
    AudioPedEntity::StaticInitialise(hardware_);
    speech_.StaticInitialise(*this);
    vehicleShared_ = {};                                    // CAEVehicleAudioEntity::StaticInitialise 0x5B99F0:
    hardware_.LoadSoundBank(138, audio_slot::kVehicleGen);  //   vehicle general
    hardware_.LoadSoundBank(13, audio_slot::kCopHeli);      //   police helicopter
    hardware_.LoadSoundBank(74, audio_slot::kHornAndSiren); //   horns and sirens
    AudioExplosionEntity::StaticInitialise(hardware_);      // 0x5B9DDA
    AudioDoorEntity::StaticInitialise(hardware_);           // 0x5B9DE4
    for (AudioDoorEntity& door : garageDoors_) {
        door.Initialise(*this);
    }
    explosion_.Initialise(*this);
    collision_.Initialise(*this);
    weather_.Initialise(*this);
    // CAEScriptAudioEntity::Initialise (0x5B9B60): the mission slots; entity positions come from the
    // host through SetScriptEntityPositions.
    const auto eventVolume = [this](std::int32_t event) { return static_cast<std::int8_t>(DefaultVolume(event)); };
    const auto handlePosition = [this](std::int32_t handle) -> std::optional<Vector3> {
        if (!scriptEntityPosition_) {
            return std::nullopt;
        }
        return scriptEntityPosition_(handle);
    };
    script_.Initialise(hardware_, sounds_, eventVolume, handlePosition);
    radio_.InitialiseRadioStationID(radio_.GetCurrentRadioStationID());
    initialised_ = true;
    return true;
}

void AudioEngine::InitialiseUserTracks(const std::filesystem::path& userFiles, std::int8_t playMode,
                                       std::int32_t trackIndex) {
    // The host's part of AEUserRadioTrackManager::Initialise (0x4F35B0) and the menu settings.
    userTracks_.Initialise(userFiles);
    userTracks_.SetPlayMode(playMode);
    userTracks_.RestoreTrackIndex(trackIndex);
    radio_.SetUserTracks(&userTracks_);
}

bool AudioEngine::InitialisePostLoading() {
    // 0x5078F0: front-end event 0x33 (loading tune stop), CAudioEngine::Service, the collision
    // entity's banks (0x4DA050: collisions, bullet hits), a new global weapon entity, then
    // CAEAudioHardware::Service until twelve resident banks are in. The port has no frame inputs
    // here, so the engine's Service of that point is not repeated; the wait is bounded.
    frontend_.AddAudioEvent(audio_event::kFrontendLoadingTuneStop);
    hardware_.LoadSoundBank(audio_bank::kCollisions, audio_slot::kCollisions);
    hardware_.LoadSoundBank(27, audio_slot::kBulletHits);
    weapons_.Initialise(*this);
    const auto allResident = [this] {
        for (const ResidentBank& resident : kResidentBanks) {
            if (!hardware_.IsSoundBankLoaded(resident.bank, resident.slot)) {
                return false;
            }
        }
        return true;
    };
    for (int pass = 0; pass < kResidentWaitPasses; ++pass) {
        if (allResident()) {
            return true;
        }
        hardware_.WaitForBankReads(); // the executable spins until the reads end
        hardware_.Service();
    }
    return allResident();
}

void AudioEngine::StartLoadingTune() {
    // 0x507410: front-end event 0x32 at volume change 0 and speed 1, then the sound manager.
    frontend_.AddAudioEvent(audio_event::kFrontendLoadingTuneStart, 0.0f, 1.0f);
    sounds_.Service();
}

void AudioEngine::ServiceLoadingTune(float volume) {
    // 0x5078A0: the effects fader follows `volume`, at most 0.005 (0x858B4C) higher than it was;
    // lower values are taken at once. Then the sound manager.
    const float current = hardware_.GetEffectsFaderScalingFactor();
    const float ceiling = current + std::bit_cast<float>(0x3BA3D70Au);
    const float next = (current < volume && ceiling < volume) ? ceiling : volume;
    hardware_.SetEffectsFaderScalingFactor(next);
    sounds_.Service();
}

void AudioEngine::Shutdown() {
    // CAudioEngine::Shutdown: the sounds go, then the hardware.
    if (!initialised_) {
        return;
    }
    initialised_ = false;
    sounds_.Reset();
    hardware_.Terminate();
}

void AudioEngine::WaitForStream(const std::function<bool()>& done) {
    // The spins of 0x507E30 and 0x507080: GetTrackPlayTime, the track manager's Service and
    // CAEAudioHardware::Service until the track state changes. The stream thread here runs on its
    // own (or not at all in tests), so each pass also yields to it; bounded at about five seconds.
    for (int pass = 0; pass < kStreamWaitPasses; ++pass) {
        if (done()) {
            return;
        }
        const std::int32_t playTime = hardware_.GetTrackPlayTime();
        cutscene_.Service(playTime, false);
        radio_.Service(playTime, radioWorld);
        trackHardware_.Service();
    }
}

void AudioEngine::TrackHardware::Service() {
    hardware_.Service();
    if (!hardware_.StreamThreadRunning()) {
        hardware_.ServiceStreamThreadForTests();
        return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

void AudioEngine::PreloadCutsceneTrack(std::int16_t trackId, bool wait) {
    // 0x507E30. With the radio on: remember its station (field +0x4E8), stop it for the player's
    // vehicle, front-end event 0x23 and spin until it is off. Otherwise stop an active cutscene
    // track and spin until it is gone. CAEAmbienceTrackManager is not ported: its branch (an
    // ambience track playing) never applies.
    if (radio_.IsRadioOn()) {
        savedRadioStation_ = radio_.GetCurrentRadioStationID();
        radio_.StopRadio(radioWorld.playerVehicle, true);
        frontend_.AddAudioEvent(audio_event::kFrontendRadioRetuneStop);
        WaitForStream([this] { return !radio_.IsRadioOn(); });
    } else {
        if (cutscene_.IsCutsceneTrackActive()) {
            cutscene_.StopCutsceneTrack();
        }
        WaitForStream([this] { return !cutscene_.IsCutsceneTrackActive(); });
    }
    cutscene_.PreloadCutsceneTrack(trackId, wait);
}

void AudioEngine::PreloadBeatTrack(std::int16_t beatIndex) {
    // 0x507F40: the beat's track id, preloaded without waiting.
    PreloadCutsceneTrack(BeatTrackId(beatIndex), false);
}

void AudioEngine::PlayPreloadedBeatTrack(bool missionComplete) {
    // 0x507180: play, and remember whether this is the mission-complete tune (byte +0).
    cutscene_.PlayPreloadedCutsceneTrack();
    playingMissionCompleteTrack_ = missionComplete;
}

void AudioEngine::RetuneRadio(std::int8_t station) {
    // 0x507E10: refused while a cutscene or beat track has any status.
    if (cutscene_.GetCutsceneTrackStatus() != 0) {
        return;
    }
    radio_.RetuneRadio(station);
}

bool AudioEngine::PlayMissionPassedTune(std::int32_t tune) {
    // Script command 0x0394 (case 0x4842AF): preload the beat, play it as the mission tune.
    const std::optional<std::int16_t> beat = MissionPassedTuneBeatIndex(tune);
    if (!beat.has_value()) {
        return false;
    }
    PreloadBeatTrack(*beat);
    PlayPreloadedBeatTrack(true);
    return true;
}

bool AudioEngine::SetRadioChannelFromScript(std::int32_t channel) {
    // Script command 0x041E (case 0x489B74).
    const std::optional<std::int8_t> station = RadioStationFromScriptChannel(channel);
    if (!station.has_value()) {
        return false;
    }
    RetuneRadio(*station);
    return true;
}

void AudioEngine::StopCutsceneTrack(bool wait) {
    // 0x507080. Without waiting: a mission tune that was playing is marked as stopping (byte +1),
    // which Service turns into a radio restart. With waiting: spin until the track is gone, then
    // give the vehicle radio back: the station saved by PreloadCutsceneTrack, else the vehicle's.
    // Both paths end with the mission-tune byte cleared.
    cutscene_.StopCutsceneTrack();
    if (!wait) {
        if (playingMissionCompleteTrack_) {
            stoppingMissionCompleteTrack_ = true;
        }
        playingMissionCompleteTrack_ = false;
        return;
    }
    WaitForStream([this] { return !cutscene_.IsCutsceneTrackActive(); });
    const bool radioWanted = radio_.IsVehicleRadioActive() && radioWorld.playerVehicle != nullptr;
    if (savedRadioStation_ >= 0) {
        if (radioWanted) {
            radio_.StartRadio(savedRadioStation_, 0, 0.f, false);
        }
        savedRadioStation_ = -1;
    } else if (radioWanted) {
        radio_.StartRadio(*radioWorld.playerVehicle);
    }
    playingMissionCompleteTrack_ = false;
}

float AudioEngine::DefaultVolume(std::int32_t event) const {
    // CAEAudioEntity::GetDefaultVolume: the event's signed byte of EventVol.dat (0xBD00F8).
    const auto index = static_cast<std::size_t>(event);
    if (event < 0 || index >= config_.eventVolumes.size()) {
        return 0.f;
    }
    return static_cast<float>(config_.eventVolumes[index]);
}

bool AudioEngine::EnsureSoundBankIsLoaded(std::int16_t bank, std::int16_t slot, bool checkLoadingTune,
                                          bool cancelSoundsInSlot) {
    // The test the entities repeat before playing: a bank already in its slot is ready; otherwise
    // the slot's sounds may be cancelled, the loading tune may hold the request back, and the bank
    // is requested for a later frame.
    if (hardware_.IsSoundBankLoaded(bank, slot)) {
        return true;
    }
    if (cancelSoundsInSlot && sounds_.AreSoundsPlayingInBankSlot(slot)) {
        sounds_.CancelSoundsInBankSlot(slot, false);
    }
    if (checkLoadingTune && IsLoadingTuneActive()) {
        return false;
    }
    hardware_.LoadSoundBank(bank, slot);
    return false;
}

void AudioEngine::Service(const AudioFrameInputs& in) {
    // 0x507750. The host first hands over what the executable reads from globals: the clock, the
    // listener and the faders CCamera::ProcessFade sets each frame (0x50B5F3).
    if (!initialised_) {
        return;
    }
    sounds_.SetClock(in.clock);
    sounds_.SetListener(in.listener);
    hardware_.SetClock(in.clock);
    hardware_.SetEffectsFaderScalingFactor(in.effectsFader);
    hardware_.SetMusicFaderScalingFactor(in.musicFader);

    const bool paused = Paused(in.clock);
    frontend_.AddAudioEvent(audio_event::kFrontendWakeupAmplifier); // event 0x1F
    if (!paused) {
        frontend_.AddAudioEvent(audio_event::kFrontendRadioRetuneStopPaused); // event 0x24
    }
    const std::int32_t playTime = hardware_.GetTrackPlayTime();
    // A mission tune that reached -4 is stopping; a stopping one that reached -6 hands the
    // vehicle radio back.
    if (playingMissionCompleteTrack_ && playTime == -4) {
        stoppingMissionCompleteTrack_ = true;
    } else if (stoppingMissionCompleteTrack_ && playTime == -6) {
        stoppingMissionCompleteTrack_ = false;
        if (radio_.IsVehicleRadioActive() && radioWorld.playerVehicle != nullptr) {
            radio_.StartRadio(*radioWorld.playerVehicle);
        }
    }
    cutscene_.Service(playTime, paused);
    radioWorld.cutsceneTrackActive = cutscene_.GetCutsceneTrackStatus() != 0;
    radio_.Service(playTime, radioWorld);
    // 0x507829 (after the ambient gun fire, not ported).
    collision_.Service();
    if (paused) {
        hardware_.SetMusicFaderScalingFactor(1.0f);
        hardware_.SetEffectsFaderScalingFactor(1.0f);
    }
    // 0x50787A: the stream fader is silent only for a running, unpaused cutscene.
    hardware_.SetStreamFaderScalingFactor(!paused && in.cutsceneRunning ? 0.0f : 1.0f);
    speech_.Service();
    sounds_.Service();
}

}
