// CPostEffects::SpeedFX in the bootstrap game mode: the copies of the frame a fast car blurs the
// screen with (sa SpeedFx.h), drawn by the post process material M_GtaSpeedFx
// (tools/ue_speedfx_material.py) after tonemapping and before the colour filter.
// docs/notes/speed-fx.ru.md lists what is left out.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Engine/PostProcessVolume.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "SaVehicle.h"
#include "Weather.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaSpeedFx, Log, All);

namespace {

// The copies a frame may draw: the table's largest count (0x8D51F4).
constexpr int32 kMaxPasses = 5;

struct FSpeedFxState
{
    TStrongObjectPtr<UMaterialInstanceDynamic> Material;
    bool bTried{};
    TWeakObjectPtr<UWorld> AddedTo; // the level whose volumes hold the instance (New Game reopens it)
    bool bLoggedNitro{};
    int32 LastCount{-1};
    // rand() for the wobble from a stream of its own: the exe calls the game's rand once per
    // drawn frame here, which tied the game's random numbers to the frame rate (a deviation).
    sa::CrtRandom Random;
    float ForceSpeed{-1.f}; // -SaSpeedFx=<speed>: the manual speed every frame (unattended checks)
};

FSpeedFxState& State()
{
    static TSaPerRun<FSpeedFxState> S;
    return S.Get();
}

}

void ASaBootstrapGameMode::DrawSpeedFx()
{
    FSpeedFxState& S = State();
    UWorld* World = GetWorld();
    if (!S.bTried && World)
    {
        S.bTried = true;
        FParse::Value(SaCommandLine(), TEXT("SaSpeedFx="), S.ForceSpeed);
        UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/World/M_GtaSpeedFx.M_GtaSpeedFx"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Parent)
        {
            UE_LOG(LogSaSpeedFx, Warning, TEXT("SpeedFX: M_GtaSpeedFx is missing (tools/ue_speedfx_material.py); no speed blur."));
            return;
        }
        S.Material.Reset(UMaterialInstanceDynamic::Create(Parent, GetTransientPackage()));
    }
    if (S.Material.IsValid() && World && S.AddedTo.Get() != World)
    {
        S.AddedTo = World;
        int32 Volumes = 0;
        for (TActorIterator<APostProcessVolume> It(World); It; ++It)
        {
            It->Settings.AddBlendable(S.Material.Get(), 1.f);
            ++Volumes;
        }
        UE_LOG(LogSaSpeedFx, Display, TEXT("SpeedFX: added to %d post process volumes%s."), Volumes,
            S.ForceSpeed >= 0.f ? *FString::Printf(TEXT(", speed forced to %.2f"), S.ForceSpeed) : TEXT(""));
    }
    if (!S.Material.IsValid())
    {
        return;
    }
    // CPostEffects::Render's speed part (0x704D7B): the player's vehicle and its speed.
    sa::SpeedFxGate Gate;
    Gate.manualSpeed = S.ForceSpeed > 0.f ? S.ForceSpeed : 0.f;
    Gate.cutsceneRunning = CutsceneCameraActive();
    std::int32_t Look = 3; // LOOKING_DIRECTION_FORWARD
    if (PlayerInVehicle && Vehicle)
    {
        const sa::VehiclePhysicsState& P = Vehicle->Physics();
        Gate.inVehicle = true;
        switch (P.kind)
        {
        case sa::VehicleKind::Automobile: Gate.vehicleType = 0; break;
        case sa::VehicleKind::Heli: Gate.vehicleType = 3; break;
        case sa::VehicleKind::Plane: Gate.vehicleType = 4; break;
        case sa::VehicleKind::Boat: Gate.vehicleType = 5; break;
        case sa::VehicleKind::Bike: Gate.vehicleType = 9; break;
        case sa::VehicleKind::Bmx: Gate.vehicleType = 10; break;
        }
        Gate.moveSpeed = P.moveSpeed;
        Gate.forward = P.matrix.forward;
        Gate.playerSpeed = P.moveSpeed; // CWorld::FindPlayerSpeed: the vehicle's
        if (!S.bLoggedNitro)
        {
            S.bLoggedNitro = true;
            UE_LOG(LogSaSpeedFx, Display, TEXT("SpeedFX: the nitro's manual speed (NOS_INST, CAutomobile +0x8A4) is not ported; the car's speed drives the blur."));
        }
        if (VehicleSession)
        {
            Look = VehicleSession->Camera.State().directionWasLooking;
        }
    }
    const sa::SpeedFxCall Call = sa::SpeedFxForFrame(Gate);
    std::vector<sa::SpeedFxPass> Passes;
    if (Call.call)
    {
        // The front buffer's rectangle in Unreal's scene texture: the whole viewport (0, 0, 1, 1);
        // the exe's U2, V2 are the screen's share of its power-of-two raster, which scales the
        // shift to the same fraction of the screen.
        Passes = sa::SpeedFxPasses(Call.speed, Look, {0.f, 0.f, 1.f, 1.f}, [&S] { return S.Random.Next(); });
    }
    const int32 Count = FMath::Min(static_cast<int32>(Passes.size()), kMaxPasses);
    UMaterialInstanceDynamic* M = S.Material.Get();
    M->SetScalarParameterValue(TEXT("Count"), static_cast<float>(Count));
    M->SetScalarParameterValue(TEXT("Alpha"), static_cast<float>(sa::kSpeedFxAlpha) / 255.f);
    for (int32 I = 0; I < Count; ++I)
    {
        const std::array<float, 8>& Uv = Passes[static_cast<std::size_t>(I)].uv;
        M->SetVectorParameterValue(*FString::Printf(TEXT("A%d"), I), FLinearColor(Uv[0], Uv[1], Uv[2], Uv[3]));
        M->SetVectorParameterValue(*FString::Printf(TEXT("B%d"), I), FLinearColor(Uv[4], Uv[5], Uv[6], Uv[7]));
    }
    if (Count != S.LastCount)
    {
        S.LastCount = Count;
        UE_LOG(LogSaSpeedFx, Display, TEXT("SpeedFX: %d copies (speed %.3f, look %d)."), Count, Call.call ? Call.speed : 0.f, Look);
    }
}
