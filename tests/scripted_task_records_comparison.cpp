#include "ScriptedTaskRecords.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace sa::scriptrecords;
void Read(std::istream& input, Record& r) { input >> r.command >> r.event >> r.task >> r.ped >> r.stage; }
bool Same(const Record& a, const Record& b) {
    return a.command == b.command && a.event == b.event && a.task == b.task && a.ped == b.ped && a.stage == b.stage;
}
struct Boundary final : Services {
    Records* records{};
    std::array<std::array<std::int32_t,11>,4> states{};
    std::vector<std::int64_t> trace;
    void Emit(std::int32_t code, Identity ped, Identity item = 0, const Record* r = nullptr) {
        const auto slot = r ? r-records->entries.data() : -1;
        trace.insert(trace.end(),{code,ped,item,slot,r ? r->command : 0,r ? r->event : 0,
                                 r ? r->task : 0,r ? r->ped : 0,r ? r->stage : 0});
    }
    const auto& State(Identity ped) const { return states.at(ped-1); }
    void CleanPedReference(Record& r) override { Emit(1,r.ped,0,&r); }
    void RegisterPedReference(Record& r) override { Emit(2,r.ped,0,&r); }
    bool HasEvent(const Record& r) override { Emit(3,r.ped,r.event,&r); return State(r.ped)[0] != 0; }
    Identity BrainTask(Identity ped) override { Emit(4,ped); return static_cast<Identity>(State(ped)[1]); }
    bool HasGroup(Identity ped) override { Emit(5,ped); return State(ped)[2] != 0; }
    Identity GroupTask(Identity ped) override { Emit(6,ped); return static_cast<Identity>(State(ped)[3]); }
    Identity ActiveTask(Identity ped) override { Emit(7,ped); return static_cast<Identity>(State(ped)[4]); }
    std::array<Identity,5> PrimaryTasks(Identity ped) override {
        std::array<Identity,5> slots{};
        for (std::size_t i = 0; i < slots.size(); ++i) { slots[i] = static_cast<Identity>(State(ped)[5+i]); }
        return slots;
    }
    bool HasSecondaryTask(Identity ped, Identity task) override { Emit(8,ped,task); return State(ped)[10] != 0; }
};
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing scripted-task-record fixture"); }
        unsigned cases{};
        std::int32_t op{},index{},command{};
        Identity ped{},item{};
        while (input >> op >> index >> ped >> command >> item) {
            ++cases;
            Records records;
            for (auto& r : records.entries) { Read(input,r); }
            Boundary services;
            services.records = &records;
            for (auto& state : services.states) { for (auto& field : state) { input >> field; } }
            auto& record = records.entries.at(index);
            std::int32_t result = -2;
            switch (op) {
            case 0: record.Construct(); result = index; break;
            case 1: record.Flush(services); break;
            case 2: record.SetEvent(ped,command,item,services); break;
            case 3: record.SetTask(ped,command,item,services); break;
            case 4: record.SetBrainTask(ped,command,item,services); break;
            case 5: record.SetGroupTask(ped,command,item,services); break;
            case 6: record.AssociateWithEvent(item); break;
            case 7: record.AssociateWithTask(item); break;
            case 8: result = records.GetVacantSlot(); break;
            case 9: result = records.GetRecordAssociatedWithEvent(item); break;
            case 10: records.Process(services); break;
            case 11: result = records.GetStatus(ped); break;
            case 12: result = records.GetStatus(ped,command); break;
            default: throw std::runtime_error("Unknown record operation");
            }
            std::int32_t expectedResult{};
            input >> expectedResult;
            bool matches = result == expectedResult;
            for (const auto& r : records.entries) {
                Record expected;
                Read(input,expected);
                matches &= Same(r,expected);
            }
            std::size_t traceSize{};
            input >> traceSize;
            std::vector<std::int64_t> expectedTrace(traceSize);
            for (auto& field : expectedTrace) { input >> field; }
            matches &= services.trace == expectedTrace;
            if (!input || !matches) {
                std::cerr << "Record mismatch case " << cases << " op " << op << " result " << result
                          << '/' << expectedResult << " trace " << services.trace.size() << '/' << traceSize << '\n';
                return 1;
            }
        }
        if (!input.eof() || cases < 1000) { throw std::runtime_error("Incomplete record fixture"); }
        std::cout << cases << " cases, all 128 records and ordered service traces, 0 mismatches\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
