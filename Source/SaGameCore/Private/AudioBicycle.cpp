#include "AudioBicycle.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float kPedalHard = 5.0f;                                 // 0x858C80
constexpr float kChainTimerStart = 6.0f;                           // 0x40C00000
constexpr float kChainTimerStep = std::bit_cast<float>(0x3F333333u); // 0x858CB0, 0.7
constexpr float kWheelsFactor = 0.25f;                             // 0x858C84
constexpr float kDecibels = 20.0f;                                 // 0x858BA4
constexpr float kRollVolumeOffset = -8.0f;                         // 0x8CBEBC
constexpr float kTickVolumeOffset = -15.0f;                        // 0x8CBEC0
constexpr float kWheelsPitch = 0.125f;                             // 0x858C48
constexpr float kRollPitchBase = std::bit_cast<float>(0x3F866666u); // 0x8CBD5C, 1.05
constexpr float kLeanPitch = std::bit_cast<float>(0x3E4CCCCDu);    // 0x8CBD60, 0.2
constexpr float kTickPitchBase = std::bit_cast<float>(0x3ECCCCCDu); // 0x8CBD64, 0.4
// The two statics a static initialiser computes (0x84D070, 0x84D090): 1.05 - 0.95 and 1.1 - 0.4.
const float kRollPitchRange = kRollPitchBase - std::bit_cast<float>(0x3F733333u);  // 0xB6BA6C
const float kTickPitchRange = std::bit_cast<float>(0x3F8CCCCDu) - kTickPitchBase;  // 0xB6BA70
constexpr float kLogFloor = std::bit_cast<float>(0x3727C5ACu);     // 0x858C14, 1e-5
constexpr float kLogOfFloor = -5.0f;                               // 0x858FC8

// The chain clangs (0x8CC1D8): sound and start percentage.
constexpr std::int16_t kChainClangs[4][2] = {{5, 38}, {7, 25}, {8, 25}, {9, 50}};
// GetBaseVolumeForBicycleTyre's points (0x8CC18C).
constexpr float kTyrePoints[5][2] = {{0.0f, 0.0f},
                                     {std::bit_cast<float>(0x3DCCCCCDu), std::bit_cast<float>(0x3E99999Au)},
                                     {std::bit_cast<float>(0x3E4CCCCDu), std::bit_cast<float>(0x3EE66666u)},
                                     {0.5f, std::bit_cast<float>(0x3F59999Au)},
                                     {std::bit_cast<float>(0x3F800347u), 1.0f}};

// CAEAudioUtility::AudioLog10 (0x4D9E50): the FYL2X result stays at the x87's precision.
double AudioLog10Ext(float value) {
    if (value < kLogFloor) {
        return kLogOfFloor;
    }
    return std::log10(static_cast<double>(value));
}

// Volume in dB: the log times 20 (rounded), then each addition rounded.
float Volume(float argument, float general, float offset) {
    const float db = static_cast<float>(AudioLog10Ext(argument) * static_cast<double>(kDecibels));
    const float v = db + general;
    return v + offset;
}

}

float AudioBicycleTyreVolume(float ratio) {
    // 0x4F60B0
    int i = 0;
    while (i < 5 && !(kTyrePoints[i][0] > ratio)) {
        ++i;
    }
    if (static_cast<double>(ratio) > 1.0 || i == 5) {
        return kTyrePoints[4][1];
    }
    if (ratio < 0.0f || i == 0) {
        return kTyrePoints[0][1];
    }
    const float t = (ratio - kTyrePoints[i - 1][0]) / (kTyrePoints[i][0] - kTyrePoints[i - 1][0]);
    return t * (kTyrePoints[i][1] - kTyrePoints[i - 1][1]) + kTyrePoints[i - 1][1];
}

