// Ray-traced GI and AO (SaGlobalIllumination.h, docs/notes/ray-tracing.ru.md stage 3a, ADR 0196).
// The core (sa::gi) chooses the methods, lists the engine variables and balances the sun under GI;
// this file applies them while the options run.
#include "SaGlobalIllumination.h"

#include "SaBootstrapGameMode.h"
#include "SaRayTracing.h"
#include "SaReflections.h"
#include "SaScenarioSequence.h"
#include "SaSunLight.h"

#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "RenderResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaGlobalIllumination, Log, All);

namespace
{
struct FGiState
{
    bool bRead = false;
    bool bGiAsked = false;
    bool bAoAsked = false;
    float ShareOverride = -1.f;
    float SunScaleOverride = -1.f;
    bool bChosen = false;
    sa::gi::Setup Setup;
    // The setup and reflections the variables were last applied for (unset: never applied, the
    // project's values stand).
    TOptional<TPair<sa::gi::Setup, bool>> Applied;
    TSet<FString> Logged;
};

FGiState& State()
{
    static FGiState S;
    return S;
}

void Once(const FString& Key, const FString& Text)
{
    FGiState& S = State();
    if (!S.Logged.Contains(Key))
    {
        S.Logged.Add(Key);
        UE_LOG(LogSaGlobalIllumination, Warning, TEXT("%s"), *Text);
    }
}

void ReadOptions()
{
    FGiState& S = State();
    if (S.bRead)
    {
        return;
    }
    S.bRead = true;
    S.bGiAsked = SaRunParam(TEXT("SaGlobalIllumination"));
    S.bAoAsked = SaRunParam(TEXT("SaAmbientOcclusion"));
    if (FParse::Value(SaCommandLine(), TEXT("SaGiShare="), S.ShareOverride))
    {
        S.ShareOverride = FMath::Clamp(S.ShareOverride, 0.f, 1.f);
    }
    if (FParse::Value(SaCommandLine(), TEXT("SaGiSunScale="), S.SunScaleOverride))
    {
        S.SunScaleOverride = FMath::Clamp(S.SunScaleOverride, 0.f, 1.f);
    }
    if (S.bGiAsked || S.bAoAsked)
    {
        UE_LOG(LogSaGlobalIllumination, Display, TEXT("Global illumination: asked for GI %s, AO %s."),
            S.bGiAsked ? TEXT("on") : TEXT("off"), S.bAoAsked ? TEXT("on") : TEXT("off"));
    }
}

const TCHAR* GiName(sa::gi::Gi Gi)
{
    return Gi == sa::gi::Gi::LumenHardware ? TEXT("Lumen GI, hardware ray traced") : TEXT("off");
}

const TCHAR* AoName(sa::gi::Ao Ao)
{
    switch (Ao)
    {
    case sa::gi::Ao::RayTraced:
        return TEXT("ray-traced AO on the whole colour (static fraction 1)");
    case sa::gi::Ao::LumenShortRange:
        return TEXT("Lumen short-range AO, hardware ray traced, on the bounced light");
    default:
        return TEXT("off");
    }
}

// The choice, once the RHI is up.
const sa::gi::Setup& Chosen()
{
    ReadOptions();
    FGiState& S = State();
    if (S.bChosen || !(S.bGiAsked || S.bAoAsked) || !GIsRHIInitialized)
    {
        return S.Setup;
    }
    sa::gi::Request Request;
    Request.giAsked = S.bGiAsked;
    Request.aoAsked = S.bAoAsked;
    Request.sunOn = SaSunLight::IsOn();
    // Ray tracing is asked for before the choice: a run whose r.RayTracing.Enable is held at 0
    // above the game's level cannot trace, and says so here.
    Request.rayTracingAvailable = Request.sunOn && SaRayTracing::Available() &&
        SaRayTracing::Request(SaRayTracing::EUser::IndirectLighting, true);
    S.Setup = sa::gi::Choose(Request);
    S.bChosen = true;
    SaRayTracing::Request(SaRayTracing::EUser::IndirectLighting, S.Setup.UsesRays());
    if (S.Setup.giFallback != sa::gi::Fallback::None)
    {
        Once(TEXT("gi fallback"), FString::Printf(TEXT("Global illumination: GI is off: %s."),
            UTF8_TO_TCHAR(sa::gi::FallbackText(S.Setup.giFallback))));
    }
    if (S.Setup.aoFallback != sa::gi::Fallback::None)
    {
        Once(TEXT("ao fallback"), FString::Printf(TEXT("Global illumination: ambient occlusion is off: %s."),
            UTF8_TO_TCHAR(sa::gi::FallbackText(S.Setup.aoFallback))));
    }
    if (S.Setup.UsesRays())
    {
        UE_LOG(LogSaGlobalIllumination, Display, TEXT("Global illumination: GI %s; AO %s."), GiName(S.Setup.gi), AoName(S.Setup.ao));
    }
    return S.Setup;
}

void Apply(const sa::gi::Setup& Setup, bool bReflections)
{
    FGiState& S = State();
    if (S.Applied && S.Applied->Key.gi == Setup.gi && S.Applied->Key.ao == Setup.ao && S.Applied->Value == bReflections)
    {
        return;
    }
    S.Applied = TPair<sa::gi::Setup, bool>(Setup, bReflections);
    FString Text;
    for (const sa::gi::Variable& Variable : sa::gi::Variables(Setup, bReflections))
    {
        const FString Name = UTF8_TO_TCHAR(Variable.name.c_str());
        if (IConsoleVariable* Console = IConsoleManager::Get().FindConsoleVariable(*Name))
        {
            Console->Set(Variable.value, ECVF_SetByGameOverride);
            Text += FString::Printf(TEXT(" %s=%s"), *Name, *Console->GetString());
        }
        else
        {
            Once(TEXT("variable ") + Name, FString::Printf(TEXT("Global illumination: %s does not exist in this engine."), *Name));
        }
    }
    SaRayTracing::Request(SaRayTracing::EUser::IndirectLighting, Setup.UsesRays());
    UE_LOG(LogSaGlobalIllumination, Display, TEXT("Global illumination: GI %s, AO %s%s;%s."), GiName(Setup.gi), AoName(Setup.ao),
        bReflections ? TEXT(", with the reflections") : TEXT(""), *Text);
}
}

