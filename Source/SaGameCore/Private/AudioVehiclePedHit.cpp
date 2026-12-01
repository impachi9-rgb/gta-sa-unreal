#include "AudioVehiclePedHit.h"

#include "AudioEngine.h"
#include "AudioVehicle.h"

#include <bit>

namespace sa {
namespace {

// eSoundBankSlot and eSoundBank of these events.
constexpr std::int16_t kSlotCollisions = 2, kSlotBulletHits = 3, kSlotVehicleGen = 19;
constexpr std::int16_t kBankBulletHits = 27, kBankCollisions = 39, kBankVehicleGen = 138;
// The volume offsets of a bike (sound type 1) and a BMX (2): 0x858B3C 3.0, 0x858B44 6.0; the
// knock-down's first sound 0x858CA0 2.0 below that.
constexpr float kBikeOffset = 3.0f, kBmxOffset = 6.0f, kFirstHitOffset = 2.0f;
// The constants written into the sound after CAESound::Initialise, as their bits.
constexpr std::uint32_t kRollOff = 0x3FC00000u;      // 1.5
constexpr std::uint32_t kVariance = 0x3D75C290u;     // 0.060000002
constexpr std::uint32_t kCrunchSpeed = 0x3F70A3D7u;  // 0.94
constexpr std::uint32_t kRecrunchSpeed = 0x3F4CCCCDu; // 0.8

AudioPlayParams CollisionSound(std::int16_t soundId, float volume, float speed, std::int16_t startPercent,
                               std::int32_t event) {
    AudioPlayParams p;
    p.bankSlot = kSlotCollisions;
    p.soundId = soundId;
    p.volume = volume;
    p.rollOff = std::bit_cast<float>(kRollOff);
    p.speed = speed;
    p.doppler = 1.0f;
    p.speedVariance = std::bit_cast<float>(kVariance);
    p.flags = kSoundStartPercentage; // the environment flags written over Initialise's 0
    p.playTime = startPercent;
    p.event = event;
    return p;
}

}

AudioEventPlan AudioPlanVehiclePedHitEvent(std::int32_t event, const AudioVehiclePedHitInputs& in) {
    // 0x4F6420
    AudioEventPlan plan;
    if (!in.loaded(kBankVehicleGen, kSlotVehicleGen) || !in.loaded(kBankCollisions, kSlotCollisions) ||
        !in.loaded(kBankBulletHits, kSlotBulletHits)) {
        return plan;
    }
    if (event < audio_event::kPedCrunch || event > audio_event::kPedBounce) {
        return plan;
    }
    // 0x4F68CA, 0x4F6B35, 0x4F69C6, 0x4F6C10: the row's signed byte through FILD, stored as a
    // float, then less the bike's or the BMX's offset (FSUB, stored again).
    float volume = in.eventVolume(event);
    if (in.soundType == 1) {
        volume = volume - kBikeOffset;
    } else if (in.soundType == 2) {
        volume = volume - kBmxOffset;
    }
    if (!in.loaded(kBankCollisions, kSlotCollisions)) {
        return plan;
    }
    const auto add = [&](const AudioPlayParams& p) {
        plan.sounds.push_back(p);
        in.request(p);
    };
    switch (event) {
    case audio_event::kPedCrunch: {
        const bool again = in.eventPlaying(audio_event::kPedCrunch);
        add(CollisionSound(0x1D, volume, std::bit_cast<float>(again ? kRecrunchSpeed : kCrunchSpeed),
                           again ? std::int16_t{40} : std::int16_t{0}, audio_event::kPedCrunch));
        break;
    }
    case audio_event::kPedDriveOver:
        // 0x4F6B8E: the sound carries AE_PED_KNOCK_DOWN, not its own event.
        add(CollisionSound(static_cast<std::int16_t>(in.random(0x2F, 0x31)), volume, 1.0f, 0,
                           audio_event::kPedKnockDown));
        break;
    case audio_event::kPedKnockDown:
    case audio_event::kPedBounce: {
        const bool knockDown = event == audio_event::kPedKnockDown;
        add(CollisionSound(knockDown ? std::int16_t{0x21} : std::int16_t{0x1F}, volume - kFirstHitOffset, 1.0f, 0,
                           event));
        add(CollisionSound(static_cast<std::int16_t>(in.random(0x14, 0x1C)), volume, 1.0f,
                           knockDown ? std::int16_t{0x37} : std::int16_t{0x19}, event));
        break;
    }
    default:
        break;
    }
    return plan;
}

AudioEventPlan AudioPlanPedCrunchEvent(float volume, float speed, const AudioVehiclePedHitInputs& in) {
    // 0x4E2CDA: FILD of the row's signed byte, FADD of the caller's volume, stored as a float.
    AudioEventPlan plan;
    const float total = in.eventVolume(audio_event::kPedCrunch) + volume;
    if (!in.loaded(kBankCollisions, kSlotCollisions) || in.eventPlaying(audio_event::kPedCrunch)) {
        return plan;
    }
    const auto sound = [&](std::int16_t soundId, std::int32_t event) {
        AudioPlayParams p = CollisionSound(soundId, total, speed, 0, event);
        p.flags = 0; // CAESound::Initialise's flags 0, not overwritten here (0x4E2D3E)
        plan.sounds.push_back(p);
        in.request(p);
    };
    sound(0x1D, audio_event::kPedCrunch);
    if (in.eventPlaying(audio_event::kPedKnockDown)) {
        return plan;
    }
    sound(static_cast<std::int16_t>(in.random(0x2F, 0x31)), audio_event::kPedKnockDown); // 0x4E2DC3
    return plan;
}

std::int32_t AudioVehiclePedHitEvent(AudioEngine& engine, AudioEntity& entity, std::int8_t soundType,
                                     const Vector3& position, std::int32_t event) {
    AudioVehiclePedHitInputs in;
    in.soundType = soundType;
    in.eventVolume = [&](std::int32_t row) { return engine.DefaultVolume(row); };
    in.loaded = [&](std::int16_t bank, std::int16_t slot) { return engine.Hardware().IsSoundBankLoaded(bank, slot); };
    in.eventPlaying = [&](std::int32_t e) { return engine.Sounds().AreSoundsOfThisEventPlayingForThisEntity(e, &entity) != 0; };
    in.random = [&](std::int32_t min, std::int32_t max) { return AudioRandomInt(engine.Random(), min, max); };
    in.request = [&](const AudioPlayParams& planned) {
        AudioPlayParams p = planned;
        p.entity = &entity;
        p.position = position;
        engine.Sounds().PlaySound(p);
    };
    return static_cast<std::int32_t>(AudioPlanVehiclePedHitEvent(event, in).sounds.size());
}

void AudioVehiclePedHitEntity::Initialise(AudioEngine& engine, std::int32_t modelId) {
    engine_ = &engine;
    soundType_ = GetVehicleAudioSettings(modelId).type;
}

void AudioVehiclePedHitEntity::Terminate() {
    if (engine_) {
        engine_->Sounds().CancelSoundsOwnedByAudioEntity(this, true);
        engine_ = nullptr;
    }
}

std::int32_t AudioVehiclePedHitEntity::AddAudioEvent(std::int32_t event, const Vector3& position) {
    if (!engine_ || event < audio_event::kPedCrunch || event > audio_event::kPedBounce) {
        return -1;
    }
    return AudioVehiclePedHitEvent(*engine_, *this, soundType_, position, event);
}

}
