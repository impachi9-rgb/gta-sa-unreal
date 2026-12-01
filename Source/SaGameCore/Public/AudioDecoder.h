#pragma once

#include "SaCoreExport.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace sa {

// A source of 16-bit interleaved stereo PCM for a streaming channel. Times are milliseconds; a
// decoder that has not been opened answers -1. Slot order of the executable's decoder vtable
// (0x862D70): Initialise, FillBuffer, length, play time, cursor, sample rate, track id.
class SA_CORE_API AudioStreamDecoder {
public:
    virtual ~AudioStreamDecoder() = default;
    virtual bool Initialise() = 0;
    // Writes up to `size` bytes and returns how many; fewer means the stream has ended.
    virtual std::size_t FillBuffer(void* destination, std::size_t size) = 0;
    virtual std::int32_t GetStreamLengthMs() = 0;
    virtual std::int32_t GetStreamPlayTimeMs() = 0;
    virtual void SetCursor(std::uint32_t positionMs) = 0;
    virtual std::int32_t GetSampleRate() = 0;
    virtual std::int32_t GetStreamID() = 0;
};

// The Ogg Vorbis decoder of the executable (constructor 0x5026B0, methods 0x502460..0x502670),
// reading a decrypted track from memory. gta_sa.exe calls libvorbisfile; the port decodes with
// stb_vorbis (THIRD_PARTY_NOTICES.md), so samples can differ in the last bits. Lengths, the
// cursor and the 7-second floor for user tracks are computed as the executable computes them.
// docs/notes/audio.ru.md lists the one difference: the port always asks for stereo output.
class SA_CORE_API VorbisStreamDecoder final : public AudioStreamDecoder {
public:
    VorbisStreamDecoder(std::int32_t trackId, std::vector<std::uint8_t> ogg, bool userTrack = false);
    ~VorbisStreamDecoder() override;
    bool Initialise() override;
    std::size_t FillBuffer(void* destination, std::size_t size) override;
    std::int32_t GetStreamLengthMs() override;
    std::int32_t GetStreamPlayTimeMs() override;
    void SetCursor(std::uint32_t positionMs) override;
    std::int32_t GetSampleRate() override;
    std::int32_t GetStreamID() override { return id_; }
    std::int32_t Channels() const { return sourceChannels_; }
    std::uint64_t LengthInSamples() const { return totalFrames_; }

private:
    std::int32_t id_;
    std::vector<std::uint8_t> bytes_;
    bool isUserTrack_;
    void* stream_{};             // the open stb_vorbis handle
    bool ready_{};               // byte +0x1C of the executable's decoder
    std::int32_t sourceChannels_{};
    std::int32_t sampleRate_{};
    std::uint64_t totalFrames_{};
    std::uint64_t frameCursor_{}; // what ov_time_tell reports: last seek target plus frames read
};

}
