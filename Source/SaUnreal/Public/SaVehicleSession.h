#pragma once

#include "CoreMinimal.h"

#include "BikeRiderAnims.h"
#include "CameraCollision.h"
#include "CameraNearClip.h"
#include "CarJack.h"
#include "CarLineUp.h"
#include "FollowCamera.h"
#include "PlayerControl.h"
#include "PlayerGoToPoint.h"
#include "TrafficOccupants.h"
#include "VehiclePad.h"
#include "VehiclePhysics.h"
#include "VehicleRecording.h"
#include "WaitPedOutCar.h"

// A fixed driving input: from Time (game milliseconds after the route starts) on, these keys
// are held until the next step. tools/vehicle_route.py drives the original game from the same
// file.
struct FSaRouteStep
{
    uint32 Time{};
    sa::DrivingKeys Keys;
};

// Parses a route file: one "<ms> <keys...>" line per step, keys W S A D SPACE (or - for none),
// '#' comments. Steps must be in time order.
bool SaParseRoute(const FString& Text, TArray<FSaRouteStep>& OutSteps, FString& OutError);

// One frame of a recording of the original game (tools/vehicle_route.py record): the frame's
// time step and pad, and the vehicle at its end.
struct FSaReplayFrame
{
    uint32 Frame{};
    uint32 RouteMs{};
    float Step{};
    sa::VehiclePadInput Pad;
    sa::Vector3 Position{}, Forward{}, Up{}, MoveSpeed{}, TurnSpeed{};
};

// Parses a recording; rows before the first input are kept (the start state).
bool SaParseReplay(const FString& Text, TArray<FSaReplayFrame>& OutFrames, FString& OutError);

// The player's enter and leave car tasks for the driver door (CTaskComplexEnterCarAsDriver and
// CTaskComplexLeaveCar as far as the door anims go).
enum class ESaCarTask : uint8
{
    None,
    GoToDoor,    // CTaskComplexGoToCarDoorAndStandStill
    Align,       // CTaskSimpleCarAlign: CAR_align_LHS
    OpenDoor,    // CTaskSimpleCarOpenDoorFromOutside: CAR_open_LHS
    GetIn,       // CTaskSimpleCarGetIn: CAR_getin_LHS
    CloseDoor,   // CTaskSimpleCarCloseDoorFromInside: CAR_closedoor_LHS
    Driving,     // CTaskSimpleCarDrive: CAR_sit
    GetOut,      // CTaskSimpleCarGetOut: CAR_getout_LHS
    CloseOutside,// CTaskSimpleCarCloseDoorFromOutside: CAR_close_LHS
    PullOut,     // CTaskSimpleCarSlowDragPedOut: CAR_pulloutL_LHS / _RHS (SaBootstrapCarJack.cpp)
    Shuffle,     // CTaskSimpleCarShuffle: CAR_shuffle_RHS, from the passenger seat to the driver's
    // CTaskComplexLeaveCar by speed (LeaveCar.h, docs/notes/leave-car.ru.md):
    WaitToSlowDown, // CTaskSimpleCarWaitToSlowDown: seated, the car's automatic handbrake
    JumpOut,     // CTaskSimpleCarJumpOut in the seat: CAR_rollout_LHS until it leaves the car
    RollOut,     // CTaskSimpleCarJumpOut out of the car: the rest of CAR_rollout, on foot
    GetUp,       // CTaskComplexGetUpAndStandStill: CTaskSimpleGetUp's GETUP / GETUP_front
    PickUpBike,  // CTaskSimplePickUpBike: CAR_align[HI]_LHS / _RHS lifts a fallen bike (bug 240)
    // CTaskSimpleWaitUntilPedIsOutCar (WaitPedOutCar.h): after a pull-out the player quit, CJ stands
    // facing away from the car until the pulled-out ped has left it
    WaitPedOutCar
};

