#include "SaScenarioSequence.h"
#include "SaGraphicsSettings.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

// Scenario sequences (docs/notes/scenario-sequence.ru.md). The file of -SaScenarioSequence= has
// one scenario a line, '#' starts a comment:
//
//     <name> <TAB> <seconds> <TAB> <the scenario's whole command line>
//
// The command line is the one a single launch of the scenario would have (tools/run_scenarios.ps1
// writes it), without -SaBootstrapSmokeSeconds= and -abslog=: the run ends after <seconds> as
// -SaBootstrapSmokeSeconds=<seconds> would end it, and the process's log takes every scenario,
// between "SaScenario: begin <name>" and "SaScenario: end <name>" lines.
DEFINE_LOG_CATEGORY_STATIC(LogSaScenario, Log, All);

namespace
{
// Options the engine or the host reads once per process: a scenario's value must be the process's.
// The engine's own options (anything not -Sa...) must appear on the process's command line as they
// are; the host's are below (the content it loads and caches, the HD overrides' folder).
const TCHAR* const ProcessOptions[] = {TEXT("SaContentRoot="), TEXT("SaGameDir="), TEXT("SaHdRoot=")};
const TCHAR* const ProcessSwitches[] = {TEXT("SaNoHd")};

struct FScenario
{
    FString Name;
    int32 Seconds = 0;
    FString CommandLine;
    FString Refusal; // why the scenario cannot run in this process; empty when it can
};

// per-process: the sequence itself, its position and what it restores between scenarios.
struct FSequenceState
{
    bool bLoaded = false;
    bool bActive = false;
    bool bFinished = false;
    TArray<FScenario> Scenarios;
    int32 Index = INDEX_NONE;
    int32 PendingIndex = INDEX_NONE;
    int32 Ran = 0;
    double BeganAt = 0.0;
    uint32 Generation = 1;
    // What a fresh process has, put back at each scenario.
    TMap<IConsoleVariable*, FString> ConsoleVariables;
    TArray<IConsoleVariable*> ConsoleVariableOrder;
    bool bScreenMessages = true;
    // SaRunParam's answers in the current run.
    TMap<FString, bool> Params;
    uint32 ParamsGeneration = 0;
};

FSequenceState& State()
{
    static FSequenceState S; // per-process: see FSequenceState
    return S;
}

TArray<FString> Tokens(const TCHAR* Line)
{
    TArray<FString> Result;
    FString Token;
    while (FParse::Token(Line, Token, false))
    {
        Result.Add(Token);
    }
    return Result;
}

// A line as the process would have it: Windows splits a command line into arguments without
// their quotes, and Unreal joins them again (FCommandLine::BuildFromArgV) quoting the value of an
// argument with a space ("-SaX=a b" becomes -SaX="a b"). Without this, FParse::Value would cut a
// quoted scenario option at its first space.
FString AsProcessLine(const FString& Line)
{
    FString Result;
    for (FString Token : Tokens(*Line))
    {
        Token.ReplaceInline(TEXT("\""), TEXT(""));
        if (Token.Contains(TEXT(" ")))
        {
            int32 Equals = INDEX_NONE;
            Token = Token.FindChar(TEXT('='), Equals)
                ? FString::Printf(TEXT("%s\"%s\""), *Token.Left(Equals + 1), *Token.Mid(Equals + 1))
                : FString::Printf(TEXT("\"%s\""), *Token);
        }
        Result += Result.IsEmpty() ? Token : TEXT(" ") + Token;
    }
    return Result;
}

// Why a scenario cannot run in this process, or an empty string.
FString Refusal(const FString& Scenario, const TCHAR* Process)
{
    TArray<FString> ProcessTokens = Tokens(Process);
    for (const FString& Token : Tokens(*Scenario))
    {
        if (Token.StartsWith(TEXT("-SaScenarioSequence="), ESearchCase::IgnoreCase))
        {
            return TEXT("a sequence inside a sequence");
        }
        if (Token.StartsWith(TEXT("-Sa"), ESearchCase::IgnoreCase) || Token.StartsWith(TEXT("\"-Sa"), ESearchCase::IgnoreCase))
        {
            continue;
        }
        if (!ProcessTokens.ContainsByPredicate([&Token](const FString& Other) { return Other.Equals(Token, ESearchCase::IgnoreCase); }))
        {
            return FString::Printf(TEXT("the engine reads %s once, at its start, and the process was started without it"), *Token);
        }
    }
    for (const TCHAR* Option : ProcessOptions)
    {
        FString Mine, Theirs;
        const bool bMine = FParse::Value(*Scenario, Option, Mine);
        const bool bTheirs = FParse::Value(Process, Option, Theirs);
        if (bMine != bTheirs || Mine != Theirs)
        {
            return FString::Printf(TEXT("-%s is read once per process and differs from the process's"), Option);
        }
    }
    for (const TCHAR* Switch : ProcessSwitches)
    {
        if (FParse::Param(*Scenario, Switch) != FParse::Param(Process, Switch))
        {
            return FString::Printf(TEXT("-%s is read once per process and differs from the process's"), Switch);
        }
    }
    return FString();
}

void LogBegin(const FSequenceState& S, int32 Index)
{
    const FScenario& Scenario = S.Scenarios[Index];
    UE_LOG(LogSaScenario, Display, TEXT("SaScenario: begin %s (%d of %d, run %u, %d s): %s"), *Scenario.Name, Index + 1,
        S.Scenarios.Num(), S.Generation, Scenario.Seconds, *Scenario.CommandLine);
}

// The first scenario from From on that can run; the refused ones are logged as begun and ended.
int32 NextRunnable(FSequenceState& S, int32 From)
{
    for (int32 Index = From; Index < S.Scenarios.Num(); ++Index)
    {
        const FScenario& Scenario = S.Scenarios[Index];
        if (Scenario.Refusal.IsEmpty())
        {
            return Index;
        }
        UE_LOG(LogSaScenario, Display, TEXT("SaScenario: begin %s (%d of %d, refused)"), *Scenario.Name, Index + 1, S.Scenarios.Num());
        UE_LOG(LogSaScenario, Warning, TEXT("SaScenario: %s is refused: %s; run it alone."), *Scenario.Name, *Scenario.Refusal);
        UE_LOG(LogSaScenario, Display, TEXT("SaScenario: end %s (refused)"), *Scenario.Name);
    }
    return INDEX_NONE;
}

// The process-wide state a fresh launch would have, put back before the next scenario's world.
void ResetProcessState(FSequenceState& S)
{
    for (IConsoleVariable* Variable : S.ConsoleVariableOrder)
    {
        Variable->Set(*S.ConsoleVariables[Variable], ECVF_SetByGameOverride);
    }
    GAreScreenMessagesEnabled = S.bScreenMessages;
}

void OnPreWorldInitialization(UWorld* World, const UWorld::InitializationValues)
{
    FSequenceState& S = State();
    if (!World || !World->IsGameWorld() || S.PendingIndex == INDEX_NONE)
    {
        return;
    }
    // The previous world is gone (its actors' EndPlay ran with the previous run's options).
    S.Index = S.PendingIndex;
    S.PendingIndex = INDEX_NONE;
    ++S.Generation;
    ++S.Ran;
    S.BeganAt = FPlatformTime::Seconds();
    ResetProcessState(S);
    LogBegin(S, S.Index);
}

void Load()
{
    FSequenceState& S = State();
    if (S.bLoaded)
    {
        return;
    }
    S.bLoaded = true;
    S.bScreenMessages = GAreScreenMessagesEnabled;
    const TCHAR* Process = FCommandLine::Get();
    FString Path;
    if (!FParse::Value(Process, TEXT("SaScenarioSequence="), Path))
    {
        return;
    }
    TArray<FString> Lines;
    if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
    {
        UE_LOG(LogSaScenario, Error, TEXT("SaScenario: cannot read the sequence %s."), *Path);
        FPlatformMisc::RequestExit(false, TEXT("SaScenarioSequence"));
        return;
    }
    for (const FString& Line : Lines)
    {
        if (Line.TrimStart().IsEmpty() || Line.TrimStart().StartsWith(TEXT("#")))
        {
            continue;
        }
        TArray<FString> Fields;
        Line.ParseIntoArray(Fields, TEXT("\t"), false);
        if (Fields.Num() != 3 || Fields[0].IsEmpty() || !Fields[1].IsNumeric())
        {
            UE_LOG(LogSaScenario, Error, TEXT("SaScenario: %s: not <name> TAB <seconds> TAB <arguments>: %s"), *Path, *Line);
            continue;
        }
        FScenario Scenario;
        Scenario.Name = Fields[0].TrimStartAndEnd();
        Scenario.Seconds = FCString::Atoi(*Fields[1]);
        // As a single launch: the scenario's line, then the time it runs.
        const FString Arguments = AsProcessLine(Fields[2]);
        Scenario.CommandLine = FString::Printf(TEXT("%s -SaBootstrapSmokeSeconds=%d"), *Arguments, Scenario.Seconds);
        Scenario.Refusal = Scenario.Seconds > 0 ? Refusal(Arguments, Process) : FString(TEXT("no time to run"));
        S.Scenarios.Add(MoveTemp(Scenario));
    }
    S.bActive = true;
    FWorldDelegates::OnPreWorldInitialization.AddStatic(&OnPreWorldInitialization);
    UE_LOG(LogSaScenario, Display, TEXT("SaScenario: sequence %s, %d scenarios."), *Path, S.Scenarios.Num());
    S.Index = NextRunnable(S, 0);
    if (S.Index == INDEX_NONE)
    {
        S.bFinished = true;
        UE_LOG(LogSaScenario, Display, TEXT("SaScenario: sequence finished, no scenario to run."));
        FPlatformMisc::RequestExit(false, TEXT("SaScenarioSequence"));
        return;
    }
    S.Ran = 1;
    S.BeganAt = FPlatformTime::Seconds();
    LogBegin(S, S.Index);
}
}

