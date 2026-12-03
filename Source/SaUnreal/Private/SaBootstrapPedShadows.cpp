// Ped shadows (docs/notes/ped-shadows.ru.md): the core's request of CPed::PreRenderAfterTest
// (0x5E66D8), CShadows::StoreShadowForPedObject (0x707B40), CRealTimeShadowManager (0xC40350)
// and CShadows::StoreRealTimeShadow (0x707CA0) for CJ and the ambient peds, drawn the way
// CShadows::RenderStoredShadows casts a stored quad onto the world (tools/ue_ped_shadow_materials.py).
#include "SaBootstrapGameMode.h"
#include "SaPedShadowBlur.h"
#include "SaProfileSystems.h"
#include "SaScenarioSequence.h"
#include "SaTextureDeband.h"

#include "Components/PoseableMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "GameFramework/Actor.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

#include "PedShadows.h"
#include "SaVehicle.h"
#include "SaVehicleSession.h"
#include "SaProfile.h"
#include "SaRenderOnly.h"
#include "SaSunLight.h"

#include <array>

DEFINE_LOG_CATEGORY_STATIC(LogSaPedShadows, Log, All);

namespace
{
constexpr int32 kPlayerOwner = 0;       // the player's handle in the manager

// An ambient ped's handle in the manager: never negative (a negative owner is a free slot), also
// for the peds the checks and scripts make with negative population ids (-SaTestPedAt,
// -SaTestCrowd), which until now never got a real-time shadow.
int32 AmbientOwner(int32 PopulationId)
{
    return PopulationId >= 0 ? 2 * PopulationId + 2 : -2 * PopulationId + 1;
}
constexpr int32 kBoneRoot = 0;          // BONE_ROOT
constexpr int32 kBoneSpine1 = 3;        // BONE_SPINE1
constexpr int32 kShadowRaster = 128;    // CShadowCamera::Create(7): 2^7 pixels
constexpr int32 kBlurredRaster = 64;    // m_blurCamera.Create(6) (CRealTimeShadow::Create(true, 4, true))
constexpr float kFrustumScale = 1.1f;   // 0x858F14: SetFrustum(bounding radius * 1.1)
constexpr int32 kPedStateDie = 54;      // PEDSTATE_DIE
constexpr int32 kPedStateDead = 55;     // PEDSTATE_DEAD
constexpr std::uint32_t kIsDucking = 0x4000000; // m_nPedFlags bIsDucking (+0x46C, 0x5E6892)

// m_nVehicleSubType of a vehicle kind (quads are automobiles here: VEHICLE_TYPE_QUAD is not told apart).
std::int32_t SubTypeOf(sa::VehicleKind Kind)
{
    switch (Kind)
    {
    case sa::VehicleKind::Bike: return 9;
    case sa::VehicleKind::Bmx: return 10;
    case sa::VehicleKind::Boat: return 5;
    case sa::VehicleKind::Heli: return 3;
    case sa::VehicleKind::Plane: return 4;
    default: return 0;
    }
}

// A bone of a poseable mesh in world space from the transforms the frame just set (the
// component-space cache refreshes only at the end of the frame).
FVector BoneWorld(const UPoseableMeshComponent& Mesh, int32 Bone)
{
    const FReferenceSkeleton& Skeleton = Mesh.GetSkinnedAsset()->GetRefSkeleton();
    FTransform T = Mesh.BoneSpaceTransforms[Bone];
    for (int32 Parent = Skeleton.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Skeleton.GetParentIndex(Parent))
    {
        T = T * Mesh.BoneSpaceTransforms[Parent];
    }
    return (T * Mesh.GetComponentTransform()).GetLocation();
}
}

