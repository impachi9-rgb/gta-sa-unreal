// The peds the mission scripts create (docs/notes/script-entities.ru.md): each is drawn as an
// ambient ped (SpawnAmbientPed: its model's cooked mesh and a clump of CAnimManager's clips),
// walks with its move clip's root movement, plays the named clips of TASK_PLAY_ANIM through
// CAnimManager::BlendAnimation (0x4D4410) and sits in its car with the in-car clip, as the
// traffic occupants do. The tasks the TASK_* commands give are recorded and sequenced by
// sa::ScriptPedTaskState; what each one does here is listed in the note.
#include "SaScriptEntities.h"
#include "SaScriptTaskRecords.h"
#include "SaScenarioSequence.h"

#include "SaBootstrapGameMode.h"
#include "SaGltfAnimations.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"

#include "AnimManager.h"
#include "AnimManagerMoveAnims.h"
#include "BikeRiderAnims.h"
#include "ScriptNamedAnim.h"
#include "PlayerControl.h"
#include "TrafficOccupants.h"

#include "Components/PoseableMeshComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

#include <cmath>
#include <string>

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptPeds, Log, All);

namespace
{
constexpr std::int32_t kSpecialFirst = 290; // SPECIAL01 (PEDS.IDE)
constexpr std::int32_t kSpecialLast = 299;

float HeadingTo(const sa::Vector3& From, const sa::Vector3& To)
{
    return FMath::RadiansToDegrees(std::atan2(-(To.x - From.x), To.y - From.y));
}

const TCHAR* TaskName(std::int32_t Command)
{
    switch (Command)
    {
    case 0x04EB: return TEXT("TASK_TOGGLE_DUCK");
    case 0x05D1: return TEXT("TASK_CAR_DRIVE_TO_COORD");
    case 0x05D2: return TEXT("TASK_CAR_DRIVE_WANDER");
    case 0x05E2: return TEXT("TASK_KILL_CHAR_ON_FOOT");
    case 0x0634: return TEXT("TASK_KILL_CHAR_ON_FOOT_WHILE_DUCKING");
    case 0x0668: return TEXT("TASK_SHOOT_AT_COORD");
    case 0x0673: return TEXT("TASK_DIVE_AND_GET_UP");
    case 0x0677: return TEXT("TASK_CHAT_WITH_CHAR");
    case 0x06E1: return TEXT("TASK_CAR_MISSION");
    case 0x070A: return TEXT("TASK_PICK_UP_OBJECT");
    case 0x0713: return TEXT("TASK_DRIVE_BY");
    default: return TEXT("a task");
    }
}
}

FSaScriptPedHost::FSaScriptPedHost(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities)
    : Mode(InMode), Entities(InEntities)
{
    // What the records ask about a ped's script task: the host's task state of the script ped
    // or of the player (SaScriptPlayerTasks.cpp).
    TaskRecords = MakeUnique<FSaScriptTaskRecords>([this](std::int32_t Handle) {
        const sa::ScriptPedTask* Task = nullptr;
        if (Handle == FSaScriptWorld::kPlayerPed)
        {
            Task = PlayerTasks.Current();
        }
        else if (const FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle))
        {
            Task = Ped->Tasks.Current();
        }
        FSaScriptTaskRecords::FRunning Running;
        Running.bRunning = Task != nullptr;
        Running.bSecondary = Task && Task->kind == sa::ScriptTaskKind::PlayAnimSecondary;
        return Running;
    });
}

FSaScriptPedHost::~FSaScriptPedHost()
{
    for (TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities.Peds)
    {
        Despawn(Pair.Value);
    }
}

sa::Vector3 FSaScriptPedHost::PedCentre(ASaBootstrapGameMode& Mode, const sa::Vector3& At)
{
    sa::Vector3 P = At;
    if (At.z <= -100.f)
    {
        bool Found = false;
        const float Ground = Mode.Collision.FindGroundZFor3DCoord({At.x, At.y, Mode.GtaOrigin.z + 50.f}, &Found);
        P.z = Found ? Ground : Mode.GtaOrigin.z;
    }
    P.z += 1.0f;
    return P;
}

void FSaScriptPedHost::LogOnce(const FString& What)
{
    if (!Logged.Contains(What))
    {
        Logged.Add(What);
        UE_LOG(LogSaScriptPeds, Warning, TEXT("Scripts: %s"), *What);
    }
}

void FSaScriptPedHost::LoadSpecialCharacter(int Slot, std::string_view Name)
{
    // CStreaming::RequestSpecialChar: the slot's model takes the named model's files.
    const FString Lower = FString(UTF8_TO_TCHAR(std::string(Name).c_str())).ToLower();
    SpecialNames.Add(Slot, Lower);
    if (!Mode.Streamed || SpecialModels.Contains(Lower))
    {
        RequestModel(kSpecialFirst + Slot - 1);
        return;
    }
    // The draw model: the name's mesh with the special slot's animation group (PEDS.IDE).
    const int32 Id = NextSpecialModel++;
    SpecialModels.Add(Lower, Id);
    Mode.Streamed->PedModelNames.Add(Id, Lower);
    Mode.Streamed->PedModelAnimGroups.Add(Id, Mode.Streamed->PedModelAnimGroups.FindRef(kSpecialFirst + Slot - 1));
    const FString Package = FString::Printf(TEXT("/Game/Peds/%s/%s/SkeletalMeshes/%s"), *Lower, *Lower, *Lower);
    if (FPackageName::DoesPackageExist(Package))
    {
        Mode.Streamed->PedMeshPaths.Add(Id, FSoftObjectPath(Package + TEXT(".") + Lower));
    }
    else
    {
        LogOnce(FString::Printf(TEXT("special character %s has no cooked mesh; its peds are not drawn."), *Lower));
    }
    RequestModel(kSpecialFirst + Slot - 1);
    UE_LOG(LogSaScriptPeds, Display, TEXT("Scripts: LOAD_SPECIAL_CHARACTER %d %s."), Slot, *Lower);
}

