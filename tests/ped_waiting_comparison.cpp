#include "PedWaitingTasks.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using U = std::uint32_t;
U Bits(float x) { return std::bit_cast<U>(x); }
struct World : sa::PedWaitingServices {
    sa::DryWeatherWaitTask dry, dryClone{1234, 1};
    sa::BusWaitTask bus, busClone{1234, 1, 2};
    sa::BusWaitingActor actor;
    bool allocate{}, overrideFirst{}, mutate{}, player{}, passenger{}, driver{};
    U fares{};
    std::vector<U> events, request = std::vector<U>(6);
    void Allocation(U kind) {
        events.insert(events.end(), {1, kind, dry.parent, dry.subTask, bus.parent, bus.subTask,
            bus.bus, actor.pedFlags, actor.entityFlags});
    }
    sa::WaitingTaskHandle CreateSubTask(const sa::WaitingSubTaskRequest& r) override {
        const auto kind = static_cast<U>(r.kind);
        Allocation(kind);
        if (!allocate) { return 0; }
        request = {kind, r.bus, static_cast<U>(r.duration), r.flagA, r.flagB, Bits(r.blendDelta)};
        if (r.kind == sa::WaitingSubTaskKind::EnterPassenger) {
            events.insert(events.end(), {6, r.bus, static_cast<U>(r.duration), r.flagA});
        }
        return 10+kind;
    }
    sa::DryWeatherWaitTask* AllocateDryTask() override { Allocation(1); return allocate ? &dryClone : nullptr; }
    sa::BusWaitTask* AllocateBusTask() override { Allocation(2); return allocate ? &busClone : nullptr; }
    void DestroySubTask(U child, sa::DryWeatherWaitTask& task) override {
        events.insert(events.end(), {2, child, task.parent, task.subTask});
        if (mutate) { task.parent += 7; task.subTask = 0; }
    }
    U FindPlayerPed() override {
        events.insert(events.end(), {3, 0xFFFFFFFFu, actor.pedFlags, actor.entityFlags}); return player ? 3 : 0;
    }
    bool IsPassenger(U vehicle, U ped) override { events.insert(events.end(), {4, vehicle, ped}); return passenger; }
    bool IsDriver(U vehicle, U ped) override { events.insert(events.end(), {5, vehicle, ped}); return driver; }
    U& BusFares(U ped) override {
        if (ped != 3) { throw std::runtime_error("invalid fare recipient"); }
        return fares;
    }
    U CreateDryFirstSubTask() override {
        if (overrideFirst) { events.push_back(9); return 99; }
        return PedWaitingServices::CreateDryFirstSubTask();
    }
};
}
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    std::ifstream input(argv[1]);
    if (!input) { return 2; }
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(input, line)) {
        const auto split = line.find('|');
        if (split == std::string::npos) { return 2; }
        std::istringstream parameters(line.substr(0, split)), expected(line.substr(split+1));
        parameters >> std::hex; expected >> std::hex;
        std::vector<U> args, wanted;
        U value;
        while (parameters >> value) { args.push_back(value); }
        while (expected >> value) { wanted.push_back(value); }
        if (args.size() != 15) { return 2; }
        World w;
        w.bus = {args[0], args[1], args[2]};
        w.actor = {args[11], args[12]};
        w.player = args[5] != 0; w.passenger = args[6] != 0; w.driver = args[7] != 0;
        w.allocate = args[8] != 0; w.overrideFirst = args[9] != 0; w.mutate = args[10] != 0;
        w.fares = args[13];
        w.dry = {99, 1};
        sa::InitializeDryWeatherWait(w.dry);
        std::vector<U> actual{w.dry.parent, w.dry.subTask,
            static_cast<U>(sa::DryWeatherWaitType()), static_cast<U>(sa::BusWaitType())};
        w.dry = {args[0], args[1]};
        actual.insert(actual.end(), {sa::ControlDryWeatherWait(w.dry), sa::ControlBusWait(w.bus)});
        auto create = [&](auto operation) {
            w.request.assign(6, 0);
            actual.push_back(operation());
            actual.insert(actual.end(), w.request.begin(), w.request.end());
        };
        create([&] { return sa::FirstDryWeatherWait(w); });
        create([&] { return sa::NextDryWeatherWait(std::bit_cast<float>(args[14]), w); });
        const auto* dryClone = sa::CloneDryWeatherWait(w);
        actual.insert(actual.end(), {dryClone != nullptr, w.dryClone.parent, w.dryClone.subTask});
        sa::DestroyDryWeatherWait(w.dry, w);
        actual.insert(actual.end(), {w.dry.parent, w.dry.subTask});
        create([&] { return sa::FirstBusWait(w); });
        w.bus.subTask = 1;
        create([&] { return sa::NextBusWait(w.bus, std::bit_cast<std::int32_t>(args[4]), args[3], w.actor, w); });
        actual.insert(actual.end(), {w.bus.parent, w.bus.subTask, w.bus.bus, w.actor.pedFlags, w.actor.entityFlags, w.fares});
        const auto* busClone = sa::CloneBusWait(w);
        actual.insert(actual.end(), {busClone != nullptr, w.busClone.parent, w.busClone.subTask, w.busClone.bus});
        actual.push_back(static_cast<U>(w.events.size()));
        actual.insert(actual.end(), w.events.begin(), w.events.end());
        if (actual != wanted) {
            if (failures++ < 15) {
                std::cerr << "case " << cases << " size " << actual.size() << "/" << wanted.size();
                for (std::size_t i = 0; i < actual.size() && i < wanted.size(); ++i) {
                    if (actual[i] != wanted[i]) { std::cerr << " field " << i << " core=" << std::hex << actual[i] << " exe=" << wanted[i] << std::dec; break; }
                }
                std::cerr << '\n';
            }
        }
        ++cases;
    }
    if (cases != 512) { std::cerr << "incomplete fixture: " << cases << '\n'; return 1; }
    std::cout << "ped waiting: " << cases << " lifecycle scenarios, " << failures << " mismatches\n";
    return failures ? 1 : 0;
}