struct ASaBootstrapGameMode::FPedShadowHost
{
    sa::shadows::RealTimeShadowManager Manager;
    bool bTried{};
    bool bReady{};
    bool bSeparateCaptures{};                              // -SaShadowCaptureSeparate
    // Diagnostics for the frame cost (bug 254): -SaPedShadowDiag=noblur,nocapture,nomark leave out
    // the blur, the capture or the cars' stencil mark (the picture is wrong; measurement only).
    bool bDiagNoBlur{}, bDiagNoCapture{}, bDiagNoMark{};
    // ADR 0195: the blur as the executable's passes on the render thread (SaPedShadowBlur), not
    // M_GtaPedShadow_Blur through DrawMaterialToRenderTarget; -SaPedShadowMaterialBlur keeps the
    // material (A/B runs). Either needs the materials that have M_GtaPedShadow_Blur.
    bool bMaterialBlur{};
    double NextBlurDump{};
    TStrongObjectPtr<UTexture2D> PedTexture;               // particle.txd's shad_ped
    TStrongObjectPtr<UMaterialInterface> BlobParent, RealTimeParent, BlurParent;
    TStrongObjectPtr<UStaticMesh> Box;
    TWeakObjectPtr<AActor> Actor;
    struct FProjector
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        TStrongObjectPtr<UMaterialInstanceDynamic> Material;
    };
    TArray<FProjector> Blobs;
    struct FCapture
    {
        TWeakObjectPtr<USceneCaptureComponent2D> Capture;
        TStrongObjectPtr<UTextureRenderTarget2D> Target;
        // CShadowCamera::RasterResample and RasterBlur: the 64 px blurred picture (with the
        // materials of tools/ue_ped_shadow_materials.py that have M_GtaPedShadow_Blur).
        TStrongObjectPtr<UTextureRenderTarget2D> Blurred;
        TStrongObjectPtr<UMaterialInstanceDynamic> Blur;
        // The render thread blur's targets (ADR 0195): the 128 px coverage and two 64 px rasters.
        TStrongObjectPtr<UTextureRenderTarget2D> Binary, PingA, PingB;
        FProjector Projector;
    };
    std::array<FCapture, sa::shadows::RealTimeShadowManager::kShadows> Captures;

    // What a ped of this frame gives the core and the real-time shadow's camera.
    struct FPed
    {
        int32 Owner{};
        // The mesh the shadow camera draws: an ambient ped's (or a ped-model player's) poseable
        // mesh, or CJ's clothes body (a procedural mesh skinned on the CPU).
        TWeakObjectPtr<UPrimitiveComponent> Mesh;
        sa::Vector3 Root{}, Position{};
        bool bPlayer{};
    };
    TMap<int32, FPed> Peds;
    // "Overlapping shadows: Single" (ADR 0168): the stencil shadow's screen mask and its factor,
    // set on every projector; none and 1 keep the executable's stacking.
    TWeakObjectPtr<UTexture> StackMask;
    float StackShade = 1.0f;
    // "Shadow darkness: Even" (bug 322, ADR 0179); -SaPedShadowExeDarkness keeps the executable's.
    bool bEvenDarkness = true;
    bool bLoggedEven{};
    // The cars marked in the custom stencil last frame (bug 248).
    TSet<TWeakObjectPtr<ASaVehicle>> MarkedCars;
    // Bug 343: the ped meshes whose Unreal shadow (cascaded and ray traced) is off because the
    // executable gives a ped in a vehicle none (PedVehicleAllowsShadow) and the Unreal sun draws
    // the peds' shadows; turned back on when the rule or the sun lets go of them.
    TSet<TWeakObjectPtr<UPrimitiveComponent>> SunUnshadowed;
    bool bLoggedSunRule{};
    // Once every 5 s of frames: what the requests of PreRenderAfterTest came to (frame profiles).
    double NextReport{};
    int32 Asked{}, RealTime{}, Visible{}, TooFar{}, NotStanding{};

    bool Load(UWorld* World)
    {
        if (bTried)
        {
            return bReady;
        }
        bTried = true;
        bSeparateCaptures = FParse::Param(SaCommandLine(), TEXT("SaShadowCaptureSeparate"));
        bEvenDarkness = !FParse::Param(SaCommandLine(), TEXT("SaPedShadowExeDarkness"));
        bMaterialBlur = FParse::Param(SaCommandLine(), TEXT("SaPedShadowMaterialBlur"));
        FString Diag;
        if (FParse::Value(SaCommandLine(), TEXT("SaPedShadowDiag="), Diag))
        {
            bDiagNoBlur = Diag.Contains(TEXT("noblur"));
            bDiagNoCapture = Diag.Contains(TEXT("nocapture"));
            bDiagNoMark = Diag.Contains(TEXT("nomark"));
            UE_LOG(LogSaPedShadows, Warning, TEXT("Ped shadows: diagnostic -SaPedShadowDiag=%s (the picture is wrong)."), *Diag);
        }
        FString ContentRoot;
        if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
        {
            UE_LOG(LogSaPedShadows, Warning, TEXT("Ped shadows: no -SaContentRoot; not drawn."));
            return false;
        }
        // CShadows::Init (0x706CD0): shad_ped from particle.txd, read as the game's bytes.
        const FString File = FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), TEXT("shad_ped.png"));
        TArray<uint8> Bytes, Raw;
        IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
        const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
        if (FFileHelper::LoadFileToArray(Bytes, *File) && Png.IsValid() && Png->SetCompressed(Bytes.GetData(), Bytes.Num()) &&
            Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
        {
            // rwFILTERLINEAR, rwTEXTUREADDRESSCLAMP (RenderStoredShadows); the game's bytes / 255 in
            // half floats, the soft blob's 8-bit steps smoothed (bug 184, off with -SaExeTextureSteps).
            PedTexture.Reset(SaMakeDebandedTexture(Raw, static_cast<int32>(Png->GetWidth()), static_cast<int32>(Png->GetHeight()), false, false));
        }
        else
        {
            UE_LOG(LogSaPedShadows, Warning, TEXT("Ped shadows: %s could not be read; the blob shadows are not drawn."), *File);
        }
        BlobParent.Reset(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/Shadows/M_GtaPedShadow_Blob.M_GtaPedShadow_Blob")));
        RealTimeParent.Reset(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/Shadows/M_GtaPedShadow_RealTime.M_GtaPedShadow_RealTime")));
        Box.Reset(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        // The blur pass of the 64 px picture; without it (materials made before it) the
        // projector blurs the depth capture itself (a 5 x 5 box at 128 px).
        BlurParent.Reset(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/Shadows/M_GtaPedShadow_Blur.M_GtaPedShadow_Blur"), nullptr, LOAD_NoWarn | LOAD_Quiet));
        if (!BlobParent.IsValid() || !RealTimeParent.IsValid() || !Box.IsValid())
        {
            UE_LOG(LogSaPedShadows, Warning, TEXT("Ped shadows: the materials of tools/ue_ped_shadow_materials.py or the "
                "engine cube are missing; ped shadows are not drawn."));
            return false;
        }
        FActorSpawnParameters Parameters;
        Parameters.ObjectFlags |= RF_Transient;
        AActor* Spawned = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Parameters);
        USceneComponent* Root = NewObject<USceneComponent>(Spawned);
        Spawned->SetRootComponent(Root);
        Root->RegisterComponent();
        SaProfileSystems::Register(ESaSystem::PedShadows, Root);
        Actor = Spawned;
        bReady = true;
        UE_LOG(LogSaPedShadows, Display, TEXT("Ped shadows: ready (shad_ped %s; real-time pictures %s; captures %s)."),
            PedTexture.IsValid() ? TEXT("loaded") : TEXT("missing"),
            !BlurParent.IsValid() ? TEXT("blurred 5 x 5 at 128 px (old materials)")
                : bMaterialBlur ? TEXT("resampled to 64 px and blurred four times by M_GtaPedShadow_Blur")
                                : TEXT("resampled to 64 px and blurred four times on the render thread (ADR 0195)"),
            bSeparateCaptures ? TEXT("each with its own renderer") : TEXT("in the main renderer"));
        return true;
    }

    FProjector MakeProjector(UMaterialInterface* Parent)
    {
        FProjector Out;
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor.Get());
        Mesh->SetStaticMesh(Box.Get());
        Mesh->SetCastShadow(false);
        Mesh->SetReceivesDecals(false);
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetupAttachment(Actor->GetRootComponent());
        SaRenderOnly(*Mesh);
        Mesh->RegisterComponent();
        UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, Mesh);
        Mesh->SetMaterial(0, Material);
        Out.Mesh = Mesh;
        Out.Material.Reset(Material);
        return Out;
    }

    // One stored shadow: the box around the quad and the material's clip in Unreal space.
    void Place(FProjector& Projector, const sa::shadows::StoredShadow& S, const sa::Vector3& Origin, UTexture* Texture)
    {
        UStaticMeshComponent* Mesh = Projector.Mesh.Get();
        if (!Mesh)
        {
            return;
        }
        const auto ToUe = [&Origin](float X, float Y, float Z) {
            return FVector((X - Origin.x) * 100.0, -(Y - Origin.y) * 100.0, (Z - Origin.z) * 100.0);
        };
        const float HalfX = FMath::Abs(S.frontX) + FMath::Abs(S.sideX);
        const float HalfY = FMath::Abs(S.frontY) + FMath::Abs(S.sideY);
        const FVector Centre = ToUe(S.position.x, S.position.y, S.position.z - 0.5f * S.zDistance);
        Mesh->SetWorldLocationAndRotation(Centre, FQuat::Identity);
        Mesh->SetWorldScale3D(FVector(2.0 * HalfX, 2.0 * HalfY, static_cast<double>(S.zDistance)) * 1.02);
        const double FrontSq = static_cast<double>(S.frontX) * S.frontX + static_cast<double>(S.frontY) * S.frontY;
        const double SideSq = static_cast<double>(S.sideX) * S.sideX + static_cast<double>(S.sideY) * S.sideY;
        UMaterialInstanceDynamic* Material = Projector.Material.Get();
        // u = 0.5 + 0.5 (P - pos).side / |side|^2, v = 0.5 - 0.5 (P - pos).front / |front|^2, in
        // centimetres of Unreal's mirrored y.
        Material->SetVectorParameterValue(TEXT("ShadowOrigin"), FLinearColor(ToUe(S.position.x, S.position.y, S.position.z)));
        Material->SetVectorParameterValue(TEXT("ShadowSide"),
            FLinearColor(S.sideX / (100.0 * SideSq), -S.sideY / (100.0 * SideSq), 0.0));
        Material->SetVectorParameterValue(TEXT("ShadowFront"),
            FLinearColor(S.frontX / (100.0 * FrontSq), -S.frontY / (100.0 * FrontSq), 0.0));
        Material->SetVectorParameterValue(TEXT("ShadowRange"), FLinearColor(-100.0f * S.zDistance, 0.0f, 0.0f));
        Material->SetScalarParameterValue(TEXT("ShadowIntensity"), static_cast<float>(S.red) / 255.0f);
        Material->SetTextureParameterValue(TEXT("ShadowTexture"), Texture);
        // Materials made before ADR 0168 have neither parameter; setting them changes nothing.
        if (UTexture* Mask = StackMask.Get())
        {
            Material->SetTextureParameterValue(TEXT("ShadowStackMask"), Mask);
        }
        Material->SetScalarParameterValue(TEXT("StencilShade"), StackMask.IsValid() ? StackShade : 1.0f);
        Mesh->SetVisibility(true);
    }
};

