// Ray-traced shadows of local lights, a "Modern" graphics option (docs/notes/ray-tracing.ru.md
// stage 3b, ADR 0197, core sa::localshadows in LocalLightShadows.h). Nothing of it is in the
// executable: CPointLights lights only peds, vehicles and objects, per vertex, and nothing casts
// a shadow from it. With -SaLocalShadows (the "localshadows" option's RT value) the step's
// CPointLights list becomes a bounded set of Unreal point and spot lights with hardware
// ray-traced shadows, drawn interpolated between the steps.
//
// Off by default: without -SaLocalShadows nothing here runs and no light is made. It needs the
// sun ("light" Sun or Sun RT: only the lit copies of the materials take a light) and a run that
// can trace rays; otherwise none and one log line.
//
// Switches (read through SaCommandLine(), so the graphics settings registry can give them):
//   -SaLocalShadows                   the option on (also -SaGfx=localshadows:rt)
//   -SaLocalShadowsMax=<0..16>        the most lights drawn (8)
//   -SaLocalShadowsRadius=<metres>    how near the camera a light's lit sphere must come (60, at
//                                     most 200)
//   -SaLocalShadowsHeadlightOffset=<metres>  how far ahead of the car's centre a headlight's
//                                     light sits (3; 0 is the executable's place, inside the car)
//   -SaLocalShadowsIntensity=<scale>  the lights' strength times this (1: a ped or vehicle gets
//                                     the light the executable's per-vertex lighting gives it)
//   -SaLocalShadowsUnitScale          ADR 0197's strength: BaseColor x colour at full strength (the
//                                     sun's normalisation; at night far fainter than the executable)
//   -SaLocalShadowsKeepVertexLights   the drawn lights also stay in the per-vertex lighting of peds
//                                     and vehicles (ADR 0197: both, double light)
//
// The strength (ADR 0198, measured with tools/local_light_calibration.ps1): the executable adds
// albedo x colour to an entity a light reaches, the lit copies' BaseColor is the executable's
// colour C x share and C is albedo x the entity's ambient at night, so the light's strength is
// pi / (share x ambient) (sa::localshadows::EntityMatchScale, the player's ambient of the step).
// The lights drawn leave the per-vertex list (sa::localshadows::WithoutDrawn): an entity takes a
// drawn light once, from the Unreal light with its shadow.
//   -SaLocalShadowsLog                the drawn lights once a second
#include "SaLocalShadows.h"

#include "SaBootstrapGameMode.h"
#include "SaRayTracing.h"
#include "SaScenarioSequence.h"
#include "SaSunLight.h"

#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RenderResource.h"

#include "LocalLightShadows.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaLocalShadows, Log, All);

namespace
{
// The lights' source radius: a lamp's bulb, so the ray-traced shadow has a short penumbra.
constexpr float kSourceRadiusCm = 5.f;

struct FLocalShadowState
{
    bool bRead = false;
    bool bAsked = false;
    bool bLog = false;
    bool bUnitScale = false;
    bool bKeepVertexLights = false;
    float IntensityScale = 1.f;
    float StepScale = 1.f;             // EntityMatchScale of the step (1 with -SaLocalShadowsUnitScale)
    sa::localshadows::Budget Budget;
    bool bChosen = false;
    sa::localshadows::Setup Setup;
    bool bRequested = false;

    // The step's selection and the previous one, for the drawn frame's interpolation.
    sa::localshadows::Selection Previous;
    sa::localshadows::Selection Current;
    bool bHasCurrent = false;

