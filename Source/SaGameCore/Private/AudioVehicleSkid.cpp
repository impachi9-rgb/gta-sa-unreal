#include "AudioVehicleSkid.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float kRevsUp = std::bit_cast<float>(0x3DB851ECu);   // 0x8CBC24, 0.09
constexpr float kRevsDown = std::bit_cast<float>(0x3D8F5C29u); // 0x8CBC28, 0.07

// ProcessEngineDamage's health steps (0x859F80, 0x862D28, 0x862D24, 0x862D20).
constexpr float kHealthBurning = 250.f, kHealthFire = 390.f, kHealthSmoke = 460.f, kHealthSplutter = 650.f;
// The engine sound's speed and volume ranges (0x8CC000, 0x8CC004; 0x8CBFF8, 0x8CBFFC) and the
// fire's (0x8CC014, 0x8CC018; 0x8CC00C, 0x8CC010). The static initialisers 0x84D230..0x84D29C
// store max - min in 0xB6BAA0..0xB6BAAC.
constexpr float kEngineSpeedMin = std::bit_cast<float>(0x3F666666u); // 0.9
constexpr float kEngineSpeedMax = std::bit_cast<float>(0x3F8CCCCDu); // 1.1
constexpr float kEngineVolumeMin = -24.f, kEngineVolumeMax = -21.f;
constexpr float kFireSpeedMin = std::bit_cast<float>(0x3F666666u);   // 0.9
constexpr float kFireSpeedMax = std::bit_cast<float>(0x3F99999Au);   // 1.2
constexpr float kFireVolumeMin = -24.f, kFireVolumeMax = -18.f;
constexpr float kDrowningVolume = 6.f;                               // 0x8CBC44
constexpr float kDrowningSpeed = std::bit_cast<float>(0x3F333333u);  // 0x8CBC48, 0.7

// The wheel skid values (0x858EE8, 0x85F0A8, 0x858F34, 0x8CBD84..0x8CBD8C, 0x858CEC, 0x858C80,
// 0x858CC4); the flags 0x8CBD80 and 0x8CBD81 that enable them are set in the image.
constexpr float kSpinThreshold = std::bit_cast<float>(0x3ECCCCCDu);  // 0.4
constexpr float kSpinScale = std::bit_cast<float>(0x3FD55555u);      // 1/0.6
constexpr float kSkidScale = 0.75f;
constexpr float kSpinFactor = 1.f, kSkidFactor = 1.f;
constexpr float kFixedFactor = std::bit_cast<float>(0x3F99999Au);    // 1.2
constexpr float kFixedThreshold = std::bit_cast<float>(0x3D23D70Au); // 0.04
constexpr float kFixedScale = 5.f;
constexpr float kBicycleSkid = std::bit_cast<float>(0x3E4CCCCDu);    // 0.2
constexpr float kLogFloor = std::bit_cast<float>(0x3727C5ACu);       // 0x858C14, 1e-5
constexpr float kSkidBaseVolume = 0.f; // 0xB6B9E0: read only, never written (zero-initialised)
constexpr float kSilence = -100.f;     // 0x859014

float FixedWheel(float speed) {
    // State 3 (a locked wheel): |speed| * 5 above 0.04, at most 1.
    float v = 0.f;
    if (kFixedThreshold < std::fabs(speed)) {
        v = std::fabs(speed) * kFixedScale;
        if (1.f < v) {
            v = 1.f;
        }
    }
    return v * kFixedFactor;
}

float SkiddingWheel(float speed) {
    float v = std::fabs(speed);
    if (1.f < v) {
        v = 1.f;
    }
    return v * kSkidScale * kSkidFactor;
}

}

float AudioUpdateGasPedalRevs(float revs, float gasPedal) {
    const float gas = std::fabs(gasPedal);
    if (gas <= revs) {
        const float down = revs - kRevsDown;
        return down <= gas ? gas : down;
    }
    const float up = kRevsUp + revs;
    return gas <= up ? gas : up;
}

AudioEngineDamagePlan AudioPlanEngineDamage(const AudioEngineDamageInputs& in) {
    // 0x4FAE2B: below 390 both loops, below 650 the engine's alone.
    bool engine = false, fire = false;
    if (in.health < kHealthBurning || in.health < kHealthFire) {
        engine = fire = true;
    } else {
        engine = in.health < kHealthSmoke || in.health < kHealthSplutter;
    }
    if (in.drowning) {
        engine = false;
        fire = true;
    }
    if (in.soundType != 0) {
        fire = false;
    }
    float ratio = 0.f;
    if (in.hasTransmission) {
        ratio = std::fabs(in.speed / in.maxVelocity);
        if (ratio <= 1.f && ratio < 0.f) {
            ratio = 0.f;
        } else if (1.f < ratio) {
            ratio = 1.f;
        }
    }
    AudioEngineDamagePlan plan;
    if (in.soundsStopped) {
        fire = false;
    } else if (engine) {
        plan.engine.play = true;
        plan.engine.speed = (kEngineSpeedMax - kEngineSpeedMin) * ratio + kEngineSpeedMin;
        plan.engine.volume = (kEngineVolumeMax - kEngineVolumeMin) * ratio + kEngineVolumeMin;
    }
    if (fire && in.engineOn) {
        float volume = (kFireVolumeMax - kFireVolumeMin) * ratio + kFireVolumeMin;
        float speed = (kFireSpeedMax - kFireSpeedMin) * ratio + kFireSpeedMin;
        if (in.drowning) {
            volume = volume - kDrowningVolume;
            speed = kDrowningSpeed * speed;
        }
        plan.fire = {true, speed, volume};
    }
    return plan;
}

