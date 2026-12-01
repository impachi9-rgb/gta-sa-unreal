// The sound manager of gta_sa.exe 1.0 US, written from the executable's instructions:
// CAEAudioEnvironment (0x4D7E40..0x4D8340), the CAEAudioUtility helpers the sounds use
// (0x4D9C10..0x4D9E70), CAESound (0x4EF1A0..0x4EFFFF) and CAESoundManager (0x4EF4D0..0x4F0B0E,
// 0x5B9690). The x87 runs with RenderWare's control word (24-bit mantissa), so every x87 result
// below is a float operation; where the executable sums three products, the order of the sum is
// the order of its FADDs.
#include "AudioSoundManager.h"

#include "ExeTablesInternal.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace sa {
namespace {

// gSoundDistAttenuationTable (0x8AC270): decibels for every 0.1 m below 128 m, copied from the
// player's executable by exe_tables::LoadAudioAttenuation.
constexpr std::size_t kDistanceSteps = 1280;
std::array<float, kDistanceSteps> gDistanceDecibels{};

constexpr float kSilentDb = -100.0f;     // 0x859014
constexpr float kSpeedOfSound = 340.0f;  // 0x85F074
constexpr float kDopplerLimit = 35.0f;   // 0x85F070 and -35 at 0x85F06C
constexpr float kMikeFront = 0.707f;     // 0x8AC258
constexpr float kMikeBack = -0.707f;     // 0x8AC25C
constexpr float kMikeBehindDb = -6.0f;   // 0x8AC260
constexpr float kEarBehindCamera = 2.0f; // 0x8AC26C
constexpr float kEarPullLimit = 0.5f;    // 0x8AC264
constexpr float kEarPullStart = 0.5f;    // 0x8AC268
constexpr float kSlowMotionPitch = 0.5f; // 0x8CBA6C

// _ftol (0x821B40): truncation toward zero into 64 bits, of which the callers keep the low
// word; a NaN or a value outside 64 bits gives FISTP's indefinite integer, whose low word is 0.
std::int32_t Ftol(float value) {
    if (!(std::fabs(value) < 9.2233720368547758e18f)) {
        return 0;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(value))));
}

// The distance from the camera as SetPosition (0x4EF8C4) and CalculateVolume (0x4EFA3E) sum it:
// z first, then y, then x.
float SumZyx(float x, float y, float z) { return z * z + y * y + x * x; }

}

float AudioEnvironment::GetDopplerRelativeFrequency(float prevDist, float curDist, std::uint32_t prevTime,
                                                    std::uint32_t curTime, float dopplerScale, bool justSwitched) {
    // 0x4D7E40. The approach is stored as a float before anything else (0x4D7E4D).
    const float approach = curDist - prevDist;
    if (justSwitched || dopplerScale == 0.0f || approach == 0.0f || !(prevTime < curTime)) {
        return 1.0f;
    }
    // 0x4D7E88: FILD of the elapsed time as a signed int, plus 2^32 when that is negative. The
    // division is one x87 rounding of exact operands, which a double quotient rounded to float
    // reproduces for any elapsed time below 2^24 ms.
    const auto elapsedSigned = static_cast<std::int32_t>(curTime - prevTime);
    const double elapsed = elapsedSigned >= 0 ? static_cast<double>(elapsedSigned)
                                              : static_cast<double>(static_cast<float>(elapsedSigned + 4294967296.0));
    const float scaled = approach * 1000.0f;
    float speed = static_cast<float>(static_cast<double>(scaled) / elapsed) * dopplerScale;
    // 0x4D7EB0: a NaN passes as "slower than sound" and comes out as NaN.
    if (std::fabs(speed) >= kSpeedOfSound) {
        return 1.0f;
    }
    if (speed < 0.0f) {
        speed = speed < -kDopplerLimit ? -kDopplerLimit : speed;
    } else if (speed > kDopplerLimit) {
        speed = kDopplerLimit;
    }
    return kSpeedOfSound / (speed + kSpeedOfSound);
}

