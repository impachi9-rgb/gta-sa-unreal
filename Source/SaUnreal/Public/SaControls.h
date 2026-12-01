#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

// Every key and mouse button a simulation step can read: those the executable has a key code
// for (SaBootstrapControls.cpp). Bit N of the game mode's key sets is key N.
const TArray<FKey>& SaStepKeyList();
