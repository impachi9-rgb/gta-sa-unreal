// Audio entities of gta_sa.exe 1.0 US: CAETwinLoopSoundEntity, CAEFrontendAudioEntity, the garage
// doors of CAEDoorAudioEntity, CAEPedAudioEntity's events and CAEWeaponAudioEntity's firearms.
#include "AudioEntities.h"
#include "AudioJackExplosion.h"
#include "AudioVehiclePedHit.h"

#include "AudioEngine.h"
#include "SurfaceInfos.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr Vector3 kLeft{-1.f, 0.f, 0.f};
constexpr Vector3 kRight{1.f, 0.f, 0.f};
constexpr Vector3 kFront{0.f, 1.f, 0.f};

// Flag sets as the executable stores them (0x4DD648 and the other cases).
constexpr std::uint16_t kMenuFlags = 0x151B; // forced front, rolled off, unduckable, unpausable, physical, uncancellable, front end
constexpr std::uint16_t kMenuFlagsNoRollOff = 0x111B;
constexpr std::uint16_t kFrontFlags = 0x011B;   // unduckable, unpausable, physical, uncancellable, front end
constexpr std::uint16_t kSoundFlagsRetune = 0x014B;
constexpr std::uint16_t kResprayFlags = 0x110F;  // CAESound flags of AE_FRONTEND_CAR_RESPRAY (0x4DDC9A)
constexpr std::uint16_t kSoundFlagsRetunePaused = 0x015B;


}

// --- CAETwinLoopSoundEntity ----------------------------------------------------------------------

void AudioTwinLoopSound::Initialise(AudioSoundManager& manager, std::int16_t bankSlot, std::int16_t soundA,
                                    std::int16_t soundB, AudioEntity* parent, std::uint16_t swapMin,
                                    std::uint16_t swapMax, std::int16_t percentA, std::int16_t percentB) {
    // 0x4F28A0: the entity is in use from here on, the first sound audible, no sounds yet.
    manager_ = &manager;
    bankSlot_ = bankSlot;
    soundIds_[0] = soundA;
    soundIds_[1] = soundB;
    parent_ = parent;
    swapMin_ = swapMin;
    swapMax_ = swapMax;
    percentages_[0] = percentA;
    percentages_[1] = percentB;
    sounds_.fill(nullptr);
    firstPlaying_ = true;
    inUse_ = true;
}

void AudioTwinLoopSound::RecalculateSwapTime() {
    // 0x4F2C67, 0x4F2E29: the next swap in swapMin..swapMax ms of the pause-mode clock.
    const std::int32_t wait = AudioRandomInt(manager_->Random(), swapMin_, swapMax_);
    swapAtMs_ = manager_->Clock().timeMsPauseMode + static_cast<std::uint32_t>(wait);
}

void AudioTwinLoopSound::PlayTwinLoopSound(const Vector3& position, float volume, float speed, float rollOff,
                                           float doppler, std::uint16_t flags) {
    // 0x4F2CB0. The old pair is stopped (the entity stays as it was); each new sound starts at its
    // fixed percentage or a random one, the second one silent.
    for (AudioSound* old : sounds_) {
        if (old != nullptr) {
            old->StopSoundAndForget();
        }
    }
    AudioPlayParams p;
    p.bankSlot = bankSlot_;
    p.entity = this;
    p.position = position;
    p.rollOff = rollOff;
    p.speed = speed;
    p.doppler = doppler;
    p.flags = static_cast<std::uint16_t>(flags | kSoundRequestUpdates | kSoundStartPercentage);
    const float startVolume[2] = {volume, kAudioVolumeSilence};
    for (std::size_t half = 0; half < 2; ++half) {
        std::int16_t start = percentages_[half];
        if (start == -1) {
            start = static_cast<std::int16_t>(AudioRandomInt(manager_->Random(), 0, 99));
        }
        p.soundId = soundIds_[half];
        p.volume = startVolume[half];
        p.playTime = start;
        sounds_[half] = manager_->PlaySound(p);
    }
    RecalculateSwapTime();
    firstPlaying_ = true;
}

void AudioTwinLoopSound::UpdateTwinLoopSound(const Vector3& position, float volume, float speed) {
    // 0x4F29A0: both follow the position and speed; only the audible one takes the volume.
    const std::size_t audible = firstPlaying_ ? 0 : 1;
    for (std::size_t half = 0; half < 2; ++half) {
        AudioSound* sound = sounds_[half];
        if (sound == nullptr) {
            continue;
        }
        sound->SetPosition(position);
        if (half == audible) {
            sound->volume = volume;
        }
        sound->speed = speed;
    }
}

void AudioTwinLoopSound::SwapSounds() {
    // 0x4F2C10: with both sounds alive, the silent one takes the audible one's volume.
    if (sounds_[0] == nullptr || sounds_[1] == nullptr) {
        return;
    }
    AudioSound& loud = *sounds_[firstPlaying_ ? 0 : 1];
    AudioSound& quiet = *sounds_[firstPlaying_ ? 1 : 0];
    quiet.volume = loud.volume;
    loud.volume = kAudioVolumeSilence;
    firstPlaying_ = !firstPlaying_;
    RecalculateSwapTime();
}

void AudioTwinLoopSound::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4F2E90: a finished sound is let go; the first sound's update swaps once the time is up.
    if (position == -1) {
        std::replace(sounds_.begin(), sounds_.end(), &sound, static_cast<AudioSound*>(nullptr));
    }
    if (&sound == sounds_[0] && DoSoundsSwitchThisFrame()) {
        SwapSounds();
    }
}

void AudioTwinLoopSound::StopSound() {
    // 0x4F2930: the sounds stop but stay referenced until they report their end.
    std::for_each(sounds_.begin(), sounds_.end(), [](AudioSound* sound) {
        if (sound != nullptr) {
            sound->StopSound();
        }
    });
}

bool AudioTwinLoopSound::DoSoundsSwitchThisFrame() const {
    // 0x4F2CA0 (unsigned compare).
    return manager_ != nullptr && manager_->Clock().timeMsPauseMode > swapAtMs_;
}

void AudioTwinLoopSound::StopSoundAndForget() {
    // 0x4F2960
    for (AudioSound*& sound : sounds_) {
        if (sound != nullptr) {
            sound->StopSoundAndForget();
            sound = nullptr;
        }
    }
    inUse_ = false;
}

// --- CAEFrontendAudioEntity ----------------------------------------------------------------------

void AudioFrontendEntity::Initialise(AudioEngine& engine) {
    // 0x5B9AB0
    engine_ = &engine;
    lastFrameGeneral_ = lastFrameMissionComplete_ = 0;
    lastFrameBulletPass_ = 0;
    numBulletSounds_ = 0;
    bulletPassBank_ = audio_bank::kBulletPass1;
    amplifierWakeUp_ = false;
    amplifierSound_ = nullptr;
    AudioHardware& hw = engine.Hardware();
    hw.LoadSoundBank(audio_bank::kFrontendMenu, audio_slot::kFrontendMenu);
    hw.LoadSoundBank(audio_bank::kFrontendGame, audio_slot::kFrontendGame);
    hw.LoadSoundBank(audio_bank::kBulletPass1, audio_slot::kBulletPass);
    loadingTuneSeed_ = static_cast<std::int16_t>(AudioRandomInt(engine.Random(), 0, 3));
    hw.LoadSound(audio_bank::kLoading, static_cast<std::int16_t>(2 * loadingTuneSeed_), audio_slot::kCollisions);
    hw.LoadSound(audio_bank::kLoading, static_cast<std::int16_t>(2 * loadingTuneSeed_ + 1), audio_slot::kWeaponGen);
}