const TCHAR* SaCommandLine()
{
    Load();
    const FSequenceState& S = State();
    const TCHAR* Base = S.bActive && S.Scenarios.IsValidIndex(S.Index) ? *S.Scenarios[S.Index].CommandLine : FCommandLine::Get();
    // The graphics settings' switches (SaGraphicsSettings.h): what the player chose in the
    // graphics menu, as the run started, after the run's own options.
    const FString& Switches = SaGraphicsSettings::RunSwitches(Base);
    if (Switches.IsEmpty())
    {
        return Base;
    }
    // per-process: the composed lines, kept so that a pointer returned earlier stays valid.
    static TArray<TUniquePtr<FString>> Composed;
    static const TCHAR* ComposedBase = nullptr; // per-process, with Composed
    static FString ComposedSwitches; // per-process, with Composed
    if (Composed.IsEmpty() || ComposedBase != Base || ComposedSwitches != Switches || !Composed.Last()->StartsWith(Base))
    {
        Composed.Add(MakeUnique<FString>(FString::Printf(TEXT("%s %s"), Base, *Switches)));
        ComposedBase = Base;
        ComposedSwitches = Switches;
    }
    return **Composed.Last();
}

bool SaRunParam(const TCHAR* Switch)
{
    const TCHAR* Line = SaCommandLine();
    FSequenceState& S = State();
    if (S.ParamsGeneration != S.Generation)
    {
        S.Params.Reset();
        S.ParamsGeneration = S.Generation;
    }
    if (const bool* Known = S.Params.Find(Switch))
    {
        return *Known;
    }
    return S.Params.Add(Switch, FParse::Param(Line, Switch));
}

