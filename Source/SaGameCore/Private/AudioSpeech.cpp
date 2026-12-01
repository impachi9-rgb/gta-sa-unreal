#include "AudioSpeech.h"

#include "AudioEngine.h"
#include "ExeTablesInternal.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace sa {
namespace {

// CAEPedSpeechAudioEntity's tables, read from the player's executable (exe_tables::LoadAudioSpeech):
// the global context lookup (0x8C6A68), the first and last sound per context and voice and the
// bank of each voice that GetSoundAndBankIDs (0x4E5920) indexes, the voice names GetVoice
// (0x4E3CD0) and the audio ped type names GetAudioPedType (0x4E3C60) compare the IDE fields with.
struct SpeechTables {
    // The global context, the specific context per audio ped type (gen, emg, player, gang, gfd,
    // spc), the repeat time and a zero; the search ends at a context of -1.
    std::vector<std::array<std::int16_t, 8>> contexts;
    std::int16_t playerSpeech[111][20][2];  // 0x8BBEF8
    std::int16_t playerVoiceBanks[20];      // 0x8BBED0
    std::int16_t painSpeech[22][3][2];      // 0x8C64B8
    std::int16_t painVoiceBanks[3];         // 0x8C64AC (Carl, female, male)
    std::uint8_t genSpeech[104][209][2];    // 0x8AF8A8, 255: none
    std::int16_t genVoiceBanks[209];        // 0x8AF700
    std::int16_t emgSpeech[35][46][2];      // 0x8BA4D0
    std::int16_t emgVoiceBanks[46];         // 0x8BA470
    std::int16_t gangSpeech[113][52][2];    // 0x8BE620
    std::int16_t gangVoiceBanks[52];        // 0x8BE5B8
    std::int16_t gfdSpeech[121][18][2];     // 0x8C42B0
    std::int16_t gfdVoiceBanks[18];         // 0x8C4288
    // 20-byte names per audio ped type (gen, emg, player, gang, gfd), from the first to the bound
    // GetVoice tests.
    std::array<std::vector<std::string>, 5> voiceNames;
    std::vector<std::string> audioPedTypeNames; // 0x8C8108: six pointers
};
SpeechTables gSpeech{}; // per-process: read once by exe_tables::LoadAudioSpeech

// IsGlobalContextImportantForInterupting (0x4E4600): the contexts its jump table (indices at
// 0x4E4630, targets at 0x4E4628) answers true for.
constexpr std::int16_t kInterruptingContexts[] = {13, 15, 125, 126, 127};

constexpr std::int32_t kSpeechEvent = 52; // AE_SPEECH_PED
constexpr std::int16_t kPainContexts = 22;
constexpr std::int16_t kPlayerContexts = 111;

// The lookup the executable searches (0x4E4470, 0x4E4A20): the entry of a context, nullptr when the
// search reaches the -1 terminator.
const std::int16_t* ContextEntry(std::int16_t context) {
    for (const auto& entry : gSpeech.contexts) {
        if (entry[0] == -1) {
            return nullptr;
        }
        if (entry[0] == context) {
            return entry.data();
        }
    }
    return nullptr;
}

// GetSpecificSpeechContext (0x4E4470): the word after the context for each audio ped type.
std::int16_t SpecificContext(std::int16_t context, std::int16_t pedAudioType) {
    if (context < 0 || context >= speech_context::kCount || pedAudioType < 0 || pedAudioType >= 6) {
        return -1;
    }
    const std::int16_t* entry = ContextEntry(context);
    return entry ? entry[1 + pedAudioType] : -1;
}

bool IsContextImportantForInterrupting(std::int16_t context) {
    return std::find(std::begin(kInterruptingContexts), std::end(kInterruptingContexts), context) !=
           std::end(kInterruptingContexts);
}

// IsGlobalContextImportantForWidescreen (0x4E46B0): the player and GFD always, others 13, 15, 116.
bool ImportantForWidescreen(std::int16_t pedAudioType, std::int16_t context) {
    return pedAudioType == audio_ped_type::kGfd || pedAudioType == audio_ped_type::kPlayer || context == 0xD ||
           context == 0xF || context == 0x74;
}

// IsGlobalContextImportantForStreaming (0x4E4510): the player and GFD always, others the listed
// contexts.
bool ImportantForStreaming(std::int16_t pedAudioType, std::int16_t context) {
    if (pedAudioType == audio_ped_type::kGfd || pedAudioType == audio_ped_type::kPlayer) {
        return true;
    }
    return context == 0xD || context == 0xF || (context >= 0x30 && context <= 0x40) ||
           (context >= 0x7D && context <= 0x7F) || (context >= 0xA1 && context <= 0xAB);
}

std::int16_t FindName(const std::vector<std::string>& names, std::string_view name) {
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (name == names[i]) {
            return static_cast<std::int16_t>(i);
        }
    }
    return -1;
}

}

