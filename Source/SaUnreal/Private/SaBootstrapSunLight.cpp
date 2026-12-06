// The "Modern" sun and its raster shadows (SaSunLight.h, docs/notes/sun-light.ru.md, ADR 0155).
// The core (sa::sunlight::Compute) turns the timecycle into a light; this file keeps one movable
// ADirectionalLight with cascaded shadow maps, the lit share in MPC_GtaSun, and the lit copies of
// the materials of the tracked components.
#include "SaSunLight.h"

#include "SaBootstrapGameMode.h"
#include "SaGlobalIllumination.h"
#include "SaRayTracing.h"
#include "SaReflections.h"
#include "SaScenarioSequence.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/MeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "UObject/StrongObjectPtr.h"

#include "SunLight.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaSunLight, Log, All);

namespace
{
// The unlit parents that get lit copies (tools/ue_lit_materials.py, LIT and SHADOW_ONLY there).
// The blended world material stays unlit in its copy and only casts (forward translucency takes no
// dynamic shadows); the blended ped and car materials are not copied.
const TCHAR* const kLitBases[] = {
    TEXT("M_GtaWorld"), TEXT("M_GtaWorld_AlphaTest"), TEXT("M_GtaWorld_AlphaTestOpaque"), TEXT("M_GtaWorld_Alpha"),
    TEXT("M_GtaPed"), TEXT("M_GtaPedVertex"), TEXT("M_GtaPedVertex_AlphaTest"),
    TEXT("M_GtaCarVertex"), TEXT("M_GtaCarVertex_AlphaTest"),
};
const TCHAR* const kCollectionPath = TEXT("/Game/SaMaterials/MPC_GtaSun.MPC_GtaSun");
const FName kShareParameter(TEXT("SunShare"));

struct FTracked
{
    TWeakObjectPtr<UMeshComponent> Component;
    // The materials the component had before the swap, per slot (null: the slot was not swapped).
    TArray<TWeakObjectPtr<UMaterialInterface>> Unlit;
    TArray<TStrongObjectPtr<UMaterialInterface>> KeepUnlit; // the host's own dynamic instances
    bool bLit = false;
};

struct FSunState
{
    bool bRead = false;
    bool bOn = false;
    bool bKeepExeShadows = false;
    bool bShadowsOnAll = false;   // -SaSunShadowsOnAll (bug 350)
    int32 UnlitModels = 0;        // world models kept unlit by flag 0x80
    float Share = sa::sunlight::Inputs::kDefaultShare;
    sa::sunlight::Direction Direction = sa::sunlight::Direction::StencilShadows;
    float DistanceMetres = sa::sunlight::ShadowRequest::kDefaultCascadeDistance;
    int32 Cascades = sa::sunlight::ShadowRequest::kDefaultCascades;
    // ADR 0180: "Sun RT" (-SaSunRayTraced). The setup is chosen with the light, once the RHI is up.
    bool bRayTracedAsked = false;
    float RayTracedDistanceMetres = sa::sunlight::ShadowRequest::kDefaultRayTracedDistance;
    float SourceAngleDegrees = 0.5357f; // the sun's angular diameter, Unreal's default
    sa::sunlight::ShadowSetup Shadows;
    bool bShadowsChosen = false;

    TWeakObjectPtr<ADirectionalLight> Light;
    TStrongObjectPtr<UMaterialParameterCollection> Collection;
    bool bCollectionMissing = false;
    float AppliedShare = -1.f;
    bool bAppliedOn = false;

