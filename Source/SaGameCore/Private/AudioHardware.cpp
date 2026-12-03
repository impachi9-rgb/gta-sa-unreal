#include "AudioHardware.h"

#include "PedPhysicsInternal.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <bit>
#include <cstring>

namespace sa {
namespace {

constexpr double kPi = 3.14159265358979323846;

// DirectSound volumes are hundredths of a dB in [-10000, 0]; the channels pass (LONG)(dB * 100).
float GainOf(float volumeDb) {
    const long mb = std::clamp(static_cast<long>(volumeDb * 100.0f), -10000L, 0L);
    return mb <= -10000 ? 0.f : static_cast<float>(std::pow(10.0, mb / 2000.0));
}

bool ApproxEqual(float a, float b, float eps) { return std::fabs(a - b) < eps; }


// CAESmoothFadeThread::RequestFade lengths for software buffers: -2 (in) 28 ms, -1 (out) 30 ms.
float FadeLengthMs(std::int16_t fadeTime) {
    return fadeTime == -2 ? 28.f : fadeTime == -1 ? 30.f : static_cast<float>(fadeTime);
}

// The fade moves linearly in amplitude from the start to the target volume.
float FadeVolume(float start, float target, float lengthMs, double doneMs) {
    if (lengthMs <= 0.f || doneMs >= lengthMs) {
        return target;
    }
    const double a = GainOf(start), b = GainOf(target);
    const double g = a + (b - a) * (doneMs / lengthMs);
    return g <= 1e-5 ? kAudioVolumeSilence : static_cast<float>(20.0 * std::log10(g));
}

constexpr std::uint32_t kMixBlock = 32;

}

void AudioPanGains(const Vector3& p, float& left, float& right) {
    const float length = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    const float pan = length > 1e-6f ? std::clamp(p.x / length, -1.f, 1.f) : 0.f;
    const double angle = (pan + 1.0) * kPi / 4.0;
    left = static_cast<float>(std::cos(angle));
    right = static_cast<float>(std::sin(angle));
}

// --- CAEStaticChannel ----------------------------------------------------------------------------

std::int16_t AudioStaticChannel::Buffer::Sample(std::uint32_t index) const {
    if (looped && !intro.empty() && !introOverwritten && index >= introAt / 2) {
        const std::uint32_t at = index - introAt / 2;
        return at < intro.size() ? intro[at] : 0;
    }
    if (loop.empty()) {
        return 0;
    }
    if (looped) {
        return loop[index % loop.size()];
    }
    return index < loop.size() ? loop[index] : 0;
}

std::uint32_t AudioStaticChannel::BytesToMs(std::uint32_t bytes) const { return AudioBytesToMs(bytes, formatRate_, 1); }
std::uint32_t AudioStaticChannel::MsToBytes(std::uint32_t ms) const { return AudioMsToBytes(ms, formatRate_, 1); }

bool AudioStaticChannel::SetAudioBuffer(const std::int16_t* samples, std::uint32_t sizeBytes, std::int16_t soundId,
                                        std::int16_t bankSlot, std::int16_t loopOffsetSamples, std::uint16_t frequency) {
    // 0x4F0C40. The old buffer is released; one still fading out lives on in the fade thread.
    if (!sizeBytes || !frequency) {
        return false;
    }
    if (buffer_ && buffer_->fading && buffer_->playing) {
        released_.push_back(buffer_);
    }
    buffer_.reset();

    auto b = std::make_shared<Buffer>();
    const std::uint32_t count = sizeBytes / 2;
    std::vector<std::int16_t> all(count);
    std::memcpy(all.data(), samples, count * 2);
    lengthBytes_ = sizeBytes;
    loopStartBytes_ = 0;
    looped_ = false;
    paused_ = false;
    soundId_ = soundId;
    bankSlot_ = bankSlot;
    formatRate_ = frequency;
    if (loopOffsetSamples != -1) {
        looped_ = true;
        loopStartBytes_ = static_cast<std::uint32_t>(static_cast<std::uint16_t>(loopOffsetSamples)) * 2;
        if (loopStartBytes_ >= sizeBytes) {
            loopStartBytes_ = 0; // a loop past the end would make the executable divide by zero
        }
    }
    b->looped = looped_;
    if (looped_ && loopStartBytes_) {
        // The intro sits at the end of a buffer of whole loops (see SetAudioBuffer's layout); once the
        // play cursor wraps, the intro has been overwritten with loops.
        const std::uint32_t loopedBytes = sizeBytes - loopStartBytes_;
        const std::uint32_t totalLoops = std::max(sizeBytes, 24000u) / loopedBytes + 1;
        b->totalBytes = loopedBytes * totalLoops;
        b->intro.assign(all.begin(), all.begin() + loopStartBytes_ / 2);
        b->loop.assign(all.begin() + loopStartBytes_ / 2, all.end());
        b->introAt = b->totalBytes - loopStartBytes_;
        b->position = b->introAt;
    } else {
        b->loop = std::move(all);
        b->totalBytes = count * 2;
        b->position = 0;
    }
    originalFrequency_ = frequency_ = frequency;
    volume_ = kAudioVolumeSilence;
    b->volume = kAudioVolumeSilence;
    buffer_ = std::move(b);
    return true;
}

void AudioStaticChannel::Play(std::int16_t timeMs, float frequencyScale) {
    // 0x4F0BD0
    if ((looped_ && loopStartBytes_ != 0) || !timeMs) {
        needFade_ = false;
    } else {
        if (buffer_) {
            const std::uint32_t at = MsToBytes(static_cast<std::uint32_t>(static_cast<std::uint16_t>(timeMs)));
            if (at < buffer_->totalBytes) {
                buffer_->position = at;
            }
        }
        needFade_ = true;
    }
    shouldPlay_ = true;
    paused_ = frequencyScale == 0.0f;
}

void AudioStaticChannel::SynchPlayback() {
    // 0x4F1040: the fade is requested before Play, while the buffer is still stopped, so it never
    // starts and the volume is set directly.
    if (!buffer_ || !shouldPlay_ || paused_) {
        return;
    }
    Buffer& b = *buffer_;
    if (needFade_) {
        b.volume = kAudioVolumeSilence;
        if (!RequestFade(b, volume_, -2, false)) {
            SetBufferVolume(b, volume_);
        }
    }
    b.playing = true;
    shouldPlay_ = false;
}

void AudioStaticChannel::Service() {
    // 0x4F10D0: a finished, unpaused buffer is released.
    std::erase_if(released_, [](const std::shared_ptr<Buffer>& b) { return !b->playing; });
    if (!buffer_) {
        return;
    }
    if (!paused_ && !buffer_->playing && !shouldPlay_) {
        buffer_.reset();
    }
}

void AudioStaticChannel::Stop() {
    // 0x4F0FB0
    if (buffer_) {
        if (buffer_->playing && !RequestFade(*buffer_, kAudioVolumeSilence, -1, true)) {
            buffer_->playing = false;
        }
        if (buffer_->playing) {
            released_.push_back(buffer_);
        }
    }
    buffer_.reset();
}

bool AudioStaticChannel::IsSoundPlaying() const {
    // 0x4F0F40
    if (!buffer_) {
        return false;
    }
    return paused_ || shouldPlay_ || buffer_->playing;
}

std::int16_t AudioStaticChannel::GetPlayTime() const {
    // 0x4F0F70
    if (!IsSoundPlaying()) {
        return -1;
    }
    const auto at = static_cast<std::uint32_t>(buffer_->position) & ~1u;
    return static_cast<std::int16_t>(BytesToMs(at));
}

std::uint16_t AudioStaticChannel::GetLength() const { return static_cast<std::uint16_t>(BytesToMs(lengthBytes_)); }

bool AudioStaticChannel::RequestFade(Buffer& b, float target, std::int16_t fadeTimeMs, bool stopAfter) {
    // CAESmoothFadeThread::RequestFade: only playing buffers fade.
    if (!b.playing) {
        return false;
    }
    const float current = CurrentVolume(b);
    if (ApproxEqual(current, target, 0.01f)) {
        if (stopAfter) {
            b.playing = false;
        }
        return true;
    }
    const float length = FadeLengthMs(fadeTimeMs);
    if (b.fading && b.fadeLengthMs - b.fadeDoneMs > 1.0) {
        if (b.stopAfterFade) {
            return true;
        }
    }
    b.fadeStart = current;
    b.fadeTarget = target;
    b.fadeLengthMs = length;
    b.fadeDoneMs = 0;
    b.stopAfterFade = stopAfter;
    b.fading = true;
    return true;
}

void AudioStaticChannel::SetBufferVolume(Buffer& b, float volume) {
    // CAESmoothFadeThread::SetBufferVolume.
    if (b.fading) {
        if (b.stopAfterFade || ApproxEqual(volume, b.fadeTarget, 0.01f)) {
            return;
        }
        b.fading = false;
    }
    b.volume = volume;
}

float AudioStaticChannel::CurrentVolume(const Buffer& b) {
    return b.fading ? FadeVolume(b.fadeStart, b.fadeTarget, b.fadeLengthMs, b.fadeDoneMs) : b.volume;
}

void AudioStaticChannel::SetVolume(float volume) {
    // CAEAudioChannel::SetVolume (0x4D7C60).
    if (!buffer_) {
        return;
    }
    Buffer& b = *buffer_;
    if (b.playing && std::fabs(volume - volume_) > 60.0f) {
        if (volume <= volume_ ? RequestFade(b, volume, -1, false) : RequestFade(b, volume, -2, false)) {
            volume_ = volume;
            return;
        }
    }
    SetBufferVolume(b, volume);
    volume_ = volume;
}

void AudioStaticChannel::SetFrequencyScalingFactor(float factor) {
    // CAEAudioChannel::SetFrequencyScalingFactor (0x4D7D00): the buffer's frequency is 16 bits.
    if (factor == 0.0f) {
        if (buffer_ && !paused_ && buffer_->playing && !RequestFade(*buffer_, kAudioVolumeSilence, -1, true)) {
            buffer_->playing = false;
        }
        paused_ = true;
        return;
    }
    frequency_ = AudioChannelFrequency(originalFrequency_, factor);
    if (paused_) {
        if (buffer_) {
            Buffer& b = *buffer_;
            const bool atStart = static_cast<std::uint32_t>(b.position) == 0;
            if (!atStart) {
                b.volume = kAudioVolumeSilence;
                b.fading = false;
            }
            b.playing = true;
            if (!atStart && !RequestFade(b, volume_, -2, false)) {
                b.volume = volume_;
            }
        }
        paused_ = false;
    }
}

void AudioStaticChannel::MixBuffer(Buffer& b, float* out, std::uint32_t frames, std::uint32_t outputRate,
                                   std::uint32_t frequency, const Vector3& position) {
    if (!b.playing || b.totalBytes < 2) {
        return;
    }
    float left = 0, right = 0;
    AudioPanGains(position, left, right);
    const double step = static_cast<double>(std::clamp<std::uint32_t>(frequency, 100u, 200000u)) / outputRate;
    const std::uint32_t total = b.totalBytes / 2;
    double at = b.position / 2.0;
    const double msPerFrame = 1000.0 / outputRate;
    for (std::uint32_t start = 0; start < frames && b.playing; start += kMixBlock) {
        const float gain = GainOf(CurrentVolume(b)) * (1.0f / 32768.0f);
        const std::uint32_t end = std::min(frames, start + kMixBlock);
        for (std::uint32_t f = start; f < end; ++f) {
            const auto index = static_cast<std::uint32_t>(at);
            const float frac = static_cast<float>(at - index);
            const std::uint32_t next = index + 1 < total ? index + 1 : (b.looped ? 0 : index);
            const float s0 = b.Sample(index), s1 = b.Sample(next);
            const float v = (s0 + (s1 - s0) * frac) * gain;
            out[f * 2] += v * left;
            out[f * 2 + 1] += v * right;
            at += step;
            if (at >= total) {
                if (b.looped) {
                    at = std::fmod(at, static_cast<double>(total));
                    b.introOverwritten = true;
                } else {
                    b.playing = false;
                    at = total;
                    break;
                }
            }
        }
        if (b.fading) {
            b.fadeDoneMs += (end - start) * msPerFrame;
            if (b.fadeDoneMs >= b.fadeLengthMs) {
                b.fading = false;
                b.volume = b.fadeTarget;
                if (b.stopAfterFade) {
                    b.playing = false;
                }
            }
        }
    }
    b.position = at * 2.0;
}

void AudioStaticChannel::Mix(float* out, std::uint32_t frames, std::uint32_t outputRate) {
    // DirectSound plays a buffer set to frequency 0 (DSBFREQUENCY_ORIGINAL) at its own rate.
    const std::uint32_t frequency = frequency_ != 0 ? frequency_ : originalFrequency_;
    if (buffer_ && !paused_) {
        MixBuffer(*buffer_, out, frames, outputRate, frequency, position_);
    } else if (buffer_ && buffer_->fading) {
        MixBuffer(*buffer_, out, frames, outputRate, frequency, position_);
    }
    for (auto& b : released_) {
        MixBuffer(*b, out, frames, outputRate, frequency, position_);
    }
}

// --- CAEStreamingChannel -------------------------------------------------------------------------

AudioStreamingChannel::AudioStreamingChannel() : ring_(2 * kSlotBytes), scratch_(kSlotBytes) {}

void AudioStreamingChannel::SetOriginalFrequency(std::uint32_t frequency) {
    frequency_ = frequency;
    originalFrequency_ = frequency;
}

bool AudioStreamingChannel::RequestFade(float target, std::int16_t fadeTimeMs, bool stopAfter) {
    if (!bufferPlaying_) {
        return false;
    }
    const float current = CurrentVolume();
    if (ApproxEqual(current, target, 0.01f)) {
        if (stopAfter) {
            bufferPlaying_ = false;
        }
        return true;
    }
    if (fading_ && fadeLengthMs_ - fadeDoneMs_ > 1.0 && stopAfterFade_) {
        return true;
    }
    fadeStart_ = current;
    fadeTarget_ = target;
    fadeLengthMs_ = FadeLengthMs(fadeTimeMs);
    fadeDoneMs_ = 0;
    stopAfterFade_ = stopAfter;
    fading_ = true;
    return true;
}

float AudioStreamingChannel::CurrentVolume() const {
    return fading_ ? FadeVolume(fadeStart_, fadeTarget_, fadeLengthMs_, fadeDoneMs_) : bufferVolume_;
}

void AudioStreamingChannel::FadeToSilence() {
    // DirectSoundBufferFadeToSilence: fade out and stop, or stop at once.
    if (bufferPlaying_ && !RequestFade(kAudioVolumeSilence, -1, true)) {
        bufferPlaying_ = false;
    }
}

std::uint32_t AudioStreamingChannel::FillBuffer(std::uint8_t* destination, std::uint32_t size) {
    // 0x4F1E20. Decoding runs without the mixer lock; the decoders belong to the stream thread.
    const auto decode = [&](AudioStreamDecoder& decoder, std::uint8_t* at, std::uint32_t bytes) {
        lock_->unlock();
        const auto got = static_cast<std::uint32_t>(decoder.FillBuffer(at, bytes));
        lock_->lock();
        return got;
    };
    std::uint32_t filled = decode(*decoder_, destination, size);
    if (filled < size) {
        if (loopTrack_) {
            while (filled < size) {
                decoder_->SetCursor(1);
                const std::uint32_t got = decode(*decoder_, destination + filled, size - filled);
                if (got == 0) {
                    break; // an empty track would loop for ever in the executable
                }
                filled += got;
            }
        } else if (nextDecoder_) {
            if (nextDecoder_->GetSampleRate() == decoder_->GetSampleRate()) {
                decoder_ = std::move(nextDecoder_);
                decoderId_ = decoder_->GetStreamID();
                decoderLengthMs_ = static_cast<std::uint32_t>(decoder_->GetStreamLengthMs());
                filled += decode(*decoder_, destination + filled, size - filled);
            } else {
                std::memset(destination + filled, 0, size - filled);
                filled = size;
                silenced_ = true;
            }
        } else {
            state_ = AudioStreamState::Finished;
        }
    }
    // 0x4F1F17: the decoder's play time (vtable +0xC), not its length.
    streamPlayTimeMs_ = decoder_->GetStreamPlayTimeMs();
    return filled;
}

void AudioStreamingChannel::PrepareStream(std::unique_ptr<AudioStreamDecoder> decoder, std::int8_t flags, bool needStop) {
    // 0x4F23D0
    if (!decoder) {
        return;
    }
    if (needStop) {
        if (state_ == AudioStreamState::Playing || state_ == AudioStreamState::Finished ||
            state_ == AudioStreamState::Started) {
            FadeToSilence();
        }
        state_ = AudioStreamState::Stopped;
    }
    decoder_ = std::move(decoder);
    decoderId_ = decoder_->GetStreamID();
    decoderLengthMs_ = static_cast<std::uint32_t>(decoder_->GetStreamLengthMs());
    loopTrack_ = (flags & 1) != 0;
    std::vector<std::uint8_t> fill(ring_.size());
    const std::uint32_t written = FillBuffer(fill.data(), static_cast<std::uint32_t>(fill.size()));
    if (written == fill.size()) {
        needToFinish_ = false;
    } else {
        std::memset(fill.data() + written, 0, fill.size() - written);
        needToFinish_ = true;
    }
    ring_ = std::move(fill);
    if (state_ != AudioStreamState::Playing && state_ != AudioStreamState::Started && state_ != AudioStreamState::Paused) {
        state_ = AudioStreamState::Ready;
    }
    lastSlot_ = 0;
    SetOriginalFrequency(static_cast<std::uint32_t>(decoder_->GetSampleRate()));
    silenced_ = false;
    needSwitch_ = false;
    shouldStop_ = false;
    cursor_ = 0;
}

void AudioStreamingChannel::SetNextStream(std::unique_ptr<AudioStreamDecoder> decoder) { nextDecoder_ = std::move(decoder); }

void AudioStreamingChannel::SetReady() {
    // 0x4F1FF0
    if (state_ == AudioStreamState::Stopping) {
        fading_ = false;
        bufferPlaying_ = false;
        state_ = AudioStreamState::Stopped;
    } else if (state_ == AudioStreamState::Stopped && decoder_) {
        state_ = AudioStreamState::Ready;
    }
}

void AudioStreamingChannel::Play(std::int16_t, std::int8_t flags, float) {
    // 0x4F1D40
    if (!decoder_) {
        return;
    }
    SetOriginalFrequency(static_cast<std::uint32_t>(decoder_->GetSampleRate()));
    if (state_ != AudioStreamState::Paused) {
        loopTrack_ = (flags & 1) != 0;
    }
    if (state_ == AudioStreamState::Stopping) {
        fading_ = false;
        bufferPlaying_ = false;
        state_ = AudioStreamState::Stopped;
    }
    state_ = AudioStreamState::Started;
    fading_ = false;
    bufferVolume_ = volume_;
    bufferPlaying_ = true;
}

void AudioStreamingChannel::Pause() {
    FadeToSilence();
    state_ = AudioStreamState::Paused;
}

void AudioStreamingChannel::Stop() {
    // 0x4F1A90 / 0x4F21C0
    FadeToSilence();
    state_ = AudioStreamState::Stopping;
    stoppingFrames_ = 0;
}

std::int32_t AudioStreamingChannel::UpdatePlayTime() {
    // 0x4F18A0
    if (state_ != AudioStreamState::Started && state_ != AudioStreamState::Playing) {
        playTime_ = static_cast<std::int32_t>(state_);
        return playTime_;
    }
    const std::uint64_t now = realTime_();
    if (now - lastUpdateTime_ < 1000) {
        return GetPlayTime();
    }
    const auto cursorBytes = static_cast<std::uint32_t>(cursor_) * 4;
    const float bytesPerMs = frequency_ / 250.f;
    const float bufferLenMs = static_cast<float>(kSlotBytes) / bytesPerMs;
    const float positionMs = cursorBytes / bytesPerMs;
    if (cursorBytes / kSlotBytes > 0) {
        playTime_ = lastWrittenSlot_ == 1 ? static_cast<std::int32_t>(streamPlayTimeMs_ + positionMs - 2 * bufferLenMs)
                                          : static_cast<std::int32_t>(streamPlayTimeMs_ + positionMs - bufferLenMs);
    } else if (lastWrittenSlot_ == 0) {
        playTime_ = static_cast<std::int32_t>(streamPlayTimeMs_ + positionMs - bufferLenMs);
    } else {
        playTime_ = static_cast<std::int32_t>(streamPlayTimeMs_ + positionMs);
    }
    if (playTime_ >= bufferLenMs) {
        playTime_ -= static_cast<std::int32_t>(bufferLenMs);
    }
    lastUpdateTime_ = now;
    playTime_ = std::max(0, playTime_);
    return playTime_;
}

std::int32_t AudioStreamingChannel::GetPlayTime() {
    // 0x4F19E0: EAX as it is. A track longer than 32.767 s (the intro's) must not read as a
    // stream status such as -6 (stopped) at 65.53 s.
    if (state_ == AudioStreamState::Started || state_ == AudioStreamState::Playing) {
        const std::uint64_t now = realTime_();
        if (now - lastUpdateTime_ >= 1000u) {
            return UpdatePlayTime();
        }
        return playTime_ - static_cast<std::int32_t>(lastUpdateTime_) + static_cast<std::int32_t>(now);
    }
    return static_cast<std::int32_t>(state_);
}

std::uint16_t AudioStreamingChannel::GetLength() const {
    return static_cast<std::uint16_t>(decoderId_ == -1 && !decoder_ ? 0xFFFFu : decoderLengthMs_);
}

std::int32_t AudioStreamingChannel::GetPlayingTrackID() const {
    switch (state_) {
    case AudioStreamState::Playing:
    case AudioStreamState::Finished:
    case AudioStreamState::Started:
    case AudioStreamState::Stopping:
        return decoderId_;
    default:
        return -1;
    }
}

std::int32_t AudioStreamingChannel::GetActiveTrackID() const { return decoderId_; }

bool AudioStreamingChannel::IsSoundPlaying() const {
    return state_ == AudioStreamState::Playing || state_ == AudioStreamState::Finished ||
           state_ == AudioStreamState::Stopping || state_ == AudioStreamState::Started;
}

bool AudioStreamingChannel::IsBufferPlaying() const { return bufferPlaying_; }

void AudioStreamingChannel::SetVolume(float volume) {
    if (bufferPlaying_ && std::fabs(volume - volume_) > 60.0f) {
        if (volume <= volume_ ? RequestFade(volume, -1, false) : RequestFade(volume, -2, false)) {
            volume_ = volume;
            return;
        }
    }
    if (fading_) {
        if (stopAfterFade_ || ApproxEqual(volume, fadeTarget_, 0.01f)) {
            volume_ = volume;
            return;
        }
        fading_ = false;
    }
    bufferVolume_ = volume;
    volume_ = volume;
}

void AudioStreamingChannel::SetFrequencyScalingFactor(float factor) {
    // 0x4F2060
    if (factor == 0.0f) {
        if (state_ == AudioStreamState::Paused || !bufferPlaying_) {
            return;
        }
        FadeToSilence();
        state_ = AudioStreamState::Paused;
        return;
    }
    frequency_ = AudioChannelFrequency(originalFrequency_, factor);
    if (state_ != AudioStreamState::Paused) {
        return;
    }
    bufferVolume_ = kAudioVolumeSilence;
    fading_ = false;
    bufferPlaying_ = true;
    if (!RequestFade(volume_, 35, true)) {
        bufferVolume_ = volume_;
    }
    // 0x4F2128 asks the fade thread to stop the buffer after this fade-in; the fade thread only
    // stops a buffer whose fade ended at its target, which a fade-in to the channel volume does not
    // need, so the buffer keeps playing.
    stopAfterFade_ = false;
    state_ = AudioStreamState::Started;
}

void AudioStreamingChannel::SetBassEQ(AudioBassSetting setting, float gain) {
    // 0x4F1F30 with the presets at 0x8CBA70: two DirectSound ParamEq bands on both channels.
    bass_ = setting;
    bassGain_ = gain;
    eqEnabled_ = setting != AudioBassSetting::Normal;
    eqRate_ = 0;
}

// DSFXParamEq of the two bands each bass setting puts on the streaming buffer (0x8CBA70, two per
// setting): centre in Hz, bandwidth in semitones, gain in dB that SetBassEQ multiplies by the
// menu's bass gain (0x4F1FB5). The software mixer runs each band as an RBJ peaking biquad.
struct ParamEqBand {
    float centreHz;
    float semitones;
    float gainDb;
};
constexpr ParamEqBand kBassFlat{0.0f, 0.0f, 0.0f};
constexpr ParamEqBand kBassBoostLow{80.0f, 30.0f, 4.0f};
constexpr ParamEqBand kBassBoostHigh{180.0f, 30.0f, 1.5f};
constexpr ParamEqBand kBassCut{80.0f, 36.0f, -15.0f};

void AudioStreamingChannel::UpdateEq() {
    const ParamEqBand bands[2] = {
        bass_ == AudioBassSetting::Boost ? kBassBoostLow : bass_ == AudioBassSetting::Cut ? kBassCut : kBassFlat,
        bass_ == AudioBassSetting::Boost ? kBassBoostHigh : bass_ == AudioBassSetting::Cut ? kBassCut : kBassFlat,
    };
    for (std::size_t n = 0; n < eq_.size(); ++n) {
        const ParamEqBand& band = bands[n];
        const double amplitude = std::pow(10.0, static_cast<double>(band.gainDb * bassGain_) / 40.0);
        const double omega = 2.0 * kPi * band.centreHz / eqRate_;
        const double halfOctaves = std::log(2.0) / 2.0 * (band.semitones / 12.0);
        const double alpha = std::sin(omega) * std::sinh(halfOctaves * omega / std::sin(omega));
        const double norm = 1.0 + alpha / amplitude;
        Biquad& filter = eq_[n];
        filter.b0 = (1.0 + alpha * amplitude) / norm;
        filter.b1 = -2.0 * std::cos(omega) / norm;
        filter.b2 = (1.0 - alpha * amplitude) / norm;
        filter.a1 = filter.b1;
        filter.a2 = (1.0 - alpha / amplitude) / norm;
    }
}

void AudioStreamingChannel::Service() {
    // 0x4F2550, on the stream thread with the lock held. First the buffer's status (UpdateStatus):
    // while it plays, a started stream counts as playing, a stopping one is stopped outright after
    // six more passes and a stopped one at once; a silent buffer ends a stop.
    if (bufferPlaying_) {
        switch (state_) {
        case AudioStreamState::Started:
            state_ = AudioStreamState::Playing;
            break;
        case AudioStreamState::Playing:
        case AudioStreamState::Finished:
            break;
        case AudioStreamState::Stopping:
            ++stoppingFrames_;
            bufferPlaying_ = stoppingFrames_ <= 6;
            break;
        default:
            stoppingFrames_ = 0;
            bufferPlaying_ = state_ != AudioStreamState::Stopped;
            break;
        }
    } else if (state_ == AudioStreamState::Stopping) {
        state_ = AudioStreamState::Stopped;
    }
    if (state_ == AudioStreamState::Playing && !bufferPlaying_) {
        state_ = AudioStreamState::Paused;
    }
    if (state_ != AudioStreamState::Playing && state_ != AudioStreamState::Finished && state_ != AudioStreamState::Paused) {
        return;
    }
    if (!decoder_) {
        return;
    }
    if (const auto rate = static_cast<std::uint32_t>(decoder_->GetSampleRate()); rate != originalFrequency_) {
        SetOriginalFrequency(rate);
    }
    const auto cursorSlot = static_cast<std::uint8_t>(static_cast<std::uint32_t>(cursor_) * 4 / kSlotBytes);
    if (lastSlot_ == cursorSlot) {
        return;
    }
    std::uint32_t filled = 0;
    if (state_ == AudioStreamState::Finished) {
        if (shouldStop_) {
            bufferPlaying_ = false;
            state_ = AudioStreamState::Stopped;
            return;
        }
        shouldStop_ = true;
    } else if (silenced_) {
        silenced_ = false;
        needSwitch_ = true;
    } else if (needSwitch_) {
        auto next = std::move(nextDecoder_);
        state_ = AudioStreamState::Paused;
        Stop();
        PrepareStream(std::move(next), 0, false);
        Play(0, 0, 1.0f);
        return;
    } else if (needToFinish_) {
        state_ = AudioStreamState::Finished;
        return;
    } else {
        filled = FillBuffer(scratch_.data(), kSlotBytes);
        lastWrittenSlot_ = cursorSlot;
    }
    std::uint8_t* slot = ring_.data() + static_cast<std::size_t>(kSlotBytes) * lastSlot_;
    if (filled) {
        std::memcpy(slot, scratch_.data(), filled);
    }
    std::memset(slot + filled, 0, kSlotBytes - filled);
    lastSlot_ = cursorSlot;
}

void AudioStreamingChannel::Mix(float* out, std::uint32_t frames, std::uint32_t outputRate) {
    if (!bufferPlaying_) {
        return;
    }
    if (eqEnabled_ && eqRate_ != outputRate) {
        eqRate_ = outputRate;
        UpdateEq();
    }
    const auto* samples = reinterpret_cast<const std::int16_t*>(ring_.data());
    const std::uint32_t ringFrames = static_cast<std::uint32_t>(ring_.size() / 4);
    const std::uint32_t frequency = frequency_ != 0 ? frequency_ : originalFrequency_;  // DSBFREQUENCY_ORIGINAL
    const double step = static_cast<double>(std::clamp<std::uint32_t>(frequency, 100u, 200000u)) / outputRate;
    const double msPerFrame = 1000.0 / outputRate;
    for (std::uint32_t start = 0; start < frames && bufferPlaying_; start += kMixBlock) {
        const float gain = GainOf(CurrentVolume()) * (1.0f / 32768.0f);
        const std::uint32_t end = std::min(frames, start + kMixBlock);
        for (std::uint32_t f = start; f < end; ++f) {
            const auto index = static_cast<std::uint32_t>(cursor_);
            const float frac = static_cast<float>(cursor_ - index);
            const std::uint32_t next = (index + 1) % ringFrames;
            for (int c = 0; c < 2; ++c) {
                const float s0 = samples[index * 2 + c], s1 = samples[next * 2 + c];
                double v = (s0 + (s1 - s0) * frac) * gain;
                if (eqEnabled_) {
                    for (Biquad& q : eq_) {
                        const double y = q.b0 * v + q.z1[c];
                        q.z1[c] = q.b1 * v - q.a1 * y + q.z2[c];
                        q.z2[c] = q.b2 * v - q.a2 * y;
                        v = y;
                    }
                }
                out[f * 2 + c] += static_cast<float>(v);
            }
            cursor_ += step;
            if (cursor_ >= ringFrames) {
                cursor_ -= ringFrames;
            }
        }
        if (fading_) {
            fadeDoneMs_ += (end - start) * msPerFrame;
            if (fadeDoneMs_ >= fadeLengthMs_) {
                fading_ = false;
                bufferVolume_ = fadeTarget_;
                if (stopAfterFade_) {
                    bufferPlaying_ = false;
                }
            }
        }
    }
}

// --- CAEStreamThread -----------------------------------------------------------------------------

void AudioStreamThread::Initialise(AudioStreamingChannel* channel, DecoderFactory factory) {
    // 0x4F1680
    channel_ = channel;
    factory_ = std::move(factory);
    needsService_ = false;
    preparingStream_ = false;
    stopRequest_ = false;
    playingTrackId_ = channel->GetPlayingTrackID();
    playTime_ = channel->GetPlayTime();
    activeTrackId_ = channel->GetActiveTrackID();
    trackLengthMs_ = channel->GetLength();
}

void AudioStreamThread::Start() {
    threadActive_ = true;
    thread_ = std::thread([this] {
        // MainLoop (0x4F15C0): service, then at least 5 ms, then 100 ms. The executable also pauses
        // the stream while the window is in the background; the host handles focus.
        while (threadActive_) {
            const auto start = std::chrono::steady_clock::now();
            Service();
            {
                std::lock_guard lock(*channel_->lock_);
                channel_->Service();
            }
            const auto elapsed = std::chrono::steady_clock::now() - start;
            if (elapsed < std::chrono::milliseconds(5)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5) - elapsed);
            }
            for (int i = 0; i < 10 && threadActive_; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
    });
}

void AudioStreamThread::Stop() {
    threadActive_ = false;
    if (thread_.joinable()) {
        thread_.join();
    }
}

AudioStreamThread::~AudioStreamThread() { Stop(); }

void AudioStreamThread::PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs,
                                  std::int8_t flags, bool userTrack, bool nextUserTrack) {
    // 0x4F1230
    std::lock_guard lock(*channel_->lock_);
    if (channel_->GetPlayTime() == -2) {
        channel_->Stop();
    }
    trackId_ = trackId;
    nextTrackId_ = nextTrackId;
    startOffsetMs_ = startOffsetMs;
    trackFlags_ = flags;
    userTrack_ = userTrack;
    nextUserTrack_ = nextUserTrack;
    needsService_ = true;
}

