// Ped speech: with a fixture from tools/prepare_ped_speech_oracle.py, a comparison of the voice
// lookup, voice rotation, sound choice and slot choice with the executable
// (docs/notes/ped-appear.ru.md). Without a fixture only the behaviour checks run.
#include "AudioSpeech.h"
#include "Weather.h"
#include "ExeTablesForTests.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;

namespace {

int failures{};
std::size_t line{};

void Check(bool ok, const std::string& what) {
    if (!ok && failures++ < 40) {
        std::cerr << "line " << line << ": " << what << '\n';
    }
}

// The phrase memory an 'S' case starts from (tools/prepare_ped_speech_oracle.py memory_entries).
void FillMemory(AudioSpeechShared& shared, std::uint32_t seed, std::int16_t bank) {
    std::uint32_t x = seed;
    for (auto& phrase : shared.phraseMemory) {
        x = x * 1103515245u + 12345u;
        const std::uint32_t a = x >> 16;
        x = x * 1103515245u + 12345u;
        const std::uint32_t b = x >> 16;
        phrase.soundId = static_cast<std::int16_t>(a % 48);
        phrase.bankId = static_cast<std::int16_t>(b % 3 ? bank : b % 700);
    }
}

void Behaviour() {
    AudioSpeechShared shared;
    shared.slots[0].status = AudioSpeechSlot::kPlaying;
    shared.nextSpeechSlot = 0;
    Check(CanWePlayGlobalSpeechContext(shared, 28, 100, 50) == 1, "the first free slot after a busy one");
    Check(shared.nextSpeechSlot == 2, "the start moves past it");
    Check(CanWePlayGlobalSpeechContext(shared, 28, 100, 200) == -1, "a context waiting for its time");
    Check(shared.nextSpeechSlot == 3, "moves the start all the same");
    const SpeechSoundRange none = LookupSpeechSound(28, audio_ped_type::kSpc, 0, false);
    Check(none.first == -1, "special peds have no table");

    // GetVehicleTypeForAudio: cars, bikes and the rest; negative bytes are not cars.
    Check(VehicleTypeForAudio(0) == 0 && VehicleTypeForAudio(38) == 0, "car types");
    Check(VehicleTypeForAudio(25) == 1 && VehicleTypeForAudio(30) == 1, "bike types");
    Check(VehicleTypeForAudio(3) == 2 && VehicleTypeForAudio(39) == 2 && VehicleTypeForAudio(-1) == 2, "other types");

    // The slow pull-out's lines: the first draw (41 & 0x3FF = 41) lets the victim speak first.
    struct Said {
        bool jacker;
        std::int16_t context;
    };
    const auto run = [](std::int16_t type, bool female, std::uint32_t seed, bool firstSpeaks) {
        std::vector<Said> said;
        CrtRandom random(seed);
        SlowDragPedOutSpeech(type, female, random, [&](bool jacker, std::int16_t context) {
            said.push_back({jacker, context});
            return said.size() == 1 ? firstSpeaks : true;
        });
        return said;
    };
    std::vector<Said> said = run(0, false, 1, true);
    Check(said.size() == 1 && !said[0].jacker && said[0].context == speech_context::kJackedCar,
          "a car's victim speaks first and alone");
    said = run(0, true, 1, false);
    Check(said.size() == 2 && said[1].jacker && said[1].context == speech_context::kJackingCarFem,
          "the jacker answers a silent victim by its gender");
    said = run(1, false, 1, false);
    Check(said.size() == 2 && said[0].context == speech_context::kJackedGeneric &&
              said[1].context == speech_context::kJackingBike, "a bike's lines");
    // Find a seed whose first draw has bit 9 set with low bits (more than 0x200): the jacker first.
    std::uint32_t seed = 1;
    for (;; ++seed) {
        CrtRandom probe(seed);
        if ((probe.Next() & 0x3FF) > 0x200) {
            break;
        }
    }
    said = run(2, false, seed, false);
    Check(said.size() == 2 && said[0].jacker && said[0].context == speech_context::kJackingGeneric &&
              !said[1].jacker && said[1].context == speech_context::kJackedGeneric, "the jacker first, then the victim");
}

void Compare(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        Check(false, "cannot open " + path);
        return;
    }
    std::string text;
    std::size_t counts[5]{};
    while (std::getline(file, text)) {
        ++line;
        std::istringstream in(text);
        std::string kind;
        in >> kind;
        if (kind == "N") {
            int type{}, voice{};
            std::string name;
            in >> type >> name >> voice;
            Check(AudioVoiceFromName(name, static_cast<std::int16_t>(type)) == voice, "GetVoice " + name);
            ++counts[0];
        } else if (kind == "T") {
            std::string name;
            int type{};
            in >> name >> type;
            Check(AudioPedTypeFromName(name) == type, "GetAudioPedType " + name);
            ++counts[0];
        } else if (kind == "I") {
            int low{}, high{}, voice{}, after{};
            in >> low >> high >> voice >> after;
            AudioPedVoice model{0, static_cast<std::int16_t>(low), static_cast<std::int16_t>(high),
                                static_cast<std::int16_t>(voice)};
            model.IncrementVoice();
            Check(model.voice == after, "IncrementVoice");
            ++counts[1];
        } else if (kind == "S") {
            int type{}, voice{}, female{}, context{}, bank{};
            std::uint32_t seed{}, memseed{}, seedAfter{};
            int result{}, specific{}, sound{}, bankOut{}, mem0{}, mem1{};
            in >> type >> voice >> female >> context >> seed >> memseed >> bank >> result >> specific >> sound >> bankOut >>
                mem0 >> mem1 >> seedAfter;
            const bool pain = context > speech_context::kPainStart && context < speech_context::kPainEnd;
            if (type == audio_ped_type::kPlayer && !pain) {
                continue; // the player's voice follows CJ's mood (audio_speech_behavior)
            }
            const SpeechSoundRange range = LookupSpeechSound(static_cast<std::int16_t>(context),
                static_cast<std::int16_t>(type), static_cast<std::int16_t>(voice), female != 0);
            AudioSpeechShared shared;
            FillMemory(shared, memseed, static_cast<std::int16_t>(bank));
            CrtRandom random(seed);
            std::int16_t port = -1;
            std::int16_t portSound = 0;
            if (range.first != -1) {
                portSound = PickSpeechSound(shared, random, range.bank, range.first, range.last);
                port = static_cast<std::int16_t>(portSound - range.first);
            }
            Check(port == result, "GetSoundAndBankIDs result, context " + std::to_string(context));
            if (result >= 0) {
                Check(range.specific == specific, "specific context");
                Check(portSound == sound && range.bank == bankOut, "sound and bank");
                Check(shared.phraseMemory[0].soundId == mem0 && shared.phraseMemory[0].bankId == mem1, "phrase memory");
                CrtRandom expected(seedAfter);
                Check(random.Next() == expected.Next(), "rand calls");
            } else if (specific != -7) {
                Check(range.specific == specific, "specific context of a refusal");
            }
            ++counts[2];
        } else if (kind == "P") {
            int context{}, next{}, result{}, nextAfter{};
            std::uint32_t now{}, global{}, pain{};
            int status[5]{};
            in >> context >> now >> global >> pain >> next;
            for (int& s : status) {
                in >> s;
            }
            in >> result >> nextAfter;
            AudioSpeechShared shared;
            for (int i = 0; i < 5; ++i) {
                shared.slots[static_cast<std::size_t>(i)].status = static_cast<std::int16_t>(status[i]);
            }
            shared.nextSpeechSlot = static_cast<std::int16_t>(next);
            const bool isPain = context > speech_context::kPainStart && context < speech_context::kPainEnd;
            const std::int16_t slot = CanWePlayGlobalSpeechContext(shared, static_cast<std::int16_t>(context), now,
                                                                   isPain ? pain : global);
            Check(slot == result, "CanWePlayGlobalSpeechContext slot");
            Check(shared.nextSpeechSlot == nextAfter, "CanWePlayGlobalSpeechContext next slot");
            ++counts[3];
        } else if (kind == "V") {
            int typeForName{}, result{};
            in >> typeForName >> result;
            Check(VehicleTypeForAudio(static_cast<std::int8_t>(typeForName)) == result,
                  "GetVehicleTypeForAudio " + std::to_string(typeForName));
            ++counts[4];
        } else if (kind == "D") {
            // D vtype female seed failmask -> count (jacker context delay)... seed_after
            int type{}, female{}, count{};
            std::uint32_t seed{}, mask{}, seedAfter{};
            in >> type >> female >> seed >> mask >> count;
            std::vector<int> expected;
            for (int i = 0; i < 3 * count; ++i) {
                int v{};
                in >> v;
                expected.push_back(v);
            }
            in >> seedAfter;
            std::vector<int> port;
            CrtRandom random(seed);
            int call = 0;
            SlowDragPedOutSpeech(static_cast<std::int16_t>(type), female != 0, random,
                                 [&](bool jacker, std::int16_t context) {
                                     port.push_back(jacker ? 1 : 0);
                                     port.push_back(context);
                                     port.push_back(0);
                                     return ((mask >> call++) & 1u) == 0;
                                 });
            Check(port == expected, "CTaskSimpleCarSlowDragPedOut speech, type " + std::to_string(type));
            CrtRandom after(seedAfter);
            Check(random.Next() == after.Next(), "slow drag rand calls");
            ++counts[4];
        }
    }
    std::cout << "names " << counts[0] << ", voices " << counts[1] << ", sounds " << counts[2] << ", slots " << counts[3]
              << ", vehicles and pull-outs " << counts[4] << " cases\n";
    Check(counts[0] && counts[1] && counts[2] && counts[3] && counts[4], "fixture has every kind");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behaviour();
    if (argc > 1) {
        Compare(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "ped_speech ok\n";
    return 0;
}