void AudioPedVoice::IncrementVoice() {
    // 0x4C7300
    if (voiceMin < 0 || voiceMax < 0) {
        voice = -1;
        return;
    }
    ++voice;
    if (voice > voiceMax || voice < voiceMin) {
        voice = voiceMin;
    }
}

std::int16_t AudioPedTypeFromName(std::string_view name) {
    return FindName(gSpeech.audioPedTypeNames, name);
}

std::int16_t AudioVoiceFromName(std::string_view name, std::int16_t pedAudioType) {
    switch (pedAudioType) {
    case audio_ped_type::kGen:
        return FindName(gSpeech.voiceNames[0], name);
    case audio_ped_type::kEmg:
        return FindName(gSpeech.voiceNames[1], name);
    case audio_ped_type::kPlayer:
        return FindName(gSpeech.voiceNames[2], name);
    case audio_ped_type::kGang:
        return FindName(gSpeech.voiceNames[3], name);
    case audio_ped_type::kGfd:
        return FindName(gSpeech.voiceNames[4], name);
    default:
        return -1;
    }
}

AudioPedVoice AudioPedVoiceFromIde(std::string_view type, std::string_view first, std::string_view last) {
    // 0x5B75A9: the type, then GetVoice of the first and the last name; the next voice starts
    // at the first.
    AudioPedVoice voice;
    voice.type = AudioPedTypeFromName(type);
    voice.voiceMin = AudioVoiceFromName(first, voice.type);
    voice.voiceMax = AudioVoiceFromName(last, voice.type);
    voice.voice = voice.voiceMin;
    return voice;
}

void AudioSpeechShared::StaticInitialise(AudioEngine& engine) {
    // 0x5B98C0
    engine_ = &engine;
    slots.fill({});
    phraseMemory.fill({});
    nextSpeechSlot = 0;
    Reset();
    const std::uint32_t now = engine.Clock().timeMs;
    for (std::uint32_t& time : nextPlayTime) {
        time = now + static_cast<std::uint32_t>(AudioRandomInt(engine.Random(), 3000, 7000));
    }
    pedConversationHappening = false;
    playerConversationHappening = false;
    cjBasicMood = cj_mood::kUnknown;
    cjGangBanging = cjFat = cjWellDressed = -1;
    nextSpeechSlot = 0;
    allSpeechDisabled = false;
    aPlayerSpeaking = false;
    forceAudible = false;
    cjMoodOverrideTime = 0;
}

void AudioSpeechShared::Reset() {
    // 0x4E37B0
    for (std::uint32_t& time : nextPlayTime) {
        time = engine_->Clock().timeMs + static_cast<std::uint32_t>(AudioRandomInt(engine_->Random(), 3000, 7000));
    }
    cjMoodOverrideTime = 0;
}

void AudioSpeechShared::Service() {
    // 0x4E3710
    bool audible = false;
    for (std::int16_t i = 0; i < kSlots; ++i) {
        AudioSpeechSlot& slot = slots[i];
        if (slot.status == AudioSpeechSlot::kLoading &&
            engine_->Hardware().IsSoundLoaded(slot.bankId, slot.soundId, static_cast<std::int16_t>(kFirstBankSlot + i))) {
            slot.status = AudioSpeechSlot::kWaiting;
        }
        if (slot.status == AudioSpeechSlot::kWaiting && slot.startPlaybackTime <= engine_->Clock().timeMs) {
            if (slot.entity) {
                slot.entity->PlayLoadedSound();
            } else {
                slot.status = AudioSpeechSlot::kFree;
            }
        }
        if ((slot.status == AudioSpeechSlot::kPlaying || slot.status == AudioSpeechSlot::kRequested) &&
            slot.forceAudible) {
            audible = true;
        }
    }
    forceAudible = audible;
}

void AudioSpeechShared::SetCJMood(std::int16_t basicMood, std::uint32_t overrideTimeMs, std::int16_t gangBanging,
                                  std::int16_t fat, std::int16_t wellDressed) {
    cjBasicMood = basicMood;
    cjMoodOverrideTime = engine_->Clock().timeMs + overrideTimeMs;
    cjGangBanging = gangBanging;
    cjFat = fat;
    cjWellDressed = wellDressed;
}

