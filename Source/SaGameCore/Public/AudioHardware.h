#pragma once

// The audio hardware layer of gta_sa.exe 1.0 US (CAEAudioHardware, CAEAudioChannel, CAEStaticChannel,
// CAEStreamingChannel, CAEStreamThread, CAEMP3BankLoader) over a software mixer. What it computes
// (the channel table, the ducking and volume pass, start positions, byte and millisecond
// conversions) is written from the executable and compared with it by
// tests/audio_hardware_comparison.cpp; the device side (DirectSound buffers, the smooth-fade and
// stream threads) follows the executable's behaviour as docs/notes/audio-hardware.ru.md describes.

#include "AudioData.h"
#include "AudioDecoder.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace sa {

constexpr float kAudioVolumeSilence = -100.0f;
constexpr std::int32_t kAudioMaxChannels = 64;
constexpr std::int32_t kAudioMaxVirtualSounds = 300;

// The time sources of the audio code: CTimer for the game thread, CAEAudioUtility::GetCurrentTimeInMS
// (a steady clock from start-up) for the hardware and stream threads.
struct AudioClock {
    std::uint32_t timeMs{};          // CTimer::m_snTimeInMilliseconds
    std::uint32_t timeMsPauseMode{}; // CTimer::m_snTimeInMillisecondsPauseMode
    std::uint32_t frameCounter{};    // CTimer::m_FrameCounter
    bool paused{};                   // CTimer::GetIsPaused
    bool slowMotion{};               // CTimer::GetIsSlowMotionActive
};

// The DirectSound channel flags of CAEAudioHardware::m_awChannelFlags.
enum AudioChannelFlags : std::int16_t {
    kAudioChannelSecondaryGroup = 0x01,
    kAudioChannelUnduckable = 0x02,
    kAudioChannelClampToNegative = 0x04,
    kAudioChannelIsMusic = 0x10,
    kAudioChannelIsNotStream = 0x20,
    kAudioChannelFadeNearEnd = 0x40,
    kAudioChannelSlowFadeout = 0x80,
};

// CAEAudioHardwarePlayFlags (16 bits).
struct AudioPlayFlags {
    std::uint16_t bits{};
    bool StartPercentage() const { return (bits & 0x8) != 0; }
    bool Pausable() const { return (bits & 0x200) != 0; }
};

enum class AudioBassSetting : std::int8_t { Normal = 0, Boost = 1, Cut = 2 };

// What the mixer does with a channel. A channel is DirectSound's buffer: 16-bit PCM played at a
// frequency, an attenuation in hundredths of a dB and, for 3D buffers, a listener-relative position.
// The executable's listener has roll-off and Doppler off, so DirectSound only pans.
class AudioMixVoice;

// CAEStaticChannel (0x4F0BD0..0x4F10D0) on a software buffer.
class SA_CORE_API AudioStaticChannel {
public:
    explicit AudioStaticChannel(std::uint16_t id) : id_(id) {}
    bool SetAudioBuffer(const std::int16_t* samples, std::uint32_t sizeBytes, std::int16_t soundId,
                        std::int16_t bankSlot, std::int16_t loopOffsetSamples, std::uint16_t frequency);
    void Play(std::int16_t timeMs, float frequencyScale);
    void SynchPlayback();
    void Service();
    void Stop();
    bool IsSoundPlaying() const;
    std::int16_t GetPlayTime() const;
    std::uint16_t GetLength() const;
    void SetVolume(float volume);
    void SetFrequencyScalingFactor(float factor);
    void SetPosition(const Vector3& position) { position_ = position; }

