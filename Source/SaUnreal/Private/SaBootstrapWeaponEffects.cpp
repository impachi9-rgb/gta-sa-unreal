// Thrown, area-effect and first-person weapons in the game (bug 31; docs/notes/projectiles.ru.md,
// area-effect.ru.md, sniper-camera.ru.md). The core runs the executable's code:
// CTaskSimpleThrowProjectile and the thrown CWeapon::FireProjectile (ThrowProjectile.h),
// CProjectileInfo::AddProjectile / Update for the thrown types (Projectile.h), CShotInfo and
// CWeapon::FireAreaEffect (ShotInfo.h), the first-person cameras (FirstPersonCamera.h). This file
// feeds them from the bootstrap's ped, pad and worlds: a thrown projectile is a CObject of the
// object physics (PedPhysicsWorld, the collision world) with the weapon model drawn on it; its
// explosion and the fires go through SaBootstrapExplosions.cpp. Particle effects are the FX
// session's: this file only logs the effect events (flamethrower, extinguisher, spray, steam).
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"

#include "FirstPersonCamera.h"
#include "ObjectData.h"
#include "Projectile.h"
#include "ShotInfo.h"
#include "ThrowProjectile.h"
#include "SaRenderOnly.h"

#include <bit>
#include <cmath>
#include <unordered_map>

DEFINE_LOG_CATEGORY_STATIC(LogSaWeaponEffects, Log, All);

namespace {

constexpr int32 kBoneRightHand = 24; // BONE_R_HAND (ped node 6)
constexpr int32 kBoneHead = 5;       // BONE_HEAD
constexpr std::int32_t kMaxProjectiles = 32; // gaProjectileInfo

bool IsThrownType(std::int32_t Type) { return Type == 16 || Type == 17 || Type == 18 || Type == 39; }

// A GTA matrix (rows right, forward, up, position) as an Unreal transform of vertices given in
// Unreal model space (x, -y, z) * 100: the mirror on both sides keeps it a rotation.
FTransform UnrealTransform(const sa::Matrix& M)
{
    const FVector X(M.right.x, -M.right.y, M.right.z);
    const FVector Y(-M.forward.x, M.forward.y, -M.forward.z);
    const FVector Z(M.up.x, -M.up.y, M.up.z);
    const FMatrix R(FPlane(X, 0.0), FPlane(Y, 0.0), FPlane(Z, 0.0), FPlane(0.0, 0.0, 0.0, 1.0));
    FTransform T(R);
    T.SetTranslation(FVector(M.position.x, -M.position.y, M.position.z) * 100.0);
    return T;
}

}