float AudioEnvironment::GetDistanceAttenuation(float distance) {
    // 0x4D7F20: floor(distance * 10) indexes the table; 128 m and beyond is silence.
    if (distance >= 128.0f) {
        return kSilentDb;
    }
    // The executable indexes the table with a negative or NaN distance too and reads outside it.
    // A length divided by a positive roll-off never is one; the port answers silence instead.
    if (!(distance >= 0.0f)) {
        return kSilentDb;
    }
    const auto step = static_cast<std::size_t>(std::floor(distance * 10.0f));
    return gDistanceDecibels[step];
}

float AudioEnvironment::GetDirectionalMikeAttenuation(const Vector3& direction) {
    // 0x4D7F60 on a copy normalised by CVector::Normalise (0x59C910): a zero vector only gets x = 1,
    // any other is multiplied by the reciprocal of its length.
    float nx = direction.x, ny = direction.y, nz = direction.z;
    const float squared = nx * nx + ny * ny + nz * nz;
    if (squared <= 0.0f) {
        nx = 1.0f;
    } else {
        const float inverse = 1.0f / std::sqrt(squared);
        nx *= inverse;
        ny *= inverse;
        nz *= inverse;
    }
    // 0x4D7F84: (z + x) * 0 + y, so only the forward axis is left (or a NaN from the others).
    const float facing = (nz + nx) * 0.0f + ny;
    // 0x4D7F9A compares the front limit with -1 first; it is a constant 0.707, never -1.
    if (facing >= kMikeFront) {
        return 0.0f;
    }
    if (facing <= kMikeBack) {
        return kMikeBehindDb;
    }
    return (kMikeFront - facing) / (kMikeFront - kMikeBack) * kMikeBehindDb;
}

Vector3 AudioEnvironment::GetPositionRelativeToCamera(const AudioListener& cam, const Vector3& point) {
    // 0x4D80B0. The ear sits 2 m behind the camera in the first-person modes (0x4D8118); otherwise
    // it moves forward towards the player by up to 0.5 m once the camera is more than 0.5 m away
    // from him (0x4D819E).
    Vector3 ear;
    if (cam.firstPersonMode) {
        ear = {cam.position.x - cam.forward.x * kEarBehindCamera, cam.position.y - cam.forward.y * kEarBehindCamera,
               cam.position.z - cam.forward.z * kEarBehindCamera};
    } else {
        float toPlayer = kEarPullStart;
        if (cam.hasPlayer) {
            const float px = cam.playerPosition.x - cam.position.x;
            const float py = cam.playerPosition.y - cam.position.y;
            const float pz = cam.playerPosition.z - cam.position.z;
            toPlayer = std::sqrt(px * px + py * py + pz * pz);
        }
        const float beyond = toPlayer - kEarPullStart;
        const float capped = beyond < kEarPullLimit ? beyond : kEarPullLimit;
        const float pull = 0.0f > capped ? 0.0f : capped;
        ear = {cam.forward.x * pull + cam.position.x, cam.forward.y * pull + cam.position.y,
               cam.forward.z * pull + cam.position.z};
    }
    const float dx = point.x - ear.x;
    const float dy = point.y - ear.y;
    const float dz = point.z - ear.z;
    // 0x4D82C1: the right axis is summed y, z, x and negated; the other two x, y, z.
    Vector3 out;
    out.x = -(cam.right.y * dy + cam.right.z * dz + cam.right.x * dx);
    out.y = cam.forward.x * dx + cam.forward.y * dy + cam.forward.z * dz;
    out.z = cam.up.x * dx + cam.up.y * dy + cam.up.z * dz;
    return out;
}

void SetAudioListenerCameraMode(AudioListener& listener, std::int16_t camMode) {
    // 0x4D8101: modes 7, 8 and 16 put the ear behind the camera.
    listener.firstPersonMode = camMode == 7 || camMode == 8 || camMode == 16;
    // 0x4EF45C, 0x4F0706: MODE_CAMERA (0x2E).
    listener.cameraMode = camMode == 46;
}

std::int32_t AudioRandomInt(CrtRandom& random, std::int32_t min, std::int32_t max) {
    // 0x4D9C10: (rand() & 0xFFFF) * 2^-15 (0x858B14), FIMUL by the span, _ftol, plus min. The
    // FIMUL rounds once to 24 bits; the double product is exact (15 by 32 bits), so rounding it
    // to float is that rounding. In double alone, wide ranges such as StartRadio's 0..300000
    // come out one lower for some values (tests/radio_comparison.cpp).
    const float unit = static_cast<float>(random.Next() & 0xFFFF) * 3.0517578125e-05f;
    const std::int32_t span = max - min + 1;
    return Ftol(static_cast<float>(static_cast<double>(unit) * span)) + min;
}