    // The mixer side, under AudioHardware's lock.
    void Mix(float* out, std::uint32_t frames, std::uint32_t outputRate);
    bool HasBuffer() const { return buffer_ != nullptr; }
    std::int16_t SoundId() const { return soundId_; }
    std::int16_t BankSlot() const { return bankSlot_; }

private:
    struct Buffer {
        std::vector<std::int16_t> intro; // samples before the loop start
        std::vector<std::int16_t> loop;  // looped samples, or the whole sound
        std::uint32_t totalBytes{};      // the DirectSound buffer size
        std::uint32_t introAt{};         // buffer offset of the intro
        bool looped{};
        bool introOverwritten{};
        bool playing{};
        double position{};               // buffer byte offset, fractional
        float volume{kAudioVolumeSilence};
        // Smooth fade (CAESmoothFadeThread::RequestFade).
        float fadeStart{}, fadeTarget{};
        float fadeLengthMs{};
        double fadeDoneMs{};
        bool fading{}, stopAfterFade{};
        std::int16_t Sample(std::uint32_t index) const;
    };
    friend class AudioHardware;
    static bool RequestFade(Buffer& buffer, float target, std::int16_t fadeTimeMs, bool stopAfter);
    static void SetBufferVolume(Buffer& buffer, float volume);
    static float CurrentVolume(const Buffer& buffer);
    static void MixBuffer(Buffer& buffer, float* out, std::uint32_t frames, std::uint32_t outputRate,
                          std::uint32_t frequency, const Vector3& position);
    std::uint32_t BytesToMs(std::uint32_t bytes) const;
    std::uint32_t MsToBytes(std::uint32_t ms) const;

    std::uint16_t id_;
    std::shared_ptr<Buffer> buffer_;
    std::vector<std::shared_ptr<Buffer>> released_; // stopped buffers still fading out
    std::uint32_t formatRate_{44100};       // m_WaveFormat.nSamplesPerSec
    std::uint32_t originalFrequency_{44100};
    std::uint32_t frequency_{44100};
    std::uint32_t lengthBytes_{};
    std::uint32_t loopStartBytes_{};
    float volume_{kAudioVolumeSilence};
    bool paused_{};
    bool shouldPlay_{};
    bool needFade_{};
    bool looped_{};
    std::int16_t soundId_{-1};
    std::int16_t bankSlot_{-1};
    Vector3 position_{};
};

// CAEStreamingChannel (0x4F1870..0x4F2550): a looping 2 x 0x60000-byte stereo buffer refilled
// a slot at a time by the stream thread.
enum class AudioStreamState : std::int32_t {
    Paused = -7,
    Stopped = -6,
    Stopping = -5,
    Finished = -4,
    Playing = -3,
    Ready = -2,
    Started = -1,
};

class SA_CORE_API AudioStreamingChannel {
public:
    static constexpr std::uint32_t kSlotBytes = 0x60000;

    AudioStreamingChannel();
    void PrepareStream(std::unique_ptr<AudioStreamDecoder> decoder, std::int8_t flags, bool needStop);
    void SetNextStream(std::unique_ptr<AudioStreamDecoder> decoder);
    void SetReady();
    void Play(std::int16_t startMs, std::int8_t flags, float frequencyScale);
    void Pause();
    void Stop();
    void Service();
    std::int32_t UpdatePlayTime();
    std::int32_t GetPlayTime(); // 0x4F19E0: 32 bits (the hardware's channel play times keep 16)
    std::uint16_t GetLength() const;
    std::int32_t GetPlayingTrackID() const;
    std::int32_t GetActiveTrackID() const;
    bool IsSoundPlaying() const;
    bool IsBufferPlaying() const;
    void SetVolume(float volume);
    void SetFrequencyScalingFactor(float factor);
    void SetBassEQ(AudioBassSetting setting, float gain);
    AudioStreamState State() const { return state_; }

    void Mix(float* out, std::uint32_t frames, std::uint32_t outputRate);

private:
    friend class AudioHardware;
    friend class AudioStreamThread;
    std::uint32_t FillBuffer(std::uint8_t* destination, std::uint32_t size);
    void FadeToSilence();
    void SetOriginalFrequency(std::uint32_t frequency);
    void UpdateEq();