std::int16_t AudioSpeechShared::GetCurrentCJMood() {
    // 0x4E53B0
    const AudioCjMoodInputs& in = moodInputs;
    if (!in.hasPlayer) {
        return cj_mood::kCr;
    }
    const std::uint32_t now = engine_->Clock().timeMs;
    const bool overrideActive = cjMoodOverrideTime >= now;
    const auto gangBanging = [&] {
        if (overrideActive && cjGangBanging != -1) {
            return cjGangBanging != 0;
        }
        if (in.dressedForGangSpeech) {
            return true;
        }
        if (in.groupMembers == 0) {
            return false;
        }
        return in.groupMembers > 1 || in.groupMemberIsGang;
    };
    const auto fat = [&] {
        if (overrideActive && cjFat != -1) {
            return cjFat != 0;
        }
        return in.fat >= 600.f && in.fat - 200.f > in.muscle;
    };
    const auto wellDressed = [&] {
        if (overrideActive && cjWellDressed != -1) {
            return cjWellDressed != 0;
        }
        return in.clothesRespect >= 650.f && in.fashionBudget >= 10000.f;
    };
    const auto derive = [&](std::int16_t mood) -> std::int16_t {
        if (overrideActive && cjBasicMood != cj_mood::kUnknown) {
            mood = cjBasicMood;
        }
        switch (mood) {
        case cj_mood::kAr:
            return gangBanging() ? cj_mood::kAg : cj_mood::kAr;
        case cj_mood::kCr:
            if (gangBanging()) {
                return cj_mood::kCg;
            }
            if (fat()) {
                return cj_mood::kCf;
            }
            return wellDressed() ? cj_mood::kCd : cj_mood::kCr;
        case cj_mood::kPr:
            return gangBanging() ? cj_mood::kPg : cj_mood::kPr;
        case cj_mood::kWr:
            return gangBanging() ? cj_mood::kWg : cj_mood::kWr;
        default:
            return cj_mood::kCr;
        }
    };
    if (in.wantedLevel > 3) {
        return derive(cj_mood::kPr);
    }
    if (in.wantedLevel > 1) {
        return derive(cj_mood::kAr);
    }
    if (in.lastMissionPassedTime != -1 && now >= static_cast<std::uint32_t>(in.lastMissionPassedTime)) {
        return now < static_cast<std::uint32_t>(in.lastMissionPassedTime) + 180000u ? derive(cj_mood::kWr)
                                                                                  : derive(cj_mood::kCr);
    }
    return derive(cj_mood::kCr);
}

std::int16_t AudioSpeechShared::GetNextMoodToUse(std::int16_t mood) {
    // 0x4E4700
    switch (mood) {
    case cj_mood::kAg:
    case cj_mood::kPr:
        return cj_mood::kAr;
    case cj_mood::kPg:
        return cj_mood::kAg;
    case cj_mood::kWg:
        return cj_mood::kCg;
    default:
        return cj_mood::kCr;
    }
}

std::int16_t AudioSpeechShared::GetVoiceForMood(std::int16_t mood) {
    // 0x4E4760: the jump table adds 2 * mood to the random 0 or 1 (CR and unknown moods: 10), so
    // the second voice of a mood is the one drawn with 1 (upstream swaps the pair).
    const std::int32_t pick = AudioRandomInt(engine_->Random(), 0, 1);
    if (mood < 0 || mood > 9) {
        return static_cast<std::int16_t>(pick + 2 * cj_mood::kCr);
    }
    return static_cast<std::int16_t>(pick + 2 * mood);
}

float AudioSpeechShared::GetSpeechContextVolumeOffset(std::int16_t context) const {
    // 0x4E4AE0. The strain offsets scale between -18 dB and the float at 0xB61C14, which no code
    // in the executable file writes; it is taken as its zero initialisation.
    constexpr float kStrainTop = 0.f;
    const auto strain = [&] {
        float t = (moodInputs.fat - moodInputs.muscle) * 0.001f;
        if (!(t <= 1.f)) {
            t = 1.f;
        } else if (t < -1.f) {
            t = -1.f;
        }
        return static_cast<float>((static_cast<double>(t) + 1.0) * 0.5 * (kStrainTop - -18.f)) + -18.f;
    };
    switch (context) {
    case speech_context::kStomachRumble:
        return -6.f;
    case speech_context::kBreathing:
        return -12.f;
    case speech_context::kCjStrain:
    case speech_context::kCjStrainExhale:
        return strain();
    case speech_context::kCjDrowning:
        return 3.f;
    default:
        return 0.f;
    }
}

void AudioPedSpeechEntity::Initialise(AudioEngine& engine, AudioSpeechSource* ped, std::int16_t pedAudioType,
                                      std::int16_t voice, bool female) {
    *this = AudioPedSpeechEntity{};
    engine_ = &engine;
    shared_ = &engine.Speech();
    ped_ = ped;
    pedAudioType_ = pedAudioType;
    voice_ = voice;
    female_ = female;
    initialised_ = ped != nullptr;
}

bool AudioPedSpeechEntity::InitialiseForModel(AudioEngine& engine, AudioSpeechSource* ped, AudioPedVoice& model,
                                              std::int32_t pedType) {
    // 0x4E68D0
    *this = AudioPedSpeechEntity{};
    engine_ = &engine;
    shared_ = &engine.Speech();
    ped_ = ped;
    pedAudioType_ = model.type;
    if (model.type < 0 || model.type >= 6 || model.type == audio_ped_type::kSpc) {
        // GetVoiceAndTypeForSpecialPed (0x4E4170) is not ported: a special ped stays silent.
        return false;
    }
    voice_ = model.voice;
    if (voice_ < 0) {
        return false;
    }
    model.IncrementVoice();
    female_ = pedType == 5 || pedType == 22;
    initialised_ = ped != nullptr;
    return initialised_;
}