struct ASaBootstrapGameMode::FWeaponEffectsHost
{
    explicit FWeaponEffectsHost(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    ASaBootstrapGameMode& Mode;
    sa::ShotInfos Shots;                  // CShotInfo's hundred shots
    sa::FirstPersonState FirstPerson;     // the first-person cameras' statics
    std::unordered_map<std::string, sa::PedObjectInfo> ObjectData; // data/object.dat
    bool bObjectDataLoaded{};
    int32 ColModel{-1};                   // CTempColModels::ms_colModelWeapon with AddProjectile's sphere
    TSet<FString> Logged;

    // One gaProjectileInfo slot and its CObject.
    struct FProjectile
    {
        int32 Entity{-1};                 // the collision world's object (and PedPhysicsWorld's)
        int32 Model{-1};
        int32 Creator{-1};
        sa::projectile::ThrownState State;
        sa::Matrix Previous, Current;     // the object's matrix at the last two steps
        TWeakObjectPtr<UProceduralMeshComponent> Mesh;
    };
    TArray<FProjectile> Projectiles;
    TWeakObjectPtr<AActor> MeshOwner;

    void Once(const FString& Key, const FString& Text)
    {
        if (!Logged.Contains(Key))
        {
            Logged.Add(Key);
            UE_LOG(LogSaWeaponEffects, Display, TEXT("%s"), *Text);
        }
    }

    void LoadObjectData()
    {
        if (bObjectDataLoaded)
        {
            return;
        }
        bObjectDataLoaded = true;
        // The content root is the weapons directory's parent (content/weapons/<model>.glb).
        FString Root;
        for (const TPair<int32, FString>& Pair : Mode.WeaponModelPaths)
        {
            Root = FPaths::GetPath(FPaths::GetPath(Pair.Value));
            break;
        }
        FString Text;
        if (!Root.IsEmpty() && FFileHelper::LoadFileToString(Text, *FPaths::Combine(Root, TEXT("data"), TEXT("object.dat"))))
        {
            ObjectData = sa::LoadObjectData(TCHAR_TO_UTF8(*Text));
        }
    }

    // CTempColModels::ms_colModelWeapon (box +-0.25, bound sphere 0.25 at the origin) after
    // AddProjectile has given it one sphere of 0.75 of the bound radius, surface 0x38 (0x738428).
    int32 ProjectileColModel()
    {
        if (ColModel < 0)
        {
            sa::ColModel Model;
            Model.boxMin = {-0.25f, -0.25f, -0.25f};
            Model.boxMax = {0.25f, 0.25f, 0.25f};
            Model.sphereCentre = {0.f, 0.f, 0.f};
            Model.sphereRadius = 0.25f;
            sa::ColSphere Sphere;
            Sphere.centre = {0.f, 0.f, 0.f};
            Sphere.radius = 0.25f * 0.75f;
            Sphere.surface.material = 0x38;
            Sphere.surface.flag = 0; // the piece
            Sphere.surface.light = 0xFF;
            Model.spheres.push_back(Sphere);
            ColModel = Mode.Collision.AddModel(std::move(Model));
        }
        return ColModel;
    }
};

ASaBootstrapGameMode::FWeaponEffectsHost& ASaBootstrapGameMode::WeaponEffectsHost()
{
    if (!WeaponEffects)
    {
        WeaponEffects = MakeShared<FWeaponEffectsHost>(*this);
    }
    return *WeaponEffects;
}

// ---- thrown weapons ----------------------------------------------------------------------------

// The task's calls: the right hand's point and CWeapon::Fire.
class FSaThrowHost final : public sa::ThrowProjectileHost
{
public:
    explicit FSaThrowHost(ASaBootstrapGameMode& InMode) : Mode(InMode) {}
    sa::Vector3 RightHandPoint(const sa::Vector3& Offset) override
    {
        const FVector P = Mode.PedLocalToWorld(Mode.PedStepFrame(kBoneRightHand).TransformPosition(FVector(Offset.x, Offset.y, Offset.z)));
        return {static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
    }
    void Fire(const sa::Vector3& Point, const sa::Vector3* Target) override { Mode.FirePedThrown(Point, Target); }

private:
    ASaBootstrapGameMode& Mode;
};

bool ASaBootstrapGameMode::UpdatePedThrow(bool OnFoot)
{
    const sa::Weapon& Active = PedWeaponSlots.Active();
    const sa::WeaponInfo* Std = WeaponTable.Get(Active.type);
    if (!Std || Std->fire != sa::WeaponFire::Projectile || !IsThrownType(Active.type))
    {
        AbortPedThrow();
        return false;
    }
    if (!EnsurePedAnimGroup(Std->animGroup))
    {
        return true; // without the grenade clips the task cannot run (the exe streams them with the model)
    }
    const uint32 Now = Timer.State().timeInMilliseconds;
    if (OnFoot && !PedIntelligence->Dying())
    {
        // CTaskSimplePlayerOnFoot::ProcessPlayerWeapon, the thrown weapons (0x686360).
        sa::PlayerThrowInputs In;
        // CPad::GetWeapon(player) / WeaponJustDown(player) (0x540180, 0x540250).
        In.padWeapon = PedPad.GetWeapon(PlayerWeaponPed()) != 0;
        In.padWeaponJustDown = PedPad.WeaponJustDown(PlayerWeaponPed());
        In.otherSecondaryTask = PedGunTask != nullptr || PedFightTask != nullptr;
        In.nowMs = Now;
        const bool Had = PedThrowTask != nullptr;
        const sa::PlayerThrowOutputs Out = sa::ProcessPlayerThrow(PedWeaponSlots, PedPhysics.moveState == 7, PedThrowTask, In);
        if (Out.abortOther)
        {
            AbortPedGun();
        }
        if (!Had && PedThrowTask)
        {
            UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: throw task starts, %hs."), sa::WeaponInfoTable::WeaponName(Active.type));
        }
        if (Out.released && PedThrowTask && PedThrowTask->started)
        {
            UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: throw released after %u ms."), PedThrowTask->startTime);
        }
    }
    if (PedThrowTask)
    {
        // CTaskManager::ManageTasks: the secondary attack task, deleted when it finishes.
        sa::ThrowPed Ped{PedClump, PedWeaponSlots, PedPhysics.matrix.position, true};
        FSaThrowHost Host(*this);
        const int32 Clip = PedThrowTask->anim ? PedThrowTask->anim->animId : -1;
        if (PedThrowTask->ProcessPed(Ped, PedAnims, WeaponTable, Now, Host))
        {
            PedThrowTask.reset();
            UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: throw task ends."));
        }
        else if (PedThrowTask->anim && PedThrowTask->anim->animId != Clip)
        {
            UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: throw clip 0x%X."), PedThrowTask->anim->animId);
        }
    }
    return true;
}

void ASaBootstrapGameMode::AbortPedThrow()
{
    if (PedThrowTask)
    {
        PedThrowTask->MakeAbortable(2, false);
        PedThrowTask.reset();
    }
}

// CWeapon::Fire's paths for a thrown weapon: FireProjectile (0x741360).
class FSaThrownPaths final : public sa::WeaponFirePaths
{
public:
    TFunction<bool(float)> Thrown;
    bool InstantHit() override { return false; }
    bool Projectile(float Force) override { return Thrown(Force); }
};

class FSaThrownWorld final : public sa::ThrownFireWorld
{
public:
    explicit FSaThrownWorld(ASaBootstrapGameMode& InMode) : Mode(InMode) {}
    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To) override
    {
        // Buildings, vehicles, objects; no peds, no dummies (the collision world's line test).
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.vehicles = true;
        Query.objects = true;
        sa::ColPoint Point;
        std::int32_t Hit = -1;
        return !Mode.Collision.ProcessLineOfSight(From, To, Point, Hit, Query);
    }
    bool SphereHitsPed(const sa::Vector3& Point, float Radius) override
    {
        // TestSphereAgainstWorld over the peds only: the ambient peds of the world.
        if (!Mode.PedPhysicsWorld)
        {
            return false;
        }
        for (sa::PedPhysicsState* Ped : Mode.PedPhysicsWorld->Peds())
        {
            if (Ped && Ped != &Mode.PedPhysics)
            {
                const sa::Vector3& P = Ped->matrix.position;
                const float Dx = P.x - Point.x, Dy = P.y - Point.y, Dz = P.z - Point.z;
                if (Dx * Dx + Dy * Dy + Dz * Dz < (Radius + 1.0f) * (Radius + 1.0f))
                {
                    return true; // the ped's spheres are not walked: a metre around its centre
                }
            }
        }
        return false;
    }

private:
    ASaBootstrapGameMode& Mode;
};

void ASaBootstrapGameMode::FirePedThrown(const sa::Vector3& Point, const sa::Vector3* Target)
{
    sa::Weapon& Active = PedWeaponSlots.Active();
    const int32 Type = Active.type;
    FWeaponEffectsHost& Host = WeaponEffectsHost();
    const uint32 Now = Timer.State().timeInMilliseconds;
    FSaThrownPaths Paths;
    sa::ThrownFireResult Result;
    Paths.Thrown = [&](float Force)
    {
        sa::Vector3 Origin = Point;
        FSaThrownWorld World(*this);
        Result = sa::FireThrownProjectile(Type, PedPhysics.matrix.position, PedPhysics.matrix.forward, Origin, Force, World);
        return true;
    };
    sa::WeaponFireTarget FireTarget;
    FireTarget.position = Target != nullptr;
    if (Target)
    {
        const sa::Vector3& P = PedPhysics.matrix.position;
        const float Dx = Target->x - P.x, Dy = Target->y - P.y, Dz = Target->z - P.z;
        FireTarget.positionDistance = std::sqrt(Dx * Dx + Dy * Dy + Dz * Dz);
    }
    FireTarget.attackButtonCounter = PedWeaponSlots.attackButtonCounter;
    FireTarget.infiniteAmmoCheat = CheatActive(sa::cheat::InfiniteAmmo);
    sa::WeaponEvents Events;
    const sa::WeaponClock FireClock{Now, Timer.State().previousTimeInMilliseconds};
    if (!Active.Fire(WeaponTable, PedWeaponOwner(Type), FireClock, Paths, FireTarget, Events))
    {
        return;
    }
    PedWeaponAudio(Events);
    if (Events.statIncrement >= 0)
    {
        IncrementPlayerStat(Events.statIncrement, 1.f);
    }
    if (Events.giveDetonator)
    {
        Host.Once(TEXT("detonator"), TEXT("Weapons: the satchel's detonator (GiveWeapon 40, CWorld::UseDetonator) is not ported."));
    }
    const sa::Vector3& P = Result.position;
    switch (Result.kind)
    {
    case sa::ThrownFireResult::Kind::Added:
    {
        // CProjectileInfo::AddProjectile (0x737C80), the thrown branch of the core, then the object.
        sa::projectile::Creator Creator;
        Creator.hasMatrix = true;
        Creator.matrix = PedPhysics.matrix;
        Creator.entityType = 3;
        Creator.modelIndex = 0; // CJ's model is not 0x195
        Creator.moveSpeed = PedPhysics.moveSpeed;
        sa::projectile::Launch Launch;
        if (!sa::projectile::ThrownLaunch(Creator, Type, P, Result.force, Now, Launch))
        {
            return;
        }
        if (Host.Projectiles.Num() >= kMaxProjectiles)
        {
            UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: %hs not added, all 32 projectile slots in use."), sa::WeaponInfoTable::WeaponName(Type));
            return;
        }
        const sa::WeaponInfo* Std = WeaponTable.Get(Type);
        const int32 Model = Std ? Std->modelId1 : -1;
        Launch.matrix.position = P;
        if (!PedPhysicsWorld)
        {
            return;
        }
        const int32 Entity = Collision.AddObject({Host.ProjectileColModel(), Launch.matrix, true});
        Host.LoadObjectData();
        const FString* Path = WeaponModelPaths.Find(Model);
        const std::string Name = Path ? std::string(TCHAR_TO_UTF8(*FPaths::GetBaseFilename(*Path).ToLower())) : std::string();
        const auto Row = Host.ObjectData.find(Name);
        sa::ColModel ObjectModel; // MakePedPhysicsObject reads the bound box only
        ObjectModel.boxMin = {-0.25f, -0.25f, -0.25f};
        ObjectModel.boxMax = {0.25f, 0.25f, 0.25f};
        ObjectModel.sphereRadius = 0.25f;
        sa::PedPhysicsObject Object = sa::MakePedPhysicsObject(Model, Row != Host.ObjectData.end() ? &Row->second : nullptr, ObjectModel);
        Object.entityFlags &= ~sa::PedEntityFlag::kIsStatic;
        Object.physicalFlags = (Object.physicalFlags & ~sa::PedPhysicalFlag::kApplyGravity) |
            (Launch.usesGravity ? sa::PedPhysicalFlag::kApplyGravity : 0u) | 0x10000000u;
        Object.moveSpeed = Launch.moveSpeed;
        Object.elasticity = Launch.elasticity;
        Object.entityIgnoredCollision = sa::kPedPhysicsPed; // m_pEntityIgnoredCollision = the creator
        PedPhysicsWorld->SetObject(Entity, Object);
        PedPhysicsWorld->AddToMovingList(Entity);
        FWeaponEffectsHost::FProjectile Projectile;
        Projectile.Entity = Entity;
        Projectile.Model = Model;
        Projectile.Creator = PedPhysics.worldId;
        Projectile.State.type = Type;
        Projectile.State.fuseTime = Launch.fuseTime;
        Projectile.State.elasticity = Launch.elasticity;
        Projectile.State.position = Projectile.State.lastPosition = P;
        Projectile.Previous = Projectile.Current = Launch.matrix;
        Host.Projectiles.Add(Projectile);
        if (Launch.explosiveFlag)
        {
            Host.Once(TEXT("objectinfo"), TEXT("Weapons: the projectile's object info 0xBB4BD0 is not ported; the object keeps its object.dat row."));
        }
        if (Type == 17)
        {
            Host.Once(TEXT("teargas"), TEXT("Weapons: the tear gas FX (teargasAD) and CWorld::SetPedsChoking are not ported."));
        }
        UE_LOG(LogSaWeaponEffects, Display,
            TEXT("Weapons: %hs thrown, force %.3f, at %.2f, %.2f, %.2f, speed %.3f, %.3f, %.3f, fuse %u, object %d."),
            sa::WeaponInfoTable::WeaponName(Type), Result.force, P.x, P.y, P.z, Launch.moveSpeed.x, Launch.moveSpeed.y,
            Launch.moveSpeed.z, Launch.fuseTime, Entity);
        break;
    }
    case sa::ThrownFireResult::Kind::RemoveNotAdd:
    {
        const int32 Explosion = sa::RemoveNotAddExplosion(Type);
        UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: %hs blocked at %.2f, %.2f, %.2f: RemoveNotAdd, explosion type %d."),
            sa::WeaponInfoTable::WeaponName(Type), P.x, P.y, P.z, Explosion);
        if (Explosion >= 0)
        {
            WeaponExplosion(PedPhysics.worldId, Explosion, P);
        }
        break;
    }
    default:
        break;
    }
}

