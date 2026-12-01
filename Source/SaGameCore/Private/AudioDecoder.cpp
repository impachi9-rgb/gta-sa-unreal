#include "AudioDecoder.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <malloc.h>
#endif

// stb_vorbis v1.22 (nothings/stb 1ee679ca2ef753a528db5ba6801e1067b40481b8), unmodified, kept in its
// own namespace so no C symbol of it leaks into the module.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4244 4245 4456 4457 4701 4702 4996 6011 6262 6385 6386)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wshadow"
#endif
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_STDIO
namespace sa::stbv {
#include "ThirdParty/stb_vorbis.inl"
}
#undef L
#undef R
#undef C
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace sa {

namespace {

stbv::stb_vorbis* Vorbis(void* handle) { return static_cast<stbv::stb_vorbis*>(handle); }

// FUN_00821B40 (the CRT's float-to-long): truncation toward zero of the x87 product.
std::int32_t MillisecondsOf(std::uint64_t frames, std::int32_t rate) {
    const double seconds = static_cast<double>(frames) / static_cast<double>(rate);
    return static_cast<std::int32_t>(seconds * 1000.0); // FMUL double [0x85A318] = 1000.0
}

}

VorbisStreamDecoder::VorbisStreamDecoder(std::int32_t trackId, std::vector<std::uint8_t> ogg, bool userTrack)
    : id_(trackId), bytes_(std::move(ogg)), isUserTrack_(userTrack) {}

VorbisStreamDecoder::~VorbisStreamDecoder() {
    // 0x5023F0: ov_clear and free the file handle when one was opened.
    if (stream_ != nullptr) {
        stbv::stb_vorbis_close(Vorbis(stream_));
        stream_ = nullptr;
    }
}

bool VorbisStreamDecoder::Initialise() {
    // 0x5024D0. ov_open_callbacks != 0 -> false. ov_info is kept and the ready byte set; a user
    // track then asks its own length through the vtable and below 7000 ms clears the ready byte
    // again before failing. The executable has no channel-count test here.
    const bool fitsInt = bytes_.size() <= static_cast<std::size_t>(INT_MAX);
    if (bytes_.empty() || !fitsInt) {
        return false;
    }
    int openError = 0;
    stream_ = stbv::stb_vorbis_open_memory(bytes_.data(), static_cast<int>(bytes_.size()), &openError, nullptr);
    if (stream_ == nullptr) {
        return false;
    }
    const stbv::stb_vorbis_info header = stbv::stb_vorbis_get_info(Vorbis(stream_));
    sourceChannels_ = header.channels;
    sampleRate_ = static_cast<std::int32_t>(header.sample_rate);
    totalFrames_ = stbv::stb_vorbis_stream_length_in_samples(Vorbis(stream_));
    ready_ = true;
    if (!isUserTrack_) {
        return true;
    }
    if (GetStreamLengthMs() >= 7000) {
        return true;
    }
    ready_ = false;
    return false;
}

std::size_t VorbisStreamDecoder::FillBuffer(void* destination, std::size_t size) {
    // 0x502470: ov_read(handle, dst + filled, size - filled, little endian, 2-byte words, signed)
    // until `size` bytes are in or a read returns < 1. The executable does not test the ready
    // byte here; without an open stream there is nothing to read, so the port returns 0.
    if (stream_ == nullptr) {
        return 0;
    }
    auto* samples = static_cast<std::int16_t*>(destination);
    const std::size_t wantFrames = size / 4;
    std::size_t filledFrames = 0;
    while (filledFrames < wantFrames) {
        const int room = static_cast<int>((wantFrames - filledFrames) * 2);
        const int frames =
            stbv::stb_vorbis_get_samples_short_interleaved(Vorbis(stream_), 2, samples + filledFrames * 2, room);
        if (frames < 1) {
            break;
        }
        filledFrames += static_cast<std::size_t>(frames);
    }
    frameCursor_ += filledFrames;
    return filledFrames * 4;
}

std::int32_t VorbisStreamDecoder::GetStreamLengthMs() {
    // 0x502610: ready ? ftol(ov_time_total(handle, -1) * 1000.0) : -1.
    if (!ready_ || sampleRate_ <= 0) {
        return -1;
    }
    return MillisecondsOf(totalFrames_, sampleRate_);
}

std::int32_t VorbisStreamDecoder::GetStreamPlayTimeMs() {
    // 0x502640: ready ? ftol(ov_time_tell(handle) * 1000.0) : -1. stb_vorbis loses its sample
    // offset after a seek in memory, so the decoder keeps the frame count itself.
    if (!ready_ || sampleRate_ <= 0) {
        return -1;
    }
    return MillisecondsOf(frameCursor_, sampleRate_);
}

void VorbisStreamDecoder::SetCursor(std::uint32_t positionMs) {
    // 0x502670: FILD of the unsigned position (+2^32 when the sign bit is set), FMUL by the float
    // 0.001 at 0x858CDC, FSTP to a double for ov_time_seek. The stream thread runs at the default
    // 53-bit precision, so this is one double product. ov_time_seek refuses a time at or past the
    // end (OV_EINVAL) and the executable ignores the result: the cursor stays where it was.
    if (!ready_) {
        return;
    }
    const double seconds = static_cast<double>(positionMs) * static_cast<double>(0.001f);
    const double frame = seconds * static_cast<double>(sampleRate_);
    if (seconds < 0.0 || frame >= static_cast<double>(totalFrames_)) {
        return;
    }
    const auto target = static_cast<std::uint64_t>(frame);
    stbv::stb_vorbis_seek(Vorbis(stream_), static_cast<unsigned int>(target));
    frameCursor_ = target;
}

std::int32_t VorbisStreamDecoder::GetSampleRate() {
    // 0x502560: ready ? vorbis_info.rate : -1.
    if (!ready_) {
        return -1;
    }
    return sampleRate_;
}

}