std::vector<std::pair<std::int32_t, AudioPedVoice>> LoadPedVoices(std::string_view ideText) {
    std::vector<std::pair<std::int32_t, AudioPedVoice>> out;
    bool inPeds = false;
    std::size_t start = 0;
    while (start < ideText.size()) {
        std::size_t end = ideText.find('\n', start);
        if (end == std::string_view::npos) {
            end = ideText.size();
        }
        std::string line(ideText.substr(start, end - start));
        start = end + 1;
        for (char& c : line) {
            if (c == ',' || c == '\t' || c == '\r') {
                c = ' ';
            }
        }
        std::vector<std::string_view> fields;
        const std::string_view view(line);
        for (std::size_t i = 0; i < view.size();) {
            while (i < view.size() && view[i] == ' ') {
                ++i;
            }
            const std::size_t from = i;
            while (i < view.size() && view[i] != ' ') {
                ++i;
            }
            if (i > from) {
                fields.push_back(view.substr(from, i - from));
            }
        }
        if (fields.empty() || fields[0][0] == '#') {
            continue;
        }
        if (!inPeds) {
            inPeds = fields[0] == "peds";
            continue;
        }
        if (fields[0] == "end") {
            inPeds = false;
            continue;
        }
        // "%d %s %s %s %s %s %x %x %s %d %d %s %s %s": the voice type and range are the last three.
        if (fields.size() < 14) {
            continue;
        }
        out.emplace_back(std::atoi(std::string(fields[0]).c_str()),
                         AudioPedVoiceFromIde(fields[11], fields[12], fields[13]));
    }
    return out;
}

void AudioPedSpeechEntity::Terminate() {
    StopCurrentSpeech();
    if (engine_ && ped_) {
        engine_->Sounds().ForgetPhysical(ped_);
    }
    *this = AudioPedSpeechEntity{};
}

bool AudioPedSpeechEntity::IsContextPain(std::int16_t context) const {
    // 0x4E44F0
    return context > speech_context::kPainStart && context < speech_context::kPainEnd;
}

std::uint32_t AudioPedSpeechEntity::GetNextPlayTime(std::int16_t context) const {
    // 0x4E49E0
    if (context < 0 || context >= speech_context::kCount) {
        return 0;
    }
    if (IsContextPain(context)) {
        return nextTimeCanSayPain_[context - speech_context::kPainStart - 1];
    }
    return shared_->nextPlayTime[context];
}

void AudioPedSpeechEntity::SetNextPlayTime(std::int16_t context) {
    // 0x4E4A20: the sum is a 16-bit add of the random 1..1000 and the repeat time.
    if (context < 0 || context >= speech_context::kCount) {
        return;
    }
    const std::int16_t* entry = ContextEntry(context);
    if (!entry) {
        return;
    }
    const auto delay = static_cast<std::int16_t>(AudioRandomInt(engine_->Random(), 1, 1000) + entry[6]);
    const std::uint32_t time = engine_->Clock().timeMs + static_cast<std::uint32_t>(static_cast<std::int32_t>(delay));
    if (IsContextPain(context)) {
        nextTimeCanSayPain_[context - speech_context::kPainStart - 1] = time;
    } else {
        shared_->nextPlayTime[context] = time;
    }
}