bool FSaScriptPedHost::HasSpecialCharacterLoaded(int Slot)
{
    return HasModelLoaded(kSpecialFirst + Slot - 1);
}

int32 FSaScriptPedHost::DrawModelFor(int Model) const
{
    if (Model >= kSpecialFirst && Model <= kSpecialLast)
    {
        const FString* Name = SpecialNames.Find(Model - kSpecialFirst + 1);
        const int32* Id = Name ? SpecialModels.Find(*Name) : nullptr;
        return Id ? *Id : -1;
    }
    return Model;
}

void FSaScriptPedHost::RequestModel(int Model)
{
    Mesh(DrawModelFor(Model));
}

bool FSaScriptPedHost::HasModelLoaded(int Model)
{
    const int32 Draw = DrawModelFor(Model);
    if (!Mode.Streamed || Draw < 0 || !Mode.Streamed->PedMeshPaths.Contains(Draw))
    {
        return true; // not a ped model with a mesh: nothing to wait for
    }
    Mesh(Draw);
    // A read that failed counts as done: the ped stays undrawn rather than the script waiting.
    return Mode.Streamed->PedMeshes.Contains(Draw) || !Mode.Streamed->PedMeshReads.Contains(Draw);
}

USkeletalMesh* FSaScriptPedHost::Mesh(int32 DrawModel)
{
    ASaBootstrapGameMode::FStreamedState* Streamed = Mode.Streamed.Get();
    if (!Streamed || DrawModel < 0)
    {
        return nullptr;
    }
    if (const TStrongObjectPtr<USkeletalMesh>* Found = Streamed->PedMeshes.Find(DrawModel))
    {
        return Found->Get();
    }
    if (TSharedPtr<FStreamableHandle>* Read = Streamed->PedMeshReads.Find(DrawModel))
    {
        // UpdatePopulation takes the finished reads too; a script ped does not wait for it.
        if (Read->IsValid() && (*Read)->HasLoadCompleted())
        {
            USkeletalMesh* Loaded = Cast<USkeletalMesh>((*Read)->GetLoadedAsset());
            Streamed->PedMeshReads.Remove(DrawModel);
            if (Loaded)
            {
                Streamed->PedMeshes.Add(DrawModel, TStrongObjectPtr<USkeletalMesh>(Loaded));
            }
            else
            {
                Streamed->PedMeshPaths.Remove(DrawModel); // not tried again: its peds are not drawn
                LogOnce(FString::Printf(TEXT("the mesh of ped model %d could not be read."), DrawModel));
            }
            return Loaded;
        }
        if (!Read->IsValid())
        {
            Streamed->PedMeshReads.Remove(DrawModel);
            Streamed->PedMeshPaths.Remove(DrawModel);
            LogOnce(FString::Printf(TEXT("the mesh of ped model %d could not be requested."), DrawModel));
        }
        return nullptr;
    }
    if (const FSoftObjectPath* Path = Streamed->PedMeshPaths.Find(DrawModel))
    {
        Streamed->PedMeshReads.Add(DrawModel, Streamed->PedLoader.RequestAsyncLoad(*Path, FStreamableDelegate()));
    }
    return nullptr;
}

void FSaScriptPedHost::RequestAnimation(std::string_view Block)
{
    const std::string Name(Block);
    if (const sa::AnimBlock* Found = Mode.PedAnims.GetAnimationBlock(Name); Found && Found->loaded)
    {
        return;
    }
    FString ContentRoot;
    FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot);
    const FString Lower = FString(UTF8_TO_TCHAR(Name.c_str())).ToLower();
    TMap<FString, sa::AnimClip> Clips;
    FString Error;
    if (!SaLoadGltfAnimations(FPaths::Combine(ContentRoot, TEXT("anims"), Lower + TEXT(".glb")), {}, Clips, Error))
    {
        LogOnce(FString::Printf(TEXT("REQUEST_ANIMATION %s: %s"), *Lower, *Error));
        return;
    }
    std::vector<sa::AnimBlendHierarchy> Hierarchies;
    for (const TPair<FString, sa::AnimClip>& Pair : Clips)
    {
        sa::AnimBlendHierarchy Hierarchy;
        std::string CoreError;
        if (sa::BuildAnimBlendHierarchy(Pair.Value, Hierarchy, &CoreError))
        {
            Hierarchies.push_back(std::move(Hierarchy));
        }
        else
        {
            LogOnce(FString::Printf(TEXT("animation %s of %s: %hs"), *Pair.Key, *Lower, CoreError.c_str()));
        }
    }
    const int32 Count = static_cast<int32>(Hierarchies.size());
    Mode.PedAnims.LoadAnimBlock(Name, std::move(Hierarchies));
    UE_LOG(LogSaScriptPeds, Display, TEXT("Scripts: animation block %s loaded (%d clips)."), *Lower, Count);
}

bool FSaScriptPedHost::HasAnimationLoaded(std::string_view Block)
{
    const sa::AnimBlock* Found = Mode.PedAnims.GetAnimationBlock(std::string(Block));
    if (!Found || !Found->loaded)
    {
        RequestAnimation(Block);
    }
    // A block that cannot be read counts as loaded (logged); its clips are not played.
    return true;
}