void ASaBootstrapGameMode::StepThrownProjectiles()
{
    if (!WeaponEffects || !PedPhysicsWorld)
    {
        return;
    }
    FWeaponEffectsHost& Host = *WeaponEffects;
    const uint32 Now = Timer.State().timeInMilliseconds;
    // CProjectileInfo::Update (0x738B20) for each thrown slot, after CWorld::Process moved the objects.
    for (int32 Index = 0; Index < Host.Projectiles.Num();)
    {
        FWeaponEffectsHost::FProjectile& Projectile = Host.Projectiles[Index];
        const sa::PedPhysicsObject& Object = PedPhysicsWorld->Object(Projectile.Entity);
        Projectile.Previous = Projectile.Current;
        Projectile.Current = PedPhysicsWorld->ObjectMatrix(Projectile.Entity);
        sa::projectile::ThrownState& State = Projectile.State;
        State.moveSpeed = Object.moveSpeed;
        State.position = Projectile.Current.position;
        State.hasCollided = (Object.physicalFlags & 0x200u) != 0;
        State.elasticity = Object.elasticity;
        sa::projectile::ThrownInputs In;
        In.nowMs = Now;
        // The tear gas chokes on a roll made once a frame (< 10 of 0..100): with sim-rate once per
        // 30 FPS frame; between them the roll is a miss (HighFpsFixes tearGas).
        In.random100 = Rate.Tick() ? static_cast<std::int32_t>(Random.Next() % 101) : 100;
        In.hasCreator = true;
        In.creatorPosition = PedPhysics.matrix.position;
        In.creatorIsPlayerPed = true;
        In.creatorHasDetonator = false;
        if (State.type == 18)
        {
            sa::CollisionWorld::Query Query;
            Query.buildings = Query.vehicles = Query.peds = Query.objects = true;
            sa::ColPoint Point;
            std::int32_t Hit = -1;
            In.lineOfSightClear = !Collision.ProcessLineOfSight(State.lastPosition, State.position, Point, Hit, Query);
        }
        const sa::projectile::ThrownResult Result = sa::projectile::UpdateThrown(State, In);
        PedPhysicsWorld->Object(Projectile.Entity).elasticity = State.elasticity;
        if (Result.choke)
        {
            Host.Once(TEXT("choke"), TEXT("Weapons: CWorld::SetPedsChoking (tear gas) is not ported."));
        }
        if (!Result.remove)
        {
            ++Index;
            continue;
        }
        // CProjectileInfo::RemoveProjectile (0x7388F0).
        const int32 Explosion = sa::RemoveProjectileExplosion(State.type);
        UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: %hs at %.2f, %.2f, %.2f removed, explosion type %d."),
            sa::WeaponInfoTable::WeaponName(State.type), State.position.x, State.position.y, State.position.z, Explosion);
        if (Explosion >= 0)
        {
            WeaponExplosion(Projectile.Creator, Explosion, State.position);
        }
        PedPhysicsWorld->RemoveFromMovingList(Projectile.Entity);
        Collision.RemoveEntity(Projectile.Entity);
        if (UProceduralMeshComponent* Mesh = Projectile.Mesh.Get())
        {
            Mesh->DestroyComponent();
        }
        Host.Projectiles.RemoveAt(Index);
    }
}

