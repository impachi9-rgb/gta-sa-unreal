// The ped the player aims at with the mouse (CPlayerPed::Compute3rdPersonMouseTarget) and the
// health triangle above it (CPlayerPed::DrawTriangleForMouseRecruitPed, from Game::RenderEffects)
// in the bootstrap game mode (sa MouseTarget.h). What is not ported is logged once and listed in
// docs/notes/mouse-target.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"

#include "PedReactions.h"
#include "WeaponFire.h"
#include "SaRenderOnly.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaMouseTarget, Log, All);

namespace {

constexpr std::int32_t kPlayerId = -100; // the player's id in the shot world (SaBootstrapWeapons.cpp)

}

void ASaBootstrapGameMode::ComputePedMouseTarget(const sa::ShotCamera& Camera, std::int32_t Type, std::int32_t Skill)
{
    const sa::WeaponInfo* Std = WeaponTable.Get(Type);
    const sa::WeaponInfo* Info = WeaponTable.Get(Type, Skill);
    if (!Std || !Info)
    {
        return;
    }
    class FWorld final : public sa::MouseTargetWorld
    {
    public:
        FWorld(ASaBootstrapGameMode& InMode, const sa::ShotCamera& InCamera) : Mode(InMode), Camera(InCamera) {}
        ASaBootstrapGameMode& Mode;
        const sa::ShotCamera& Camera;
        std::int32_t LastHit{-1};

        ASaBootstrapGameMode::FAmbientPedPhysics* Physics(std::int32_t WorldId) const
        {
            const int32* Population = Mode.Streamed ? Mode.Streamed->AmbientPedWorldIds.Find(WorldId) : nullptr;
            const TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Found =
                Population ? Mode.Streamed->AmbientPeds.Find(*Population) : nullptr;
            return Found && *Found ? (*Found)->Physics.Get() : nullptr;
        }
        bool ProcessLineOfSight(const sa::Vector3& Source, const sa::Vector3& Target, std::int32_t& Entity) override
        {
            // CWorld::ProcessLineOfSight with the peds only (0x60B838): the ambient peds' bone
            // spheres; the in-car occupants are not in the line test's ped list here.
            sa::ColPoint Point;
            float Touch = 1.f;
            sa::ShotEntity Hit;
            const bool bHit = Mode.ShotHitsVehiclesAndPeds(sa::LineSegment{Source, Target}, Point, Touch, Hit, kPlayerId, false, false);
            LastHit = bHit ? Hit.id : -1;
            if (!bHit || Hit.kind != sa::ShotEntityKind::Ped)
            {
                return false;
            }
            Entity = Hit.id;
            return true;
        }
        bool IsAlive(std::int32_t Ped) override
        {
            const ASaBootstrapGameMode::FAmbientPedPhysics* P = Physics(Ped);
            return P && !P->bDead && P->State.pedState != 0x36 && P->State.pedState != 0x37;
        }
        bool IsInSeeingRange(std::int32_t Ped, const sa::Vector3& Position) override
        {
            const ASaBootstrapGameMode::FAmbientPedPhysics* P = Physics(Ped);
            return P && sa::IsInSeeingRange(P->State.matrix.position, P->State.matrix.forward,
                P->Intelligence.reaction.seeingRange, Position);
        }
        std::int32_t FirstPrimaryTaskType(std::int32_t Ped) override
        {
            // The port's peds keep one active task tree: its type stands for the first primary
            // task (the reaction to an aimed gun is a primary event response).
            const ASaBootstrapGameMode::FAmbientPedPhysics* P = Physics(Ped);
            return P ? P->Intelligence.ActiveTaskType() : -1;
        }
        // CPedGroups: an ambient ped is only ever in the player's group (SaBootstrapPlayerGroup.cpp).
        bool HasGroup(std::int32_t Ped) override { return InPlayersGroup(Ped); }
        bool InPlayersGroup(std::int32_t Ped) override
        {
            const int32* Population = Mode.Streamed ? Mode.Streamed->AmbientPedWorldIds.Find(Ped) : nullptr;
            return Population && Mode.IsPlayerGroupFollower(*Population);
        }
        void Find3rdPersonCamTargetVector(float Range, const sa::Vector3& Position, sa::Vector3& Source,
            sa::Vector3& Target) override
        {
            sa::Find3rdPersonCamTargetVector(Camera, Range, Position, Source, Target);
        }
    };
    FWorld World(*this, Camera);
    sa::MouseTargetInputs In;
    In.player = kPlayerId;
    In.useMouse3rdPerson = true;
    In.weaponIsNotMelee = Std->fire != sa::WeaponFire::Melee;
    In.weaponType = Type;
    In.targetRange = Info->targetRange;
    In.stdFireIsMelee = Std->fire == sa::WeaponFire::Melee;
    In.canAim = Info->Has(sa::weapon_flag::CanAim);
    In.playerPosition = PedPhysics.matrix.position;
    In.cameraSource = Camera.activeSource;
    In.cameraFront = Camera.activeFront;
    In.timeInMilliseconds = Timer.State().timeInMilliseconds;
    const std::int32_t Before = PedMouseTarget.ped;
    const sa::MouseTargetResult Result = sa::Compute3rdPersonMouseTarget(PedMouseTarget, In, World);
    // -SaPedAimAtPed (checks only): the crosshair's line tells the aim helper its offset.
    NoteAimShot(Result.lineSource, Result.lineTarget);
    static TSaPerRun<uint32> LastLineLog; // once a second of simulation: where the mouse line goes
    if (PedMouseTarget.ped == -1 && Timer.State().timeInMilliseconds - LastLineLog >= 1000u)
    {
        LastLineLog = Timer.State().timeInMilliseconds;
        UE_LOG(LogSaMouseTarget, Display, TEXT("Mouse target: none on the line %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f (range %.1f, the line meets %d, alive %d)."),
            Result.lineSource.x, Result.lineSource.y, Result.lineSource.z, Result.lineTarget.x, Result.lineTarget.y,
            Result.lineTarget.z, In.targetRange, World.LastHit, World.LastHit != -1 && World.IsAlive(World.LastHit));
    }
    if (PedMouseTarget.ped != Before)
    {
        UE_LOG(LogSaMouseTarget, Display, TEXT("Mouse target: ped %d (was %d)."), PedMouseTarget.ped, Before);
    }
    if (Result.aimEventToPed)
    {
        if (const int32* Population = Streamed ? Streamed->AmbientPedWorldIds.Find(PedMouseTarget.ped) : nullptr)
        {
            PedGunAimedEvent(*Population);
        }
    }
    if (Result.say && Audio)
    {
        // 0x60B96D: the player's CPed::Say(CTX_GLOBAL_PULL_GUN) at the ped he aims at.
        Audio->PlayerSay(sa::speech_context::kPullGun);
    }
}

