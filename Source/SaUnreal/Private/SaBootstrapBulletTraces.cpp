// CBulletTraces on the game mode (BulletTraces.h, docs/notes/bullet-traces.ru.md, bug 319):
// CWeapon::DoBulletImpact's AddTrace (0x726AF0) of every instant-hit shot, the player's and the
// script peds', with the bullet-pass sound it reports to CAudioEngine; CSpecialFX::Update's
// Update (0x723FB0) once a 30 FPS frame; CSpecialFX::Render's Render (0x723C10) every frame as
// one untextured, alpha-blended mesh of all the traces.
#include "SaBootstrapGameMode.h"

#include "Engine/Texture2D.h"
#include "ProceduralMeshComponent.h"
#include "SaAudio.h"
#include "SaRenderOnly.h"
#include "SaScenarioSequence.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaBulletTraces, Log, All);

namespace
{
sa::Vector3 CrossOf(const sa::Vector3& A, const sa::Vector3& B)
{
    return {A.y * B.z - A.z * B.y, A.z * B.x - A.x * B.z, A.x * B.y - A.y * B.x};
}
}

void ASaBootstrapGameMode::AddShotTrace(const sa::Vector3& Start, const sa::Vector3& End, bool bPlayerFirer)
{
    // TheCamera as AddTrace reads it: its position and m_mCameraMatrix's right, forward and up
    // rows, here the camera drawn last (right = forward x up).
    sa::BulletTraceCamera Camera;
    Camera.position = DrawnCameraPosition;
    Camera.forward = DrawnCameraForward;
    Camera.up = DrawnCameraUp;
    sa::Vector3 Right = CrossOf(DrawnCameraForward, DrawnCameraUp);
    const float Length = std::sqrt(Right.x * Right.x + Right.y * Right.y + Right.z * Right.z);
    if (Length > 0.f)
    {
        Right = {Right.x / Length, Right.y / Length, Right.z / Length};
    }
    Camera.right = Right;
    // The firer is the player's ped (a ped firer reaches DoBulletImpact here); the speed is that
    // of FindPlayerVehicle, or of the player's ped without one.
    sa::BulletTraceFirer Firer;
    Firer.playerOrPlayerVehicle = bPlayerFirer;
    Firer.activeCameraMode = static_cast<std::int16_t>(PedCameraMode);
    Firer.playerMoveSpeed = PlayerInVehicle && Vehicle ? Vehicle->Physics().moveSpeed : PedPhysics.moveSpeed;
    const int32 Before = BulletTraceState.Alive();
    const sa::BulletTraceSound Sound = BulletTraceState.AddTrace(Start, End, Firer, Timer.State().timeInMilliseconds, Camera,
        [this] { return static_cast<std::int32_t>(Random.Next()); });
    const bool bAdded = BulletTraceState.Alive() > Before;
    BulletTracesAdded += bAdded ? 1 : 0;
    if (Sound.event >= 0)
    {
        // CAudioEngine::ReportFrontendAudioEvent(event, volume, 1.0) (0x723B84).
        ++BulletPassSounds;
        if (Audio && Audio->Initialised())
        {
            Audio->Core().ReportFrontendAudioEvent(Sound.event, Sound.volume, 1.f);
        }
    }
    UE_LOG(LogSaBulletTraces, Display, TEXT("Bullet traces: %s shot %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f: trace %s (%d alive)%s."),
        bPlayerFirer ? TEXT("the player's") : TEXT("a ped's"), Start.x, Start.y, Start.z, End.x, End.y, End.z,
        bAdded ? TEXT("added") : TEXT("not added"), BulletTraceState.Alive(),
        Sound.event >= 0 ? *FString::Printf(TEXT(", bullet-pass sound %d at %.1f dB"), Sound.event, Sound.volume) : TEXT(""));
}

void ASaBootstrapGameMode::StepBulletTraces()
{
    // CSpecialFX::Update (0x726AA0) -> CBulletTraces::Update.
    BulletTraceState.Update(Timer.State().timeInMilliseconds);
}