float AudioRandomFloat(CrtRandom& random, float min, float max) {
    // 0x4D9C50: rand() * 3.0518509e-5 (0x858C7C, 1 / 32767), times (max - min), plus min.
    const float unit = static_cast<float>(random.Next()) * 3.0518509447574615e-05f;
    return unit * (max - min) + min;
}

bool AudioResolveProbability(CrtRandom& random, float probability) {
    // 0x4D9C80: no rand() call once the probability reaches 1; a NaN draws and fails.
    if (probability >= 1.0f) {
        return true;
    }
    const float unit = static_cast<float>(random.Next()) * 3.0518509447574615e-05f;
    return unit < probability;
}

float AudioLog10(float value) {
    // 0x4D9E50: below 1e-5 (0x858C14), or a NaN (FCOMP sets C0), the answer is -5 (0x858FC8);
    // otherwise FLDLG2, FYL2X, whose extended result the caller rounds to float.
    if (!(value >= 9.99999974737875e-06f)) {
        return -5.0f;
    }
    return static_cast<float>(std::log10(static_cast<double>(value)));
}

// --- CAESound ------------------------------------------------------------------------------------

void AudioSound::SetPosition(const Vector3& position) {
    // 0x4EF880. A sound placed for the first time (frame 0) starts with no movement; a second
    // placement in the same frame only replaces the current values; a placement in a later frame
    // keeps the current values as the previous ones.
    const AudioClock clock = manager_ ? manager_->Clock() : AudioClock{};
    float distance = 0.0f;
    if (manager_) {
        const Vector3& camera = manager_->Listener().position;
        distance = std::sqrt(SumZyx(position.x - camera.x, position.y - camera.y, position.z - camera.z));
    }
    const auto frame = static_cast<std::int32_t>(clock.frameCounter);
    const auto now = static_cast<std::int32_t>(clock.timeMs);
    if (lastFrameUpdatedAt == 0) {
        prevPos = position;
        currPos = position;
        prevCamDist = distance;
        currCamDist = distance;
        lastFrameUpdatedAt = frame;
        prevTimeUpdateMs = now;
        currTimeUpdateMs = now;
        return;
    }
    if (lastFrameUpdatedAt != frame) {
        prevPos = currPos;
        prevCamDist = currCamDist;
        prevTimeUpdateMs = currTimeUpdateMs;
        lastFrameUpdatedAt = frame;
    }
    currPos = position;
    currCamDist = distance;
    currTimeUpdateMs = now;
}

void AudioSound::StopSound() {
    // 0x4EF1C0
    requestedStop = true;
    UnregisterWithPhysicalEntity();
}

void AudioSound::StopSoundAndForget() {
    // 0x4EF850
    flags = static_cast<std::uint16_t>(flags & ~kSoundRequestUpdates);
    entity = nullptr;
    requestedStop = true;
    UnregisterWithPhysicalEntity();
}

// --- CAESoundManager -----------------------------------------------------------------------------

bool AudioSoundManager::Initialise(AudioHardware& hardware, CrtRandom& random) {
    // 0x5B9690: more than ten hardware channels are needed; at most 300 are taken.
    hardware_ = &hardware;
    random_ = &random;
    const std::uint16_t offered = hardware.GetNumAvailableChannels();
    if (offered <= 10) {
        return false;
    }
    numChannels_ = offered < kAudioMaxVirtualSounds ? offered : static_cast<std::uint16_t>(kAudioMaxVirtualSounds);
    handle_ = hardware.AllocateChannels(numChannels_);
    if (handle_ == -1) {
        return false;
    }
    for (AudioSound& sound : sounds_) {
        sound.physicallyPlaying = false;
        sound.inUse = false;
    }
    std::fill_n(physicallyPlaying_.begin(), numChannels_, static_cast<std::int16_t>(-1));
    timeLastCalled_ = clock_.timeMs;
    wasPausedLastFrame_ = false;
    timeLastCalledUnpaused_ = 0;
    manuallyPaused_ = false;
    return true;
}