// The driving state the game mode keeps for the player's vehicle.
struct FSaVehicleSession
{
    sa::PadInput Pad;                 // CPad 0 while driving
    TArray<FSaRouteStep> Route;       // -SaVehicleRoute=<file>
    bool RouteActive{};
    // The rider left this bike (STATUS_ABANDONED, bug 128): the time, and whether its fall was logged.
    double BikeLeftSeconds{-1.0};
    bool BikeFallLogged{};
    // The player's helicopter: its height when the rotor first flew, and the next 10 m climb to log.
    float HeliTakeOffZ = -1.0e9f;
    int32 HeliClimbLogged = 0;
    // Bug 317: one second after getting off a bike, how far CJ stands above the bike's centre at
    // the exit (scenario bike-off-at-wall); -1 when nothing is to be logged.
    double BikeExitCheckSeconds{-1.0};
    float BikeExitBikeZ{};
    uint32 RouteStart{};              // game ms when the route began
    int32 RouteWait{};                // frames to settle before the route starts
    // The route's car waits where it was put until the streamed collision under it exists (an
    // off-screen run can step before the world is loaded and drop it through the ground).
    bool RouteGroundSeen{};
    sa::Vector3 RouteSpawn{};
    bool PushDone{};                  // -SaVehiclePushAt= has given the car its speed
    TUniquePtr<FArchive> RiderLog;
    TUniquePtr<FArchive> Log;         // -SaVehicleLog=<file>: one line per frame
    uint32 Frames{};
    // UpdateVehicle's step until FinishVehicleStep runs after the joint collision passes: its
    // input, the replayed row and the route time.
    bool bStepPending{};
    sa::VehicleFrameInput StepInput;
    int32 StepReplayed{INDEX_NONE};
    uint32 StepRouteMs{};
    TArray<FSaReplayFrame> Replay;    // -SaVehicleReplay=<recording>
    int32 ReplayNext{INDEX_NONE};     // next recorded frame to simulate
    TSet<int32> DamagedObjects;       // objects whose damage event was logged
    ESaCarTask CarTask{ESaCarTask::None};
    float CarTaskSeconds{};           // time in the current step
    // The step in which CTaskSimpleCarSetPedInAsDriver ran (bug 271): CCarEnterExit::AddInCarAnim
    // blends CAR_sit / BIKE_RIDE in at 1000, but the frames of this step were taken before it and
    // CTaskSimpleCarDrive::SetPedPosition puts the ped in the seat only from the next frame
    // (0x64B950 sets the drive task and leaves the matrix alone). Until the next car task step
    // the ped stays where the get-in line-up left it.
    bool SeatedThisStep{};
    // CTaskComplexGoToCarDoorAndStandStill: its CTaskSimpleGoToPoint to the door, and whether that
    // subtask has finished (CreateNextSubTask runs at the next step).
    sa::GoToPointTask GoToDoor;
    bool GoToDoorFinished{};
    // CTaskUtilityLineUpPedWithCar as CTaskComplexEnterCar::CreateTaskUtilityLineUpPedWithCar
    // (0x63ACC0) makes it for a bike's get-in: the door minus where the ped stood, faded out by
    // ProcessPed (0x6513A0) until m_fTime (now + 600 ms, constructor 0x64FBB0). Bug 215.
    sa::Vector3 LineUpOffset{};
    uint32 LineUpEndMs{};
    bool bLineUp{};
    int32 PickUpAnim{-1};             // CTaskSimplePickUpBike::StartAnim's anim
    // A car's CTaskUtilityLineUpPedWithCar (CarLineUp.h, bugs 107 and 193): made at the door by
    // CTaskComplexEnterCar (offset, 600 ms, mode 0) or by CTaskComplexLeaveCar (no offset, mode 0,
    // mode 2 once CTaskSimpleCarGetOut is over), run by every enter and exit subtask's SetPedPosition.
    sa::LineUpPedWithCar CarLineUp;
    // CTaskComplexGoToCarDoorAndStandStill's route round the car (ComputeRouteToDoor, bug 35): the
    // points, the one walked to, and the door the route was made for.
    sa::pedgeometry::PointRoute DoorRoute;
    int32 DoorRoutePoint{};
    bool bDoorRoute{};
    sa::Vector3 DoorRouteTarget{};
    // CTaskSimpleCarGetOut::ComputeAnimID (0x647330): the anim (a crawl out of an upside-down car,
    // bug 193) and the task's upside-down flag.
    int32 GetOutAnim{-1};
    bool bGetOutUpsideDown{};
    float DoorRatio{};                // the driver door's open ratio (CDoor)
    sa::BikeRiderAnimsState RiderAnims;
    bool RiderLoaded{};
    bool RiderEffectsWarned{};
    bool EnterRequested{};            // -SaEnterCarAt: a scripted press (captures)
    int32 PressesDone{};
    int32 RadioPressesDone{};
    // The session car as CVehicleRecording sees it (m_autoPilot, the bike/train types).
    sa::VehicleRecordingCar RecordingCar;
    sa::FollowCamera Camera;          // TheCamera.Cams[0] in MODE_CAM_ON_A_STRING
    TUniquePtr<sa::CameraCollision> CameraCollision;
    sa::CameraGroundHeightState CameraGround; // CCamera::CalculateGroundHeight's statics
    // Taking an occupied car (SaBootstrapCarJack.cpp, docs/notes/carjack.ru.md).
    int32 Door{sa::car_door::LeftFront}; // the door CCarEnterExit::GetNearestCarDoor chose
    bool bHasCrew{};                  // the car came from the traffic with its occupants
    int32 CrewCarId{INDEX_NONE};      // its traffic id: the occupants' ambient ped ids
    int32 CrewModel{-1};
    sa::TrafficCrew Crew;             // who still sits in it
    // CTaskComplexEnterCar's m_EnterCarStartTime and its quit flags (m_nFlags bits 2 and 4),
    // set by CCarEnterExit::IsPlayerToQuitCarEnter in ControlSubTask (0x63A890).
    int32 EnterStartMs{};
    bool QuitAfterOpeningDoor{};
    bool QuitAfterDraggingPedOut{};
    int32 JackSeat{sa::kNoSeat};      // the seat CTaskSimpleCarSlowDragPedOut empties
    int32 JackVictimId{INDEX_NONE};   // the ambient ped drawing whoever sat there
    bool TryingToExit{};              // CPlayerInfo::m_bTryingToExitCar (+0xD5)
    float JumpOutSpeed{};             // CTaskSimpleCarJumpOut +0x14: the car's speed, decaying
    std::int32_t JackTask{200};       // the decision the pulled-out ped's CEventDraggedOutCar took
    // CTaskComplexEnterCar's TASK_SIMPLE_WAIT_UNTIL_PED_OUT_CAR subtask (0x63F2ED): its state, the
    // pulled-out ped as m_pDraggedPed (JackVictimId) is its target.
    sa::WaitPedOutCarTask WaitPedOutCar;
};
