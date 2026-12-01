#include "AudioJackExplosion.h"

#include "AudioEngine.h"

#include <array>
#include <bit>
#include <cmath>

namespace sa {
namespace {

// The bank slots and banks these functions name (eSoundBankSlot, eSoundBank).
constexpr std::int16_t kSlotBulletHits = 3, kSlotExplosions = 4, kSlotWeaponGen = 5, kSlotVehicleGen = 19,
                       kSlotCollisions = 2, kSlotFootstepsGeneric = 41;
constexpr std::int16_t kBankFeetGeneric = 0, kBankBulletHits = 27, kBankCollisions = 39, kBankExplosions = 52,
                       kBankVehicleGen = 138, kBankWeapons = 143;

// The client variable of a delayed sound: the time as an unsigned 32-bit number (FILD, plus 2^32
// when negative, 0x4E250E) stored as a float.
float DelayedStart(std::uint32_t timeMs, std::int32_t delay) {
    return static_cast<float>(timeMs + static_cast<std::uint32_t>(delay));
}

}

std::int32_t CarSlowBeDraggedOutAudioEvent(std::uint8_t animGroup, std::int32_t door) {
    // 0x648A4C: these groups take CTaskSimpleCarSlowBeDraggedOut's other form (0x2C0), no event.
    if (animGroup == 15 || animGroup == 24 || (door == 8 && animGroup == 16)) {
        return 0;
    }
    if (animGroup > 0x1C) {
        return 0;
    }
    // The case of each group (0x648B54) and its event (0x648B44).
    static constexpr std::array<std::uint8_t, 29> kCase{0, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 0, 0,
                                                        3, 3, 2, 0, 0, 3, 3, 0, 0, 3, 3, 3, 3, 0};
    switch (kCase[animGroup]) {
    case 0:
        return door == 10 ? audio_event::kPedJackedCarPunch : door == 8 ? audio_event::kPedJackedCarHeadBang : 0;
    case 1:
        return audio_event::kPedJackedCarKick;
    case 2:
        return audio_event::kPedJackedDozer;
    default:
        return 0;
    }
}

AudioEventPlan AudioPlanPedJacked(std::int32_t event, float eventVolume, std::uint32_t timeMs, bool loadingTuneActive,
                                  const AudioBankLoadedQuery& loaded,
                                  const std::function<std::int32_t(std::int32_t, std::int32_t)>& random) {
    // 0x4E2350
    AudioEventPlan plan;
    if (!loaded(kBankWeapons, kSlotWeaponGen)) {
        if (!loadingTuneActive) {
            plan.loads.push_back({kBankWeapons, kSlotWeaponGen});
        }
        return plan;
    }
    const auto sound = [&](std::int16_t slot, std::int32_t id, float clientVariable) {
        AudioPlayParams p;
        p.bankSlot = slot;
        p.soundId = static_cast<std::int16_t>(id);
        p.volume = eventVolume;
        p.rollOff = 2.0f;
        p.speed = 0.0f; // silent until UpdateParameters sees the start time
        p.doppler = 1.0f;
        p.flags = kSoundRequestUpdates | kSoundLifespanTiedToPhysical; // 0x84
        p.event = event;
        p.clientVariable = clientVariable;
        plan.sounds.push_back(p);
    };
    // The cases at 0x4E2680: the first sound (punch or head bang), the hit, and when each starts.
    std::int32_t first = -1;
    std::int32_t hit = -1;
    std::int32_t hitDelay = 0;
    std::int32_t fallDelay = 0;
    bool hasHit = true;
    switch (event) {
    case audio_event::kPedJackedCarPunch:
        first = 0x3A;
        hit = random(40, 43);
        hitDelay = 500;
        fallDelay = 2133;
        break;
    case audio_event::kPedJackedCarHeadBang:
        first = 0x32;
        hit = random(36, 39);
        hitDelay = 933;
        fallDelay = 2633;
        break;
    case audio_event::kPedJackedCarKick:
        hit = random(40, 43);
        hitDelay = 900;
        fallDelay = 2800;
        break;
    case audio_event::kPedJackedBike:
        first = 0x3A;
        hit = random(40, 43);
        hitDelay = 33;
        fallDelay = 366;
        break;
    case audio_event::kPedJackedDozer:
        hit = random(36, 39);
        hitDelay = 266;
        fallDelay = 833;
        break;
    default:
        // Not reached from AddAudioEvent; the exe falls through to the fall sound at the time now.
        hasHit = false;
        break;
    }
    if (hasHit) {
        const float start = DelayedStart(timeMs, hitDelay);
        if (first >= 0) {
            sound(kSlotWeaponGen, first, start);
        }
        if (static_cast<std::int16_t>(hit) >= 0) {
            sound(kSlotWeaponGen, hit, start);
        }
    }
    if (!loaded(kBankFeetGeneric, kSlotFootstepsGeneric)) {
        plan.loads.push_back({kBankFeetGeneric, kSlotFootstepsGeneric});
        return plan;
    }
    sound(kSlotFootstepsGeneric, 0, DelayedStart(timeMs, fallDelay));
    return plan;
}

bool AudioPedDelayedSoundStarts(AudioSound& sound, std::int16_t position, std::uint32_t timeMs) {
    // 0x4E1248: only sounds still playing; 0x4E1271: events 0x3C..0x49, the start time through
    // _ftol (truncation, its low 32 bits) compared unsigned.
    if (position < 0 || sound.event < 0x3C || sound.event > audio_event::kPedJackedDozer) {
        return false;
    }
    const auto start = static_cast<std::uint32_t>(static_cast<std::int64_t>(sound.clientVariable));
    if (timeMs < start) {
        return false;
    }
    sound.speed = 1.0f;
    return true;
}

std::int32_t CarOpenDoorAudioEvent(std::int32_t door, bool wasClosed, bool closedAfter, float ratio, bool playSound) {
    // 0x6A6B6F: a closed door that moved opens; 0x6A6C3A: an open one given ratio 0 closes.
    if (wasClosed) {
        return !closedAfter && playSound ? audio_event::kCarBonnetOpen + door : 0;
    }
    return ratio == 0.0f && playSound ? audio_event::kCarBonnetClose + door : 0;
}

AudioEventPlan AudioPlanVehicleDoorEvent(std::int32_t event, std::int8_t doorType,
                                         const std::function<float(std::int32_t)>& eventVolume,
                                         const AudioBankLoadedQuery& loaded) {
    // 0x4F6420
    AudioEventPlan plan;
    if (!loaded(kBankVehicleGen, kSlotVehicleGen) || !loaded(kBankCollisions, kSlotCollisions) ||
        !loaded(kBankBulletHits, kSlotBulletHits)) {
        return plan;
    }
    const bool opening = event >= audio_event::kCarBonnetOpen && event < audio_event::kCarBonnetClose;
    const bool closing = event >= audio_event::kCarBonnetClose && event < audio_event::kCarBonnetClose + 6;
    if (!opening && !closing) {
        return plan;
    }
    // The door types at 0x4F754C (opening) and 0x4F7560 (closing); other types as type 2.
    static constexpr std::array<std::int16_t, 5> kOpen{0x27, 0x29, 0x28, 0x2B, 0x2A};
    static constexpr std::array<std::int16_t, 5> kClose{0x20, 0x22, 0x21, 0x24, 0x23};
    const bool known = doorType >= 0 && doorType <= 4;
    AudioPlayParams p;
    p.bankSlot = kSlotVehicleGen;
    p.soundId = opening ? (known ? kOpen[static_cast<std::size_t>(doorType)] : std::int16_t{0x28})
                        : (known ? kClose[static_cast<std::size_t>(doorType)] : std::int16_t{0x21});
    p.volume = eventVolume(opening ? audio_event::kCarBonnetOpen : audio_event::kCarBonnetClose);
    p.rollOff = 1.0f;
    p.speed = 1.0f;
    p.doppler = 1.0f;
    p.speedVariance = 0.02f; // written after Initialise (0x4F653F)
    plan.sounds.push_back(p);
    return plan;
}

AudioEventPlan AudioPlanExplosion(std::int32_t event, const Vector3& position, float volume, std::int8_t& speedIndex,
                                  const AudioExplosionInputs& in, const AudioBankLoadedQuery& loaded) {
    // 0x4DCBE0
    AudioEventPlan plan;
    if (event != audio_event::kExplosion) {
        return plan;
    }
    if (!loaded(kBankExplosions, kSlotExplosions)) {
        plan.loads.push_back({kBankExplosions, kSlotExplosions});
        return plan;
    }
    // The pitches at 0x8AE58C: 1.12, 1.0, 0.88.
    static constexpr std::array<std::uint32_t, 3> kSpeeds{0x3F8F5C29u, 0x3F800000u, 0x3F6147AEu};
    const float base = in.eventVolume + volume;
    speedIndex = static_cast<std::int8_t>((static_cast<std::int32_t>(speedIndex) + 1) % 3);
    const float speed = std::bit_cast<float>(kSpeeds[static_cast<std::size_t>(speedIndex)]);
    const auto add = [&](std::int16_t id, const Vector3& at, float vol, float rollOff, float frequency,
                         std::uint16_t flags, float variance) {
        AudioPlayParams p;
        p.bankSlot = kSlotExplosions;
        p.soundId = id;
        p.position = at;
        p.volume = vol;
        p.rollOff = rollOff;
        p.speed = frequency;
        p.doppler = 1.0f;
        p.flags = flags;
        p.speedVariance = variance;
        plan.sounds.push_back(p);
        if (in.request) {
            in.request(p);
        }
    };
    const float variance = std::bit_cast<float>(0x3D75C28Fu); // 0.06
    add(4, position, base, 2.0f, speed, kSoundRequestUpdates, variance);
    add(3, position, base, 4.0f, speed, kSoundRequestUpdates, variance);
    add(2, position, base, 7.5f, speed, kSoundRequestUpdates, variance);
    // 0x4DCDA5: the distance in twelfths (0x85F0FC), z^2 + y^2 first.
    const Vector3& r = in.relativeToCamera;
    const float distance = std::sqrt(r.z * r.z + r.y * r.y + r.x * r.x) * std::bit_cast<float>(0x3DAAAAABu);
    const float attenuated = in.distanceAttenuation(distance) + base;
    const bool higher = in.resolveProbability(0.5f);
    const float raised = speed * std::bit_cast<float>(0x3F983809u); // 2^(1/4) (0x85F0F8)
    const float front = attenuated - 3.0f;
    const auto flags = static_cast<std::uint16_t>(kSoundFrontEnd | kSoundRequestUpdates | kSoundRolledOff |
                                                  kSoundForcedFront); // 0x1405
    add(1, {-1.0f, 0.0f, 0.0f}, front, 12.0f, higher ? raised : speed, flags, 0.0f);
    add(1, {1.0f, 0.0f, 0.0f}, front, 12.0f, higher ? speed : raised, flags, 0.0f);
    return plan;
}

void AudioExplosionUpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4DCB90
    if (position <= 0 || !(sound.volume > 0.0f)) {
        return;
    }
    const float lowered = sound.volume - 1.0f;
    sound.volume = lowered > 0.0f ? lowered : 0.0f;
}