void AudioSoundManager::Terminate() {}

void AudioSoundManager::Reset() {
    // 0x4EF4D0: every sound in use is asked to stop and lets go of its entity.
    for (AudioSound& sound : sounds_) {
        if (sound.inUse) {
            sound.requestedStop = true;
            sound.UnregisterWithPhysicalEntity();
        }
    }
}

Vector3 AudioSoundManager::RelativePosition(const AudioSound& s) const {
    // 0x4EF350: front-end sounds are already in listener space.
    if (s.Has(kSoundFrontEnd)) {
        return s.currPos;
    }
    return AudioEnvironment::GetPositionRelativeToCamera(listener_, s.currPos);
}

void AudioSoundManager::CalculateVolume(AudioSound& s) const {
    // 0x4EFA10: ((mike + distance) + volume) - headroom; front-end sounds skip the first two.
    float level = s.volume;
    if (!s.Has(kSoundFrontEnd)) {
        const Vector3 heard = AudioEnvironment::GetPositionRelativeToCamera(listener_, s.currPos);
        const float range = std::sqrt(SumZyx(heard.x, heard.y, heard.z)) / s.rollOff;
        const float byDistance = AudioEnvironment::GetDistanceAttenuation(range);
        const float byDirection = AudioEnvironment::GetDirectionalMikeAttenuation(heard);
        level = byDirection + byDistance + s.volume;
    }
    s.listenerVolume = level - s.headroom;
}

float AudioSoundManager::RelativeFrequencyWithDoppler(const AudioSound& s) const {
    // 0x4EF400
    if (s.Has(kSoundFrontEnd)) {
        return s.listenerSpeed;
    }
    const float doppler = AudioEnvironment::GetDopplerRelativeFrequency(
        s.prevCamDist, s.currCamDist, static_cast<std::uint32_t>(s.prevTimeUpdateMs),
        static_cast<std::uint32_t>(s.currTimeUpdateMs), s.doppler, listener_.justSwitched);
    return doppler * s.listenerSpeed;
}

float AudioSoundManager::SlowMoFactor(const AudioSound& s) const {
    // 0x4EF440: half pitch in slow motion, except unpausable sounds and the photo camera.
    if (s.Has(kSoundUnpausable) || !clock_.slowMotion || listener_.cameraMode) {
        return 1.0f;
    }
    return kSlowMotionPitch;
}

void AudioSoundManager::UpdatePlayTime(AudioSound& s, std::int16_t length, std::int16_t loopStart, std::int16_t progress) {
    // 0x4EF2E0, inlined at 0x4F01F0. The hardware reports the position of a sound it plays; the
    // others advance by the elapsed time at their pitch, x87 sum and all, before _ftol.
    s.length = length;
    if (s.physicallyPlaying) {
        return;
    }
    if (s.requestedStop) {
        s.playTime = -1;
        return;
    }
    const float advanced = static_cast<float>(progress) * s.listenerSpeed + static_cast<float>(s.playTime);
    s.playTime = static_cast<std::int16_t>(Ftol(advanced));
    if (s.playTime < length) {
        return;
    }
    if (loopStart == -1) {
        s.playTime = -1;
        return;
    }
    // 0x4F02CC: IDIV by the length. A length of 0 here faults in the executable; the port wraps
    // to the loop start instead.
    const std::int32_t into = length != 0 ? static_cast<std::int32_t>(s.playTime) % length : 0;
    s.playTime = static_cast<std::int16_t>(into + loopStart);
}

void AudioSoundManager::UpdateParameters(AudioSound& s, std::int16_t position) {
    // 0x4EFF50: a sound tied to an entity follows it, and stops once the entity is gone; then the
    // owner may change the sound, and the pitch is reset unless it varies.
    if (s.Has(kSoundLifespanTiedToPhysical)) {
        if (s.physical == nullptr) {
            s.requestedStop = true;
        } else {
            s.SetPosition(s.physical->AudioPosition());
        }
    }
    if (!s.Has(kSoundRequestUpdates) || s.entity == nullptr) {
        return;
    }
    s.entity->UpdateParameters(s, position);
    if (s.speedVariance == 0.0f) {
        s.listenerSpeed = s.speed;
    }
}

