// CPointLights in the game (docs/notes/point-lights.ru.md): the step's list of point lights and
// the extra directional lights it gives the peds and vehicles drawn after it.
//
// The executable empties the list in Game::Idle (0x53E977) once a frame; CGame::Process adds the
// fires' and explosions' lights, the PreRender of the drawn entities adds the 2dfx lamps'
// (CEntity::ProcessLightsForEntity) and the vehicles' (CVehicle::DoVehicleLights), and every ped,
// vehicle and object drawn after that calls CPointLights::GenerateLightsAffectingObject in its
// SetupLighting (CRenderer::SetupLightingForEntity 0x553E40). The port's step does the same: the
// list is emptied at the step's start, the lamps and vehicle lights come in StepCoronas, and
// RelightWithPointLights lights CJ, the vehicles lit during the step and the other peds again
// with the complete list.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaVehicle.h"

#include "Components/PoseableMeshComponent.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/UObjectIterator.h"

#include "EntityLighting.h"
#include "PointLights.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPointLights, Log, All);

namespace {

// -SaNoPointLights: the lists are still made, nothing is lit by them (a check against the
// executable's look without CPointLights; a deviation, off by default).
bool PointLightsOff()
{
    const bool bOff = SaRunParam(TEXT("SaNoPointLights"));
    return bOff;
}

bool PointLightLog()
{
    const bool bLog = SaRunParam(TEXT("SaPointLightLog"));
    return bLog;
}

constexpr std::int32_t kPlayerPedEntity = -3; // the player's CPed (no point light belongs to a ped)
constexpr std::int32_t kOtherPedEntity = -4;

}

void ASaBootstrapGameMode::BeginPointLights()
{
    // Game::Idle: CPointLights::NumLights = 0.
    PointLightList.count = 0;
    bEntityPointLightsFiltered = false;
    PointLitVehicles.Reset();
    bPointLightsConsumed = false;
}

void ASaBootstrapGameMode::AddPointLight(std::uint8_t Type, const sa::Vector3& Position, const sa::Vector3& Direction,
    float Range, float Red, float Green, float Blue, std::uint8_t FogType, bool bGenerateExtraShadows, std::int32_t Affected)
{
    // TheCamera's position when the light is added: the drawn camera of the port.
    sa::pointlights::AddLight(PointLightList, Type, Position, Direction, Range, Red, Green, Blue, FogType,
        bGenerateExtraShadows, Affected, GtaCamera(nullptr));
    static TSaPerRun<bool> bLoggedFog;
    if (!bLoggedFog && (Type == sa::pointlights::kOnlyFogEffect || Type == sa::pointlights::kOnlyFogEffectAlways || FogType != 0))
    {
        bLoggedFog = true;
        UE_LOG(LogSaPointLights, Display, TEXT("Point lights: CPointLights::RenderFogEffect (the haze of lamps and slow "
            "headlights, fog types 1 and 2) is not ported; the lights still take their places in the list."));
    }
    static TSaPerRun<bool> bLoggedShadows;
    if (!bLoggedShadows && bGenerateExtraShadows)
    {
        bLoggedShadows = true;
        UE_LOG(LogSaPointLights, Display, TEXT("Point lights: m_bGenerateShadows (CShadows::RenderExtraPlayerShadows, the "
            "player's shadows away from lamps) is not ported."));
    }
}