std::int32_t AudioStreamThread::GetTrackPlayTime() {
    // 0x4F1530
    if (preparingStream_) {
        return -8;
    }
    std::lock_guard lock(*channel_->lock_);
    return channel_->GetPlayTime();
}

void AudioStreamThread::SaveStreamingState() {
    if (preparingStream_) {
        return;
    }
    playingTrackId_ = channel_->GetPlayingTrackID();
    playTime_ = channel_->GetPlayTime();
    activeTrackId_ = channel_->GetActiveTrackID();
    trackLengthMs_ = static_cast<std::int32_t>(channel_->GetLength());
}

void AudioStreamThread::Service() {
    // 0x4F1290
    std::unique_lock lock(*channel_->lock_);
    channel_->UpdatePlayTime();
    if (stopRequest_) {
        channel_->Stop();
        stopRequest_ = false;
    }
    if (!needsService_) {
        SaveStreamingState();
        return;
    }
    needsService_ = false;
    const std::uint32_t trackId = trackId_;
    const std::int32_t nextTrackId = nextTrackId_;
    const auto load = [&](bool user, std::int32_t id) -> std::unique_ptr<AudioStreamDecoder> {
        lock.unlock();
        auto decoder = factory_ ? factory_(id, user) : nullptr;
        if (decoder && !decoder->Initialise()) {
            decoder.reset();
        }
        lock.lock();
        return decoder;
    };
    std::unique_ptr<AudioStreamDecoder> next;
    if (nextTrackId != -1) {
        next = load(nextUserTrack_, nextTrackId);
    } else {
        channel_->SetNextStream(nullptr);
    }
    if (nextTrackId == -1 || channel_->GetPlayingTrackID() != static_cast<std::int32_t>(trackId)) {
        auto current = load(userTrack_, static_cast<std::int32_t>(trackId));
        if (current) {
            // 0x4F145E: the start offset modulo the track length.
            const std::int32_t length = current->GetStreamLengthMs();
            if (length > 0) {
                current->SetCursor(startOffsetMs_ % static_cast<std::uint32_t>(length));
            }
            channel_->SetNextStream(std::move(next));
            channel_->PrepareStream(std::move(current), trackFlags_, true);
            preparingStream_ = false;
        } else {
            channel_->SetNextStream(nullptr);
            if (next) {
                channel_->PrepareStream(std::move(next), trackFlags_, true);
                preparingStream_ = false;
            } else {
                preparingStream_ = true;
            }
        }
    } else {
        if (next) {
            channel_->SetNextStream(std::move(next));
        }
        channel_->SetReady();
    }
    if (preparingStream_) {
        playingTrackId_ = nextTrackId == -1 ? static_cast<std::int32_t>(trackId) : nextTrackId;
        activeTrackId_ = nextTrackId == -1 ? static_cast<std::int32_t>(trackId) : nextTrackId;
    } else {
        SaveStreamingState();
    }
}

