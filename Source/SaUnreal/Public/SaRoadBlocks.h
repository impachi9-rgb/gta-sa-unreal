#pragma once

#include "CoreMinimal.h"
#include "RoadBlocks.h"
#include "SaWeaponContent.h"

class ASaVehicle;

// The police road blocks of CRoadBlocks (SaBootstrapRoadBlocks.cpp, docs/notes/police.ru.md):
// the nodes of data/paths/ROADBLOX.DAT, the cars and barriers each block put up, and the cars
// whose cops are still to be made (bCreateRoadBlockPeds).
struct FSaRoadBlockState
{
    sa::RoadBlocks Blocks;
    bool bLoaded = false;
    bool bLoggedMissing = false;
    struct FCar
    {
        TWeakObjectPtr<ASaVehicle> Actor;
        int32 Model = -1;
        bool bCreatePeds = false;      // CVehicle bCreateRoadBlockPeds (+0x42A bit 4)
        uint8 NumPeds = 0;             // NumPedsForRoadBlock
        uint8 PedsPosition = 0;        // PedsPositionForRoadBlock
        uint32 KeepUntil = 0;          // DontUseSmallerRemovalRange
        bool bWaitingForCopModel = false;
    };
    TArray<FCar> Cars;
    struct FBarrier
    {
        int32 Handle = 0;              // the script object drawing it
        sa::Vector3 Position{};
        uint32 EndOfLife = 0;          // CObject::m_nEndOfLifeTime (TEMP_OBJECT)
    };
    TArray<FBarrier> Barriers;
    TMap<int32, FSaWeaponModel> ObjectModels;  // the barrier glb, for its collision box
    TArray<int32> CopIds;              // the ambient ped ids of the road block cops
    int32 NextCopId = -300000;
    int32 BlocksBuilt = 0, CarsMade = 0, BarriersMade = 0, CopsMade = 0;
};
