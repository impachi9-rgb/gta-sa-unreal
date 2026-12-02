// The jetpack (JetPack.h, docs/notes/jetpack.ru.md): CTaskSimpleJetPack in CJ's primary slot.
// The Jetpack cheat (CCheat::JetpackCheat 0x439600), the jetpack pickup and -SaJetPack start it as
// the exe's CEventScriptCommand would; ProcessPed runs in CWorld::Process's ped step, the model,
// the jetballs and the thruster FX are drawn with the pose (CPed::Render -> RenderJetPack).
#include "SaBootstrapGameMode.h"

#include "SaAudio.h"
#include "SaProfile.h"
#include "SaBootstrapFx.h"
#include "SaWeaponContent.h"

#include "AnimManagerMoveAnims.h"
#include "EntityLighting.h"
#include "Fx.h"
#include "JetPack.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "PedFall.h"
#include "PedPhysics.h"
#include "ProceduralMeshComponent.h"
#include "VehiclePad.h"
#include "WeaponInfo.h"
#include "SaRenderOnly.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaJetPack, Log, All);

namespace {

constexpr std::int32_t kJetPackModel = 0x172; // MODEL_JETPACK
constexpr int32 kBoneSpine1 = 3;               // the hierarchy's fourth matrix (+0xC0), BONE_SPINE1
constexpr std::int32_t kAnimIdle = 3;          // ANIM_ID_IDLE

// A transform of the ped's frame (GTA axes) into the world.
sa::Matrix PedFrameToWorld(const FTransform& Local, const sa::Matrix& M)
{
    const auto Dir = [&M](const FVector& V) {
        const float X = static_cast<float>(V.X), Y = static_cast<float>(V.Y), Z = static_cast<float>(V.Z);
        return sa::Vector3{M.right.x * X + M.forward.x * Y + M.up.x * Z, M.right.y * X + M.forward.y * Y + M.up.y * Z,
            M.right.z * X + M.forward.z * Y + M.up.z * Z};
    };
    sa::Matrix W;
    W.right = Dir(Local.GetUnitAxis(EAxis::X));
    W.forward = Dir(Local.GetUnitAxis(EAxis::Y));
    W.up = Dir(Local.GetUnitAxis(EAxis::Z));
    const sa::Vector3 P = Dir(Local.GetLocation());
    W.position = {P.x + M.position.x, P.y + M.position.y, P.z + M.position.z};
    return W;
}

sa::AnimRwMatrix RwOf(const sa::Matrix& M)
{
    sa::AnimRwMatrix R;
    R.right = M.right;
    R.up = M.forward;
    R.at = M.up;
    R.pos = M.position;
    return R;
}

} // namespace

void ASaBootstrapGameMode::JetPackMissing(const TCHAR* What)
{
    if (!JetPackMissingLogged.Contains(What))
    {
        JetPackMissingLogged.Add(What);
        UE_LOG(LogSaJetPack, Warning, TEXT("JetPack: %s is not ported."), What);
    }
}

void ASaBootstrapGameMode::StartJetPack(const TCHAR* Why)
{
    // CCheat::JetpackCheat: only when CPedIntelligence::GetTaskJetPack is null; the task is
    // new CTaskSimpleJetPack(nullptr, 10.0, 0, nullptr) given through CEventScriptCommand.
    if (PedJetPack.IsSet() || !PedActor)
    {
        return;
    }
    if (PlayerInVehicle)
    {
        JetPackMissing(TEXT("the jetpack's script command event for a player in a vehicle"));
        return;
    }
    bJetPackPending = true;
    UE_LOG(LogSaJetPack, Display, TEXT("JetPack: requested (%s)."), Why);
}

bool ASaBootstrapGameMode::JetPackArmWeapon() const
{
    // ProcessControlInput (0x67E7E5): an instant-hit weapon aimed with the arm, and the primary
    // default task CTaskSimplePlayerOnFoot (always so on foot here), processes the weapon.
    if (!PedJetPack.IsSet() || !WeaponsLoaded)
    {
        return false;
    }
    const std::int32_t Type = PedWeaponSlots.Active().type;
    const sa::WeaponInfo* Info = WeaponTable.Get(Type, PedWeaponOwner(Type).skill);
    return Info && Info->fire == sa::WeaponFire::InstantHit && Info->Has(sa::weapon_flag::AimWithArm);
}

