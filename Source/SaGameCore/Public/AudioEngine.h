#pragma once

#include "AudioCollision.h"
#include "AudioCutscene.h"
#include "AudioScript.h"
#include "AudioEntities.h"
#include "AudioHardware.h"
#include "AudioJackExplosion.h"
#include "AudioRadio.h"
#include "AudioSoundManager.h"
#include "AudioSpeech.h"
#include "AudioUserTracks.h"
#include "AudioWeather.h"
#include "AudioVehicle.h"
#include "SaCoreExport.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace sa {

// Per-frame state CAudioEngine::Service reads from other systems.
struct AudioFrameInputs {
    AudioClock clock{};
    AudioListener listener{};
    bool cutsceneRunning{};     // CCutsceneMgr::ms_running
    float effectsFader{1.f};    // CCamera's fade (m_fEffectsFaderScalingFactor)
    float musicFader{1.f};
};

// CAudioEngine (0x5B9C60, 0x507750) with the systems ported so far. The host owns one, calls
// Service once per game frame after the world update, and pulls PCM with Mix from its audio thread.
class SA_CORE_API AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    // Reads AUDIO\CONFIG and starts the hardware. files must outlive the engine.
    bool Initialise(AudioFileSystem& files, CrtRandom& random, std::string* error = nullptr,
                    bool startStreamThread = true);
    // CAudioEngine::InitialisePostLoading: the loading tune stops; the banks the game expects resident
    // are serviced until loaded (bounded here; returns whether they all arrived).
    bool InitialisePostLoading();
    // CAudioEngine::StartLoadingTune (0x507410), WinMain's state 8 before Game::InitialiseGame: the
    // frontend entity's loading tune (event 0x32), then CAESoundManager::Service.
    void StartLoadingTune();
    // CAudioEngine::ServiceLoadingTune (0x5078A0), from CLoadingScreen::DisplayPCScreen: the
    // effects fader goes to volume, rising at most 0.005 a call; then CAESoundManager::Service.
    void ServiceLoadingTune(float volume);
    void Shutdown();
    void Service(const AudioFrameInputs& inputs);
    void Mix(float* out, std::uint32_t frames, std::uint32_t outputRate) { hardware_.Mix(out, frames, outputRate); }

    // gta_sa.set volumes: 0..64 (CMenuManager::m_nSfxVolume, m_nRadioVolume).
    void SetEffectsMasterVolume(std::int8_t volume) { hardware_.SetEffectsMasterScalingFactor(volume / 64.0f); }
    void SetMusicMasterVolume(std::int8_t volume) { hardware_.SetMusicMasterScalingFactor(volume / 64.0f); }
    void ReportFrontendAudioEvent(std::int32_t event, float volumeChange = 0.f, float speed = 1.f) {
        frontend_.AddAudioEvent(event, volumeChange, speed);
    }
    void PauseAllSounds() { hardware_.PauseAllSounds(); }
    void ResumeAllSounds() { hardware_.ResumeAllSounds(); }

    // Cutscene and beat tracks (CAudioEngine 0x507070..0x507F40): the radio stops first; with wait the
    // call services the stream until the track is ready, as the executable spins.
    void PreloadCutsceneTrack(std::int16_t trackId, bool wait);
    void PlayPreloadedCutsceneTrack() { cutscene_.PlayPreloadedCutsceneTrack(); }
    void StopCutsceneTrack(bool wait);
    void PreloadBeatTrack(std::int16_t beatIndex);
    void PlayPreloadedBeatTrack(bool missionComplete);
    std::uint8_t GetCutsceneTrackStatus() const { return cutscene_.GetCutsceneTrackStatus(); }
    // CAudioEngine::RetuneRadio (0x507E10): only while no cutscene or beat track is loaded or playing.
    void RetuneRadio(std::int8_t station);
    // The script commands on top of these: PLAY_MISSION_PASSED_TUNE (0x0394, case 0x4842AF) and
    // SET_RADIO_CHANNEL (0x041E, case 0x489B74); see MissionPassedTuneBeatIndex and
    // RadioStationFromScriptChannel. True when the command did something.
    bool PlayMissionPassedTune(std::int32_t tune);
    bool SetRadioChannelFromScript(std::int32_t channel);
    AudioCutsceneTrackManager& Cutscene() { return cutscene_; }

    float DefaultVolume(std::int32_t event) const;
    bool IsLoadingTuneActive() const { return frontend_.IsLoadingTuneActive(); }
    bool EnsureSoundBankIsLoaded(std::int16_t bank, std::int16_t slot, bool checkLoadingTune = false,
                                 bool cancelSoundsInSlot = false);

    AudioHardware& Hardware() { return hardware_; }
    AudioSoundManager& Sounds() { return sounds_; }
    const AudioConfig& Config() const { return config_; }
    AudioFrontendEntity& Frontend() { return frontend_; }
    // CGarage::m_GarageAudio (+0x50) of each of CGarages' 50 garages.
    AudioDoorEntity& GarageDoor(std::int32_t garage) { return garageDoors_[static_cast<std::size_t>(garage)]; }
    AudioWeaponEntity& Weapons() { return weapons_; }
    AudioRadioTrackManager& Radio() { return radio_; }
    // AEUserRadioTrackManager (0xB6B970): Initialise (0x4F35B0) reads sa-utrax.dat from the user
    // files; the menu's play mode and track index come from gta_sa.set and the radio reads them.
    AudioUserTrackManager& UserTracks() { return userTracks_; }
    void InitialiseUserTracks(const std::filesystem::path& userFiles, std::int8_t playMode, std::int32_t trackIndex);
    AudioSpeechShared& Speech() { return speech_; }
    AudioWeatherEntity& Weather() { return weather_; }
    AudioExplosionEntity& Explosion() { return explosion_; }
    AudioCollisionEntity& Collision() { return collision_; } // m_CollisionAudioEntity (+0x4BC)
    AudioScriptEntity& Script() { return script_; }           // m_ScriptAudioEntity (mission audio slots)
    // The position of a ped or object handle ATTACH_MISSION_AUDIO_TO_CHAR / _OBJECT named.
    void SetScriptEntityPositions(std::function<std::optional<Vector3>(std::int32_t)> source) {
        scriptEntityPosition_ = std::move(source);
    }
    AudioVehicleShared& VehicleShared() { return vehicleShared_; }
    const SurfaceInfos* Surfaces() const { return surfaces_; }
    void SetSurfaces(const SurfaceInfos* surfaces) { surfaces_ = surfaces; }
    CrtRandom& Random() { return *random_; }
    const AudioClock& Clock() const { return sounds_.Clock(); }
    bool Initialised() const { return initialised_; }

    // What the radio reads each frame; the host and the vehicle code fill it before Service.
    AudioRadioWorld radioWorld;

