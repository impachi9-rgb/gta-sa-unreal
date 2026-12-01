// CScriptsForBrains against the executable (tools/prepare_brains_oracle.py): every operation of the
// fixture replayed on the port with entities and streamed scripts like the oracle's, and the same
// state (brain table, waiting array, entities' brain fields, started scripts, requests) compared
// after each one. docs/notes/script-brains.ru.md.
#include "ScriptBrains.h"
#include "ScriptVm.h"
#include "ScriptWorld.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace sa::scm;

struct OracleEntities : ScriptBrainEntities {
    struct Thing {
        std::int32_t model{};
        Vec3 at{};
        ObjectBrainState o;
        PedBrainState p;
    };
    std::map<std::int32_t, Thing> objects, peds;
    Vec3 point{};
    PedBrainState* Ped(std::int32_t h) override {
        auto it = peds.find(h);
        return it == peds.end() ? nullptr : &it->second.p;
    }
    ObjectBrainState* Object(std::int32_t h) override {
        auto it = objects.find(h);
        return it == objects.end() ? nullptr : &it->second.o;
    }
    std::int32_t ObjectModel(std::int32_t h) override { return objects.at(h).model; }
    std::int32_t PedModel(std::int32_t h) override { return peds.at(h).model; }
    Vec3 ObjectPosition(std::int32_t h) override { return objects.at(h).at; }
    bool PlayerExists() override { return true; }
    Vec3 PlayerCentreOfWorld() override { return point; }
    void FinishAttractorBrain(std::int32_t) override {}
};

struct OracleGame : ScriptGame {
    std::map<int, int> state;  // CStreaming load states of the streamed scripts
    std::vector<std::string>* events{};
    bool HasStreamedScriptLoaded(int i) override { return state[i] == 1; }
    void RequestStreamedScript(int i) override { events->push_back("request " + std::to_string(i) + " 4"); }
    void MarkStreamedScriptAsNoLongerNeeded(int) override {}
};

float FromHex(const std::string& s) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(s, nullptr, 16)));
}

std::string Hex8(std::uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%08x", v);
    return b;
}

struct Replay {
    std::unique_ptr<ScriptVm> vm;
    OracleEntities e;
    OracleGame game;
    std::deque<std::int32_t> rands;
    int consumed = 0;
    std::vector<std::string> events, live;
    std::set<int> before;

    void Reset() {
        ScriptHost host;
        host.random = [this] {
            ++consumed;
            if (rands.empty()) {
                return std::int32_t{0};
            }
            const std::int32_t v = rands.front();
            rands.pop_front();
            return v;
        };
        vm = std::make_unique<ScriptVm>(host);
        e = OracleEntities{};
        game.state.clear();
        game.events = &events;
        ScriptWorld world;
        world.brains = &e;
        world.game = &game;
        vm->SetWorld(world);
        for (int i = 0; i < 90; ++i) {
            vm->SetStreamedScript(i, {0x01, 0x00, 0x04, 0x00}); // WAIT 0
        }
        live.clear();
    }

    void Begin() {
        events.clear();
        consumed = 0;
        before.clear();
        for (int i = vm->activeScripts; i >= 0; i = vm->scripts[i].next) {
            before.insert(i);
        }
    }

    void Run(const std::string& line) {
        std::istringstream ss(line.substr(3));
        std::string kind;
        ss >> kind;
        ScriptBrains& b = vm->brains;
        if (kind == "add") {
            int script, model, chance, attach, group;
            std::string radius;
            ss >> script >> model >> chance >> attach >> group >> radius;
            b.AddNewScriptBrain(static_cast<std::int16_t>(script), static_cast<std::int16_t>(model),
                                static_cast<std::uint16_t>(chance), static_cast<std::int8_t>(attach),
                                static_cast<std::int8_t>(group), FromHex(radius));
        } else if (kind == "code") {
            int script, attach;
            std::string name;
            ss >> script >> name >> attach;
            b.AddNewStreamedScriptBrainForCodeUse(static_cast<std::int16_t>(script), name, static_cast<std::int8_t>(attach));
        } else if (kind == "switch") {
            int group, status;
            ss >> group >> status;
            b.SwitchAllObjectBrainsWithThisId(static_cast<std::int8_t>(group), status != 0);
        } else if (kind == "find") {
            std::string name;
            int attach;
            ss >> name >> attach;
            events.push_back("found " + std::to_string(b.GetIndexOfScriptBrainWithThisName(name, static_cast<std::int8_t>(attach))));
        } else if (kind == "new") {
            std::string k, x, y, z;
            int handle, model, attach;
            ss >> k >> handle >> model >> x >> y >> z >> attach;
            rands.clear();
            for (int r; ss >> r;) {
                rands.push_back(r);
            }
            OracleEntities::Thing thing;
            thing.model = model;
            thing.at = {FromHex(x), FromHex(y), FromHex(z)};
            (k == "o" ? e.objects : e.peds)[handle] = thing;
            live.push_back(k + std::to_string(handle));
            b.CheckIfNewEntityNeedsScript(*vm, k == "o", handle, static_cast<std::int8_t>(attach));
            events.push_back("rands " + std::to_string(consumed));
        } else if (kind == "load") {
            int script, state;
            ss >> script >> state;
            game.state[script] = state;
        } else if (kind == "process") {
            std::string x, y, z;
            ss >> x >> y >> z;
            e.point = {FromHex(x), FromHex(y), FromHex(z)};
            b.ProcessWaitingForScriptBrainArray(*vm);
        } else if (kind == "within") {
            int handle;
            std::string x, y, z;
            ss >> handle >> x >> y >> z;
            const bool in = b.IsObjectWithinBrainActivationRange(*vm, handle, {FromHex(x), FromHex(y), FromHex(z)});
            events.push_back(std::string("within ") + (in ? "1" : "0"));
        } else if (kind == "shutdown") {
            int ext, handle;
            ss >> ext >> handle;
            b.ScriptShutDown(*vm, static_cast<std::int8_t>(ext), handle);
        }
    }