    TWeakObjectPtr<AActor> Actor;
    TArray<TWeakObjectPtr<UPointLightComponent>> Points;
    TArray<TWeakObjectPtr<USpotLightComponent>> Spots;
    TSet<FString> Logged;
    double NextLog = 0.0;
    int32 MaxDrawn = 0;
};

FLocalShadowState& State()
{
    // Never destroyed: its object pointers must not be released after the object system is gone.
    static FLocalShadowState& S = *new FLocalShadowState;
    return S;
}

void Once(const FString& Key, const FString& Text)
{
    FLocalShadowState& S = State();
    if (!S.Logged.Contains(Key))
    {
        S.Logged.Add(Key);
        UE_LOG(LogSaLocalShadows, Warning, TEXT("%s"), *Text);
    }
}

void ReadOptions()
{
    FLocalShadowState& S = State();
    if (S.bRead)
    {
        return;
    }
    S.bRead = true;
    S.bAsked = SaRunParam(TEXT("SaLocalShadows"));
    S.bLog = SaRunParam(TEXT("SaLocalShadowsLog"));
    S.bUnitScale = SaRunParam(TEXT("SaLocalShadowsUnitScale"));
    S.bKeepVertexLights = SaRunParam(TEXT("SaLocalShadowsKeepVertexLights"));
    int32 Max = sa::localshadows::kDefaultMaxLights;
    float Radius = sa::localshadows::kDefaultRadiusMetres;
    FParse::Value(SaCommandLine(), TEXT("SaLocalShadowsMax="), Max);
    FParse::Value(SaCommandLine(), TEXT("SaLocalShadowsRadius="), Radius);
    S.Budget = sa::localshadows::ClampBudget(Max, Radius);
    float Offset = sa::localshadows::kDefaultHeadlightOffsetMetres;
    FParse::Value(SaCommandLine(), TEXT("SaLocalShadowsHeadlightOffset="), Offset);
    S.Budget.headlightOffsetMetres = FMath::Clamp(Offset, 0.f, 10.f);
    FParse::Value(SaCommandLine(), TEXT("SaLocalShadowsIntensity="), S.IntensityScale);
    S.IntensityScale = FMath::Clamp(S.IntensityScale, 0.f, 16.f);
    if (S.bAsked)
    {
        UE_LOG(LogSaLocalShadows, Display, TEXT("Local shadows: ray-traced local lights asked for (at most %d within %.0f m, "
            "headlights %.1f m ahead, intensity x%.2f, %s, %s)."), S.Budget.maxLights, S.Budget.radiusMetres,
            S.Budget.headlightOffsetMetres, S.IntensityScale,
            S.bUnitScale ? TEXT("unit strength (ADR 0197)") : TEXT("strength matched to the executable's per-vertex light"),
            S.bKeepVertexLights ? TEXT("per-vertex light kept as well") : TEXT("drawn lights leave the per-vertex lighting"));
    }
}

// The choice, once the RHI is up.
const sa::localshadows::Setup& Chosen()
{
    ReadOptions();
    FLocalShadowState& S = State();
    if (S.bChosen || !S.bAsked || !GIsRHIInitialized)
    {
        return S.Setup;
    }
    sa::localshadows::Request Request;
    Request.asked = true;
    Request.sunOn = SaSunLight::IsOn();
    Request.rayTracingAvailable = Request.sunOn && SaRayTracing::Available() &&
        SaRayTracing::Request(SaRayTracing::EUser::LocalShadows, true);
    S.Setup = sa::localshadows::Choose(Request);
    S.bChosen = true;
    S.bRequested = S.Setup.mode == sa::localshadows::Mode::RayTraced;
    if (!S.bRequested)
    {
        SaRayTracing::Request(SaRayTracing::EUser::LocalShadows, false);
        Once(TEXT("fallback"), FString::Printf(TEXT("Local shadows: ray-traced local lights are off: %s."),
            UTF8_TO_TCHAR(sa::localshadows::FallbackText(S.Setup.fallback))));
    }
    else
    {
        UE_LOG(LogSaLocalShadows, Display, TEXT("Local shadows: CPointLights' lamps, headlights and fires as Unreal point and "
            "spot lights with ray-traced shadows (at most %d within %.0f m)."), S.Budget.maxLights, S.Budget.radiusMetres);
        Once(TEXT("not ported"), S.bKeepVertexLights
            ? TEXT("Local shadows: anti-lights (CPointLights type 2) and the fog-only lights have no Unreal light; the "
                   "executable's per-vertex point lighting of peds and cars stays and adds to the new lights.")
            : TEXT("Local shadows: anti-lights (CPointLights type 2) and the fog-only lights have no Unreal light; the lights "
                   "drawn leave the per-vertex point lighting of peds, vehicles and objects (ADR 0198)."));
    }
    return S.Setup;
}

void Configure(ULocalLightComponent& Light)
{
    Light.SetMobility(EComponentMobility::Movable);
    Light.SetIntensityUnits(ELightUnits::Unitless);
    Light.SetUseTemperature(false);
    Light.SetCastShadows(true);
    Light.SetCastRaytracedShadows(ECastRayTracedShadow::Enabled);
    Light.SetSpecularScale(0.f);            // as the sun: the lit materials' specular is the reflections'
    Light.SetIndirectLightingIntensity(0.f);
    Light.SetVolumetricScatteringIntensity(0.f);
    Light.SetAffectTranslucentLighting(false);
    Light.SetVisibility(false);
}

template <typename T>
T* PoolLight(TArray<TWeakObjectPtr<T>>& Pool, int32 Index, AActor& Actor)
{
    while (Pool.Num() <= Index)
    {
        T* Made = NewObject<T>(&Actor);
        Made->SetupAttachment(Actor.GetRootComponent());
        Configure(*Made);
        if (UPointLightComponent* Point = Cast<UPointLightComponent>(Made))
        {
            Point->SetUseInverseSquaredFalloff(false);
            Point->SetLightFalloffExponent(sa::localshadows::kFalloffExponent);
            Point->SetSourceRadius(kSourceRadiusCm);
        }
        if (USpotLightComponent* Spot = Cast<USpotLightComponent>(Made))
        {
            Spot->SetInnerConeAngle(sa::localshadows::kSpotInnerDegrees);
            Spot->SetOuterConeAngle(sa::localshadows::kSpotOuterDegrees);
        }
        Made->RegisterComponent();
        Pool.Emplace(Made);
    }
    return Pool[Index].Get();
}

FVector ToUnreal(const sa::Vector3& V)
{
    // GTA metres (x, y, z) to Unreal centimetres (x, -y, z).
    return FVector(V.x * 100.0, -V.y * 100.0, V.z * 100.0);
}

sa::Vector3 Lerp(const sa::Vector3& A, const sa::Vector3& B, float T)
{
    return {A.x + (B.x - A.x) * T, A.y + (B.y - A.y) * T, A.z + (B.z - A.z) * T};
}
}