namespace
{
// CShadows::RenderStoredShadows (0x70A960) casts a stored shadow with CastShadowSectorList
// (0x70A470) or CastRealTimeShadowSectorList (0x70A7E0) over each sector's building list only:
// no ped, vehicle or object receives it. The projector boxes darken whatever lies in them, so
// the cars a visible box reaches are marked in the custom stencil the materials leave out (bug
// 248: CJ's shadow was drawn across a car's body). Only those cars: the mark costs each of their
// meshes a custom depth draw.
void MarkCarsUnderPedShadows(UWorld* World, TSet<TWeakObjectPtr<ASaVehicle>>& Marked, const TArray<FBoxSphereBounds>& Boxes,
    int32 Value)
{
    TSet<TWeakObjectPtr<ASaVehicle>> Now;
    if (World && !Boxes.IsEmpty())
    {
        for (TActorIterator<ASaVehicle> It(World); It; ++It)
        {
            ASaVehicle* Car = *It;
            if (!IsValid(Car))
            {
                continue;
            }
            // The car's collision sphere about its drawn position, with a metre to spare.
            const double Radius = 100.0 * (static_cast<double>(Car->Physics().collision.sphereRadius) +
                FMath::Abs(Car->Physics().collision.sphereCentre.x) + FMath::Abs(Car->Physics().collision.sphereCentre.y) +
                FMath::Abs(Car->Physics().collision.sphereCentre.z) + 1.0);
            const FVector Centre = Car->DrawnChassis().GetLocation();
            for (const FBoxSphereBounds& Box : Boxes)
            {
                const double Reach = Radius + Box.SphereRadius;
                if (FVector::DistSquared(Centre, Box.Origin) <= Reach * Reach)
                {
                    Now.Add(Car);
                    break;
                }
            }
        }
    }
    for (const TWeakObjectPtr<ASaVehicle>& Car : Marked)
    {
        if (!Now.Contains(Car) && Car.IsValid())
        {
            Car->SetPedShadowStencil(false, Value);
        }
    }
    for (const TWeakObjectPtr<ASaVehicle>& Car : Now)
    {
        Car->SetPedShadowStencil(true, Value);
    }
    Marked = MoveTemp(Now);
}

// The visible projector boxes of this frame.
void VisibleBoxes(const TArray<TWeakObjectPtr<UStaticMeshComponent>>& Meshes, TArray<FBoxSphereBounds>& Out)
{
    for (const TWeakObjectPtr<UStaticMeshComponent>& Weak : Meshes)
    {
        const UStaticMeshComponent* Mesh = Weak.Get();
        if (Mesh && Mesh->IsVisible())
        {
            Out.Add(Mesh->CalcBounds(Mesh->GetComponentTransform()));
        }
    }
}
}