    std::vector<std::string> Dump() const {
        std::vector<std::string> out;
        const ScriptBrains& b = vm->brains;
        for (int i = 0; i < ScriptBrains::kBrains; ++i) {
            const ScriptBrain& r = b.brains[i];
            std::string tail;
            for (std::uint8_t c : r.tail) {
                char x[3];
                std::snprintf(x, sizeof x, "%02x", c);
                tail += x;
            }
            out.push_back("brain " + std::to_string(i) + " " + std::to_string(r.streamedScript) + " " +
                          std::to_string(r.attachType) + " " + std::to_string(r.objectGroup) + " " +
                          std::to_string(r.active ? 1 : 0) + " " + Hex8(std::bit_cast<std::uint32_t>(r.radius)) + " " + tail);
        }
        for (int i = 0; i < ScriptBrains::kWaiting; ++i) {
            const auto& w = b.waiting[i];
            if (w.used) {
                out.push_back("wait " + std::to_string(i) + " " + (w.object ? "o" : "p") + std::to_string(w.handle) + " " +
                              std::to_string(w.brain));
            }
        }
        for (const std::string& k : live) {
            const std::int32_t h = std::stoi(k.substr(1));
            if (k[0] == 'o') {
                const ObjectBrainState& o = e.objects.at(h).o;
                out.push_back("object " + std::to_string(h) + " " + std::to_string(o.status) + " " + std::to_string(o.brainToLoad));
            } else {
                const PedBrainState& p = e.peds.at(h).p;
                out.push_back("ped " + std::to_string(h) + " " + std::to_string(p.hasScriptBrain ? 1 : 0) + " " +
                              std::to_string(p.waitingForScriptBrain ? 1 : 0) + " " + std::to_string(p.brainToLoad));
            }
        }
        // Scripts started in this step: StartNewScript puts each at the head of the active list.
        std::vector<const RunningScript*> started;
        for (int i = vm->activeScripts; i >= 0; i = vm->scripts[i].next) {
            if (!before.count(i)) {
                started.push_back(&vm->scripts[i]);
            }
        }
        for (auto it = started.rbegin(); it != started.rend(); ++it) {
            const RunningScript& s = **it;
            out.push_back("start " + std::to_string((s.baseIp - kStreamedScriptBase) / kStreamedScriptStride) + " " +
                          std::to_string(s.externalType) + " " + std::to_string(s.locals[0]) + " " + std::to_string(s.locals[1]));
        }
        out.insert(out.end(), events.begin(), events.end());
        return out;
    }
};

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: script_brains_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::printf("no fixture %s\n", argv[1]);
        return 1;
    }
    Replay r;
    std::string line, op;
    std::vector<std::string> expected;
    int ops = 0, lines = 0, mismatches = 0;
    while (std::getline(in, line)) {
        if (line.rfind("case ", 0) == 0) {
            r.Reset();
        } else if (line.rfind("op ", 0) == 0) {
            op = line;
            expected.clear();
            r.Begin();
            r.Run(line);
            ++ops;
        } else if (line == "end") {
            const std::vector<std::string> actual = r.Dump();
            lines += static_cast<int>(expected.size());
            if (actual != expected && ++mismatches <= 5) {
                std::printf("MISMATCH after %s\n", op.c_str());
                for (std::size_t i = 0; i < std::max(actual.size(), expected.size()); ++i) {
                    const std::string a = i < actual.size() ? actual[i] : "<none>";
                    const std::string x = i < expected.size() ? expected[i] : "<none>";
                    if (a != x) {
                        std::printf("  exe:  %s\n  port: %s\n", x.c_str(), a.c_str());
                    }
                }
            }
        } else {
            expected.push_back(line);
        }
    }
    std::printf("script_brains_comparison: %d operations, %d state lines, %d mismatching steps\n", ops, lines, mismatches);
    return mismatches == 0 && ops > 0 ? 0 : 1;
}
