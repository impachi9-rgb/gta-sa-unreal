#pragma once

#include "CoreMinimal.h"

#include "Cutscene.h"
#include "GameLogic.h"
#include "Hud.h"

// The player's death and resurrection (SaBootstrapPlayerDeath.cpp, docs/notes/player-death.ru.md):
// CGameLogic, CRestart, CMessages' big messages and TheCamera's fade, which DO_FADE shares.
struct FSaPlayerDeath
{
    sa::GameLogic Logic;
    sa::Restart Restart;
    sa::ui::BigMessages BigMessages;
    sa::CameraFade Fader;
    // CEventDeath was added this step; its response (CTaskSimpleDead) sets PEDSTATE_DEAD on the
    // next step's ProcessPed.
    bool DeathEventPending{};
    // -SaPedDropAt=<seconds>,<metres>: the player lifted that far at that game time (a fall to
    // death for unattended runs); a negative time once it is done.
    float DropAtSeconds{-1.f};
    float DropMetres{};
    // -SaPedWarpAt=<seconds>,x,y,z,heading[;...] (checks only): the player, on foot, put at that
    // point (feet height, degrees) at that game time, as SET_CHAR_COORDINATES does; several warps
    // in time order (the city-to-city teleports of tools/perf_routes.ps1). Done ones are removed.
    struct FWarp
    {
        float AtSeconds{};
        float To[4]{};
    };
    TArray<FWarp> Warps;
    // -SaArrestAt=<seconds>: PEDSTATE_ARRESTED (0x3F) at that game time, the busted path without a
    // cop's arrest task (CTaskSimpleArrested is not ported); negative once done.
    float ArrestAtSeconds{-1.f};
    bool ArrestCameraLogged{};
    bool NoRestartPointLogged{};
    bool InVehicleLogged{};
};