// --- CAEMP3BankLoader ----------------------------------------------------------------------------

bool AudioBankLoader::Initialise(const AudioConfig& config, AudioFileSystem& files) {
    // 0x4E08F0
    config_ = &config;
    files_ = &files;
    requests_ = {};
    nextOneSoundRequest_ = requestCount_ = nextRequest_ = 0;
    slots_.assign(config.slotSizes.size(), {});
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        slots_[i].offsetBytes = config.slotOffsets[i];
        slots_[i].numBytes = config.slotSizes[i];
        slots_[i].bank = -1;
    }
    slotSound_.fill(-1);
    buffer_.assign(config.SlotBufferSize(), 0);
    initialised_ = !slots_.empty() && !config.banks.empty();
    return initialised_;
}

bool AudioBankLoader::IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) const {
    return initialised_ && slot >= 0 && static_cast<std::size_t>(slot) < slots_.size() &&
           slots_[static_cast<std::size_t>(slot)].bank == bank;
}

bool AudioBankLoader::IsSoundLoaded(std::int16_t bank, std::int16_t sound, std::int16_t slot) const {
    return IsSoundBankLoaded(bank, slot) && slotSound_[static_cast<std::size_t>(slot)] == sound;
}

float AudioBankLoader::GetSoundHeadroom(std::int16_t sound, std::int16_t slot) const {
    // 0x4E01E0
    if (!initialised_ || slot < 0 || static_cast<std::size_t>(slot) >= slots_.size() || sound < 0 ||
        sound >= static_cast<std::int16_t>(kAudioBankMaxSounds)) {
        return 0.f;
    }
    return static_cast<float>(slots_[static_cast<std::size_t>(slot)].sounds[static_cast<std::size_t>(sound)].headroom) / 100.0f;
}