void AudioSoundManager::SoundHasFinished(AudioSound& s) {
    // 0x4EFFD0, inlined at 0x4F0330.
    UpdateParameters(s, -1);
    s.inUse = false;
    s.UnregisterWithPhysicalEntity();
    s.physicallyPlaying = false;
    s.playTime = 0;
}

void AudioSoundManager::Service() {
    // 0x4F0000
    AudioHardware& hw = *hardware_;
    hw.SetClock(clock_);
    const std::uint16_t channels = numChannels_;
    std::fill_n(prioritised_.begin(), channels, static_cast<std::int16_t>(-1));

    // 0x4F0047: the time since the last call, in the pause clock while paused. The executable
    // subtracts 16-bit words and later reads the result as a signed word.
    std::uint16_t step = 0;
    if (!IsPaused()) {
        const std::uint32_t since = wasPausedLastFrame_ ? timeLastCalledUnpaused_ : timeLastCalled_;
        step = static_cast<std::uint16_t>(clock_.timeMs - since);
        timeLastCalled_ = clock_.timeMs;
        wasPausedLastFrame_ = false;
    } else {
        if (wasPausedLastFrame_) {
            step = static_cast<std::uint16_t>(clock_.timeMsPauseMode - timeLastCalled_);
        } else {
            timeLastCalledUnpaused_ = timeLastCalled_;
        }
        timeLastCalled_ = clock_.timeMsPauseMode;
        wasPausedLastFrame_ = true;
    }
    const auto elapsed = static_cast<std::int16_t>(step);

    hw.GetChannelPlayTimes(handle_, channelPosition_.data());
    hw.GetVirtualChannelSoundLengths(lengths_.data());
    hw.GetVirtualChannelSoundLoopStartTimes(loopStarts_.data());

    // 0x4F011C: a start given in percent of the sound becomes milliseconds once its length is known.
    for (std::size_t index = 0; index < sounds_.size(); ++index) {
        AudioSound& s = sounds_[index];
        if (!s.inUse || !s.hardwareAware || !s.Has(kSoundStartPercentage)) {
            continue;
        }
        s.flags = static_cast<std::uint16_t>(s.flags & ~kSoundStartPercentage);
        if (!s.physicallyPlaying) {
            // FILD of the int product, FMUL 0.01 (0x858C58); the double product is exact here.
            const std::int32_t product = static_cast<std::int32_t>(s.playTime) * lengths_[index];
            s.playTime = static_cast<std::int16_t>(Ftol(static_cast<float>(static_cast<double>(product) * 0.01f)));
        }
    }
    // 0x4F016D: sounds on a channel take the channel's position; stopped ones are cut.
    const auto soundOn = [this](std::uint16_t channel) -> AudioSound* {
        const std::int16_t owner = physicallyPlaying_[channel];
        return owner < 0 ? nullptr : &sounds_[static_cast<std::size_t>(owner)];
    };
    for (std::uint16_t channel = 0; channel < channels; ++channel) {
        if (AudioSound* playing = soundOn(channel)) {
            playing->playTime = channelPosition_[channel];
            if (playing->requestedStop) {
                hw.StopSound(handle_, channel);
            }
        }
    }
    // 0x4F01E4: virtual sounds advance (not while paused, unless unpausable).
    for (std::size_t index = 0; index < sounds_.size(); ++index) {
        AudioSound& s = sounds_[index];
        if (s.inUse && s.hardwareAware && s.frameDelay == 0) {
            UpdatePlayTime(s, lengths_[index], loopStarts_[index], IsSoundPaused(s) ? std::int16_t{0} : elapsed);
        }
    }
    // 0x4F02F7: a channel that reports -1 has ended.
    for (std::uint16_t channel = 0; channel < channels; ++channel) {
        if (channelPosition_[channel] == -1) {
            physicallyPlaying_[channel] = -1;
        }
    }
    // 0x4F0326: sounds at -1 that are past their frame delay are done.
    for (AudioSound& s : sounds_) {
        if (s.inUse && s.frameDelay == 0 && s.playTime == -1) {
            SoundHasFinished(s);
        }
    }
    // 0x4F03E2, 0x4F040A: all owners update their sounds before any volume is computed, as an
    // owner may change another of its sounds.
    for (AudioSound& s : sounds_) {
        if (s.inUse) {
            UpdateParameters(s, s.playTime);
        }
    }
    for (AudioSound& s : sounds_) {
        if (s.inUse) {
            CalculateVolume(s);
        }
    }
    // 0x4F0425: uncancellable sounds already on a channel head the list.
    std::int16_t kept = 0;
    for (std::uint16_t channel = 0; channel < channels; ++channel) {
        const std::int16_t owner = physicallyPlaying_[channel];
        if (owner != -1 && sounds_[static_cast<std::size_t>(owner)].Has(kSoundUncancellable)) {
            prioritised_[static_cast<std::size_t>(kept)] = owner;
            ++kept;
        }
    }
    // 0x4F047A: the others are inserted by volume, loudest first. A sound goes below the last
    // entry that is louder than it, unless it asks to play physically and that entry does not.
    const auto last = static_cast<std::int16_t>(channels - 1);
    for (std::int16_t index = 0; index < static_cast<std::int16_t>(kAudioMaxVirtualSounds); ++index) {
        const AudioSound& s = sounds_[static_cast<std::size_t>(index)];
        if (!s.inUse || (s.physicallyPlaying && s.Has(kSoundUncancellable)) || s.frameDelay != 0) {
            continue;
        }
        const bool wantsChannel = s.Has(kSoundPlayPhysically);
        std::int16_t above = last;
        while (above >= kept && prioritised_[static_cast<std::size_t>(above)] == -1) {
            --above;
        }
        while (above >= kept) {
            const AudioSound& rival = sounds_[static_cast<std::size_t>(prioritised_[static_cast<std::size_t>(above)])];
            // 0x4F0518: a NaN volume never counts as quieter.
            if (s.listenerVolume < rival.listenerVolume && wantsChannel <= rival.Has(kSoundPlayPhysically)) {
                break;
            }
            --above;
        }
        if (above == last) {
            continue;
        }
        for (std::int16_t slot = last; slot > above + 1; --slot) {
            prioritised_[static_cast<std::size_t>(slot)] = prioritised_[static_cast<std::size_t>(slot - 1)];
        }
        prioritised_[static_cast<std::size_t>(above + 1)] = index;
    }
    // 0x4F0580: a playing sound that is still listed keeps its channel (and leaves the list);
    // one that is not loses the channel.
    for (std::uint16_t channel = 0; channel < channels; ++channel) {
        const std::int16_t owner = physicallyPlaying_[channel];
        if (owner == -1) {
            continue;
        }
        const auto listed = std::find(prioritised_.begin(), prioritised_.begin() + channels, owner);
        if (listed != prioritised_.begin() + channels) {
            *listed = -1;
            continue;
        }
        sounds_[static_cast<std::size_t>(owner)].physicallyPlaying = false;
        physicallyPlaying_[channel] = -1;
        hw.StopSound(handle_, channel);
    }
    // 0x4F0624: what is left of the list goes onto free channels, scanned from the first one on.
    const auto channelsEnd = physicallyPlaying_.begin() + channels;
    auto searchFrom = physicallyPlaying_.begin();
    for (std::uint16_t entry = 0; entry < channels; ++entry) {
        const std::int16_t owner = prioritised_[entry];
        if (owner < 0) {
            continue;
        }
        const auto idle = std::find(searchFrom, channelsEnd, static_cast<std::int16_t>(-1));
        if (idle == channelsEnd) {
            break;
        }
        searchFrom = idle + 1;
        const auto channel = static_cast<std::uint16_t>(idle - physicallyPlaying_.begin());
        physicallyPlaying_[channel] = owner;
        AudioSound& s = sounds_[static_cast<std::size_t>(owner)];
        s.physicallyPlaying = true;
        const float pitch = SlowMoFactor(s) * RelativeFrequencyWithDoppler(s);
        // CAEAudioHardwarePlayFlags as 0x4F0722 packs them from the sound's flags.
        const std::uint16_t f = s.flags;
        const auto bit = [f](std::uint16_t flag, std::uint16_t to) { return (f & flag) != 0 ? to : std::uint16_t{0}; };
        AudioPlayFlags play;
        play.bits = static_cast<std::uint16_t>(
            bit(kSoundFrontEnd, 0x1) | bit(kSoundIncompressible, 0x2) | bit(kSoundUnduckable, 0x4) |
            bit(kSoundStartPercentage, 0x8) | bit(kSoundMusicMastered, 0x10) | bit(kSoundRolledOff, 0x40) |
            bit(kSoundSmoothDucking, 0x80) | bit(kSoundForcedFront, 0x100) |
            ((f & kSoundFrontEnd) != 0 && (f & kSoundUnpausable) != 0 ? 0x200 : 0));
        hw.PlaySound(handle_, channel, s.soundId, s.bankSlot, s.playTime, play, s.speed);
        hw.SetChannelVolume(handle_, channel, s.listenerVolume);
        hw.SetChannelPosition(handle_, channel, RelativePosition(s));
        hw.SetChannelFrequencyScalingFactor(handle_, channel, pitch);
    }
    // 0x4F0892: every channel with a live sound gets its volume, pitch and position; a paused
    // sound is muted and stopped in pitch.
    for (std::uint16_t channel = 0; channel < channels; ++channel) {
        AudioSound* live = soundOn(channel);
        if (live == nullptr || !live->inUse) {
            continue;
        }
        AudioSound& s = *live;
        if (IsSoundPaused(s)) {
            hw.SetChannelVolume(handle_, channel, kAudioVolumeSilence);
            hw.SetChannelFrequencyScalingFactor(handle_, channel, 0.0f);
        } else {
            hw.SetChannelVolume(handle_, channel, s.listenerVolume);
            hw.SetChannelFrequencyScalingFactor(handle_, channel, SlowMoFactor(s) * RelativeFrequencyWithDoppler(s));
        }
        hw.SetChannelPosition(handle_, channel, RelativePosition(s));
    }
    hw.Service();
    // 0x4F0ABD: the hardware now knows every sound in use; frame delays count down (a signed byte).
    for (AudioSound& s : sounds_) {
        if (!s.inUse) {
            continue;
        }
        s.hardwareAware = true;
        if (static_cast<std::int8_t>(s.frameDelay) > 0 && !IsSoundPaused(s)) {
            s.frameDelay = static_cast<std::uint8_t>(s.frameDelay - 1);
        }
    }
}

