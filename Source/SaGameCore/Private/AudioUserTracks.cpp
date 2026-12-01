#include "AudioUserTracks.h"

#include "AudioSoundManager.h"

#include <cstring>
#include <fstream>
#include <iterator>

// CAEUserRadioTrackManager and CAEWaveDecoder of gta_sa.exe 1.0 US (docs/notes/radio.ru.md).
namespace sa {

namespace {

std::optional<std::vector<std::uint8_t>> ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::uint32_t U32(const std::vector<std::uint8_t>& b, std::size_t at) {
    std::uint32_t v{};
    std::memcpy(&v, b.data() + at, 4);
    return v;
}

std::uint16_t U16(const std::vector<std::uint8_t>& b, std::size_t at) {
    std::uint16_t v{};
    std::memcpy(&v, b.data() + at, 2);
    return v;
}

// FILD of a dword the executable treats as unsigned (FADD 2^32 when negative, 0x858C54). The value
// loads exactly; each later x87 operation rounds to 24 bits (PC=24 under RenderWare), which the
// float operations below do.
float Unsigned(std::uint32_t value) { return static_cast<float>(static_cast<double>(value)); }

// _ftol (0x821B40) under the x87 control word RenderWare leaves: truncation toward zero.
std::int32_t Ftol(float value) { return static_cast<std::int32_t>(value); }

} // namespace

WaveStreamDecoder::WaveStreamDecoder(std::int32_t trackId, std::vector<std::uint8_t> file)
    : trackId_(trackId), file_(std::move(file)) {}

bool WaveStreamDecoder::Initialise() {
    // 0x5032B0: the 44-byte header is read through the stream; 16 bits and two channels, then at
    // least 7 s long.
    initialised_ = false;
    if (file_.size() < 0x2C) {
        return false;
    }
    position_ = 0x2C;
    sampleRate_ = U32(file_, 0x18);
    dataSize_ = U32(file_, 0x28);
    if (U16(file_, 0x22) != 16 || U16(file_, 0x16) != 2) {
        return false;
    }
    initialised_ = true;
    if (GetStreamLengthMs() < 7000) {
        initialised_ = false;
    }
    return initialised_;
}

std::size_t WaveStreamDecoder::FillBuffer(void* destination, std::size_t size) {
    // 0x5032A0: CAEDataStream::FillBuffer, the file's bytes from the position on.
    if (position_ >= file_.size()) {
        return 0;
    }
    const std::size_t n = std::min(size, file_.size() - position_);
    std::memcpy(destination, file_.data() + position_, n);
    position_ += n;
    return n;
}

std::int32_t WaveStreamDecoder::GetStreamLengthMs() {
    // 0x503310: data size / (rate * 4) * 1000.
    if (!initialised_) {
        return -1;
    }
    return Ftol(Unsigned(dataSize_) / Unsigned(sampleRate_ << 2) * 1000.0f);
}

std::int32_t WaveStreamDecoder::GetStreamPlayTimeMs() {
    // 0x503360: (position - 44) / (rate * 4) * 1000.
    if (!initialised_) {
        return -1;
    }
    const auto played = static_cast<std::uint32_t>(position_) - 0x2Cu;
    return Ftol(Unsigned(played) / Unsigned(sampleRate_ << 2) * 1000.0f);
}

void WaveStreamDecoder::SetCursor(std::uint32_t positionMs) {
    // 0x5033C0: ms * 0.001 * (rate * 4) + 44, then n + n % 2 (an odd byte position goes up).
    if (!initialised_) {
        return;
    }
    const float bytes = Unsigned(positionMs) * 0.001f * Unsigned(sampleRate_ << 2) + 44.0f;
    const std::int32_t n = Ftol(bytes);
    const std::int32_t even = n + n % 2;
    position_ = static_cast<std::size_t>(static_cast<std::uint32_t>(even));
}

std::int32_t WaveStreamDecoder::GetSampleRate() { return static_cast<std::int32_t>(sampleRate_); }

bool AudioUserTrackManager::Initialise(const std::filesystem::path& directory) {
    // 0x4F35B0 / 0x4F2FD0. CFileMgr::SetDirMyDocuments: the user files the host names.
    directory_ = directory;
    pathOf_ = nullptr;
    tracks_.clear();
    count_ = 0;
    loaded_ = false;
    const auto file = ReadFile(directory / "sa-utrax.dat");
    if (!file || file->empty()) {
        return false;
    }
    count_ = static_cast<std::uint16_t>(file->size() / 12);
    for (std::size_t at = 0; at + 12 <= file->size(); at += 12) {
        tracks_.push_back({U32(*file, at), U32(*file, at + 4), static_cast<std::int32_t>(U32(*file, at + 8))});
    }
    loaded_ = true;
    return true;
}

void AudioUserTrackManager::InitialiseForTests(std::vector<Track> tracks,
                                               std::function<std::optional<std::string>(std::int32_t)> pathOf) {
    tracks_ = std::move(tracks);
    pathOf_ = std::move(pathOf);
    count_ = static_cast<std::uint16_t>(tracks_.size());
    loaded_ = !tracks_.empty();
}

void AudioUserTrackManager::SetUserTrackIndex(std::int32_t index) {
    // 0x4F3340
    if (index != -1) {
        trackIndex_ = index;
    }
}

std::int32_t AudioUserTrackManager::SelectUserTrackIndex(CrtRandom& random) {
    // 0x4F3250. The mode is a signed byte; mode 2 counts on as unsigned (-1 + 1 is track 0).
    if (count_ == 0 || playMode_ < 0) {
        return -1;
    }
    if (playMode_ < user_track_mode::kSequential) {
        std::int32_t index;
        do {
            index = AudioRandomInt(random, 0, count_ - 1);
            if (count_ < 2) {
                break;
            }
        } while (index == trackIndex_);
        trackIndex_ = index;
        return index;
    }
    if (playMode_ == user_track_mode::kSequential) {
        trackIndex_ = static_cast<std::int32_t>((static_cast<std::uint32_t>(trackIndex_) + 1u) % count_);
        return trackIndex_;
    }
    return -1;
}

std::optional<std::string> AudioUserTrackManager::GetTrackPath(std::int32_t trackId) const {
    // 0x4F3050
    if (trackId >= static_cast<std::int32_t>(count_) || trackId < 0 ||
        static_cast<std::size_t>(trackId) >= tracks_.size()) {
        return std::nullopt;
    }
    if (pathOf_) {
        return pathOf_(trackId);
    }
    std::ifstream in(directory_ / "sa-ufiles.dat", std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    const Track& t = tracks_[static_cast<std::size_t>(trackId)];
    std::string path(t.pathLength, '\0');
    in.seekg(t.pathOffset);
    in.read(path.data(), static_cast<std::streamsize>(t.pathLength));
    path.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
    // The executable terminates the buffer after pathLength bytes; a shorter read leaves zeros.
    if (const auto zero = path.find('\0'); zero != std::string::npos) {
        path.resize(zero);
    }
    return path;
}

std::unique_ptr<AudioStreamDecoder> AudioUserTrackManager::LoadUserTrack(std::int32_t trackId) {
    // 0x4F35F0
    if (!loaded_ || trackId < 0 || trackId >= static_cast<std::int32_t>(count_) ||
        static_cast<std::size_t>(trackId) >= tracks_.size()) {
        return nullptr;
    }
    const std::int32_t type = tracks_[static_cast<std::size_t>(trackId)].fileType;
    if (type < 0 || static_cast<std::size_t>(type) >= decoders_.size() || !decoders_[static_cast<std::size_t>(type)]) {
        if ((type == user_track_type::kWma || type == user_track_type::kQuickTime) && !loggedUnsupported_ &&
            notPortedLog) {
            loggedUnsupported_ = true;
            notPortedLog(type == user_track_type::kWma
                             ? "user track: CAEWMADecoder is not ported, WMA/WMV tracks are skipped"
                             : "user track: CAEMFDecoder is not ported, MP3/AAC/M4A/MOV tracks are skipped");
        }
        return nullptr;
    }
    const auto path = GetTrackPath(trackId);
    if (!path) {
        return nullptr;
    }
    // CAEDataStream (0x4DC620) opens the file as it is: user tracks are not encrypted.
    auto bytes = ReadFile(std::filesystem::path(*path));
    if (!bytes) {
        return nullptr;
    }
    if (type == user_track_type::kVorbis) {
        return std::make_unique<VorbisStreamDecoder>(trackId, std::move(*bytes), true);
    }
    return std::make_unique<WaveStreamDecoder>(trackId, std::move(*bytes));
}

}
