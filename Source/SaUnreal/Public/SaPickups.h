#pragma once

#include "CoreMinimal.h"
#include "Pickups.h"
#include "SaWeaponContent.h"

class AActor;

// The game mode's pickups (SaBootstrapPickups.cpp, docs/notes/pickups.ru.md): CPickups' pool,
// the player fields CPickup::Update keeps, and the drawn object of each pickup that has one.
struct FSaPickupState
{
    sa::Pickups Pool;
    sa::PickupPlayer Player;            // the fields that last between steps (delayed weapon, adrenaline)
    int32 Money{};                      // CPlayerInfo::m_nMoney while the scripts' player is absent
    int32 WantedLevel{};                // CWanted is not ported: the level a bribe lowers
    uint32 FrameCounter{};              // CTimer::m_FrameCounter of the pickup steps
    bool CollectDown{};                 // the collect button on the last step (its JustDown)
    // Model id -> content glb: weapons/<model>.glb, objects/<ide>/<name>.glb for the rest.
    TMap<int32, FString> ModelPaths;
    TMap<int32, FSaWeaponModel> Models;
    // The weapon models (IDE weap): their collision box is CTempColModels::ms_colModelWeapon
    // unless WEAPONS.COL has a record of the name (upper case -> box min, max), bug 285.
    TSet<int32> WeaponModels;
    TMap<FString, TPair<sa::Vector3, sa::Vector3>> WeaponColBoxes;
    struct FVisual
    {
        TWeakObjectPtr<AActor> Actor;
        int32 Model{-1};
        uint16 Reference{};
        // The opaque sections drawn with M_GtaPedVertex, lit per vertex each frame (bug 286).
        struct FLitSection
        {
            int32 Section{};
            int32 Part{};
            TArray<FVector> Positions;
        };
        TArray<FLitSection> Lit;
    };
    TMap<int32, FVisual> Visuals;       // pool index -> the drawn CObject
    int32 Collected{};
    // -SaPickupAt= items with z <= -100 that wait for the collision under their point: at the
    // level's start FindGroundZForCoord has nothing to hit and answers its default of 20.
    TArray<FString> Waiting;
    bool bLogged{};
    // The snapshot corona DoPickUpEffects registered on the last pickup step; the coronas'
    // next step registers it (all snapshots share one corona id, as in the executable).
    sa::PickupCorona Corona;
    bool bCorona{};
};
