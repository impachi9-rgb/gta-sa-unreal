// r.RayTracing.Enable shared by the ray-traced options (SaRayTracing.h). Split out of
// SaBootstrapSunLight.cpp (ADR 0180) when the reflections (ADR 0184) became its second user.
#include "SaRayTracing.h"

#include "HAL/IConsoleManager.h"
#include "RenderResource.h"
#include "RenderUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaRayTracing, Log, All);

namespace
{
struct FRayTracingState
{
    uint32 Users = 0;
    // r.RayTracing.Enable as this file last set it (-1: never touched).
    int32 Applied = -1;
};

FRayTracingState& State()
{
    static FRayTracingState S;
    return S;
}

const TCHAR* UserName(SaRayTracing::EUser User)
{
    switch (User)
    {
    case SaRayTracing::EUser::SunShadows:
        return TEXT("sun shadows");
    case SaRayTracing::EUser::Reflections:
        return TEXT("reflections");
    case SaRayTracing::EUser::IndirectLighting:
        return TEXT("GI and AO");
    case SaRayTracing::EUser::LocalShadows:
        return TEXT("local light shadows");
    }
    return TEXT("unknown");
}
}

namespace SaRayTracing
{
bool Available()
{
    return GIsRHIInitialized && GetRayTracingMode() != ERayTracingMode::Disabled;
}

bool Request(EUser User, bool bWanted)
{
    FRayTracingState& S = State();
    const uint32 Bit = 1u << static_cast<uint32>(User);
    S.Users = bWanted ? (S.Users | Bit) : (S.Users & ~Bit);
    const int32 Wanted = S.Users != 0 ? 1 : 0;
    // Never set and not wanted: the device profile's value stays.
    if (S.Applied != Wanted && !(S.Applied < 0 && Wanted == 0))
    {
        IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.RayTracing.Enable"));
        if (!Variable)
        {
            S.Applied = 0;
        }
        else
        {
            Variable->Set(Wanted, ECVF_SetByGameOverride);
            S.Applied = Variable->GetInt() != 0 ? 1 : 0;
            UE_LOG(LogSaRayTracing, Display, TEXT("Ray tracing: %s for %s (r.RayTracing.Enable is %d)."),
                bWanted ? TEXT("asked") : TEXT("dropped"), UserName(User), Variable->GetInt());
        }
    }
    return !bWanted || S.Applied == 1;
}
}