void FSaScriptPedHost::Created(std::int32_t Handle)
{
    FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle);
    if (!Ped)
    {
        return;
    }
    Ped->DrawModel = DrawModelFor(Ped->Model);
    Mesh(Ped->DrawModel);
    UE_LOG(LogSaScriptPeds, Display, TEXT("Scripts: CREATE_CHAR %d (model %d, draws as %d) at %.2f %.2f %.2f%s."), Handle,
        Ped->Model, Ped->DrawModel, Ped->Position.x, Ped->Position.y, Ped->Position.z,
        Ped->Car != -1 ? *FString::Printf(TEXT(" in car %d seat %d"), Ped->Car, Ped->Seat) : TEXT(""));
}

void FSaScriptPedHost::Removed(std::int32_t Handle)
{
    TaskRecords->Removed(Handle);
    if (FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle))
    {
        EndCarDriveTask(*Ped);
        EndDriveByTask(*Ped);
        Despawn(*Ped);
        if (Mode.Streamed)
        {
            Mode.Streamed->PedWanders.Remove(Ped->DrawId);
        }
    }
}

void FSaScriptPedHost::Placed(std::int32_t Handle)
{
    FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle);
    if (!Ped || !Ped->Spawned)
    {
        return;
    }
    // A change of car or seat needs the other clip and parent: the drawn ped is made again.
    TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Ambient = Mode.Streamed->AmbientPeds.Find(Ped->DrawId);
    const ASaVehicle* DrawnIn = Ambient ? (*Ambient)->InCarVehicle.Get() : nullptr;
    const FScriptEntities::FCar* Car = Entities.Cars.Find(Ped->Car);
    if (!Ambient || (Car ? Car->Actor : nullptr) != DrawnIn)
    {
        Despawn(*Ped);
        return;
    }
    if (Ambient)
    {
        (*Ambient)->bPose = false; // no slide from the old place
    }
}

void FSaScriptPedHost::Despawn(FScriptEntities::FPed& Ped)
{
    if (!Ped.Spawned || !Mode.Streamed)
    {
        Ped.Spawned = false;
        return;
    }
    if (TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Ambient = Mode.Streamed->AmbientPeds.Find(Ped.DrawId))
    {
        if ((*Ambient)->Mesh.IsValid())
        {
            if (AActor* Actor = (*Ambient)->Mesh->GetOwner())
            {
                Actor->Destroy();
            }
        }
    }
    Mode.Streamed->AmbientPeds.Remove(Ped.DrawId);
    Ped.Spawned = false;
    Ped.MoveAnim = -1;
    Ped.NamedAnim = nullptr;
}

void FSaScriptPedHost::Spawn(std::int32_t Handle, FScriptEntities::FPed& Ped)
{
    if (Ped.Spawned || !Mode.Streamed)
    {
        return;
    }
    USkeletalMesh* Model = Mesh(Ped.DrawModel);
    if (!Model)
    {
        if (!Ped.SpawnLogged && (Ped.DrawModel < 0 || !Mode.Streamed->PedMeshPaths.Contains(Ped.DrawModel)))
        {
            Ped.SpawnLogged = true;
            UE_LOG(LogSaScriptPeds, Warning, TEXT("Scripts: ped %d (model %d) has no cooked mesh; it is not drawn."), Handle,
                Ped.Model);
        }
        return;
    }
    const FScriptEntities::FCar* Car = Entities.Cars.Find(Ped.Car);
    if (Ped.Car != -1 && (!Car || !Car->Actor))
    {
        if (!Ped.SpawnLogged)
        {
            Ped.SpawnLogged = true;
            UE_LOG(LogSaScriptPeds, Warning, TEXT("Scripts: ped %d sits in car %d, which is not drawn; nor is the ped."), Handle,
                Ped.Car);
        }
        return;
    }
    sa::PopulationPed Drawn;
    Drawn.id = Ped.DrawId;
    Drawn.model = Ped.DrawModel;
    Drawn.pedType = Ped.PedType;
    Drawn.position = Ped.Position;
    Drawn.heading = FMath::DegreesToRadians(Ped.Heading);
    sa::InCarAnimation InCar{0, -1};
    if (Car)
    {
        // CCarEnterExit::AddInCarAnim (the driver's or a passenger's sitting clip, a bike's
        // BIKE_RIDE of its ride group: bug 237).
        InCar = Mode.OccupantInCarAnimation(*Car->Actor, Ped.Seat);
    }
    AActor* Actor = Mode.SpawnAmbientPed(Drawn, Model, InCar.id, false, InCar.group);
    if (!Actor)
    {
        return;
    }
    Ped.Spawned = true;
    Ped.MoveAnim = -1;
    Ped.NamedAnim = nullptr;
    if (Car)
    {
        Car->Actor->OwnOccupant(Actor);
        ASaBootstrapGameMode::FStreamedState::FAmbientPed& Ambient = *Mode.Streamed->AmbientPeds[Ped.DrawId];
        Ambient.InCarVehicle = Car->Actor;
        Ambient.InCarLocal = Mode.OccupantSeatTransform(*Car->Actor, Ped.Seat);
    }
}

