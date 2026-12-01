#include "SaBootstrapTrafficLights.h"

#include "SaBootstrapGameMode.h"
#include "SaWorldStreamer.h"

#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"

#include "WorldStreaming.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaTrafficLights, Log, All);

sa::trafficlights::Model FSaTrafficLights::ModelOf(ASaBootstrapGameMode& Mode, int32 ModelId)
{
    if (const sa::trafficlights::Model* Found = Models.Find(ModelId))
    {
        return *Found;
    }
    sa::trafficlights::Model Model = sa::trafficlights::Model::None;
    if (Mode.Streamer)
    {
        if (const sa::IdeModel* Ide = Mode.Streamer->Streaming().Model(ModelId))
        {
            Model = sa::trafficlights::ModelFromName(Ide->name);
        }
    }
    Models.Add(ModelId, Model);
    return Model;
}

bool FSaTrafficLights::Process(ASaBootstrapGameMode& Mode, int32 ModelId, const sa::Matrix& Matrix,
    std::span<const sa::coronas::Light2dEffect> Lights, sa::coronas::CoronaSink& Coronas, uint32 IdBase,
    uint64 ShadowId, int32 ShadowTexture, std::vector<sa::StaticShadowStore>* Shadows)
{
    if (bDisabled)
    {
        return false;
    }
    const sa::trafficlights::Model Model = ModelOf(Mode, ModelId);
    if (Model == sa::trafficlights::Model::None)
    {
        return false;
    }
    // The model's 2dfx effects: the converter writes only the lights, in the model's order, so
    // the centre is divided by the lights alone (the traffic light models have no other effects).
    Effects.clear();
    for (const sa::coronas::Light2dEffect& L : Lights)
    {
        Effects.push_back({L.position, 0, L.red, L.green});
    }
    sa::trafficlights::LightEntity Entity;
    Entity.matrix = Matrix;
    // CEntity::m_bRenderDamaged: the port's map objects are not damaged.
    Entity.model = Model;
    PointLights.clear();
    const std::size_t ShadowsBefore = Shadows ? Shadows->size() : 0;
    sa::trafficlights::DisplayActualLight(Coronas, Entity, Effects, Inputs, IdBase, ShadowId, BrightLights, ShinyTexts,
        &PointLights, Shadows);
    if (Shadows)
    {
        for (std::size_t I = ShadowsBefore; I < Shadows->size(); ++I)
        {
            (*Shadows)[I].texture = ShadowTexture;
        }
    }
    // CPointLights::AddLight (0x49DF47): the light on the street, no entity.
    for (const sa::coronas::PointLightRequest& P : PointLights)
    {
        Mode.AddPointLight(P.type, P.position, {}, P.range, P.red, P.green, P.blue, P.fogType, true, -1);
    }
    ++Processed;
    return true;
}

void FSaTrafficLights::EndStep()
{
    Bright.vertices.clear();
    Bright.indices.clear();
    Shiny.vertices.clear();
    Shiny.indices.clear();
    const int32 Lamps = static_cast<int32>(BrightLights.lights.size());
    const int32 Signs = static_cast<int32>(ShinyTexts.texts.size());
    BrightLights.Render([] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); }, Bright);
    ShinyTexts.Render(Shiny);
    if (bLog && FPlatformTime::Seconds() - LastLog > 1.0)
    {
        LastLog = FPlatformTime::Seconds();
        UE_LOG(LogSaTrafficLights, Display, TEXT("Traffic lights: %d drawn, %d lit lamps, %d pedestrian signs; time %u ms, "
            "TrafficLightsBrightness %.2f."), Processed, Lamps, Signs, Inputs.timeInMs, Inputs.trafficLightsBrightness);
    }
    Processed = 0;
}