void AudioBankLoader::AddRequest(std::int16_t bank, std::int16_t slot, std::int16_t sound) {
    // 0x4E0670 / 0x4E07A0: the ranges are compared with >, and any pending request for the same
    // bank and slot (whatever its sound) blocks a new one.
    if (!initialised_) {
        return;
    }
    if (static_cast<std::uint16_t>(bank) > config_->banks.size() || slot < 0 ||
        static_cast<std::size_t>(slot) > slots_.size()) {
        return;
    }
    if (static_cast<std::uint16_t>(bank) >= config_->banks.size() || static_cast<std::size_t>(slot) >= slots_.size()) {
        return; // one past the end would read past the executable's tables
    }
    for (const Request& r : requests_) {
        if (r.bank == bank && r.slot == slot) {
            return;
        }
    }
    const AudioBankLookup& lookup = config_->banks[static_cast<std::uint16_t>(bank)];
    Request& r = requests_[static_cast<std::size_t>(nextRequest_)];
    r = {};
    r.bank = bank;
    r.slot = slot;
    r.sound = sound;
    r.pak = lookup.pakFile;
    r.offsetBytes = lookup.offset;
    r.numBytes = sound == -1 ? lookup.numBytes : 0;
    r.status = Status::Requested;
    ++requestCount_;
    nextRequest_ = static_cast<std::int16_t>((nextRequest_ + 1) % 50);
}