AudioSound* AudioSoundManager::RequestNewSound(const AudioSound& sound) {
    // 0x4EFB10: the first free slot takes a copy, then NewVPSLEntry (0x4EF7A0) readies it and the
    // hardware is asked for its length and loop start.
    const auto free = std::find_if(sounds_.begin(), sounds_.end(), [](const AudioSound& s) { return !s.inUse; });
    if (free == sounds_.end()) {
        return nullptr;
    }
    AudioSound& s = *free;
    s = sound;
    s.manager_ = this;
    s.physicallyPlaying = false;
    s.requestedStop = false;
    s.hardwareAware = false;
    s.inUse = true;
    s.headroom = hardware_->GetSoundHeadroom(s.soundId, s.bankSlot);
    // 0x4EF7D1: a variance strictly between 0 and the speed draws the pitch; NaN does not.
    s.listenerSpeed = s.speed;
    if (s.speedVariance > 0.0f && s.speedVariance < s.speed) {
        s.listenerSpeed = AudioRandomFloat(*random_, s.speedVariance * -1.0f, s.speedVariance) + s.speed;
    }
    const auto slot = static_cast<std::uint16_t>(free - sounds_.begin());
    hardware_->RequestVirtualChannelSoundInfo(slot, s.soundId, s.bankSlot);
    return &s;
}