uint32 SaRunGeneration()
{
    return State().Generation;
}

void SaNoteConsoleVariable(IConsoleVariable* Variable)
{
    FSequenceState& S = State();
    if (Variable && !S.ConsoleVariables.Contains(Variable))
    {
        S.ConsoleVariables.Add(Variable, Variable->GetString());
        S.ConsoleVariableOrder.Add(Variable);
    }
}

namespace SaScenarioSequence
{
bool IsActive()
{
    Load();
    return State().bActive;
}

bool EndScenario(UObject* WorldContext, const TCHAR* Why)
{
    Load();
    FSequenceState& S = State();
    if (!S.bActive)
    {
        return false;
    }
    if (S.bFinished || S.PendingIndex != INDEX_NONE || !S.Scenarios.IsValidIndex(S.Index))
    {
        return true; // already ending
    }
    UE_LOG(LogSaScenario, Display, TEXT("SaScenario: end %s (%s, %.1f s of wall time)"), *S.Scenarios[S.Index].Name, Why,
        FPlatformTime::Seconds() - S.BeganAt);
    const int32 Next = NextRunnable(S, S.Index + 1);
    if (Next == INDEX_NONE || !WorldContext)
    {
        S.bFinished = true;
        UE_LOG(LogSaScenario, Display, TEXT("SaScenario: sequence finished, %d of %d scenarios run in one process."), S.Ran,
            S.Scenarios.Num());
        FPlatformMisc::RequestExit(false, TEXT("SaScenarioSequence"));
        return true;
    }
    // The next run: the level opened again, as Start New Game does it (ASaBootstrapGameMode's
    // restart), with the next scenario's options once the old world is gone.
    S.PendingIndex = Next;
    UGameplayStatics::OpenLevel(WorldContext, FName(*UGameplayStatics::GetCurrentLevelName(WorldContext)));
    return true;
}
}
