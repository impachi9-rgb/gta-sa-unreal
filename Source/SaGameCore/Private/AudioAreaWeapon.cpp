#include "AudioAreaWeapon.h"

namespace sa {

namespace {

constexpr std::int16_t kBankWeapons = 0x8F, kSlotWeaponGen = 5;
constexpr std::int16_t kBankFlameLoop = 0x8A, kSlotFlameLoop = 0x13;
constexpr std::uint16_t kTiedWithUpdates = 0x84; // SOUND_LIFESPAN_TIED_TO_PHYSICAL | SOUND_REQUEST_UPDATES
constexpr std::int32_t kEventFlameIdle = 0x9E, kEventWeaponFire = 0x91;
constexpr std::uint32_t kLoopTimeoutMs = 300;

// The bank check both play functions open with (0x504470, 0x504610): true when the bank is loaded;
// otherwise loads it unless the loading tune plays.
bool WeaponBankReady(AudioAreaWeaponCalls& calls) {
    if (calls.IsSoundBankLoaded(kBankWeapons, kSlotWeaponGen)) {
        return true;
    }
    if (!calls.IsLoadingTuneActive()) {
        calls.LoadSoundBank(kBankWeapons, kSlotWeaponGen);
    }
    return false;
}

}

bool AudioAreaWeaponFire(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls, std::int32_t weaponType,
                         std::int32_t event, std::uint32_t nowMs) {
    // 0x504F80, cases 0x25, 0x29 and 0x2A: the sounds start only when the loop is not playing (its
    // time is 0); every shot renews the time UpdateParameters checks.
    switch (weaponType) {
    case 37: // flamethrower
        if (state.flameThrowerLastPlayedTimeMs == 0) {
            AudioFlameThrowerSounds(calls, 0x53, 0x1A, event, -14.f, 1.f);
        }
        state.flameThrowerLastPlayedTimeMs = nowMs;
        return true;
    case 41: // spraycan
        if (state.spraycanLastPlayedTimeMs == 0) {
            AudioWeaponLoopSound(calls, 0x1C, event, -20.f, 1.f, 3);
        }
        state.spraycanLastPlayedTimeMs = nowMs;
        return true;
    case 42: // extinguisher
        if (state.extinguisherLastPlayedTimeMs == 0) {
            AudioWeaponLoopSound(calls, 9, event, -20.f, 0.7937f, 4);
        }
        state.extinguisherLastPlayedTimeMs = nowMs;
        return true;
    default:
        return false;
    }
}

void AudioFlameThrowerSounds(AudioAreaWeaponCalls& calls, std::int16_t startSound, std::int16_t loopSound,
                             std::int32_t event, float volumeOffset, float speed) {
    // 0x504470
    if (!WeaponBankReady(calls)) {
        return;
    }
    const float volume = calls.DefaultVolume(event) + volumeOffset;
    if (startSound != -1) {
        // The ignition in the weapon bank; Initialise leaves m_nEvent at -1.
        AudioAreaWeaponSound s;
        s.bankSlot = kSlotWeaponGen;
        s.soundId = startSound;
        s.volume = volume - 6.f;
        s.rollOff = 0.66f;
        s.speed = speed;
        s.doppler = 1.f;
        s.frameDelay = 0;
        s.flags = kTiedWithUpdates;
        s.speedVariance = 0.02f;
        s.playTime = 0;
        calls.RequestSound(s);
    }
    // The burning loop lives in its own bank and slot, loaded on demand.
    if (!calls.IsSoundBankLoaded(kBankFlameLoop, kSlotFlameLoop)) {
        calls.LoadSoundBank(kBankFlameLoop, kSlotFlameLoop);
        return;
    }
    if (loopSound != -1) {
        AudioAreaWeaponSound s;
        s.bankSlot = kSlotFlameLoop;
        s.soundId = loopSound;
        s.volume = volume - 20.f;
        s.rollOff = 2.f;
        s.speed = speed * 0.7937f;
        s.doppler = 1.f;
        s.frameDelay = 0;
        s.flags = kTiedWithUpdates;
        s.speedVariance = 0.f;
        s.playTime = 0;
        s.event = 2;
        calls.RequestSound(s);
    }
}

void AudioWeaponLoopSound(AudioAreaWeaponCalls& calls, std::int16_t sound, std::int32_t event, float volumeOffset,
                          float speed, std::int32_t category) {
    // 0x504610
    if (!WeaponBankReady(calls)) {
        return;
    }
    AudioAreaWeaponSound s;
    s.bankSlot = kSlotWeaponGen;
    s.soundId = sound;
    s.volume = calls.DefaultVolume(event) + volumeOffset;
    s.rollOff = 1.f;
    s.speed = speed;
    s.doppler = 1.f;
    s.frameDelay = 0;
    s.flags = 0xA4; // SOUND_LIFESPAN_TIED_TO_PHYSICAL | SOUND_START_PERCENTAGE | SOUND_REQUEST_UPDATES
    s.speedVariance = 0.f;
    s.playTime = 0;
    s.event = category;
    calls.RequestSound(s);
}

void AudioPlayFlameThrowerIdleGasLoop(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls) {
    // 0x503870: no bank check; the handle RequestNewSound returns is kept (+0x9C).
    if (state.flameThrowerIdleGasLoop != 0) {
        return;
    }
    AudioAreaWeaponSound s;
    s.bankSlot = kSlotWeaponGen;
    s.soundId = 10;
    s.volume = calls.DefaultVolume(kEventFlameIdle);
    s.rollOff = 0.66f;
    s.speed = 1.f;
    s.doppler = 1.f;
    s.frameDelay = 0;
    s.flags = kTiedWithUpdates;
    s.speedVariance = 0.f;
    s.playTime = 0;
    state.flameThrowerIdleGasLoop = calls.RequestSound(s);
}

void AudioStopFlameThrowerIdleGasLoop(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls) {
    // 0x5034E0
    if (state.flameThrowerIdleGasLoop != 0) {
        calls.StopSoundAndForget(state.flameThrowerIdleGasLoop);
        state.flameThrowerIdleGasLoop = 0;
    }
}

void AudioPedWeaponService(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls,
                           const AudioPedWeaponServiceInputs& in) {
    // 0x4E6AE0
    if (in.hasPed && !in.inVehicle && !in.swimming && in.activeWeaponType == 37) {
        AudioPlayFlameThrowerIdleGasLoop(state, calls);
        return;
    }
    AudioStopFlameThrowerIdleGasLoop(state, calls);
}

bool AudioAreaWeaponUpdateParameters(AudioAreaWeaponState& state, AudioAreaWeaponCalls& calls, std::uintptr_t sound,
                                     std::int32_t category, std::int16_t position, float& volume, float& speed,
                                     std::uint32_t nowMs) {
    // 0x504B70
    if (position < 0) {
        if (position == -1 && sound == state.flameThrowerIdleGasLoop) {
            state.flameThrowerIdleGasLoop = 0;
            return true;
        }
        return false;
    }
    switch (category) {
    case 2: { // the flamethrower loop fades in to the shot's volume less 14 dB
        if (state.flameThrowerLastPlayedTimeMs + kLoopTimeoutMs < nowMs) {
            calls.StopSoundAndForget(sound);
            state.flameThrowerLastPlayedTimeMs = 0;
            return true;
        }
        const float target = calls.DefaultVolume(kEventWeaponFire) - 14.f;
        if (volume < target) {
            const float raised = volume + 2.f;
            volume = raised < target ? raised : target;
        }
        return true;
    }
    case 3: // spraycan
        if (state.spraycanLastPlayedTimeMs + kLoopTimeoutMs < nowMs) {
            calls.StopSoundAndForget(sound);
            state.spraycanLastPlayedTimeMs = 0;
        }
        return true;
    case 4: // extinguisher: the pitch rises to 0.85
        if (state.extinguisherLastPlayedTimeMs + kLoopTimeoutMs < nowMs) {
            calls.StopSoundAndForget(sound);
            state.extinguisherLastPlayedTimeMs = 0;
            return true;
        }
        if (speed < 0.85f) {
            const float raised = speed + 0.01f;
            speed = raised < 0.85f ? raised : 0.85f;
        }
        return true;
    default:
        return false;
    }
}

}