void ASaBootstrapGameMode::DrawThrownProjectiles(float Alpha)
{
    if (!WeaponEffects)
    {
        return;
    }
    FWeaponEffectsHost& Host = *WeaponEffects;
    for (FWeaponEffectsHost::FProjectile& Projectile : Host.Projectiles)
    {
        UProceduralMeshComponent* Mesh = Projectile.Mesh.Get();
        if (!Mesh)
        {
            if (!WeaponModels.Contains(Projectile.Model))
            {
                FSaWeaponModel Loaded;
                FString Error;
                const FString* Path = WeaponModelPaths.Find(Projectile.Model);
                WeaponModels.Add(Projectile.Model, Path && SaLoadWeaponModel(*Path, Loaded, Error) ? MoveTemp(Loaded) : FSaWeaponModel());
            }
            AActor* Holder = Host.MeshOwner.Get();
            if (!Holder)
            {
                Holder = GetWorld()->SpawnActor<AActor>();
                if (!Holder)
                {
                    return;
                }
                USceneComponent* Root = NewObject<USceneComponent>(Holder);
                Holder->SetRootComponent(Root);
                Root->RegisterComponent();
                Host.MeshOwner = Holder;
            }
            Mesh = NewObject<UProceduralMeshComponent>(Holder);
            Mesh->SetupAttachment(Holder->GetRootComponent());
            SaRenderOnly(*Mesh);
            Mesh->RegisterComponent();
            UMaterialInterface* Opaque = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed"));
            const FSaWeaponModel& Weapon = WeaponModels[Projectile.Model];
            for (int32 Part = 0; Part < Weapon.Parts.Num(); ++Part)
            {
                const FSaWeaponPart& Piece = Weapon.Parts[Part];
                TArray<FVector> Positions, Normals;
                for (int32 V = 0; V < Piece.Positions.Num(); ++V)
                {
                    const FVector3f& P = Piece.Positions[V];
                    Positions.Add(FVector(P.X, -P.Y, P.Z) * 100.0);
                    const FVector3f N = Piece.Normals.IsValidIndex(V) ? Piece.Normals[V] : FVector3f::UpVector;
                    Normals.Add(FVector(N.X, -N.Y, N.Z));
                }
                TArray<FVector2D> Uvs;
                for (const FVector2f& Uv : Piece.Uvs)
                {
                    Uvs.Add(FVector2D(Uv));
                }
                Mesh->CreateMeshSection_LinearColor(Part, Positions, Piece.Triangles, Normals, Uvs, TArray<FLinearColor>(),
                    TArray<FProcMeshTangent>(), false);
                Mesh->SetMeshSectionVisible(Part, !Piece.GunFlash);
                if (Opaque)
                {
                    UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Opaque, Mesh);
                    if (Weapon.Images.IsValidIndex(Piece.Image))
                    {
                        const FSaWeaponImage& Image = Weapon.Images[Piece.Image];
                        if (UTexture2D* Texture = UTexture2D::CreateTransient(Image.Width, Image.Height, PF_B8G8R8A8))
                        {
                            void* Pixels = Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
                            FMemory::Memcpy(Pixels, Image.Bgra.GetData(), Image.Bgra.Num());
                            Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
                            Texture->SRGB = true;
                            Texture->UpdateResource();
                            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
                        }
                    }
                    Mesh->SetMaterial(Part, Material);
                }
            }
            Projectile.Mesh = Mesh;
        }
        // Between the last two steps, as the ped and the vehicles are drawn.
        const FTransform A = UnrealTransform(Projectile.Previous);
        const FTransform B = UnrealTransform(Projectile.Current);
        FTransform T;
        T.SetRotation(FQuat::Slerp(A.GetRotation(), B.GetRotation(), Alpha));
        T.SetTranslation(FMath::Lerp(A.GetTranslation(), B.GetTranslation(), static_cast<double>(Alpha)) -
            FVector(GtaOrigin.x, -GtaOrigin.y, GtaOrigin.z) * 100.0);
        Mesh->SetWorldTransform(T);
    }
}

