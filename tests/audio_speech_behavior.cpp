#include "AudioEngine.h"
#include "ExeTablesForTests.h"

#include <cmath>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

struct Player final : sa::AudioSpeechSource {
    sa::AudioSpeechPedState state;
    sa::AudioSpeechPedState SpeechState() const override { return state; }
};

void MoodChecks() {
    Check(sa::AudioSpeechShared::GetNextMoodToUse(sa::cj_mood::kPg) == sa::cj_mood::kAg, "PG falls back to AG");
    Check(sa::AudioSpeechShared::GetNextMoodToUse(sa::cj_mood::kPr) == sa::cj_mood::kAr, "PR falls back to AR");
    Check(sa::AudioSpeechShared::GetNextMoodToUse(sa::cj_mood::kWg) == sa::cj_mood::kCg, "WG falls back to CG");
    Check(sa::AudioSpeechShared::GetNextMoodToUse(sa::cj_mood::kCd) == sa::cj_mood::kCr, "the rest fall back to CR");
}

struct Frames {
    sa::AudioEngine& engine;
    sa::AudioFrameInputs in;
    std::uint64_t realTime{100000};
    std::vector<float> out = std::vector<float>(1600 * 2);
    double energy{};

    void Step(int count = 1) {
        for (int i = 0; i < count; ++i) {
            in.clock.frameCounter++;
            in.clock.timeMs += 33;
            realTime += 33;
            engine.Service(in);
            std::fill(out.begin(), out.end(), 0.f);
            engine.Hardware().Mix(out.data(), 1600, 48000);
            for (float v : out) {
                energy += static_cast<double>(v) * v;
            }
        }
    }
};