    std::recursive_mutex* lock_{};  // the hardware's lock
    std::function<std::uint64_t()> realTime_;
    std::unique_ptr<AudioStreamDecoder> decoder_;
    std::unique_ptr<AudioStreamDecoder> nextDecoder_;
    std::int32_t decoderId_{-1};
    std::uint32_t decoderLengthMs_{0xFFFF};
    std::vector<std::uint8_t> ring_;     // the DirectSound buffer
    std::vector<std::uint8_t> scratch_;  // m_aBuffer
    double cursor_{};                    // play cursor in frames
    bool bufferPlaying_{};
    AudioStreamState state_{AudioStreamState::Stopped};
    std::uint32_t originalFrequency_{48000};
    std::uint32_t frequency_{48000};
    float volume_{kAudioVolumeSilence};
    bool loopTrack_{};
    bool needToFinish_{};
    bool silenced_{};
    bool needSwitch_{};
    bool shouldStop_{};
    std::uint8_t lastSlot_{};
    std::uint8_t lastWrittenSlot_{};
    std::int32_t stoppingFrames_{};
    std::int32_t playTime_{};
    std::int32_t streamPlayTimeMs_{};
    std::uint64_t lastUpdateTime_{};
    // Smooth fades of the streaming buffer.
    float fadeStart_{}, fadeTarget_{};
    float fadeLengthMs_{};
    double fadeDoneMs_{};
    bool fading_{}, stopAfterFade_{};
    float bufferVolume_{kAudioVolumeSilence}; // the DirectSound buffer's own volume
    bool RequestFade(float target, std::int16_t fadeTimeMs, bool stopAfter);
    float CurrentVolume() const;
    // The DirectSound parametric EQ of the bass setting, as two peaking biquads per channel.
    AudioBassSetting bass_{AudioBassSetting::Normal};
    float bassGain_{};
    struct Biquad {
        double b0{1}, b1{}, b2{}, a1{}, a2{};
        double z1[2]{}, z2[2]{};
    };
    std::array<Biquad, 2> eq_{};
    bool eqEnabled_{};
    std::uint32_t eqRate_{};
};

// CAEStreamThread (0x4F1230..0x4F1680): the worker that opens tracks and keeps the streaming
// channel filled. Start() runs it on its own thread with the executable's 5 ms + 100 ms cadence;
// tests call Service() directly.
class SA_CORE_API AudioStreamThread {
public:
    using DecoderFactory = std::function<std::unique_ptr<AudioStreamDecoder>(std::int32_t trackId, bool userTrack)>;

    void Initialise(AudioStreamingChannel* channel, DecoderFactory factory);
    void Start();
    void Stop();
    void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs, std::int8_t flags,
                   bool userTrack, bool nextUserTrack);
    void StopTrack() { stopRequest_ = true; }
    void Service();
    std::int32_t GetTrackPlayTime(); // 0x4F1530
    std::int32_t GetTrackLengthMs() const { return trackLengthMs_; }
    std::int32_t GetActiveTrackID() const { return activeTrackId_; }
    std::int32_t GetPlayingTrackID() const { return playingTrackId_; }
    ~AudioStreamThread();

private:
    void SaveStreamingState();

    AudioStreamingChannel* channel_{};
    DecoderFactory factory_;
    std::thread thread_;
    std::atomic<bool> threadActive_{};
    std::atomic<bool> stopRequest_{};
    std::atomic<bool> needsService_{};
    std::atomic<bool> preparingStream_{};
    std::uint32_t trackId_{};
    std::int32_t nextTrackId_{-1};
    std::uint32_t startOffsetMs_{};
    std::int8_t trackFlags_{};
    bool userTrack_{}, nextUserTrack_{};
    std::atomic<std::int32_t> playingTrackId_{-1};
    std::atomic<std::int32_t> playTime_{-6};
    std::atomic<std::int32_t> activeTrackId_{-1};
    std::atomic<std::int32_t> trackLengthMs_{-1};
};