void FSaScriptPedHost::PutOutOfCar(std::int32_t Handle, const sa::Vector3& Centre, float HeadingDegrees)
{
    FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle);
    if (!Ped)
    {
        return;
    }
    Ped->Car = -1;
    Ped->Seat = -1;
    Ped->Position = Centre;
    Ped->Heading = HeadingDegrees;
    // The exe's CPed stays the same ped; the drawn one is made again without the car's parent.
    Despawn(*Ped);
    Spawn(Handle, *Ped);
    if (TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Ambient =
            Ped->Spawned && Mode.Streamed ? Mode.Streamed->AmbientPeds.Find(Ped->DrawId) : nullptr)
    {
        (*Ambient)->bPose = false; // no slide from the seat
    }
}

void FSaScriptPedHost::Give(std::int32_t Handle, const sa::ScriptPedTask& Task)
{
    if (Handle == -1)
    {
        if (!Sequences.Add(Task))
        {
            LogOnce(TEXT("a task for a sequence with none open (or nine tasks) is dropped, as CTaskSequences::AddTaskToActiveSequence does."));
        }
        return;
    }
    FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle);
    if (!Ped)
    {
        if (Handle == FSaScriptWorld::kPlayerPed && GivePlayerTask(Task))
        {
            return; // SaScriptPlayerTasks.cpp
        }
        if (Handle == FSaScriptWorld::kPlayerPed && Task.kind == sa::ScriptTaskKind::PlayAnim)
        {
            PlayerPlayAnim(Task); // SaScriptPlayerAnim.cpp
            return;
        }
        if (Handle == FSaScriptWorld::kPlayerPed &&
            (Task.kind == sa::ScriptTaskKind::CarDriveToCoord || Task.kind == sa::ScriptTaskKind::CarMission))
        {
            const FScriptEntities::FCar* Car = Entities.Cars.Find(Task.target);
            EndPlayerDrive();
            if (Car && Car->Actor && Car->Alive && Mode.PlayerInVehicle && Mode.Vehicle.Get() == Car->Actor)
            {
                PlayerDriver = FScriptEntities::FPed{};
                PlayerDriver.Car = Task.target;
                PlayerDriver.Seat = -1;
                PlayerDriveTask = Task;
                bPlayerDriving = true;
            }
            else
            {
                // CTaskComplexCarDrive first gets a ped on foot into the car: not ported for the player.
                LogOnce(TEXT("a driving task for the player outside its car is not carried out."));
            }
            return;
        }
        if (Handle == FSaScriptWorld::kPlayerPed && Task.kind == sa::ScriptTaskKind::EnterCarAsDriver)
        {
            // CTaskComplexEnterCarAsDriverTimed for the player: the player's own enter-car task,
            // as the enter button starts it, with the script's car as the target (its time limit,
            // after which the exe warps him in, is not ported).
            const FScriptEntities::FCar* Car = Entities.Cars.Find(Task.target);
            if (Car && Car->Actor && Car->Alive)
            {
                Mode.ScriptPlayerEnterCar = Car->Actor;
                UE_LOG(LogSaScriptPeds, Display, TEXT("Scripts: TASK_ENTER_CAR_AS_DRIVER for the player: car %d (%s)."),
                    Task.target, *Car->Name);
                if (Task.milliseconds >= 0)
                {
                    LogOnce(TEXT("TASK_ENTER_CAR_AS_DRIVER for the player: the warp in after the task's time is not ported."));
                }
            }
            return;
        }
        if (Handle == FSaScriptWorld::kPlayerPed)
        {
            LogOnce(FString::Printf(TEXT("task 0x%04X for the player is not carried out (the player's scripted tasks are not ported)."),
                Task.command));
        }
        return;
    }
    EndNamedAnim(*Ped);
    EndCarDriveTask(*Ped);
    EndDriveByTask(*Ped);
    Ped->Tasks.Give(Task, Mode.Timer.State().timeInMilliseconds);
    Ped->TaskStarted = false;
    Ped->RouteIndex = 0;
    TaskRecords->Given(Handle, Task.command);
}

void FSaScriptPedHost::RecordGiven(std::int32_t Handle, std::int32_t Command)
{
    TaskRecords->Given(Handle, Command);
}

std::int32_t FSaScriptPedHost::TaskStatus(std::int32_t Handle, std::int32_t Command) const
{
    return TaskRecords->Status(Handle, Command);
}

void FSaScriptPedHost::ClearTasks(std::int32_t Handle)
{
    if (Handle == FSaScriptWorld::kPlayerPed)
    {
        PlayerClearAnim(); // SaScriptPlayerAnim.cpp
        PlayerClearTasks(); // SaScriptPlayerTasks.cpp
        EndPlayerDrive();
    }
    if (FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle))
    {
        EndNamedAnim(*Ped);
        EndCarDriveTask(*Ped);
        EndDriveByTask(*Ped);
        Ped->Tasks.Clear();
    }
    // CPedIntelligence::ClearTasks (0x601420) ends with CPedScriptedTaskRecord::Process: the
    // ped's record goes with its task.
    TaskRecords->Cleared(Handle);
    TaskRecords->Process();
}

void FSaScriptPedHost::EndNamedAnim(FScriptEntities::FPed& Ped)
{
    // ~CTaskSimpleAnim (0x61A6F0) lets the task's clip go: BLEND_AUTO_REMOVE, and without
    // lockFinal a blend out at -4. The move clip blends back in on the next step (on foot); in a
    // vehicle the sitting or riding clip beneath the partial one is shown again (bug 259).
    if (Ped.NamedAnim && Ped.Spawned && Mode.Streamed)
    {
        if (TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Ambient = Mode.Streamed->AmbientPeds.Find(Ped.DrawId))
        {
            for (sa::AnimBlendAssociation& Association : (*Ambient)->Clump.associations)
            {
                if (Association.hierarchy == Ped.NamedAnim)
                {
                    sa::ReleaseNamedAnim(Association, Ped.NamedAnimHoldsLast);
                }
            }
        }
    }
    Ped.NamedAnim = nullptr;
    Ped.MoveAnim = -1;
}