void ASaBootstrapGameMode::StepLocalLights()
{
    ReadOptions();
    FLocalShadowState& S = State();
    if (!S.bAsked || Chosen().mode != sa::localshadows::Mode::RayTraced)
    {
        return;
    }
    // The list is complete after StepCoronas and RelightWithPointLights (the same lights the
    // executable's entities drawn after them see).
    S.Previous = S.bHasCurrent ? S.Current : sa::localshadows::Selection{};
    S.Current = sa::localshadows::Select(PointLightList, GtaCamera(nullptr), S.Budget);
    S.bHasCurrent = true;
    const bool bDrawn = SaSunLight::IsOn();
    // ADR 0198: a drawn light lights the entities once, as the Unreal light (RelightWithPointLights
    // and the entities lit after it read EntityPointLights()).
    if (bDrawn && !S.bKeepVertexLights)
    {
        EntityPointLightList = sa::localshadows::WithoutDrawn(PointLightList, S.Current);
        bEntityPointLightsFiltered = true;
    }
    // The player's ambient of the last lighting (the other peds share it, SaBootstrapPointLights.cpp).
    S.StepScale = S.bUnitScale ? 1.f : sa::localshadows::EntityMatchScale(PedLights.ambientRed, PedLights.ambientGreen,
        PedLights.ambientBlue, SaSunLight::LitShare());
}

