#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaUserFiles.h"

#include "AnimManagerMoveAnims.h"
#include "BikeRiderAnims.h"
#include "KnockOffBike.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include <cmath>
#include "SaGltfAnimations.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaBikeRider, Log, All);

namespace {
FTransform Transform(const sa::Matrix& M)
{
    return FTransform(FMatrix(FVector(M.right.x, M.right.y, M.right.z),
        FVector(M.forward.x, M.forward.y, M.forward.z), FVector(M.up.x, M.up.y, M.up.z),
        FVector(M.position.x, M.position.y, M.position.z)));
}
sa::Matrix Matrix(const FTransform& T)
{
    const auto V = [](const FVector& P) { return sa::Vector3{float(P.X), float(P.Y), float(P.Z)}; };
    return {V(T.GetUnitAxis(EAxis::X)), V(T.GetUnitAxis(EAxis::Y)), V(T.GetUnitAxis(EAxis::Z)),
            V(T.GetTranslation())};
}
}

bool ASaBootstrapGameMode::LoadVehicleEntryAnimations(int32 Group)
{
    // CTaskComplexEnterCar has the vehicle anim group's block streamed in (CAnimManager's block of
    // CVehicleAnimGroup::GetGroup) before the door offsets and the entry clips are read; a group
    // outside the "ped" block (the monster truck's, bug 98) had none here: no door offset, the
    // door point inside the body, CJ ran into the truck.
    if (Group < 0 || Group >= int32(PedAnims.Definitions().size())) return false;
    const auto& Definition = PedAnims.Definitions()[Group];
    const auto* Block = PedAnims.GetAnimationBlock(Definition.blockName);
    if (Block && Block->loaded) return true;
    const FString BlockName = UTF8_TO_TCHAR(Definition.blockName.c_str());
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot)) return false;
    TMap<FString, sa::AnimClip> Clips;
    FString Error;
    if (!SaLoadGltfAnimations(FPaths::Combine(ContentRoot, TEXT("anims"), BlockName + TEXT(".glb")), {}, Clips, Error))
    {
        UE_LOG(LogSaBikeRider, Error, TEXT("Vehicle entry anims %s: %s"), *BlockName, *Error);
        return false;
    }
    std::vector<sa::AnimBlendHierarchy> Hierarchies;
    std::string CoreError;
    for (const auto& Pair : Clips)
    {
        sa::AnimBlendHierarchy H;
        if (!sa::BuildAnimBlendHierarchy(Pair.Value, H, &CoreError))
        {
            UE_LOG(LogSaBikeRider, Error, TEXT("Vehicle entry clip %s: %hs"), *Pair.Key, CoreError.c_str());
            return false;
        }
        Hierarchies.push_back(std::move(H));
    }
    PedAnims.LoadAnimBlock(Definition.blockName, std::move(Hierarchies));
    PedAnims.CreateAnimAssocGroups();
    UE_LOG(LogSaBikeRider, Display, TEXT("Vehicle entry anims: block %s for group %d loaded."), *BlockName, Group);
    return true;
}

int32 ASaBootstrapGameMode::BikeRideGroup(ASaVehicle& Car)
{
    if (!Car.Model().IsBike) return -1;
    const bool Bmx = Car.Physics().kind == sa::VehicleKind::Bmx;
    int FirstGroup = -1;
    for (int I = 0; I < int(PedAnims.Definitions().size()); ++I)
        if (Car.Model().AnimationBlock.Equals(UTF8_TO_TCHAR(PedAnims.Definitions()[I].blockName.c_str()), ESearchCase::IgnoreCase))
        {
            FirstGroup = I;
            break;
        }
    // CBike::CBike 0x6BF4B5..0x6BF4C7 / CBmx::CBmx 0x6BF87C..0x6BF896: the block's first group,
    // clamped to the bike (2..6) or BMX (7..9) groups. Handling's anim group is another value
    // (a BMX's is 9, its ride group 7).
    const int RideGroup = sa::BikeRideGroupFromBlock(FirstGroup, Bmx);
    if (!LoadVehicleEntryAnimations(RideGroup)) return -1;
    Car.Physics().bike.animGroup = RideGroup;
    return RideGroup;
}