void AudioExplosionEntity::StaticInitialise(AudioHardware& hardware) {
    // 0x5B9A60
    hardware.LoadSoundBank(kBankExplosions, kSlotExplosions);
}

AudioEventPlan AudioExplosionEntity::AddAudioEvent(std::int32_t event, const Vector3& position, float volume) {
    if (!engine_) {
        return {};
    }
    AudioEngine& engine = *engine_;
    AudioExplosionInputs in;
    in.eventVolume = engine.DefaultVolume(audio_event::kExplosion);
    in.relativeToCamera = AudioEnvironment::GetPositionRelativeToCamera(engine.Sounds().Listener(), position);
    in.distanceAttenuation = [](float distance) { return AudioEnvironment::GetDistanceAttenuation(distance); };
    in.resolveProbability = [&](float p) { return AudioResolveProbability(engine.Random(), p); };
    in.request = [&](const AudioPlayParams& p) {
        AudioPlayParams sound = p;
        sound.entity = this;
        engine.Sounds().PlaySound(sound);
    };
    const auto loaded = [&](std::int16_t bank, std::int16_t slot) { return engine.Hardware().IsSoundBankLoaded(bank, slot); };
    AudioEventPlan plan = AudioPlanExplosion(event, position, volume, speedIndex_, in, loaded);
    for (const AudioBankLoad& load : plan.loads) {
        engine.Hardware().LoadSoundBank(load.bank, load.slot);
    }
    return plan;
}

}