void ASaBootstrapGameMode::DrawPedMouseTarget()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    const ASaBootstrapGameMode::FAmbientPedPhysics* Target = nullptr;
    if (PedMouseTarget.ped != -1 && Streamed)
    {
        const int32* Population = Streamed->AmbientPedWorldIds.Find(PedMouseTarget.ped);
        const TUniquePtr<FStreamedState::FAmbientPed>* Found = Population ? Streamed->AmbientPeds.Find(*Population) : nullptr;
        Target = Found && *Found ? (*Found)->Physics.Get() : nullptr;
        if (!Target)
        {
            PedMouseTarget.ped = -1; // the ped left the world (CEntity::CleanUpOldReference)
        }
    }
    if (!Target && !MouseTargetMesh.IsValid())
    {
        return;
    }
    if (!MouseTargetWhite.IsValid())
    {
        // RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr): an untextured triangle, drawn
        // here with a white texel through the particle material.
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
            UE_LOG(LogSaMouseTarget, Warning, TEXT("Mouse target: no particle material; the triangle is not drawn."));
        }
        return;
    }
    if (!MouseTargetMesh.IsValid())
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
        MouseTargetActor = Actor;
        MouseTargetMesh = Component;
    }
    UProceduralMeshComponent* Component = MouseTargetMesh.Get();
    Component->ClearAllMeshSections();
    if (!Target)
    {
        return;
    }
    // TheCamera's matrix as drawn: its right row (the sign does not change the triangle) and
    // its position.
    sa::MouseTargetTriangleInputs In;
    In.health = Target->State.health;
    In.maxHealth = Target->State.maxHealth;
    In.pedType = Target->State.pedType;
    In.pedPosition = Target->State.matrix.position;
    In.playerPosition = PedPhysics.matrix.position;
    const sa::Vector3 F = DrawnCameraForward, U = DrawnCameraUp;
    sa::Vector3 Right{F.y * U.z - F.z * U.y, F.z * U.x - F.x * U.z, F.x * U.y - F.y * U.x};
    const float Length = std::sqrt(Right.x * Right.x + Right.y * Right.y + Right.z * Right.z);
    if (Length > 0.f)
    {
        Right = {Right.x / Length, Right.y / Length, Right.z / Length};
    }
    In.cameraRight = Right;
    In.cameraPosition = DrawnCameraPosition;
    const sa::MouseTargetTriangle Triangle = sa::MouseTargetTriangleFor(In);
    TArray<FVector> Positions;
    TArray<FVector2D> Uvs, Night0, Night1;
    TArray<FLinearColor> Colours;
    for (int32 I = 0; I < 3; ++I)
    {
        const sa::Vector3& V = Triangle.vertices[I];
        const uint32 Argb = Triangle.argb[I];
        const FColor Bytes(static_cast<uint8>(Argb >> 16), static_cast<uint8>(Argb >> 8), static_cast<uint8>(Argb),
            static_cast<uint8>(Argb >> 24));
        Positions.Add(FVector((V.x - GtaOrigin.x) * 100.0, -(V.y - GtaOrigin.y) * 100.0, (V.z - GtaOrigin.z) * 100.0));
        Uvs.Add(FVector2D(0.5, 0.5));
        Colours.Add(FLinearColor::FromSRGBColor(Bytes));
        Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
        Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
    }
    // RwIm3DRenderIndexedPrimitive(TRILIST, {0, 1, 2}) with culling off: both windings.
    const TArray<int32> Triangles{0, 1, 2, 0, 2, 1};
    Component->CreateMeshSection_LinearColor(0, Positions, Triangles, TArray<FVector>(), Uvs, Night0, Night1,
        TArray<FVector2D>(), Colours, TArray<FProcMeshTangent>(), false);
    Component->SetMaterial(0, Material);
}