void AudioBankLoader::LoadSoundBank(std::int16_t bank, std::int16_t slot) {
    if (IsSoundBankLoaded(bank, slot)) {
        return;
    }
    AddRequest(bank, slot, -1);
}

void AudioBankLoader::LoadSound(std::int16_t bank, std::int16_t sound, std::int16_t slot) {
    if (IsSoundLoaded(bank, sound, slot)) {
        return;
    }
    if (sound >= 0 && sound < static_cast<std::int16_t>(kAudioBankMaxSounds)) {
        AddRequest(bank, slot, sound);
    }
}

bool AudioBankLoader::Read(Request& r, std::uint32_t size) {
    r.read = std::make_shared<AudioAsyncRead>();
    r.read->data.assign(size, 0);
    if (r.pak >= config_->sfxPaks.size()) {
        r.read->Finish(-1);
        return false;
    }
    channelRead_ = r.read;
    files_->ReadAsync("AUDIO\\SFX\\" + config_->sfxPaks[r.pak], r.offsetBytes, r.read);
    channelBusy_ = true;
    return true;
}

void AudioBankLoader::WaitForChannel() const {
    if (channelRead_) {
        channelRead_->Wait();
    }
}

void AudioBankLoader::Service() {
    // 0x4DFE30. The channel's status is read once per pass and is busy after a read starts in it.
    channelBusy_ = ChannelBusy();
    for (std::size_t i = 0; i < requests_.size(); ++i) {
        Request& r = requests_[i];
        switch (r.status) {
        case Status::Requested:
            if (channelBusy_) {
                continue;
            }
            Read(r, static_cast<std::uint32_t>(kAudioBankHeaderSize) + (r.sound == -1 ? r.numBytes : 0));
            r.status = Status::PendingRead;
            break;
        case Status::PendingRead: {
            if (channelBusy_) {
                continue;
            }
            AudioBankSlot& slot = slots_[static_cast<std::size_t>(r.slot)];
            std::int16_t numSounds = 0;
            const std::vector<std::uint8_t>& data = r.read->data;
            ParseBankHeader(data, numSounds, slot.sounds);
            if (r.sound == -1) {
                const std::uint32_t bytes = std::min(r.numBytes, slot.numBytes);
                std::memcpy(&buffer_[slot.offsetBytes], data.data() + kAudioBankHeaderSize,
                            std::min<std::size_t>(bytes, data.size() - kAudioBankHeaderSize));
                slot.bank = r.bank;
                slot.numSounds = numSounds;
                slotSound_[static_cast<std::size_t>(r.slot)] = -1;
                r = {};
                --requestCount_;
            } else {
                slot.bank = -1;
                slot.numSounds = -1;
                slotSound_[static_cast<std::size_t>(r.slot)] = -1;
                const AudioSoundInfo& sound = slot.sounds[static_cast<std::size_t>(r.sound)];
                const std::uint32_t end = r.sound + 1 >= numSounds
                                              ? config_->banks[static_cast<std::uint16_t>(r.bank)].numBytes
                                              : slot.sounds[static_cast<std::size_t>(r.sound + 1)].offset;
                r.offsetBytes += static_cast<std::uint32_t>(kAudioBankHeaderSize) + sound.offset;
                r.numBytes = end - sound.offset;
                Read(r, r.numBytes);
                r.status = Status::PendingLoadOneSound;
            }
            break;
        }
        case Status::PendingLoadOneSound: {
            if (channelBusy_ || r.sound == -1) {
                continue;
            }
            AudioBankSlot& slot = slots_[static_cast<std::size_t>(r.slot)];
            std::memcpy(&buffer_[slot.offsetBytes], r.read->data.data(),
                        std::min<std::size_t>({r.numBytes, slot.numBytes, r.read->data.size()}));
            slot.bank = r.bank;
            slot.sounds[static_cast<std::size_t>(r.sound)].offset = 0;
            slot.sounds[static_cast<std::size_t>((r.sound + 1) % kAudioBankMaxSounds)].offset = r.numBytes;
            slotSound_[static_cast<std::size_t>(r.slot)] = r.sound;
            r = {};
            --requestCount_;
            if (nextOneSoundRequest_ == static_cast<std::int16_t>(i)) {
                nextOneSoundRequest_ = static_cast<std::int16_t>((nextOneSoundRequest_ + 1) % 50);
            }
            break;
        }
        case Status::Inactive:
            break;
        }
    }
}

const std::int16_t* AudioBankLoader::GetSoundBuffer(std::int16_t sound, std::int16_t slotId, std::uint32_t& size,
                                                    std::uint16_t& sampleRate) const {
    // 0x4E0280, with the size rule of UpdateVirtualChannels (0x4E04CA).
    if (!initialised_ || slotId < 0 || static_cast<std::size_t>(slotId) >= slots_.size() || sound < 0 ||
        sound >= static_cast<std::int16_t>(kAudioBankMaxSounds)) {
        return nullptr;
    }
    const AudioBankSlot& slot = slots_[static_cast<std::size_t>(slotId)];
    if (slot.bank == -1) {
        return nullptr;
    }
    if (slot.numSounds == -1 ? slotSound_[static_cast<std::size_t>(slotId)] != sound : sound >= slot.numSounds) {
        return nullptr;
    }
    const AudioSoundInfo& info = slot.sounds[static_cast<std::size_t>(sound)];
    const std::uint32_t end = sound == slot.numSounds - 1
                                  ? config_->banks[static_cast<std::uint16_t>(slot.bank)].numBytes
                                  : slot.sounds[static_cast<std::size_t>((sound + 1) % kAudioBankMaxSounds)].offset;
    if (end <= info.offset || info.offset + (end - info.offset) > slot.numBytes) {
        return nullptr;
    }
    size = end - info.offset;
    sampleRate = info.sampleRate;
    return reinterpret_cast<const std::int16_t*>(&buffer_[slot.offsetBytes + info.offset]);
}

std::int32_t AudioBankLoader::GetLoopOffset(std::int16_t sound, std::int16_t slot) const {
    if (!initialised_ || slot < 0 || static_cast<std::size_t>(slot) >= slots_.size() || sound < 0 ||
        sound >= static_cast<std::int16_t>(kAudioBankMaxSounds)) {
        return -1;
    }
    return slots_[static_cast<std::size_t>(slot)].sounds[static_cast<std::size_t>(sound)].loopStart;
}

