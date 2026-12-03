#include "AudioData.h"

#include <cstring>
#include <fstream>
#include <map>

namespace sa {
namespace {

std::uint16_t ReadLe16(const std::uint8_t* at) {
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(at[0]) | static_cast<std::uint16_t>(at[1]) << 8);
}

std::uint32_t ReadLe32(const std::uint8_t* at) {
    std::uint32_t value = 0;
    for (int byte = 3; byte >= 0; --byte) {
        value = (value << 8) | at[byte];
    }
    return value;
}

// A NUL-terminated name in a fixed field; a field without a terminator ends at its width.
std::string NameField(const std::uint8_t* field, std::size_t width) {
    const auto* end = static_cast<const std::uint8_t*>(std::memchr(field, 0, width));
    const std::size_t length = end != nullptr ? static_cast<std::size_t>(end - field) : width;
    return std::string(reinterpret_cast<const char*>(field), length);
}

// 0x4F1750 builds the stream key on the stack from these sixteen bytes and stores byte i XOR i.
constexpr std::uint8_t kStreamKeySeed[16] = {0xEA, 0x3B, 0xC6, 0xA2, 0x9E, 0xAD, 0x12, 0xF4,
                                             0x40, 0xB9, 0xDD, 0x28, 0x91, 0xE5, 0xF1, 0xFE};

struct StreamKey {
    std::uint8_t bytes[16]{};
    constexpr StreamKey() {
        for (int i = 0; i < 16; ++i) {
            bytes[i] = static_cast<std::uint8_t>(kStreamKeySeed[i] ^ i);
        }
    }
};
constexpr StreamKey kStreamKey{};

// Record sizes of AUDIO\CONFIG as the loaders divide the file sizes.
constexpr std::size_t kBankLookupRecord = 0xC;    // 0x4DFBD0
constexpr std::size_t kBankSlotRecord = 0x12D4;   // 0x4E0590
constexpr std::size_t kPakFileRecord = 0x34;      // 0x4DFC70
constexpr std::size_t kStreamPackRecord = 0x10;   // 0x4E0970: size >> 4
constexpr std::size_t kTrackLookupRecord = 0xC;   // 0x4E09F0
constexpr std::size_t kEventVolumeBytes = 0xB159; // CAudioEngine::Initialise 0x5B9C60
constexpr std::size_t kBeatsPerTrack = kAudioTrackInfoSize / 8;

// The Ogg page checksum: CRC-32 with polynomial 0x04C11DB7, most significant bit first, no
// reflection, initial value 0 (RFC 3533, section 6).
struct OggCrc {
    std::uint32_t table[256]{};
    OggCrc() {
        for (std::uint32_t index = 0; index < 256; ++index) {
            std::uint32_t value = index << 24;
            for (int step = 0; step < 8; ++step) {
                const bool top = (value >> 31) != 0;
                value <<= 1;
                if (top) {
                    value ^= 0x04C11DB7u;
                }
            }
            table[index] = value;
        }
    }
    std::uint32_t Feed(std::uint32_t crc, std::uint8_t byte) const { return table[(crc >> 24) ^ byte] ^ (crc << 8); }
};

}

std::uint32_t AudioConfig::SlotBufferSize() const {
    // 0x4E0590 after CalculateBankSlotsInfosOffsets: the last slot's offset plus its size.
    if (slotSizes.empty()) {
        return 0;
    }
    return slotOffsets.back() + slotSizes.back();
}

bool ParseBankLookup(std::span<const std::uint8_t> file, std::vector<AudioBankLookup>& out) {
    // 0x4DFBD0: an empty file fails; otherwise size / 12 records are read whole.
    if (file.empty()) {
        return false;
    }
    const std::size_t records = file.size() / kBankLookupRecord;
    out.resize(records);
    for (std::size_t record = 0; record < records; ++record) {
        const std::uint8_t* at = file.data() + record * kBankLookupRecord;
        out[record].pakFile = at[0];
        out[record].offset = ReadLe32(at + 4);
        out[record].numBytes = ReadLe32(at + 8);
    }
    return true;
}