void ASaBootstrapGameMode::StepJetPack(sa::PedPhysicsState& Ped, sa::PedPhysicsFrameInput& Frame)
{
    if (!bJetPackCommandLineRead)
    {
        // -SaJetPack: the jetpack from the first on-foot step, as the cheat gives it.
        bJetPackCommandLineRead = true;
        if (FParse::Param(SaCommandLine(), TEXT("SaJetPack")))
        {
            StartJetPack(TEXT("-SaJetPack"));
        }
    }
    if (bJetPackPending && !PedJetPack.IsSet())
    {
        // CEventScriptCommand's response replaces the primary task; aborting the jump and fall
        // tasks is not ported, so the start waits until they have ended.
        if (PedIntelligence && PedIntelligence->HasActiveTask())
        {
            JetPackMissing(TEXT("aborting the jump/fall tasks for the jetpack (the start waits)"));
        }
        else
        {
            PedJetPack.Emplace(sa::JetPackTask::Make(10.f, 0));
            bJetPackPending = false;
            JetPackStartZ = Ped.matrix.position.z;
            JetPackLogSteps = 0;
            UE_LOG(LogSaJetPack, Display, TEXT("JetPack: on at %.2f, %.2f, %.2f."), Ped.matrix.position.x,
                Ped.matrix.position.y, Ped.matrix.position.z);
        }
    }
    if (!PedJetPack.IsSet())
    {
        return;
    }
    sa::JetPackTask& Task = PedJetPack.GetValue();
    sa::PlayerPedState& Player = PedPlayer.State();

    sa::JetPackPed J;
    J.matrix = Ped.matrix;
    J.moveSpeed = Ped.moveSpeed;
    J.mass = Ped.mass;
    J.physicalFlags = static_cast<std::uint8_t>(Ped.physicalFlags & 0xFFu);
    J.isStanding = (Ped.pedFlags[0] & sa::PedFlag::kIsStanding) != 0;
    J.wasStanding = (Ped.pedFlags[0] & sa::PedFlag::kWasStanding) != 0;
    J.moveState = static_cast<std::int32_t>(Player.moveState);
    J.health = Ped.health;
    J.currentRotation = Player.currentRotation;
    J.aimingRotation = Player.aimingRotation;
    J.isPlayer = Ped.pedType == 0 || Ped.pedType == 1;
    J.hasPlayerData = true;
    J.moveBlendRatio = Player.moveBlendRatio;
    J.hasTargetedObject = false; // CPlayerPed::m_pTargetedObject is not ported
    JetPackMissing(TEXT("CPlayerPed::m_pTargetedObject (the push away from a targeted object)"));

    sa::JetPackFrame F;
    F.timeStep = Timer.State().timeStep;
    F.timeInMilliseconds = Timer.State().timeInMilliseconds;
    F.useMouse3rdPerson = MenuSettings.controlMethod == 0;
    F.cameraFront = PedCameraForward;
    F.lookDirection = 3; // LOOKING_DIRECTION_FORWARD: the on-foot camera's look behind is not ported
    F.cameraOrientation = PedCameraOrientation;
    // CalculateGroundHeight(ENTITY_BB_TOP): the collision ground under the camera stands in, as
    // for the streaming's ENTITY_BB_BOTTOM (SaBootstrapGameModeStreaming.cpp).
    bool Found = false;
    const sa::Vector3 Camera = StepCameraPosition(nullptr);
    const float Ground = Collision.FindGroundZFor3DCoord(Camera, &Found);
    F.groundHeightBbTop = Found ? Ground : 0.f;
    F.armWeaponWithPlayerOnFoot = JetPackArmWeapon();
    F.pad.walkUpDown = PedPad.GetPedWalkUpDown();
    F.pad.walkLeftRight = PedPad.GetPedWalkLeftRight();
    F.pad.brake = sa::GetBrake(PedPad);
    F.pad.accelerate = sa::GetAccelerate(PedPad);
    F.pad.exitVehicle = PedPad.GetExitVehicle();
    F.pad.target = PedPad.GetTarget();
    F.pad.lookBehind = sa::GetLookBehindForCar(PedPad);
    F.pad.lookLeft = sa::GetLookLeft(PedPad);
    F.pad.lookRight = sa::GetLookRight(PedPad);
    F.rand = [this] { return static_cast<std::int32_t>(Random.Next()); };

    const bool ModelLoaded = WeaponModelPaths.Contains(kJetPackModel);
    const bool StandingAtAnims = J.isStanding;
    sa::JetPackRequests R;
    if (PedIntelligence && PedIntelligence->HasActiveTask())
    {
        // An event's response took the primary slot, which MakeAbortable allowed (below).
        Task.MakeAbortable(J, R);
    }
    const bool Ended = Task.ProcessPed(J, F, ModelLoaded, R);

    // Back into the ped.
    Ped.moveSpeed = J.moveSpeed;
    Ped.pedFlags[0] = J.isStanding ? (Ped.pedFlags[0] | sa::PedFlag::kIsStanding) : (Ped.pedFlags[0] & ~sa::PedFlag::kIsStanding);
    if (J.checkColAboveHead)
    {
        Frame.checkColAboveHead = true; // set after CPed::ProcessControl clears it
    }
    Player.aimingRotation = J.aimingRotation;
    Ped.aimingRotation = J.aimingRotation;
    Player.moveBlendRatio = J.moveBlendRatio;
    Player.moveState = static_cast<sa::PedMoveState>(J.moveState);
    if (++JetPackLogSteps % 30 == 0)
    {
        UE_LOG(LogSaJetPack, Display, TEXT("JetPack: flying, %.2f m above the start, speed z %.3f, thrust %d, strafe %.2f."),
            Ped.matrix.position.z - JetPackStartZ, Ped.moveSpeed.z, static_cast<int32>(Task.thrustFwd), Task.thrustStrafe);
    }

    // ProcessAnims: the idle in the air, the real move anim on the ground.
    if (R.animsNeeded)
    {
        if (!StandingAtAnims)
        {
            PedAnims.BlendAnimation(PedClump, PedAnimGroup, kAnimIdle, 4.f);
        }
        else
        {
            sa::PlayerControlInputs In = PedControlInputs();
            sa::PlayerControlOutputs Out;
            sa::AnimManagerMoveAnims MoveAnims(PedAnims, PedClump, PedPlayer, In.statsHeadingChangeRate);
            PedPlayer.SetRealMoveAnim(PedPad, In, MoveAnims, Out);
        }
    }
    else if (!ModelLoaded)
    {
        JetPackMissing(TEXT("content/weapons/jetpack.glb (the task waits for MODEL_JETPACK)"));
    }

    // CPed::RemoveWeaponWhenEnteringVehicle(1) / ReplaceWeaponWhenExitingVehicle.
    if (WeaponsLoaded && R.removeWeapon)
    {
        PedWeaponSlots.RemoveWeaponWhenEnteringVehicle(WeaponTable, 1, true, bPlayerCanDoDriveBy);
    }
    if (WeaponsLoaded && R.replaceWeapon)
    {
        PedWeaponSlots.ReplaceWeaponWhenExitingVehicle(WeaponTable, true);
    }
    if (R.createPickup)
    {
        CreateJetPackPickup(R.pickupNear);
    }

    // CAEPedAudioEntity of CJ: TurnOnJetPack, UpdateJetPack and TurnOffJetPack on its three loops.
    if (Audio)
    {
        if (R.audioTurnOn)
        {
            Audio->PlayerJetPackOn();
        }
        if (R.audioUpdate)
        {
            Audio->PlayerJetPackUpdate(R.audioThrustFwd, R.audioThrustAngle);
        }
        if (R.audioTurnOff)
        {
            Audio->PlayerJetPackOff();
        }
    }
    else if (R.audioTurnOn)
    {
        JetPackMissing(TEXT("the jetpack's sounds (the audio engine is off)"));
    }
    if (R.killFx)
    {
        FSaFxHost* Fx = JetPackFxHost();
        for (int32& System : JetPackFx)
        {
            if (Fx && System >= 0 && Fx->Manager().Get(System))
            {
                Fx->Manager().Kill(System);
            }
            System = -1;
        }
    }
    // MakeAbortable (0x67E6E0) for the events CPedIntelligence answers next step: a damage event
    // only when the ped is dead and standing or in water; the on-fire event (always for a player)
    // and events of priority 63 and above are not told apart here.
    if (PedIntelligence)
    {
        const bool Submerged = (Ped.physicalFlags & sa::PedPhysicalFlag::kSubmergedInWater) != 0;
        PedIntelligence->defaultTaskAbortable = Ended || (!(J.health > 0.f) && (J.isStanding || Submerged));
    }
    JetPackMissing(TEXT("MakeAbortable for the on-fire event and events of priority 63 and above"));
    if (Ended)
    {
        PedJetPack.Reset();
        UE_LOG(LogSaJetPack, Display, TEXT("JetPack: off at %.2f, %.2f, %.2f."), Ped.matrix.position.x,
            Ped.matrix.position.y, Ped.matrix.position.z);
        if (JetPackMesh)
        {
            JetPackMesh->SetVisibility(false);
        }
    }
}