void GameChecks(const std::string& dir) {
    sa::StdAudioFileSystem fs(dir);
    sa::CrtRandom random(11);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    Frames f{engine};
    f.in.clock.timeMs = 1000;
    f.in.listener.hasPlayer = true;
    f.in.listener.position = {0.f, -4.f, 2.f};
    engine.Hardware().SetRealTimeSource([&] { return f.realTime; });
    f.Step(30);
    Check(engine.InitialisePostLoading(), "resident banks load");

    sa::AudioSpeechShared& shared = engine.Speech();
    // Initialise runs before the first frame, at time zero.
    bool initialTimes = true;
    for (std::uint32_t time : shared.nextPlayTime) {
        initialTimes = initialTimes && time >= 3000 && time <= 7000;
    }
    Check(initialTimes, "StaticInitialise draws 3..7 s for every context");
    shared.world.cameraPosition = f.in.listener.position;
    Check(shared.GetCurrentCJMood() == sa::cj_mood::kCr, "a new game's CJ is in the CR mood");
    shared.moodInputs.groupMembers = 2;
    Check(shared.GetCurrentCJMood() == sa::cj_mood::kCg, "with two followers he is gang banging");
    shared.moodInputs.wantedLevel = 4;
    Check(shared.GetCurrentCJMood() == sa::cj_mood::kPg, "four stars and a gang: PG");
    shared.moodInputs = {};
    shared.moodInputs.fat = 700.f;
    Check(shared.GetCurrentCJMood() == sa::cj_mood::kCf, "fat CJ: CF");
    Check(std::fabs(shared.GetSpeechContextVolumeOffset(sa::speech_context::kCjStrain) - -2.7f) < 1e-4f,
          "the strain offset at fat 700: (0.7 + 1) / 2 * 18 - 18");
    shared.moodInputs = {};
    Check(std::fabs(shared.GetSpeechContextVolumeOffset(sa::speech_context::kCjStrain) - -9.f) < 1e-5f,
          "the strain offset of a new game is -9 dB");

    Player cj;
    sa::AudioPedSpeechEntity speech;
    speech.Initialise(engine, &cj, sa::audio_ped_type::kPlayer, -1, false);

    // Pain needs no wait: m_NextTimeCanSayPain starts at zero.
    const std::uint32_t saidAt = f.in.clock.timeMs;
    const std::int16_t first = speech.Say(sa::speech_context::kPainLow);
    Check(first >= 0 && first <= 20, "CJ says a low pain sound (21 in the range)");
    Check(speech.BankId() == 144 && speech.SoundId() == 101 + first, "from the PAIN_A bank of Carl");
    Check(speech.IsPlayingSpeech() && shared.aPlayerSpeaking, "the player is speaking");
    Check(shared.slots[sa::AudioSpeechShared::kPlayerSlot].status == sa::AudioSpeechSlot::kLoading,
          "the player's slot loads the sound");
    Check(speech.Say(sa::speech_context::kPainLow) == -1, "pain does not interrupt pain");
    const double before = f.energy;
    bool played = false;
    for (int i = 0; i < 300 && speech.IsPlayingSpeech(); ++i) {
        f.Step();
        played = played || shared.slots[sa::AudioSpeechShared::kPlayerSlot].status == sa::AudioSpeechSlot::kPlaying;
    }
    Check(played, "the loaded speech plays");
    Check(f.energy > before + 1.0, "and is heard");
    Check(!speech.IsPlayingSpeech() && !shared.aPlayerSpeaking, "the finished speech frees the player");
    Check(shared.slots[sa::AudioSpeechShared::kPlayerSlot].status == sa::AudioSpeechSlot::kFree, "and the slot");

    // The repeat time (2000 ms + 1..1000) holds the context back.
    if (f.in.clock.timeMs < saidAt + 2001) {
        Check(speech.Say(sa::speech_context::kPainLow) == -1, "the context waits for its repeat time");
    }

    // The phrase memory: twenty tries from a random start find a sound not said yet.
    std::set<std::int16_t> said{static_cast<std::int16_t>(101 + first)};
    int distinct = 1;
    for (int n = 0; n < 19; ++n) {
        f.Step(100);
        const std::int16_t offset = speech.Say(sa::speech_context::kPainLow);
        if (offset < 0) {
            Check(false, "a low pain sound after the repeat time");
            break;
        }
        distinct += said.insert(static_cast<std::int16_t>(101 + offset)).second ? 1 : 0;
        speech.StopCurrentSpeech();
    }
    Check(distinct == 20, "twenty low pain sounds in a row are all different");

    // A high fall interrupts nothing important but is interrupted by pain; strain is pain too.
    f.Step(100);
    Check(speech.Say(sa::speech_context::kCjHighFall) >= 0, "CJ screams in a high fall");
    Check(speech.Say(sa::speech_context::kPainHigh) >= 0, "landing pain cuts the fall scream");
    Check(speech.LastContext() == sa::speech_context::kPainHigh, "the pain is the current speech");
    speech.StopCurrentSpeech();

    // CJ's voice (SPC_PA): the CR mood draws CR (700) or CR2 (701).
    f.Step(250);
    const std::int16_t line = speech.Say(334);
    Check(line >= 0, "CJ says a player line once its context's first wait is over");
    Check(speech.BankId() == 700 || speech.BankId() == 701, "in the CR voice of a new game");
    played = false;
    for (int i = 0; i < 300 && speech.IsPlayingSpeech(); ++i) {
        f.Step();
        played = played || shared.slots[sa::AudioSpeechShared::kPlayerSlot].status == sa::AudioSpeechSlot::kPlaying;
    }
    Check(played, "the player line plays");

    // Far from the camera nobody hears it, so nothing is said.
    f.Step(200);
    cj.state.position = {100.f, 0.f, 0.f};
    Check(speech.Say(sa::speech_context::kPainLow) == -1, "over 40 m from the camera: silence");
    cj.state.position = {};
    speech.Terminate();

    // A general ped (male01's VOICE_GEN_MALE01) answers a bump from a free slot 0..4 of its bank.
    f.Step(300);
    sa::AudioPedVoice male01 = sa::AudioPedVoiceFromIde("PED_TYPE_GEN", "VOICE_GEN_MALE01", "VOICE_GEN_MALE01");
    Player walker;
    walker.state.isFocusPlayer = false;
    walker.state.position = {2.f, 0.f, 0.f};
    sa::AudioPedSpeechEntity pedSpeech;
    Check(pedSpeech.InitialiseForModel(engine, &walker, male01, 7), "male01 can speak");
    Check(male01.voice == male01.voiceMin, "a single-voice model keeps its voice");
    const std::int16_t bump = pedSpeech.Say(sa::speech_context::kBump);
    Check(bump >= 0, "the ped says a bump line");
    Check(pedSpeech.BankId() >= 429 && pedSpeech.BankId() < 429 + 209, "from its general voice bank");
    bool pedSlot = false;
    for (std::int16_t s = 0; s < 5; ++s) {
        pedSlot = pedSlot || shared.slots[s].entity == &pedSpeech;
    }
    Check(pedSlot && shared.slots[sa::AudioSpeechShared::kPlayerSlot].entity != &pedSpeech, "in one of the five ped slots");
    const double beforeBump = f.energy;
    played = false;
    for (int i = 0; i < 300 && pedSpeech.IsPlayingSpeech(); ++i) {
        f.Step();
        for (std::int16_t s = 0; s < 5; ++s) {
            played = played || shared.slots[s].status == sa::AudioSpeechSlot::kPlaying;
        }
    }
    Check(played && f.energy > beforeBump + 1.0, "the bump line plays and is heard");
    Check(pedSpeech.Say(sa::speech_context::kBump) == -1, "the bump context waits for its 7 s repeat time");
    pedSpeech.Terminate();
    std::cout << "speech: first pain offset " << first << ", line " << line << ", energy " << f.energy << '\n';
}

}

