// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b,
// src/Game/Task/TaskCarAccessories.cpp/.h and TaskGoTo.h. Also consulted gta-reversed,
// 7beed6d04dc4a113dcce06e096c1d432882896de, TaskComplexGoToBoatSteeringWheel.cpp/.h.
#include "BoatSteeringApproach.h"
#include <bit>

namespace sa {
void InitializeBoatSteeringApproach(BoatSteeringApproach& task, std::uint32_t vehicle,
    const BoatSteeringServices& services) { // 0x649090
    task = {};
    task.vehicle = vehicle;
    if (vehicle != 0) services.registerVehicle(task.vehicle);
}
void DestroyBoatSteeringApproach(BoatSteeringApproach& task, const BoatSteeringServices& services) { // 0x649100
    if (task.vehicle != 0) services.cleanUpVehicle(task.vehicle);
    if (task.subTask != 0) services.destroySubTask(task.subTask);
    task.subTask = 0;
}
void ComputeBoatSteeringTarget(BoatSteeringApproach& task, const SteeringBoatView& boat) { // 0x649160
    const auto local = boat.modelInfoType == 5 ? boat.boatDummy : boat.frontSeat;
    const auto rotated = Multiply3x3(boat.matrix, local);
    task.target = Vector3{rotated.x + boat.matrix.position.x, rotated.y + boat.matrix.position.y,
        rotated.z + boat.matrix.position.z};
}
BoatSteeringApproach* CloneBoatSteeringApproach(const BoatSteeringApproach& task,
    const BoatSteeringServices& services) { // 0x64A350
    auto* clone = services.allocateTask();
    if (clone != nullptr) InitializeBoatSteeringApproach(*clone, task.vehicle, services);
    return clone;
}
std::uint32_t CreateBoatSteeringChild(BoatSteeringApproach& task, std::int32_t type,
    const SteeringBoatView& boat, const BoatSteeringServices& services) { // 0x64CDA0
    SteeringChildRequest request;
    request.type = type;
    if (type == 903) {
        ComputeBoatSteeringTarget(task, boat);
        request.target = *task.target;
    } else if (type != 203) {
        return 0;
    }
    return services.createChild(request);
}
std::uint32_t NextBoatSteeringApproach(BoatSteeringApproach& task, std::int32_t subTaskType) { // 0x64E350
    if (subTaskType == 903) task.achieved = 1;
    return 0;
}
std::uint32_t FirstBoatSteeringApproach(BoatSteeringApproach& task, std::uint32_t now,
    const SteeringBoatView& boat, const BoatSteeringServices& services) { // 0x64E390
    task.startTime = now;
    return CreateBoatSteeringChild(task, 903, boat, services);
}
std::uint32_t ControlBoatSteeringApproach(BoatSteeringApproach& task, bool isPlayer,
    PlayerQuitCarEnterInputs quitInputs, const SteeringBoatView& boat, SteeringGoToView& goTo,
    const BoatSteeringServices& services) { // 0x64E3B0
    quitInputs.enterStartMs = std::bit_cast<std::int32_t>(task.startTime);
    if (isPlayer && task.vehicle != 0 && IsPlayerToQuitCarEnter(quitInputs))
        return CreateBoatSteeringChild(task, 203, boat, services);
    if (goTo.hasInner && goTo.innerType != 203) {
        ComputeBoatSteeringTarget(task, boat);
        const float dx = goTo.target.x - task.target->x;
        const float dy = goTo.target.y - task.target->y;
        const float dz = goTo.target.z - task.target->z;
        const float squared = (dz * dz + dy * dy) + dx * dx;
        if (squared > std::bit_cast<float>(0x3d23d70bu)) { // 0x863244: float32(0.2f * 0.2f)
            // SetTarget 0x46FE60: changed coordinates force this branch, preserving other flags.
            goTo.target = *task.target;
            goTo.targetRadius = 0.5f;
            goTo.slowDownDistance = 2.0f;
            goTo.flags |= 4;
        }
    }
    return task.subTask;
}
} // namespace sa
