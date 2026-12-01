#include "AudioData.h"
#include "AudioDecoder.h"

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

// Audio file formats. Without arguments the checks use synthetic bytes; with the player's game
// folder as argument they also read AUDIO\CONFIG, a bank header and stream tracks (read only).
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::uint64_t Fnv1a(const void* data, std::size_t size, std::uint64_t hash = 1469598103934665603ull) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    }
    return hash;
}

void SyntheticChecks() {
    // CAEStreamTransformer is its own inverse and keyed by the absolute position.
    std::vector<std::uint8_t> bytes(40);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(i * 7);
    }
    auto copy = bytes;
    sa::TransformStreamBuffer(copy, 5);
    Check(copy[0] == static_cast<std::uint8_t>(0 ^ 0xA8), "key index is (position + i) & 15");
    Check(copy[11] == static_cast<std::uint8_t>(77 ^ 0xEA), "key wraps at 16");
    sa::TransformStreamBuffer(copy, 5);
    Check(copy == bytes, "transform is an involution");

    // BankSlot.dat: the offsets are recomputed from the sizes.
    std::vector<std::uint8_t> slots(2 + 3 * 0x12D4);
    slots[0] = 3;
    const std::uint32_t sizes[3] = {100, 0, 7};
    for (int i = 0; i < 3; ++i) {
        std::memcpy(&slots[2 + i * 0x12D4 + 4], &sizes[i], 4);
        slots[2 + i * 0x12D4] = 0xFF; // ignored stored offset
    }
    std::vector<std::uint32_t> s, o;
    Check(sa::ParseBankSlots(slots, s, o), "bank slots parse");
    Check(o.size() == 3 && o[0] == 0 && o[1] == 100 && o[2] == 100, "slot offsets accumulate");

    // An Ogg page with a wrong CRC is rejected.
    std::vector<std::uint8_t> page(28, 0);
    std::memcpy(page.data(), "OggS", 4);
    page[26] = 1;
    page[27] = 0;
    Check(sa::CountValidOggPages(page) == -1, "bad CRC is rejected");
}

void GameDataChecks(const std::string& gameDir) {
    sa::StdAudioFileSystem files(gameDir);
    sa::AudioConfig config;
    std::string error;
    Check(sa::LoadAudioConfig(files, config, &error), error.c_str());
    std::cout << "banks " << config.banks.size() << " slots " << config.slotSizes.size() << " paks "
              << config.sfxPaks.size() << " tracks " << config.tracks.size() << " slot buffer "
              << config.SlotBufferSize() << '\n';
    Check(config.slotSizes.size() == 45, "45 bank slots");
    Check(config.sfxPaks.size() == 9 && config.sfxPaks[1] == "GENRL", "9 SFX packs, GENRL second");
    Check(config.eventVolumes.size() == 45401, "event volumes");

    // SND_BANK_GENRL_FRONTEND_MENU (60): its header in GENRL.
    const sa::AudioBankLookup menu = config.banks.at(60);
    std::vector<std::uint8_t> header(sa::kAudioBankHeaderSize);
    Check(files.ReadAt("AUDIO\\SFX\\" + config.sfxPaks.at(menu.pakFile), menu.offset, header.data(), header.size()) ==
              static_cast<std::int64_t>(header.size()),
          "menu bank header read");
    std::int16_t count = 0;
    std::array<sa::AudioSoundInfo, sa::kAudioBankMaxSounds> sounds{};
    Check(sa::ParseBankHeader(header, count, sounds), "menu bank header parses");
    std::cout << "frontend menu bank: pak " << int(menu.pakFile) << " sounds " << count << " bytes "
              << menu.numBytes << " rate0 " << sounds[0].sampleRate << '\n';
    Check(count > 8 && sounds[0].offset == 0 && sounds[0].sampleRate > 0, "menu bank sounds");

    // Tracks of the ADVERTS, AMBIENCE, BEATS, CUTSCENE and NJ packs; every Ogg page must pass its CRC
    // once decrypted (the reference modpack remaps the other station packs, see docs/notes/audio.ru.md).
    int decoded = 0;
    for (std::int32_t track : {66, 135, 175, 626, 1360}) {
        sa::AudioStreamTrack data;
        if (!sa::ReadStreamTrack(files, config, track, data)) {
            std::cout << "track " << track << " unavailable\n";
            continue;
        }
        const std::int32_t pages = sa::CountValidOggPages(data.ogg);
        sa::VorbisStreamDecoder decoder(track, data.ogg);
        const bool open = decoder.Initialise();
        std::uint64_t hash = 1469598103934665603ull;
        std::size_t bytes = 0;
        if (open) {
            std::vector<std::uint8_t> pcm(0x10000);
            for (;;) {
                const std::size_t got = decoder.FillBuffer(pcm.data(), pcm.size());
                hash = Fnv1a(pcm.data(), got, hash);
                bytes += got;
                if (got < pcm.size()) {
                    break;
                }
            }
            ++decoded;
        }
        std::cout << "track " << track << " ogg " << data.ogg.size() << " pages " << pages << " open " << open
                  << " rate " << decoder.GetSampleRate() << " ch " << decoder.Channels() << " ms "
                  << decoder.GetStreamLengthMs() << " pcm " << bytes << " fnv " << std::hex << hash << std::dec
                  << '\n';
        Check(pages > 0, "decrypted track passes the Ogg CRCs");
        Check(open && bytes == decoder.LengthInSamples() * 4, "decoded length equals the granule length");
    }
    Check(decoded > 0, "at least one track decodes");
}

}

int main(int argc, char** argv) {
    SyntheticChecks();
    if (argc > 1) {
        GameDataChecks(argv[1]);
    }
    if (failures == 0) {
        std::cout << "audio_behavior passed\n";
    }
    return failures == 0 ? 0 : 1;
}