// ---- area-effect weapons -----------------------------------------------------------------------

class FSaShotWorld final : public sa::AreaShotWorld
{
public:
    explicit FSaShotWorld(ASaBootstrapGameMode& InMode) : Mode(InMode) {}
    std::int32_t Rand() override { return Mode.Random.Next(); }
    bool IsPed(std::int32_t Entity) override { return sa::IsPedPhysicsPed(Entity); }
    bool IsValidPed(std::int32_t Entity) override { return Mode.PedPhysicsWorld && Mode.PedPhysicsWorld->PedAt(Entity) != nullptr; }
    std::array<std::int32_t, 16> NearbyPeds(std::int32_t Creator) override
    {
        // CPedIntelligence's ped scanner (m_nearbyPeds) is not ported: the sixteen nearest peds of
        // the world within its 30 m range, nearest in slot 0.
        std::array<std::int32_t, 16> Result;
        Result.fill(-1);
        if (!Mode.PedPhysicsWorld)
        {
            return Result;
        }
        const sa::Vector3 From = Position(Creator);
        TArray<TPair<float, std::int32_t>> Found;
        for (sa::PedPhysicsState* Ped : Mode.PedPhysicsWorld->Peds())
        {
            if (Ped && Ped->worldId != Creator)
            {
                const sa::Vector3& P = Ped->matrix.position;
                const float D = (P.x - From.x) * (P.x - From.x) + (P.y - From.y) * (P.y - From.y) + (P.z - From.z) * (P.z - From.z);
                if (D < 900.f)
                {
                    Found.Add({D, Ped->worldId});
                }
            }
        }
        Found.Sort([](const TPair<float, std::int32_t>& A, const TPair<float, std::int32_t>& B) { return A.Key < B.Key; });
        for (int32 I = 0; I < Found.Num() && I < 16; ++I)
        {
            Result[static_cast<std::size_t>(I)] = Found[I].Value;
        }
        return Result;
    }
    bool ReadPed(std::int32_t Ped, sa::ShotPed& Out) override
    {
        sa::PedPhysicsState* State = Mode.PedPhysicsWorld ? Mode.PedPhysicsWorld->PedAt(Ped) : nullptr;
        if (!State)
        {
            return false;
        }
        Out.position = State->matrix.position;
        Out.inVehicle = false;
        Out.physicalFlags = State->physicalFlags;
        Out.inControl = State->pedState != 0x36 && State->pedState != 0x37;
        return true;
    }
    sa::Vector3 Position(std::int32_t Entity) override
    {
        sa::PedPhysicsState* State = Mode.PedPhysicsWorld ? Mode.PedPhysicsWorld->PedAt(Entity) : nullptr;
        return State ? State->matrix.position : Mode.PedPhysics.matrix.position;
    }
    std::int32_t LocalDirection(std::int32_t Ped, float X, float Y) override
    {
        // CPed::GetLocalDirection (0x5DEF60), as SaBootstrapExplosions.cpp has it.
        sa::PedPhysicsState* State = Mode.PedPhysicsWorld ? Mode.PedPhysicsWorld->PedAt(Ped) : nullptr;
        float Angle = std::atan2(-X, Y) - (State ? State->currentRotation : 0.f) + 0.78539819f;
        while (Angle < 0.f)
        {
            Angle += 6.2831855f;
        }
        const std::int32_t Quarter = static_cast<std::int32_t>(Angle * 0.63661975f);
        return Quarter > 3 ? Quarter & 3 : Quarter;
    }
    void GenerateDamageEvent(std::int32_t Victim, std::int32_t Creator, std::int32_t Weapon, std::int32_t Damage,
        std::int32_t Piece, std::int32_t Direction) override
    {
        // CWeapon::GenerateDamageEvent's response for another ped is the damage session's (bugs 26, 27).
        UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: %hs hits ped %d (by %d): damage %d, piece %d, direction %d (GenerateDamageEvent not connected)."),
            sa::WeaponInfoTable::WeaponName(Weapon), Victim, Creator, Damage, Piece, Direction);
    }
    void StartFireOnPed(std::int32_t Ped, std::int32_t Creator) override { Mode.WeaponPedFire(Ped, Creator); }
    // CWorld::SprayPaintWorld (0x565B70) over CTagManager's tags (SaBootstrapTags.cpp).
    std::int32_t SprayPaintWorld(const sa::Vector3& Position, sa::Vector3& Normal, float Radius) override
    {
        sa::TagMessage Message;
        const bool WideScreen = Mode.ScriptWorld && Mode.ScriptWorld->WideScreen();
        const std::int32_t Painted = Mode.Tags().SprayPaintWorld(Position, Normal, Radius, WideScreen, Message);
        Mode.ShowTagMessage(Message);
        return Painted;
    }
    bool ExtinguishPointWithWater(const sa::Vector3& Position, float Radius, float Strength) override
    {
        std::vector<sa::Vector3> Steam;
        const bool Any = Mode.WeaponExtinguish(Position, Radius, Strength, &Steam);
        if (Any)
        {
            UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: extinguisher at %.2f, %.2f, %.2f puts out %d fire(s) (steam FX event)."),
                Position.x, Position.y, Position.z, static_cast<int32>(Steam.size()));
        }
        return Any;
    }
    void SetCarsOnFire(const sa::Vector3& P, float R, std::int32_t Creator) override { Mode.WeaponSetCarsOnFire(P, R, Creator); }
    void SetWorldOnFire(const sa::Vector3& P, float R, std::int32_t Creator) override { Mode.WeaponSetWorldOnFire(P, R, Creator); }
    bool TryToStartCreepingFire(const sa::Vector3& P) override { return Mode.WeaponCreepingFire(P); }