SpeechSoundRange LookupSpeechSound(std::int16_t context, std::int16_t pedAudioType, std::int16_t voice, bool female) {
    // 0x4E5920 up to the random choice, for pain and the general, emergency, gang and GFD voices.
    SpeechSoundRange range;
    if (context < 0 || context >= speech_context::kCount || pedAudioType < 0 || pedAudioType >= 6) {
        return range;
    }
    const std::int16_t specific = SpecificContext(context, pedAudioType);
    range.specific = specific;
    if (specific < 0) {
        return range;
    }
    if (context > speech_context::kPainStart && context < speech_context::kPainEnd) {
        // 0x4E5976: Carl's pain voice for the player, else 1 + (gender == male).
        const std::int16_t painVoice = pedAudioType == audio_ped_type::kPlayer ? 0 : (female ? 1 : 2);
        if (specific >= kPainContexts) {
            return range;
        }
        range.bank = gSpeech.painVoiceBanks[painVoice];
        range.first = gSpeech.painSpeech[specific][painVoice][0];
        range.last = gSpeech.painSpeech[specific][painVoice][1];
        return range;
    }
    switch (pedAudioType) {
    case audio_ped_type::kGen:
        // 0x4E59E3: bytes, none when the first is 255.
        if (specific > 0x67 || voice < 0 || voice >= 0xD1) {
            return range;
        }
        range.bank = gSpeech.genVoiceBanks[voice];
        if (gSpeech.genSpeech[specific][voice][0] != 0xFF) {
            range.first = gSpeech.genSpeech[specific][voice][0];
            range.last = gSpeech.genSpeech[specific][voice][1];
        }
        return range;
    case audio_ped_type::kEmg:
        if (specific > 0x22 || voice < 0 || voice >= 0x2E) {
            return range;
        }
        range.bank = gSpeech.emgVoiceBanks[voice];
        range.first = gSpeech.emgSpeech[specific][voice][0];
        range.last = gSpeech.emgSpeech[specific][voice][1];
        return range;
    case audio_ped_type::kGang:
        if (specific > 0x70 || voice < 0 || voice >= 0x34) {
            return range;
        }
        range.bank = gSpeech.gangVoiceBanks[voice];
        range.first = gSpeech.gangSpeech[specific][voice][0];
        range.last = gSpeech.gangSpeech[specific][voice][1];
        return range;
    case audio_ped_type::kGfd:
        if (specific > 0x78 || voice < 0 || voice >= 0x12) {
            return range;
        }
        range.bank = gSpeech.gfdVoiceBanks[voice];
        range.first = gSpeech.gfdSpeech[specific][voice][0];
        range.last = gSpeech.gfdSpeech[specific][voice][1];
        return range;
    default:
        return range;
    }
}

std::int16_t PickSpeechSound(AudioSpeechShared& shared, CrtRandom& random, std::int16_t bank, std::int16_t first,
                             std::int16_t last) {
    // 0x4E5B69: up to 20 sounds from a random start; the first one not in the phrase memory wins,
    // otherwise the one remembered longest ago. The memory then moves down one entry.
    const std::int32_t count = last - first + 1;
    const std::int32_t start = AudioRandomInt(random, 0, last - first);
    const std::int16_t tries = static_cast<std::int16_t>(std::min(count, 20));
    struct Candidate {
        std::int16_t sound;
        std::int16_t memory;
    };
    std::array<Candidate, 20> candidates{};
    std::int16_t tried = 0;
    std::int16_t found = 0;
    std::int16_t soundId = -1;
    while (tried < tries && found != AudioSpeechShared::kPhraseMemory) {
        const auto sound = static_cast<std::int16_t>((start + tried) % count + first);
        soundId = sound;
        candidates[tried].sound = sound;
        for (found = 0; found < AudioSpeechShared::kPhraseMemory; ++found) {
            const AudioSpeechShared::Phrase& phrase = shared.phraseMemory[found];
            if (phrase.soundId == sound && phrase.bankId == bank) {
                candidates[tried].memory = found;
                break;
            }
        }
        ++tried;
    }
    if (tried == tries && found != AudioSpeechShared::kPhraseMemory) {
        std::int16_t best = 0;
        std::int16_t sound = candidates[0].sound;
        for (std::int16_t i = 0; i < tries; ++i) {
            if (candidates[i].memory > best) {
                sound = candidates[i].sound;
                best = candidates[i].memory;
            }
        }
        soundId = sound;
    }
    std::move_backward(shared.phraseMemory.begin(), shared.phraseMemory.end() - 1, shared.phraseMemory.end());
    shared.phraseMemory[0] = {soundId, bank};
    return soundId;
}

std::int16_t CanWePlayGlobalSpeechContext(AudioSpeechShared& shared, std::int16_t context, std::uint32_t now,
                                          std::uint32_t nextPlayTime) {
    // 0x4E5F10. The branches for a ped or player conversation in progress (the reserved slots
    // 0xB61400..0xB61410) are not ported: conversations never happen.
    std::int16_t tried = 0;
    std::int16_t slot = 0;
    for (; tried < 5; ++tried) {
        slot = static_cast<std::int16_t>((tried + shared.nextSpeechSlot) % 5);
        if (shared.slots[slot].status == AudioSpeechSlot::kFree) {
            break;
        }
    }
    if (tried == 5) {
        return -1;
    }
    shared.nextSpeechSlot = static_cast<std::int16_t>((slot + 1) % 5);
    if (context >= 0 && context < 0x168 && now < nextPlayTime) {
        return -1;
    }
    return slot;
}

