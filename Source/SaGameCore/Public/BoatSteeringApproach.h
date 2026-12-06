#pragma once
#include "CarJack.h"
#include <cstdint>
#include <functional>
#include <optional>

namespace sa {
struct BoatSteeringApproach {
    std::uint32_t parent{}, subTask{}, vehicle{};
    // The original ctor leaves target uninitialized. No target exists until ComputeTarget.
    std::optional<Vector3> target;
    std::uint8_t achieved{};
    std::uint32_t startTime{};
};
struct SteeringBoatView {
    Matrix matrix;
    Vector3 frontSeat{}, boatDummy{};
    std::int32_t modelInfoType{}; // 5 selects boatDummy; every other type selects frontSeat
};
struct SteeringGoToView {
    bool hasInner{};
    std::int32_t innerType{};
    Vector3 target{};
    float targetRadius{}, slowDownDistance{};
    std::uint8_t flags{};
};
struct SteeringChildRequest {
    std::int32_t type{};
    Vector3 target{};
    std::int32_t moveState{4}, duration{-1};
    float targetRadius{0.5f}, slowDownDistance{2.0f}, blendDelta{8.0f};
};
// Initialize only fresh storage; registered vehicle slots remain stable until Destroy.
// Callbacks are synchronous/nonthrowing and do not mutate other state. Allocation may fail.
// Reference owners may clear vehicle between calls. Returned children belong to the scheduler.
struct BoatSteeringServices {
    std::function<void(std::uint32_t&)> registerVehicle, cleanUpVehicle;
    std::function<void(std::uint32_t)> destroySubTask;
    std::function<BoatSteeringApproach*()> allocateTask;
    // GoTo has mustOvershoot=false/stopExactly=false; StandStill has both idle flags=false.
    std::function<std::uint32_t(const SteeringChildRequest&)> createChild;
};
SA_CORE_API void InitializeBoatSteeringApproach(BoatSteeringApproach&, std::uint32_t vehicle, const BoatSteeringServices&); // 0x649090
SA_CORE_API void DestroyBoatSteeringApproach(BoatSteeringApproach&, const BoatSteeringServices&); // 0x649100
// A live vehicle and matrix are preconditions, as in the original function.
SA_CORE_API void ComputeBoatSteeringTarget(BoatSteeringApproach&, const SteeringBoatView&); // 0x649160
SA_CORE_API BoatSteeringApproach* CloneBoatSteeringApproach(const BoatSteeringApproach&, const BoatSteeringServices&); // 0x64A350
SA_CORE_API std::uint32_t CreateBoatSteeringChild(BoatSteeringApproach&, std::int32_t type, const SteeringBoatView&, const BoatSteeringServices&); // 0x64CDA0
SA_CORE_API std::uint32_t NextBoatSteeringApproach(BoatSteeringApproach&, std::int32_t subTaskType); // 0x64E350
SA_CORE_API std::uint32_t FirstBoatSteeringApproach(BoatSteeringApproach&, std::uint32_t now, const SteeringBoatView&, const BoatSteeringServices&); // 0x64E390
// quitInputs must describe the same frame; the function supplies the task's actual start time.
// Retarget requires a live vehicle/matrix whenever hasInner && innerType != StandStill(203).
SA_CORE_API std::uint32_t ControlBoatSteeringApproach(BoatSteeringApproach&, bool isPlayer,
    PlayerQuitCarEnterInputs quitInputs, const SteeringBoatView&, SteeringGoToView&, const BoatSteeringServices&); // 0x64E3B0
} // namespace sa