void AudioBankLoader::UpdateVirtualChannels(const std::int16_t* slotIds, const std::int16_t* sounds,
                                            std::int16_t* lengths, std::int16_t* loopStartTimes) const {
    // 0x4E0450
    for (std::size_t i = 0; i < kAudioMaxVirtualSounds; ++i) {
        const std::int16_t slotId = slotIds[i];
        const std::int16_t sound = sounds[i];
        lengths[i] = -1;
        loopStartTimes[i] = -1;
        if (slotId < 0 || sound < 0 || static_cast<std::size_t>(slotId) >= slots_.size() ||
            sound >= static_cast<std::int16_t>(kAudioBankMaxSounds)) {
            continue;
        }
        const AudioBankSlot& slot = slots_[static_cast<std::size_t>(slotId)];
        if (slot.bank == -1 || (sound >= slot.numSounds && slot.numSounds >= 0)) {
            continue;
        }
        const AudioSoundInfo& info = slot.sounds[static_cast<std::size_t>(sound)];
        const std::uint32_t end = sound == slot.numSounds - 1
                                      ? config_->banks[static_cast<std::uint16_t>(slot.bank)].numBytes
                                      : slot.sounds[static_cast<std::size_t>((sound + 1) % kAudioBankMaxSounds)].offset;
        lengths[i] = static_cast<std::int16_t>(AudioBytesToMs(end - info.offset, info.sampleRate ? info.sampleRate : 1, 1));
        loopStartTimes[i] = info.loopStart == -1
                                ? -1
                                : static_cast<std::int16_t>(AudioBytesToMs(static_cast<std::uint32_t>(info.loopStart) * 2,
                                                                        info.sampleRate ? info.sampleRate : 1, 1));
    }
}

// --- CAEAudioUtility and the channel table of CAEAudioHardware ----------------------------------

namespace {

constexpr float kTwoBytesPerMs = std::bit_cast<float>(0x3B03126Fu);   // 0x858F44, 0.002
constexpr float kDuckSlow = 0.5f;                                    // 0x858B8C
constexpr float kDuckFast = std::bit_cast<float>(0x3F99999Au);       // 0x858F08, 1.2
constexpr float kVolumeToExponent = std::bit_cast<float>(0x3D4CCCCDu);  // 0x858C28, 0.05
constexpr float kHeadroom = std::bit_cast<float>(0x40CCCCCDu);       // 0x85F080, 6.4
constexpr float kUnduckedShare = std::bit_cast<float>(0x3F4CCCCDu);  // 0x858C98, 0.8
constexpr float kFullScale = 16383.0f;                               // 0x85F07C
constexpr float kOneOverFullScale = std::bit_cast<float>(0x38800200u);  // 0x85F078
constexpr float kPercent = std::bit_cast<float>(0x3C23D70Au);        // 0x858C58, 0.01
constexpr float kLogFloor = std::bit_cast<float>(0x3727C5ACu);       // 0x858C14, 1e-5
constexpr float kLogOfFloor = -5.0f;                                 // 0x858FC8
constexpr float kDecibelsPerDecade = 20.0f;                          // 0x858BA4

// FILD of an unsigned 32-bit value: a negative int32 gets 2^32 (0x858C54) added, which rounds to
// a float at precision control 24.
double LoadUnsigned(std::uint32_t value) {
    return value >= 0x80000000u ? static_cast<double>(static_cast<float>(value)) : static_cast<double>(value);
}

// The quotient of an exact binary64 numerator and a float divisor rounded once to 24 bits (FDIV at
// precision control 24): the binary64 quotient is made round-to-odd from its exact remainder
// before the conversion to float.
float DivideRounded(double numerator, float divisor) {
    const double d = static_cast<double>(divisor);
    double q = numerator / d;
    const double remainder = std::fma(-q, d, numerator);
    if (remainder != 0.0 && std::isfinite(q) && (std::bit_cast<std::uint64_t>(q) & 1u) == 0) {
        q = std::nextafter(q, (remainder > 0.0) == (d > 0.0) ? HUGE_VAL : -HUGE_VAL);
    }
    return static_cast<float>(q);
}

// a + b with a binary64 and b a float, rounded once to 24 bits (FADD at precision control 24).
float AddRounded(double a, float b) {
    const double bd = static_cast<double>(b);
    double sum = a + bd;
    const double back = sum - a;
    const double error = (a - (sum - back)) + (bd - back);
    if (error != 0.0 && (std::bit_cast<std::uint64_t>(sum) & 1u) == 0) {
        sum = std::nextafter(sum, error > 0.0 ? HUGE_VAL : -HUGE_VAL);
    }
    return static_cast<float>(sum);
}

// _ftol after floor: the low 32 bits of the 64-bit integer.
std::uint32_t FloorToWord(float value) {
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(std::floor(static_cast<double>(value))));
}

// CAEAudioUtility::AudioLog10 (0x4D9E50): FYL2X at the x87's precision; below 1e-5 (or NaN), -5.
double Log10Extended(float value) {
    if (!(value >= kLogFloor)) {
        return kLogOfFloor;
    }
    return std::log10(static_cast<double>(value));
}

// rate * channels * 0.002 as FILD and FMUL give it.
float BytesPerMs(std::uint32_t perSecond) {
    return perSecond >= 0x80000000u ? static_cast<float>(perSecond) * kTwoBytesPerMs
                                    : pedphys::MulPow(static_cast<double>(perSecond), kTwoBytesPerMs);
}

}  // namespace

std::uint32_t AudioBytesToMs(std::uint32_t bytes, std::uint32_t rate, std::uint16_t channels) {
    // 0x4D9EF0: bytes / (rate * channels * 0.002), floored.
    return FloorToWord(DivideRounded(LoadUnsigned(bytes), BytesPerMs(rate * channels)));
}

std::uint32_t AudioMsToBytes(std::uint32_t ms, std::uint32_t rate, std::uint16_t channels) {
    // 0x4D9F40: rate * channels * 0.002 * ms, floored, plus its (signed) remainder by a frame.
    const float bytesPerMs = BytesPerMs(static_cast<std::uint32_t>(channels) * rate);
    const auto bytes = static_cast<std::int32_t>(FloorToWord(pedphys::MulPow(LoadUnsigned(ms), bytesPerMs)));
    const std::int32_t frame = 2 * static_cast<std::int32_t>(channels);
    return static_cast<std::uint32_t>(bytes + bytes % frame);
}

std::uint16_t AudioChannelFrequency(std::uint32_t original, float factor) {
    // 0x4D7D57..0x4D7D73 and 0x4F20D1..0x4F20ED: _ftol of the original frequency times the factor,
    // kept as 16 bits (CAEAudioChannel::SetFrequency takes a word), so 48 kHz at twice the speed
    // plays at 30464 Hz.
    return static_cast<std::uint16_t>(static_cast<std::int64_t>(pedphys::MulPow(LoadUnsigned(original), factor)));
}

std::int16_t AudioChannelTable::Allocate(std::uint16_t count) {
    if (count > numAvailable || count == 0) {
        return -1;
    }
    std::int32_t at = 0;
    do {
        if (soundsInSlot[static_cast<std::size_t>(at)] == 0) {
            soundsInSlot[static_cast<std::size_t>(at)] = count;
            numAvailable = static_cast<std::uint16_t>(numAvailable - count);
            return static_cast<std::int16_t>(at);
        }
        at += soundsInSlot[static_cast<std::size_t>(at)];
    } while (at < kAudioMaxChannels);
    return -1;
}

bool AudioChannelTable::Index(std::int16_t channel, std::uint16_t slot, std::int32_t& index) const {
    if (channel < 0 || channel >= kAudioMaxChannels || slot >= soundsInSlot[static_cast<std::size_t>(channel)]) {
        return false;
    }
    index = channel + slot;
    return index < kAudioMaxChannels;
}

void AudioChannelTable::SetVolume(std::int16_t channel, std::uint16_t slot, float volume) {
    if (std::int32_t i = 0; Index(channel, slot, i)) {
        volumes[static_cast<std::size_t>(i)] = volume;
    }
}

void AudioChannelTable::SetFlags(std::int16_t channel, std::uint16_t slot, std::int16_t value) {
    if (std::int32_t i = 0; Index(channel, slot, i)) {
        flags[static_cast<std::size_t>(i)] = value;
    }
}

void AudioChannelTable::SetFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor) {
    if (std::int32_t i = 0; Index(channel, slot, i)) {
        frequencyFactors[static_cast<std::size_t>(i)] = factor;
    }
}

void AudioChannelTable::GetPlayTimes(std::int16_t channel, std::int16_t* playTimes, AudioChannelAccess& access) const {
    if (playTimes == nullptr || channel < 0 || channel >= kAudioMaxChannels) {
        return;
    }
    const std::int32_t last = channel + soundsInSlot[static_cast<std::size_t>(channel)] - 1;
    for (std::int32_t i = channel; i < last; ++i) {
        *playTimes++ = static_cast<std::int16_t>(access.PlayTime(i));
    }
}

std::int16_t AudioChannelTable::StartPosition(std::int16_t requested, std::uint16_t playFlags, std::int32_t length) {
    std::int16_t position = requested < 0 ? std::int16_t{0} : requested;
    if ((playFlags & 0x8) != 0 && position > 0) {
        const float at = static_cast<float>(position) * kPercent * static_cast<float>(length);
        position = static_cast<std::int16_t>(FloorToWord(at));
    }
    if (position > length) {
        position = static_cast<std::int16_t>(length);
    }
    return position;
}

