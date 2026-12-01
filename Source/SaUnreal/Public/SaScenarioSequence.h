#pragma once

#include "CoreMinimal.h"

class IConsoleVariable;

// Scenario sequences (docs/notes/scenario-sequence.ru.md): -SaScenarioSequence=<file> runs
// several off-screen scenarios in one process. Each scenario is a run of the game with its own
// arguments; between two runs the level is opened again, so the world, the game mode and every
// actor start afresh, and the process-wide state below returns to a fresh launch's.
//
// The host reads its options through SaCommandLine(), never FCommandLine::Get(): outside a
// sequence it is the process's command line, inside one the running scenario's.

// The command line of the game's current run.
const TCHAR* SaCommandLine();

// A switch of the current run's command line, read once per run (for per-frame code that would
// otherwise keep it in a function-local static, which a later scenario would never reach).
bool SaRunParam(const TCHAR* Switch);

// The game's runs in this process: 1 for the first, one more for each scenario of a sequence.
// Reopening the level for a new game or a load (the pause menu) is the same run.
uint32 SaRunGeneration();

// A function-local or namespace-scope value that returns to its initial value at each run, as a
// fresh process would start it. tools/process_state_audit.py lists statics that are neither this
// nor marked process-wide on purpose.
template <typename T>
class TSaPerRun
{
public:
    TSaPerRun() : Initial(), Value() {}
    explicit TSaPerRun(const T& InInitial) : Initial(InInitial), Value(InInitial) {}

    T& Get()
    {
        const uint32 Current = SaRunGeneration();
        if (Generation != Current)
        {
            Value = Initial;
            Generation = Current;
        }
        return Value;
    }
    operator T&() { return Get(); }
    TSaPerRun& operator=(const T& NewValue)
    {
        Get() = NewValue;
        return *this;
    }
    T* operator->() { return &Get(); }

private:
    T Initial;
    T Value;
    uint32 Generation = 0;
};

// A value computed from the run's options at its first use in each run (what a function-local
// 'static const X = [] { ... }();' computes once per process).
template <typename T>
class TSaPerRunOnce
{
public:
    template <typename FCompute>
    const T& Get(FCompute&& Compute)
    {
        TOptional<T>& Cached = Slot.Get();
        if (!Cached.IsSet())
        {
            Cached.Emplace(Compute());
        }
        return Cached.GetValue();
    }

private:
    TSaPerRun<TOptional<T>> Slot;
};

// Before the host changes a console variable: its value is noted the first time, and put back
// when the next scenario of a sequence starts (a fresh process would have it).
void SaNoteConsoleVariable(IConsoleVariable* Variable);

namespace SaScenarioSequence
{
// Whether this process runs a scenario sequence.
bool IsActive();

// The end of the current scenario: its time is up or it finished its work. In a sequence the
// next scenario starts (the level is opened again) or, after the last, the game exits; returns
// false outside a sequence, where the caller exits as before.
bool EndScenario(UObject* WorldContext, const TCHAR* Why);
}