void AudioFrontendEntity::Reset() {
    lastFrameGeneral_ = lastFrameMissionComplete_ = 0;
}

bool AudioFrontendEntity::IsLoadingTuneActive() const {
    return engine_ && const_cast<AudioEngine*>(engine_)->Sounds().AreSoundsOfThisEventPlayingForThisEntity(
                          audio_event::kFrontendLoadingTuneStart, this) != 0;
}

bool AudioFrontendEntity::IsRadioTuneSoundActive() const {
    return engine_ && (engine_->Clock().paused ? retunePaused_.IsActive() : retune_.IsActive());
}

void AudioFrontendEntity::PlayPair(std::int16_t slot, std::int16_t left, std::int16_t right, float volume, float speed,
                                   std::uint16_t flags, float doppler) {
    AudioSoundManager& sm = engine_->Sounds();
    AudioPlayParams p;
    p.bankSlot = slot;
    p.entity = this;
    p.volume = volume;
    p.speed = speed;
    p.doppler = doppler;
    p.flags = flags;
    p.soundId = left;
    p.position = kLeft;
    sm.PlaySound(p);
    p.soundId = right;
    p.position = kRight;
    sm.PlaySound(p);
}

void AudioFrontendEntity::AddAudioEvent(std::int32_t event, float volumeChange, float speed) {
    // 0x4DD4A0: the volume is EventVol.dat's value plus the change; the speed is written into the
    // sound after CAESound::Initialise.
    if (!engine_) {
        return;
    }
    AudioHardware& hw = engine_->Hardware();
    AudioSoundManager& sm = engine_->Sounds();
    const float volume = engine_->DefaultVolume(event) + volumeChange;
    const std::uint32_t frame = engine_->Clock().frameCounter;
    const bool game = hw.IsSoundBankLoaded(audio_bank::kFrontendGame, audio_slot::kFrontendGame);
    const bool menu = hw.IsSoundBankLoaded(audio_bank::kFrontendMenu, audio_slot::kFrontendMenu);
    using namespace audio_event;
    switch (event) {
    case kFrontendStart:
        if (game) {
            PlayPair(audio_slot::kFrontendGame, 25, 26, volume, speed, kMenuFlags);
        }
        return;
    case kFrontendPickupInfo:
    case kFrontendDisplayInfo:
        if (game) {
            PlayPair(audio_slot::kFrontendGame, 14, 15, volume, speed, kMenuFlags);
        }
        return;
    case kFrontendSelect:
        if (menu) {
            PlayPair(audio_slot::kFrontendMenu, 6, 7, volume, speed, kMenuFlags);
        }
        return;
    case kFrontendBack:
        if (menu) {
            PlayPair(audio_slot::kFrontendMenu, 0, 1, volume, speed, kMenuFlags);
        }
        return;
    case kFrontendHighlight:
        if (menu) {
            PlayPair(audio_slot::kFrontendMenu, 4, 5, volume, speed, kMenuFlagsNoRollOff);
        }
        return;
    case kFrontendError:
        if (menu) {
            PlayPair(audio_slot::kFrontendMenu, 2, 3, volume, speed, kMenuFlags);
        }
        return;
    case kFrontendNoiseTest:
        if (menu) {
            AudioPlayParams p;
            p.bankSlot = audio_slot::kFrontendMenu;
            p.soundId = 8;
            p.entity = this;
            p.position = kFront;
            p.volume = volume;
            p.speed = speed;
            p.flags = kFrontFlags;
            sm.PlaySound(p);
        }
        return;
    case kFrontendPickupWeapon: // the car bomb and purchase events share the case (0x4DDA89)
    case 18:
    case 19:
    case 20:
    case 40:
        if (game && frame >= lastFrameGeneral_ + 5) {
            lastFrameGeneral_ = frame;
            PlayPair(audio_slot::kFrontendGame, 27, 28, volume, speed, kMenuFlagsNoRollOff);
        }
        return;
    case kFrontendPickupMoney:
    case kFrontendPickupHealth:
    case 9:
    case 10:
        if (game && frame >= lastFrameGeneral_ + 5) {
            lastFrameGeneral_ = frame;
            PlayPair(audio_slot::kFrontendGame, 16, 17, volume, speed, kMenuFlagsNoRollOff);
        }
        return;
    case 12:
    case 13:
    case 43:
        // Jump table cases 0xC, 0xD, 0x2B: the part and mission complete jingles (bug 294: the
        // port had them on 14, 15, 17).
        if (game && frame >= lastFrameMissionComplete_ + 5) {
            lastFrameMissionComplete_ = frame;
            PlayPair(audio_slot::kFrontendGame, 18, 19, volume, speed, kMenuFlags);
        }
        return;
    case 14:
    case 15:
    case 17:
        // Cases 0xE, 0xF, 0x11: the garage's "no money", "not sprayable" and "bomb fitted" pair,
        // CAESound::Initialise's speed 0.841 (0x3F574BC7); the event's speed argument is not used.
        if (game && frame >= lastFrameGeneral_ + 5) {
            lastFrameGeneral_ = frame;
            PlayPair(audio_slot::kFrontendGame, 27, 28, volume, 0.841f, kMenuFlagsNoRollOff);
        }
        return;
    case 16:
        // Case 0x10 AE_FRONTEND_CAR_RESPRAY (0x4DDC15): the spray paint sound of the weapon bank,
        // left and right at speeds 1.0 and 1.1892 (0x3F983809) in a random order, flags 0x110F;
        // UpdateParameters stops it 1.9 s after the last event.
        if (hw.IsSoundBankLoaded(audio_bank::kWeapons, audio_slot::kWeaponGen)) {
            const bool higherLeft = AudioResolveProbability(engine_->Random(), 0.5f);
            const float higher = std::bit_cast<float>(0x3F983809u);
            AudioPlayParams p;
            p.bankSlot = audio_slot::kWeaponGen;
            p.soundId = 28;
            p.entity = this;
            p.volume = volume;
            p.flags = kResprayFlags;
            p.event = 16;
            p.position = kLeft;
            p.speed = higherLeft ? higher : 1.f;
            sm.PlaySound(p);
            p.position = kRight;
            p.speed = higherLeft ? 1.f : higher;
            sm.PlaySound(p);
            lastTimeCarRespray_ = engine_->Clock().timeMs;
        }
        return;
    case kFrontendWakeupAmplifier:
        if (!amplifierWakeUp_ && game) {
            AudioPlayParams p;
            p.bankSlot = audio_slot::kFrontendGame;
            p.soundId = 8;
            p.entity = this;
            p.position = kFront;
            p.volume = volume;
            p.speed = speed;
            p.flags = kFrontFlags | kSoundRequestUpdates;
            amplifierSound_ = sm.PlaySound(p);
            amplifierWakeUp_ = amplifierSound_ != nullptr;
        }
        return;
    case kFrontendRadioRetuneStart:
        // 0x4DE381: the static noise as a twin loop of front-end sounds 2 and 1.
        if (game) {
            AudioTwinLoopSound& loop = engine_->Clock().paused ? retunePaused_ : retune_;
            if (!loop.IsActive()) {
                loop.Initialise(sm, audio_slot::kFrontendGame, 2, 1, this, 200, 650);
                loop.PlayTwinLoopSound(kFront, volume, 1.f, 1.f, 1.f,
                                       engine_->Clock().paused ? kSoundFlagsRetunePaused : kSoundFlagsRetune);
            }
        }
        return;
    case kFrontendRadioRetuneStop:
        if (AudioTwinLoopSound& loop = engine_->Clock().paused ? retunePaused_ : retune_; loop.IsActive()) {
            loop.StopSoundAndForget();
        }
        return;
    case kFrontendRadioRetuneStopPaused:
        if (retunePaused_.IsActive()) {
            retunePaused_.StopSoundAndForget();
        }
        return;
    case kFrontendRadioClickOn:
    case kFrontendRadioClickOff:
        if (game) {
            AudioPlayParams p;
            p.bankSlot = audio_slot::kFrontendGame;
            p.soundId = 23;
            p.entity = this;
            p.position = kFront;
            p.volume = volume;
            p.doppler = event == kFrontendRadioClickOff ? 0.8909f : 1.0f;
            p.flags = kFrontFlags;
            sm.PlaySound(p);
        }
        return;
    case kFrontendLoadingTuneStart:
        if (hw.IsSoundLoaded(audio_bank::kLoading, static_cast<std::int16_t>(2 * loadingTuneSeed_), audio_slot::kCollisions) &&
            hw.IsSoundLoaded(audio_bank::kLoading, static_cast<std::int16_t>(2 * loadingTuneSeed_ + 1), audio_slot::kWeaponGen) &&
            !sm.AreSoundsOfThisEventPlayingForThisEntity(kFrontendLoadingTuneStart, this)) {
            for (int side = 0; side < 2; ++side) {
                AudioPlayParams p;
                p.bankSlot = side == 0 ? audio_slot::kCollisions : audio_slot::kWeaponGen;
                p.soundId = static_cast<std::int16_t>(2 * loadingTuneSeed_ + side);
                p.entity = this;
                p.position = side == 0 ? kLeft : kRight;
                p.volume = volume;
                p.speed = speed;
                p.flags = kMenuFlagsNoRollOff;
                p.event = kFrontendLoadingTuneStart;
                sm.PlaySound(p);
            }
        }
        return;
    case kFrontendLoadingTuneStop:
        sm.CancelSoundsOfThisEventPlayingForThisEntity(kFrontendLoadingTuneStart, this);
        return;
    case 27: // a bullet passing the camera (CBulletTraces::AddTrace, 0x723750): left rear,
    case 28: // left front,
    case 29: // right rear,
    case 30: // right front
    {
        // 0x4DDE5A..0x4DE1D3: at most one every 5 frames from the bank in slot 42; after 11
        // sounds the next bank of 28..31 is loaded once nothing plays from the slot.
        if (!hw.IsSoundBankLoaded(bulletPassBank_, audio_slot::kBulletPass) || frame < lastFrameBulletPass_ + 5) {
            return;
        }
        if (numBulletSounds_ > 10) {
            if (sm.AreSoundsPlayingInBankSlot(audio_slot::kBulletPass) != 0) {
                return;
            }
            bulletPassBank_ = static_cast<std::int16_t>(bulletPassBank_ + 1);
            if (bulletPassBank_ > 31) {
                bulletPassBank_ = audio_bank::kBulletPass1;
            }
            hw.LoadSoundBank(bulletPassBank_, audio_slot::kBulletPass);
            numBulletSounds_ = 0;
            return;
        }
        // The positions 0x4DD50B..0x4DD584: x -0.1 for 27 and 28, 0.1 for 29 and 30; y -1 for the
        // rear (27, 29), 1 for the front.
        static constexpr Vector3 kPass[4] = {{-0.1f, -1.f, 0.f}, {-0.1f, 1.f, 0.f}, {0.1f, -1.f, 0.f}, {0.1f, 1.f, 0.f}};
        lastFrameBulletPass_ = frame;
        AudioPlayParams p;
        p.bankSlot = audio_slot::kBulletPass;
        p.soundId = static_cast<std::int16_t>(AudioRandomInt(engine_->Random(), 0, 2));
        p.entity = this;
        p.position = kPass[event - 27];
        p.volume = volume;
        p.event = event;
        p.speedVariance = 0.03125f;
        p.flags = kSoundFrontEnd | kSoundUncancellable | kSoundRequestUpdates;
        sm.PlaySound(p);
        ++numBulletSounds_;
        return;
    }
    default:
        return;
    }
}

void AudioFrontendEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4DEDA0: the respray sound stops 1900 ms after the last respray event (unsigned compare).
    if (sound.event == 16 && position > 0 && engine_ && lastTimeCarRespray_ + 1900u < engine_->Clock().timeMs) {
        sound.StopSoundAndForget();
    }
    if (&sound == amplifierSound_ && position == -1) {
        amplifierSound_ = nullptr;
        amplifierWakeUp_ = false;
    }
}

// --- CAEDoorAudioEntity -------------------------------------------------------------------------

void AudioDoorEntity::StaticInitialise(AudioHardware& hardware) {
    hardware.LoadSoundBank(audio_bank::kDoors, audio_slot::kDoors);
}

void AudioDoorEntity::PlayDoorSound(std::int16_t sound, std::int32_t event, const Vector3& position, float volume,
                                    float speed) {
    AudioHardware& hw = engine_->Hardware();
    if (!hw.IsSoundBankLoaded(audio_bank::kDoors, audio_slot::kDoors)) {
        StaticInitialise(hw);
        return;
    }
    // A position of (-1000, -1000, -1000) or zero is a front-end sound in front of the listener.
    const bool frontEnd = (position.x == -1000.f && position.y == -1000.f && position.z == -1000.f) ||
                          (position.x == 0.f && position.y == 0.f && position.z == 0.f);
    AudioPlayParams p;
    p.bankSlot = audio_slot::kDoors;
    p.soundId = sound;
    p.entity = this;
    p.position = frontEnd ? kFront : position;
    p.volume = engine_->DefaultVolume(event) + volume;
    p.rollOff = 2.f;
    p.speed = speed;
    p.flags = static_cast<std::uint16_t>(kSoundRequestUpdates | (frontEnd ? kSoundFrontEnd : 0));
    p.event = event;
    engine_->Sounds().PlaySound(p);
}