float ASaBootstrapGameMode::PointLightsAffecting(const sa::Vector3& Position, std::int32_t Entity, float* DynamicLighting,
    sa::EntityLights& Out)
{
    sa::pointlights::RemoveExtraDirectionalLights(Out.extra);
    Out.extraAtD3dIndex1 = -1;
    if (PointLightsOff())
    {
        return 1.0f;
    }
    // Deviation by default (the user's decision, bug 126; -SaExeDirectionalLight is the executable):
    // SilentPatch's six extra lights with effects quality medium or above (the port's is high, 2)
    // and g_GameLight at Direct3D index 8, so no extra light is lost on vehicles.
    const bool bSilentPatch = !FParse::Param(SaCommandLine(), TEXT("SaExeDirectionalLight"));
    constexpr std::int32_t kFxQuality = 2; // as CarEnvMap's host assumes (docs/notes/car-envmap.ru.md)
    // With -SaLocalShadows the lights drawn as Unreal lights are left out (ADR 0198, EntityPointLights).
    const float Multiplier = sa::pointlights::GenerateLightsAffectingObject(EntityPointLights(), Position, DynamicLighting, Entity,
        Out.extra, sa::pointlights::ExtraDirectionalSlots(CurrArea != 0, bSilentPatch, kFxQuality));
    // The D3D9 lighting callback's global-lights pass when the entity is drawn: the indices
    // RenderWare keeps for good, in the order the port lights its entities.
    sa::pointlights::AssignD3dLightIndices(PointLightD3dIndices, Out.extra);
    Out.extraAtD3dIndex1 = bSilentPatch ? -1 : sa::pointlights::ExtraLightAtD3dIndex1(PointLightD3dIndices);
    return Multiplier;
}

void ASaBootstrapGameMode::RelightWithPointLights()
{
    bPointLightsConsumed = true;
    if (!TimeCycleLoaded)
    {
        return;
    }
    const sa::FrameLights Frame = sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), GameWeather.State().lightningFlash);
    // CPed::SetupLighting for CJ (UpdateWorldParameters did it with the list as the step's start
    // left it).
    {
        sa::EntityLights Extra;
        float Dynamic = 0.0f;
        const float Multiplier = PointLightsAffecting(PedPhysics.matrix.position, kPlayerPedEntity, &Dynamic, Extra);
        sa::EntityLights Ped = sa::SetLightColoursForPedsCarsAndObjects(TimeCycle, Frame,
            sa::EntityLightingMultiplier(TimeCycle, PedPhysics.contactSurfaceBrightness, Multiplier));
        Ped.extra = Extra.extra;
        Ped.extraAtD3dIndex1 = Extra.extraAtD3dIndex1;
        PedLights = Ped;
    }
    // CVehicle::SetupLighting for each vehicle the step lit.
    TArray<TWeakObjectPtr<ASaVehicle>> Lit = MoveTemp(PointLitVehicles);
    PointLitVehicles.Reset();
    for (const TWeakObjectPtr<ASaVehicle>& Car : Lit)
    {
        if (ASaVehicle* Actor = Car.Get())
        {
            LightVehicle(*Actor, Frame);
        }
    }
    LightPedComponentsWithPointLights();
    if (PointLightLog())
    {
        static TSaPerRun<double> LastLog;
        if (FPlatformTime::Seconds() - LastLog > 1.0)
        {
            LastLog = FPlatformTime::Seconds();
            int32 Types[5] = {};
            for (int32 I = 0; I < PointLightList.count; ++I)
            {
                ++Types[FMath::Min<int32>(PointLightList.lights[static_cast<std::size_t>(I)].type, 4)];
            }
            FString CjExtra;
            for (const sa::pointlights::ExtraDirectionalLight& L : PedLights.extra.lights)
            {
                if (L.on)
                {
                    CjExtra += FString::Printf(TEXT(" (%.3f %.3f %.3f at %.2f %.2f %.2f)"), L.red, L.green, L.blue, L.at.x, L.at.y, L.at.z);
                }
            }
            FString CarExtra;
            if (Vehicle)
            {
                for (const sa::pointlights::ExtraDirectionalLight& L : Vehicle->CurrentLights().extra.lights)
                {
                    if (L.on)
                    {
                        CarExtra += FString::Printf(TEXT(" (%.3f %.3f %.3f at %.2f %.2f %.2f)"), L.red, L.green, L.blue, L.at.x, L.at.y, L.at.z);
                    }
                }
            }
            UE_LOG(LogSaPointLights, Display, TEXT("Point lights: %d (point %d, directional %d, anti %d, fog %d); %d vehicles lit; "
                "D3D index 1 is extra slot %d; CJ extra %d:%s; test car extra %d:%s"), PointLightList.count, Types[0], Types[1],
                Types[2], Types[3] + Types[4], Lit.Num(), sa::pointlights::ExtraLightAtD3dIndex1(PointLightD3dIndices),
                PedLights.extra.count, *CjExtra, Vehicle ? Vehicle->CurrentLights().extra.count : -1, *CarExtra);
            // As FrameCapture's car scene lists the original's (docs/notes/frame-capture.ru.md).
            for (int32 I = 0; I < PointLightList.count; ++I)
            {
                const sa::pointlights::PointLight& L = PointLightList.lights[static_cast<std::size_t>(I)];
                UE_LOG(LogSaPointLights, Display, TEXT("    point light %d: type %d at %.1f %.1f %.1f dir %.2f %.2f %.2f radius %.1f "
                    "colour %.2f %.2f %.2f"), I, L.type, L.position.x, L.position.y, L.position.z, L.direction.x, L.direction.y,
                    L.direction.z, L.range, L.red, L.green, L.blue);
            }
        }
    }
}

