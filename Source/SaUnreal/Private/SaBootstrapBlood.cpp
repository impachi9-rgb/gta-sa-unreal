// Blood (docs/notes/blood.ru.md): Fx_c::AddBlood (Blood.h) for the bullets and the fists that hit a
// ped, the pool CTaskSimpleDead leaves under a dead ambient ped, and CShadows' permanent and static
// lists that keep the stains on the ground. The particles go to the FX manager's static prt_blood
// system (SaBootstrapExplosions.cpp); the stains are drawn as quads with bloodpool_64.
#include "SaBootstrapGameMode.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "SaRenderOnly.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaBlood, Log, All);

void ASaBootstrapGameMode::AddBlood(const sa::Vector3& Point, const sa::Vector3& Direction, int32 Count, float Brightness,
    const TCHAR* Source)
{
    sa::BloodWorld World;
    World.camera = DrawnCameraPosition; // TheCamera.GetPosition() of the last drawn frame
    World.timeInMilliseconds = Timer.State().timeInMilliseconds;
    World.rand = [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); };
    World.addParticle = [this](const sa::Vector3& At, const sa::Vector3& Velocity, const sa::fx::ParticleMult& Mult,
        float Bright) { AddBloodParticle(At, Velocity, Mult, Bright); };
    World.shadows = &BloodPermanentShadows;
    const uint32 ParticlesBefore = BloodParticles;
    const uint32 PoolsBefore = BloodFx.bloodPoolsCount;
    sa::AddBlood(BloodFx, Point, Direction, Count, Brightness, World);
    ++BloodCalls;
    const uint32 Which = BloodFx.bloodPoolsCount & 7u;
    UE_LOG(LogSaBlood, Display, TEXT("Blood: %s at %.2f, %.2f, %.2f, %d asked, %u particles%s."), Source, Point.x, Point.y,
        Point.z, Count, BloodParticles - ParticlesBefore,
        BloodFx.bloodPoolsCount == PoolsBefore ? TEXT(" (out of the camera's 25 m)")
            : Which == 2 || Which == 5 ? TEXT(", a stain on the ground") : TEXT(""));
}

void ASaBootstrapGameMode::StartDeadPedBlood(int32 PopulationId)
{
    // CTaskSimpleDead (CEventDeath's response): m_nDeathTimeMS is the time of the death.
    sa::DeadPedBlood Task;
    Task.deathTime = Timer.State().timeInMilliseconds;
    DeadPedBloods.Add(PopulationId, Task);
}

void ASaBootstrapGameMode::StepBlood()
{
    if (!BloodStaticShadows.generatePolys)
    {
        // CShadows::GeneratePolysForStaticShadow: the buildings' polygons under the shadow. Here the
        // first ground below its centre, within zDistance; its height is kept for the drawing.
        BloodStaticShadows.generatePolys = [this](std::int32_t Slot, const sa::StaticShadowStore& Shadow)
        {
            // FindGroundZFor3DCoord's line, keeping the hit: its CColLighting byte is the one
            // CastShadowSectorList stores in the shadow (m_nDayNightIntensity) for
            // AffectColourWithLighting.
            sa::ColPoint Hit;
            std::int32_t Entity = -1;
            const bool bFound = Collision.ProcessVerticalLine(
                {Shadow.position.x, Shadow.position.y, Shadow.position.z + 0.5f}, -1000.0f, Hit, Entity, false, nullptr);
            const float Ground = bFound ? Hit.point.z : 0.0f;
            if (!bFound || Ground < Shadow.position.z - Shadow.zDistance)
            {
                return false;
            }
            BloodStainGroundZ[Slot] = Ground;
            BloodStainLighting[Slot] = Hit.lightingB;
            return true;
        };
    }
    const sa::TimerState& Time = Timer.State();
    // CShadows::UpdateStaticShadows after the last frame was drawn.
    BloodStaticShadows.Update(Time.timeInMilliseconds);
    // CPed::ProcessControl of the dead ambient peds: CTaskSimpleDead::ProcessPed's pool.
    if (Streamed)
    {
        for (auto It = DeadPedBloods.CreateIterator(); It; ++It)
        {
            TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(It.Key());
            if (!Found || !*Found || !(*Found)->Physics)
            {
                It.RemoveCurrent(); // CPopulation removed the body
                continue;
            }
            const sa::PedPhysicsState& Ped = (*Found)->Physics->State;
            const bool bWasDone = It.Value().poolDone;
            sa::ProcessDeadPedBlood(It.Value(), 0x20000u + static_cast<std::uint64_t>(It.Key()), Ped.matrix.position,
                Time.timeInMilliseconds, Time.previousTimeInMilliseconds, true,
                [this](const sa::Vector3& At, float& Level) { return WaterLoaded && Water.GetWaterLevelNoWaves(At, Level); },
                BloodPermanentShadows, DrawnCameraPosition, BloodStaticShadows);
            // The same CTaskSimpleDead::ProcessPed: the peds around the body step in its pool.
            MarkFootprintsAroundBody(It.Key(), It.Value(), Ped);
            if (!bWasDone && It.Value().poolDone)
            {
                UE_LOG(LogSaBlood, Display, TEXT("Blood: pool under ambient ped %d at %.2f, %.2f, %.2f is down (%u ms after the death)."),
                    It.Key(), Ped.matrix.position.x, Ped.matrix.position.y, Ped.matrix.position.z,
                    Time.timeInMilliseconds - It.Value().deathTime);
            }
            else if (!DeadPedPoolsLogged.Contains(It.Key()) && Time.timeInMilliseconds - It.Value().deathTime > 2000u)
            {
                DeadPedPoolsLogged.Add(It.Key());
                UE_LOG(LogSaBlood, Display, TEXT("Blood: pool under ambient ped %d starts growing at %.2f, %.2f, %.2f."), It.Key(),
                    Ped.matrix.position.x, Ped.matrix.position.y, Ped.matrix.position.z);
            }
        }
    }
    StepHeadlessPeds();
    // CGame::Process: CShadows::UpdatePermanentShadows.
    BloodPermanentShadows.Update(Time.timeInMilliseconds, DrawnCameraPosition, BloodStaticShadows);
}