    // Lit base per unlit base and sidedness; a null entry is a known missing one.
    TMap<TPair<const UMaterial*, bool>, TStrongObjectPtr<UMaterialInterface>> LitBases;
    // Shared lit copies of asset instances (world and ped instances live in the meshes).
    TMap<TWeakObjectPtr<UMaterialInterface>, TStrongObjectPtr<UMaterialInstanceDynamic>> Copies;
    TSet<FString> Logged;
    TArray<FTracked> Tracked;
    int32 SwappedSlots = 0;
    int32 SkippedSlots = 0;
    double NextLog = 0.0;
};

FSunState& State()
{
    // Never destroyed: its object pointers must not be released after the object system is gone
    // (Reset empties them with the world).
    static FSunState& S = *new FSunState;
    return S;
}

void Once(const FString& Key, const FString& Text)
{
    FSunState& S = State();
    if (!S.Logged.Contains(Key))
    {
        S.Logged.Add(Key);
        UE_LOG(LogSaSunLight, Warning, TEXT("%s"), *Text);
    }
}

// -SaGfx=<key>:<value>,... (the graphics settings' launch list): 1 for light:sun, 2 for
// light:sunrt (or "sun rt"), else 0.
int32 GfxListAsksSun()
{
    FString List;
    if (!FParse::Value(SaCommandLine(), TEXT("SaGfx="), List, false))
    {
        return 0;
    }
    TArray<FString> Items;
    List.ParseIntoArray(Items, TEXT(","));
    for (const FString& Item : Items)
    {
        const FString Compact = Item.Replace(TEXT(" "), TEXT(""));
        if (Compact.Equals(TEXT("light:sun"), ESearchCase::IgnoreCase))
        {
            return 1;
        }
        if (Compact.Equals(TEXT("light:sunrt"), ESearchCase::IgnoreCase))
        {
            return 2;
        }
    }
    return 0;
}

void ReadOptions()
{
    FSunState& S = State();
    if (S.bRead)
    {
        return;
    }
    S.bRead = true;
    const int32 GfxSun = GfxListAsksSun();
    S.bOn = SaRunParam(TEXT("SaSunLight")) || GfxSun > 0;
    S.bRayTracedAsked = SaRunParam(TEXT("SaSunRayTraced")) || GfxSun == 2;
    FParse::Value(SaCommandLine(), TEXT("SaSunRtDistance="), S.RayTracedDistanceMetres);
    FParse::Value(SaCommandLine(), TEXT("SaSunAngle="), S.SourceAngleDegrees);
    S.SourceAngleDegrees = FMath::Clamp(S.SourceAngleDegrees, 0.f, 5.f);
    S.bKeepExeShadows = SaRunParam(TEXT("SaSunKeepExeShadows"));
    S.bShadowsOnAll = SaRunParam(TEXT("SaSunShadowsOnAll"));
    FParse::Value(SaCommandLine(), TEXT("SaSunShare="), S.Share);
    S.Share = FMath::Clamp(S.Share, 0.f, 1.f);
    FString Direction;
    if (FParse::Value(SaCommandLine(), TEXT("SaSunDirection="), Direction) && Direction.Equals(TEXT("sky"), ESearchCase::IgnoreCase))
    {
        S.Direction = sa::sunlight::Direction::Sky;
    }
    FParse::Value(SaCommandLine(), TEXT("SaSunShadowDistance="), S.DistanceMetres);
    S.DistanceMetres = FMath::Clamp(S.DistanceMetres, 10.f, 2000.f);
    FParse::Value(SaCommandLine(), TEXT("SaSunCascades="), S.Cascades);
    S.Cascades = FMath::Clamp(S.Cascades, 1, 10);
    const FString RayTraced = S.bRayTracedAsked ? FString::Printf(TEXT("; ray-traced shadows asked for, to %.0f m, sun %.2f degrees"),
        S.RayTracedDistanceMetres, S.SourceAngleDegrees) : FString();
    UE_LOG(LogSaSunLight, Display,
        TEXT("Sun light: %s (share %.2f, direction %s, shadows to %.0f m in %d cascades%s%s)."),
        S.bOn ? TEXT("on") : TEXT("off, the original look"), S.Share,
        S.Direction == sa::sunlight::Direction::Sky ? TEXT("sky") : TEXT("stencil shadows"), S.DistanceMetres, S.Cascades,
        *RayTraced, S.bKeepExeShadows ? TEXT(", the executable's shadows kept") : TEXT(""));
}

bool IsLitBaseName(const FString& Name)
{
    return Name.EndsWith(TEXT("_Lit")) || Name.EndsWith(TEXT("_Lit_TwoSided"));
}

// The lit copy of an unlit base for a material of this sidedness, or null.
UMaterialInterface* LitBase(const UMaterial* Base, bool bTwoSided)
{
    FSunState& S = State();
    const TPair<const UMaterial*, bool> Key(Base, bTwoSided);
    if (const TStrongObjectPtr<UMaterialInterface>* Known = S.LitBases.Find(Key))
    {
        return Known->Get();
    }
    UMaterialInterface* Found = nullptr;
    const FString Name = Base->GetName();
    bool bKnown = false;
    for (const TCHAR* Candidate : kLitBases)
    {
        bKnown |= Name == Candidate;
    }
    if (bKnown)
    {
        // /Game/SaMaterials/World/M_GtaWorld.M_GtaWorld -> .../M_GtaWorld_Lit[_TwoSided].M_GtaWorld_Lit[_TwoSided]
        const FString Package = FPackageName::GetLongPackagePath(Base->GetPackage()->GetName());
        const FString LitName = Name + (bTwoSided ? TEXT("_Lit_TwoSided") : TEXT("_Lit"));
        Found = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Package, *LitName, *LitName),
            nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Found)
        {
            Once(LitName, FString::Printf(TEXT("Sun light: %s/%s is not cooked (tools/ue_lit_materials.py); %s stays unlit."),
                *Package, *LitName, *Name));
        }
        else if (Found->IsTwoSided() != bTwoSided)
        {
            Once(LitName + TEXT(" sides"), FString::Printf(TEXT("Sun light: %s is not %s; not used."), *LitName,
                bTwoSided ? TEXT("two-sided") : TEXT("one-sided")));
            Found = nullptr;
        }
    }
    S.LitBases.Add(Key, TStrongObjectPtr<UMaterialInterface>(Found));
    return Found;
}