void ASaBootstrapGameMode::LightPedComponentsWithPointLights()
{
    // The other peds draw with M_GtaPed (per pixel, the ambient and directional light of the
    // world parameters): their extra directional lights go in the component's custom primitive
    // data, 6 floats a light (colour, then the at vector in Unreal axes), 36 in all
    // (tools/ue_ped_import.py). Their own anti-light multiplier and contact surface brightness
    // are not applied: they share CJ's ambient and directional light (as before).
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaPointLights, Display, TEXT("Point lights: the other peds take their extra directional lights from the "
            "list; their anti-light multiplier (and their own CPed lighting) is not applied: they share CJ's ambient light."));
    }
    UWorld* World = GetWorld();
    for (TObjectIterator<UPoseableMeshComponent> It; It; ++It)
    {
        UPoseableMeshComponent* Mesh = *It;
        if (!Mesh || Mesh->GetWorld() != World || !Mesh->IsRegistered() || !Mesh->IsVisible())
        {
            continue;
        }
        const FVector At = Mesh->GetComponentLocation();
        const sa::Vector3 Position{static_cast<float>(At.X / 100.0) + GtaOrigin.x, static_cast<float>(-At.Y / 100.0) + GtaOrigin.y,
            static_cast<float>(At.Z / 100.0) + GtaOrigin.z};
        sa::EntityLights Extra;
        PointLightsAffecting(Position, kOtherPedEntity, nullptr, Extra);
        float Data[36] = {};
        for (int32 Slot = 0; Slot < sa::pointlights::kMaxExtraDirectionals; ++Slot)
        {
            const sa::pointlights::ExtraDirectionalLight& L = Extra.extra.lights[static_cast<std::size_t>(Slot)];
            if (!L.on)
            {
                continue;
            }
            float* D = Data + 6 * Slot;
            D[0] = L.red;
            D[1] = L.green;
            D[2] = L.blue;
            D[3] = L.at.x;
            D[4] = -L.at.y;
            D[5] = L.at.z;
        }
        const TArray<float>& Current = Mesh->GetCustomPrimitiveData().Data;
        bool bSame = Current.Num() >= 36;
        for (int32 I = 0; bSame && I < 36; ++I)
        {
            bSame = Current[I] == Data[I];
        }
        if (bSame)
        {
            continue;
        }
        for (int32 I = 0; I < 36; I += 4)
        {
            Mesh->SetCustomPrimitiveDataVector4(I, FVector4(Data[I], Data[I + 1], Data[I + 2], Data[I + 3]));
        }
    }
}
