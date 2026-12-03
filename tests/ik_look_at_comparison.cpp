#include "IkLookAt.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {
using Word = std::uint32_t;
Word U(std::int32_t value) { return static_cast<Word>(value); }
std::int32_t I(Word value) { return std::bit_cast<std::int32_t>(value); }
float F(Word value) { return std::bit_cast<float>(value); }
Word B(float value) { return std::bit_cast<Word>(value); }

class Services final : public sa::IkLookAtServices {
public:
    sa::IkChain value;
    bool allowAdd{true};
    Word referenceSlot{};
    std::vector<Word> events;
    std::vector<sa::IkLookAtEntity*> references;

    void Event(Word kind, std::initializer_list<Word> args) {
        events.push_back(kind);
        events.push_back(static_cast<Word>(args.size()));
        events.insert(events.end(), args.begin(), args.end());
    }
    void Receiver(sa::IkChain& chain) {
        if (&chain != &value) Event(99, {});
    }
    void RegisterReference(sa::IkLookAtEntity& reference) override {
        if (std::find(references.begin(), references.end(), &reference) != references.end()) Event(99, {});
        references.push_back(&reference);
        Event(1, {reference, referenceSlot});
    }
    void CleanUpReference(sa::IkLookAtEntity& reference) override {
        if (std::find(references.begin(), references.end(), &reference) == references.end()) Event(99, {});
        std::erase(references, &reference);
        Event(2, {reference, referenceSlot});
    }
    void InvalidateReferences() {
        for (auto* reference : references) *reference = 0;
        references.clear(); // the entity registry has released these references
    }
    sa::IkChain* AddChain(const sa::IkLookAtChainRequest& r) override {
        Event(3, {U(r.slot), r.ped, U(r.effectorBone), B(r.effectorOffset.x), B(r.effectorOffset.y),
            B(r.effectorOffset.z), U(r.pivotBone), r.entity, U(r.offsetBone), B(r.offset.x), B(r.offset.y),
            B(r.offset.z), B(r.speed), U(r.priority)});
        return allowAdd ? &value : nullptr;
    }
    void RemoveChain(sa::IkChain& chain) override {
        Receiver(chain);
        Event(5, {1});
    }
    void ClampLimits(sa::IkChain& chain, std::int32_t bone, bool x, bool y, bool z, bool current) override {
        Receiver(chain);
        Event(4, {U(bone), static_cast<Word>(x), static_cast<Word>(y), static_cast<Word>(z), static_cast<Word>(current)});
    }
    void UpdateEntity(sa::IkChain& chain, sa::IkLookAtEntity entity) override {
        Receiver(chain);
        Event(6, {entity});
    }
    void UpdateOffset(sa::IkChain& chain, std::int32_t bone, const sa::Vector3& offset) override {
        Receiver(chain);
        Event(7, {U(bone), B(offset.x), B(offset.y), B(offset.z)});
    }
    void UpdateTarget(sa::IkChain& chain, bool update) override {
        Receiver(chain);
        Event(8, {static_cast<Word>(update)});
    }
};

sa::IkLookAtInfo Info(const std::array<Word, 32>& data, std::size_t at) {
    return {data[at], I(data[at + 1]), I(data[at + 2]),
        {F(data[at + 3]), F(data[at + 4]), F(data[at + 5])}, data[at + 6] != 0,
        F(data[at + 7]), I(data[at + 8])};
}

