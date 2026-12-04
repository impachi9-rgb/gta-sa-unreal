#pragma once

// CTheScripts::UpsideDownCars (CUpsideDownCarCheck) in the host: SaBootstrapUpsideDownCars.cpp.
#include "CoreMinimal.h"

#include <cstdint>
#include <optional>

struct FScriptEntities;

// CUpsideDownCarCheck::IsCarUpsideDown(int) (0x463830) for a script car: nullopt when the handle
// names no car, otherwise the core's IsCarUpsideDown over the car's real state.
std::optional<bool> SaScriptCarUpsideDown(const FScriptEntities& Entities, std::int32_t Car);
