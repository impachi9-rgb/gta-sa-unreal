#pragma once

#include "CoreMinimal.h"

#include "EntityLights.h"
#include "TrafficLights.h"

#include <span>
#include <vector>

class ASaBootstrapGameMode;

// The traffic lights' display in the game (docs/notes/traffic-lights.ru.md): the coronas host
// (SaBootstrapCoronas.cpp) runs CEntity::PreRender for the entities of the render lists and
// hands each traffic light model to Process, which runs the core's
// CTrafficLights::DisplayActualLight. At the end of the step CBrightLights::Render and
// CShinyTexts::Render turn what was registered into triangle lists, which the coronas host draws
// in every frame until the next step (the flicker's rand is drawn once a step, so it does not
// follow the frame rate).
//
// Options: -SaNoTrafficLights (none drawn, for measuring), -SaTrafficLightsLog (a line a second).
struct FSaTrafficLights
{
    bool bDisabled{};
    bool bLog{};
    double LastLog{};

    // What DisplayActualLight reads besides the entity; set by the coronas host each step.
    sa::trafficlights::DisplayInputs Inputs;

    // The model a model id stands for, by its IDE name (cached).
    TMap<int32, sa::trafficlights::Model> Models;
    sa::trafficlights::Model ModelOf(ASaBootstrapGameMode& Mode, int32 ModelId);

    // CEntity::PreRender (0x535FA0) for a traffic light: DisplayActualLight. Returns false for any
    // other model.
    bool Process(ASaBootstrapGameMode& Mode, int32 ModelId, const sa::Matrix& Matrix,
        std::span<const sa::coronas::Light2dEffect> Lights, sa::coronas::CoronaSink& Coronas, uint32 IdBase,
        uint64 ShadowId, int32 ShadowTexture, std::vector<sa::StaticShadowStore>* Shadows);

    // The step's lists (CBrightLights::Render, CShinyTexts::Render), kept for the frames.
    void EndStep();
    sa::trafficlights::Im3dList Bright, Shiny;

private:
    sa::trafficlights::BrightLights BrightLights;
    sa::trafficlights::ShinyTexts ShinyTexts;
    std::vector<sa::trafficlights::Effect> Effects;
    std::vector<sa::coronas::PointLightRequest> PointLights;
    int32 Processed{};
};