// A bank slot as CAEBankLoader keeps it (CAEBankSlot).
struct AudioBankSlot {
    std::uint32_t offsetBytes{};
    std::uint32_t numBytes{};
    std::int16_t bank{-1};      // SND_BANK_UNK when empty
    std::int16_t numSounds{};   // -1: one sound only
    std::array<AudioSoundInfo, kAudioBankMaxSounds> sounds{};
};

// CAEMP3BankLoader (0x4DFE30..0x4E08F0): bank and single-sound requests into the 45 slots of one
// buffer, read through one CdStream channel. A read is started with AudioFileSystem::ReadAsync;
// while it runs the channel is busy (CdStreamGetStatus != 0) and Service leaves the requests that
// need the channel for a later pass. With the default file system a read ends at once and is
// taken on the next Service, as an idle channel reports it.
class SA_CORE_API AudioBankLoader {
public:
    bool Initialise(const AudioConfig& config, AudioFileSystem& files);
    void LoadSoundBank(std::int16_t bank, std::int16_t slot);
    void LoadSound(std::int16_t bank, std::int16_t sound, std::int16_t slot);
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) const;
    bool IsSoundLoaded(std::int16_t bank, std::int16_t sound, std::int16_t slot) const;
    float GetSoundHeadroom(std::int16_t sound, std::int16_t slot) const;
    const std::int16_t* GetSoundBuffer(std::int16_t sound, std::int16_t slot, std::uint32_t& size,
                                       std::uint16_t& sampleRate) const;
    std::int32_t GetLoopOffset(std::int16_t sound, std::int16_t slot) const;
    void UpdateVirtualChannels(const std::int16_t* slots, const std::int16_t* sounds, std::int16_t* lengths,
                               std::int16_t* loopStartTimes) const;
    void Service();
    // CdStreamSync on the channel: for the waits the executable spins without a frame
    // (CAudioEngine::InitialisePostLoading), so that a bounded wait cannot run out while a read
    // is still on another thread.
    void WaitForChannel() const;
    bool ChannelBusy() const { return channelRead_ && !channelRead_->Done(); }
    std::int32_t PendingRequests() const { return requestCount_; }
    const AudioBankSlot& Slot(std::int16_t slot) const { return slots_.at(static_cast<std::size_t>(slot)); }
    std::size_t SlotCount() const { return slots_.size(); }

private:
    enum class Status : std::uint32_t { Inactive, Requested, PendingRead, PendingLoadOneSound };
    struct Request {
        std::uint32_t offsetBytes{};
        std::uint32_t numBytes{};
        std::shared_ptr<AudioAsyncRead> read; // the read sectors' useful bytes
        Status status{Status::Inactive};
        std::int16_t bank{-1}, slot{-1}, sound{-1};
        std::uint8_t pak{};
    };
    void AddRequest(std::int16_t bank, std::int16_t slot, std::int16_t sound);
    bool Read(Request& request, std::uint32_t size);

    const AudioConfig* config_{};
    AudioFileSystem* files_{};
    bool initialised_{};
    std::vector<AudioBankSlot> slots_;
    std::vector<std::uint8_t> buffer_;
    std::array<Request, 50> requests_{};
    std::array<std::int16_t, 60> slotSound_{};
    std::int16_t nextOneSoundRequest_{};
    std::int16_t requestCount_{};
    std::int16_t nextRequest_{};
    bool channelBusy_{};
    std::shared_ptr<AudioAsyncRead> channelRead_; // the channel's last read
};

