#include "ScriptedTaskRecords.h"

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Peds/PedTaskRecord.cpp; primary-slot priority checked in 1.0 US instructions.
namespace sa::scriptrecords {
namespace {
void Set(Record& r, Identity ped, std::int32_t command, Identity item, std::int32_t stage, Services& s) {
    r.Flush(s);
    r.ped = ped;
    s.RegisterPedReference(r);
    r.command = command;
    r.event = stage == 0 ? item : 0;
    r.task = stage == 0 ? 0 : item;
    r.stage = stage;
}
}
void Record::Construct() { *this = {}; } // 0x608330
void Record::Flush(Services& services) { // 0x608350
    if (ped) { services.CleanPedReference(*this); }
    ped = 0; event = 0; task = 0; stage = 3; command = -1;
}
void Record::SetEvent(Identity owner, std::int32_t opcode, Identity value, Services& services) { // 0x608390
    Set(*this,owner,opcode,value,0,services);
}
void Record::SetTask(Identity owner, std::int32_t opcode, Identity value, Services& services) { // 0x6083E0
    Set(*this,owner,opcode,value,1,services);
}
void Record::SetBrainTask(Identity owner, std::int32_t opcode, Identity value, Services& services) { // 0x608440
    Set(*this,owner,opcode,value,5,services);
}
void Record::SetGroupTask(Identity owner, std::int32_t opcode, Identity value, Services& services) { // 0x6084A0
    Set(*this,owner,opcode,value,4,services);
}
void Record::AssociateWithEvent(Identity value) { event = value; stage = 0; } // 0x608500
void Record::AssociateWithTask(Identity value) { event = 0; task = value; stage = 1; } // 0x608520
std::int32_t Records::GetVacantSlot() const { // 0x608540
    for (std::int32_t i = 0; i < kCount; ++i) { if (entries[i].Vacant()) { return i; } }
    return -1;
}
std::int32_t Records::GetRecordAssociatedWithEvent(Identity event) const { // 0x608580
    for (std::int32_t i = 0; i < kCount; ++i) { if (entries[i].event == event) { return i; } }
    return -1;
}
bool Records::GetStatus(Identity ped) const { // 0x608750
    for (const auto& r : entries) { if (r.ped == ped) { return true; } }
    return false;
}
std::int32_t Records::GetStatus(Identity ped, std::int32_t command) const { // 0x608710
    for (const auto& r : entries) {
        if ((command == -1 || r.command == command) && r.ped == ped) { return r.stage; }
    }
    return -1;
}
void Records::Process(Services& services) { // 0x6085E0
    for (auto& r : entries) {
        if (r.Vacant()) { continue; }
        if (!r.ped) { r.Flush(services); }
        else if (r.event) {
            r.stage = 0; // visible to HasEvent before it is called
            if (!services.HasEvent(r)) { r.Flush(services); }
        } else if (r.task) {
            if (r.stage == 5) {
                if (services.BrainTask(r.ped) != r.task) { r.Flush(services); }
            } else if (r.stage == 4) {
                if (!services.HasGroup(r.ped) || services.GroupTask(r.ped) != r.task) { r.Flush(services); }
            } else if (services.ActiveTask(r.ped) == r.task) { r.stage = 1; }
            else {
                const auto primary = services.PrimaryTasks(r.ped);
                const auto response = primary[0] ? primary[0] : primary[1] ? primary[1] : primary[2];
                if (response == r.task || primary[3] == r.task || primary[4] == r.task) { r.stage = 2; }
                else if (services.HasSecondaryTask(r.ped,r.task)) { r.stage = 6; }
                else { r.Flush(services); }
            }
        }
    }
}
}