// CShadows::RenderStaticShadows for the stains: a quad on the ground at the shadow's axes, 6 cm
// above it, with the colour lit by the ground's collision lighting and the intensity as alpha
// (the executable clips the buildings' polygons under it; see the note).
void ASaBootstrapGameMode::DrawBlood()
{
    UWorld* World = GetWorld();
    UMaterialInterface* Material = nullptr;
    bool bAny = false;
    for (const sa::StaticShadows::Slot& Slot : BloodStaticShadows.slots)
    {
        bAny |= Slot.used && Slot.shadow.texture == sa::shadow_texture::BloodPool;
    }
    if (!World || (!bAny && !BloodStainMesh.IsValid()))
    {
        return;
    }
    Material = BloodPoolMaterial();
    if (!Material)
    {
        return;
    }
    if (!BloodStainMesh.IsValid())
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
        BloodStainActor = Actor;
        BloodStainMesh = Component;
    }
    TArray<FVector> Positions;
    TArray<int32> Triangles;
    TArray<FVector2D> Uvs, Night0, Night1;
    TArray<FLinearColor> Colours;
    for (int32 I = 0; I < sa::StaticShadows::kCount; ++I)
    {
        const sa::StaticShadows::Slot& Slot = BloodStaticShadows.slots[I];
        const sa::StaticShadowStore& S = Slot.shadow;
        if (!Slot.used || S.texture != sa::shadow_texture::BloodPool)
        {
            continue;
        }
        const float Z = BloodStainGroundZ[I] + 0.06f; // 0x859934
        const float Fx = S.frontX * S.scale, Fy = S.frontY * S.scale, Sx = S.sideX * S.scale, Sy = S.sideY * S.scale;
        const sa::Vector3 Corners[4] = {
            {S.position.x - Fx - Sx, S.position.y - Fy - Sy, Z}, {S.position.x + Fx - Sx, S.position.y + Fy - Sy, Z},
            {S.position.x + Fx + Sx, S.position.y + Fy + Sy, Z}, {S.position.x - Fx + Sx, S.position.y - Fy + Sy, Z}};
        static const FVector2D Uv[4] = {FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)};
        // CShadows::RenderStaticShadows: the colour lit by the polygons' lighting (0x70841F).
        std::uint8_t Red, Green, Blue;
        sa::AffectColourWithLighting(S.type, BloodStainLighting[I], DNBalance, S.red, S.green, S.blue, Red, Green, Blue);
        const FColor Bytes(Red, Green, Blue, static_cast<uint8>(FMath::Clamp<int32>(S.intensity, 0, 255)));
        const FLinearColor Day = FLinearColor::FromSRGBColor(Bytes);
        const int32 First = Positions.Num();
        for (int32 Corner = 0; Corner < 4; ++Corner)
        {
            const sa::Vector3& P = Corners[Corner];
            Positions.Add(FVector((P.x - GtaOrigin.x) * 100.0, -(P.y - GtaOrigin.y) * 100.0, (P.z - GtaOrigin.z) * 100.0));
            Uvs.Add(Uv[Corner]);
            Colours.Add(Day);
            Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
            Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        }
        Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3,
                          First, First + 2, First + 1, First, First + 3, First + 2});
    }
    UProceduralMeshComponent* Component = BloodStainMesh.Get();
    Component->ClearAllMeshSections();
    if (Positions.Num() > 0)
    {
        Component->CreateMeshSection_LinearColor(0, Positions, Triangles, TArray<FVector>(), Uvs, Night0, Night1,
            TArray<FVector2D>(), Colours, TArray<FProcMeshTangent>(), false);
        Component->SetMaterial(0, Material);
    }
}
