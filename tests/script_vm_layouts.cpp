#include "ScriptVm.h"
#include "ScmAssembler.h"
#include "ScmLayouts.h"
#include "ExeTablesForTests.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

// Every ported command consumes exactly the parameters gta_sa.exe 1.0 US reads for it: the
// layout comes from tools/scm_exe_commands.py (CollectParameters/StoreParameters counts, text
// labels, variables, vararg lists, raw bytes) and the test builds one instruction from it,
// runs the port's handler and checks where the IP ends up.
// Usage: script_vm_layouts <commands.tsv>
namespace {

// Commands whose IP is not the end of the instruction (jumps, script switches) or whose
// count the static walk cannot see, or that need a loaded streamed script (they have explicit
// tests in script_vm_behavior).
const std::set<int> kSkip = {0x0002, 0x004D, 0x004E, 0x0050, 0x0051, 0x0871, 0x0872, 0x0417, 0x00D7, 0x0913};


}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: script_vm_layouts <commands.tsv> | --list\n";
        return 2;
    }
    // --list prints the ported commands, one hex opcode per line.
    if (std::string(argv[1]) == "--list") {
        for (int command = 0; command < 0x8000; ++command) {
            if (sa::scm::ScriptVm::IsPorted(command)) {
                std::printf("%04X\n", command);
            }
        }
        return 0;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int checked = 0;
    int failures = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto tab1 = line.find('\t');
        const auto tab2 = line.find('\t', tab1 + 1);
        const int command = std::stoi(line.substr(0, tab1), nullptr, 16);
        const std::string text = line.substr(tab2 + 1);
        const bool exeDefault = text == "default";
        if (exeDefault != sa::scm::ScriptVm::ExecutableDefault(command)) {
            std::fprintf(stderr, "%04X: executable default %d, port %d\n", command, exeDefault ? 1 : 0, exeDefault ? 0 : 1);
            ++failures;
        }
        if (exeDefault || !sa::scm::ScriptVm::IsPorted(command) || kSkip.count(command)) {
            continue;
        }
        if (text.find("None") != std::string::npos) {
            std::fprintf(stderr, "%04X: layout unknown to the walk (%s)\n", command, text.c_str());
            ++failures;
            continue;
        }
        scmtest::Code c{{}, 0x1000};
        c.Op(static_cast<std::uint16_t>(command));
        for (const std::string& e : scmtest::FirstAlternative(text)) {
            const int n = e.size() > 1 ? std::atoi(e.c_str() + 1) : 1;
            switch (e[0]) {
            case 'C': for (int i = 0; i < n; ++i) c.I8(1); break;
            case 'S': for (int i = 0; i < n; ++i) c.G(static_cast<std::uint16_t>(0x100 + 4 * i)); break;
            case 'T': c.Short("LABEL"); break;
            case 'V': case 'G': c.G(0x200); break;
            case 'A': c.I8(1).End(); break;
            case 'I': for (int i = 0; i < n; ++i) c.U8(0); break;
            default: break;
            }
        }
        const std::uint32_t end = c.Here();
        c.Op(0x0001).I8(0);
        sa::scm::ScriptVm vm;
        std::memcpy(&vm.scriptSpace[c.origin], c.bytes.data(), c.bytes.size());
        sa::scm::RunningScript& s = *vm.StartNewScript(c.origin);
        vm.ProcessOneCommand(s);
        ++checked;
        if (s.ip != end || s.halted) {
            std::fprintf(stderr, "%04X (%s): IP %X, expected %X\n", command, text.c_str(), s.ip, end);
            ++failures;
        }
    }
    std::cout << checked << " ported commands checked against the executable layouts, " << failures << " failures\n";
    return failures == 0 && checked > 0 ? 0 : 1;
}