bool ParseBankSlots(std::span<const std::uint8_t> file, std::vector<std::uint32_t>& sizes,
                    std::vector<std::uint32_t>& offsets) {
    // 0x4E0590: needs more than two bytes; an int16 slot count, then the slot records, of which
    // the port keeps the byte size at +4. 0x4DFBA0 writes each slot's offset as the running sum
    // of the sizes before it. A count the file cannot hold is refused here; the executable
    // would read past its allocation.
    if (file.size() <= 2) {
        return false;
    }
    const auto count = static_cast<std::int16_t>(ReadLe16(file.data()));
    if (count <= 0 || static_cast<std::size_t>(count) * kBankSlotRecord > file.size() - 2) {
        return false;
    }
    sizes.resize(static_cast<std::size_t>(count));
    offsets.resize(static_cast<std::size_t>(count));
    std::uint32_t running = 0;
    for (std::size_t slot = 0; slot < sizes.size(); ++slot) {
        offsets[slot] = running;
        sizes[slot] = ReadLe32(file.data() + 2 + slot * kBankSlotRecord + 4);
        running += sizes[slot];
    }
    return true;
}

bool ParsePakFiles(std::span<const std::uint8_t> file, std::vector<std::string>& out) {
    // 0x4DFC70: an empty file fails; each 0x34-byte record starts with the pack's NUL-terminated
    // name, which the loader appends to "AUDIO\SFX\" (0x85F134) and opens.
    if (file.empty()) {
        return false;
    }
    const std::size_t records = file.size() / kPakFileRecord;
    out.resize(records);
    for (std::size_t record = 0; record < records; ++record) {
        out[record] = NameField(file.data() + record * kPakFileRecord, kPakFileRecord);
    }
    return true;
}

bool ParseStreamPacks(std::span<const std::uint8_t> file, std::vector<std::string>& out) {
    // 0x4E0970: size >> 4 names of sixteen bytes; any size is accepted.
    const std::size_t records = file.size() / kStreamPackRecord;
    out.resize(records);
    for (std::size_t record = 0; record < records; ++record) {
        out[record] = NameField(file.data() + record * kStreamPackRecord, kStreamPackRecord);
    }
    return true;
}

bool ParseTrackLookup(std::span<const std::uint8_t> file, std::vector<AudioTrackLookup>& out) {
    // 0x4E09F0: size / 12 records: pack index byte, offset at +4, Ogg byte count at +8.
    const std::size_t records = file.size() / kTrackLookupRecord;
    out.resize(records);
    for (std::size_t record = 0; record < records; ++record) {
        const std::uint8_t* at = file.data() + record * kTrackLookupRecord;
        out[record].pack = at[0];
        out[record].offset = ReadLe32(at + 4);
        out[record].numBytes = ReadLe32(at + 8);
    }
    return true;
}

bool ParseEventVolumes(std::span<const std::uint8_t> file, std::vector<std::int8_t>& out) {
    // 0x5B9C60 reads 0xB159 bytes and fails audio start-up when fewer come back.
    if (file.size() < kEventVolumeBytes) {
        return false;
    }
    const auto* first = reinterpret_cast<const std::int8_t*>(file.data());
    out.assign(first, first + kEventVolumeBytes);
    return true;
}

bool ParseBankHeader(std::span<const std::uint8_t> header, std::int16_t& numSounds,
                     std::array<AudioSoundInfo, kAudioBankMaxSounds>& sounds) {
    // The bank header read before the samples: int16 count, two pad bytes, then 400 records of
    // {uint32 sample offset, int32 loop start, uint16 rate, int16 headroom}.
    if (header.size() < kAudioBankHeaderSize) {
        return false;
    }
    numSounds = static_cast<std::int16_t>(ReadLe16(header.data()));
    const std::uint8_t* record = header.data() + 4;
    for (AudioSoundInfo& sound : sounds) {
        sound.offset = ReadLe32(record);
        sound.loopStart = static_cast<std::int32_t>(ReadLe32(record + 4));
        sound.sampleRate = ReadLe16(record + 8);
        sound.headroom = static_cast<std::int16_t>(ReadLe16(record + 10));
        record += 12;
    }
    return true;
}

void TransformStreamBuffer(std::span<std::uint8_t> buffer, std::uint64_t filePosition) {
    // 0x4F17D0: each byte is XORed with key[(its position in the file) & 15].
    std::uint64_t position = filePosition;
    for (std::uint8_t& byte : buffer) {
        byte = static_cast<std::uint8_t>(byte ^ kStreamKey.bytes[position & 0xF]);
        ++position;
    }
}

