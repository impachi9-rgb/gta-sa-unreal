#pragma once

#include "CoreMinimal.h"

// Where a frame's wall time went, for the hitch mark (bug 345, SaHitchMark.cpp): the CPU time the
// process and its game, render and RHI threads actually ran during the frame, against the frame's
// wall time, and how busy the whole machine was. A long frame whose game thread neither ran nor
// waited in an engine wait while other processes held the cores was not scheduled; one whose
// threads waited (game thread wait, present) waited on something. QueryThreadCycleTime and
// QueryProcessCycleTime count cycles exactly (GetThreadTimes ticks at 15.6 ms); the machine's load
// comes from GetSystemTimes over windows of at least 250 ms, the latest closed window per frame.
// Cost: four cycle-time queries a frame, a GetSystemTimes every 250 ms. Windows only; elsewhere
// Available() is false and the figures are zero.
namespace SaFrameCpu
{
struct FSample
{
    float WallMs{};          // since the previous Sample() call
    float ProcessCpuMs{};    // all threads of the process
    float GameCpuMs{};
    float RenderCpuMs{};
    float RhiCpuMs{};        // -1 when there is no dedicated RHI thread
    float MachineBusyCores{};  // all processes, the latest window
    float OthersBusyCores{};   // all processes but this one, the same window
    float GcMs{};            // garbage collection that ran in the frame
    int16 SyncLoads{};       // packages loaded synchronously in the frame (OnSyncLoadPackage)
    int16 LoadFlushes{};     // FlushAsyncLoading calls in the frame (OnAsyncLoadingFlush)
};

void Start();
bool Available();
int32 Cores();
// Once per frame on the game thread.
FSample Sample();
}