// CAEAudioUtility::ConvertFromBytesToMS (0x4D9EF0) and ConvertFromMSToBytes (0x4D9F40): bytes of
// 16-bit PCM at `rate` with `channels` channels to whole milliseconds and back (the latter rounded
// up to a whole frame by adding the remainder). Unsigned arguments, 32-bit results.
SA_CORE_API std::uint32_t AudioBytesToMs(std::uint32_t bytes, std::uint32_t rate, std::uint16_t channels);
SA_CORE_API std::uint32_t AudioMsToBytes(std::uint32_t ms, std::uint32_t rate, std::uint16_t channels);
// The frequency a channel's buffer gets for a scaling factor other than 0 (CAEAudioChannel::
// SetFrequencyScalingFactor 0x4D7D00, CAEStreamingChannel::SetFrequencyScalingFactor 0x4F2060):
// the original frequency times the factor, truncated and kept as 16 bits.
SA_CORE_API std::uint16_t AudioChannelFrequency(std::uint32_t original, float factor);

// What CAEAudioHardware asks of its channels (m_aChannels): index 0 is the streaming channel.
class AudioChannelAccess {
public:
    virtual ~AudioChannelAccess() = default;
    virtual bool Exists(std::int32_t index) const = 0;
    virtual std::int32_t PlayTime(std::int32_t index) = 0;  // virtual GetPlayTime (+0xC)
    virtual std::int32_t Length(std::int32_t index) = 0;    // virtual GetLength (+0x10)
    virtual void SetVolume(std::int32_t index, float volumeDb) = 0;  // CAEAudioChannel::SetVolume
    virtual void SetFrequencyScalingFactor(std::int32_t index, float factor) = 0;  // virtual (+0x20)
    virtual void Stop(std::int32_t index) = 0;  // virtual (+0x1C)
    virtual void Play(std::int32_t index, std::int16_t position, std::uint16_t playFlags, float speed) = 0;  // (+0x14)
    // CAEAudioChannel::m_nFlags, which PlaySound sets to the play flags (0x4D87FD).
    virtual void SetPlayFlags(std::int32_t index, std::int32_t playFlags) = 0;
};

// The channel table of CAEAudioHardware: handles of consecutive channels given out to the sound
// manager, each channel's flags, volume, gain and frequency factor, and the ducking that keeps
// the loudest sound at full level. Written from 0x4D8820..0x4D8990, 0x4D9500..0x4D95B0 and
// 0x5B9340 and checked against them (tests/audio_hardware_comparison.cpp).
struct SA_CORE_API AudioChannelTable {
    std::uint16_t numChannels{};
    std::uint16_t numAvailable{};
    std::array<std::int16_t, kAudioMaxChannels> flags{};
    std::array<std::uint16_t, kAudioMaxChannels> soundsInSlot{};
    std::array<float, kAudioMaxChannels> volumes{};
    std::array<float, kAudioMaxChannels> gains{};
    std::array<float, kAudioMaxChannels> frequencyFactors{};
    float musicMaster{1.f}, effectsMaster{1.f}, musicFader{1.f}, effectsFader{1.f};
    float nonStreamFader{1.f}, streamFader{1.f};
    // The loudest volumes of the last pass and whether their sounds fade out slowly.
    float lastSecondaryMax{}, lastGlobalMax{};
    bool lastSecondarySlow{}, lastGlobalSlow{};

    // 0x5B9340: the first free run of `count` channels, or -1.
    std::int16_t Allocate(std::uint16_t count);
    // The table index of a handle's slot, when the handle is valid and has that slot.
    bool Index(std::int16_t channel, std::uint16_t slot, std::int32_t& index) const;
    void SetVolume(std::int16_t channel, std::uint16_t slot, float volume);
    void SetFlags(std::int16_t channel, std::uint16_t slot, std::int16_t value);
    void SetFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor);
    // 0x4D8820. The executable fills one entry fewer than the handle has slots: the last slot's
    // play time is never refreshed. A handle without slots is not allowed (the count wraps).
    void GetPlayTimes(std::int16_t channel, std::int16_t* playTimes, AudioChannelAccess& access) const;
    // The start position PlaySound passes to Play (0x4D8756..0x4D87AD): a negative request is 0, a
    // percentage (flag 8) becomes floor(percent * 0.01 * length), and the result is at most the length.
    static std::int16_t StartPosition(std::int16_t requested, std::uint16_t playFlags, std::int32_t length);
    // 0x4D86B0 after the bank loader: `load` gives the slot's channel its sound (false when the
    // sound is not loaded or the buffer cannot be made), then the channel plays from the start
    // position and the play flags become the slot's flags.
    void PlaySound(std::int16_t channel, std::uint16_t slot, std::int16_t requested, std::uint16_t playFlags,
                   float speed, AudioChannelAccess& access, const std::function<bool(std::int32_t index)>& load);
    // 0x4D8990: the volume pass of Service and ResumeAllSounds.
    void Rescale(AudioChannelAccess& access);
    // 0x4D95F0
    void PauseAll(AudioChannelAccess& access) const;
    // 0x4D88E0
    void Stop(std::int16_t channel, std::uint16_t slot, AudioChannelAccess& access) const;
};