// Every parameter the instance chain overrides, nearest the base first so the material's own wins.
void CopyParameters(UMaterialInstanceDynamic& To, UMaterialInterface& From)
{
    TArray<UMaterialInstance*> Chain;
    for (UMaterialInstance* Instance = Cast<UMaterialInstance>(&From); Instance; Instance = Cast<UMaterialInstance>(Instance->Parent))
    {
        Chain.Insert(Instance, 0);
    }
    for (UMaterialInstance* Instance : Chain)
    {
        for (const FScalarParameterValue& P : Instance->ScalarParameterValues)
        {
            To.SetScalarParameterValueByInfo(P.ParameterInfo, P.ParameterValue);
        }
        for (const FVectorParameterValue& P : Instance->VectorParameterValues)
        {
            To.SetVectorParameterValueByInfo(P.ParameterInfo, P.ParameterValue);
        }
        for (const FTextureParameterValue& P : Instance->TextureParameterValues)
        {
            To.SetTextureParameterValueByInfo(P.ParameterInfo, P.ParameterValue);
        }
    }
}

// The lit counterpart of a component's material, or the material itself.
UMaterialInterface* LitFor(UMaterialInterface* Material, UObject* Outer)
{
    if (!Material)
    {
        return nullptr;
    }
    const UMaterial* Base = Material->GetMaterial();
    if (!Base || IsLitBaseName(Base->GetName()))
    {
        return Material;
    }
    UMaterialInterface* Lit = LitBase(Base, Material->IsTwoSided());
    if (!Lit)
    {
        return Material;
    }
    if (Material == Base)
    {
        return Lit;
    }
    // An instance may override base properties a dynamic instance cannot (ue_world_import.py sets
    // two-sidedness, chosen above by the lit base); anything else would draw differently.
    if (Material->GetBlendMode() != Lit->GetBlendMode() ||
        !FMath::IsNearlyEqual(Material->GetOpacityMaskClipValue(), Lit->GetOpacityMaskClipValue()))
    {
        ++State().SkippedSlots;
        Once(Base->GetName() + TEXT(" overrides"), FString::Printf(TEXT("Sun light: an instance of %s (%s) overrides its "
            "blend mode or clip value; such instances stay unlit."), *Base->GetName(), *Material->GetName()));
        return Material;
    }
    FSunState& S = State();
    const bool bShared = !Material->IsA<UMaterialInstanceDynamic>();
    if (bShared)
    {
        if (const TStrongObjectPtr<UMaterialInstanceDynamic>* Known = S.Copies.Find(TWeakObjectPtr<UMaterialInterface>(Material)))
        {
            return Known->Get();
        }
    }
    UMaterialInstanceDynamic* Copy = UMaterialInstanceDynamic::Create(Lit, bShared ? GetTransientPackage() : Outer);
    CopyParameters(*Copy, *Material);
    // ADR 0184: a road's copy reflects when the roads are wet (with the reflections option).
    SaReflections::PrepareLitCopy(*Copy, *Material, *Base);
    if (bShared)
    {
        S.Copies.Add(TWeakObjectPtr<UMaterialInterface>(Material), TStrongObjectPtr<UMaterialInstanceDynamic>(Copy));
    }
    return Copy;
}

