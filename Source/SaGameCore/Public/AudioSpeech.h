#pragma once

#include "AudioSoundManager.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>
#include <utility>
#include <vector>

namespace sa {

class AudioEngine;
class CrtRandom;
class AudioPedSpeechEntity;

// eGlobalSpeechContext values the ported callers say.
namespace speech_context {
constexpr std::int16_t kBlocked = 22, kBump = 28, kChat = 45, kCrashBike = 66, kCrashCar = 67, kCrashGeneric = 68,
                       kFight = 89, kJackedCar = 118, kJackedGeneric = 119, kJackedOnStreet = 120,
                       kJackingBike = 121, kJackingCarFem = 122, kJackingCarMale = 123, kJackingGeneric = 124,
                       kPullGun = 176, kShoot = 182, kStomachRumble = 337, kBreathing = 338, kPainStart = 339, kPainOnFire = 346,
                       kPainHigh = 344, kPainLow = 345, kCjStrain = 354, kCjStrainExhale = 355, kCjSwimGasp = 356,
                       kCjDrowning = 357, kCjHighFall = 358, kPainEnd = 359, kCount = 360;
}

// eAudioPedType: CAEPedSpeechAudioEntity::m_PedAudioType.
namespace audio_ped_type {
constexpr std::int16_t kGen = 0, kEmg = 1, kPlayer = 2, kGang = 3, kGfd = 4, kSpc = 5;
}

// eCJMood (0x4E53B0).
namespace cj_mood {
constexpr std::int16_t kUnknown = -1, kAg = 0, kAr = 1, kCd = 2, kCf = 3, kCg = 4, kCr = 5, kPg = 6, kPr = 7,
                       kWg = 8, kWr = 9;
}

// What GetCurrentCJMood (0x4E53B0) and GetSpeechContextVolumeOffset (0x4E4AE0) read from the game:
// the wanted level, CTheScripts::LastMissionPassedTime, CStats and the player's group and clothes.
// The defaults are a new game after CStats::Init.
struct AudioCjMoodInputs {
    bool hasPlayer{true};
    std::int32_t wantedLevel{};
    std::int32_t lastMissionPassedTime{-1};
    float fat{}, muscle{}, clothesRespect{}, fashionBudget{};
    bool dressedForGangSpeech{}; // IsCJDressedInForGangSpeech (0x4E4270)
    // CPedGroupMembership::CountMembersExcludingLeader of the player's group, and for exactly one
    // member whether it is PED_TYPE_GANG2 or Ryder, Sweet or Smoke.
    std::int32_t groupMembers{};
    bool groupMemberIsGang{};
};

// What the frame provides that AddSayEvent (0x4E6550) checks: the camera, widescreen, the game
// state, streaming and the radio vehicle.
struct AudioSpeechWorld {
    Vector3 cameraPosition{};
    bool widescreen{};
    bool playingLogo{};             // CGameLogic::GameState == GAME_STATE_PLAYING_LOGO
    bool streamingVeryBusy{};       // CStreaming::IsVeryBusy
    std::int32_t modelsRequested{}; // CStreaming::ms_numModelsRequested
    bool vehicleRadioSettings{};    // CAEVehicleAudioEntity::s_pVehicleAudioSettingsForRadio != nullptr
    float underWaterness{};         // CWeather::UnderWaterness
};

// CAEPedSpeechSlot (0x1C bytes at 0xB61C38).
struct AudioSpeechSlot {
    enum Status : std::int16_t { kFree = 0, kLoading = 1, kWaiting = 2, kRequested = 3, kReserved = 4, kPlaying = 5 };
    std::int16_t status{kFree};
    AudioPedSpeechEntity* entity{};
    AudioSound* sound{};
    std::int16_t soundId{-1};
    std::int16_t bankId{-1};
    std::uint32_t startPlaybackTime{};
    std::int16_t context{-1};
    std::int16_t pedAudioType{-1};
    bool forceAudible{};
    bool reservedForPedConversation{};
    bool reservedForPlayerConversation{};
};

// CAEPedSpeechAudioEntity's statics (0xB613D0..0xB61CE0): the six speech bank slots (the last one
// is the player's), the phrase memory, the global contexts' next play times and CJ's mood
// overrides. AudioEngine owns one.
class SA_CORE_API AudioSpeechShared {
public:
    // One declarator per declaration: MSVC rejects the later ones of a list in a dll-interface
    // class (C2487) when SaGameCore is built as a DLL (editor targets).
    static constexpr std::int16_t kSlots = 6;
    static constexpr std::int16_t kPlayerSlot = 5;
    static constexpr std::int16_t kFirstBankSlot = 20;
    static constexpr std::int16_t kPhraseMemory = 150;

