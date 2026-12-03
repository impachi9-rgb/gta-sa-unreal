#pragma once

#include "CoreMinimal.h"

// Ray-traced shadows of local lights (docs/notes/ray-tracing.ru.md stage 3b, ADR 0197,
// SaBootstrapLocalShadows.cpp; core sa::localshadows in LocalLightShadows.h). The game mode steps
// them (ASaBootstrapGameMode::StepLocalLights after RelightWithPointLights) and draws them
// (DrawLocalLights); this is what the rest of the host needs.
namespace SaLocalShadows
{
// The world ends: the lights' actor goes with it (the options and the once-logged lines stay).
void Reset();
}
