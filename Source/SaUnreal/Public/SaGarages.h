#pragma once

#include "CoreMinimal.h"
#include "GarageCamera.h"
#include "Garages.h"

#include <string>

// The game mode's garages (SaBootstrapGarages.cpp, docs/notes/garages.ru.md): CGarages loaded from
// the scene IPLs' grge lines, and the garage door objects of the streamed world.
struct FSaGarageDoor
{
    sa::Vector3 DummyPosition{};      // the CDummyObject's placement the door moves from
    sa::Vector3 DummyRight{1.f, 0.f, 0.f}; // its matrix's right vector (the garage camera)
    float MinZ{}, MaxZ{};             // the model's collision box (FindDoorHeightForMI)
    int32 Garage{-1};                 // CObject::m_nGarageDoorGarageIndex (+0x147): -1 until found
    bool bObject{};                   // a CObject now (the dummy's own pose otherwise)
};

struct FSaGarageState
{
    sa::garages::Garages Garages;
    bool bLoaded{};
    TMap<int32, FSaGarageDoor> Doors; // collision entity -> door
    TSet<int32> DoorsPosed;           // door objects whose pose this file draws
    bool bControlsOff{};              // CPad::DisablePlayerControls bit 2 (0x04) set by a garage
    TSet<FString> Logged;             // the "not ported" lines already written
    std::string LoggedMessage;        // the last garage message key written to the log
    TArray<uint8> LoggedDoorState;    // per garage: the last door state written to the log
    sa::garages::GarageCameraState Camera; // CCamera's garage fields (CamControl)
};