// CAEAudioHardware (0x4D83E0..0x4D9930) over the software channels. Channel 0 is the streaming
// channel; the executable creates 48 channels when the device offers fewer than 24 free hardware
// 3D buffers, as every current Windows audio stack does.
class SA_CORE_API AudioHardware {
public:
    AudioHardware();
    ~AudioHardware();

    // channelCount: 48, as the executable picks without hardware 3D buffers.
    bool Initialise(const AudioConfig& config, AudioFileSystem& files, std::uint16_t channelCount = 48,
                    bool startStreamThread = true);
    void Terminate();
    void SetClock(const AudioClock& clock) { clock_ = clock; }
    void SetRealTimeSource(std::function<std::uint64_t()> source);
    std::uint64_t RealTimeMs() const;

    std::int16_t AllocateChannels(std::uint16_t count);
    std::uint16_t GetNumAvailableChannels() const { return table_.numAvailable; }
    void PlaySound(std::int16_t channel, std::uint16_t slot, std::int16_t sound, std::int16_t bankSlot,
                   std::int16_t playPosition, AudioPlayFlags flags, float speed);
    void GetChannelPlayTimes(std::int16_t channel, std::int16_t* playTimes);
    void SetChannelVolume(std::int16_t channel, std::uint16_t slot, float volume);
    void SetChannelPosition(std::int16_t channel, std::uint16_t slot, const Vector3& position);
    void SetChannelFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor);
    void SetChannelFlags(std::int16_t channel, std::uint16_t slot, std::int16_t flags);
    void StopSound(std::int16_t channel, std::uint16_t slot);

    void LoadSoundBank(std::int16_t bank, std::int16_t slot);
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) const;
    void LoadSound(std::int16_t bank, std::int16_t sound, std::int16_t slot);
    bool IsSoundLoaded(std::int16_t bank, std::int16_t sound, std::int16_t slot) const;
    float GetSoundHeadroom(std::int16_t sound, std::int16_t slot) const;
    void EnableEffectsLoading() { disableEffectsLoading_ = false; }
    void DisableEffectsLoading() { disableEffectsLoading_ = true; }

    void RequestVirtualChannelSoundInfo(std::uint16_t index, std::int16_t sound, std::int16_t slot);
    void GetVirtualChannelSoundLengths(std::int16_t* out) const;
    void GetVirtualChannelSoundLoopStartTimes(std::int16_t* out) const;

    void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs, std::uint8_t flags,
                   bool userTrack, bool nextUserTrack);
    void StartTrackPlayback();
    void StopTrack();
    std::int32_t GetTrackPlayTime();
    std::int32_t GetTrackLengthMs() const { return streamThread_.GetTrackLengthMs(); }
    std::int32_t GetActiveTrackID() const { return streamThread_.GetActiveTrackID(); }
    std::int32_t GetPlayingTrackID() const { return streamThread_.GetPlayingTrackID(); }
    void SetBassSetting(AudioBassSetting setting, float gain);
    void EnableBassEq();
    void DisableBassEq();

    void SetMusicMasterScalingFactor(float f) { table_.musicMaster = f; }
    void SetEffectsMasterScalingFactor(float f) { table_.effectsMaster = f; }
    void SetMusicFaderScalingFactor(float f) { table_.musicFader = f; }
    void SetEffectsFaderScalingFactor(float f) { table_.effectsFader = f; }
    void SetStreamFaderScalingFactor(float f) { table_.streamFader = f; }
    void SetNonStreamFaderScalingFactor(float f) { table_.nonStreamFader = f; }
    float GetMusicMasterScalingFactor() const { return table_.musicMaster; }
    float GetEffectsMasterScalingFactor() const { return table_.effectsMaster; }
    float GetEffectsFaderScalingFactor() const { return table_.effectsFader; }

    void PauseAllSounds();
    void ResumeAllSounds();
    void Service();

    // Mixes every channel into 32-bit float interleaved stereo; safe to call from the host's audio
    // thread. Adds to out, which the caller clears.
    void Mix(float* out, std::uint32_t frames, std::uint32_t outputRate);

    const AudioBankLoader& BankLoader() const { return bankLoader_; }
    // AudioBankLoader::WaitForChannel, for the waits without frames.
    void WaitForBankReads() const { bankLoader_.WaitForChannel(); }
    const AudioConfig* Config() const { return config_; }
    AudioFileSystem* Files() const { return files_; }
    std::uint16_t NumChannels() const { return table_.numChannels; }
    float ChannelVolume(std::int32_t index) const { return table_.volumes[static_cast<std::size_t>(index)]; }
    const AudioChannelTable& Channels() const { return table_; }
    std::int32_t PlayingStaticChannels() const;
    const AudioStreamTrack* TrackInfo(std::int32_t trackId);
    // One pass of the stream thread's loop, for hosts and tests that run without the thread.
    void ServiceStreamThreadForTests();
    bool StreamThreadRunning() const { return streamThreadRunning_; }
    // CAEStreamThread opens a user track with AEUserRadioTrackManager.LoadUserTrack (0x4F35F0);
    // called on the stream thread. Without one, user tracks do not open.
    void SetUserTrackLoader(std::function<std::unique_ptr<AudioStreamDecoder>(std::int32_t)> loader) {
        userTrackLoader_ = std::move(loader);
    }