sa::InCarAnimation ASaBootstrapGameMode::OccupantInCarAnimation(ASaVehicle& Car, int32 Seat)
{
    // CCarEnterExit::AddInCarAnim (0x64F720): a bike's rider and passenger take BIKE_RIDE (194)
    // of the bike's ride group, as the player does (StartVehicleSitting).
    const int32 RideGroup = BikeRideGroup(Car);
    if (Car.Model().IsBike && RideGroup < 0)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaBikeRider, Error, TEXT("Bike occupant: no ride group for %s (block %s); the ped sits as in a car."),
                *Car.Model().Name, *Car.Model().AnimationBlock);
        }
    }
    else if (RideGroup >= 0)
    {
        static TSaPerRun<bool> bLoggedAnims;
        if (!bLoggedAnims)
        {
            bLoggedAnims = true;
            UE_LOG(LogSaBikeRider, Display, TEXT("Bike occupant: %s ride group %d, BIKE_RIDE; CBike::ProcessDrivingAnims for "
                "riders other than the player (lean, pedals) is not ported."), *Car.Model().Name, RideGroup);
        }
    }
    return sa::AddInCarAnimation(Seat < 0, (Car.Handling().modelFlags & 4) != 0, 0, false, RideGroup);
}

FTransform ASaBootstrapGameMode::OccupantSeatTransform(const ASaVehicle& Car, int32 Seat) const
{
    const FSaVehicleModel& Model = Car.Model();
    // The local frame: the drawn chassis (a bike's lean matrix included) carries the ped.
    const sa::Matrix Local = Model.IsBike
        ? sa::PedPositionOnBike(sa::Matrix{}, sa::BikeDriverSeat(Car.Physics()), Model.BackSeat, Seat)
        : sa::PedPositionInCar(sa::Matrix{}, Model.FrontSeat, Model.BackSeat, Seat, Model.AnimGroup);
    const FMatrix U(FVector(Local.right.x, -Local.right.y, Local.right.z),
        FVector(-Local.forward.x, Local.forward.y, -Local.forward.z), FVector(Local.up.x, -Local.up.y, Local.up.z),
        FVector(Local.position.x * 100., -Local.position.y * 100., Local.position.z * 100.));
    return FTransform(U);
}

bool ASaBootstrapGameMode::LoadBikeRiderAnimations()
{
    if (!Vehicle || !VehicleSession || !Vehicle->Model().IsBike) return false;
    if (VehicleSession->RiderLoaded) return true;
    const FSaVehicleModel& Model = Vehicle->Model();
    const int RideGroup = BikeRideGroup(*Vehicle);
    if (RideGroup < 0)
    {
        UE_LOG(LogSaBikeRider, Error, TEXT("Bike rider %s: block %s not loaded."), *Model.Name, *Model.AnimationBlock);
        return false;
    }
    if (!PedAnims.GetAnimAssociation(RideGroup, 194))
    {
        UE_LOG(LogSaBikeRider, Error, TEXT("Bike rider: group %d has no BIKE_RIDE."), RideGroup);
        return false;
    }
    VehicleSession->RiderLoaded = true;
    UE_LOG(LogSaBikeRider, Display, TEXT("Bike rider %s: block %hs, ride group %d, entry group %u."),
        *Model.Name, PedAnims.Definitions()[RideGroup].blockName.c_str(), RideGroup,
        Vehicle->HandlingManager().AnimationGroups()[Model.AnimGroup].firstGroup);
    return true;
}

void ASaBootstrapGameMode::StartVehicleSitting(float Blend)
{
    if (Vehicle->Model().IsBike)
    {
        if (!LoadBikeRiderAnimations()) return;
        // CCarEnterExit::AddInCarAnim 0x64F720: the bike's ride group, BIKE_RIDE (194).
        PedAnims.BlendAnimation(PedClump, Vehicle->Physics().bike.animGroup, 194, Blend);
        // Getting on (bug 271): the drive task places the rider from the next step.
        if (!VehicleSession || !VehicleSession->SeatedThisStep) PlaceBikeRider();
    }
    else PedAnims.BlendAnimation(PedClump, 0, PedAnims.Group(0).GetAnimationId("CAR_sit"), Blend);
}