std::vector<AudioBicycleSoundCall> AudioPlanBicycle(AudioBicycleShared& shared, const AudioBicycleInputs& in, bool player,
                                                    std::int16_t slot) {
    if (player) {
        // 0x500075: the cranks passing zero while pedalling hard start the chain timer.
        if (in.controlPedaling > kPedalHard && !(shared.prevCrankAngle * in.crankAngle >= 0.0f) &&
            shared.chainTimer == 0.0f) {
            shared.chainTimer = kChainTimerStart;
        }
        const float t = shared.chainTimer - kChainTimerStep;
        shared.chainTimer = t < 0.0f ? 0.0f : t;
    }
    // 0x5000EE: the speed over the transmission's top speed, its absolute value at most 1.
    const float r = in.speed / in.maxVelocity;
    float ratio;
    if (static_cast<double>(std::fabs(r)) >= 1.0) {
        ratio = 1.0f;
    } else {
        ratio = r < 0.0f ? -r : r;
    }
    if (!(ratio > 0.0f)) {
        ratio = 0.0f;
    }
    const float wheels = static_cast<float>(in.contactWheels);
    const float rollVolume = Volume(wheels * kWheelsFactor * ratio, in.generalVolume, kRollVolumeOffset);
    const float pitch = wheels * kRollPitchRange * kWheelsPitch + kRollPitchRange * ratio + kRollPitchBase;
    const double lean = std::fabs(std::sin(static_cast<double>(in.leanAngle)));
    const float leanFactor = static_cast<float>(lean * static_cast<double>(kLeanPitch)) + 1.0f;
    const float rollSpeed = leanFactor * pitch;
    const float tyre = in.freewheeling ? AudioBicycleTyreVolume(ratio) : 0.0f;
    const float tickVolume = Volume(tyre, in.generalVolume, kTickVolumeOffset);
    const float tickSpeed = kTickPitchRange * ratio + kTickPitchBase;
    std::vector<AudioBicycleSoundCall> calls;
    calls.push_back({1, slot, 0, rollVolume, rollSpeed});
    calls.push_back({2, slot, 1, tickVolume, tickSpeed});
    bool& wasFreewheeling = player ? shared.playerFreewheeling : shared.dummyFreewheeling;
    if (!in.freewheeling && wasFreewheeling) {
        // Pedalling again after freewheeling: the chain takes up.
        calls.push_back({3, slot, 1, rollVolume, 1.0f});
    }
    if (player) {
        shared.prevCrankAngle = in.crankAngle;
    }
    wasFreewheeling = in.freewheeling;
    return calls;
}

bool AudioBicycleBankReady(AudioBicycleBanks& banks, std::uint8_t& engineState, bool player, AudioBicycleSlots& slots) {
    if (player) {
        // 0x500040
        return slots.IsSoundBankLoaded(banks.dummyBank, banks.dummySlot);
    }
    // 0x4FFDC0, as ProcessDummyVehicleEngine asks for its slot.
    if (banks.dummySlot == -1) {
        banks.dummySlot = slots.RequestBankSlot(banks.dummyBank);
        if (banks.dummySlot == -1) {
            return false;
        }
    }
    if (slots.IsSoundBankLoaded(banks.dummyBank, banks.dummySlot)) {
        return true;
    }
    const auto index = static_cast<std::int16_t>(banks.dummySlot - 7);
    if (index >= 0 && index < 10 && slots.DummySlotBank(index) == banks.dummyBank) {
        return false; // still loading
    }
    banks.dummySlot = slots.RequestBankSlot(banks.dummyBank);
    engineState = 0;
    return false;
}

void AudioPlayBicycleSound(const AudioBicycleBanks& banks, AudioBicycleSink& sink, const AudioBicycleSoundCall& c) {
    // 0x4F9710. The general vehicle volume is not added here (the executable leaves it out).
    if (banks.dummySlot == -1) {
        return;
    }
    if (c.type == 1) {
        if (!sink.IsSoundBankLoaded(banks.dummyBank, banks.dummySlot)) {
            return;
        }
    } else if (c.type == 2) {
        if (!sink.IsSoundBankLoaded(banks.playerBank, 0x28)) { // SND_BANK_SLOT_PLAYER_ENGINE_P
            return;
        }
    } else if (c.type == 3) {
        if (!sink.IsSoundBankLoaded(0x27, 2)) { // the collision bank
            return;
        }
    }
    if (c.type == 3) {
        if (sink.HasEngineSound(3)) {
            return;
        }
        const std::int32_t pick = sink.RandomInt(0, 3);
        AudioPlayParams p;
        p.bankSlot = 2;
        p.soundId = kChainClangs[pick][0];
        p.volume = c.volume;
        p.rollOff = 1.0f;
        p.speed = c.speed;
        p.doppler = 1.0f;
        p.flags = kSoundRequestUpdates | kSoundStartPercentage; // 0x24
        p.playTime = kChainClangs[pick][1];
        sink.PlayEngineSound(3, p);
        return;
    }
    if (sink.HasEngineSound(c.type)) {
        sink.SetEngineSound(c.type, c.volume, c.speed);
        return;
    }
    if (c.type != 1 && c.type != 2) {
        return;
    }
    AudioPlayParams p;
    p.bankSlot = c.slot;
    p.soundId = c.sfx;
    p.volume = c.volume;
    p.rollOff = c.type == 1 ? 2.5f : 1.5f;
    p.speed = c.speed;
    p.doppler = 1.0f;
    p.flags = kSoundRequestUpdates;
    sink.PlayEngineSound(c.type, p);
}

}
