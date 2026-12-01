// CAEScriptAudioEntity's mission audio slots and CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent,
// read in the gta_sa.exe 1.0 US disassembly (addresses at each function); gta-reversed
// (AEScriptAudioEntity.cpp, AEAudioUtility.cpp) as the map of names.
#include "AudioScript.h"

#include "AudioHardware.h"
#include "ExeTablesInternal.h"

#include <array>
#include <cmath>

namespace sa {
namespace {

// The executable indexes the table at 0x8ABC70 with ids 1800..1999 (0x8AD890 onwards). Only the
// first 30 are banks (gScriptBanksLookup in gta-reversed); ids 1830..1999 read whatever data
// follows (gCollisionLookup), kept as the executable reads it. Read from the player's executable.
std::array<std::int32_t, 200> gScriptBankTable{}; // per-process: read once by exe_tables::LoadAudioScript

// value * factor rounded to nearest-even at 24 significant bits, as an x87 FMUL with the
// precision control at 24 bits rounds the product of an exact integer and a float.
double ProductRoundedTo24Bits(std::int32_t value, float factor) {
    if (value == 0) {
        return 0.0;
    }
    int exponent = 0;
    const double fraction = std::frexp(static_cast<double>(factor), &exponent);
    const auto mantissa = static_cast<std::uint64_t>(std::ldexp(fraction, 24)); // 24-bit integer
    exponent -= 24;
    const bool negative = value < 0;
    const std::uint64_t magnitude = negative ? static_cast<std::uint64_t>(-static_cast<std::int64_t>(value))
                                             : static_cast<std::uint64_t>(value);
    std::uint64_t product = magnitude * mantissa; // at most 31 + 24 bits
    int bits = 0;
    for (std::uint64_t p = product; p; p >>= 1) {
        ++bits;
    }
    if (bits > 24) {
        const int shift = bits - 24;
        const std::uint64_t half = std::uint64_t{1} << (shift - 1);
        const std::uint64_t rest = product & ((std::uint64_t{1} << shift) - 1);
        product >>= shift;
        if (rest > half || (rest == half && (product & 1))) {
            ++product;
        }
        exponent += shift;
    }
    const double result = std::ldexp(static_cast<double>(product), exponent);
    return negative ? -result : result;
}

}

std::optional<ScriptAudioBankSound> BankAndSoundFromScriptSlotAudioEvent(std::int32_t event, std::int32_t slot) {
    // 0x4D9CC0.
    if (event < 1800) {
        return std::nullopt;
    }
    if (event < 2000) {
        return ScriptAudioBankSound{gScriptBankTable[event - 1800], -1};
    }
    if (event != 0xFFFF) {
        // FILD (id - 2000), FMUL float 0.005 (0x858B4C) with the precision control at 24 bits,
        // floor as a double, _ftol, + 0x93; the sound is (id - 2000) % 200 (IDIV).
        // FILD loads the integer exactly, so the product is rounded once to 24 bits; a float
        // conversion first would round twice for ids beyond 2^24.
        const auto bank = static_cast<std::int32_t>(std::floor(ProductRoundedTo24Bits(event - 2000, 0.005f)));
        return ScriptAudioBankSound{bank + 0x93, (event - 2000) % 200};
    }
    // SND_BANK_SCRIPT_NULL: slots 0..3 take sound 2 * (slot % 2), others sound 0.
    if (slot < 0 || slot > 3) {
        return ScriptAudioBankSound{0x123, 0};
    }
    return ScriptAudioBankSound{0x123, (slot % 2) * 2};
}

std::uint8_t MissionAudioSlotFromScript(std::int32_t slot) {
    return static_cast<std::uint8_t>(static_cast<std::uint8_t>(slot) - 1);
}

std::optional<std::int16_t> MissionPassedTuneBeatIndex(std::int32_t tune) {
    // 0x4842B8: CMP EAX,1 / CMP EAX,2, then ADD EAX,0xA.
    if (tune != 1 && tune != 2) {
        return std::nullopt;
    }
    return static_cast<std::int16_t>(tune + 10);
}

std::optional<std::int8_t> RadioStationFromScriptChannel(std::int32_t channel) {
    // 0x489B7D: CMP EAX,-1 leaves; CMP EAX,0xB replaces 11 with 12; INC AL; RetuneRadio reads the byte.
    if (channel == -1) {
        return std::nullopt;
    }
    if (channel == 11) {
        channel = 12;
    }
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(static_cast<std::uint8_t>(channel) + 1));
}