bool FSaScriptPedHost::IsPlayingAnim(std::int32_t Handle, std::string_view Anim)
{
    return AnimCurrentTime(Handle, Anim) >= 0.f;
}

// IS_CHAR_RESPONDING_TO_EVENT (0x074F): query the existing materialized ped's history.
bool FSaScriptPedHost::IsRespondingToEvent(std::int32_t Handle, std::int32_t Event)
{
    if (Handle == FSaScriptWorld::kPlayerPed)
    {
        return Mode.PedIntelligence && Mode.PedIntelligence->IsRespondingToEvent(Event);
    }
    const FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle);
    if (!Ped)
    {
        return false;
    }
    const auto* Ambient = Ped->Spawned && Mode.Streamed ? Mode.Streamed->AmbientPeds.Find(Ped->DrawId) : nullptr;
    if (!Ambient || !(*Ambient)->Physics)
    {
        LogOnce(TEXT("IS_CHAR_RESPONDING_TO_EVENT for a script ped without materialized physics: its event history is not ported; returning false."));
        return false;
    }
    return (*Ambient)->Physics->Intelligence.IsRespondingToEvent(Event);
}

float FSaScriptPedHost::AnimCurrentTime(std::int32_t Handle, std::string_view Anim)
{
    if (Handle == FSaScriptWorld::kPlayerPed)
    {
        return PlayerAnimCurrentTime(Anim); // SaScriptPlayerAnim.cpp
    }
    const FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle);
    if (!Ped || !Ped->Spawned)
    {
        return -1.f;
    }
    const std::uint32_t Key = sa::UppercaseKey(Anim);
    TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Ambient = Mode.Streamed->AmbientPeds.Find(Ped->DrawId);
    if (!Ambient)
    {
        return -1.f;
    }
    for (const sa::AnimBlendAssociation& Association : (*Ambient)->Clump.associations)
    {
        if (Association.hierarchy && sa::UppercaseKey(Association.hierarchy->name) == Key)
        {
            // GET_CHAR_ANIM_CURRENT_TIME (0x4917DC): m_fCurrentTime / m_fTotalLength in single
            // precision.
            return Association.currentTime / Association.hierarchy->totalTime;
        }
    }
    return -1.f;
}