void ASaBootstrapGameMode::StepPedShadows()
{
    // CRealTimeShadowManager::Update runs once a drawn frame in Game::Idle (0x53EA0D) at the
    // original's frame rate; here once a 30 Hz step, after the frames drawn since the last step
    // asked for their shadows. The stores run per drawn frame (DrawPedShadows).
    if (PedShadowHost)
    {
        PedShadowHost->Manager.Update([](int, const sa::shadows::RealTimeShadowManager::Slot&) {});
    }
}

void ASaBootstrapGameMode::DrawPedShadows()
{
    // -SaProfileSystems' window without ped shadows: no captures (the blobs are hidden).
    if (SaProfileSystems::Hidden(ESaSystem::PedShadows))
    {
        return;
    }
    if (!PedShadowHost)
    {
        PedShadowHost = MakeShared<FPedShadowHost>();
    }
    FPedShadowHost& Host = *PedShadowHost;
    const auto ToGta = [this](const FVector& P) {
        return sa::Vector3{static_cast<float>(P.X / 100.0) + GtaOrigin.x, static_cast<float>(-P.Y / 100.0) + GtaOrigin.y,
                           static_cast<float>(P.Z / 100.0) + GtaOrigin.z};
    };

    // The peds of this frame and what each gives CPed::PreRenderAfterTest, gathered before the
    // choice of shadow: the Unreal sun reads their vehicle part too (bug 343).
    struct FPedRequest
    {
        FPedShadowHost::FPed Ped;
        sa::shadows::PedPreRenderInputs In;
        sa::Vector3 MatrixPosition{};
    };
    TArray<FPedRequest> Requests;

    // CJ: the clothes body (PedBody) or a ped model's poseable mesh (PedMesh); his bones as
    // DrawPed placed them this frame.
    UPrimitiveComponent* PlayerMesh = PedBody ? static_cast<UPrimitiveComponent*>(PedBody.Get()) : static_cast<UPrimitiveComponent*>(PedMesh.Get());
    if (PlayerMesh && PedActor && PedPoseCurrent.bValid && DrawnPedBonesSet)
    {
        FPedRequest& Request = Requests.AddDefaulted_GetRef();
        FPedShadowHost::FPed& Ped = Request.Ped;
        Ped.Owner = kPlayerOwner;
        Ped.Mesh = PlayerMesh;
        Ped.bPlayer = true;
        Ped.Root = DrawnPedRootBone;
        Ped.Position = DrawnPedPosition;
        Request.MatrixPosition = DrawnPedPosition;
        sa::shadows::PedPreRenderInputs& In = Request.In;
        In.visible = !PedActor->IsHidden() && PlayerMesh->IsVisible();
        In.isPlayer1 = PedPhysics.pedType == 0;
        In.inVehicle = PlayerInVehicle;
        const ESaCarTask Task = VehicleSession ? VehicleSession->CarTask : ESaCarTask::None;
        // TASK_COMPLEX_LEAVE_CAR while getting out; TASK_COMPLEX_ENTER_CAR_AS_DRIVER from the
        // walk to the door until the ped sits (the session's car is its target).
        In.leavingCar = PlayerInVehicle && Task == ESaCarTask::GetOut;
        In.enteringCarAsDriver = !PlayerInVehicle && (Task == ESaCarTask::GoToDoor || Task == ESaCarTask::Align ||
            Task == ESaCarTask::OpenDoor || Task == ESaCarTask::GetIn || Task == ESaCarTask::PullOut ||
            Task == ESaCarTask::PickUpBike);
        In.enterTargetCar = In.enteringCarAsDriver && Vehicle;
        In.vehicle = Vehicle != nullptr;
        if (Vehicle)
        {
            In.vehicleSubType = In.enterTargetSubType = SubTypeOf(Vehicle->Physics().kind);
        }
        In.submerged = (PedPhysics.physicalFlags & sa::PedPhysicalFlag::kSubmergedInWater) != 0;
        In.alive = PedPhysics.pedState != kPedStateDie && PedPhysics.pedState != kPedStateDead;
        In.positionZ = DrawnPedPosition.z;
        In.spine1Z = DrawnPedSpine1.z;
        In.ducking = (PedPhysics.pedFlags[0] & kIsDucking) != 0;
    }

    // The ambient peds (their tasks of entering and leaving cars are not read: not ported here).
    TSet<int32> Present;
    Present.Add(kPlayerOwner);
    if (Streamed)
    {
        for (const auto& Pair : Streamed->AmbientPeds)
        {
            const FStreamedState::FAmbientPed& Ambient = *Pair.Value;
            const int32 PedOwner = AmbientOwner(Pair.Key);
            Present.Add(PedOwner);
            UPoseableMeshComponent* Mesh = Ambient.Mesh.Get();
            const FStreamedState::FAmbientPedModel* Model = Streamed->AmbientPedModels.Find(Ambient.Model);
            if (!Mesh || !Model || !Ambient.bPose)
            {
                continue;
            }
            int32 RootBone = INDEX_NONE, SpineBone = INDEX_NONE;
            for (int32 I = 0; I < static_cast<int32>(Ambient.Clump.frames.size()) && I < Model->FrameBones.Num(); ++I)
            {
                if (Ambient.Clump.frames[I].boneId == kBoneRoot) RootBone = Model->FrameBones[I];
                if (Ambient.Clump.frames[I].boneId == kBoneSpine1) SpineBone = Model->FrameBones[I];
            }
            if (RootBone == INDEX_NONE || SpineBone == INDEX_NONE)
            {
                continue;
            }
            FPedRequest& Request = Requests.AddDefaulted_GetRef();
            FPedShadowHost::FPed& Ped = Request.Ped;
            Ped.Owner = PedOwner;
            Ped.Mesh = Mesh;
            Ped.Root = ToGta(BoneWorld(*Mesh, RootBone));
            Ped.Position = ToGta(Mesh->GetComponentLocation());
            Request.MatrixPosition = Ped.Position;
            sa::shadows::PedPreRenderInputs& In = Request.In;
            In.visible = Mesh->IsVisible();
            const ASaVehicle* Car = Ambient.InCarVehicle.Get();
            In.inVehicle = Car != nullptr;
            In.vehicle = Car != nullptr;
            In.vehicleSubType = Car ? SubTypeOf(Car->Physics().kind) : 0;
            const sa::PedPhysicsState* State = Ambient.Physics ? &Ambient.Physics->State : nullptr;
            In.submerged = State && (State->physicalFlags & sa::PedPhysicalFlag::kSubmergedInWater) != 0;
            In.alive = !(Ambient.Physics && Ambient.Physics->bDead);
            In.positionZ = Ped.Position.z;
            In.spine1Z = ToGta(BoneWorld(*Mesh, SpineBone)).z;
            In.ducking = State && (State->pedFlags[0] & kIsDucking) != 0;
        }
    }

    // The Modern sun's cascaded shadows draw the peds' shadows (SaSunLight.h, ADR 0155): the blobs
    // and the real-time shadows would darken the ground a second time.
    const bool bSunShadows = SaSunLight::ReplacesExeShadows();

    // Bug 343: under the Unreal sun a ped's shadow is its own mesh's, so the executable's rule that
    // a ped in a vehicle, or on its way to a driver's seat, has none except on a bike, BMX or quad
    // (0x5E6789..0x5E6864, the core's PedVehicleAllowsShadow) turns that mesh's shadow, cascaded
    // and ray traced, off. Only the vehicle part: the quality, distance, strength and pose gates
    // of the request choose among the executable's own shadows, which the sun replaces.
    {
        TSet<TWeakObjectPtr<UPrimitiveComponent>> Unshadowed;
        for (const FPedRequest& Request : Requests)
        {
            UPrimitiveComponent* Mesh = Request.Ped.Mesh.Get();
            if (Mesh && bSunShadows && !sa::shadows::PedVehicleAllowsShadow(Request.In))
            {
                Unshadowed.Add(Mesh);
            }
        }
        for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Host.SunUnshadowed)
        {
            UPrimitiveComponent* Mesh = Weak.Get();
            if (Mesh && !Unshadowed.Contains(Weak) && !Mesh->CastShadow)
            {
                Mesh->SetCastShadow(true);
            }
        }
        for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Unshadowed)
        {
            UPrimitiveComponent* Mesh = Weak.Get();
            if (Mesh->CastShadow)
            {
                Mesh->SetCastShadow(false);
            }
        }
        if (!Unshadowed.IsEmpty() && !Host.bLoggedSunRule)
        {
            Host.bLoggedSunRule = true;
            UE_LOG(LogSaPedShadows, Display,
                TEXT("Ped shadows: under the Unreal sun a ped in a vehicle (but a bike, BMX or quad) casts no shadow, as the executable gives it none (bug 343); %d now."),
                Unshadowed.Num());
        }
        Host.SunUnshadowed = MoveTemp(Unshadowed);
    }

    if (bSunShadows)
    {
        for (FPedShadowHost::FProjector& Blob : Host.Blobs)
        {
            if (UStaticMeshComponent* Mesh = Blob.Mesh.Get())
            {
                Mesh->SetVisibility(false);
            }
        }
        for (FPedShadowHost::FCapture& Capture : Host.Captures)
        {
            if (UStaticMeshComponent* Mesh = Capture.Projector.Mesh.Get())
            {
                Mesh->SetVisibility(false);
            }
        }
        MarkCarsUnderPedShadows(GetWorld(), Host.MarkedCars, {}, kNoPedShadowStencil);
        return;
    }
    if (!TimeCycleLoaded || !Host.Load(GetWorld()))
    {
        return;
    }
    Host.StackMask = StencilShadowStackMask(Host.StackShade);
    const sa::Vector3 Camera = GtaCamera(nullptr);
    const sa::ColourSet& Colours = TimeCycle.Current();
    const std::int32_t FxQuality = MenuSettings.fxQuality;
    const bool bHaveInputs = Streamed && Streamed->bHasInputs;
    const auto SphereVisible = [&](const sa::Vector3& Point) {
        return !bHaveInputs || Streamed->LastInputs.camera.IsSphereVisible(Point, 2.0f);
    };
    const bool bFocusDrivingFast = PlayerInVehicle && Vehicle &&
        sa::shadows::RealTimeShadowManager::DrivingFast(Vehicle->Physics().moveSpeed);

    TArray<sa::shadows::StoredShadow> Blobs;
    Host.Peds.Reset();
    for (FPedRequest& Request : Requests)
    {
        const FPedShadowHost::FPed& Ped = Request.Ped;
        Host.Peds.Add(Ped.Owner, Ped);
        sa::shadows::PedPreRenderInputs& In = Request.In;
        In.shadowStrength = Colours.shadowStrength;
        In.fxQuality = FxQuality;
        In.camera = Camera;
        In.rootBone = Ped.Root;
        const sa::shadows::PedPreRenderShadow Out = sa::shadows::PedPreRenderShadowRequest(In);
        ++Host.Asked;
        Host.Visible += In.visible ? 1 : 0;
        const float Gx = In.rootBone.x - In.camera.x, Gy = In.rootBone.y - In.camera.y;
        Host.TooFar += Gx * Gx + Gy * Gy > 225.f ? 1 : 0;
        Host.NotStanding += In.positionZ - 0.2f > In.spine1Z ? 1 : 0;
        if (Out.realTimeRequested)
        {
            ++Host.RealTime;
            Host.Manager.DoShadowThisFrame(Ped.Owner, true, In.isPlayer1, FxQuality, bFocusDrivingFast);
        }
        if (Out.blob || (Out.blobUnlessRealTime && Host.Manager.SlotOf(Ped.Owner) < 0))
        {
            sa::shadows::PedObjectShadowInputs Blob;
            Blob.rootBone = Ped.Root;
            Blob.camera = Camera;
            Blob.isPlayer = Ped.bPlayer;
            Blob.sphereVisible = Ped.bPlayer || SphereVisible(Request.MatrixPosition);
            Blob.shadowStrength = Colours.shadowStrength;
            Blob.values = TimeCycle.PedShadow();
            if (const auto Stored = sa::shadows::StoreShadowForPedObject(Blob))
            {
                Blobs.Add(*Stored);
            }
        }
    }
    // CRealTimeShadowManager::ReturnRealTimeShadow when the owner is deleted.
    for (int Slot = 0; Slot < sa::shadows::RealTimeShadowManager::kShadows; ++Slot)
    {
        const int32 SlotOwner = Host.Manager.At(Slot).owner;
        if (SlotOwner >= 0 && !Present.Contains(SlotOwner))
        {
            Host.Manager.ReturnRealTimeShadow(SlotOwner);
        }
    }

    // The blobs, in a pool of boxes.
    for (int32 I = 0; I < Blobs.Num(); ++I)
    {
        if (!Host.Blobs.IsValidIndex(I))
        {
            Host.Blobs.Add(Host.MakeProjector(Host.BlobParent.Get()));
        }
        if (Host.PedTexture.IsValid())
        {
            Host.Place(Host.Blobs[I], Blobs[I], GtaOrigin, Host.PedTexture.Get());
        }
    }
    for (int32 I = Host.PedTexture.IsValid() ? Blobs.Num() : 0; I < Host.Blobs.Num(); ++I)
    {
        if (UStaticMeshComponent* Mesh = Host.Blobs[I].Mesh.Get())
        {
            Mesh->SetVisibility(false);
        }
    }

    // The real-time shadows: CRealTimeShadow::Update (the shadow camera's picture of the ped)
    // and StoreRealTimeShadow, for each slot the manager keeps visible.
    int32 Captures = 0;
    TArray<SaPedShadowBlur::FTargets> BlurTargets;
    for (int Slot = 0; Slot < sa::shadows::RealTimeShadowManager::kShadows; ++Slot)
    {
        FPedShadowHost::FCapture& Capture = Host.Captures[static_cast<size_t>(Slot)];
        const sa::shadows::RealTimeShadowManager::Slot& State = Host.Manager.At(Slot);
        const FPedShadowHost::FPed* Ped = State.owner >= 0 ? Host.Peds.Find(State.owner) : nullptr;
        UPrimitiveComponent* Mesh = Ped ? Ped->Mesh.Get() : nullptr;
        std::optional<sa::shadows::StoredShadow> Stored;
        sa::shadows::ShadowLightFrame Light;
        if (Mesh && State.intensity > 0)
        {
            sa::shadows::RealTimeShadowInputs In;
            In.position = Ped->Root;
            In.camera = Camera;
            In.isPlayer = Ped->bPlayer;
            In.sphereVisible = Ped->bPlayer || SphereVisible(Ped->Root);
            In.shadowStrength = Colours.shadowStrength;
            In.fade = State.intensity;
            In.vectorToSun = TimeCycle.VectorToSun();
            Stored = sa::shadows::StoreRealTimeShadow(In, &Light);
        }
        if (!Stored)
        {
            if (UStaticMeshComponent* Box = Capture.Projector.Mesh.Get())
            {
                Box->SetVisibility(false);
            }
            continue;
        }
        if (!Capture.Capture.IsValid())
        {
            UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Host.Actor.Get());
            Target->RenderTargetFormat = RTF_R32f;
            Target->ClearColor = FLinearColor(1.0e9f, 0.0f, 0.0f, 1.0f);
            Target->InitAutoFormat(kShadowRaster, kShadowRaster);
            Target->UpdateResourceImmediate(true);
            USceneCaptureComponent2D* Component = NewObject<USceneCaptureComponent2D>(Host.Actor.Get());
            Component->ProjectionType = ECameraProjectionMode::Orthographic;
            // The render thread blur reads the device depth (0 where the ped is not), the material
            // the scene depth (< 100000 where it is).
            Component->CaptureSource = Host.BlurParent.IsValid() && !Host.bMaterialBlur ? ESceneCaptureSource::SCS_DeviceDepth
                                                                                       : ESceneCaptureSource::SCS_SceneDepth;
            Component->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
            Component->bCaptureEveryFrame = false;
            Component->bCaptureOnMovement = false;
            // The depth of one skinned mesh needs no renderer of its own: as extra passes of the
            // main renderer a capture costs a fraction (docs/notes/frame-time.ru.md, bug 81);
            // -SaShadowCaptureSeparate keeps the separate scene renderer per capture for A/B runs.
            Component->bRenderInMainRenderer = !Host.bSeparateCaptures;
            Component->ShowFlags.SetLighting(false);
            Component->ShowFlags.SetPostProcessing(false);
            Component->ShowFlags.SetAtmosphere(false);
            Component->ShowFlags.SetFog(false);
            Component->ShowFlags.SetDynamicShadows(false);
            Component->TextureTarget = Target;
            Component->SetupAttachment(Host.Actor->GetRootComponent());
            Component->RegisterComponent();
            Capture.Capture = Component;
            Capture.Target.Reset(Target);
            Capture.Projector = Host.MakeProjector(Host.RealTimeParent.Get());
            if (Host.BlurParent.IsValid())
            {
                UTextureRenderTarget2D* Blurred = NewObject<UTextureRenderTarget2D>(Host.Actor.Get());
                Blurred->RenderTargetFormat = RTF_R16f;
                Blurred->ClearColor = FLinearColor::Black;
                Blurred->Filter = TF_Bilinear;      // rwFILTERLINEAR when the shadow is cast
                Blurred->AddressX = TA_Clamp;
                Blurred->AddressY = TA_Clamp;
                Blurred->InitAutoFormat(kBlurredRaster, kBlurredRaster);
                Blurred->UpdateResourceImmediate(true);
                Capture.Blurred.Reset(Blurred);
                if (Host.bMaterialBlur)
                {
                    UMaterialInstanceDynamic* Blur = UMaterialInstanceDynamic::Create(Host.BlurParent.Get(), Host.Actor.Get());
                    Blur->SetTextureParameterValue(TEXT("Capture"), Target);
                    Capture.Blur.Reset(Blur);
                }
                else
                {
                    const auto Raster = [&Host](ETextureRenderTargetFormat Format, int32 Size)
                    {
                        UTextureRenderTarget2D* Made = NewObject<UTextureRenderTarget2D>(Host.Actor.Get());
                        Made->RenderTargetFormat = Format;
                        Made->ClearColor = FLinearColor::Black;
                        Made->Filter = TF_Bilinear;
                        Made->AddressX = TA_Clamp;
                        Made->AddressY = TA_Clamp;
                        Made->InitAutoFormat(Size, Size);
                        Made->UpdateResourceImmediate(true);
                        return Made;
                    };
                    Capture.Binary.Reset(Raster(RTF_R8, kShadowRaster));
                    Capture.PingA.Reset(Raster(RTF_R32f, kBlurredRaster));
                    Capture.PingB.Reset(Raster(RTF_R32f, kBlurredRaster));
                }
            }
        }
        USceneCaptureComponent2D* Component = Capture.Capture.Get();
        // CRealTimeShadow::SetShadowedObject and Update: the camera on the clump's bounding sphere
        // (here the skinned asset's bounds), frustum radius * 1.1, backed off by half its far plane
        // (CShadowCamera::SetCenter), looking along the light's at with its up.
        // (here the skinned asset's bounds; CJ's clothes body: the bounds of its skinned vertices)
        const UPoseableMeshComponent* Poseable = Cast<UPoseableMeshComponent>(Mesh);
        const FBoxSphereBounds Bounds = Poseable
            ? Poseable->GetSkinnedAsset()->GetBounds().TransformBy(Poseable->GetComponentTransform())
            : Mesh->Bounds;
        const double Radius = Bounds.SphereRadius * kFrustumScale;
        const FVector At(Light.at.x, -Light.at.y, Light.at.z);
        const FVector Up(Light.up.x, -Light.up.y, Light.up.z);
        Component->OrthoWidth = static_cast<float>(2.0 * Radius);
        Component->SetWorldLocationAndRotation(Bounds.Origin - At * Radius, FRotationMatrix::MakeFromXZ(At, Up).ToQuat());
        Component->ClearShowOnlyComponents();
        Component->ShowOnlyComponent(Mesh);
        if (!Host.bDiagNoCapture)
        {
            Component->CaptureScene();
        }
        ++Captures;
        UTexture* Picture = Capture.Target.Get();
        if (Capture.Blurred.IsValid() && !Host.bDiagNoBlur)
        {
            // CShadowCamera::RasterResample (0x706070) and four RasterBlur passes (0x706170).
            if (Capture.Blur.IsValid())
            {
                UKismetRenderingLibrary::DrawMaterialToRenderTarget(GetWorld(), Capture.Blurred.Get(), Capture.Blur.Get());
            }
            else
            {
                SaPedShadowBlur::FTargets& Blur = BlurTargets.AddDefaulted_GetRef();
                Blur.Capture = Capture.Target->GameThread_GetRenderTargetResource();
                Blur.Binary = Capture.Binary->GameThread_GetRenderTargetResource();
                Blur.PingA = Capture.PingA->GameThread_GetRenderTargetResource();
                Blur.PingB = Capture.PingB->GameThread_GetRenderTargetResource();
                Blur.Out = Capture.Blurred->GameThread_GetRenderTargetResource();
                if (FParse::Param(SaCommandLine(), TEXT("SaPedShadowBlurDump")) && FPlatformTime::Seconds() >= Host.NextBlurDump)
                {
                    Host.NextBlurDump = FPlatformTime::Seconds() + 2.0;
                    Blur.bDump = true;
                }
            }
            Picture = Capture.Blurred.Get();
        }
        Host.Place(Capture.Projector, *Stored, GtaOrigin, Picture);
        // Not in the executable ("Shadow darkness: Even", bug 322, ADR 0179). At the same timecycle
        // strength s the executable darkens the real-time shadow by up to I / 255 * 128 / 255 (I =
        // trunc(fade * 0.01 * s), the gradient row 0 of DrawBlurryRaster2) and the stencil shadows
        // by ((s * 50) >> 8) / 255 (RenderStencilShadows 0x7113B0): CJ's about 2.6 times darker.
        // The intensity is scaled so its darkest point darkens like a stencil shadow; the fade
        // stays. Without stencil shadows (FX quality Low, the Modern sun) nothing changes.
        const uint8 StencilAlpha = Host.bEvenDarkness ? StencilShadowAlpha() : 0;
        if (StencilAlpha > 0 && Colours.shadowStrength > 0)
        {
            const float Peak = Capture.Blurred.IsValid() ? 128.0f / 255.0f : 1.0f;
            const float Scale = (StencilAlpha / 255.0f) / (Peak * static_cast<float>(Colours.shadowStrength) / 255.0f);
            if (Scale < 1.0f)
            {
                if (UMaterialInstanceDynamic* Material = Capture.Projector.Material.Get())
                {
                    Material->SetScalarParameterValue(TEXT("ShadowIntensity"), static_cast<float>(Stored->red) / 255.0f * Scale);
                }
            }
            if (!Host.bLoggedEven)
            {
                Host.bLoggedEven = true;
                UE_LOG(LogSaPedShadows, Display, TEXT("Ped shadows: real-time shadows darken like the stencil shadows "
                    "(intensity x %.3f at strength %d; -SaPedShadowExeDarkness keeps the executable's, ADR 0179)."),
                    FMath::Min(Scale, 1.0f), static_cast<int32>(Colours.shadowStrength));
            }
        }
    }
    SaPedShadowBlur::Enqueue(MoveTemp(BlurTargets));
    {
        TArray<TWeakObjectPtr<UStaticMeshComponent>> Meshes;
        for (const FPedShadowHost::FProjector& Blob : Host.Blobs)
        {
            Meshes.Add(Blob.Mesh);
        }
        for (const FPedShadowHost::FCapture& Capture : Host.Captures)
        {
            Meshes.Add(Capture.Projector.Mesh);
        }
        TArray<FBoxSphereBounds> Boxes;
        VisibleBoxes(Meshes, Boxes);
        if (!Host.bDiagNoMark)
        {
            MarkCarsUnderPedShadows(GetWorld(), Host.MarkedCars, Boxes, kNoPedShadowStencil);
        }
    }
    CSV_CUSTOM_STAT(SaUnreal, PedShadowCaptures, Captures, ECsvCustomStatOp::Set);
    CSV_CUSTOM_STAT(SaUnreal, PedShadowBlobs, Blobs.Num(), ECsvCustomStatOp::Set);
    if (const double Now = FPlatformTime::Seconds(); Now >= Host.NextReport)
    {
        int32 Held = 0, Lit = 0;
        for (int Slot = 0; Slot < sa::shadows::RealTimeShadowManager::kShadows; ++Slot)
        {
            Held += Host.Manager.At(Slot).owner >= 0 ? 1 : 0;
            Lit += Host.Manager.At(Slot).intensity > 0 ? 1 : 0;
        }
        UE_LOG(LogSaPedShadows, Display,
            TEXT("Ped shadows: effects %d, strength %d; requests %d (visible %d, beyond 15 m %d, spine below %d), real-time %d; slots held %d, lit %d; captures this frame %d, blobs %d."),
            FxQuality, static_cast<int32>(Colours.shadowStrength), Host.Asked, Host.Visible, Host.TooFar, Host.NotStanding,
            Host.RealTime, Held, Lit, Captures, Blobs.Num());
        Host.NextReport = Now + 5.0;
        Host.Asked = Host.RealTime = Host.Visible = Host.TooFar = Host.NotStanding = 0;
    }
}