void VoiceChecks() {
    // CFileLoader::LoadPedObject's voice fields (GetAudioPedType 0x4E3C60, GetVoice 0x4E3CD0).
    Check(sa::AudioPedTypeFromName("PED_TYPE_GEN") == 0 && sa::AudioPedTypeFromName("PED_TYPE_SPC") == 5,
          "audio ped type names");
    Check(sa::AudioPedTypeFromName("ped_type_gen") == -1, "the names are compared exactly");
    Check(sa::AudioVoiceFromName("VOICE_GEN_BBDYG1", 0) == 0, "the first general voice");
    Check(sa::AudioVoiceFromName("VOICE_GFD_BARBARA", 4) == 0 && sa::AudioVoiceFromName("VOICE_GEN_BBDYG1", 4) == -1,
          "voices are looked up in their own type's names");
    // IncrementVoice (0x4C7300) walks min..max and wraps.
    sa::AudioPedVoice voice{0, 3, 5, 3};
    voice.IncrementVoice();
    voice.IncrementVoice();
    Check(voice.voice == 5, "the next voices");
    voice.IncrementVoice();
    Check(voice.voice == 3, "after the last comes the first");
    const auto voices = sa::LoadPedVoices(
        "peds\n7, male01, male01, CIVMALE, STAT_SENSIBLE_GUY, man, 0, 0, man, 1,4, PED_TYPE_GEN, VOICE_GEN_MALE01, "
        "VOICE_GEN_MALE01\t\t\nend\n");
    Check(voices.size() == 1 && voices[0].first == 7 && voices[0].second.type == 0 &&
              voices[0].second.voiceMin == sa::AudioVoiceFromName("VOICE_GEN_MALE01", 0) && voices[0].second.voiceMin >= 0,
          "a PEDS.IDE line gives the model's voice");
}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    MoodChecks();
    VoiceChecks();
    if (argc > 1) {
        GameChecks(argv[1]);
    }
    if (failures == 0) {
        std::cout << "audio_speech_behavior passed\n";
    }
    return failures == 0 ? 0 : 1;
}