private:
    class ChannelAccess;
    AudioStaticChannel* Static(std::int16_t channel, std::uint16_t slot);

    mutable std::recursive_mutex mutex_;
    std::function<std::uint64_t()> realTime_;
    std::function<std::unique_ptr<AudioStreamDecoder>(std::int32_t)> userTrackLoader_;
    std::uint64_t realTimeStart_{};
    AudioClock clock_{};
    const AudioConfig* config_{};
    AudioFileSystem* files_{};
    bool initialised_{};
    bool disableEffectsLoading_{};
    AudioChannelTable table_;
    std::array<std::int16_t, kAudioMaxVirtualSounds> virtualSlots_{};
    std::array<std::int16_t, kAudioMaxVirtualSounds> virtualSounds_{};
    std::array<std::int16_t, kAudioMaxVirtualSounds> virtualLoopTimes_{};
    std::array<std::int16_t, kAudioMaxVirtualSounds> virtualLengths_{};
    AudioBassSetting bassSetting_{};
    float bassGain_{};
    std::uint8_t playingTrackFlags_{};
    AudioBankLoader bankLoader_;
    AudioStreamingChannel streaming_;
    std::vector<std::unique_ptr<AudioStaticChannel>> statics_; // index 1..numChannels-1
    AudioStreamThread streamThread_;
    bool streamThreadRunning_{};
    std::mutex trackInfoMutex_;
    std::optional<AudioStreamTrack> trackInfo_;
};

// The camera-space panning of DirectSound's software 3D buffers for a listener at the origin facing
// +y with +x to the right: constant-power left/right gains from the azimuth.
SA_CORE_API void AudioPanGains(const Vector3& position, float& left, float& right);

}