void ASaBootstrapGameMode::PlaceJetPackModel(const TArray<FTransform>& Global)
{
    if (!PedJetPack.IsSet() || !PedActor)
    {
        if (JetPackMesh)
        {
            JetPackMesh->SetVisibility(false);
        }
        return;
    }
    sa::JetPackTask& Task = PedJetPack.GetValue();
    sa::JetPackPed J;
    J.aimingRotation = PedPlayer.State().aimingRotation;
    J.currentRotation = PedPlayer.State().currentRotation;
    J.isStanding = (PedPhysics.pedFlags[0] & sa::PedFlag::kIsStanding) != 0;
    J.wasStanding = (PedPhysics.pedFlags[0] & sa::PedFlag::kWasStanding) != 0;
    sa::JetBallRotation Balls[2];
    sa::JetPackRequests R;
    const bool Drawn = Task.RenderJetBalls(J, Timer.State().timeInMilliseconds, Balls, R);
    FSaFxHost* Fx = JetPackFxHost();
    if (!Drawn)
    {
        for (int32& System : JetPackFx)
        {
            if (Fx && System >= 0 && Fx->Manager().Get(System))
            {
                Fx->Manager().Kill(System);
            }
            System = -1;
        }
        if (JetPackMesh)
        {
            JetPackMesh->SetVisibility(false);
        }
        return;
    }
    float LegZ = 0.f, LegY = 0.f;
    if (Task.RollAndPitch(J, LegZ, LegY))
    {
        JetPackMissing(TEXT("ApplyRollAndPitch's thigh rotations (CPed::PreRenderAfterTest)"));
    }

    // RenderJetPack: the spine's matrix, translated by (0.1, 0.08, 0) and turned 90 degrees
    // about y, both before it.
    int32 Frame = INDEX_NONE;
    for (int32 I = 0; I < static_cast<int32>(PedClump.frames.size()); ++I)
    {
        if (PedClump.frames[I].boneId == kBoneSpine1)
        {
            Frame = I;
        }
    }
    if (Frame == INDEX_NONE || !Global.IsValidIndex(Frame))
    {
        return;
    }
    if (!WeaponModels.Contains(kJetPackModel))
    {
        const FString* Path = WeaponModelPaths.Find(kJetPackModel);
        FSaWeaponModel Loaded;
        FString Error;
        if (!Path || !SaLoadWeaponModel(*Path, Loaded, Error))
        {
            UE_LOG(LogSaJetPack, Warning, TEXT("JetPack: model %d: %s"), kJetPackModel, Path ? *Error : TEXT("no glb"));
            WeaponModels.Add(kJetPackModel, FSaWeaponModel());
        }
        else
        {
            WeaponModels.Add(kJetPackModel, MoveTemp(Loaded));
        }
    }
    const FSaWeaponModel& Model = WeaponModels[kJetPackModel];
    if (!JetPackMesh)
    {
        JetPackMesh = NewObject<UProceduralMeshComponent>(PedActor);
        JetPackMesh->SetupAttachment(PedActor->GetRootComponent());
        SaRenderOnly(*JetPackMesh);
        JetPackMesh->RegisterComponent();
        UMaterialInterface* Opaque = LoadObject<UMaterialInterface>(nullptr,
            PedVertexLighting ? TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex.M_GtaPedVertex") : TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed"));
        for (int32 Index = 0; Index < Model.Parts.Num(); ++Index)
        {
            const FSaWeaponPart& Part = Model.Parts[Index];
            TArray<FVector> Positions;
            Positions.Init(FVector::ZeroVector, Part.Positions.Num());
            TArray<FVector2D> Uvs;
            for (const FVector2f& Uv : Part.Uvs)
            {
                Uvs.Add(FVector2D(Uv));
            }
            JetPackMesh->CreateMeshSection_LinearColor(Index, Positions, Part.Triangles, TArray<FVector>(), Uvs,
                TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
            if (Opaque)
            {
                // The model's raster (Jetpac8bit128 of jetpack.txd), as for the weapon in the hand.
                UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Opaque, JetPackMesh);
                if (Model.Images.IsValidIndex(Part.Image))
                {
                    Material->SetTextureParameterValue(TEXT("BaseColorTexture"),
                        SaMakeWeaponTexture(Model.Images[Part.Image], JetPackMesh));
                }
                else
                {
                    JetPackMissing(TEXT("the jetpack's texture (a part of jetpack.glb has no image)"));
                }
                JetPackMesh->SetMaterial(Index, Material);
            }
        }
    }
    JetPackMesh->SetVisibility(true);

    const FTransform Pack = FTransform(FQuat(FVector(0, 1, 0), FMath::DegreesToRadians(90.f))) *
        FTransform(FVector(0.1, 0.08, 0.0)) * Global[Frame];
    // The jetballs: the frame's modelling matrix becomes RwMatrixRotate(x axis, x, REPLACE) then
    // (y axis, y, PRECONCAT), its position (+0x40) kept, so each ball turns about its own frame's
    // origin (+-0.387, -0.229, 0.175 in the pack), y first, then x (bug 282).
    FTransform BallToPed[2];
    const FSaWeaponPart* BallPart[2] = {};
    for (const FSaWeaponPart& Part : Model.Parts)
    {
        if (Part.Node == TEXT("jetball1") || Part.Node == TEXT("jetball2"))
        {
            BallPart[Part.Node == TEXT("jetball1") ? 0 : 1] = &Part;
        }
    }
    for (int32 Ball = 0; Ball < 2; ++Ball)
    {
        const FQuat X(FVector(1, 0, 0), FMath::DegreesToRadians(Balls[Ball].x));
        const FQuat Y(FVector(0, 1, 0), FMath::DegreesToRadians(Balls[Ball].y));
        const FVector Origin = BallPart[Ball] ? BallPart[Ball]->NodeToClump.GetLocation() : FVector::ZeroVector;
        BallToPed[Ball] = FTransform(Y) * FTransform(X) * FTransform(Origin) * Pack;
    }
    if (!BallPart[0] || !BallPart[1])
    {
        JetPackMissing(TEXT("a jetball frame in jetpack.glb (the ball turns about the pack's origin)"));
    }
    // CPed::Render draws the jetpack inside the ped's SetupLighting, as the weapon in the hand:
    // M_GtaPedVertex takes the ped's lights per vertex (bug 283).
    const sa::Matrix& PedMatrix = PedPhysics.matrix;
    for (int32 Index = 0; Index < Model.Parts.Num(); ++Index)
    {
        const FSaWeaponPart& Part = Model.Parts[Index];
        const bool IsBall = &Part == BallPart[0] || &Part == BallPart[1];
        const FTransform& Place = &Part == BallPart[0] ? BallToPed[0] : &Part == BallPart[1] ? BallToPed[1] : Pack;
        TArray<FVector> Positions, Normals;
        TArray<FColor> Colours;
        for (int32 V = 0; V < Part.Positions.Num(); ++V)
        {
            // A ball's vertices go back into its frame before the frame's new matrix places them.
            const FVector Local = IsBall ? Part.NodeToClump.InverseTransformPosition(FVector(Part.Positions[V])) : FVector(Part.Positions[V]);
            const FVector LocalN = IsBall ? Part.NodeToClump.InverseTransformVectorNoScale(FVector(Part.Normals[V])) : FVector(Part.Normals[V]);
            const FVector P = Place.TransformPosition(Local);
            const FVector N = Place.TransformVectorNoScale(LocalN);
            Positions.Add(FVector(P.X, -P.Y, P.Z) * 100.0);
            Normals.Add(FVector(N.X, -N.Y, N.Z).GetSafeNormal());
            if (PedVertexLighting)
            {
                const float Nx = static_cast<float>(N.X), Ny = static_cast<float>(N.Y), Nz = static_cast<float>(N.Z);
                const sa::Vector3 World{PedMatrix.right.x * Nx + PedMatrix.forward.x * Ny + PedMatrix.up.x * Nz,
                    PedMatrix.right.y * Nx + PedMatrix.forward.y * Ny + PedMatrix.up.y * Nz,
                    PedMatrix.right.z * Nx + PedMatrix.forward.z * Ny + PedMatrix.up.z * Nz};
                const sa::VertexColour Lit = sa::LightPedVertex(PedLights, World);
                Colours.Add(FColor(static_cast<uint8>(FMath::RoundToInt(Lit.red * 255.f)),
                    static_cast<uint8>(FMath::RoundToInt(Lit.green * 255.f)), static_cast<uint8>(FMath::RoundToInt(Lit.blue * 255.f)), 255));
            }
        }
        CSV_CUSTOM_STAT(SaUnreal, ProcSectionsJetPack, 1, ECsvCustomStatOp::Accumulate);
        JetPackMesh->UpdateMeshSection(Index, Positions, Normals, TArray<FVector2D>(), PedVertexLighting ? Colours : TArray<FColor>(),
            TArray<FProcMeshTangent>());
    }

    // DoJetPackEffect: a "jetpack" system on each jetball, offset (0, 0, -0.15), local particles,
    // its constant time the key time. FxSystem_c::SetMatrix / CopyParentMatrix are not in the
    // port's FX manager: the system's parent is the jetball's world matrix itself.
    if (!Fx)
    {
        JetPackMissing(TEXT("the thruster FX (no effects.fxp)"));
        return;
    }
    sa::fx::Manager& M = Fx->Manager();
    bool Created = false;
    for (int32 Ball = 0; Ball < 2; ++Ball)
    {
        const sa::AnimRwMatrix Parent = RwOf(PedFrameToWorld(BallToPed[Ball], PedPhysics.matrix));
        if (JetPackFx[Ball] < 0 || !M.Get(JetPackFx[Ball]))
        {
            JetPackFx[Ball] = Fx->Create("jetpack", sa::Vector3{}, &Parent, false);
            if (JetPackFx[Ball] >= 0)
            {
                M.Play(JetPackFx[Ball], Fx->World());
                M.SetLocalParticles(JetPackFx[Ball], true);
                Created = true;
            }
        }
        if (JetPackFx[Ball] >= 0)
        {
            M.SetParentMatrix(JetPackFx[Ball], Parent);
            M.SetOffsetPos(JetPackFx[Ball], sa::Vector3{0.f, 0.f, -0.15f});
        }
    }
    const float KeyTime = Task.UpdateFxKeyTime(Created);
    Task.hasFx[0] = JetPackFx[0] >= 0;
    Task.hasFx[1] = JetPackFx[1] >= 0;
    for (int32 Ball = 0; Ball < 2; ++Ball)
    {
        if (JetPackFx[Ball] >= 0)
        {
            M.SetConstTime(JetPackFx[Ball], true, KeyTime);
        }
    }
}
