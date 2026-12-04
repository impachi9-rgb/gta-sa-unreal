#pragma once

#include "CoreMinimal.h"
#include "PoliceHelis.h"

class ASaVehicle;

// The police helicopters of CHeli (SaBootstrapPoliceHelis.cpp, docs/notes/police.ru.md): the two
// slots of CHeli::pHelis, the AI state of each helicopter flying, and those dropped from a slot
// (wrecked or sent away) that still fly until they are far enough to go.
struct FSaPoliceHeliState
{
    sa::PoliceHelis Helis;
    std::array<sa::PoliceHeliSlot, 2> Slots{};
    struct FHeli
    {
        TWeakObjectPtr<ASaVehicle> Actor;
        sa::HeliAi Ai;
        int32 Slot = -1;               // -1: dropped from CHeli::pHelis
        int32 Id = 0;
        float LastLoggedDistance = -1.f;
    };
    TArray<FHeli> Flying;
    int32 NextId = 1;
    int32 Made = 0;
    bool bWaitingForModel = false;
};