    // StaticInitialise (0x5B98C0): Reset, then the next play times drawn a second time.
    void StaticInitialise(AudioEngine& engine);
    // Reset (0x4E37B0).
    void Reset();
    // Service (0x4E3710): loaded speech starts at its time; s_bForceAudible.
    void Service();
    std::int16_t GetCurrentCJMood();
    static std::int16_t GetNextMoodToUse(std::int16_t mood);
    std::int16_t GetVoiceForMood(std::int16_t mood);
    float GetSpeechContextVolumeOffset(std::int16_t context) const;
    // SetCJMood (0x4E3ED0).
    void SetCJMood(std::int16_t basicMood, std::uint32_t overrideTimeMs, std::int16_t gangBanging,
                   std::int16_t fat, std::int16_t wellDressed);

    AudioCjMoodInputs moodInputs;
    // Filled by the host before Service each frame.
    AudioSpeechWorld world;
    std::array<AudioSpeechSlot, kSlots> slots{};
    struct Phrase {
        std::int16_t soundId{-1};
        std::int16_t bankId{-1};
    };
    std::array<Phrase, kPhraseMemory> phraseMemory{};
    std::array<std::uint32_t, speech_context::kCount> nextPlayTime{};
    std::int16_t nextSpeechSlot{};
    bool allSpeechDisabled{};
    bool aPlayerSpeaking{};
    bool forceAudible{};
    bool pedConversationHappening{};
    bool playerConversationHappening{};
    std::int16_t cjBasicMood{cj_mood::kUnknown};
    std::int16_t cjGangBanging{-1}, cjFat{-1}, cjWellDressed{-1};
    std::uint32_t cjMoodOverrideTime{};

private:
    friend class AudioPedSpeechEntity;
    AudioEngine* engine_{};
};

// The ped as its speech reads it (CPed through m_Entity).
struct AudioSpeechPedState {
    Vector3 position{};
    bool alive{true};             // CPed::IsAlive (0x5E0170)
    bool isFocusPlayer{true};     // FindPlayerPed() == the ped
    bool inPlayerVehicle{};       // in a vehicle (bInVehicle) that is FindPlayerVehicle
};

class SA_CORE_API AudioSpeechSource : public AudioPhysical {
public:
    virtual AudioSpeechPedState SpeechState() const = 0;
    Vector3 AudioPosition() const override { return SpeechState().position; }
};

// CPedModelInfo's voice fields (+0x3C type, +0x3E first, +0x40 last, +0x42 next voice):
// CFileLoader::LoadPedObject (0x5B7420) reads them with GetAudioPedType and GetVoice, and each
// new ped of the model takes the next voice (IncrementVoice, 0x4C7300).
struct AudioPedVoice {
    std::int16_t type{-1};
    std::int16_t voiceMin{-1};
    std::int16_t voiceMax{-1};
    std::int16_t voice{-1};
    // CPedModelInfo::IncrementVoice (0x4C7300).
    void IncrementVoice();
};

// CAEPedSpeechAudioEntity::GetAudioPedType (0x4E3C60): PED_TYPE_GEN..PED_TYPE_SPC, else -1.
SA_CORE_API std::int16_t AudioPedTypeFromName(std::string_view name);
// CAEPedSpeechAudioEntity::GetVoice (0x4E3CD0): the voice's index in its type's names, else -1
// (special peds have none).
SA_CORE_API std::int16_t AudioVoiceFromName(std::string_view name, std::int16_t pedAudioType);
// The voice of a peds.ide line: its last three fields (type, first voice, last voice).
SA_CORE_API AudioPedVoice AudioPedVoiceFromIde(std::string_view type, std::string_view first, std::string_view last);
// The peds section of an IDE file as CFileLoader::LoadPedObject (0x5B7420) reads the voices: the
// model id and the 12th..14th fields (commas count as spaces).
SA_CORE_API std::vector<std::pair<std::int32_t, AudioPedVoice>> LoadPedVoices(std::string_view ideText);

// GetSoundAndBankIDs (0x4E5920) up to its random choice, for pain and every voice but the
// player's (whose voice follows CJ's mood): the specific context, the voice's bank and the first
// and last sound (-1: none).
struct SpeechSoundRange {
    std::int16_t specific{-1};
    std::int16_t bank{-1};
    std::int16_t first{-1};
    std::int16_t last{-1};
};
SA_CORE_API SpeechSoundRange LookupSpeechSound(std::int16_t context, std::int16_t pedAudioType, std::int16_t voice,
                                               bool female);
// The rest of GetSoundAndBankIDs (0x4E5B69): the sound drawn from first..last against the phrase
// memory, which then remembers it.
SA_CORE_API std::int16_t PickSpeechSound(AudioSpeechShared& shared, CrtRandom& random, std::int16_t bank,
                                         std::int16_t first, std::int16_t last);
// CanWePlayGlobalSpeechContext (0x4E5F10) without conversations: the first free slot of 0..4 from
// the rotating start (which moves past it), -1 when none is free or the context's next play time
// (the global one, or the ped's own for pain) is still to come.
SA_CORE_API std::int16_t CanWePlayGlobalSpeechContext(AudioSpeechShared& shared, std::int16_t context,
                                                      std::uint32_t now, std::uint32_t nextPlayTime);

// CAEVehicleAudioEntity::GetVehicleTypeForAudio (0x4F4F00) of an enabled entity with a vehicle:
// 0 car, 1 bike, 2 anything else, by tVehicleAudioSettings' type for names (+0x1C, read signed).
SA_CORE_API std::int16_t VehicleTypeForAudio(std::int8_t typeForName);

// CTaskSimpleCarSlowDragPedOut::ProcessPed (0x64E0EA) when the pull-out starts: one rand() picks
// whether the ped in the seat (0x6497A0: JACKED_CAR in a car, else JACKED_GENERIC) or the jacker
// (0x6497F0: JACKING_BIKE, JACKING_GENERIC, or in a car JACKING_CAR_FEM / _MALE by the victim's
// IsPedFemaleForAudio) speaks first; the other speaks only when that CPed::Say returned -1.
// `say(jacker, context)` is CPed::Say(context, 0) of that ped and returns whether it spoke.
SA_CORE_API void SlowDragPedOutSpeech(std::int16_t vehicleTypeForAudio, bool victimFemaleForAudio, CrtRandom& random,
                                      const std::function<bool(bool jacker, std::int16_t context)>& say);

// CAEPedSpeechAudioEntity (0x4E3520..0x4E69E0) from the executable: the player, pain and the
// general, emergency, gang and GFD voices. Conversations (Request*Conversation), scripted speech,
// special peds' voices (GetVoiceAndTypeForSpecialPed) and the facial task are not ported.
class SA_CORE_API AudioPedSpeechEntity final : public AudioEntity {
public:
    // Initialise (0x4E68D0) for a ped of the given audio type and voice (the player: kPlayer, -1).
    void Initialise(AudioEngine& engine, AudioSpeechSource* ped, std::int16_t pedAudioType, std::int16_t voice,
                    bool female);
    // Initialise (0x4E68D0) for a ped of a model: the model's audio type and its next voice
    // (IncrementVoice), female for PED_TYPE_CIVFEMALE (5) and PED_TYPE_PROSTITUTE (22). A special
    // ped (type 5) or a model without a voice stays silent; returns whether the ped can speak.
    bool InitialiseForModel(AudioEngine& engine, AudioSpeechSource* ped, AudioPedVoice& model, std::int32_t pedType);
    bool Initialised() const { return initialised_; }
    // IsPedFemaleForAudio (0x4E4150).
    bool IsPedFemaleForAudio() const { return initialised_ && female_; }
    std::int16_t PedAudioType() const { return pedAudioType_; }
    std::int16_t Voice() const { return voice_; }
    void Terminate();
    // AddSayEvent (0x4E6550) through CPed::Say (0x5EFFE0): the sound offset within the context, or -1.
    std::int16_t Say(std::int16_t context, std::uint32_t startTimeDelayMs = 0,
                     float probability = 1.f, bool overrideSilence = false, bool forceAudible = false,
                     bool frontEnd = false);
    void StopCurrentSpeech();
    void PlayLoadedSound();
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;
    bool IsPlayingSpeech() const { return playingSpeech_; }
    std::int16_t LastContext() const { return lastContext_; }
    std::int16_t SoundId() const { return soundId_; }
    std::int16_t BankId() const { return bankId_; }

private:
    bool IsContextPain(std::int16_t context) const;
    std::uint32_t GetNextPlayTime(std::int16_t context) const;
    void SetNextPlayTime(std::int16_t context);
    std::int16_t GetSoundAndBankIDs(std::int16_t context);
    // CanWePlayGlobalSpeechContext (0x4E5F10) without the conversations: the free slot 0..4 from
    // the rotating start, or -1.
    std::int16_t CanWePlayGlobalSpeechContext(std::int16_t context);
    void LoadAndPlaySpeech(std::uint32_t delayMs);
    AudioSpeechSlot* CurrentSlot();

    AudioEngine* engine_{};
    AudioSpeechShared* shared_{};
    AudioSpeechSource* ped_{};
    bool initialised_{};
    std::int16_t pedAudioType_{-1};
    std::int16_t voice_{-1};
    bool female_{};
    bool playingSpeech_{};
    bool speechDisabled_{};
    bool speechForScriptsDisabled_{};
    bool frontEnd_{};
    bool forcedAudible_{};
    AudioSound* sound_{};
    std::int16_t soundId_{-1};
    std::int16_t bankId_{-1};
    std::int16_t slotId_{-1};
    float eventVolume_{-100.f};
    std::int16_t lastContext_{-1};
    std::array<std::uint32_t, speech_context::kPainEnd - speech_context::kPainStart - 1> nextTimeCanSayPain_{};
};

}