void AudioFileSystem::ReadAsync(const std::string& path, std::uint64_t offset, std::shared_ptr<AudioAsyncRead> read) {
    read->Finish(ReadAt(path, offset, read->data.data(), read->data.size()));
}

bool AudioFileSystem::ReadWhole(const std::string& path, std::vector<std::uint8_t>& out) {
    const std::int64_t size = FileSize(path);
    if (size < 0) {
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    return size == 0 || ReadAt(path, 0, out.data(), out.size()) == size;
}

struct StdAudioFileSystem::Impl {
    std::string root;
    std::mutex mutex;
    std::map<std::string, std::unique_ptr<std::ifstream>> open;

    std::ifstream* Get(const std::string& path) {
        auto found = open.find(path);
        if (found != open.end()) {
            return found->second.get();
        }
        std::string full = root;
        if (!full.empty() && full.back() != '/' && full.back() != '\\') {
            full.push_back('/');
        }
        for (char c : path) {
            full.push_back(c == '\\' ? '/' : c);
        }
        auto stream = std::make_unique<std::ifstream>(full, std::ios::binary);
        if (!*stream) {
            return nullptr;
        }
        return open.emplace(path, std::move(stream)).first->second.get();
    }
};

StdAudioFileSystem::StdAudioFileSystem(std::string gameDirectory) : impl_(std::make_unique<Impl>()) {
    impl_->root = std::move(gameDirectory);
}

StdAudioFileSystem::~StdAudioFileSystem() = default;

std::int64_t StdAudioFileSystem::ReadAt(const std::string& path, std::uint64_t offset, void* destination,
                                        std::size_t size) {
    std::lock_guard lock(impl_->mutex);
    std::ifstream* stream = impl_->Get(path);
    if (!stream) {
        return -1;
    }
    stream->clear();
    stream->seekg(static_cast<std::streamoff>(offset));
    stream->read(static_cast<char*>(destination), static_cast<std::streamsize>(size));
    const std::int64_t got = stream->gcount();
    stream->clear();
    return got;
}

std::int64_t StdAudioFileSystem::FileSize(const std::string& path) {
    std::lock_guard lock(impl_->mutex);
    std::ifstream* stream = impl_->Get(path);
    if (!stream) {
        return -1;
    }
    stream->clear();
    stream->seekg(0, std::ios::end);
    const std::int64_t size = stream->tellg();
    stream->clear();
    return size;
}

bool LoadAudioConfig(AudioFileSystem& files, AudioConfig& config, std::string* error) {
    // Start-up order: CAEMP3BankLoader::Initialise (0x4E08F0) reads BankSlot, BankLkup and
    // PakFiles and fails on any of them; CAEMP3TrackLoader::Initialise (0x4E0C50) the stream pack
    // and track tables; CAudioEngine::Initialise (0x5B9C60) EventVol.
    using Parse = bool (*)(std::span<const std::uint8_t>, AudioConfig&);
    struct Step {
        const char* path;
        Parse parse;
    };
    static constexpr Step kSteps[] = {
        {"AUDIO\\CONFIG\\BANKSLOT.DAT",
         [](std::span<const std::uint8_t> f, AudioConfig& c) { return ParseBankSlots(f, c.slotSizes, c.slotOffsets); }},
        {"AUDIO\\CONFIG\\BANKLKUP.DAT",
         [](std::span<const std::uint8_t> f, AudioConfig& c) { return ParseBankLookup(f, c.banks); }},
        {"AUDIO\\CONFIG\\PAKFILES.DAT",
         [](std::span<const std::uint8_t> f, AudioConfig& c) { return ParsePakFiles(f, c.sfxPaks); }},
        {"AUDIO\\CONFIG\\STRMPAKS.DAT",
         [](std::span<const std::uint8_t> f, AudioConfig& c) { return ParseStreamPacks(f, c.streamPacks); }},
        {"AUDIO\\CONFIG\\TRAKLKUP.DAT",
         [](std::span<const std::uint8_t> f, AudioConfig& c) { return ParseTrackLookup(f, c.tracks); }},
        {"AUDIO\\CONFIG\\EVENTVOL.DAT",
         [](std::span<const std::uint8_t> f, AudioConfig& c) { return ParseEventVolumes(f, c.eventVolumes); }},
    };
    std::vector<std::uint8_t> bytes;
    for (const Step& step : kSteps) {
        if (files.ReadWhole(step.path, bytes) && step.parse(bytes, config)) {
            continue;
        }
        if (error != nullptr) {
            *error = std::string("cannot read ") + step.path;
        }
        return false;
    }
    return true;
}

bool ReadStreamTrack(AudioFileSystem& files, const AudioConfig& config, std::int32_t trackId,
                     AudioStreamTrack& out, bool withAudio) {
    // GetTrackInfo (0x4E0A70) reads the 0x1F84-byte beat header at the track's offset;
    // GetDataStream (0x4E0D20) opens the Ogg data at offset + 0x1F84, numBytes long. Both decrypt
    // with the absolute file position. The executable accepts a track id equal to the table size
    // in GetTrackInfo and a pack index equal to the pack count in both, reading one record past
    // its tables; the port has no such record and refuses them.
    if (trackId < 0 || static_cast<std::size_t>(trackId) >= config.tracks.size()) {
        return false;
    }
    const AudioTrackLookup& entry = config.tracks[static_cast<std::size_t>(trackId)];
    if (entry.pack >= config.streamPacks.size() || config.streamPacks[entry.pack].empty()) {
        return false;
    }
    const std::string pack = "AUDIO\\STREAMS\\" + config.streamPacks[entry.pack];
    std::vector<std::uint8_t> header(kAudioTrackInfoSize);
    const std::int64_t headerRead = files.ReadAt(pack, entry.offset, header.data(), header.size());
    if (headerRead != static_cast<std::int64_t>(header.size())) {
        return false;
    }
    TransformStreamBuffer(header, entry.offset);
    out.trackId = trackId;
    out.beats.resize(kBeatsPerTrack);
    for (std::size_t beat = 0; beat < kBeatsPerTrack; ++beat) {
        out.beats[beat].time = ReadLe32(header.data() + beat * 8);
        out.beats[beat].key = ReadLe32(header.data() + beat * 8 + 4);
    }
    out.ogg.clear();
    if (!withAudio) {
        return true;
    }
    const std::uint64_t oggStart = std::uint64_t{entry.offset} + kAudioTrackInfoSize;
    out.ogg.resize(entry.numBytes);
    const std::int64_t oggRead = files.ReadAt(pack, oggStart, out.ogg.data(), out.ogg.size());
    if (oggRead < 0) {
        return false;
    }
    out.ogg.resize(static_cast<std::size_t>(oggRead));
    TransformStreamBuffer(out.ogg, oggStart);
    return true;
}

std::int32_t CountValidOggPages(std::span<const std::uint8_t> ogg) {
    // Walks the pages of RFC 3533: "OggS", a 27-byte header, the segment table at +27 with its
    // length at +26, the CRC at +22 computed with that field zeroed. -1 at the first bad page or
    // at trailing bytes.
    static const OggCrc crc;
    std::int32_t pages = 0;
    std::size_t page = 0;
    const std::size_t total = ogg.size();
    while (total - page >= 27) {
        const std::uint8_t* head = ogg.data() + page;
        if (std::memcmp(head, "OggS", 4) != 0) {
            return -1;
        }
        const std::size_t lacing = head[26];
        if (total - page < 27 + lacing) {
            return -1;
        }
        std::size_t bodyBytes = 0;
        for (std::size_t segment = 0; segment < lacing; ++segment) {
            bodyBytes += head[27 + segment];
        }
        const std::size_t pageBytes = 27 + lacing + bodyBytes;
        if (total - page < pageBytes) {
            return -1;
        }
        std::uint32_t sum = 0;
        for (std::size_t i = 0; i < pageBytes; ++i) {
            const bool checksumField = i >= 22 && i < 26;
            sum = crc.Feed(sum, checksumField ? std::uint8_t{0} : head[i]);
        }
        if (sum != ReadLe32(head + 22)) {
            return -1;
        }
        ++pages;
        page += pageBytes;
    }
    return page == total ? pages : -1;
}

}