void ASaBootstrapGameMode::DrawBulletTraces(float Alpha)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    if (BulletTraceState.Alive() == 0 && !BulletTraceMesh.IsValid())
    {
        return;
    }
    if (!MouseTargetWhite.IsValid())
    {
        // rwRENDERSTATETEXTURERASTER nullptr: a white texel through the particle material, as the
        // mouse target triangle draws (SaBootstrapMouseTarget.cpp).
        UTexture2D* White = UTexture2D::CreateTransient(1, 1, PF_B8G8R8A8);
        uint8* Pixel = static_cast<uint8*>(White->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
        Pixel[0] = Pixel[1] = Pixel[2] = Pixel[3] = 255;
        White->GetPlatformData()->Mips[0].BulkData.Unlock();
        White->UpdateResource();
        MouseTargetWhite.Reset(White);
    }
    UMaterialInterface* Material = FxAlphaMaterial(MouseTargetWhite.Get());
    if (!Material)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaBulletTraces, Warning, TEXT("Bullet traces: no particle material; the traces are not drawn."));
        }
        return;
    }
    if (!BulletTraceMesh.IsValid())
    {
        AActor* Actor = World->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(Actor);
        Component->SetupAttachment(Root);
        SaRenderOnly(*Component);
        Component->RegisterComponent();
        Component->SetCastShadow(false);
        BulletTraceActor = Actor;
        BulletTraceMesh = Component;
    }
    UProceduralMeshComponent* Component = BulletTraceMesh.Get();
    Component->ClearAllMeshSections();
    // The clock between the last two steps, as the world is drawn.
    const sa::TimerState& StepClock = Timer.State();
    const uint32 Previous = StepClock.previousTimeInMilliseconds;
    const uint32 NowMs = Previous + static_cast<uint32>(static_cast<float>(StepClock.timeInMilliseconds - Previous) * Alpha);
    TArray<FVector> Positions;
    TArray<FVector2D> Uvs, Night0, Night1;
    TArray<FLinearColor> Colours;
    TArray<int32> Triangles;
    for (const sa::BulletTrace& Trace : BulletTraceState.traces)
    {
        // Update runs before Render in every exe frame: a trace past its lifetime is never drawn.
        if (!Trace.existent || NowMs - Trace.createdMs >= Trace.lifetimeMs)
        {
            continue;
        }
        const sa::BulletTraceVertices V = sa::BulletTraceGeometry(Trace, DrawnCameraPosition, NowMs);
        const int32 Base = Positions.Num();
        for (int32 I = 0; I < 6; ++I)
        {
            const sa::Vector3& P = V.positions[I];
            const uint32 Argb = V.argb[I];
            const FColor Bytes(static_cast<uint8>(Argb >> 16), static_cast<uint8>(Argb >> 8), static_cast<uint8>(Argb),
                static_cast<uint8>(Argb >> 24));
            Positions.Add(FVector((P.x - GtaOrigin.x) * 100.0, -(P.y - GtaOrigin.y) * 100.0, (P.z - GtaOrigin.z) * 100.0));
            Uvs.Add(FVector2D(0.5, 0.5));
            Colours.Add(FLinearColor::FromSRGBColor(Bytes));
            Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
            Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        }
        // Culling off (rwRENDERSTATECULLMODE 1): both windings of each triangle.
        for (int32 I = 0; I < 12; I += 3)
        {
            const int32 A = Base + sa::kBulletTraceIndices[I], B = Base + sa::kBulletTraceIndices[I + 1],
                        C = Base + sa::kBulletTraceIndices[I + 2];
            Triangles.Append({A, B, C, A, C, B});
        }
    }
    if (Positions.Num() == 0)
    {
        return;
    }
    Component->CreateMeshSection_LinearColor(0, Positions, Triangles, TArray<FVector>(), Uvs, Night0, Night1,
        TArray<FVector2D>(), Colours, TArray<FProcMeshTangent>(), false);
    Component->SetMaterial(0, Material);
}