void AudioDoorEntity::AddAudioEvent(std::int32_t event, const Vector3& position, float volume, float speed) {
    // 0x4DC860. The closing sound does not cancel the entity's sounds first; the others do.
    if (!engine_) {
        return;
    }
    AudioSoundManager& sm = engine_->Sounds();
    const std::uint32_t now = engine_->Clock().timeMs;
    constexpr float kLow = 0.79f; // 0x3F4A3D71
    using namespace audio_event;
    switch (event) {
    case kGarageDoorOpening:
    case kGarageDoorClosing:
        if (sm.AreSoundsOfThisEventPlayingForThisEntity(event, this) == 0) {
            if (event == kGarageDoorOpening) {
                sm.CancelSoundsOwnedByAudioEntity(this, true);
            }
            if (time_ + 300 < now) {
                PlayDoorSound(2, event, position, volume, event == kGarageDoorOpening ? kLow : 1.f);
            }
            PlayDoorSound(0, event, position, volume, speed);
        }
        break;
    case kGarageDoorOpened:
    case kGarageDoorClosed: {
        const std::int32_t moving = event == kGarageDoorOpened ? kGarageDoorOpening : kGarageDoorClosing;
        if (sm.AreSoundsOfThisEventPlayingForThisEntity(event, this) == 0 &&
            sm.AreSoundsOfThisEventPlayingForThisEntity(moving, this) != 0) {
            sm.CancelSoundsOwnedByAudioEntity(this, true);
            PlayDoorSound(2, event, position, volume, event == kGarageDoorOpened ? 1.f : kLow);
        }
        break;
    }
    default:
        return;
    }
    time_ = now;
}

void AudioDoorEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4DCA60: a moving door's sound ends 10 s after the last event with the stop sound, or when
    // the stop sound plays.
    if (position <= 0 || !engine_ || (sound.event != audio_event::kGarageDoorOpening &&
                                      sound.event != audio_event::kGarageDoorClosing)) {
        return;
    }
    AudioSoundManager& sm = engine_->Sounds();
    const std::uint32_t now = engine_->Clock().timeMs;
    const bool opening = sound.event == audio_event::kGarageDoorOpening;
    const std::int32_t stop = opening ? audio_event::kGarageDoorOpened : audio_event::kGarageDoorClosed;
    if (time_ + 10000 < now) {
        if (sm.AreSoundsOfThisEventPlayingForThisEntity(stop, this) == 0 &&
            sm.AreSoundsOfThisEventPlayingForThisEntity(sound.event, this) != 0) {
            sm.CancelSoundsOwnedByAudioEntity(this, true);
            PlayDoorSound(2, stop, sound.currPos, 0.f, opening ? 1.f : 0.79f);
        }
        time_ = now;
        sound.StopSoundAndForget();
        return;
    }
    if (sm.AreSoundsOfThisEventPlayingForThisEntity(stop, this) != 0) {
        sound.StopSoundAndForget();
    }
}

// --- CAEPedAudioEntity ---------------------------------------------------------------------------

void AudioPedEntity::StaticInitialise(AudioHardware& hardware) {
    // 0x5B98A0
    hardware.LoadSoundBank(audio_bank::kFeetGeneric, audio_slot::kFootstepsGeneric);
    hardware.LoadSoundBank(audio_bank::kSwimming, audio_slot::kSwimming);
}

void AudioPedEntity::Initialise(AudioEngine& engine, AudioPedSource* ped) {
    engine_ = &engine;
    ped_ = ped;
    canAddEvent_ = true;
}

void AudioPedEntity::Terminate() {
    canAddEvent_ = false;
    if (engine_) {
        engine_->Sounds().CancelSoundsOwnedByAudioEntity(this, true);
        if (ped_) {
            engine_->Sounds().ForgetPhysical(ped_);
        }
    }
    ped_ = nullptr;
    jetPackSounds_[0] = jetPackSounds_[1] = jetPackSounds_[2] = nullptr;
    jetPack_.TurnOff();
}

void AudioPedEntity::AddAudioEvent(std::int32_t event, float volume, float speed, std::uint32_t forcedSurface) {
    // 0x4E2BB0
    if (!canAddEvent_ || !ped_ || !engine_) {
        return;
    }
    switch (event) {
    case audio_event::kPedFootstepLeft:
    case audio_event::kPedFootstepRight:
        HandleFootstepEvent(event, volume, speed, forcedSurface);
        break;
    case audio_event::kPedLandOnFeetAfterFall:
    case audio_event::kPedCollapseAfterFall:
        HandleLandingEvent(event);
        break;
    case audio_event::kPedJackedCarPunch:
    case audio_event::kPedJackedCarHeadBang:
    case audio_event::kPedJackedCarKick:
    case audio_event::kPedJackedBike:
    case audio_event::kPedJackedDozer:
        HandlePedJacked(event);
        break;
    case audio_event::kPedCrunch:
        HandlePedCrunch(volume, speed);
        break;
    default:
        break;
    }
}

void AudioPedEntity::HandlePedCrunch(float volume, float speed) {
    // 0x4E2CDA: the sounds sit at the ped's position (the event's entity, the ped itself from
    // SayDeathSample) and are not registered with it.
    AudioVehiclePedHitInputs in;
    in.eventVolume = [&](std::int32_t row) { return engine_->DefaultVolume(row); };
    in.loaded = [&](std::int16_t bank, std::int16_t slot) { return engine_->Hardware().IsSoundBankLoaded(bank, slot); };
    in.eventPlaying = [&](std::int32_t e) { return engine_->Sounds().AreSoundsOfThisEventPlayingForThisEntity(e, this) != 0; };
    in.random = [&](std::int32_t min, std::int32_t max) { return AudioRandomInt(engine_->Random(), min, max); };
    const Vector3 position = ped_->AudioState().position;
    in.request = [&](const AudioPlayParams& planned) {
        AudioPlayParams p = planned;
        p.entity = this;
        p.position = position;
        engine_->Sounds().PlaySound(p);
    };
    lastCrunchSounds_ = static_cast<std::int32_t>(AudioPlanPedCrunchEvent(volume, speed, in).sounds.size());
}

void AudioPedEntity::HandlePedJacked(std::int32_t event) {
    // 0x4E2350: the sounds start silent and UpdateParameters gives them their speed on time.
    AudioHardware& hw = engine_->Hardware();
    const auto loaded = [&](std::int16_t bank, std::int16_t slot) { return hw.IsSoundBankLoaded(bank, slot); };
    const auto random = [&](std::int32_t min, std::int32_t max) { return AudioRandomInt(engine_->Random(), min, max); };
    const AudioEventPlan plan = AudioPlanPedJacked(event, engine_->DefaultVolume(event), engine_->Clock().timeMs,
                                                   engine_->IsLoadingTuneActive(), loaded, random);
    for (const AudioBankLoad& load : plan.loads) {
        hw.LoadSoundBank(load.bank, load.slot);
    }
    const Vector3 position = ped_->AudioState().position;
    for (AudioPlayParams p : plan.sounds) {
        p.entity = this;
        p.position = position;
        p.registerWith = ped_;
        engine_->Sounds().PlaySound(p);
    }
    lastJackedSounds_ = static_cast<std::int32_t>(plan.sounds.size());
    lastJackedLoads_ = static_cast<std::int32_t>(plan.loads.size());
}

void AudioPedEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4E1180. The jetpack loops first: forgotten when finished, else moved to the ped. The wind
    // sound (+0x150) and the swim splash volume (events 0x4A, 0x4B) are not ported: the port's
    // ped plays neither.
    for (AudioSound*& jet : jetPackSounds_) {
        if (jet == &sound) {
            if (position == -1) {
                jet = nullptr;
            } else if (ped_) {
                sound.SetPosition(ped_->AudioState().position);
            }
            return;
        }
    }
    if (engine_) {
        AudioPedDelayedSoundStarts(sound, position, engine_->Clock().timeMs);
    }
}

void AudioPedEntity::TurnOnJetPack() {
    // 0x4E28A0: only with a ped, not playing and none of the three sounds held.
    if (!ped_ || !engine_ || jetPack_.playing || jetPackSounds_[0] || jetPackSounds_[1] || jetPackSounds_[2]) {
        return;
    }
    jetPack_.TurnOn(true);
    const Vector3 position = ped_->AudioState().position;
    constexpr std::int16_t kSlots[3] = {audio_slot::kVehicleGen, audio_slot::kWeaponGen, audio_slot::kFrontendGame};
    constexpr std::int16_t kSounds[3] = {26, 10, 0};
    for (int i = 0; i < 3; ++i) {
        // CAESound::Initialise(slot, sound, this, ped position, -100, 1, 1, 1, 0, 0, 0, 0), then
        // m_fSpeed = 1 and m_nEnvironmentFlags = SOUND_REQUEST_UPDATES; no bank check.
        AudioPlayParams p;
        p.bankSlot = kSlots[i];
        p.soundId = kSounds[i];
        p.entity = this;
        p.position = position;
        p.volume = -100.f;
        p.rollOff = 1.f;
        p.speed = 1.f;
        p.doppler = 1.f;
        p.flags = kSoundRequestUpdates;
        jetPackSounds_[i] = engine_->Sounds().PlaySound(p);
        jetPack_.sounds[i] = jetPackSounds_[i] != nullptr;
    }
}

void AudioPedEntity::TurnOffJetPack() {
    // 0x4E2A70 -> StopJetPackSound (0x4E1120).
    for (AudioSound*& jet : jetPackSounds_) {
        if (jet) {
            jet->StopSoundAndForget();
            jet = nullptr;
        }
    }
    jetPack_.TurnOff();
}

void AudioPedEntity::UpdateJetPack(float thrustFwd, float thrustAngle) {
    // 0x4E0EE0: a sound the manager has finished is gone (UpdateParameters cleared it).
    for (int i = 0; i < 3; ++i) {
        jetPack_.sounds[i] = jetPackSounds_[i] != nullptr;
    }
    if (!jetPack_.playing || !jetPackSounds_[0] || !jetPackSounds_[1] || !jetPackSounds_[2]) {
        return;
    }
    jetPack_.Update(thrustFwd, thrustAngle);
    for (int i = 0; i < 3; ++i) {
        jetPackSounds_[i]->volume = jetPack_.soundVolume[i];
        jetPackSounds_[i]->speed = jetPack_.soundSpeed[i];
    }
}

void AudioPedEntity::HandleFootstepEvent(std::int32_t event, float volume, float speed, std::uint32_t forcedSurface) {
    // 0x4E13A0
    AudioHardware& hw = engine_->Hardware();
    AudioSoundManager& sm = engine_->Sounds();
    CrtRandom& random = engine_->Random();
    const AudioPedState state = ped_->AudioState();
    volume += engine_->DefaultVolume(event);
    if (state.inTheAir) {
        return;
    }
    volume += static_cast<float>(AudioRandomInt(random, -3, 3));
    const auto play = [&](std::int16_t bank, std::int16_t slot, std::int32_t sound, std::int16_t playTime = 0) {
        if (engine_->EnsureSoundBankIsLoaded(bank, slot)) {
            AudioPlayParams p;
            p.bankSlot = slot;
            p.soundId = static_cast<std::int16_t>(sound);
            p.entity = this;
            p.position = state.position;
            p.volume = volume;
            p.speed = speed;
            p.flags = kSoundStartPercentage;
            p.speedVariance = 0.0588f;
            p.playTime = playTime;
            p.registerWith = ped_;
            sm.PlaySound(p);
        }
    };
    const auto generic = [&] {
        play(audio_bank::kFeetGeneric, audio_slot::kFootstepsGeneric, AudioRandomInt(random, 1, 5));
    };
    if (!state.isPlayer) {
        volume -= 3.f;
        generic();
        return;
    }
    const auto tryPlayer = [&](std::int16_t bank, std::int16_t slot, std::int32_t sound, bool cancel, std::int16_t playTime) {
        if (hw.IsSoundBankLoaded(bank, slot)) {
            play(bank, slot, sound, playTime);
            return;
        }
        if (cancel && sm.AreSoundsPlayingInBankSlot(slot) - 1 <= 1) {
            sm.CancelSoundsInBankSlot(slot, false);
        }
        hw.LoadSoundBank(bank, slot);
        generic();
    };
    const SurfaceInfos* surfaces = engine_->Surfaces();
    const std::uint32_t surface = state.contactSurface;
    if (!surfaces) {
        generic();
        return;
    }
    if (surfaces->IsAudioWater(forcedSurface) || surfaces->IsAudioWater(surface)) {
        tryPlayer(audio_bank::kSwimming, audio_slot::kSwimming, AudioRandomInt(random, 0, 4), false, 50);
    } else if (surfaces->IsAudioConcrete(surface)) {
        generic();
    } else if (surfaces->IsAudioGrass(surface) || surfaces->IsAudioLongGrass(surface)) {
        tryPlayer(audio_bank::kFeetGrass, audio_slot::kFootstepsPlayer, AudioRandomInt(random, 0, 4), true, 0);
    } else if (surfaces->IsAudioSand(surface)) {
        tryPlayer(audio_bank::kFeetSand, audio_slot::kFootstepsPlayer, AudioRandomInt(random, 0, 3), true, 0);
    } else if (surfaces->IsAudioGravel(surface)) {
        tryPlayer(audio_bank::kFeetGravel, audio_slot::kFootstepsPlayer, AudioRandomInt(random, 0, 4), true, 0);
    } else if (surfaces->IsAudioWood(surface)) {
        tryPlayer(audio_bank::kFeetWood, audio_slot::kFootstepsPlayer, AudioRandomInt(random, 0, 4), true, 0);
    } else if (surfaces->IsAudioTile(surface)) {
        tryPlayer(audio_bank::kFeetTile, audio_slot::kFootstepsPlayer, AudioRandomInt(random, 0, 4), true, 0);
    } else if (surfaces->IsAudioMetal(surface)) {
        tryPlayer(audio_bank::kFeetMetal, audio_slot::kFootstepsPlayer, AudioRandomInt(random, 0, 4), true, 0);
    } else {
        generic();
    }
}