void MakeLit(FTracked& Entry)
{
    UMeshComponent* Component = Entry.Component.Get();
    if (!Component || Entry.bLit)
    {
        return;
    }
    const int32 Slots = Component->GetNumMaterials();
    Entry.Unlit.SetNum(Slots);
    Entry.KeepUnlit.Reset();
    for (int32 Slot = 0; Slot < Slots; ++Slot)
    {
        UMaterialInterface* Unlit = Component->GetMaterial(Slot);
        UMaterialInterface* Lit = LitFor(Unlit, Component);
        Entry.Unlit[Slot] = nullptr;
        if (Lit && Lit != Unlit)
        {
            Entry.Unlit[Slot] = Unlit;
            if (Unlit->IsA<UMaterialInstanceDynamic>())
            {
                Entry.KeepUnlit.Emplace(Unlit);
            }
            Component->SetMaterial(Slot, Lit);
            ++State().SwappedSlots;
        }
    }
    Entry.bLit = true;
}

void MakeUnlit(FTracked& Entry)
{
    UMeshComponent* Component = Entry.Component.Get();
    if (!Component || !Entry.bLit)
    {
        return;
    }
    for (int32 Slot = 0; Slot < Entry.Unlit.Num() && Slot < Component->GetNumMaterials(); ++Slot)
    {
        if (UMaterialInterface* Unlit = Entry.Unlit[Slot].Get())
        {
            Component->SetMaterial(Slot, Unlit);
        }
    }
    Entry.Unlit.Reset();
    Entry.KeepUnlit.Reset();
    Entry.bLit = false;
}

UMaterialParameterCollection* Collection()
{
    FSunState& S = State();
    if (!S.Collection && !S.bCollectionMissing)
    {
        S.Collection.Reset(LoadObject<UMaterialParameterCollection>(nullptr, kCollectionPath, nullptr, LOAD_NoWarn | LOAD_Quiet));
        S.bCollectionMissing = !S.Collection;
        if (S.bCollectionMissing)
        {
            UE_LOG(LogSaSunLight, Warning, TEXT("Sun light: %s is not cooked (tools/ue_lit_materials.py): the lit materials "
                "keep their default share 0 and no surface takes the light."), kCollectionPath);
        }
    }
    return S.Collection.Get();
}

}

namespace SaSunLight
{
bool IsOn()
{
    ReadOptions();
    return State().bOn;
}

void SetOn(bool bOn)
{
    ReadOptions();
    FSunState& S = State();
    if (S.bOn != bOn)
    {
        S.bOn = bOn;
        UE_LOG(LogSaSunLight, Display, TEXT("Sun light: switched %s."), bOn ? TEXT("on") : TEXT("off"));
    }
}

float LitShare()
{
    ReadOptions();
    const FSunState& S = State();
    return S.bOn ? SaGlobalIllumination::Balance(S.Share).share : 0.f;
}

bool ReplacesExeShadows()
{
    ReadOptions();
    return State().bOn && !State().bKeepExeShadows;
}

bool RayTracingAvailable()
{
    return SaRayTracing::Available();
}

bool RayTracedShadows()
{
    FSunState& S = State();
    return S.bOn && S.bShadowsChosen && S.Shadows.method == sa::sunlight::Shadows::RayTraced;
}

UMaterialInterface* LitParent(UMaterialInterface* Parent)
{
    if (!Parent || !IsOn())
    {
        return Parent;
    }
    const UMaterial* Base = Parent->GetMaterial();
    if (!Base || Base != Parent)
    {
        return Parent; // a host parents its dynamic instances on a base material
    }
    UMaterialInterface* Lit = LitBase(Base, Parent->IsTwoSided());
    return Lit ? Lit : Parent;
}

void Track(UMeshComponent& Component)
{
    ReadOptions();
    FSunState& S = State();
    FTracked& Entry = S.Tracked.AddDefaulted_GetRef();
    Entry.Component = &Component;
    if (S.bOn)
    {
        MakeLit(Entry);
    }
}

bool WorldModelTakesSun(uint32 IdeFlags)
{
    ReadOptions();
    FSunState& S = State();
    if (sa::sunlight::ModelTakesSun(IdeFlags, S.bShadowsOnAll))
    {
        return true;
    }
    if (S.UnlitModels++ == 0)
    {
        UE_LOG(LogSaSunLight, Display, TEXT("Sun light: world models with IDE flag 0x80 (the executable casts no "
            "shadow onto them) or the tree or palm type (0x2000, 0x4000) keep their unlit materials and only cast (bug 350; -SaSunShadowsOnAll lights them)."));
    }
    return false;
}

void Reset()
{
    FSunState& S = State();
    if (ADirectionalLight* Light = S.Light.Get())
    {
        Light->Destroy();
    }
    S.Light.Reset();
    S.Collection.Reset();
    S.bCollectionMissing = false;
    S.AppliedShare = -1.f;
    S.bAppliedOn = false;
    S.LitBases.Reset();
    S.Copies.Reset();
    S.Tracked.Reset();
    S.SwappedSlots = 0;
    S.SkippedSlots = 0;
    // The options and the once-logged lines stay for the run.
}
}

