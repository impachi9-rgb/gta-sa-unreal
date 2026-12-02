#include "WaitPedOutCar.h"
#include "PlayerControl.h"

namespace sa {

// CTaskSimpleWaitUntilPedIsOutCar::Constructor, 0x649450, with
// CTaskSimple base initialization at 0x61A390.
void InitializeWaitPedOutCar(WaitPedOutCarTask& task, std::optional<std::uint32_t> target,
    const Vector3& direction, const WaitPedOutCarServices& services) {
    task.parentTask.reset();
    task.targetPed = target;
    task.needsSetup = 1;
    task.direction = direction;
    if (task.targetPed) services.registerReference(task);
}

// CTaskSimpleWaitUntilPedIsOutCar::GetTaskType, 0x6494D0.
std::int32_t WaitPedOutCarTaskType() { return 0x33D; }

// CTaskSimpleWaitUntilPedIsOutCar::MakeAbortable, 0x6494E0.
bool MakeWaitPedOutCarAbortable() { return true; }

// CTaskSimpleWaitUntilPedIsOutCar::Destructor, 0x6494F0. The base
// destructor (0x61A3A0) changes only the original vtable, not gameplay fields.
void DestroyWaitPedOutCar(WaitPedOutCarTask& task, const WaitPedOutCarServices& services) {
    if (task.targetPed) services.unregisterReference(task);
}

// CTaskSimpleWaitUntilPedIsOutCar::ProcessPed, 0x649550.
bool ProcessWaitPedOutCar(WaitPedOutCarTask& task, WaitPedOutCarActor& actor,
    const WaitPedOutCarServices& services) {
    if (!task.targetPed) return true;
    if (task.needsSetup != 0) {
        task.needsSetup = 0;
        // The temporary CTaskSimpleStandStill is constructed with (0,0,0,8)
        // at 0x62F310 and destroyed at 0x62F360. Its ProcessPed (0x62F370)
        // is the host service; construction/destruction have no external effect.
        services.standstill(actor, {});
        const float heading = GetRadianAngleBetweenPoints(task.direction.x, task.direction.y, 0.0f, 0.0f);
        actor.aimingRotation = LimitRadianAngle(heading);
    }
    return (services.pedFlags(*task.targetPed) & 0x100u) == 0;
}

// CTaskSimpleWaitUntilPedIsOutCar::Clone, 0x64A4B0. Reconstructs from
// target and direction: setup restarts and the parent's handle is not copied.
WaitPedOutCarTask* CloneWaitPedOutCar(const WaitPedOutCarTask& source,
    const WaitPedOutCarServices& services) {
    auto* clone = services.allocateTask();
    if (clone) InitializeWaitPedOutCar(*clone, source.targetPed, source.direction, services);
    return clone;
}

} // namespace sa