std::vector<Word> Snapshot(const sa::IkLookAtTask* task, bool defined) {
    if (!task) return std::vector<Word>(22, 0);
    const auto& info = task->info();
    const auto& p = task->progress();
    // The head effector and its offset are task constants, not mutable scheduler state.
    return {U(info.duration), U(info.blendDuration), static_cast<Word>(task->chain() != nullptr),
        5, B(0.0f), B(0.05f), B(0.0f), info.entity, U(info.offsetBone), B(info.offset.x), B(info.offset.y),
        B(info.offset.z), B(info.speed), static_cast<Word>(task->entityExisted()), B(p.blend),
        defined ? p.endTime : 0, defined ? B(p.targetBlend) : 0, defined ? p.targetTime : 0,
        static_cast<Word>(p.blendingOut), static_cast<Word>(info.useTorso), U(task->priority()),
        defined ? U(p.pivotBone) : 0};
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: ik_look_at_comparison <fixture>\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    std::string line;
    std::size_t cases = 0, failures = 0;
    std::array<std::size_t, 8> covered{};
    while (std::getline(file, line)) {
        std::istringstream words(line);
        std::array<Word, 32> data{};
        std::vector<Word> expected(26);
        for (auto& value : data) {
            if (!(words >> value)) { std::cerr << "truncated input\n"; return 2; }
        }
        if (data[0] > 7) { std::cerr << "unknown operation\n"; return 2; }
        for (auto& value : expected) {
            if (!(words >> value)) { std::cerr << "truncated state\n"; return 2; }
        }
        std::size_t eventWords = 0;
        if (!(words >> eventWords) || eventWords > 2048) { std::cerr << "invalid trace length\n"; return 2; }
        std::vector<Word> expectedEvents(eventWords);
        for (auto& value : expectedEvents) {
            if (!(words >> value)) { std::cerr << "truncated trace\n"; return 2; }
        }
        std::string extra;
        if (words >> extra) { std::cerr << "extra fixture field\n"; return 2; }

        const auto op = data[0];
        Services services;
        auto task = std::make_unique<sa::IkLookAtTask>(services, Info(data, 8), I(data[6]));
        std::unique_ptr<sa::IkLookAtTask> clone;
        std::vector<Word> actual(4, 0);
        bool defined = op != 0;
        if (op != 0) {
            if (data[1]) task->CreateIKChain(data[5]);
            task->progress() = {F(data[26]), data[27], F(data[28]), data[29],
                std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(data[30])), data[31] != 0};
            if (data[3]) services.InvalidateReferences();
            services.events.clear();
            services.allowAdd = data[2] != 0;
            switch (op) {
            case 1: actual[0] = U(task->GetTaskType()); break;
            case 2: task.reset(); break;
            case 3:
                services.referenceSlot = 1;
                clone = task->Clone();
                defined = data[1] != 0;
                break;
            case 4: actual[0] = task->CreateIKChain(data[5]); break;
            case 5: task->UpdateLookAtInfo(Info(data, 17), data[4], I(data[7])); break;
            case 6: actual[0] = task->GetLookAtEntity(); break;
            case 7: {
                const auto offset = task->GetLookAtOffset();
                actual[1] = B(offset.x); actual[2] = B(offset.y); actual[3] = B(offset.z);
                break;
            }
            }
        }
        const auto state = Snapshot(clone ? clone.get() : task.get(), defined);
        actual.insert(actual.end(), state.begin(), state.end());
        ++cases;
        ++covered[op];
        if (actual != expected || services.events != expectedEvents) {
            if (++failures <= 8) {
                std::cerr << "case " << cases << " op " << op;
                for (std::size_t i = 0; i < actual.size(); ++i) {
                    if (actual[i] != expected[i]) std::cerr << " field " << i << " port=" << actual[i] << " exe=" << expected[i];
                }
                if (services.events != expectedEvents) {
                    std::cerr << " trace port/exe words " << services.events.size() << '/' << expectedEvents.size();
                }
                std::cerr << '\n';
            }
        }
    }
    for (auto count : covered) {
        if (!count) { std::cerr << "fixture does not cover all 8 functions\n"; return 2; }
    }
    std::cout << "CTaskSimpleIKLookAt: " << cases << " cases, " << failures
              << " mismatches, 8 functions, state and ordered service traces\n";
    return file.eof() && cases > 0 && failures == 0 ? 0 : 1;
}
