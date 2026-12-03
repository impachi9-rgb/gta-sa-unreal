#pragma once

#include "SaCoreExport.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace sa {

// The player's audio files as gta_sa.exe 1.0 US reads them from AUDIO\CONFIG, AUDIO\SFX and
// AUDIO\STREAMS. Nothing here is shipped: the host points the file system at the player's
// installation and every table is parsed from the bytes found there.

// BankLkup.dat (0x4DFBD0): one 12-byte record per bank.
struct AudioBankLookup {
    std::uint8_t pakFile{};   // index into PakFiles.dat
    std::uint32_t offset{};   // byte offset of the bank header in the pack
    std::uint32_t numBytes{}; // sample bytes after the 0x12C4-byte header
};

// One 12-byte sound record of a bank header.
struct AudioSoundInfo {
    std::uint32_t offset{};       // byte offset of the samples after the header
    std::int32_t loopStart{-1};   // in samples; -1 plays once
    std::uint16_t sampleRate{};
    std::int16_t headroom{};      // hundredths of a dB
};

constexpr std::size_t kAudioBankMaxSounds = 400;
constexpr std::size_t kAudioBankHeaderSize = 0x12C4; // int16 count, 2 pad bytes, 400 records of 12

// TrakLkup.dat (0x4E09F0): 12 bytes per stream track. At `offset` in the pack lies a 0x1F84-byte
// header of 1000 beat records {time, key} and a trailer; the Ogg Vorbis data follows it.
struct AudioTrackLookup {
    std::uint8_t pack{};
    std::uint32_t offset{};
    std::uint32_t numBytes{};
};

constexpr std::uint32_t kAudioTrackInfoSize = 0x1F84;

struct AudioBeat {
    std::uint32_t time{};
    std::uint32_t key{};
};

// The config tables of AUDIO\CONFIG as the executable keeps them in memory.
struct AudioConfig {
    std::vector<AudioBankLookup> banks;         // BankLkup.dat
    std::vector<std::uint32_t> slotSizes;       // BankSlot.dat: NumBytes of each slot
    std::vector<std::uint32_t> slotOffsets;     // CalculateBankSlotsInfosOffsets (0x4DFBA0)
    std::vector<std::string> sfxPaks;           // PakFiles.dat base names (12 bytes each)
    std::vector<std::string> streamPacks;       // StrmPaks.dat (16 bytes each)
    std::vector<AudioTrackLookup> tracks;       // TrakLkup.dat
    std::vector<std::int8_t> eventVolumes;      // EventVol.dat, 45401 bytes read

    std::uint32_t SlotBufferSize() const;
};

SA_CORE_API bool ParseBankLookup(std::span<const std::uint8_t> file, std::vector<AudioBankLookup>& out);
SA_CORE_API bool ParseBankSlots(std::span<const std::uint8_t> file, std::vector<std::uint32_t>& sizes,
                                std::vector<std::uint32_t>& offsets);
SA_CORE_API bool ParsePakFiles(std::span<const std::uint8_t> file, std::vector<std::string>& out);
SA_CORE_API bool ParseStreamPacks(std::span<const std::uint8_t> file, std::vector<std::string>& out);
SA_CORE_API bool ParseTrackLookup(std::span<const std::uint8_t> file, std::vector<AudioTrackLookup>& out);
SA_CORE_API bool ParseEventVolumes(std::span<const std::uint8_t> file, std::vector<std::int8_t>& out);

// Reads the 0x12C4-byte bank header: the sound count and the 400 items.
SA_CORE_API bool ParseBankHeader(std::span<const std::uint8_t> header, std::int16_t& numSounds,
                                 std::array<AudioSoundInfo, kAudioBankMaxSounds>& sounds);

// Stream pack decryption (key built by 0x4F1750, applied by 0x4F17D0): XOR with a 16-byte key
// indexed by the low four bits of the byte's position in the file.
SA_CORE_API void TransformStreamBuffer(std::span<std::uint8_t> buffer, std::uint64_t filePosition);

// One read on the bank loader's CdStream channel (CdStreamRead 0x406A20, CdStreamGetStatus
// 0x406460): the buffer and the result belong to the read, so a request that is reused while its
// read runs cannot free the memory being written. `done` turns true once data and got are final.
struct AudioAsyncRead {
    std::vector<std::uint8_t> data;
    std::int64_t got{-1};
    std::atomic<bool> done{false};

    void Finish(std::int64_t bytes) {
        got = bytes;
        done.store(true, std::memory_order_release);
        done.notify_all();
    }
    bool Done() const { return done.load(std::memory_order_acquire); }
    // CdStreamSync (0x406460's blocking twin): waits until the read has finished.
    void Wait() const { done.wait(false, std::memory_order_acquire); }
};

// Read-only access to the player's installation. Paths are relative to the game folder and use
// the executable's spelling (e.g. "AUDIO\\SFX\\GENRL"); the implementation maps them.
class SA_CORE_API AudioFileSystem {
public:
    virtual ~AudioFileSystem() = default;
    // Reads up to size bytes at offset; returns the bytes read, or -1 when the file is missing.
    virtual std::int64_t ReadAt(const std::string& path, std::uint64_t offset, void* destination,
                                std::size_t size) = 0;
    virtual std::int64_t FileSize(const std::string& path) = 0;
    // Fills read->data (already sized) from offset and calls read->Finish. The default reads at
    // once on the calling thread; a host may read on another thread, as CdStream does (bug 335:
    // a bank read on the game thread held a frame for 312 ms).
    virtual void ReadAsync(const std::string& path, std::uint64_t offset, std::shared_ptr<AudioAsyncRead> read);
    bool ReadWhole(const std::string& path, std::vector<std::uint8_t>& out);
};

// The default: std::ifstream on <gameDirectory>/<path>, '\\' turned into '/', files kept open.
class SA_CORE_API StdAudioFileSystem final : public AudioFileSystem {
public:
    explicit StdAudioFileSystem(std::string gameDirectory);
    ~StdAudioFileSystem() override;
    std::int64_t ReadAt(const std::string& path, std::uint64_t offset, void* destination, std::size_t size) override;
    std::int64_t FileSize(const std::string& path) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Loads all of AUDIO\CONFIG; a missing or empty table fails as it fails the executable's start-up.
SA_CORE_API bool LoadAudioConfig(AudioFileSystem& files, AudioConfig& config, std::string* error = nullptr);

// One stream track: the beats of its header (0x4E0A70) and its decrypted Ogg data (0x4E0D20).
struct AudioStreamTrack {
    std::int32_t trackId{-1};
    std::vector<AudioBeat> beats;           // 1000 entries
    std::vector<std::uint8_t> ogg;          // decrypted
};

SA_CORE_API bool ReadStreamTrack(AudioFileSystem& files, const AudioConfig& config, std::int32_t trackId,
                                 AudioStreamTrack& out, bool withAudio = true);

// The Ogg page CRC check: every page of a correctly decrypted track carries a valid CRC-32.
// Returns the number of pages, or -1 at the first bad page.
SA_CORE_API std::int32_t CountValidOggPages(std::span<const std::uint8_t> ogg);

}