void ASaBootstrapGameMode::DrawLocalLights(float Alpha)
{
    ReadOptions();
    FLocalShadowState& S = State();
    UWorld* World = GetWorld();
    if (!S.bAsked || !World || Chosen().mode != sa::localshadows::Mode::RayTraced)
    {
        return; // the option off: no light is made, nothing is touched
    }
    // The sun switched off by hand: no lit material takes the lights; they go dark with it.
    const bool bOn = SaSunLight::IsOn() && S.bHasCurrent;
    if (bOn != S.bRequested)
    {
        S.bRequested = bOn;
        SaRayTracing::Request(SaRayTracing::EUser::LocalShadows, bOn);
    }

    AActor* Actor = S.Actor.Get();
    if (!Actor && bOn)
    {
        Actor = World->SpawnActor<AActor>();
        if (!Actor)
        {
            Once(TEXT("spawn"), TEXT("Local shadows: the lights' actor could not be spawned."));
            return;
        }
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        S.Actor = Actor;
    }
    int32 UsedPoints = 0;
    int32 UsedSpots = 0;
    if (bOn && Actor)
    {
        const float T = FMath::Clamp(Alpha, 0.f, 1.f);
        for (int32 Index = 0; Index < S.Current.count; ++Index)
        {
            const sa::localshadows::LocalLight& Light = S.Current.lights[static_cast<size_t>(Index)];
            // Drawn between the steps like the cars: from the light it continues to this step's.
            sa::Vector3 Position = Light.position;
            sa::Vector3 Direction = Light.direction;
            const int32 From = sa::localshadows::Match(S.Previous, Light);
            if (From >= 0)
            {
                const sa::localshadows::LocalLight& Before = S.Previous.lights[static_cast<size_t>(From)];
                Position = Lerp(Before.position, Light.position, T);
                Direction = Lerp(Before.direction, Light.direction, T);
            }
            ULocalLightComponent* Component = nullptr;
            if (Light.spot)
            {
                USpotLightComponent* Spot = PoolLight(S.Spots, UsedSpots++, *Actor);
                if (Spot)
                {
                    const FVector Axis = FVector(Direction.x, -Direction.y, Direction.z).GetSafeNormal();
                    Spot->SetWorldLocationAndRotation(ToUnreal(Position), Axis.Rotation());
                }
                Component = Spot;
            }
            else
            {
                UPointLightComponent* Point = PoolLight(S.Points, UsedPoints++, *Actor);
                if (Point)
                {
                    Point->SetWorldLocation(ToUnreal(Position));
                }
                Component = Point;
            }
            if (!Component)
            {
                continue;
            }
            // A changed radius recreates the light's render state; the colour and intensity only
            // update it. Each is set only when it changes.
            if (Component->AttenuationRadius != Light.radiusMetres * 100.f)
            {
                Component->SetAttenuationRadius(Light.radiusMetres * 100.f);
            }
            Component->SetLightColor(FLinearColor(Light.red, Light.green, Light.blue), false);
            // Lambert in Unreal is BaseColor / pi times the illuminance (unitless, no inverse-square
            // falloff: the intensity itself): pi gives BaseColor x colour, as the sun's; the step's
            // scale makes it the executable's albedo x colour on an entity (ADR 0198).
            const float Intensity = UE_PI * sa::localshadows::kIntensity * S.IntensityScale * S.StepScale;
            if (Component->Intensity != Intensity)
            {
                Component->SetIntensity(Intensity);
            }
            if (!Component->IsVisible())
            {
                Component->SetVisibility(true);
            }
        }
    }
    // The rest of the pool is dark.
    for (int32 Index = UsedPoints; Index < S.Points.Num(); ++Index)
    {
        if (UPointLightComponent* Point = S.Points[Index].Get(); Point && Point->IsVisible())
        {
            Point->SetVisibility(false);
        }
    }
    for (int32 Index = UsedSpots; Index < S.Spots.Num(); ++Index)
    {
        if (USpotLightComponent* Spot = S.Spots[Index].Get(); Spot && Spot->IsVisible())
        {
            Spot->SetVisibility(false);
        }
    }
    S.MaxDrawn = FMath::Max(S.MaxDrawn, UsedPoints + UsedSpots);

    const double Now = FPlatformTime::Seconds();
    if (Now >= S.NextLog)
    {
        S.NextLog = Now + (S.bLog ? 1.0 : 5.0);
        UE_LOG(LogSaLocalShadows, Display, TEXT("Local shadows: %s; %d point and %d spot lights drawn of %d candidates "
            "(%d beyond %.0f m), at most %d so far; strength x%.2f (ambient %.3f %.3f %.3f, share %.2f)."),
            bOn ? TEXT("on") : TEXT("off (no sun)"), UsedPoints, UsedSpots, S.Current.candidates, S.Current.outOfRadius,
            S.Budget.radiusMetres, S.MaxDrawn, S.IntensityScale * S.StepScale, PedLights.ambientRed, PedLights.ambientGreen,
            PedLights.ambientBlue, SaSunLight::LitShare());
        if (S.bLog)
        {
            for (int32 Index = 0; Index < S.Current.count; ++Index)
            {
                const sa::localshadows::LocalLight& Light = S.Current.lights[static_cast<size_t>(Index)];
                UE_LOG(LogSaLocalShadows, Display, TEXT("  %s at %.1f %.1f %.1f, range %.1f m, colour %.2f %.2f %.2f, owner %d"),
                    Light.spot ? TEXT("spot") : TEXT("point"), Light.position.x, Light.position.y, Light.position.z,
                    Light.radiusMetres, Light.red, Light.green, Light.blue, Light.affected);
            }
        }
    }
}

namespace SaLocalShadows
{
// The world ends: the lights' actor goes with it; the options and once-logged lines stay.
void Reset()
{
    FLocalShadowState& S = State();
    if (AActor* Actor = S.Actor.Get())
    {
        Actor->Destroy();
    }
    S.Actor.Reset();
    S.Points.Reset();
    S.Spots.Reset();
    S.Previous = sa::localshadows::Selection{};
    S.Current = sa::localshadows::Selection{};
    S.bHasCurrent = false;
}
}
