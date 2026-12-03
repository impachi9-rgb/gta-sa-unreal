// Ray-traced reflections (SaReflections.h, docs/notes/ray-tracing.ru.md stages 2 and 3b, ADR 0184
// and 0197). The core (sa::reflections) chooses the mode and maps the executable's values to
// Specular and Roughness; this file switches Lumen's standalone reflections (and its front-layer
// translucency reflections for the car glass and the water) and feeds the lit copies of the
// materials.
#include "SaReflections.h"

#include "SaBootstrapGameMode.h"
#include "SaGlobalIllumination.h"
#include "SaRayTracing.h"
#include "SaScenarioSequence.h"
#include "SaSunLight.h"

#include "Engine/Texture.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/CommandLine.h"
#include "RenderResource.h"
#include "UObject/StrongObjectPtr.h"

#include "Reflections.h"

#include <string>

DEFINE_LOG_CATEGORY_STATIC(LogSaReflections, Log, All);

namespace
{
const TCHAR* const kCollectionPath = TEXT("/Game/SaMaterials/MPC_GtaSun.MPC_GtaSun");
const FName kOnParameter(TEXT("Reflections"));
const FName kWetParameter(TEXT("WetRoadSurface"));
const FName kRoadParameter(TEXT("ReflectRoad"));
const FName kCarParameter(TEXT("ReflectionSurface"));
const FName kTextureParameter(TEXT("BaseColorTexture"));
// Stage 3b (ADR 0197, tools/ue_rt_translucent_materials.py): the lit translucent copies of the
// blended car material and the water surface. Their names end in _Lit, so the car copy takes
// ReflectionSurface from SetCarMaterial like the opaque ones; the water copy takes it from
// SetWaterMaterial.
const TCHAR* const kGlassPath = TEXT("/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Lit.M_GtaCarVertex_Alpha_Lit");
// ADR 0198: the premultiplied copy (BLEND_AlphaComposite) the glass takes by default, so its
// reflection keeps its full Fresnel weight; -SaReflectionsGlassExe takes kGlassPath (ADR 0197).
const TCHAR* const kGlassFresnelPath =
    TEXT("/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Fresnel_Lit.M_GtaCarVertex_Alpha_Fresnel_Lit");
const TCHAR* const kGlassFresnelName = TEXT("M_GtaCarVertex_Alpha_Fresnel_Lit");
// ADR 0200: the premultiplied copy that composes its front-layer reflection in linear light (the
// default); -SaReflectionsGlassDisplay takes kGlassFresnelPath (ADR 0198).
const TCHAR* const kGlassLinearPath =
    TEXT("/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Linear_Lit.M_GtaCarVertex_Alpha_Linear_Lit");
const TCHAR* const kGlassLinearName = TEXT("M_GtaCarVertex_Alpha_Linear_Lit");
const TCHAR* const kWaterPath = TEXT("/Game/SaMaterials/Water/M_GtaWater_Lit.M_GtaWater_Lit");
// Lumen traces dedicated reflection rays only below this roughness (the post process default; the
// console variable's -1 means "use it"). Set while the reflections run, so the core's clamp
// (sa::reflections::kMaxTracedRoughness) and the engine agree whatever a volume says.
constexpr float kMaxRoughnessToTrace = 0.4f;
// Lumen's rays end at the post process's Max Trace Distance (200 m, FPostProcessSettings::
// LumenMaxTraceDistance; Lumen::GetMaxTraceDistance scales it by r.Lumen.TraceDistanceScale). The
// sky is a sphere 2 km in radius around the camera (FollowSky, tools/ue_world_scene.py): a ray
// that met nothing within 200 m ended there with nothing (no sky light), so a wet road reflected
// buildings and cars but never the sky over them (bug 341). While the reflections run the rays
// reach past the sphere; without Lumen GI the scale changes nothing else.
constexpr float kProjectMaxTraceDistance = 20000.f;  // cm, the engine's default (no volume overrides it)
constexpr float kSkyTraceDistance = 210000.f;        // cm: the 2 km sky sphere and a margin

struct FReflectionState
{
    bool bRead = false;
    bool bAsked = false;
    bool bRoads = true;
    bool bCars = true;
    bool bGlass = true;
    bool bWater = true;
    sa::reflections::GlassStrength GlassStrength = sa::reflections::GlassStrength::Physical;
    // With GlassStrength Physical: the linear copy (ADR 0200), or the display one by
    // -SaReflectionsGlassDisplay (ADR 0198).
    bool bGlassLinear = true;
    float WetOverride = -1.f;
    bool bChosen = false;
    sa::reflections::Setup Setup;
    // The console variables as this file last set them (false: the project's values).
    bool bApplied = false;