void ASaBootstrapGameMode::DrawSunLight()
{
    ReadOptions();
    FSunState& S = State();
    UWorld* World = GetWorld();
    if (!World || !TimeCycleLoaded)
    {
        return;
    }

    // The tracked components follow the option; the dead ones leave the list.
    S.Tracked.RemoveAllSwap([](const FTracked& Entry) { return !Entry.Component.IsValid(); });
    if (S.bAppliedOn != S.bOn)
    {
        for (FTracked& Entry : S.Tracked)
        {
            S.bOn ? MakeLit(Entry) : MakeUnlit(Entry);
        }
        if (!S.bOn)
        {
            S.Copies.Reset(); // the shared copies are made again when the option comes back
        }
        S.bAppliedOn = S.bOn;
    }

    // The lit materials' share: 0 with the option off, so a lit copy kept by a host (a car made
    // while it was on) draws its emissive alone, the executable's colour. With ray-traced GI the
    // share and the sun's direct light come from its balance against the prelight (ADR 0196).
    const sa::gi::SunBalance Balance = SaGlobalIllumination::Balance(S.Share);
    const float Share = S.bOn ? Balance.share : 0.f;
    if (UMaterialParameterCollection* Parameters = Collection(); Parameters && Share != S.AppliedShare)
    {
        UKismetMaterialLibrary::SetScalarParameterValue(World, Parameters, kShareParameter, Share);
        S.AppliedShare = Share;
    }

    if (!S.bOn)
    {
        if (ADirectionalLight* Light = S.Light.Get())
        {
            Light->GetLightComponent()->SetVisibility(false);
        }
        SaRayTracing::Request(SaRayTracing::EUser::SunShadows, false);
        return;
    }

    if (!S.bShadowsChosen)
    {
        sa::sunlight::ShadowRequest Request;
        Request.rayTraced = S.bRayTracedAsked;
        // Ray tracing is switched on before the choice: a run whose r.RayTracing.Enable is held at 0
        // above the game's level would otherwise get a ray-traced light that traces nothing and,
        // with no cascades, no shadow at all.
        Request.rayTracingAvailable = SaSunLight::RayTracingAvailable() && (!Request.rayTraced || SaRayTracing::Request(SaRayTracing::EUser::SunShadows, true));
        Request.cascadeDistanceMetres = S.DistanceMetres;
        Request.cascades = S.Cascades;
        Request.rayTracedDistanceMetres = S.RayTracedDistanceMetres;
        S.Shadows = sa::sunlight::ChooseShadows(Request);
        S.bShadowsChosen = true;
        if (S.Shadows.fellBack)
        {
            Once(TEXT("rt fallback"), TEXT("Sun light: ray-traced shadows need a ray tracing card (DXR) on Direct3D 12, a "
                "package built with r.RayTracing=1 and r.RayTracing.Enable not held at 0; this run cannot trace rays, so the "
                "sun uses cascaded shadow maps."));
        }
        UE_LOG(LogSaSunLight, Display, TEXT("Sun light: shadows %s to %.0f m (%d cascades)."),
            S.Shadows.method == sa::sunlight::Shadows::RayTraced ? TEXT("ray traced") : TEXT("from cascaded shadow maps"),
            S.Shadows.distanceMetres, S.Shadows.cascades);
    }
    const bool bTrace = S.Shadows.method == sa::sunlight::Shadows::RayTraced;
    SaRayTracing::Request(SaRayTracing::EUser::SunShadows, bTrace);

    ADirectionalLight* Light = S.Light.Get();
    if (!Light)
    {
        Light = World->SpawnActorDeferred<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform::Identity, nullptr,
            nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (!Light)
        {
            Once(TEXT("spawn"), TEXT("Sun light: the directional light could not be spawned."));
            return;
        }
        UDirectionalLightComponent* Component = CastChecked<UDirectionalLightComponent>(Light->GetLightComponent());
        Component->SetMobility(EComponentMobility::Movable);
        Light->FinishSpawning(FTransform::Identity);
        Component->SetLightColor(FLinearColor::White, false);
        Component->SetUseTemperature(false);
        Component->SetCastShadows(true);
        Component->SetSpecularScale(0.f);           // the lit materials have no specular either
        Component->SetIndirectLightingIntensity(0.f);
        Component->SetVolumetricScatteringIntensity(0.f);
        Component->SetAffectTranslucentLighting(false);
        Component->SetEnableLightShaftBloom(false);
        Component->SetAtmosphereSunLight(false);    // no Unreal sky: the sky is the executable's
        // The light's shadow distance also fades a ray-traced shadow out (the deferred light pass's
        // distance fade); with ray tracing no cascade is rendered (ADR 0180).
        Component->SetDynamicShadowDistanceMovableLight(S.Shadows.distanceMetres * 100.f);
        Component->SetDynamicShadowCascades(S.Shadows.cascades);
        Component->SetCastRaytracedShadows(bTrace ? ECastRayTracedShadow::Enabled : ECastRayTracedShadow::Disabled);
        // The penumbra of the ray-traced shadow widens with the sun's angular size.
        Component->SetLightSourceAngle(S.SourceAngleDegrees);
        Component->SetCascadeDistributionExponent(3.f);
        Component->SetCascadeTransitionFraction(0.1f);
        Component->SetShadowDistanceFadeoutFraction(0.1f);
        S.Light = Light;
    }
    UDirectionalLightComponent* Component = CastChecked<UDirectionalLightComponent>(Light->GetLightComponent());

    sa::sunlight::Inputs In;
    In.vectorToSun = TimeCycle.VectorToSun();
    In.pedShadow = TimeCycle.PedShadow();
    In.shadowStrength = TimeCycle.Current().shadowStrength;
    In.share = Balance.share;
    In.direction = S.Direction;
    const sa::sunlight::Light Sun = sa::sunlight::Compute(In);
    // GTA (x, y, z) is Unreal (x, -y, z); a directional light shines along its actor's X axis.
    const FVector Travel(Sun.travel.x, -Sun.travel.y, Sun.travel.z);
    Light->SetActorRotation(Travel.Rotation());
    // Lambert in Unreal is BaseColor / pi times the illuminance: pi lux give BaseColor back.
    Component->SetIntensity(UE_PI * Sun.intensity * Balance.sunScale);
    // Its bounce feeds Lumen GI only while GI runs (0 otherwise: no indirect light anywhere).
    if (Component->IndirectLightingIntensity != Balance.sunIndirect)
    {
        Component->SetIndirectLightingIntensity(Balance.sunIndirect);
    }
    Component->SetShadowAmount(Sun.shadowAmount);
    Component->SetVisibility(true);

    const double Now = FPlatformTime::Seconds();
    if (Now >= S.NextLog)
    {
        S.NextLog = Now + 5.0;
        int32 Lit = 0;
        for (const FTracked& Entry : S.Tracked)
        {
            Lit += Entry.bLit;
        }
        UE_LOG(LogSaSunLight, Display,
            TEXT("Sun light: travel %.3f %.3f %.3f (%s), intensity %.3f, shadow %.3f (strength %d), share %.2f; "
                 "%d of %d tracked components lit, %d slots swapped, %d kept unlit, %d shared copies; exe shadows %s; %s."),
            Sun.travel.x, Sun.travel.y, Sun.travel.z, Sun.fromSky ? TEXT("sky") : TEXT("stencil"), Sun.intensity, Sun.shadowAmount,
            static_cast<int32>(TimeCycle.Current().shadowStrength), Sun.share, Lit, S.Tracked.Num(), S.SwappedSlots,
            S.SkippedSlots, S.Copies.Num(), SaSunLight::ReplacesExeShadows() ? TEXT("off") : TEXT("kept"),
            bTrace ? TEXT("ray-traced shadows") : TEXT("cascaded shadows"));
    }
}