void AudioPedEntity::HandleLandingEvent(std::int32_t event) {
    // 0x4E18E0
    const AudioPedState state = ped_->AudioState();
    if (state.inTheAir) {
        return;
    }
    const float volume = engine_->DefaultVolume(event);
    AudioPlayParams p;
    p.entity = this;
    p.position = state.position;
    p.flags = kSoundStartPercentage;
    p.speedVariance = 0.0588f;
    p.registerWith = ped_;
    const SurfaceInfos* surfaces = engine_->Surfaces();
    if (surfaces && surfaces->IsAudioWater(state.contactSurface)) {
        if (engine_->EnsureSoundBankIsLoaded(audio_bank::kSwimming, audio_slot::kSwimming)) {
            p.bankSlot = audio_slot::kSwimming;
            p.soundId = static_cast<std::int16_t>(AudioRandomInt(engine_->Random(), 0, 4));
            p.volume = std::max(0.f, volume);
            p.playTime = 50;
            engine_->Sounds().PlaySound(p);
        }
    } else if (engine_->EnsureSoundBankIsLoaded(audio_bank::kFeetGeneric, audio_slot::kFootstepsGeneric)) {
        p.bankSlot = audio_slot::kFootstepsGeneric;
        p.soundId = event == audio_event::kPedLandOnFeetAfterFall ? 6 : 0;
        p.volume = volume;
        engine_->Sounds().PlaySound(p);
    }
}

AudioFootstep AudioPlayFootSteps(const AudioFootstepInputs& in) {
    // CPed::PlayFootSteps (0x5E57F0..0x5E5E69): the left foot falls when the walk animation passes
    // total/15, the right one at total/2 + total/15 (both 0.2 s later when ducking).
    AudioFootstep step;
    if (!in.isStanding || !in.hasWalkAnim || !(in.walkBlend > 0.5f) || in.idleBlend >= 1.f) {
        return step;
    }
    float minTime = in.walkTotalTime * std::bit_cast<float>(0x3D888889u); // 1/15 (0x863E0C)
    float maxTime = in.walkTotalTime * 0.5f + minTime;
    if (in.isDucking) {
        minTime += 0.2f;
        maxTime += 0.2f;
    }
    const float now = in.walkCurrentTime;
    const float before = now - in.walkTimeStep;
    std::int32_t event = 0;
    if (minTime <= now && before < minTime) {
        event = audio_event::kPedFootstepLeft;
    } else if (now >= maxTime && before < maxTime) {
        event = audio_event::kPedFootstepRight;
    }
    if (!event) {
        return step;
    }
    step.event = event;
    if (in.isDucking) {
        step.volume = -18.f;
        step.speed = 0.8f;
        return step;
    }
    switch (in.moveState) {
    case 6: // PEDMOVE_RUN
        step.volume = -6.f;
        step.speed = 1.1f;
        break;
    case 7: // PEDMOVE_SPRINT
        step.volume = 0.f;
        step.speed = 1.2f;
        break;
    default:
        step.volume = -12.f;
        step.speed = 0.9f;
        break;
    }
    if (in.playerSneak) {
        step.volume -= 6.f;
        step.speed -= 0.1f;
    }
    return step;
}

// --- CAEWeaponAudioEntity ------------------------------------------------------------------------

void AudioWeaponEntity::Initialise(AudioEngine& engine) {
    // 0x503450
    engine_ = &engine;
    if (!engine.IsLoadingTuneActive()) {
        engine.Hardware().LoadSoundBank(audio_bank::kWeapons, audio_slot::kWeaponGen);
    }
}

// The calls of the area-effect weapon sounds (AudioAreaWeapon.cpp) on this engine, at the ped.
class AudioWeaponEntity::AreaCalls final : public AudioAreaWeaponCalls {
public:
    AreaCalls(AudioWeaponEntity& entity, AudioPhysical* physical) : entity_(entity), physical_(physical) {}
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        return entity_.engine_->Hardware().IsSoundBankLoaded(bank, slot);
    }
    void LoadSoundBank(std::int16_t bank, std::int16_t slot) override {
        entity_.engine_->Hardware().LoadSoundBank(bank, slot);
    }
    bool IsLoadingTuneActive() override { return entity_.engine_->IsLoadingTuneActive(); }
    float DefaultVolume(std::int32_t event) override { return entity_.engine_->DefaultVolume(event); }
    std::uintptr_t RequestSound(const AudioAreaWeaponSound& sound) override {
        AudioPlayParams p;
        p.bankSlot = sound.bankSlot;
        p.soundId = sound.soundId;
        p.entity = &entity_;
        p.position = physical_ ? physical_->AudioPosition() : Vector3{};
        p.volume = sound.volume;
        p.rollOff = sound.rollOff;
        p.speed = sound.speed;
        p.doppler = sound.doppler;
        p.frameDelay = sound.frameDelay;
        p.flags = sound.flags;
        p.speedVariance = sound.speedVariance;
        p.playTime = sound.playTime;
        p.registerWith = physical_;
        p.event = sound.event;
        return reinterpret_cast<std::uintptr_t>(entity_.engine_->Sounds().PlaySound(p));
    }
    void StopSoundAndForget(std::uintptr_t sound) override {
        reinterpret_cast<AudioSound*>(sound)->StopSoundAndForget();
    }

private:
    AudioWeaponEntity& entity_;
    AudioPhysical* physical_;
};

void AudioWeaponEntity::Reset() {
    // 0x503490
    if (engine_) {
        engine_->Sounds().CancelSoundsOwnedByAudioEntity(this, true);
    }
    lastGunFireTimeMs_ = 0;
    area_ = {};
}

void AudioWeaponEntity::Service(AudioPhysical* ped, const AudioPedWeaponServiceInputs& in) {
    if (!engine_) {
        return;
    }
    AreaCalls calls(*this, ped);
    AudioPedWeaponService(area_, calls, in);
}

namespace {

// What WeaponFire (0x504F80) hands PlayGunSounds for each firearm (and the detonator): the
// weapon bank's dry, low, left, right and tail sounds (-1: none), the volume offset, the speed
// and the tail's frequency, as the executable pushes them (floats by their bits).
struct GunVoice {
    std::int32_t weaponType;
    std::int16_t dry, low, left, right, tail;
    float volumeOffset;
    std::uint32_t speedBits;
    std::uint32_t tailFrequencyBits;
};
constexpr std::uint32_t kOne = 0x3F800000;
constexpr GunVoice kGunVoices[] = {
    {22, 52, 53, 6, 7, 8, 0.0f, 0x3FB504D5, kOne},          // pistol, speed 1.41421
    {23, 76, 77, 24, 24, -1, -7.0f, kOne, kOne},            // silenced pistol
    {24, 52, 53, 6, 7, 8, 0.0f, 0x3F71A177, kOne},          // desert eagle, 0.94387
    {25, 73, 74, 21, 22, 23, 0.0f, kOne, kOne},             // shotgun
    {26, 73, 74, 21, 22, 23, 0.0f, 0x3F4B2FEC, 0x3F6E147B}, // sawn-off, 0.7937, tail 0.93
    {27, 73, 74, 21, 22, 23, 0.0f, kOne, kOne},             // combat shotgun
    {28, 29, 30, 0, 1, 2, 0.0f, kOne, kOne},                // micro uzi
    {29, 29, 30, 17, 18, 2, 0.0f, kOne, kOne},              // mp5
    {30, 33, 53, 3, 4, 5, 0.0f, kOne, kOne},                // ak-47
    {31, 33, 53, 3, 4, 5, 0.0f, kOne, kOne},                // m4
    {32, 29, 30, 0, 1, 2, 0.0f, 0x3FA1450F, kOne},          // tec-9, 1.25992
    {33, 52, 53, 26, 27, 23, 0.0f, 0x3F63D70A, kOne},       // country rifle, 0.89
    {34, 52, 53, 26, 27, 23, 0.0f, kOne, kOne},             // sniper rifle
    {40, 49, -1, -1, -1, -1, -14.0f, kOne, kOne},           // detonator
};

const GunVoice* FindGunVoice(std::int32_t weaponType) {
    for (const GunVoice& voice : kGunVoices) {
        if (voice.weaponType == weaponType) {
            return &voice;
        }
    }
    return nullptr;
}

// 20 log10(x) as the executable computes it: FLDLG2, FYL2X in extended precision, then one
// FMUL by 20 (0x858BA4) rounded to float.
float Decibels(float ratio) { return static_cast<float>(std::log10(static_cast<double>(ratio)) * 20.0); }

}