void AudioScriptEntity::Initialise(AudioHardware& hardware, AudioSoundManager& sounds,
                                   std::function<std::int8_t(std::int32_t)> eventVolume,
                                   std::function<std::optional<Vector3>(std::int32_t)> entityPosition) {
    hardware_ = &hardware;
    sounds_ = &sounds;
    eventVolume_ = std::move(eventVolume);
    entityPosition_ = std::move(entityPosition);
    links_ = {};
}

void AudioScriptEntity::Reset() {
    for (std::uint8_t slot = 0; slot < 4; ++slot) {
        ClearMissionAudio(slot);
    }
}

void AudioScriptEntity::PreloadMissionAudio(std::uint8_t slot, std::int32_t event) {
    // 0x4EC190: only a slot whose last sample has finished takes a new one.
    if (slot >= 4 || !IsMissionAudioSampleFinished(slot)) {
        return;
    }
    Link& link = links_[slot];
    const auto bankSound = BankAndSoundFromScriptSlotAudioEvent(event, slot);
    if (!bankSound) {
        return;
    }
    link.bank = bankSound->bank;
    link.sound = bankSound->sound;
    const auto bankSlot = static_cast<std::int16_t>(slot + kFirstBankSlot);
    if (link.sound < 0) {
        hardware_->LoadSoundBank(static_cast<std::int16_t>(link.bank), bankSlot);
    } else {
        hardware_->LoadSound(static_cast<std::int16_t>(link.bank), static_cast<std::int16_t>(link.sound), bankSlot);
    }
    link.event = event;
    link.entity = 0;
    link.position = {-1000.f, -1000.f, -1000.f};
}

std::uint8_t AudioScriptEntity::GetMissionAudioLoadingStatus(std::uint8_t slot) const {
    // 0x4EBF60: CAEAudioHardware::GetSoundLoadingStatus / GetSoundBankLoadingStatus.
    if (slot >= 4) {
        return 1;
    }
    const Link& link = links_[slot];
    if (link.bank < 0) {
        return 1;
    }
    const auto bankSlot = static_cast<std::int16_t>(slot + kFirstBankSlot);
    if (link.sound >= 0) {
        return hardware_->IsSoundLoaded(static_cast<std::int16_t>(link.bank), static_cast<std::int16_t>(link.sound), bankSlot) ? 1 : 0;
    }
    return hardware_->IsSoundBankLoaded(static_cast<std::int16_t>(link.bank), bankSlot) ? 1 : 0;
}

void AudioScriptEntity::PlayLoadedMissionAudio(std::uint8_t slot) {
    // 0x4EC270.
    if (slot >= 4) {
        return;
    }
    Link& link = links_[slot];
    if (link.bank < 0 || link.sound < 0 || GetMissionAudioLoadingStatus(slot) != 1) {
        return;
    }
    float volume;
    bool slotFlags = false;
    if (link.event == 0xFFFF) {
        volume = -100.0f;
    } else {
        volume = static_cast<float>(eventVolume_ ? eventVolume_(link.event) : 0);
        if (slot < 2) {
            slotFlags = true;
            if (volume == -128.0f) { // 0x85F3C4
                volume = 6.0f;
            }
        }
    }
    bool frontEnd = false;
    Vector3 position;
    if (link.entity == 0) {
        const Vector3 unset{-1000.f, -1000.f, -1000.f};
        const Vector3& p = link.position;
        const bool isUnset = p.x == unset.x && p.y == unset.y && p.z == unset.z;
        const bool isZero = p.x == 0.f && p.y == 0.f && p.z == 0.f;
        if (isUnset || isZero) {
            position = {0.f, 1.f, 0.f};
            frontEnd = true;
        } else {
            position = p;
        }
    } else if (const auto attached = entityPosition_ ? entityPosition_(link.entity) : std::nullopt) {
        position = *attached;
    }
    AudioSound sound;
    sound.bankSlot = static_cast<std::int16_t>(slot + kFirstBankSlot);
    sound.soundId = static_cast<std::int16_t>(link.sound);
    sound.entity = this;
    sound.currPos = position;
    sound.volume = volume;
    sound.rollOff = 2.0f;
    sound.speed = 1.0f;
    sound.doppler = 1.0f;
    sound.flags = kSoundUncancellable | kSoundRequestUpdates | kSoundPlayPhysically; // 0xE
    sound.SetFlags(kSoundFrontEnd, frontEnd);
    sound.SetFlags(kSoundUnduckable, slotFlags);
    sound.SetFlags(kSoundIncompressible, slotFlags);
    sound.SetFlags(kSoundSmoothDucking, slotFlags);
    link.playing = sounds_->RequestNewSound(sound);
}