void FSaScriptPedHost::RunTask(std::int32_t Handle, FScriptEntities::FPed& Ped, bool& bMoving, sa::Vector3& Target)
{
    const std::uint32_t Now = Mode.Timer.State().timeInMilliseconds;
    const sa::ScriptPedTask* Task = Ped.Tasks.Current();
    if (!Task)
    {
        return;
    }
    const bool First = !Ped.TaskStarted;
    Ped.TaskStarted = true;
    if (First)
    {
        TaskRecords->Started(Handle); // the ped takes its CEventScriptCommand
    }
    if (Ped.Tasks.TimedOut(Now))
    {
        // The timed enter-car tasks put the ped in the seat when the time is over.
        if ((Task->kind == sa::ScriptTaskKind::EnterCarAsDriver || Task->kind == sa::ScriptTaskKind::EnterCarAsPassenger) &&
            Entities.Cars.Contains(Task->target))
        {
            Ped.Car = Task->target;
            Ped.Seat = Task->kind == sa::ScriptTaskKind::EnterCarAsPassenger ? FMath::Max(Task->seat, 0) : -1;
            Despawn(Ped);
        }
        EndNamedAnim(Ped);
        EndCarDriveTask(Ped);
        EndDriveByTask(Ped);
        Ped.Tasks.Finish(Now);
        Ped.TaskStarted = false;
        return;
    }
    const auto Done = [&] {
        Ped.Tasks.Finish(Now);
        Ped.TaskStarted = false;
        Ped.RouteIndex = 0;
    };
    // A ped that cannot be drawn (no cooked mesh, its car not drawn) has no clip to walk with.
    const bool Undrawable = !Ped.Spawned && (Ped.SpawnLogged || !Mode.Streamed);
    const auto WalkTo = [&](const sa::Vector3& Point, float Radius) {
        if (Ped.Car != -1 || sa::ScriptGoToPointReached(Ped.Position, Point, Radius))
        {
            return true;
        }
        if (Undrawable)
        {
            LogOnce(TEXT("a ped that is not drawn is put at the point of its go-to task (it has no walk clip)."));
            Ped.Position = PedCentre(Mode, {Point.x, Point.y, -100.f});
            return true;
        }
        bMoving = true;
        Target = Point;
        return false;
    };
    const auto PedPosition = [&](std::int32_t Other) {
        if (Other == FSaScriptWorld::kPlayerPed)
        {
            return Mode.PlayerInVehicle && Mode.Vehicle ? Mode.Vehicle->Physics().matrix.position : Mode.PedPhysics.matrix.position;
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Other);
        return Found ? Found->Position : Ped.Position;
    };
    switch (Task->kind)
    {
    case sa::ScriptTaskKind::StandStill:
        break; // until its time is over (TimedOut above); untimed, it stands until replaced
    case sa::ScriptTaskKind::GoToPoint:
        if (WalkTo(Task->point, Task->radius))
        {
            Done();
        }
        break;
    case sa::ScriptTaskKind::FollowRoute:
        while (Ped.RouteIndex < static_cast<int32>(Task->route.size()) &&
               WalkTo(Task->route[static_cast<std::size_t>(Ped.RouteIndex)], Task->radius))
        {
            ++Ped.RouteIndex;
            bMoving = false;
        }
        if (Ped.RouteIndex >= static_cast<int32>(Task->route.size()))
        {
            Done();
        }
        break;
    case sa::ScriptTaskKind::GotoCharOffset:
    {
        // The point at the given distance and angle (degrees, about the world's z) from the ped.
        sa::Vector3 Point = PedPosition(Task->target);
        const float Angle = FMath::DegreesToRadians(Task->angle);
        Point.x += Task->radius * -std::sin(Angle);
        Point.y += Task->radius * std::cos(Angle);
        WalkTo(Point, 0.5f); // timed: ends with its time
        break;
    }
    case sa::ScriptTaskKind::TurnToFaceChar:
        Ped.Heading = HeadingTo(Ped.Position, PedPosition(Task->target));
        Done();
        break;
    case sa::ScriptTaskKind::PlayAnim:
    {
        const sa::AnimBlock* Block = Mode.PedAnims.GetAnimationBlock(Task->block);
        if (!Block || !Block->loaded)
        {
            RequestAnimation(Task->block);
            Block = Mode.PedAnims.GetAnimationBlock(Task->block);
        }
        const sa::AnimBlendHierarchy* Hierarchy = Block && Block->loaded ? Mode.PedAnims.GetAnimation(Task->anim, *Block) : nullptr;
        TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Ambient =
            Ped.Spawned ? Mode.Streamed->AmbientPeds.Find(Ped.DrawId) : nullptr;
        if (!Hierarchy)
        {
            LogOnce(FString::Printf(TEXT("TASK_PLAY_ANIM %hs of block %hs: no such clip; the task ends."), Task->anim.c_str(),
                Task->block.c_str()));
            Done();
            break;
        }
        if (!Ambient)
        {
            if (Undrawable)
            {
                Done(); // never drawn: no clip to wait for
            }
            break; // not drawn yet: the task waits for the mesh
        }
        sa::AnimBlendClump& Clump = (*Ambient)->Clump;
        if (First || Ped.NamedAnim != Hierarchy)
        {
            // CRunningScript::PlayAnimScriptCommand: every script clip is partial
            // (PlayAnimScriptFlags), so a ped's sitting or BIKE_RIDE clip stays beneath it. A
            // full clip here faded BIKE_RIDE out, and once BMX_COMEON was over the rider's
            // unanimated bones fell to the bind pose: Ryder lay on his side (bug 259).
            sa::ScriptAnimParams Params;
            Params.command = Task->command;
            Params.loop = Task->loop;
            Params.lockX = Task->lockX;
            Params.lockY = Task->lockY;
            Params.lockFinal = Task->lockFinal;
            Params.time = Task->milliseconds;
            const std::uint16_t Flags = sa::PlayAnimScriptFlags(Params);
            Mode.PedAnims.BlendAnimation(Clump, *Hierarchy, Flags, Task->blendDelta);
            Ped.NamedAnim = Hierarchy;
            Ped.NamedAnimHoldsLast = Task->lockFinal;
            Ped.MoveAnim = -1;
        }
        const sa::AnimBlendAssociation* Playing = nullptr;
        for (const sa::AnimBlendAssociation& Association : Clump.associations)
        {
            Playing = Association.hierarchy == Hierarchy ? &Association : Playing;
        }
        if (!Playing || (!Task->loop && Playing->currentTime >= Hierarchy->totalTime))
        {
            // The clip is over: with lockFinal its last frame stays until another clip comes.
            if (!Task->lockFinal)
            {
                EndNamedAnim(Ped);
            }
            else
            {
                Ped.NamedAnim = nullptr;
                Ped.MoveAnim = -2; // the last frame stays: no move clip until the next task
            }
            Done();
        }
        break;
    }
    case sa::ScriptTaskKind::EnterCarAsDriver:
    case sa::ScriptTaskKind::EnterCarAsPassenger:
    case sa::ScriptTaskKind::WarpIntoCarAsDriver:
    {
        FScriptEntities::FCar* Car = Entities.Cars.Find(Task->target);
        if (!Car)
        {
            Done();
            break;
        }
        // The walk to the car; the door, the opening and the getting in are not ported: once
        // within 2.5 m the ped is put in the seat.
        if (Task->kind != sa::ScriptTaskKind::WarpIntoCarAsDriver && !WalkTo(Car->Position, 2.5f))
        {
            break;
        }
        Ped.Car = Task->target;
        Ped.Seat = Task->kind == sa::ScriptTaskKind::EnterCarAsPassenger ? FMath::Max(Task->seat, 0) : -1;
        Ped.Position = Car->Position;
        Despawn(Ped);
        Done();
        break;
    }
    case sa::ScriptTaskKind::LeaveCar:
    case sa::ScriptTaskKind::LeaveCarImmediately:
    {
        // The getting out is not ported: the ped is put beside its door (1.5 m to the car's left
        // for the left seats, right for the right ones).
        if (const FScriptEntities::FCar* Car = Entities.Cars.Find(Ped.Car); Car && Car->Actor)
        {
            const sa::Matrix& M = Car->Actor->Physics().matrix;
            const float Side = (Ped.Seat == 0 || Ped.Seat == 2) ? 1.5f : -1.5f;
            Ped.Position = {M.position.x + M.right.x * Side, M.position.y + M.right.y * Side, M.position.z};
            bool Found = false;
            const float Ground = Mode.Collision.FindGroundZFor3DCoord({Ped.Position.x, Ped.Position.y, Ped.Position.z + 2.f}, &Found);
            Ped.Position.z = Found ? Ground + 1.f : Ped.Position.z;
            Ped.Heading = HeadingTo({0, 0, 0}, M.forward);
        }
        Ped.Car = -1;
        Ped.Seat = -1;
        Despawn(Ped);
        Done();
        break;
    }
    case sa::ScriptTaskKind::CarDriveToCoord:
    case sa::ScriptTaskKind::CarMission:
        if (RunCarDriveTask(Ped, *Task))
        {
            EndCarDriveTask(Ped);
            Done();
        }
        break;
    case sa::ScriptTaskKind::DriveBy:
        // CTaskSimpleGangDriveBy (SaScriptPedDriveBy.cpp): a ped not in a vehicle ends it at once.
        if (RunDriveByTask(Handle, Ped, *Task))
        {
            EndDriveByTask(Ped);
            Done();
        }
        break;
    case sa::ScriptTaskKind::Wander:
    {
        if (!Mode.Streamed || Ped.Car != -1)
        {
            break;
        }
        sa::PedWander* Wander = Mode.Streamed->PedWanders.Find(Ped.DrawId);
        if (!Wander)
        {
            Wander = &Mode.Streamed->PedWanders.Add(Ped.DrawId);
            Wander->direction = static_cast<std::uint8_t>(Mode.Random.Next() % 8);
            Wander->randomSeed = static_cast<std::uint16_t>(Mode.Random.Next());
        }
        if (Wander->Step(Mode.Streamed->Paths, Ped.Position, Mode.StepFrameCounter(), Now))
        {
            bMoving = true;
            Target = Wander->target;
        }
        break;
    }
    case sa::ScriptTaskKind::NotCarriedOut:
        LogOnce(FString::Printf(TEXT("%s (0x%04X) is not carried out yet (its task is not ported); it ends at once."),
            TaskName(Task->command), Task->command));
        if (!First)
        {
            Done();
        }
        break;
    }
}