bool AudioIsGunWeapon(std::int32_t weaponType) { return FindGunVoice(weaponType) != nullptr; }

std::vector<AudioPlayParams> AudioPlanGunShot(std::int32_t weaponType, std::int32_t event, float eventRowVolume,
                                              const AudioListener& listener, const Vector3& at,
                                              std::uint8_t& planePitchIndex, CrtRandom& random) {
    // PlayGunSounds (0x503CE0) from 0x503D79 on, with WeaponFire's arguments (0x504F80).
    std::vector<AudioPlayParams> shots;
    const GunVoice* voice = FindGunVoice(weaponType);
    if (voice == nullptr) {
        return shots;
    }
    const float eventVolume = eventRowVolume + voice->volumeOffset;

    // 0x503DA5: guns on planes carry further and sound lower; the plane gun alternates its pitch
    // between 1.08 and 1.0 (0x8CC29C).
    const bool planeGun = event == audio_event::kWeaponFirePlane || event == audio_event::kWeaponFireMinigunPlane;
    float reach = 1.0f;
    float pitch = std::bit_cast<float>(voice->speedBits);
    if (event == audio_event::kWeaponFirePlane) {
        static constexpr std::uint32_t kAlternate[2] = {0x3F8A3D71, 0x3F800000};
        planePitchIndex = static_cast<std::uint8_t>((planePitchIndex + 1) % 2);
        reach = std::bit_cast<float>(0x3FCCCCCDu); // 1.6
        pitch = pitch * std::bit_cast<float>(kAlternate[planePitchIndex]) * 0.7937f;
    } else if (event == audio_event::kWeaponFireMinigunPlane) {
        reach = std::bit_cast<float>(0x3FE66666u); // 1.8
        pitch = pitch * 0.7937f;
    }
    // m_nEvent of every sound but the tails: 6 for the minigun events, otherwise Initialise's -1.
    const bool minigun = event == audio_event::kWeaponFireMinigunAmmo || event == audio_event::kWeaponFireMinigunPlane;
    const std::int32_t shotEvent = minigun ? audio_event::kFrontendPickupWeapon : -1;
    // Every sound: doppler 1, no frame delay, variance or start offset (CAESound::Initialise).
    const auto request = [&](std::int16_t sfx, const Vector3& where, float volume, float rollOff, float speed,
                             std::uint16_t flags, std::int32_t tag) {
        AudioPlayParams p;
        p.bankSlot = audio_slot::kWeaponGen;
        p.soundId = sfx;
        p.position = where;
        p.volume = volume;
        p.rollOff = rollOff;
        p.speed = speed;
        p.doppler = 1.0f;
        p.flags = flags;
        p.event = tag;
        shots.push_back(p);
    };
    constexpr std::uint16_t kOnShooter = kSoundLifespanTiedToPhysical | kSoundRequestUpdates;                       // 0x84
    constexpr std::uint16_t kAtEars = kSoundForcedFront | kSoundRequestUpdates | kSoundFrontEnd;                     // 0x1005
    constexpr std::uint16_t kTailFlags = kSoundForcedFront | kSoundRolledOff | kSoundRequestUpdates | kSoundFrontEnd; // 0x1405
    const Vector3 leftEar{-1.0f, 0.0f, 0.0f};
    const Vector3 rightEar{1.0f, 0.0f, 0.0f};

    // 0x503DEF: the dry crack and the low end at the shooter.
    if (voice->dry != -1) {
        request(voice->dry, at, eventVolume, reach * 0.66f, pitch, kOnShooter, shotEvent);
    }
    if (voice->low != -1) {
        request(voice->low, at, eventVolume, reach * 0.9f, pitch, kOnShooter, shotEvent);
    }

    // 0x503F1B: close to the camera part of the shot is played at the ears. Within 5 m (scaled by
    // the reach) all of it, 3 dB down at the shooter; up to 12 m it crossfades by a -3 dB law.
    float earVolume = kAudioVolumeSilence;
    float shooterVolume = eventVolume;
    if (!planeGun) {
        const Vector3 heard = AudioEnvironment::GetPositionRelativeToCamera(listener, at);
        const float range = std::sqrt(heard.z * heard.z + heard.y * heard.y + heard.x * heard.x) / (reach * 1.25f);
        const float perReach = 1.0f / reach;
        const float inner = 5.0f * perReach;
        if (range <= inner) {
            shooterVolume = eventVolume - 3.0f;
            earVolume = AudioEnvironment::GetDistanceAttenuation(range) + shooterVolume;
        } else {
            const float outer = perReach * 12.0f;
            if (!(range >= outer)) {
                const float blend = (outer - range) / (outer - inner);
                earVolume = Decibels(blend * 0.7071f) + AudioEnvironment::GetDistanceAttenuation(range) + eventVolume;
                // 0x862E14 holds 0.29290003, one step above the float nearest 0.2929.
                shooterVolume = Decibels((1.0f - blend) * std::bit_cast<float>(0x3E95F6FEu) + 0.7071f) + eventVolume;
            }
        }
    }

    // 0x504068: one pitch, +-2 %, for the four body sounds: both ears first, then both at the shooter.
    const float bodySpeed = (AudioRandomFloat(random, -0.02f, 0.02f) + 1.0f) * pitch;
    const float bodyRollOff = reach * 1.25f;
    const std::int16_t sides[2] = {voice->left, voice->right};
    const Vector3* ears[2] = {&leftEar, &rightEar};
    for (int side = 0; side < 2; ++side) {
        if (sides[side] != -1) {
            request(sides[side], *ears[side], earVolume, bodyRollOff, bodySpeed, kAtEars, shotEvent);
        }
    }
    for (std::int16_t body : sides) {
        if (body != -1) {
            request(body, at, shooterVolume, bodyRollOff, bodySpeed, kOnShooter, shotEvent);
        }
    }

    // 0x5042AA: the echo tail at both ears, one side 1.18921 (0x85F0F8) higher at random; its level
    // is the event's level 20 dB down, attenuated over 3.5 times the reach, never above 0 dB.
    if (voice->tail == -1 || planeGun) {
        return shots;
    }
    const float tailFrequency = std::bit_cast<float>(voice->tailFrequencyBits);
    const float tailHigh = tailFrequency * std::bit_cast<float>(0x3F983809u);
    const bool leftHigh = AudioResolveProbability(random, 0.5f);
    const float tailReach = reach * 3.5f;
    const Vector3 heard = AudioEnvironment::GetPositionRelativeToCamera(listener, at);
    const float tailRange = std::sqrt(heard.x * heard.x + heard.y * heard.y + heard.z * heard.z) / tailReach;
    float tailVolume = eventVolume - 20.0f + AudioEnvironment::GetDistanceAttenuation(tailRange);
    if (!(tailVolume < 0.0f)) {
        tailVolume = 0.0f;
    }
    const std::int32_t tailEvent = event == audio_event::kWeaponFireMinigunAmmo ? 7 : 1; // MINIGUN_TAIL : TAIL
    request(voice->tail, leftEar, tailVolume, tailReach, leftHigh ? tailHigh : tailFrequency, kTailFlags, tailEvent);
    request(voice->tail, rightEar, tailVolume, tailReach, leftHigh ? tailFrequency : tailHigh, kTailFlags, tailEvent);
    return shots;
}