std::int16_t AudioPedSpeechEntity::GetSoundAndBankIDs(std::int16_t context) {
    // 0x4E5920
    if (context < 0 || context >= speech_context::kCount || pedAudioType_ < 0 || pedAudioType_ >= 6) {
        return -1;
    }
    std::int16_t first = -1, last = -1;
    if (pedAudioType_ == audio_ped_type::kPlayer && !IsContextPain(context)) {
        const std::int16_t specific = SpecificContext(context, pedAudioType_);
        if (specific < 0 || specific >= kPlayerContexts) {
            return -1;
        }
        std::int16_t mood = shared_->GetCurrentCJMood();
        std::int16_t voice = shared_->GetVoiceForMood(mood);
        while (mood != cj_mood::kCr && gSpeech.playerSpeech[specific][voice][0] == -1) {
            mood = AudioSpeechShared::GetNextMoodToUse(mood);
            voice = shared_->GetVoiceForMood(mood);
        }
        bankId_ = gSpeech.playerVoiceBanks[voice];
        first = gSpeech.playerSpeech[specific][voice][0];
        last = gSpeech.playerSpeech[specific][voice][1];
    } else {
        const SpeechSoundRange range = LookupSpeechSound(context, pedAudioType_, voice_, female_);
        if (range.bank >= 0) {
            bankId_ = range.bank;
        }
        first = range.first;
        last = range.last;
    }
    if (first == -1) {
        return -1;
    }
    soundId_ = PickSpeechSound(*shared_, engine_->Random(), bankId_, first, last);
    return static_cast<std::int16_t>(soundId_ - first);
}

std::int16_t AudioPedSpeechEntity::CanWePlayGlobalSpeechContext(std::int16_t context) {
    return sa::CanWePlayGlobalSpeechContext(*shared_, context, engine_->Clock().timeMs, GetNextPlayTime(context));
}

AudioSpeechSlot* AudioPedSpeechEntity::CurrentSlot() {
    return slotId_ >= 0 && slotId_ < AudioSpeechShared::kSlots ? &shared_->slots[slotId_] : nullptr;
}

void AudioPedSpeechEntity::LoadAndPlaySpeech(std::uint32_t delayMs) {
    // 0x4E4840
    AudioSpeechSlot* slot = CurrentSlot();
    if (!slot || (slot->status != AudioSpeechSlot::kFree && slot->status != AudioSpeechSlot::kReserved)) {
        return;
    }
    engine_->Hardware().LoadSound(bankId_, soundId_, static_cast<std::int16_t>(AudioSpeechShared::kFirstBankSlot + slotId_));
    slot->status = AudioSpeechSlot::kLoading;
    slot->bankId = bankId_;
    slot->soundId = soundId_;
    slot->entity = this;
    slot->startPlaybackTime = engine_->Clock().timeMs + delayMs;
    slot->pedAudioType = pedAudioType_;
    slot->context = lastContext_;
    slot->forceAudible = forcedAudible_;
}

std::int16_t AudioPedSpeechEntity::Say(std::int16_t context, std::uint32_t startTimeDelayMs, float probability,
                                       bool overrideSilence, bool forceAudible, bool frontEnd) {
    // CPed::Say (0x5EFFE0) skips CTX_GLOBAL_NO_SPEECH; then AddSayEvent (0x4E6550). The delay gains
    // the int at 0xB61C10, which no code in the executable file writes (zero here).
    if (context == 0 || !initialised_ || shared_->allSpeechDisabled || speechForScriptsDisabled_) {
        return -1;
    }
    const AudioSpeechWorld& world = shared_->world;
    if (world.widescreen && !ImportantForWidescreen(pedAudioType_, context)) {
        return -1;
    }
    if (world.playingLogo) {
        return -1;
    }
    if (context == speech_context::kChat) {
        // 0x4E65BC: the frame counter's low six bits and no conversation.
        if ((engine_->Clock().frameCounter & 0x3F) != 0 || shared_->pedConversationHappening ||
            shared_->playerConversationHappening) {
            return -1;
        }
    } else if (context == speech_context::kCjDrowning && world.underWaterness < 0.5f) {
        return -1;
    }
    if (!AudioResolveProbability(engine_->Random(), probability)) {
        return -1;
    }
    if (speechDisabled_ && !overrideSilence) {
        return -1;
    }
    const bool pain = IsContextPain(context);
    if (pain || IsContextImportantForInterrupting(context)) {
        if (playingSpeech_) {
            const std::int16_t current = CurrentSlot() ? CurrentSlot()->context : -1;
            if ((IsContextPain(current) || IsContextImportantForInterrupting(current)) &&
                current != speech_context::kCjHighFall) {
                return -1;
            }
            StopCurrentSpeech();
        }
    } else if (playingSpeech_) {
        return -1;
    }
    const AudioSpeechPedState ped = ped_->SpeechState();
    if (!ped.alive && !pain) {
        return -1;
    }
    const bool importantForStreaming = ImportantForStreaming(pedAudioType_, context);
    if (importantForStreaming || forceAudible || frontEnd) {
        if (world.modelsRequested > 15 && world.vehicleRadioSettings) {
            return -1;
        }
    } else if (world.streamingVeryBusy) {
        return -1;
    }
    if (pedAudioType_ == audio_ped_type::kPlayer) {
        if (shared_->aPlayerSpeaking && !playingSpeech_ && ped.isFocusPlayer) {
            return -1;
        }
        if (!ped.isFocusPlayer) {
            return -1;
        }
    }
    const float dx = world.cameraPosition.x - ped.position.x;
    const float dy = world.cameraPosition.y - ped.position.y;
    const float dz = world.cameraPosition.z - ped.position.z;
    if (dx * dx + dy * dy + dz * dz > 1600.f) {
        return -1;
    }
    // The player's slot is the last one; it is checked before the sound is chosen (0x4E67A8).
    std::int16_t slot = -1;
    if (pedAudioType_ == audio_ped_type::kPlayer) {
        if (engine_->Clock().timeMs < GetNextPlayTime(context)) {
            return -1;
        }
        slot = AudioSpeechShared::kPlayerSlot;
    } else {
        slot = CanWePlayGlobalSpeechContext(context);
        if (slot < 0 || slot > 4) {
            return -1;
        }
    }
    const std::int16_t soundOffset = GetSoundAndBankIDs(context);
    if (soundOffset < 0) {
        return -1;
    }
    SetNextPlayTime(context);
    eventVolume_ = engine_->DefaultVolume(kSpeechEvent);
    forcedAudible_ = forceAudible;
    frontEnd_ = frontEnd;
    if (ped.inPlayerVehicle && context != speech_context::kStomachRumble) {
        frontEnd_ = true;
    }
    if (pedAudioType_ == audio_ped_type::kPlayer) {
        eventVolume_ += 3.f;
    }
    slotId_ = slot;
    playingSpeech_ = true;
    if (pedAudioType_ == audio_ped_type::kPlayer) {
        shared_->aPlayerSpeaking = true;
    }
    lastContext_ = context;
    eventVolume_ += shared_->GetSpeechContextVolumeOffset(context);
    LoadAndPlaySpeech(startTimeDelayMs);
    return soundOffset;
}