float AudioDriveWheelSkidValue(std::uint32_t wheelState, float gasRevs, float speed) {
    switch (wheelState) {
    case 1: {
        float v = 0.f;
        if (kSpinThreshold < gasRevs) {
            v = (gasRevs - kSpinThreshold) * kSpinScale * kSkidScale;
        }
        return v * kSpinFactor;
    }
    case 2:
        return SkiddingWheel(speed);
    case 3:
        return FixedWheel(speed);
    default:
        return 0.f;
    }
}

float AudioNonDriveWheelSkidValue(std::uint32_t wheelState, float speed, std::int8_t soundType) {
    if (wheelState == 2) {
        float v = SkiddingWheel(speed);
        if (soundType == 2) {
            v = v * kBicycleSkid;
        }
        return v;
    }
    if (wheelState == 3) {
        return FixedWheel(speed);
    }
    return 0.f;
}

AudioSkidPlan AudioPlanVehicleSkid(const AudioSkidInputs& in) {
    AudioSkidPlan plan;
    std::uint8_t wheels;
    bool rearSkidFree = true;
    if (in.vehicleType == 0) {
        wheels = 4;
        rearSkidFree = in.wheelStates[1] != 2 && in.wheelStates[3] != 2;
    } else if (in.vehicleType == 9) {
        wheels = 2;
        rearSkidFree = in.wheelStates[1] != 2;
    } else {
        return plan; // 0x4F8F7B: returns before PlaySkidSound
    }
    plan.touched = true;
    float skid = 0.f;
    float volumeOffset = 0.f;
    std::int16_t sound = -1;
    float speed = 1.f;
    if (in.contactWheels != 0 && in.timeStepNonZero) {
        float value = 0.f; // a drive type other than 4, F or R adds the last value again
        for (std::uint8_t i = 0; i < wheels; ++i) {
            const std::uint32_t state = in.wheelStates[i];
            const bool front = i == 0 || i == 2;
            // 0x4F8FF0: a skidding front wheel counts only while a rear wheel skids.
            if (state == 0 || !(in.wheelCounts[i] > 0.f) || (rearSkidFree && front && state == 2)) {
                continue;
            }
            if (in.driveType == '4' || (in.driveType == 'F' && front) || (in.driveType == 'R' && !front)) {
                value = AudioDriveWheelSkidValue(state, in.gasRevs, in.speed);
            } else if (in.driveType == 'F' || in.driveType == 'R') {
                value = AudioNonDriveWheelSkidValue(state, in.speed, in.soundType);
            }
            skid = skid + value;
        }
        if (0.f < skid) {
            const float nine = std::bit_cast<float>(0x3F666666u);     // 0.9
            const float fifth = std::bit_cast<float>(0x3E4CCCCDu);    // 0.2
            if (in.soundType == 2) {
                sound = 0;
                volumeOffset = -12.f;                                 // 0x8CBCF8
                speed = 0.25f * skid + nine;                          // 0x8CBCF0, 0x8CBCEC
            } else {
                if (in.grass || in.longGrass) {
                    sound = 6;
                    volumeOffset = -12.f;
                    speed = fifth * skid + nine;                      // 0x8CBCE0, 0x8CBCDC
                } else if (in.gravel || in.sand || in.water) {
                    sound = 8;
                    volumeOffset = -9.f;
                    speed = fifth * skid + nine;                      // 0x8CBCD8, 0x8CBCD4
                } else {
                    sound = 0x18;
                    speed = 0.125f * skid + std::bit_cast<float>(0x3F4CCCCDu); // 0x8CBCE8, 0x8CBCE4
                    if (in.soundType == 1) {
                        speed = speed * std::bit_cast<float>(0x3F99999Au);     // 0x858F08, 1.2
                    }
                }
                if (in.soundType == 5 || in.soundType == 4) {
                    volumeOffset = 12.f + volumeOffset;               // 0x8CBCF4
                }
            }
        }
    }
    const float perWheel = skid / static_cast<float>(wheels);
    if (kLogFloor < perWheel) {
        // AudioLog10 (FYL2X, extended), then the multiply and the additions rounded at PC=24.
        const float db = static_cast<float>(std::log10(static_cast<double>(perWheel)) * 20.0);
        const float volume = kSkidBaseVolume + volumeOffset + db;
        if (kSilence <= volume) {
            plan.sound = sound;
            plan.speed = speed;
            plan.volume = volume;
            return plan;
        }
    }
    plan.sound = -1;
    plan.speed = speed;
    plan.volume = kSilence;
    return plan;
}

}