private:
    // CAEAudioHardware as CAECutsceneTrackManager calls it. Service also lets the stream thread
    // run (or runs it in tests without a thread), since a waiting preload spins on it.
    class TrackHardware final : public AudioTrackHardware {
    public:
        explicit TrackHardware(AudioHardware& hardware) : hardware_(hardware) {}
        std::int32_t GetTrackPlayTime() override { return hardware_.GetTrackPlayTime(); }
        void Service() override;
        void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs, std::uint8_t flags,
                       bool bassActive, bool bassGrouped) override {
            hardware_.PlayTrack(trackId, nextTrackId, startOffsetMs, flags, bassActive, bassGrouped);
        }
        void StartTrackPlayback() override { hardware_.StartTrackPlayback(); }
        void StopTrack() override { hardware_.StopTrack(); }
        void StopSound(std::int16_t channel, std::uint16_t slot) override { hardware_.StopSound(channel, slot); }
        void DisableBassEq() override { hardware_.DisableBassEq(); }
        void SetChannelFlags(std::int16_t channel, std::uint16_t slot, std::int16_t flags) override {
            hardware_.SetChannelFlags(channel, slot, flags);
        }
        void SetChannelVolume(std::int16_t channel, std::uint16_t slot, float volume) override {
            hardware_.SetChannelVolume(channel, slot, volume);
        }
        void SetChannelFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor) override {
            hardware_.SetChannelFrequencyScalingFactor(channel, slot, factor);
        }

    private:
        AudioHardware& hardware_;
    };

    AudioConfig config_;
    AudioHardware hardware_;
    TrackHardware trackHardware_{hardware_};
    AudioSoundManager sounds_;
    AudioFrontendEntity frontend_;
    AudioWeaponEntity weapons_;
    AudioRadioTrackManager radio_;
    AudioUserTrackManager userTracks_;
    AudioCutsceneTrackManager cutscene_;
    AudioSpeechShared speech_;
    AudioWeatherEntity weather_;
    AudioExplosionEntity explosion_; // CAudioEngine::m_ExplosionAudioEntity
    std::array<AudioDoorEntity, 50> garageDoors_; // the garages' own (CGarage +0x50)
    AudioCollisionEntity collision_;
    AudioScriptEntity script_;
    std::function<std::optional<Vector3>(std::int32_t)> scriptEntityPosition_;
    std::int8_t savedRadioStation_{-1};
    bool playingMissionCompleteTrack_{}, stoppingMissionCompleteTrack_{};
    void WaitForStream(const std::function<bool()>& done);
    AudioVehicleShared vehicleShared_;
    CrtRandom* random_{};
    const SurfaceInfos* surfaces_{};
    std::int16_t backgroundChannel_{-1};
    bool initialised_{};
};

}
