#pragma once

#include "CoreMinimal.h"

#include "ScriptVm.h"
#include "ScriptWorld.h"
#include "StepRate.h"

#include <memory>

namespace sa {
class GameClock;
class GameTimer;
class Weather;
class CrtRandom;
}

// Runs main.scm in the game: the portable ScriptVm (CTheScripts / CRunningScript) with the
// host's timer and CRT random state; the world commands go to the interfaces Start is given
// (FSaScriptWorld). Process() is CTheScripts::Process and runs once per game step, inside
// CGame::Process after CClock and CWeather, on game time.
class FSaScriptHost
{
public:
    struct FGame
    {
        sa::GameTimer* Timer{};
        sa::GameClock* Clock{};
        sa::Weather* Weather{};
        sa::CrtRandom* Random{};
        // CCutsceneMgr::IsCutsceneSkipButtonBeingPressed on the step (the scene-skip jump).
        TFunction<bool()> SkipPressed;
        // CPlayerInfo::m_nPlayerState of the player in focus is not PLAYING (wasted or busted):
        // CRunningScript::DoDeathArrestCheck ends the mission.
        TFunction<bool()> PlayerRestarting;
        // CModelInfo::GetModelInfo(name, &index) for CTheScripts::UpdateObjectIndices (0x486780):
        // the lowest model index of that name in the loaded IDE files, -1 without it.
        TFunction<int32(const FString&)> ModelIndexByName;
        // The step's sim-rate (docs/notes/sim-rate.ru.md): the scripts run once per 30 FPS frame
        // and read that frame's time step.
        const sa::StepRate* Rate{};
    };

    FSaScriptHost();
    ~FSaScriptHost();

    // Loads <content>/data/script/main.scm and the streamed scripts in <content>/scripts.
    bool Start(const FString& ContentRoot, const FGame& Game, const sa::scm::ScriptWorld& World);
    void Process();
    bool IsRunning() const { return Vm != nullptr; }
    sa::scm::ScriptVm* GetVm() const { return Vm.get(); }

private:
    FGame Game;
    std::unique_ptr<sa::scm::ScriptVm> Vm;
};