    TStrongObjectPtr<UMaterialParameterCollection> Collection;
    bool bCollectionMissing = false;
    bool bHasOnParameter = false;
    bool bHasWetParameter = false;
    float AppliedOn = -1.f;
    FLinearColor AppliedWet{-1.f, -1.f, -1.f, -1.f};

    // The lit translucent parents (stage 3b), looked up once per run: a synchronous load of a
    // package that is not cooked flushes the streaming in flight.
    TStrongObjectPtr<UMaterialInterface> GlassParent;
    TStrongObjectPtr<UMaterialInterface> WaterParent;
    bool bGlassLooked = false;
    bool bWaterLooked = false;
    int32 GlassMaterials = 0;
    bool bWaterReflects = false;

    int32 RoadCopies = 0;
    int32 CarMaterials = 0;
    // The car material instances given a reflection that still exist: they belong to their car
    // (ASaVehicle::Materials) and go with it; the log shows both counts (bug 341: the cumulative
    // count grows with every spawned car and is no leak).
    TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> LiveCarMaterials;
    TSet<FString> Logged;
    double NextLog = 0.0;
};

FReflectionState& State()
{
    // Never destroyed: its object pointers must not be released after the object system is gone
    // (Reset empties them with the world).
    static FReflectionState& S = *new FReflectionState;
    return S;
}

void Once(const FString& Key, const FString& Text)
{
    FReflectionState& S = State();
    if (!S.Logged.Contains(Key))
    {
        S.Logged.Add(Key);
        UE_LOG(LogSaReflections, Warning, TEXT("%s"), *Text);
    }
}

void ReadOptions()
{
    FReflectionState& S = State();
    if (S.bRead)
    {
        return;
    }
    S.bRead = true;
    S.bAsked = SaRunParam(TEXT("SaReflections"));
    S.bRoads = !SaRunParam(TEXT("SaReflectionsNoRoads"));
    S.bCars = !SaRunParam(TEXT("SaReflectionsNoCars"));
    S.bGlass = S.bCars && !SaRunParam(TEXT("SaReflectionsNoGlass"));
    S.bWater = !SaRunParam(TEXT("SaReflectionsNoWater"));
    S.GlassStrength = SaRunParam(TEXT("SaReflectionsGlassExe")) ? sa::reflections::GlassStrength::Executable
                                                                  : sa::reflections::GlassStrength::Physical;
    S.bGlassLinear = !SaRunParam(TEXT("SaReflectionsGlassDisplay"));
    if (FParse::Value(SaCommandLine(), TEXT("SaReflectionsWet="), S.WetOverride))
    {
        S.WetOverride = FMath::Clamp(S.WetOverride, 0.f, 1.f);
    }
    if (S.bAsked)
    {
        UE_LOG(LogSaReflections, Display, TEXT("Reflections: ray-traced reflections asked for (roads %s, cars %s, car glass %s, "
            "water %s%s)."), S.bRoads ? TEXT("on") : TEXT("off"), S.bCars ? TEXT("on") : TEXT("off"),
            !S.bGlass ? TEXT("off")
                      : S.GlassStrength != sa::reflections::GlassStrength::Physical
                            ? TEXT("on, the executable's env map strength by -SaReflectionsGlassExe")
                            : S.bGlassLinear ? TEXT("on, glass's Fresnel composed in linear light")
                                             : TEXT("on, glass's Fresnel in display values by -SaReflectionsGlassDisplay"),
            S.bWater ? TEXT("on") : TEXT("off"),
            S.WetOverride >= 0.f ? *FString::Printf(TEXT(", roads wet %.2f by -SaReflectionsWet"), S.WetOverride) : TEXT(""));
    }
}

// The choice, once the RHI is up (before it, nothing is cached and the answer is "off").
const sa::reflections::Setup& Chosen()
{
    ReadOptions();
    FReflectionState& S = State();
    if (S.bChosen || !S.bAsked || !GIsRHIInitialized)
    {
        return S.Setup;
    }
    sa::reflections::Request Request;
    Request.asked = true;
    Request.sunOn = SaSunLight::IsOn();
    // Ray tracing is asked for before the choice: a run whose r.RayTracing.Enable is held at 0
    // above the game's level cannot trace, and says so here.
    Request.rayTracingAvailable = Request.sunOn && SaRayTracing::Available() &&
        SaRayTracing::Request(SaRayTracing::EUser::Reflections, true);
    S.Setup = sa::reflections::Choose(Request);
    S.bChosen = true;
    if (S.Setup.mode != sa::reflections::Mode::RayTraced)
    {
        SaRayTracing::Request(SaRayTracing::EUser::Reflections, false);
        Once(TEXT("fallback"), FString::Printf(TEXT("Reflections: ray-traced reflections are off: %s."),
            UTF8_TO_TCHAR(sa::reflections::FallbackText(S.Setup.fallback))));
    }
    else
    {
        // With the "gi" option Lumen GI runs too and its host keeps the hit lighting (ADR 0196).
        UE_LOG(LogSaReflections, Display, TEXT("Reflections: Lumen hardware ray-traced reflections, hit lighting%s%s."),
            SaGlobalIllumination::IsAsked() ? TEXT(" (Lumen GI as the gi option chooses)") : TEXT(", no Lumen GI"),
            (S.bGlass || S.bWater) ? TEXT("; front-layer translucency reflections on the car glass and the water") : TEXT(""));
        // Not ported: said once for a run that has them.
        Once(TEXT("alpha world"), TEXT("Reflections: the blended world materials (M_GtaWorld_Alpha: shop windows, fences) "
            "keep the executable's look; not ported."));
    }
    return S.Setup;
}

void SetVariable(const TCHAR* Name, float Value)
{
    if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
    {
        Variable->Set(Value, ECVF_SetByGameOverride);
    }
    else
    {
        Once(FString(TEXT("variable ")) + Name, FString::Printf(TEXT("Reflections: %s does not exist in this engine."), Name));
    }
}

// r.ReflectionMethod 1 (Lumen) without r.DynamicGlobalIlluminationMethod: Lumen's standalone
// reflections, which need hardware ray tracing with hit lighting (ShouldRenderLumenReflections,
// LumenReflections.cpp). Back to the project's 0 when they stop.
void ApplyVariables(bool bOn)
{
    FReflectionState& S = State();
    if (S.bApplied == bOn)
    {
        return;
    }
    S.bApplied = bOn;
    SetVariable(TEXT("r.ReflectionMethod"), bOn ? 1.f : 0.f);
    SetVariable(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace"), bOn ? kMaxRoughnessToTrace : -1.f);
    SetVariable(TEXT("r.Lumen.TraceDistanceScale"), bOn ? kSkyTraceDistance / kProjectMaxTraceDistance : 1.f);
    // Stage 3b: Lumen's reflections on the frontmost translucent layer (FrontLayerTranslucency.cpp,
    // Lumen::UseFrontLayerTranslucencyReflections); the layer is the lit translucent copies
    // (Surface ForwardShading, bAllowFrontLayerTranslucency), nothing else of the port writes it.
    // Without it a translucent surface takes only Lumen's glossy radiance cache.
    if (S.bGlass || S.bWater)
    {
        SetVariable(TEXT("r.Lumen.TranslucencyReflections.FrontLayer.Enable"), bOn ? 1.f : 0.f);
    }
    SaRayTracing::Request(SaRayTracing::EUser::Reflections, bOn);
    UE_LOG(LogSaReflections, Display, TEXT("Reflections: %s (r.ReflectionMethod %d)."), bOn ? TEXT("on") : TEXT("off"), bOn ? 1 : 0);
}

UMaterialParameterCollection* Collection()
{
    FReflectionState& S = State();
    if (!S.Collection && !S.bCollectionMissing)
    {
        S.Collection.Reset(LoadObject<UMaterialParameterCollection>(nullptr, kCollectionPath, nullptr, LOAD_NoWarn | LOAD_Quiet));
        S.bCollectionMissing = !S.Collection;
        if (UMaterialParameterCollection* Found = S.Collection.Get())
        {
            S.bHasOnParameter = Found->GetScalarParameterByName(kOnParameter) != nullptr;
            S.bHasWetParameter = Found->GetVectorParameterByName(kWetParameter) != nullptr;
        }
        if (S.bCollectionMissing || !S.bHasOnParameter || !S.bHasWetParameter)
        {
            Once(TEXT("collection"), FString::Printf(TEXT("Reflections: %s %s (tools/ue_lit_materials.py makes them): the lit "
                "materials keep Specular 0 and the cars their env map, so nothing reflects."), kCollectionPath,
                S.bCollectionMissing ? TEXT("is not cooked") : TEXT("has no Reflections or WetRoadSurface parameter")));
        }
    }
    return S.Collection.Get();
}

// A lit translucent parent of stage 3b, or null (logged once) when the content has none.
UMaterialInterface* TranslucentParent(TStrongObjectPtr<UMaterialInterface>& Cache, bool& bLooked, const TCHAR* Path,
    const TCHAR* What, EBlendMode Blend = BLEND_Translucent)
{
    if (!bLooked)
    {
        bLooked = true;
        Cache.Reset(LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
        if (!Cache)
        {
            Once(Path, FString::Printf(TEXT("Reflections: %s is not cooked (tools/ue_rt_translucent_materials.py); %s keeps "
                "the executable's look."), Path, What));
        }
        else if (Cache->GetBlendMode() != Blend || !Cache->IsTranslucencyWritingFrontLayerTransparency())
        {
            Once(FString(Path) + TEXT(" layer"), FString::Printf(TEXT("Reflections: %s does not write the front translucent "
                "layer (Surface ForwardShading and front-layer translucency); %s keeps the executable's look."), Path, What));
            Cache.Reset();
        }
    }
    return Cache.Get();
}

bool IsLitBase(const UMaterial* Base, const TCHAR* Prefix)
{
    if (!Base)
    {
        return false;
    }
    const FString Name = Base->GetName();
    return Name.StartsWith(Prefix) && (Name.EndsWith(TEXT("_Lit")) || Name.EndsWith(TEXT("_Lit_TwoSided")));
}
}

namespace SaReflections
{
bool IsAsked()
{
    ReadOptions();
    return State().bAsked;
}

bool IsOn()
{
    return Chosen().mode == sa::reflections::Mode::RayTraced && SaSunLight::IsOn();
}

void PrepareLitCopy(UMaterialInstanceDynamic& Copy, UMaterialInterface& Source, const UMaterial& Base)
{
    ReadOptions();
    FReflectionState& S = State();
    if (!S.bRoads || Chosen().mode != sa::reflections::Mode::RayTraced || !Base.GetName().StartsWith(TEXT("M_GtaWorld")))
    {
        return;
    }
    UTexture* Texture = nullptr;
    if (!Source.GetTextureParameterValue(FMaterialParameterInfo(kTextureParameter), Texture) || !Texture)
    {
        return;
    }
    const std::string Name = TCHAR_TO_UTF8(*Texture->GetName());
    if (sa::reflections::IsRoadTextureName(Name))
    {
        Copy.SetScalarParameterValue(kRoadParameter, 1.f);
        ++S.RoadCopies;
    }
}

UMaterialInterface* GlassParent(UMaterialInterface* Blended)
{
    ReadOptions();
    FReflectionState& S = State();
    if (!Blended || !S.bGlass || Chosen().mode != sa::reflections::Mode::RayTraced || Blended->GetName() != TEXT("M_GtaCarVertex_Alpha"))
    {
        return Blended;
    }
    UMaterialInterface* Lit = nullptr;
    if (S.GlassStrength == sa::reflections::GlassStrength::Physical && S.bGlassLinear)
    {
        // The linear copy; without it the display one (ADR 0198), then the straight one.
        Lit = TranslucentParent(S.GlassParent, S.bGlassLooked, kGlassLinearPath,
            TEXT("car glass falls back to the display-value composition (-SaReflectionsGlassDisplay) or"),
            BLEND_AlphaComposite);
        if (!Lit)
        {
            S.bGlassLooked = false;
            S.bGlassLinear = false;
        }
    }
    if (!Lit && S.GlassStrength == sa::reflections::GlassStrength::Physical)
    {
        // The premultiplied copy; without it the straight one, at the executable's strength (the
        // strength follows the copy taken: SetCarMaterial reads it from the parent's name).
        Lit = TranslucentParent(S.GlassParent, S.bGlassLooked, kGlassFresnelPath,
            TEXT("car glass falls back to the executable's env map strength (-SaReflectionsGlassExe) or"),
            BLEND_AlphaComposite);
        if (!Lit)
        {
            S.bGlassLooked = false;
            S.GlassStrength = sa::reflections::GlassStrength::Executable;
        }
    }
    if (!Lit)
    {
        Lit = TranslucentParent(S.GlassParent, S.bGlassLooked, kGlassPath, TEXT("car glass"));
    }
    if (!Lit)
    {
        return Blended;
    }
    ++S.GlassMaterials;
    return Lit;
}

UMaterialInterface* WaterSurfaceParent(UMaterialInterface* Surface)
{
    ReadOptions();
    FReflectionState& S = State();
    if (!Surface || !S.bWater || Chosen().mode != sa::reflections::Mode::RayTraced || Surface->GetName() != TEXT("M_GtaWater"))
    {
        return Surface;
    }
    UMaterialInterface* Lit = TranslucentParent(S.WaterParent, S.bWaterLooked, kWaterPath, TEXT("the water"));
    S.bWaterReflects = Lit != nullptr;
    return Lit ? Lit : Surface;
}

void SetWaterMaterial(UMaterialInstanceDynamic& Material)
{
    const UMaterial* Base = Material.GetMaterial();
    if (!Base || Base->GetName() != TEXT("M_GtaWater_Lit"))
    {
        return;
    }
    const sa::reflections::Surface Surface = sa::reflections::WaterSurface();
    Material.SetVectorParameterValue(kCarParameter, FLinearColor(Surface.specular, Surface.roughness, 0.f, 0.f));
}

void SetCarMaterial(UMaterialInstanceDynamic& Material, uint32 EnvFlags, std::uint8_t Shininess, float Specularity)
{
    ReadOptions();
    FReflectionState& S = State();
    if (!S.bCars || Chosen().mode != sa::reflections::Mode::RayTraced || !IsLitBase(Material.GetMaterial(), TEXT("M_GtaCarVertex")))
    {
        return;
    }
    // The blended copies (car glass, stage 3b) are mirrors: glass's F0 on the premultiplied copies
    // (ADR 0198, 0200), the env map's on the straight one (ADR 0197); the opaque copies take the
    // highlight's roughness (sa::reflections::GlassSurface).
    const UMaterial* Base = Material.GetMaterial();
    const bool bGlass = IsLitBase(Base, TEXT("M_GtaCarVertex_Alpha"));
    const sa::reflections::GlassStrength Strength =
        Base->GetName() == kGlassFresnelName || Base->GetName() == kGlassLinearName
        ? sa::reflections::GlassStrength::Physical : sa::reflections::GlassStrength::Executable;
    const sa::reflections::Surface Surface = bGlass ? sa::reflections::GlassSurface(EnvFlags, Shininess, Strength)
                                                    : sa::reflections::CarSurface(EnvFlags, Shininess, Specularity);
    if (Surface.specular <= 0.f)
    {
        return; // the parameter's default: no reflection, the env map kept
    }
    Material.SetVectorParameterValue(kCarParameter,
        FLinearColor(Surface.specular, Surface.roughness, Surface.replacesEnvMap ? 1.f : 0.f, 0.f));
    ++S.CarMaterials;
    S.LiveCarMaterials.Emplace(&Material);
}

void Reset()
{
    FReflectionState& S = State();
    S.Collection.Reset();
    S.bCollectionMissing = false;
    S.bHasOnParameter = false;
    S.bHasWetParameter = false;
    S.AppliedOn = -1.f;
    S.AppliedWet = FLinearColor(-1.f, -1.f, -1.f, -1.f);
    S.RoadCopies = 0;
    S.CarMaterials = 0;
    S.GlassMaterials = 0;
    S.bWaterReflects = false;
    S.LiveCarMaterials.Reset();
}
}

void ASaBootstrapGameMode::DrawReflections()
{
    ReadOptions();
    FReflectionState& S = State();
    UWorld* World = GetWorld();
    if (!S.bAsked || !World)
    {
        return; // the option off: nothing is touched, the project's values stay
    }
    // Follows the sun switched by hand (the lit copies go with it).
    const bool bOn = SaReflections::IsOn();
    ApplyVariables(bOn);

    UMaterialParameterCollection* Parameters = Collection();
    if (!Parameters)
    {
        return;
    }
    const float On = bOn ? 1.f : 0.f;
    if (S.bHasOnParameter && On != S.AppliedOn)
    {
        UKismetMaterialLibrary::SetScalarParameterValue(World, Parameters, kOnParameter, On);
        S.AppliedOn = On;
    }
    const float WetRoads = S.WetOverride >= 0.f ? S.WetOverride : GameWeather.State().wetRoads;
    sa::reflections::Surface Road;
    if (bOn && S.bRoads)
    {
        Road = sa::reflections::WetRoadSurface(WetRoads);
    }
    const FLinearColor Wet(Road.specular, Road.roughness, 0.f, 0.f);
    if (S.bHasWetParameter && Wet != S.AppliedWet)
    {
        UKismetMaterialLibrary::SetVectorParameterValue(World, Parameters, kWetParameter, Wet);
        S.AppliedWet = Wet;
    }

    const double Now = FPlatformTime::Seconds();
    if (Now >= S.NextLog)
    {
        S.NextLog = Now + 5.0;
        S.LiveCarMaterials.RemoveAllSwap([](const TWeakObjectPtr<UMaterialInstanceDynamic>& Material) { return !Material.IsValid(); });
        UE_LOG(LogSaReflections, Display, TEXT("Reflections: %s; wet roads %.2f (specular %.3f, roughness %.3f), %d road copies, "
            "car materials %d live of %d set (%d of them glass); water %s."), bOn ? TEXT("on") : TEXT("off (no sun)"), WetRoads,
            Road.specular, Road.roughness, S.RoadCopies, S.LiveCarMaterials.Num(), S.CarMaterials, S.GlassMaterials,
            S.bWaterReflects ? TEXT("reflects") : TEXT("as the executable"));
    }
}