namespace SaGlobalIllumination
{
bool IsAsked()
{
    ReadOptions();
    return State().bGiAsked || State().bAoAsked;
}

sa::gi::Setup Current()
{
    sa::gi::Setup Setup = Chosen();
    if (!SaSunLight::IsOn())
    {
        Setup.gi = sa::gi::Gi::Off;
        Setup.ao = sa::gi::Ao::Off;
    }
    return Setup;
}

sa::gi::SunBalance Balance(float SunShare)
{
    FGiState& S = State();
    sa::gi::SunBalance Result = sa::gi::Balance(Current().gi, SunShare);
    if (Current().gi == sa::gi::Gi::LumenHardware)
    {
        Result.share = S.ShareOverride >= 0.f ? S.ShareOverride : Result.share;
        Result.sunScale = S.SunScaleOverride >= 0.f ? S.SunScaleOverride : Result.sunScale;
    }
    return Result;
}
}

void ASaBootstrapGameMode::DrawGlobalIllumination()
{
    if (!SaGlobalIllumination::IsAsked() || !GetWorld())
    {
        return; // the options off: nothing is touched, the project's values stay
    }
    // Follows the sun switched by hand, and the reflections (their hit lighting under GI). Nothing is
    // set before the choice (the RHI up): the project's values stand until then.
    const sa::gi::Setup Setup = SaGlobalIllumination::Current();
    if (State().bChosen)
    {
        Apply(Setup, SaReflections::IsOn());
    }
}