void ASaBootstrapGameMode::PlaceBikeRider()
{
    auto& Car = Vehicle->Physics();
    PedPhysics.matrix = Vehicle->RiderChassisMatrix();
    PedPhysics.matrix.position = sa::TransformPoint(PedPhysics.matrix, sa::BikeDriverSeat(Car));
    PedHeading = std::atan2(-Car.matrix.forward.x, Car.matrix.forward.y);
    PedPhysics.currentRotation = PedHeading;
    PedPhysics.pedState = 50; // PEDSTATE_DRIVING
    PedPlayer.State().currentRotation = PedPlayer.State().aimingRotation = PedHeading;
}

void ASaBootstrapGameMode::StepBikeRider(const sa::VehicleFrameInput& Input)
{
    auto& Session = *VehicleSession;
    auto& Car = Vehicle->Physics();
    sa::PlayerControlInputs Control = PedControlInputs();
    Control.timeStep = Input.timeStep;
    sa::BmxPlayerRider Rider(PedPlayer, Session.Pad, Control);
    sa::VehicleFrameInput In = Input;
    {
        sa::AnimManagerMoveAnims Anims(PedAnims, PedClump, PedPlayer, Control.statsHeadingChangeRate);
        In.rider = &Anims;
        In.bmxRider = &Rider;
        // CPed::GetBikeRidingSkill (0x5DF510) of the player: STAT_BIKE_SKILL / 1000, at most 1.
        const float Skill = sa::PlayerBikeRidingSkill(PlayerStats.GetStatValue(sa::stat::BikeSkill));
        // What CBike::VehicleDamage reads of the rider (KnockOffBike.h): the player drives alone.
        Vehicle->BikeDriver = {};
        Vehicle->BikeDriver.present = true;
        Vehicle->BikeDriver.driving = PedPhysics.pedState == 50;
        Vehicle->BikeDriver.ridingSkill = Skill;
        Vehicle->BikeDriver.player = true;
        Vehicle->BikeDriver.currentRotation = PedPhysics.currentRotation;
        Vehicle->BikePassenger = {};
        Vehicle->BikeWorld = {};
        Vehicle->BikeWorld.progressComplete = In.percentageProgress >= 100.f;
        Vehicle->BikeWorld.playerVehicle = Vehicle->BikeWorld.playerHasVehicle = true;
        Vehicle->BikeWorld.playerVehicleMoveSpeed = Car.moveSpeed;
        Vehicle->BikeWorld.playerOnStairs = Zones.CamStairsForPlayer(); // the zone that sets the flag has the stairs attribute
        Vehicle->BikeWorld.timeInMilliseconds = In.timeInMilliseconds;
        Vehicle->Step(In);
        sa::BikeRiderInputs AnimIn;
        AnimIn.timeStep = In.timeStep;
        AnimIn.timeStepNonClipped = Timer.State().timeStepNonClipped;
        AnimIn.timeInMilliseconds = In.timeInMilliseconds;
        AnimIn.ridingSkill = Skill;
        Session.RiderAnims.fixLeftHand = Session.RiderAnims.fixRightHand = true;
        if (Car.kind == sa::VehicleKind::Bmx)
            sa::ProcessBmxDrivingAnims(Car, Session.RiderAnims, AnimIn, Anims, Random);
        else sa::ProcessBikeRiderAnims(Car, Session.RiderAnims, AnimIn, Anims, Random);
    }
    // CEventKnockOffBike of the step (SaBootstrapKnockOffBike.cpp): the rider may be off now.
    ApplyBikeKnockOff(Session.RiderAnims);
    if (!PlayerInVehicle)
    {
        SnapshotPed();
        return;
    }
    if (Car.bike.bunnyHopCallbackSet)
        if (auto* Hop = sa::RpAnimBlendClumpGetAssociation(PedClump, 206);
            Hop && Hop->callbackType != sa::AnimCallbackType::Finish)
        {
            Hop->SetFinishCallback([this, WeakCar = TWeakObjectPtr<ASaVehicle>(Vehicle.Get())]
                (sa::AnimBlendAssociation&)
            {
                ASaVehicle* Bike = WeakCar.Get();
                if (!Bike || !PlayerInVehicle || Bike != Vehicle.Get() || !Bike->Physics().bike.bunnyHopCallbackSet) return;
                sa::VehicleFrameInput Jump;
                Jump.timeStep = Timer.State().timeStep;
                Jump.rate = Rate;
                Bike->PhysicsWorld()->LaunchBunnyHop(Bike->Physics(), Jump);
                UE_LOG(LogSaBikeRider, Display, TEXT("BMX LaunchBunnyHopCB: vertical speed %.6f."), Bike->Physics().moveSpeed.z);
            });
        }
    if (!Session.RiderEffectsWarned && (Session.RiderAnims.knockOffRider || Session.RiderAnims.torsoShake))
    {
        Session.RiderEffectsWarned = true;
        UE_LOG(LogSaBikeRider, Warning, TEXT("Rider knock-off events and random torso-frame shake are explicit core outputs; host task/frame services are not connected (bikes note)."));
    }
    if (!Session.RiderLog && Session.Frames == 0)
    {
        FString Path;
        if (FParse::Value(SaCommandLine(), TEXT("SaRiderLog="), Path))
        {
            Session.RiderLog.Reset(SaUserFiles::MayWrite(Path, TEXT("-SaRiderLog")) ? IFileManager::Get().CreateFileWriter(*Path) : nullptr);
            if (Session.RiderLog)
            {
                const FString Header = TEXT("ms,speed,energy,counter,pedaling,group,pedal,sprint,hop,jump,vz\n");
                Session.RiderLog->Serialize(TCHAR_TO_ANSI(*Header), Header.Len());
            }
        }
    }
    if (Session.RiderLog)
    {
        const auto Weight = [this](int Id)
        {
            const auto* A = sa::RpAnimBlendClumpGetAssociation(PedClump, Id);
            return A ? A->blendAmount : 0.f;
        };
        const float Speed = std::sqrt(Car.moveSpeed.x * Car.moveSpeed.x + Car.moveSpeed.y * Car.moveSpeed.y);
        const FString Line = FString::Printf(TEXT("%u,%.6f,%.6f,%.6f,%.6f,%d,%.6f,%.6f,%.6f,%.6f,%.6f\n"),
            In.timeInMilliseconds, Speed, PedPlayer.State().timeCanRun, PedPlayer.State().moveSpeed,
            Car.bike.controlPedaling, Car.bike.animGroup, Weight(207), Weight(208), Weight(206),
            Car.bike.controlJump, Car.moveSpeed.z);
        Session.RiderLog->Serialize(TCHAR_TO_ANSI(*Line), Line.Len());
    }
    PlaceBikeRider();
    SnapshotPed();
}

