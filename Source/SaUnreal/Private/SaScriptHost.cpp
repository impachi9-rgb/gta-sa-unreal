#include "SaScriptHost.h"
#include "SaScenarioSequence.h"

#include "GameTimer.h"
#include "Weather.h"

#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaScripts, Log, All);

FSaScriptHost::FSaScriptHost() = default;
FSaScriptHost::~FSaScriptHost() = default;

bool FSaScriptHost::Start(const FString& ContentRoot, const FGame& InGame, const sa::scm::ScriptWorld& World)
{
    Game = InGame;
    TArray<uint8> MainScm;
    const FString MainPath = FPaths::Combine(ContentRoot, TEXT("data"), TEXT("script"), TEXT("main.scm"));
    if (!FFileHelper::LoadFileToArray(MainScm, *MainPath))
    {
        UE_LOG(LogSaScripts, Error, TEXT("Scripts: %s is missing; main.scm does not run."), *MainPath);
        return false;
    }
    sa::scm::ScriptHost Host;
    Host.timeInMilliseconds = [this] { return Game.Timer->State().timeInMilliseconds; };
    // With sim-rate the scripts run once per 30 FPS frame: the frame's time step is the step's
    // over its share of the frame.
    Host.timeStep = [this] {
        const float Step = Game.Timer->State().timeStep;
        return Game.Rate && Game.Rate->scaled ? Step / Game.Rate->frames : Step;
    };
    Host.timeStepNonClipped = [this] {
        const float Step = Game.Timer->State().timeStepNonClipped;
        return Game.Rate && Game.Rate->scaled ? Step / Game.Rate->frames : Step;
    };
    // CTimer::ms_fOldTimeStep (CTheScripts::IsVehicleStopped), scaled like the step.
    Host.oldTimeStep = [this] {
        const float Step = Game.Timer->State().oldTimeStep;
        return Game.Rate && Game.Rate->scaled ? Step / Game.Rate->frames : Step;
    };
    Host.random = [this] { return static_cast<std::int32_t>(Game.Random->Next()); };
    // -SaScriptTrace=<script name>: every command that script runs, with its address.
    FString Traced;
    if (FParse::Value(SaCommandLine(), TEXT("SaScriptTrace="), Traced))
    {
        const std::string Name = TCHAR_TO_UTF8(*Traced.ToLower());
        // -SaScriptTraceValues: each line also shows CTheScripts::ScriptParams[0..5] as the
        // previous command of any script left them (its collected inputs, or the results it
        // stored), in decimal and as floats.
        const bool bValues = FParse::Param(SaCommandLine(), TEXT("SaScriptTraceValues"));
        Host.trace = [this, Name, bValues](const sa::scm::RunningScript& Script, int Command, std::uint32_t Ip) {
            if (Script.Name() != Name)
            {
                return;
            }
            if (!bValues || !Vm)
            {
                UE_LOG(LogSaScripts, Display, TEXT("Scripts: trace %hs %06X %s%04X"), Name.c_str(), Ip,
                    Script.notFlag ? TEXT("!") : TEXT(" "), Command);
                return;
            }
            FString Values;
            for (int32 I = 0; I < 6; ++I)
            {
                const std::int32_t V = Vm->scriptParams[I];
                float F;
                FMemory::Memcpy(&F, &V, sizeof(F));
                Values += FString::Printf(TEXT(" %d/%g"), V, F);
            }
            UE_LOG(LogSaScripts, Display, TEXT("Scripts: trace %hs %06X %s%04X  params before:%s"), Name.c_str(), Ip,
                Script.notFlag ? TEXT("!") : TEXT(" "), Command, *Values);
        };
    }
    Host.cutsceneSkipPressed = [this] { return Game.SkipPressed && Game.SkipPressed(); };
    // The used-object names of main.scm (CREATE_PICKUP -1 is the save disk, bug 261).
    Host.modelIndexByName = [this](std::string_view Name) -> std::int32_t {
        return Game.ModelIndexByName ? Game.ModelIndexByName(FString(static_cast<int32>(Name.size()), Name.data())) : -1;
    };
    Host.playerRestartingAfterDeathOrArrest = [this] { return Game.PlayerRestarting && Game.PlayerRestarting(); };
    Host.log = [](std::string_view Text) {
        UE_LOG(LogSaScripts, Display, TEXT("Scripts: %s"), UTF8_TO_TCHAR(std::string(Text).c_str()));
    };
    Vm = std::make_unique<sa::scm::ScriptVm>(std::move(Host));
    Vm->SetWorld(World);
    if (!Vm->Init(std::vector<std::uint8_t>(MainScm.GetData(), MainScm.GetData() + MainScm.Num())))
    {
        UE_LOG(LogSaScripts, Error, TEXT("Scripts: %s could not be read."), *MainPath);
        Vm.reset();
        return false;
    }
    // Streamed scripts (script.img) by the names main.scm lists, as CStreamedScripts does.
    int32 Streamed = 0;
    for (int32 Index = 0; Index < static_cast<int32>(Vm->streamedScriptEntries.size()); ++Index)
    {
        const FString Name = UTF8_TO_TCHAR(Vm->streamedScriptEntries[Index].name.c_str());
        TArray<uint8> Bytes;
        if (FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(ContentRoot, TEXT("scripts"), Name.ToLower() + TEXT(".scm")),
                FILEREAD_Silent))
        {
            Vm->SetStreamedScript(Index, std::vector<std::uint8_t>(Bytes.GetData(), Bytes.GetData() + Bytes.Num()));
            ++Streamed;
        }
    }
    Vm->StartTestScript();
    UE_LOG(LogSaScripts, Display, TEXT("Scripts: main.scm started (%u bytes of main code, %d missions, %d of %d streamed scripts)."),
        Vm->mainScriptSize, static_cast<int32>(Vm->numberOfMissionScripts), Streamed,
        static_cast<int32>(Vm->streamedScriptEntries.size()));
    return true;
}

void FSaScriptHost::Process()
{
    if (Vm)
    {
        Vm->Process();
        // CGame::Process: CUserDisplay::Process after CTheScripts::Process, so the mission clock
        // (COnscreenTimer::Process) counts with the scripts' step (docs/notes/odd-jobs.ru.md).
        sa::OnscreenTimer::Step Step;
        Step.timeStep = Vm->Host().timeStep();
        if (sa::scm::ProcessOnscreenTimer(*Vm, Step))
        {
            UE_LOG(LogSaScripts, Verbose, TEXT("Scripts: the mission clock beeps (frontend event 0x21, not played)."));
        }
    }
}
