#pragma once

#include "AudioDecoder.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace sa {

class CrtRandom;

// eAudioFileType: the decoder a user track needs (GetAudioFileType 0x4F31F0, extension table at
// 0x8CBB28: .ogg 1, .mp3 4, .wav 2, .wma 3, .wmv 3, .aac 4, .m4a 4, .mov 4).
namespace user_track_type {
constexpr std::int32_t kUnknown = 0, kVorbis = 1, kWave = 2, kWma = 3, kQuickTime = 4;
}

// eRadioMode, CMenuManager::m_nRadioMode (0xBA67F8): how the user track station picks tracks.
namespace user_track_mode {
constexpr std::int8_t kRadio = 0, kRandom = 1, kSequential = 2;
}

// CAEWaveDecoder (0x503250..0x5033C0) over a file held in memory: a canonical 44-byte RIFF header
// of 16-bit stereo PCM (the executable checks only the bits and the channels), then the bytes after
// the header as they are. Lengths and cursors are the executable's x87 single-precision sums.
class SA_CORE_API WaveStreamDecoder final : public AudioStreamDecoder {
public:
    WaveStreamDecoder(std::int32_t trackId, std::vector<std::uint8_t> file);
    bool Initialise() override;
    std::size_t FillBuffer(void* destination, std::size_t size) override;
    std::int32_t GetStreamLengthMs() override;
    std::int32_t GetStreamPlayTimeMs() override;
    void SetCursor(std::uint32_t positionMs) override;
    std::int32_t GetSampleRate() override;
    std::int32_t GetStreamID() override { return trackId_; }

private:
    std::int32_t trackId_;
    std::vector<std::uint8_t> file_;
    std::size_t position_{}; // CAEDataStream's position in the file
    bool initialised_{};
    std::uint32_t sampleRate_{};
    std::uint32_t dataSize_{};
};

// CAEUserRadioTrackManager (0x4F2FB0..0x4F4BA0, the object at 0xB6B970) as far as playing goes: the
// list of user tracks CAEUserRadioTrackManager::ScanUserTracks left in the user files
// (sa-utrax.dat: 12 bytes a track, the offset and length of its path in sa-ufiles.dat and its file
// type), the track the station picks next, and the decoder that plays it. The scan itself (which
// writes both files) is not ported: the host reads the files a scan of the original left.
class SA_CORE_API AudioUserTrackManager {
public:
    struct Track {
        std::uint32_t pathOffset{}; // tUserTracksInfo::startUfilesPath
        std::uint32_t pathLength{};
        std::int32_t fileType{};    // user_track_type
    };

    // Initialise (0x4F35B0) and ReadUserTracks (0x4F2FD0): the tracks of directory's sa-utrax.dat;
    // returns whether any were read (m_bUserTracksLoaded).
    bool Initialise(const std::filesystem::path& directory);
    // The same over tracks given here (tests); paths come from pathOf instead of sa-ufiles.dat.
    void InitialiseForTests(std::vector<Track> tracks, std::function<std::optional<std::string>(std::int32_t)> pathOf);

    bool Loaded() const { return loaded_; }
    // m_nUserTracksCount: the file's size / 12, truncated to 16 bits as the executable stores it.
    std::uint16_t Count() const { return count_; }
    const std::vector<Track>& Tracks() const { return tracks_; }

    // CMenuManager::m_nRadioMode (0xBA67F8) and m_nUserTrackIndex (0xBA67F4), both in gta_sa.set.
    std::int8_t PlayMode() const { return playMode_; } // GetUserTrackPlayMode (0x4F3330)
    void SetPlayMode(std::int8_t mode) { playMode_ = mode; }
    std::int32_t TrackIndex() const { return trackIndex_; }
    void SetUserTrackIndex(std::int32_t index); // 0x4F3340: -1 leaves the index as it is
    void RestoreTrackIndex(std::int32_t index) { trackIndex_ = index; }

    // SelectUserTrackIndex (0x4F3250): a random track other than the last one in modes 0 and 1, the
    // next one in mode 2; -1 with no tracks or another mode.
    std::int32_t SelectUserTrackIndex(CrtRandom& random);
    // GetTrackPath (0x4F3050): the path a track's entry names in sa-ufiles.dat.
    std::optional<std::string> GetTrackPath(std::int32_t trackId) const;
    // LoadUserTrack (0x4F35F0): the decoder of a track whose type has one, or null. Vorbis and wave
    // files decode; WMA (CAEWMADecoder) and QuickTime/Media Foundation (CAEMFDecoder) are not
    // ported, so their tracks are refused as the executable refuses them without those libraries.
    std::unique_ptr<AudioStreamDecoder> LoadUserTrack(std::int32_t trackId);

    // Told once, the first time a track of a type with no ported decoder is refused.
    std::function<void(const std::string&)> notPortedLog;

private:
    std::filesystem::path directory_;
    std::vector<Track> tracks_;
    std::function<std::optional<std::string>(std::int32_t)> pathOf_;
    bool loaded_{};
    std::uint16_t count_{};
    std::int8_t playMode_{user_track_mode::kRadio};
    std::int32_t trackIndex_{};
    // m_baDecodersSupported by user_track_type.
    std::array<bool, 8> decoders_{false, true, true, false, false, false, false, false};
    bool loggedUnsupported_{};
};

}