void ASaBootstrapGameMode::ApplyBikeRiderHands(TArray<FTransform>& Bones, const FTransform& PedRoot, float Alpha)
{
    if (!Vehicle || !PedPoseCurrent.bBikeRider || !PedPosePrevious.bBikeRider) return;
    std::vector<sa::Matrix> WorldBones;
    std::vector<int> Ids;
    for (int I = 0; I < Bones.Num(); ++I)
    {
        WorldBones.push_back(Matrix(Bones[I] * PedRoot));
        Ids.push_back(PedClump.frames[I].boneId);
    }
    // 0x6B7FEB reads m_aBikeNodes[1] (BIKE_CHASSIS), not node 7 (handlebars).
    FTransform Chassis;
    Chassis.Blend(PedPosePrevious.BikeChassis, PedPoseCurrent.BikeChassis, Alpha);
    auto State = PedPoseCurrent.RiderAnims;
    sa::FixHandsToBars(Vehicle->Physics().modelId, PedBody != nullptr, State, Matrix(Chassis),
        Vehicle->Model().Dummies.FindRef(TEXT("barGrip")), Ids, WorldBones);
    for (int I = 0; I < Bones.Num(); ++I)
        Bones[I] = Transform(WorldBones[I]).GetRelativeTransform(PedRoot);
}