AudioSound* AudioSoundManager::PlaySound(const AudioPlayParams& p) {
    // CAESound::Initialise (0x4EFE50) on a local sound, the optional RegisterWithPhysicalEntity
    // (0x4EF820) of the callers, then RequestNewSound.
    AudioSound s;
    s.manager_ = this;
    s.bankSlot = p.bankSlot;
    s.soundId = p.soundId;
    s.entity = p.entity;
    s.volume = p.volume;
    s.rollOff = p.rollOff;
    s.speed = p.speed;
    s.speedVariance = p.speedVariance;
    s.SetPosition(p.position);
    s.doppler = p.doppler;
    s.frameDelay = p.frameDelay;
    s.flags = p.flags;
    if (p.registerWith != nullptr) {
        s.flags = static_cast<std::uint16_t>(s.flags | kSoundLifespanTiedToPhysical);
    }
    s.playTime = p.playTime;
    s.event = p.event;
    s.clientVariable = p.clientVariable;
    if (s.Has(kSoundLifespanTiedToPhysical)) {
        s.RegisterWithPhysicalEntity(p.registerWith);
    }
    return RequestNewSound(s);
}

namespace {

// 0x4EF520, 0x4EF570: 2 when a matching sound is on a channel, 1 when one is only virtual.
template <typename Match>
std::int16_t PlayingState(const std::array<AudioSound, kAudioMaxVirtualSounds>& sounds, Match match) {
    bool virtualOnly = false;
    for (const AudioSound& s : sounds) {
        if (!s.inUse || !match(s)) {
            continue;
        }
        if (s.physicallyPlaying) {
            return 2;
        }
        virtualOnly = true;
    }
    return virtualOnly ? 1 : 0;
}

}

