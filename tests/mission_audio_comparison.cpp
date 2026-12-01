// CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent (0x4D9CC0) against the executable
// (tools/prepare_mission_audio_oracle.py, docs/notes/interiors.ru.md), bit for bit.
#include "AudioScript.h"
#include "ExeTablesForTests.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::fprintf(stderr, "usage: mission_audio_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::int64_t event, slot, result, bank, sound;
        if (!(words >> event >> slot >> result >> bank >> sound)) {
            continue;
        }
        ++cases;
        const auto port = sa::BankAndSoundFromScriptSlotAudioEvent(static_cast<std::int32_t>(event), static_cast<std::int32_t>(slot));
        const std::int64_t portResult = port ? 1 : 0;
        const std::int64_t portBank = port ? port->bank : -2;
        const std::int64_t portSound = port ? port->sound : -2;
        if (portResult != result || portBank != bank || portSound != sound) {
            if (++failures <= 20) {
                std::printf("event %lld slot %lld: port %lld %lld %lld, exe %lld %lld %lld\n", static_cast<long long>(event),
                            static_cast<long long>(slot), static_cast<long long>(portResult), static_cast<long long>(portBank),
                            static_cast<long long>(portSound), static_cast<long long>(result), static_cast<long long>(bank),
                            static_cast<long long>(sound));
            }
        }
    }
    std::printf("%d cases, %d differ\n", cases, failures);
    return cases > 0 && failures == 0 ? 0 : 1;
}