private:
    ASaBootstrapGameMode& Mode;
};

void ASaBootstrapGameMode::FirePedAreaEffect(const sa::Vector3& Origin, const sa::Vector3& Barrel)
{
    (void)Origin;
    // CTaskSimpleUseGun::FireGun's CWeapon::Fire -> FireAreaEffect(ped, &barrel, nullptr, nullptr).
    // A continuous weapon fires once a frame: a shot, its ammunition and the flamethrower's fire
    // (sim-rate: once per 30 FPS frame; HighFpsFixes continuousWeaponShots/Ammo).
    if (!Rate.Tick())
    {
        return;
    }
    sa::Weapon& Active = PedWeaponSlots.Active();
    const int32 Type = Active.type;
    FWeaponEffectsHost& Host = WeaponEffectsHost();
    const uint32 Now = Timer.State().timeInMilliseconds;
    FSaShotWorld World(*this);
    World.timeInMilliseconds = Now;
    World.timeStep = Timer.State().timeStep;
    World.frameCounter = StepFrameCounter();
    World.playerPed = PedPhysics.worldId;
    sa::AreaEffectResult Effect;
    class FAreaPaths final : public sa::WeaponFirePaths
    {
    public:
        TFunction<bool()> Area;
        bool InstantHit() override { return false; }
        bool AreaEffect() override { return Area(); }
    } Paths;
    Paths.Area = [&]()
    {
        sa::AreaEffectFirer Firer;
        Firer.id = PedPhysics.worldId;
        Firer.isPed = true;
        Firer.hasMatrix = true;
        Firer.position = PedPhysics.matrix.position;
        Firer.forward = PedPhysics.matrix.forward;
        Firer.hasPlayerData = true;
        Firer.lookPitch = PedLookPitch;
        Firer.isPlayerPed = true;
        // CCam::Using3rdPersonMouseCam: the mouse camera in MODE_FOLLOWPED only.
        Firer.using3rdPersonMouseCam = PedCameraMode == 4;
        if (Firer.using3rdPersonMouseCam)
        {
            const sa::WeaponInfo* Std = WeaponTable.Get(Type);
            sa::Find3rdPersonCamTargetVector(PedGunInputs().camera, Std ? Std->weaponRange : 0.f, Barrel,
                Firer.cameraSource, Firer.cameraTarget);
        }
        Effect = sa::FireAreaEffect(Type, WeaponTable, Firer, Barrel, Host.Shots, World);
        return true;
    };
    sa::WeaponEvents Events;
    sa::WeaponFireTarget Target;
    Target.attackButtonCounter = PedWeaponSlots.attackButtonCounter;
    Target.infiniteAmmoCheat = CheatActive(sa::cheat::InfiniteAmmo);
    const bool HadFx = Active.fxActive;
    if (!Active.Fire(WeaponTable, PedWeaponOwner(Type), sa::WeaponClock{Now, Timer.State().previousTimeInMilliseconds}, Paths,
            Target, Events))
    {
        return;
    }
    // FireAreaEffect's CWeapon::DoWeaponEffect(start, direction): the weapon's FX system, killed by
    // CWeapon::Update since the last shot when fxActive went down (WeaponFxSystem follows it).
    if (!HadFx)
    {
        StopWeaponEffectFx();
    }
    if (Effect.effect)
    {
        WeaponEffectFx(Effect.effect, Effect.start, Effect.direction);
    }
    else
    {
        StopWeaponEffectFx();
    }
    // m_pFxSystem stays null when CreateFxSystem refused (the system outside the view).
    Active.fxActive = WeaponFxSystem >= 0;
    PedWeaponAudio(Events);
    if (Events.statIncrement >= 0)
    {
        IncrementPlayerStat(Events.statIncrement, 1.f);
    }
    if (Effect.creepingFireStarted)
    {
        IncrementPlayerStat(0xD8, 1.f);
    }
    if (!HadFx && Effect.effect && Active.fxActive)
    {
        UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: FX %hs starts at %.2f, %.2f, %.2f along %.3f, %.3f, %.3f."), Effect.effect,
            Effect.start.x, Effect.start.y, Effect.start.z, Effect.direction.x, Effect.direction.y, Effect.direction.z);
    }
    UE_LOG(LogSaWeaponEffects, Verbose, TEXT("Weapons: %hs shot %s, %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f%s."),
        sa::WeaponInfoTable::WeaponName(Type), Effect.shotAdded ? TEXT("added") : TEXT("dropped (100 in use)"), Effect.start.x,
        Effect.start.y, Effect.start.z, Effect.end.x, Effect.end.y, Effect.end.z,
        Effect.creepingFireStarted ? TEXT(", creeping fire started") : TEXT(""));
    if (Effect.creepingFireStarted)
    {
        UE_LOG(LogSaWeaponEffects, Display, TEXT("Weapons: flamethrower starts a fire at %.2f, %.2f, %.2f."),
            Effect.creepingFirePosition.x, Effect.creepingFirePosition.y, Effect.creepingFirePosition.z);
    }
}