void AudioWeaponEntity::WeaponFire(std::int32_t weaponType, AudioPhysical* shooter, std::int32_t event) {
    // 0x504F80. The area-effect weapons go to AudioAreaWeapon.cpp; the minigun, chainsaw, camera
    // and goggles are not ported.
    if (shooter == nullptr || engine_ == nullptr) {
        return;
    }
    AreaCalls calls(*this, shooter);
    if (AudioAreaWeaponFire(area_, calls, weaponType, event, engine_->Clock().timeMs)) {
        return;
    }
    if (!AudioIsGunWeapon(weaponType)) {
        return;
    }
    // PlayGunSounds (0x503CE0): the weapon bank, then at most one shot every 25 ms (unsigned).
    if (!engine_->EnsureSoundBankIsLoaded(audio_bank::kWeapons, audio_slot::kWeaponGen, true)) {
        return;
    }
    const std::uint32_t now = engine_->Clock().timeMs;
    if (now < lastGunFireTimeMs_ + 25) {
        return;
    }
    lastGunFireTimeMs_ = now;
    AudioSoundManager& sm = engine_->Sounds();
    for (AudioPlayParams p : AudioPlanGunShot(weaponType, event, engine_->DefaultVolume(event), sm.Listener(),
                                              shooter->AudioPosition(), lastPlaneFrequencyIndex_, engine_->Random())) {
        p.entity = this;
        if ((p.flags & kSoundLifespanTiedToPhysical) != 0) {
            p.registerWith = shooter;
        }
        sm.PlaySound(p);
    }
}

AudioWeaponReloadPlan AudioPlanWeaponReload(std::int32_t weaponType, bool hasPed, std::int32_t event, bool bankLoaded,
                                            bool loadingTuneActive) {
    // 0x503690. The switch at 0x5036FB covers eWeaponType 22..34 (table 0x503838).
    AudioWeaponReloadPlan plan;
    if (!hasPed) {
        return plan;
    }
    if (!bankLoaded) {
        if (!loadingTuneActive) {
            plan.action = AudioWeaponReloadAction::LoadBank;
        }
        return plan;
    }
    const bool first = event == audio_event::kWeaponReloadA;
    std::int16_t sound;
    float offset = 0.f;
    switch (weaponType) {
    case 22: // pistol
    case 23: // silenced pistol
        sound = first ? 55 : 66;
        break;
    case 24: // desert eagle
        sound = first ? 55 : 51;
        break;
    case 25: // shotgun
    case 27: // combat shotgun
        sound = first ? 71 : 72;
        break;
    case 26: // sawn-off
        sound = first ? 69 : 70;
        break;
    case 28: // micro uzi
    case 29: // mp5
    case 32: // tec-9
        sound = first ? 84 : 85;
        break;
    case 30: // ak-47
    case 31: // m4
        sound = first ? 31 : 32;
        break;
    case 33: // country rifle: one sound, 6 dB down
        if (!first) {
            return plan;
        }
        sound = 32;
        offset = -6.f;
        break;
    case 34: // sniper rifle
        sound = first ? 55 : 32;
        break;
    default:
        return plan;
    }
    plan.action = AudioWeaponReloadAction::Play;
    plan.bankSlot = audio_slot::kWeaponGen;
    plan.soundId = sound;
    plan.volumeEvent = event;
    plan.volumeOffset = offset;
    plan.rollOff = 0.66f;
    plan.speed = 1.f;
    plan.doppler = 1.f;
    plan.frameDelay = 0;
    plan.flags = kSoundLifespanTiedToPhysical;
    plan.speedVariance = 0.f;
    plan.playTime = 0;
    return plan;
}

AudioWeaponReloadPlan AudioWeaponEntity::WeaponReload(std::int32_t weaponType, AudioPhysical* ped, std::int32_t event) {
    // 0x503690
    if (!engine_) {
        return {};
    }
    const bool bankLoaded = ped && engine_->Hardware().IsSoundBankLoaded(audio_bank::kWeapons, audio_slot::kWeaponGen);
    const AudioWeaponReloadPlan plan =
        AudioPlanWeaponReload(weaponType, ped != nullptr, event, bankLoaded, !bankLoaded && engine_->IsLoadingTuneActive());
    if (plan.action == AudioWeaponReloadAction::LoadBank) {
        engine_->Hardware().LoadSoundBank(audio_bank::kWeapons, audio_slot::kWeaponGen);
    } else if (plan.action == AudioWeaponReloadAction::Play) {
        AudioPlayParams p;
        p.bankSlot = plan.bankSlot;
        p.soundId = plan.soundId;
        p.entity = this;
        p.position = ped->AudioPosition();
        p.volume = engine_->DefaultVolume(plan.volumeEvent) + plan.volumeOffset;
        p.rollOff = plan.rollOff;
        p.speed = plan.speed;
        p.doppler = plan.doppler;
        p.frameDelay = plan.frameDelay;
        p.flags = plan.flags;
        p.speedVariance = plan.speedVariance;
        p.playTime = plan.playTime;
        p.registerWith = ped;
        engine_->Sounds().PlaySound(p);
    }
    return plan;
}

void AudioWeaponEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x504B70: the area-effect categories (2, 3, 4) and the idle gas loop, then the gun categories.
    AreaCalls calls(*this, sound.physical);
    if (AudioAreaWeaponUpdateParameters(area_, calls, reinterpret_cast<std::uintptr_t>(&sound), sound.event, position,
                                        sound.volume, sound.speed, engine_->Clock().timeMs)) {
        return;
    }
    if (position < 0) {
        return;
    }
    switch (sound.event) {
    case 1: // AE_WEAPON_SOUND_CAT_TAIL
        if (!canSeeOutside_) {
            sound.volume -= 1.f;
        }
        break;
    case 7: // AE_WEAPON_SOUND_CAT_MINIGUN_TAIL
        break;
    default:
        if (sound.volume > 0.0f) {
            sound.volume = std::max(0.0f, sound.volume - 2.5f);
        }
        break;
    }
}

}
