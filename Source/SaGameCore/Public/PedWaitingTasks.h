#pragma once
#include "SaCoreExport.h"
#include <cstdint>

namespace sa {
using WaitingTaskHandle = std::uint32_t; // zero is no task; never an original process address
struct DryWeatherWaitTask { WaitingTaskHandle parent{}, subTask{}; };
struct BusWaitTask { WaitingTaskHandle parent{}, subTask{}; std::uint32_t bus{}; };
struct BusWaitingActor { std::uint32_t pedFlags{}, entityFlags{}; };
enum class WaitingSubTaskKind : std::uint8_t { StandStill = 3, WaitForBus = 4, EnterPassenger = 5 };
struct WaitingSubTaskRequest {
    WaitingSubTaskKind kind{};
    std::uint32_t bus{};
    std::int32_t duration{};
    bool flagA{}, flagB{};
    float blendDelta{};
};
struct SA_CORE_API PedWaitingServices {
    virtual ~PedWaitingServices() = default;
    virtual WaitingTaskHandle CreateSubTask(const WaitingSubTaskRequest& request) = 0;
    virtual DryWeatherWaitTask* AllocateDryTask() = 0;
    virtual BusWaitTask* AllocateBusTask() = 0;
    virtual void DestroySubTask(WaitingTaskHandle child, DryWeatherWaitTask& owner) = 0;
    virtual std::uint32_t FindPlayerPed() = 0; // native player index -1
    virtual bool IsPassenger(std::uint32_t bus, std::uint32_t player) = 0;
    virtual bool IsDriver(std::uint32_t bus, std::uint32_t player) = 0; // may receive player zero
    // Called only for a valid player on the bus. Balance is a wrapping uint32 counter.
    virtual std::uint32_t& BusFares(std::uint32_t player) = 0;
    // The original Next dispatches First virtually; the default creates the native standstill.
    virtual WaitingTaskHandle CreateDryFirstSubTask();
};
SA_CORE_API void InitializeDryWeatherWait(DryWeatherWaitTask& task);
SA_CORE_API void DestroyDryWeatherWait(DryWeatherWaitTask& task, PedWaitingServices& services);
SA_CORE_API std::int32_t DryWeatherWaitType();
SA_CORE_API WaitingTaskHandle FirstDryWeatherWait(PedWaitingServices& services);
SA_CORE_API WaitingTaskHandle NextDryWeatherWait(float rain, PedWaitingServices& services);
SA_CORE_API WaitingTaskHandle ControlDryWeatherWait(const DryWeatherWaitTask& task);
SA_CORE_API DryWeatherWaitTask* CloneDryWeatherWait(PedWaitingServices& services);
SA_CORE_API std::int32_t BusWaitType();
SA_CORE_API WaitingTaskHandle FirstBusWait(PedWaitingServices& services);
// currentType is the current subtask's GetTaskType; foundBus is its bus when type is 0xEE.
SA_CORE_API WaitingTaskHandle NextBusWait(BusWaitTask& task, std::int32_t currentType,
    std::uint32_t foundBus, BusWaitingActor& actor, PedWaitingServices& services);
SA_CORE_API WaitingTaskHandle ControlBusWait(const BusWaitTask& task);
SA_CORE_API BusWaitTask* CloneBusWait(PedWaitingServices& services);
}