void AudioChannelTable::PlaySound(std::int16_t channel, std::uint16_t slot, std::int16_t requested,
                                  std::uint16_t playFlags, float speed, AudioChannelAccess& access,
                                  const std::function<bool(std::int32_t index)>& load) {
    std::int32_t index = 0;
    if (!Index(channel, slot, index) || !load(index)) {
        return;
    }
    access.Play(index, StartPosition(requested, playFlags, access.Length(index)), playFlags, speed);
    flags[static_cast<std::size_t>(index)] = static_cast<std::int16_t>(playFlags);
    access.SetPlayFlags(index, static_cast<std::int16_t>(playFlags));
}

void AudioChannelTable::Rescale(AudioChannelAccess& access) {
    // First pass: the loudest audible volume overall and in the secondary group, and whether that
    // sound fades out slowly (flag 0x80). A channel without a sound reads -100.
    float loudest = 0.0f, loudestSecondary = 0.0f;
    bool slow = false, slowSecondary = false;
    for (std::int32_t i = 0; i < numChannels; ++i) {
        const auto at = static_cast<std::size_t>(i);
        if (!access.Exists(i) || access.PlayTime(i) == -1) {
            volumes[at] = kAudioVolumeSilence;
            continue;
        }
        const bool fadesSlowly = (static_cast<std::uint16_t>(flags[at]) & kAudioChannelSlowFadeout) != 0;
        if (volumes[at] > loudest) {
            loudest = volumes[at];
            slow = fadesSlowly;
        }
        if ((flags[at] & kAudioChannelSecondaryGroup) != 0 && volumes[at] > loudestSecondary) {
            loudestSecondary = volumes[at];
            slowSecondary = fadesSlowly;
        }
    }
    // The reference may drop by at most 0.5 dB (slow) or 1.2 dB a pass below the last one.
    const auto limitDrop = [](float& now, bool& nowSlow, float last, bool lastSlow) {
        if (!(now < last)) {
            return;
        }
        const float floor = last - (lastSlow ? kDuckSlow : kDuckFast);
        if (floor > now) {
            now = floor;
            if (lastSlow) {
                nowSlow = true;
            }
        }
    };
    limitDrop(loudest, slow, lastGlobalMax, lastGlobalSlow);
    limitDrop(loudestSecondary, slowSecondary, lastSecondaryMax, lastSecondarySlow);

    // Second pass: volumes relative to the reference, gains 10^(dB/20), and the sums that share the
    // output: unduckable sounds take theirs whole, the rest share what is left; a sound near its
    // end (flag 0x40) counts in proportion to the time it has left.
    float unducked = 0.0f, ducked = 0.0f;
    for (std::int32_t i = 0; i < numChannels; ++i) {
        const auto at = static_cast<std::size_t>(i);
        const auto f = static_cast<std::uint16_t>(flags[at]);
        float volume = volumes[at];
        if ((f & kAudioChannelClampToNegative) != 0) {
            volume = volume < 0.0f ? volume : 0.0f;
        } else if ((f & kAudioChannelSecondaryGroup) != 0) {
            volume = volume - loudestSecondary;
        } else {
            volume = volume - loudest;
        }
        volumes[at] = volume;
        // pow (0x822130) leaves a binary64 on the stack; the gain is stored as a float but the
        // unducked sum adds the unrounded value.
        const double gain = pedphys::PowDouble(10.0f, volume * kVolumeToExponent);
        gains[at] = static_cast<float>(gain);
        if ((f & kAudioChannelUnduckable) != 0) {
            unducked = AddRounded(gain, unducked);
            continue;
        }
        if ((f & kAudioChannelFadeNearEnd) != 0 && access.Exists(i) && access.PlayTime(i) >= 0) {
            const auto length = static_cast<std::int16_t>(access.Length(i));
            const std::int32_t left = length - access.PlayTime(i);
            const float share = static_cast<float>(left) * gains[at] / static_cast<float>(length);
            if (share < 0.0f) {
                ducked = 0.0f + ducked;
            } else {
                ducked = (share > gains[at] ? gains[at] : share) + ducked;
            }
        } else {
            ducked = ducked + gains[at];
        }
    }
    lastGlobalMax = loudest;
    lastSecondaryMax = loudestSecondary;
    lastSecondarySlow = slowSecondary;
    lastGlobalSlow = slow;
    float scale = 0.0f;
    if (ducked != 0.0f) {
        scale = (kHeadroom - unducked * kUnduckedShare) * kFullScale / ducked;
        if (scale > kFullScale) {
            scale = kFullScale;
        }
    }

    // Third pass: the gains on a 16383 scale through the master and fader factors, back to dB.
    for (std::int32_t i = 0; i < numChannels; ++i) {
        const auto at = static_cast<std::size_t>(i);
        const auto f = static_cast<std::uint16_t>(flags[at]);
        float& gain = gains[at];
        gain = (f & kAudioChannelUnduckable) != 0 ? gain * kFullScale : scale * gain;
        gain = ((f & kAudioChannelIsMusic) != 0 ? musicFader * musicMaster : effectsFader * effectsMaster) * gain;
        gain = ((f & kAudioChannelIsNotStream) != 0 ? nonStreamFader : streamFader) * gain;
        if (!access.Exists(i)) {
            continue;
        }
        const float db = gain == 0.0f ? kAudioVolumeSilence
                                      : pedphys::MulPow(Log10Extended(gain * kOneOverFullScale), kDecibelsPerDecade);
        access.SetVolume(i, db);
        access.SetFrequencyScalingFactor(i, frequencyFactors[at]);
    }
}

void AudioChannelTable::PauseAll(AudioChannelAccess& access) const {
    for (std::int32_t i = 0; i < numChannels; ++i) {
        access.SetFrequencyScalingFactor(i, 0.0f);
    }
}

void AudioChannelTable::Stop(std::int16_t channel, std::uint16_t slot, AudioChannelAccess& access) const {
    if (std::int32_t i = 0; Index(channel, slot, i) && access.Exists(i)) {
        access.Stop(i);
    }
}

// --- CAEAudioHardware ----------------------------------------------------------------------------

// m_aChannels as the channel table sees it: 0 is the streaming channel, the rest are static.
class AudioHardware::ChannelAccess final : public AudioChannelAccess {
public:
    explicit ChannelAccess(AudioHardware& hardware) : hardware_(hardware) {}
    bool Exists(std::int32_t index) const override {
        return index == 0 || (index > 0 && static_cast<std::size_t>(index) < hardware_.statics_.size());
    }
    std::int32_t PlayTime(std::int32_t index) override {
        return index == 0 ? hardware_.streaming_.GetPlayTime() : Static(index).GetPlayTime();
    }
    std::int32_t Length(std::int32_t index) override {
        // The streaming channel's length is the decoder's, -1 without one; a static channel's is
        // a 16-bit value sign-extended (0x4F0FA9).
        return index == 0 ? static_cast<std::int16_t>(hardware_.streaming_.GetLength())
                          : static_cast<std::int16_t>(Static(index).GetLength());
    }
    void SetVolume(std::int32_t index, float volumeDb) override {
        index == 0 ? hardware_.streaming_.SetVolume(volumeDb) : Static(index).SetVolume(volumeDb);
    }
    void SetFrequencyScalingFactor(std::int32_t index, float factor) override {
        index == 0 ? hardware_.streaming_.SetFrequencyScalingFactor(factor) : Static(index).SetFrequencyScalingFactor(factor);
    }
    void Stop(std::int32_t index) override { index == 0 ? hardware_.streaming_.Stop() : Static(index).Stop(); }
    void Play(std::int32_t index, std::int16_t position, std::uint16_t, float speed) override {
        if (index != 0) {
            Static(index).Play(position, speed);
        }
    }
    // The software channels take what they need of the flags from Play.
    void SetPlayFlags(std::int32_t, std::int32_t) override {}

private:
    AudioStaticChannel& Static(std::int32_t index) { return *hardware_.statics_[static_cast<std::size_t>(index)]; }
    AudioHardware& hardware_;
};