void ASaBootstrapGameMode::StepShotInfos()
{
    // CWeapon::Update / StopWeaponEffect cleared m_pFxSystem (the weapon stopped firing, reloads
    // or was put away): its system is killed.
    if (WeaponFxSystem >= 0 && !PedWeaponSlots.Active().fxActive)
    {
        StopWeaponEffectFx();
    }
    if (!WeaponEffects)
    {
        return;
    }
    // CWeapon::UpdateWeapons (0x73A360): CShotInfo::Update first.
    FSaShotWorld World(*this);
    World.timeInMilliseconds = Timer.State().timeInMilliseconds;
    World.timeStep = Timer.State().timeStep;
    // (frameCounter + shot) & 3 sets cars on fire: the 30 FPS count with sim-rate; a frame's two
    // steps then test the same value, and a car already burning is skipped the second time.
    World.frameCounter = StepFrameCounter();
    World.playerPed = PedPhysics.worldId;
    WeaponEffects->Shots.Update(WeaponTable, World);
}

// ---- first-person weapons ----------------------------------------------------------------------

void ASaBootstrapGameMode::UpdatePedFirstPersonMode()
{
    const sa::Weapon& Active = PedWeaponSlots.Active();
    const sa::WeaponInfo* Info = WeaponTable.Get(Active.type, PedWeaponOwner(Active.type).skill);
    const int16 Before = PedFirstPersonMode;
    // CCamera::CamControl (0x529C00): the target button released clears the weapon mode;
    // CPlayerPed::MakeChangesForNewWeapon clears it with the weapon.
    if (PedFirstPersonMode != 0 && (!PedPad.GetTarget() || !Info || !Info->Has(sa::weapon_flag::FirstPerson) ||
        sa::FirstPersonModeForWeapon(Active.type) != PedFirstPersonMode))
    {
        PedFirstPersonMode = 0;
    }
    // ProcessPlayerWeapon (0x685AE0): a first-person weapon and no target, the target button just down.
    if (PedFirstPersonMode == 0 && !PlayerInVehicle && Info && Info->Has(sa::weapon_flag::FirstPerson) &&
        PedPad.GetEnterTargeting())
    {
        PedFirstPersonMode = sa::FirstPersonModeForWeapon(Active.type);
        WeaponEffectsHost().Once(TEXT("sniperstate"),
            TEXT("Weapons: SetPedState(PEDSTATE_SNIPER_MODE), the first-person gun task and FireSniper / the rockets are not ported."));
    }
    if (PedFirstPersonMode != Before)
    {
        UE_LOG(LogSaWeaponEffects, Display, TEXT("Camera: player weapon mode %d (%hs)."), PedFirstPersonMode,
            sa::WeaponInfoTable::WeaponName(Active.type));
    }
}

class FSaFirstPersonWorld final : public sa::FirstPersonWorld
{
public:
    explicit FSaFirstPersonWorld(sa::CollisionWorld& InCollision) : Collision(InCollision) {}
    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To) override
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.vehicles = true;
        Query.objects = true;
        Query.seeThroughCheck = true;
        Query.cameraIgnoreCheck = true;
        sa::ColPoint Point;
        std::int32_t Hit = -1;
        return !Collision.ProcessLineOfSight(From, To, Point, Hit, Query);
    }

