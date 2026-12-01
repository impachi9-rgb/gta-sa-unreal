#include "ScriptVm.h"
#include "ExeTablesForTests.h"

#include <bit>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// Executable comparison of the script VM core: tools/prepare_script_vm_oracle.py runs
// generated programs through gta_sa.exe 1.0 US's CTheScripts::Process in Unicorn and records a
// digest of the script state after every frame. The state layout here matches its state().
namespace {

constexpr std::uint32_t kStateSpace = 0x3000;

struct Writer {
    std::vector<std::uint8_t> bytes;
    template <typename T>
    void Put(T value) {
        std::uint8_t b[sizeof(T)];
        std::memcpy(b, &value, sizeof(T));
        bytes.insert(bytes.end(), b, b + sizeof(T));
    }
    void Raw(const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        bytes.insert(bytes.end(), b, b + n);
    }
};

std::uint64_t Fnv(const std::vector<std::uint8_t>& data) {
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (std::uint8_t b : data) {
        h = (h ^ b) * 0x100000001B3ull;
    }
    return h;
}

std::vector<std::uint8_t> State(const sa::scm::ScriptVm& vm) {
    Writer w;
    w.Raw(vm.scriptSpace.data(), kStateSpace);
    w.Raw(vm.missionLocals.data(), 64 * 4);
    w.Raw(vm.scriptParams.data(), 32 * 4);
    w.Put<std::int32_t>(vm.activeScripts);
    w.Put<std::int32_t>(vm.idleScripts);
    w.Put<std::uint16_t>(vm.numberOfEntriesInSwitchTable);
    w.Put<std::uint16_t>(vm.numberOfEntriesStillToReadForSwitch);
    w.Put<std::int32_t>(vm.valueToCheckInSwitchStatement);
    w.Put<std::uint8_t>(vm.switchDefaultExists ? 1 : 0);
    w.Put<std::int32_t>(vm.switchDefaultAddress);
    for (const auto& c : vm.switchJumpTable) {
        w.Put<std::int32_t>(c.value);
        w.Put<std::int32_t>(c.label);
    }
    w.Put<std::uint16_t>(vm.commandsExecuted);
    w.Put<std::uint16_t>(vm.scriptsUpdated);
    for (const auto& s : vm.scripts) {
        w.Put<std::int32_t>(s.next);
        w.Put<std::int32_t>(s.prev);
        w.Raw(s.name.data(), 8);
        w.Put<std::uint32_t>(s.baseIp);
        w.Put<std::uint32_t>(s.ip);
        for (std::uint32_t ip : s.ipStack) {
            w.Put<std::uint32_t>(ip);
        }
        w.Put<std::uint16_t>(s.stackDepth);
        w.Raw(s.locals.data(), s.locals.size() * 4);
        for (bool b : {s.isActive, s.condResult, s.usesMissionCleanup, s.isExternal, s.isTextBlockOverride}) {
            w.Put<std::uint8_t>(b ? 1 : 0);
        }
        w.Put<std::int8_t>(s.externalType);
        w.Put<std::uint32_t>(s.wakeTime);
        w.Put<std::uint16_t>(s.andOrState);
        for (bool b : {s.notFlag, s.isDeathArrestCheckEnabled, s.doneDeathArrest}) {
            w.Put<std::uint8_t>(b ? 1 : 0);
        }
        w.Put<std::int32_t>(s.sceneSkipIp);
        w.Put<std::uint8_t>(s.isMission ? 1 : 0);
    }
    return w.bytes;
}

std::vector<std::uint8_t> Hex(const std::string& text) {
    std::vector<std::uint8_t> out(text.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::uint8_t>(std::stoul(text.substr(2 * i, 2), nullptr, 16));
    }
    return out;
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: script_vm_comparison <fixture>\n";
        return 2;
    }
    std::ifstream input(argv[1]);
    std::string line;
    std::uint32_t time = 0;
    std::uint32_t holdrand = 0;
    float step = 1.0f;
    float stepNonClipped = 1.0f;
    std::string log;
    std::unique_ptr<sa::scm::ScriptVm> vm;
    int scenario = -1;
    int frame = 0;
    int scenarios = 0;
    int frames = 0;
    int mismatches = 0;
    bool failedScenario = false;
    while (std::getline(input, line)) {
        std::istringstream fields(line);
        std::string kind;
        fields >> kind;
        if (kind == "scenario") {
            std::string origin;
            std::string code;
            fields >> scenario >> origin >> code;
            sa::scm::ScriptHost host;
            host.timeInMilliseconds = [&] { return time; };
            host.timeStep = [&] { return step; };
            host.timeStepNonClipped = [&] { return stepNonClipped; };
            host.log = [&](std::string_view text) { log += std::string(text) + '\n'; };
            // The oracle's CRT rand stub: the MSVC LCG seeded with the scenario number + 1.
            holdrand = static_cast<std::uint32_t>(scenario) + 1;
            host.random = [&] {
                holdrand = holdrand * 214013u + 2531011u;
                return static_cast<std::int32_t>((holdrand >> 16) & 0x7FFF);
            };
            vm = std::make_unique<sa::scm::ScriptVm>(host);
            const auto bytes = Hex(code);
            const auto at = static_cast<std::uint32_t>(std::stoul(origin, nullptr, 16));
            std::memcpy(&vm->scriptSpace[at], bytes.data(), bytes.size());
            vm->StartNewScript(at);
            frame = 0;
            failedScenario = false;
            ++scenarios;
        } else if (kind == "frame") {
            std::string stepBits;
            std::string stepNcBits;
            std::string digest;
            fields >> time >> stepBits >> stepNcBits >> digest;
            step = std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(stepBits, nullptr, 16)));
            stepNonClipped = std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(stepNcBits, nullptr, 16)));
            vm->Process();
            ++frames;
            const std::uint64_t expected = std::stoull(digest, nullptr, 16);
            if (argc > 3 && std::atoi(argv[2]) == scenario && std::atoi(argv[3]) == frame) {
                const auto state = State(*vm);
                std::ofstream(std::string(argv[1]) + ".port.state", std::ios::binary)
                    .write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
            }
            if (!failedScenario && Fnv(State(*vm)) != expected) {
                failedScenario = true;
                if (++mismatches <= 10) {
                    std::cerr << "scenario " << scenario << " differs from frame " << frame << '\n';
                    if (!log.empty()) {
                        std::cerr << log;
                    }
                }
            }
            log.clear();
            ++frame;
        }
    }
    std::cout << scenarios << " scenarios, " << frames << " frames, " << mismatches << " differ\n";
    return mismatches == 0 && scenarios > 0 ? 0 : 1;
}