void AudioPedSpeechEntity::StopCurrentSpeech() {
    // 0x4E3FB0. The facial task (CTaskComplexFacial) is not ported.
    if (!initialised_ || !playingSpeech_) {
        return;
    }
    AudioSpeechSlot* slot = CurrentSlot();
    if (slot) {
        if (slot->status == AudioSpeechSlot::kPlaying && sound_) {
            AudioSound* sound = sound_;
            sound_ = nullptr;
            sound->StopSoundAndForget();
        }
        const bool reserved = slot->reservedForPedConversation || slot->reservedForPlayerConversation;
        const bool ped = slot->reservedForPedConversation, player = slot->reservedForPlayerConversation;
        *slot = AudioSpeechSlot{};
        slot->status = reserved ? AudioSpeechSlot::kReserved : AudioSpeechSlot::kFree;
        slot->reservedForPedConversation = ped;
        slot->reservedForPlayerConversation = player;
    }
    playingSpeech_ = false;
    if (pedAudioType_ == audio_ped_type::kPlayer) {
        shared_->aPlayerSpeaking = false;
    }
    slotId_ = -1;
}

void AudioPedSpeechEntity::PlayLoadedSound() {
    // 0x4E5CD0
    if (!ped_) {
        return;
    }
    AudioPlayParams p;
    p.bankSlot = static_cast<std::int16_t>(AudioSpeechShared::kFirstBankSlot + slotId_);
    p.soundId = soundId_;
    p.entity = this;
    if (frontEnd_) {
        p.position = {0.f, 1.f, 0.f};
        p.volume = 3.f;
        p.rollOff = 1.f;
        p.flags = kSoundFrontEnd | kSoundUncancellable | kSoundRequestUpdates | kSoundUnduckable | kSoundIncompressible;
    } else {
        p.position = ped_->SpeechState().position;
        p.volume = eventVolume_;
        p.rollOff = shared_->world.vehicleRadioSettings ? 3.f : 2.f;
        p.flags = kSoundUncancellable | kSoundRequestUpdates;
    }
    if (forcedAudible_) {
        p.volume = 3.f;
    }
    sound_ = engine_->Sounds().PlaySound(p);
    AudioSpeechSlot* slot = CurrentSlot();
    if (!slot) {
        return;
    }
    if (sound_) {
        slot->sound = sound_;
        slot->status = AudioSpeechSlot::kPlaying;
        return;
    }
    *slot = AudioSpeechSlot{};
    playingSpeech_ = false;
    if (pedAudioType_ == audio_ped_type::kPlayer) {
        shared_->aPlayerSpeaking = false;
    }
    slotId_ = -1;
}

void AudioPedSpeechEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4E3520
    AudioSpeechSlot* slot = CurrentSlot();
    if (position == -1) {
        playingSpeech_ = false;
        if (pedAudioType_ == audio_ped_type::kPlayer) {
            shared_->aPlayerSpeaking = false;
        }
        if (slot) {
            *slot = AudioSpeechSlot{};
        }
        sound_ = nullptr;
        soundId_ = -1;
        bankId_ = -1;
        slotId_ = -1;
        forcedAudible_ = false;
        return;
    }
    if (slot) {
        slot->status = AudioSpeechSlot::kPlaying;
    }
    // A headless talking ped stops its speech (bIsTalking with the head removed): not ported.
    if (!frontEnd_ && ped_) {
        sound.SetPosition(ped_->SpeechState().position);
    }
}


