#include "PedWaitingTasks.h"

namespace sa {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Task/TaskBasic.cpp and TaskBasic.h (GPL-3.0); checked against 1.0 US instructions.
void InitializeDryWeatherWait(DryWeatherWaitTask& task) { // 0x632800, base 0x61A3B0
    task.parent = 0;
    task.subTask = 0;
}
void DestroyDryWeatherWait(DryWeatherWaitTask& task, PedWaitingServices& services) { // 0x632830
    // 0x61A3D0: child is still visible to its deleting destructor; clear after the call.
    if (task.subTask) { services.DestroySubTask(task.subTask, task); }
    task.subTask = 0;
}
std::int32_t DryWeatherWaitType() { return 0xEC; } // 0x632820
WaitingTaskHandle FirstDryWeatherWait(PedWaitingServices& services) { // 0x632860
    return services.CreateSubTask({WaitingSubTaskKind::StandStill, 0, 1000, false, false, 8.f});
}
WaitingTaskHandle PedWaitingServices::CreateDryFirstSubTask() { return FirstDryWeatherWait(*this); }
WaitingTaskHandle NextDryWeatherWait(float rain, PedWaitingServices& services) { // 0x632840
    return rain >= 0.2f ? services.CreateDryFirstSubTask() : 0;
}
WaitingTaskHandle ControlDryWeatherWait(const DryWeatherWaitTask& task) { return task.subTask; } // 0x6328F0
DryWeatherWaitTask* CloneDryWeatherWait(PedWaitingServices& services) { // 0x636A10
    auto* clone = services.AllocateDryTask();
    if (clone) { InitializeDryWeatherWait(*clone); }
    return clone;
}
std::int32_t BusWaitType() { return 0xED; } // 0x632920
WaitingTaskHandle FirstBusWait(PedWaitingServices& services) { // 0x638940
    return services.CreateSubTask({WaitingSubTaskKind::WaitForBus});
}
WaitingTaskHandle NextBusWait(BusWaitTask& task, std::int32_t currentType,
    std::uint32_t foundBus, BusWaitingActor& actor, PedWaitingServices& services) { // 0x632940
    if (currentType == 0xEE) {
        task.bus = foundBus; // before allocation, including when allocation fails
        return services.CreateSubTask({WaitingSubTaskKind::EnterPassenger, task.bus, 0, false, false, 0.f});
    }
    if (currentType == 0x2BC) {
        actor.pedFlags |= 0x20000000u;
        actor.entityFlags |= 0x800u;
        const auto player = services.FindPlayerPed();
        if ((player && services.IsPassenger(task.bus, player)) || services.IsDriver(task.bus, player)) {
            services.BusFares(player) += 5u;
        }
    }
    return 0;
}
WaitingTaskHandle ControlBusWait(const BusWaitTask& task) { return task.subTask; } // 0x632A40
BusWaitTask* CloneBusWait(PedWaitingServices& services) { // 0x636A60
    auto* clone = services.AllocateBusTask();
    if (clone) { *clone = BusWaitTask{}; } // reconstruct, do not copy source bus/parent/subtask
    return clone;
}
}