bool AudioScriptEntity::IsMissionAudioSampleFinished(std::uint8_t slot) const {
    // 0x4EBFE0: slots 0 and 1 wait for their sound to report the end; 2 and 3 for the bank slot.
    if (slot > 3) {
        return true;
    }
    if (slot < 2) {
        return links_[slot].playing == nullptr;
    }
    return sounds_->AreSoundsPlayingInBankSlot(static_cast<std::int16_t>(slot + kFirstBankSlot)) == 0;
}

void AudioScriptEntity::ClearMissionAudio(std::uint8_t slot) {
    // 0x4EC040: the bank and sound stay, so a cleared slot keeps its loading status.
    if (slot >= 4) {
        return;
    }
    if (sounds_) {
        sounds_->CancelSoundsInBankSlot(static_cast<std::int16_t>(slot + kFirstBankSlot), true);
    }
    Link& link = links_[slot];
    link.entity = 0;
    link.position = {-1000.f, -1000.f, -1000.f};
    link.playing = nullptr;
}

void AudioScriptEntity::SetMissionAudioPosition(std::uint8_t slot, const Vector3& position) {
    // 0x4EC0C0 has no range check; the port ignores a slot out of range.
    if (slot >= 4) {
        return;
    }
    links_[slot].position = position;
    links_[slot].entity = 0;
}

void AudioScriptEntity::AttachMissionAudioToEntity(std::uint8_t slot, std::int32_t entity) {
    // 0x4EC100 (no range check in the executable either).
    if (slot >= 4) {
        return;
    }
    links_[slot].entity = entity;
    links_[slot].position = {-1000.f, -1000.f, -1000.f};
}

std::int32_t AudioScriptEntity::GetMissionAudioEvent(std::uint8_t slot) const {
    return slot < 4 ? links_[slot].event : -1;
}

std::optional<Vector3> AudioScriptEntity::GetMissionAudioPosition(std::uint8_t slot) const {
    // 0x4EC4D0 (no range check in the executable).
    if (slot >= 4) {
        return std::nullopt;
    }
    const Link& link = links_[slot];
    if (link.entity != 0 && entityPosition_) {
        if (const auto attached = entityPosition_(link.entity)) {
            return attached;
        }
    }
    const Vector3& p = link.position;
    const bool isUnset = p.x == -1000.f && p.y == -1000.f && p.z == -1000.f;
    const bool isZero = p.x == 0.f && p.y == 0.f && p.z == 0.f;
    if (isUnset || isZero) {
        return std::nullopt;
    }
    return p;
}

void AudioScriptEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4EC970, the mission audio links: the end clears the link, an attached entity moves it.
    for (Link& link : links_) {
        if (&sound != link.playing) {
            continue;
        }
        if (position == -1) {
            link.playing = nullptr;
            return;
        }
        if (link.entity != 0 && entityPosition_) {
            if (const auto p = entityPosition_(link.entity)) {
                sound.SetPosition(*p);
            }
        }
    }
}


namespace exe_tables {

bool LoadAudioScript(ExeReader& reader) {
    std::array<std::int32_t, 200> table{};
    for (std::uint32_t i = 0; i < table.size(); ++i) {
        table[i] = reader.I32(0x8AD890 + 4 * i);
    }
    if (!reader.Ok()) {
        return false;
    }
    gScriptBankTable = table;
    return true;
}

}

}