AudioHardware::AudioHardware() {
    // 0x4D83E0
    table_.volumes.fill(-1000.0f);
    virtualSlots_.fill(-1);
    virtualSounds_.fill(-1);
    virtualLengths_.fill(-1);
    virtualLoopTimes_.fill(-1);
    realTimeStart_ = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

AudioHardware::~AudioHardware() { Terminate(); }

void AudioHardware::SetRealTimeSource(std::function<std::uint64_t()> source) { realTime_ = std::move(source); }

std::uint64_t AudioHardware::RealTimeMs() const {
    // CAEAudioUtility::GetCurrentTimeInMS (0x4D9E80) counts from start-up.
    if (realTime_) {
        return realTime_();
    }
    const auto now = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    return now - realTimeStart_;
}

bool AudioHardware::Initialise(const AudioConfig& config, AudioFileSystem& files, std::uint16_t channelCount,
                               bool startStreamThread) {
    // 0x4D9930: the bank loader, one streaming channel and static channels up to the count, the
    // stream thread. The streaming channel's flags make it music in the secondary group that is
    // neither ducked nor louder than 0 dB.
    config_ = &config;
    files_ = &files;
    if (!bankLoader_.Initialise(config, files)) {
        return false;
    }
    table_.numChannels = std::min<std::uint16_t>(channelCount, kAudioMaxChannels);
    streaming_.lock_ = &mutex_;
    streaming_.realTime_ = [this] { return RealTimeMs(); };
    statics_.clear();
    statics_.push_back(nullptr);
    for (std::uint16_t i = 1; i < table_.numChannels; ++i) {
        statics_.push_back(std::make_unique<AudioStaticChannel>(i));
    }
    streaming_.SetVolume(kAudioVolumeSilence);
    table_.flags[0] = kAudioChannelSecondaryGroup | kAudioChannelUnduckable | kAudioChannelClampToNegative |
                      kAudioChannelIsMusic | kAudioChannelIsNotStream;
    streamThread_.Initialise(&streaming_, [this](std::int32_t trackId, bool userTrack) -> std::unique_ptr<AudioStreamDecoder> {
        if (userTrack) {
            // A user track opens through AEUserRadioTrackManager.LoadUserTrack instead of the banks.
            return userTrackLoader_ ? userTrackLoader_(trackId) : nullptr;
        }
        AudioStreamTrack track;
        if (!ReadStreamTrack(*files_, *config_, trackId, track)) {
            return nullptr;
        }
        return std::make_unique<VorbisStreamDecoder>(trackId, std::move(track.ogg));
    });
    if (startStreamThread) {
        streamThread_.Start();
        streamThreadRunning_ = true;
    }
    table_.numAvailable = table_.numChannels;
    initialised_ = true;
    return true;
}

void AudioHardware::Terminate() {
    initialised_ = false;
    streamThread_.Stop();
}

std::int16_t AudioHardware::AllocateChannels(std::uint16_t count) { return table_.Allocate(count); }

AudioStaticChannel* AudioHardware::Static(std::int16_t channel, std::uint16_t slot) {
    std::int32_t index = 0;
    if (!table_.Index(channel, slot, index) || index == 0 || static_cast<std::size_t>(index) >= statics_.size()) {
        return nullptr;
    }
    return statics_[static_cast<std::size_t>(index)].get();
}

void AudioHardware::PlaySound(std::int16_t channel, std::uint16_t slot, std::int16_t sound, std::int16_t bankSlot,
                              std::int16_t playPosition, AudioPlayFlags flags, float speed) {
    // 0x4D86B0
    std::lock_guard lock(mutex_);
    ChannelAccess access(*this);
    table_.PlaySound(channel, slot, playPosition, flags.bits, speed, access, [&](std::int32_t index) {
        std::uint32_t size = 0;
        std::uint16_t rate = 0;
        const std::int16_t* samples = bankLoader_.GetSoundBuffer(sound, bankSlot, size, rate);
        if (samples == nullptr || index == 0 || static_cast<std::size_t>(index) >= statics_.size()) {
            return false;
        }
        const auto loop = static_cast<std::int16_t>(bankLoader_.GetLoopOffset(sound, bankSlot));
        return statics_[static_cast<std::size_t>(index)]->SetAudioBuffer(samples, size, sound, bankSlot, loop, rate);
    });
}

void AudioHardware::GetChannelPlayTimes(std::int16_t channel, std::int16_t* playTimes) {
    std::lock_guard lock(mutex_);
    ChannelAccess access(*this);
    table_.GetPlayTimes(channel, playTimes, access);
}

void AudioHardware::SetChannelVolume(std::int16_t channel, std::uint16_t slot, float volume) {
    table_.SetVolume(channel, slot, volume);
}

void AudioHardware::SetChannelPosition(std::int16_t channel, std::uint16_t slot, const Vector3& position) {
    std::lock_guard lock(mutex_);
    if (AudioStaticChannel* target = Static(channel, slot)) {
        target->SetPosition(position);
    }
}

void AudioHardware::SetChannelFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor) {
    table_.SetFrequencyScalingFactor(channel, slot, factor);
}

void AudioHardware::SetChannelFlags(std::int16_t channel, std::uint16_t slot, std::int16_t flags) {
    table_.SetFlags(channel, slot, flags);
}

void AudioHardware::StopSound(std::int16_t channel, std::uint16_t slot) {
    std::lock_guard lock(mutex_);
    ChannelAccess access(*this);
    table_.Stop(channel, slot, access);
}

void AudioHardware::LoadSoundBank(std::int16_t bank, std::int16_t slot) {
    if (!disableEffectsLoading_) {
        bankLoader_.LoadSoundBank(bank, slot);
    }
}
bool AudioHardware::IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) const {
    return bankLoader_.IsSoundBankLoaded(bank, slot);
}
void AudioHardware::LoadSound(std::int16_t bank, std::int16_t sound, std::int16_t slot) {
    if (!disableEffectsLoading_) {
        bankLoader_.LoadSound(bank, sound, slot);
    }
}
bool AudioHardware::IsSoundLoaded(std::int16_t bank, std::int16_t sound, std::int16_t slot) const {
    return bankLoader_.IsSoundLoaded(bank, sound, slot);
}
float AudioHardware::GetSoundHeadroom(std::int16_t sound, std::int16_t slot) const {
    return bankLoader_.GetSoundHeadroom(sound, slot);
}

void AudioHardware::RequestVirtualChannelSoundInfo(std::uint16_t index, std::int16_t sound, std::int16_t slot) {
    if (index < kAudioMaxVirtualSounds) {
        virtualSlots_[index] = slot;
        virtualSounds_[index] = sound;
    }
}
void AudioHardware::GetVirtualChannelSoundLengths(std::int16_t* out) const {
    std::memcpy(out, virtualLengths_.data(), sizeof(virtualLengths_));
}
void AudioHardware::GetVirtualChannelSoundLoopStartTimes(std::int16_t* out) const {
    std::memcpy(out, virtualLoopTimes_.data(), sizeof(virtualLoopTimes_));
}

void AudioHardware::PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs,
                              std::uint8_t flags, bool userTrack, bool nextUserTrack) {
    playingTrackFlags_ = flags;
    streamThread_.PlayTrack(trackId, nextTrackId, startOffsetMs, static_cast<std::int8_t>(flags), userTrack, nextUserTrack);
}

void AudioHardware::StartTrackPlayback() {
    std::lock_guard lock(mutex_);
    streaming_.Play(0, static_cast<std::int8_t>(playingTrackFlags_), 1.0f);
}

void AudioHardware::StopTrack() { streamThread_.StopTrack(); }

std::int32_t AudioHardware::GetTrackPlayTime() { return streamThread_.GetTrackPlayTime(); }

void AudioHardware::SetBassSetting(AudioBassSetting setting, float gain) {
    std::lock_guard lock(mutex_);
    bassSetting_ = setting;
    bassGain_ = gain;
    streaming_.SetBassEQ(setting, gain);
}
void AudioHardware::EnableBassEq() {
    std::lock_guard lock(mutex_);
    streaming_.SetBassEQ(bassSetting_, bassGain_);
}
void AudioHardware::DisableBassEq() {
    std::lock_guard lock(mutex_);
    streaming_.SetBassEQ(AudioBassSetting::Normal, 0.f);
}

void AudioHardware::PauseAllSounds() {
    if (!initialised_) {
        return;
    }
    std::lock_guard lock(mutex_);
    ChannelAccess access(*this);
    table_.PauseAll(access);
}

void AudioHardware::ResumeAllSounds() {
    // 0x4D9630
    if (!initialised_) {
        return;
    }
    std::lock_guard lock(mutex_);
    ChannelAccess access(*this);
    table_.Rescale(access);
}

void AudioHardware::Service() {
    // 0x4D9870. Without EAX (every current Windows) there is no reverb update.
    std::lock_guard lock(mutex_);
    ChannelAccess access(*this);
    table_.Rescale(access);
    for (std::size_t i = 1; i < statics_.size(); ++i) {
        statics_[i]->SynchPlayback();
    }
    for (std::size_t i = 1; i < statics_.size(); ++i) {
        statics_[i]->Service();
    }
    bankLoader_.UpdateVirtualChannels(virtualSlots_.data(), virtualSounds_.data(), virtualLengths_.data(),
                                      virtualLoopTimes_.data());
    bankLoader_.Service();
}

void AudioHardware::Mix(float* out, std::uint32_t frames, std::uint32_t outputRate) {
    if (!initialised_ || outputRate == 0) {
        return;
    }
    std::lock_guard lock(mutex_);
    streaming_.Mix(out, frames, outputRate);
    for (std::size_t i = 1; i < statics_.size(); ++i) {
        statics_[i]->Mix(out, frames, outputRate);
    }
}

std::int32_t AudioHardware::PlayingStaticChannels() const {
    std::lock_guard lock(mutex_);
    std::int32_t count = 0;
    for (std::size_t i = 1; i < statics_.size(); ++i) {
        count += statics_[i]->IsSoundPlaying() ? 1 : 0;
    }
    return count;
}

void AudioHardware::ServiceStreamThreadForTests() {
    streamThread_.Service();
    std::lock_guard lock(mutex_);
    streaming_.Service();
}

const AudioStreamTrack* AudioHardware::TrackInfo(std::int32_t trackId) {
    std::lock_guard lock(trackInfoMutex_);
    if (!trackInfo_ || trackInfo_->trackId != trackId) {
        AudioStreamTrack track;
        if (!ReadStreamTrack(*files_, *config_, trackId, track, false)) {
            return nullptr;
        }
        trackInfo_ = std::move(track);
    }
    return &*trackInfo_;
}

}
