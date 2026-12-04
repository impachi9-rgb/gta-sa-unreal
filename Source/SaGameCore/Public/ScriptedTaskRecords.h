#pragma once

#include "SaCoreExport.h"
#include <array>
#include <cstdint>

namespace sa::scriptrecords {
// Host identities, not encoded pointers. Zero is null; each identity domain is independent.
using Identity = std::uint32_t;
struct Services;
struct SA_CORE_API Record {
    std::int32_t command{-1};
    Identity event{}, task{}, ped{};
    std::int32_t stage{3};

    void Construct(); // 0x608330; does not release an existing reference
    void Flush(Services& services); // 0x608350
    void SetEvent(Identity owner, std::int32_t opcode, Identity value, Services& services); // 0x608390
    void SetTask(Identity owner, std::int32_t opcode, Identity value, Services& services); // 0x6083E0
    void SetBrainTask(Identity owner, std::int32_t opcode, Identity value, Services& services); // 0x608440
    void SetGroupTask(Identity owner, std::int32_t opcode, Identity value, Services& services); // 0x6084A0
    void AssociateWithEvent(Identity value); // 0x608500; leaves task intact
    void AssociateWithTask(Identity value); // 0x608520
    bool Vacant() const { return !event && !task && !ped; }
};

// Required host boundary: reference binding targets the live record.ped field. Records must
// stay at stable addresses while registered; the host clears that field when its ped dies.
// Queries expose task/event services, not an implementation of those other systems.
struct SA_CORE_API Services {
    virtual ~Services() = default;
    virtual void CleanPedReference(Record& record) = 0;
    virtual void RegisterPedReference(Record& record) = 0;
    virtual bool HasEvent(const Record& record) = 0;
    virtual Identity BrainTask(Identity ped) = 0;
    virtual bool HasGroup(Identity ped) = 0;
    virtual Identity GroupTask(Identity ped) = 0;
    virtual Identity ActiveTask(Identity ped) = 0;
    virtual std::array<Identity,5> PrimaryTasks(Identity ped) = 0;
    virtual bool HasSecondaryTask(Identity ped, Identity task) = 0;
};

struct SA_CORE_API Records {
    static constexpr std::int32_t kCount = 128;
    std::array<Record,kCount> entries;

    std::int32_t GetVacantSlot() const; // 0x608540
    std::int32_t GetRecordAssociatedWithEvent(Identity event) const; // 0x608580; -1 if absent
    void Process(Services& services); // 0x6085E0
    bool GetStatus(Identity ped) const; // 0x608750; presence, not stage or opcode status
    // 0x608710: the stage of the first record of the ped with this command (-1: any command), -1
    // when there is none. GET_SCRIPT_TASK_STATUS answers 7 (MAX_NUM_STAGES) for -1.
    std::int32_t GetStatus(Identity ped, std::int32_t command) const;
};
}
