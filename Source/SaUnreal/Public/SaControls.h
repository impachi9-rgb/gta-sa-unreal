#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

// Every key and mouse button a simulation step can read: those the executable has a key code
// for (SaBootstrapControls.cpp). Bit N of the game mode's key sets is key N.
const TArray<FKey>& SaStepKeyList();

class APlayerController;
// The first key or mouse button the executable has a code for that went down this frame: its
// RsKeyCodes value, or its mouse button with bMouse (the game menu's redefine rows).
bool SaBoundKeyJustPressed(const APlayerController* Controller, int32& Code, bool& bMouse);