void FSaScriptPedHost::StepBikeDriverAnims(FScriptEntities::FPed& Ped, sa::AnimBlendClump& Clump)
{
    // CTaskSimpleCarDrive::ProcessPed (0x644470) calls the vehicle's ProcessDrivingAnims
    // (vtable +0xB8) for its driver, player or not: CBmx::ProcessDrivingAnims (0x6BFB50) turns
    // the pedals with the speed (bug 260), CBike's the lean clips (CBike::ProcessRiderAnims).
    FScriptEntities::FCar* Car = Entities.Cars.Find(Ped.Car);
    if (Ped.Seat != -1 || !Car || !Car->Actor || !Car->Actor->Model().IsBike)
    {
        return;
    }
    sa::VehiclePhysicsState& Bike = Car->Actor->Physics();
    if (Bike.bike.animGroup < 0)
    {
        return; // no ride group loaded (OccupantInCarAnimation logged it)
    }
    sa::BikeRiderInputs In;
    In.timeStep = Mode.Timer.State().timeStep;
    In.timeStepNonClipped = Mode.Timer.State().timeStepNonClipped;
    In.timeInMilliseconds = Mode.Timer.State().timeInMilliseconds;
    // CPed::GetBikeRidingSkill (0x5DF510): 1 for a mission ped (m_nCreatedBy 2), as the
    // script's peds are.
    In.ridingSkill = 1.f;
    In.isPlayer = false;
    // CEntity::bOffscreen (+0x1C & 0x20000), which CRenderer sets for an entity not drawn this
    // frame: the bike's actor was not rendered lately.
    In.offscreen = !Car->Actor->WasRecentlyRendered(0.1f);
    sa::AnimManagerMoveAnims Anims(Mode.PedAnims, Clump);
    if (Bike.kind == sa::VehicleKind::Bmx)
    {
        sa::ProcessBmxDrivingAnims(Bike, Ped.RiderAnims, In, Anims, Mode.Random);
    }
    else
    {
        sa::ProcessBikeRiderAnims(Bike, Ped.RiderAnims, In, Anims, Mode.Random);
    }
    // Once a second per rider: what the clump plays (BIKE_RIDE 194, BMX_pedal 207, sprint 208,
    // the named clip of TASK_PLAY_ANIM) and the cranks.
    const uint32 Now = Mode.Timer.State().timeInMilliseconds;
    if (Now / 1000u != Mode.Timer.State().previousTimeInMilliseconds / 1000u)
    {
        const auto Weight = [&Clump](int32 Id) {
            const sa::AnimBlendAssociation* A = sa::RpAnimBlendClumpGetAssociation(Clump, Id);
            return A ? A->blendAmount : -1.f;
        };
        const sa::AnimBlendAssociation* Pedal = sa::RpAnimBlendClumpGetAssociation(Clump, 207);
        float Named = -1.f;
        for (const sa::AnimBlendAssociation& A : Clump.associations)
        {
            Named = Ped.NamedAnim && A.hierarchy == Ped.NamedAnim ? A.blendAmount : Named;
        }
        const float Speed = std::sqrt(Bike.moveSpeed.x * Bike.moveSpeed.x + Bike.moveSpeed.y * Bike.moveSpeed.y);
        UE_LOG(LogSaScriptPeds, Display, TEXT("Scripts: bike rider %d (car %d): speed %.3f, gas %.2f, ride %.2f, pedal %.2f "
            "(rate %.2f), sprint %.2f, named %.2f, crank %.3f, lean %.3f, offscreen %d."), Ped.DrawId, Ped.Car, Speed,
            Bike.gasPedal, Weight(194), Weight(207), Pedal ? Pedal->speed : 0.f, Weight(208), Named, Bike.bike.crankAngle,
            Bike.bike.leanAngle, In.offscreen ? 1 : 0);
    }
    if (Ped.RiderAnims.knockOffRider || Ped.RiderAnims.torsoShake)
    {
        // The knock-off events and the torso shake are the player's only (SaBootstrapKnockOffBike.cpp);
        // CBike::FixHandsToBars for a script rider is not drawn either.
        LogOnce(TEXT("a script ped riding a bike: its knock-off events, torso shake and hands on the bars are not ported."));
    }
}