std::int16_t AudioSoundManager::AreSoundsPlayingInBankSlot(std::int16_t slot) const {
    return PlayingState(sounds_, [slot](const AudioSound& s) { return s.bankSlot == slot; });
}

std::int16_t AudioSoundManager::AreSoundsOfThisEventPlayingForThisEntity(std::int32_t event, const AudioEntity* entity) const {
    return PlayingState(sounds_, [event, entity](const AudioSound& s) { return s.event == event && s.entity == entity; });
}

// 0x4EFB90 (always forgetting), 0x4EFC60, 0x4EFCD0: every sound in use that matches is stopped;
// "forget" also drops its owner and its update requests (CAESound::StopSoundAndForget).
namespace {
template <typename Match>
void StopMatching(std::array<AudioSound, kAudioMaxVirtualSounds>& sounds, bool forget, Match match) {
    for (AudioSound& s : sounds) {
        if (s.inUse && match(s)) {
            forget ? s.StopSoundAndForget() : s.StopSound();
        }
    }
}
}

void AudioSoundManager::CancelSoundsOfThisEventPlayingForThisEntity(std::int32_t event, const AudioEntity* entity) {
    StopMatching(sounds_, true, [&](const AudioSound& s) { return s.event == event && s.entity == entity; });
}

void AudioSoundManager::CancelSoundsInBankSlot(std::int16_t slot, bool fullStop) {
    StopMatching(sounds_, fullStop, [slot](const AudioSound& s) { return s.bankSlot == slot; });
}

void AudioSoundManager::CancelSoundsOwnedByAudioEntity(const AudioEntity* entity, bool fullStop) {
    StopMatching(sounds_, fullStop, [entity](const AudioSound& s) { return s.entity == entity; });
}

void AudioSoundManager::ForgetPhysical(const AudioPhysical* physical) {
    // CEntity::CleanUpOldReference on the sounds' references.
    for (AudioSound& s : sounds_) {
        if (s.physical == physical) {
            s.physical = nullptr;
        }
    }
}

std::int32_t AudioSoundManager::ActiveSounds() const {
    return static_cast<std::int32_t>(std::count_if(sounds_.begin(), sounds_.end(), [](const AudioSound& s) { return s.inUse; }));
}

std::int32_t AudioSoundManager::PhysicalSounds() const {
    std::int32_t playing = 0;
    for (const AudioSound& s : sounds_) {
        playing += s.inUse && s.physicallyPlaying ? 1 : 0;
    }
    return playing;
}

namespace exe_tables {

bool LoadAudioAttenuation(ExeReader& reader) {
    std::array<float, kDistanceSteps> table{};
    for (std::uint32_t step = 0; step < table.size(); ++step) {
        table[step] = reader.F32(0x8AC270 + 4 * step);
    }
    if (!reader.Ok() || table[0] != 0.0f) {
        return false;
    }
    gDistanceDecibels = table;
    return true;
}

}

}