private:
    sa::CollisionWorld& Collision;
};

sa::FollowCameraOutputs ASaBootstrapGameMode::ProcessPedFirstPersonCamera(const sa::FollowCameraInputs& Frame)
{
    FWeaponEffectsHost& Host = WeaponEffectsHost();
    sa::FollowCameraState& State = PedCamera.State();
    sa::FirstPersonPed Ped;
    Ped.currentRotation = PedPlayer.State().currentRotation;
    const FVector Head = PedLocalToWorld(PedStepFrame(kBoneHead).GetTranslation());
    Ped.head = {static_cast<float>(Head.X), static_cast<float>(Head.Y), static_cast<float>(Head.Z)};
    Ped.forward = PedPhysics.matrix.forward;
    Ped.right = PedPhysics.matrix.right;
    Ped.ducking = (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0;
    sa::FirstPersonInputs In;
    In.mode = PedFirstPersonMode;
    In.timeStep = Frame.timeStep;
    In.timeInMilliseconds = Frame.timeInMilliseconds;
    In.useMouse3rdPerson = Frame.useMouse3rdPerson;
    In.mouseX = Frame.mouseX;
    In.mouseY = Frame.mouseY;
    In.mouseWheel = FrameMouseWheel;  // DirectInput's lZ: 120 a notch
    FrameMouseWheel = 0.f;
    In.zoomInMouseButton = sa::mouse_button::WheelUp;   // PED_SNIPER_ZOOM_IN in the default mouse set
    In.zoomOutMouseButton = sa::mouse_button::WheelDown;
    In.sniperZoomIn = sa::SniperZoomIn(PedPad);
    In.sniperZoomOut = sa::SniperZoomOut(PedPad);
    // -SaSniperZoomIn / -SaSniperZoomOut: hold the zoom key (unattended checks).
    const bool bZoomIn = SaRunParam(TEXT("SaSniperZoomIn"));
    const bool bZoomOut = SaRunParam(TEXT("SaSniperZoomOut"));
    In.sniperZoomIn = In.sniperZoomIn || bZoomIn;
    In.sniperZoomOut = In.sniperZoomOut || bZoomOut;
    // The byte at 0x8CD782 is 1 in the image and nothing writes it: the look reads the right
    // stick. With false the walk keys (the left stick) turned the scope (bug 144).
    In.lookAroundLeftRight = sa::LookAroundLeftRight(PedPad, true, true, false, false);
    In.lookAroundUpDown = sa::LookAroundUpDown(PedPad, true, true, false, false);
    if (In.lookAroundUpDown != 0 || In.lookAroundLeftRight != 0)
    {
        Host.Once(TEXT("fppadlook"), FString::Printf(TEXT("Camera: first-person look from the pad (%d, %d)."),
            In.lookAroundLeftRight, In.lookAroundUpDown));
    }
    In.padDisabled = PedPad.disablePlayerControls != 0 || PedPad.disableStatsDisplay;
    In.mouseAccelHorizontal = Frame.mouseAccelHorizontal;
    In.mouseAccelVertical = Frame.mouseAccelVertical;
    sa::FirstPersonOutputs Out;
    if (In.mode == sa::cam_mode::RocketLauncher || In.mode == sa::cam_mode::RocketLauncherHs)
    {
        Out = sa::ProcessRocket(State, Host.FirstPerson, Ped, In, In.mode == sa::cam_mode::RocketLauncherHs);
    }
    else
    {
        FSaFirstPersonWorld World(Collision);
        Out = sa::ProcessM16FirstPerson(State, Host.FirstPerson, Ped, In, World);
    }
    if (Out.notPorted)
    {
        Host.Once(TEXT("fpnotported"), TEXT("Camera: the heat seeker's lock-on (Process_Rocket) is not ported."));
    }
    if (In.mode == sa::cam_mode::Sniper || In.mode == sa::cam_mode::Camera)
    {
        // Every whole multiple of 5 on the way and the clamped ends (15 or 3, 70) once each:
        // 15.98 and the clamped 15.00 floor to the same 15, so the ends are compared exactly.
        const int32 Fov = FMath::FloorToInt(Out.fov);
        const float Least = In.mode == sa::cam_mode::Camera ? 3.f : 15.f;
        const bool bEnd = Out.fov <= Least || Out.fov >= 70.f;
        if (bEnd ? Out.fov != LastLoggedSniperFovEnd : (Fov != LastLoggedSniperFov && Fov % 5 == 0))
        {
            LastLoggedSniperFov = Fov;
            LastLoggedSniperFovEnd = bEnd ? Out.fov : -1.f;
            UE_LOG(LogSaWeaponEffects, Display, TEXT("Camera: first-person zoom FOV %.2f (target %.2f)."), Out.fov, Host.FirstPerson.targetFov);
        }
    }
    // The camera turns the ped (TheCamera.m_pTargetEntity +0x558 / +0x55C).
    PedPlayer.State().currentRotation = PedPlayer.State().aimingRotation = Out.heading;
    PedPhysics.currentRotation = Out.heading;
    PedHeading = Out.heading;
    sa::FollowCameraOutputs Result;
    Result.source = Out.source;
    Result.front = Out.front;
    Result.up = Out.up;
    Result.fov = Out.fov;
    Result.orientation = std::atan2(Out.front.x, Out.front.y);
    Result.nearClipSet = Out.nearClipSet;
    Result.nearClip = Out.nearClip;
    return Result;
}