std::int16_t VehicleTypeForAudio(std::int8_t typeForName) {
    // 0x4F4F00: MOVSX of the byte, then an unsigned compare with 0x26 (negative values are 2).
    switch (typeForName) {
    case 0: case 1: case 2: case 4: case 5: case 9: case 10: case 14: case 22: case 23: case 31: case 38:
        return 0;
    case 25: case 29: case 30:
        return 1;
    default:
        return 2;
    }
}

void SlowDragPedOutSpeech(std::int16_t vehicleTypeForAudio, bool victimFemaleForAudio, CrtRandom& random,
                          const std::function<bool(bool jacker, std::int16_t context)>& say) {
    // 0x6497A0: the ped in the seat.
    const auto victim = [&] {
        return say(false, vehicleTypeForAudio == 0 ? speech_context::kJackedCar : speech_context::kJackedGeneric);
    };
    // 0x6497F0: the jacker; a bike first, then any other type but a car.
    const auto jacker = [&] {
        if (vehicleTypeForAudio == 1) {
            return say(true, speech_context::kJackingBike);
        }
        if (vehicleTypeForAudio != 0) {
            return say(true, speech_context::kJackingGeneric);
        }
        return say(true, victimFemaleForAudio ? speech_context::kJackingCarFem : speech_context::kJackingCarMale);
    };
    // 0x64E0EF: (rand() & 0x3FF) <= 0x200 lets the ped in the seat speak first.
    if ((random.Next() & 0x3FF) <= 0x200) {
        if (!victim()) {
            jacker();
        }
    } else if (!jacker()) {
        victim();
    }
}


namespace exe_tables {
namespace {

template <typename Array>
void ReadInt16s(ExeReader& reader, std::uint32_t address, Array& array) {
    std::int16_t* values = reinterpret_cast<std::int16_t*>(&array);
    for (std::uint32_t i = 0; i < sizeof(array) / sizeof(std::int16_t); ++i) {
        values[i] = reader.I16(address + 2 * i);
    }
}

}

bool LoadAudioSpeech(ExeReader& reader) {
    auto tables = std::make_unique<SpeechTables>();
    SpeechTables& s = *tables;
    for (std::uint32_t entry = 0x8C6A68;; entry += 16) {
        std::array<std::int16_t, 8> row{};
        for (std::uint32_t i = 0; i < 8; ++i) {
            row[i] = reader.I16(entry + 2 * i);
        }
        s.contexts.push_back(row);
        if (!reader.Ok() || row[0] == -1) {
            break;
        }
        if (s.contexts.size() > speech_context::kCount + 1) {
            reader.Fail("the context lookup has no -1 terminator");
            break;
        }
    }
    ReadInt16s(reader, 0x8BBEF8, s.playerSpeech);
    ReadInt16s(reader, 0x8BBED0, s.playerVoiceBanks);
    ReadInt16s(reader, 0x8C64B8, s.painSpeech);
    ReadInt16s(reader, 0x8C64AC, s.painVoiceBanks);
    std::uint8_t* gen = &s.genSpeech[0][0][0];
    for (std::uint32_t i = 0; i < sizeof(s.genSpeech); ++i) {
        gen[i] = reader.U8(0x8AF8A8 + i);
    }
    ReadInt16s(reader, 0x8AF700, s.genVoiceBanks);
    ReadInt16s(reader, 0x8BA4D0, s.emgSpeech);
    ReadInt16s(reader, 0x8BA470, s.emgVoiceBanks);
    ReadInt16s(reader, 0x8BE620, s.gangSpeech);
    ReadInt16s(reader, 0x8BE5B8, s.gangVoiceBanks);
    ReadInt16s(reader, 0x8C42B0, s.gfdSpeech);
    ReadInt16s(reader, 0x8C4288, s.gfdVoiceBanks);
    constexpr std::uint32_t kVoiceNames[5][2] = {
        {0x8AE6A8, 0x8AF6FC}, {0x8BA0D8, 0x8BA470}, {0x8BBD40, 0x8BBED0}, {0x8BE1A8, 0x8BE5B8}, {0x8C4120, 0x8C4288}};
    for (std::size_t type = 0; type < 5; ++type) {
        for (std::uint32_t at = kVoiceNames[type][0]; at < kVoiceNames[type][1]; at += 20) {
            s.voiceNames[type].push_back(reader.String(at, 20));
        }
    }
    for (std::uint32_t i = 0; i < 6; ++i) {
        s.audioPedTypeNames.push_back(reader.String(reader.U32(0x8C8108 + 4 * i), 32));
    }
    if (!reader.Ok()) {
        return false;
    }
    gSpeech = std::move(s);
    return true;
}

}

}
