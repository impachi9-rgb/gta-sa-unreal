#include "SaWireAA.h"

#include "SaScenarioSequence.h"

#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaWireAA, Log, All);

namespace
{
const TCHAR* const kCollectionPath = TEXT("/Game/SaMaterials/MPC_GtaWireAA.MPC_GtaWireAA");
const FName kModeParameter(TEXT("WireAA"));
}

void SaApplyWireAA(UWorld& World)
{
    const bool bExe = SaRunParam(TEXT("SaWireAAExe"));
    UMaterialParameterCollection* Collection = LoadObject<UMaterialParameterCollection>(nullptr, kCollectionPath,
        nullptr, LOAD_NoWarn | LOAD_Quiet);
    UMaterialParameterCollectionInstance* Instance = Collection ? World.GetParameterCollectionInstance(Collection) : nullptr;
    const float Mode = bExe ? 0.f : 1.f;
    if (!Instance || !Instance->SetScalarParameterValue(kModeParameter, Mode))
    {
        static TSaPerRun<bool> bLoggedMissing;
        UE_CLOG(!bLoggedMissing, LogSaWireAA, Display, TEXT("Wire AA: %s; the wires keep their alpha-tested material%s."),
            Collection ? TEXT("MPC_GtaWireAA has no WireAA") : TEXT("no MPC_GtaWireAA (tools/ue_world_wire_aa.py not run)"),
            bExe ? TEXT(", -SaWireAAExe has no effect") : TEXT(""));
        bLoggedMissing = true;
        return;
    }
    static TSaPerRun<bool> bLogged;
    UE_CLOG(!bLogged, LogSaWireAA, Display, TEXT("Wire AA: %s."), bExe
        ? TEXT("off (-SaWireAAExe): the texel at each pixel's centre, blended where it passes the test, as the executable")
        : TEXT("on: each wire pixel averages the tested texels of its footprint, at least one pixel wide (ADR 0203)"));
    bLogged = true;
}