void FSaScriptPedHost::Step()
{
    StepPlayerDrive();
    if (!Mode.Streamed)
    {
        // No streamed world (a baked level): the peds are not drawn; their tasks still end.
        for (TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities.Peds)
        {
            LogOnce(TEXT("the script peds are not drawn without the streamed world."));
            bool bMoving = false;
            sa::Vector3 Target{};
            RunTask(Pair.Key, Pair.Value, bMoving, Target);
        }
        TaskRecords->Process(); // CWorld::Process ends with CPedScriptedTaskRecord::Process
        return;
    }
    const float Seconds = Mode.Timer.State().timeStep * 0.02f;
    for (TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities.Peds)
    {
        FScriptEntities::FPed& Ped = Pair.Value;
        if (!Ped.Alive || Ped.HeldByCarJack)
        {
            continue;
        }
        bool bMoving = false;
        sa::Vector3 Target{};
        RunTask(Pair.Key, Ped, bMoving, Target);
        UpdatePedWeapon(Ped);
        // In a car the ped is where the car is.
        if (const FScriptEntities::FCar* Car = Entities.Cars.Find(Ped.Car))
        {
            Ped.Position = Car->Position;
            Ped.Heading = Car->Heading;
        }
        Spawn(Pair.Key, Ped);
        if (!Ped.Spawned)
        {
            continue;
        }
        TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Found = Mode.Streamed->AmbientPeds.Find(Ped.DrawId);
        if (!Found)
        {
            Ped.Spawned = false;
            continue;
        }
        ASaBootstrapGameMode::FStreamedState::FAmbientPed& Ambient = **Found;
        sa::PopulationPed Drawn;
        Drawn.id = Ped.DrawId;
        Drawn.model = Ped.DrawModel;
        Drawn.pedType = Ped.PedType;
        if (Ped.Car != -1)
        {
            Drawn.position = Ped.Position;
            Drawn.heading = FMath::DegreesToRadians(Ped.Heading);
            StepBikeDriverAnims(Ped, Ambient.Clump);
            Ambient.Clump.Update(Seconds);
            ApplyDriveByAim(Ped, Ambient.Clump);
            Mode.SnapshotAmbientPed(Drawn);
            continue;
        }
        // CPed::SetMoveAnim for the task's move state (4 walk, 6 run, 7 sprint), the idle when
        // it stands; a named clip of TASK_PLAY_ANIM keeps the clump to itself.
        if (bMoving)
        {
            Ped.Heading = HeadingTo(Ped.Position, Target);
        }
        const sa::ScriptPedTask* Task = Ped.Tasks.Current();
        const int32 MoveState = Task ? Task->moveState : 4;
        const int32 Wanted = !bMoving ? sa::move_anim::Idle
            : MoveState >= 7 ? sa::move_anim::Sprint : MoveState == 6 ? sa::move_anim::Run : sa::move_anim::Walk;
        if (!Ped.NamedAnim && Ped.MoveAnim != -2 && Ped.MoveAnim != Wanted)
        {
            const int32 Group = Mode.Streamed->PedModelAnimGroups.FindRef(Ped.DrawModel);
            if (!Mode.PedAnims.BlendAnimation(Ambient.Clump, Group, Wanted, 4.f))
            {
                Mode.PedAnims.BlendAnimation(Ambient.Clump, sa::move_anim::GroupDefault, Wanted, 4.f);
            }
            Ped.MoveAnim = Wanted;
        }
        // CEntity::UpdateAnim, then the move clip's root movement turned into the world
        // (CPed::CalculateNewVelocity); the ped stands on the collision ground (its physics and
        // collision with the world are not run).
        Ambient.Clump.Update(Seconds);
        if (bMoving)
        {
            const float H = FMath::DegreesToRadians(Ped.Heading);
            const sa::Vector3 Right{std::cos(H), std::sin(H), 0.f}, Forward{-std::sin(H), std::cos(H), 0.f};
            const sa::PedAnimShift Shift =
                sa::PedAnimShiftToWorld(Ambient.Clump.movement.x, Ambient.Clump.movement.y, Right, Forward, {0.f, 0.f, 1.f});
            Ped.Position.x += Shift.x;
            Ped.Position.y += Shift.y;
            bool GroundFound = false;
            const float Ground =
                Mode.Collision.FindGroundZFor3DCoord({Ped.Position.x, Ped.Position.y, Ped.Position.z + 1.f}, &GroundFound);
            if (GroundFound)
            {
                Ped.Position.z = Ground + 1.f;
            }
        }
        Drawn.position = Ped.Position;
        Drawn.heading = FMath::DegreesToRadians(Ped.Heading);
        Mode.SnapshotAmbientPed(Drawn);
    }
    // CWorld::Process (0x568A9C, after every entity's ProcessControl): CPedScriptedTaskRecord::
    // Process keeps or flushes each record by the ped's event and tasks.
    TaskRecords->Process();
}
