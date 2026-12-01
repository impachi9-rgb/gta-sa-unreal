// The step trace: one record per simulation step in the format the original game writes
// through tools/trace-recorder, and the replay of such a trace: the timer, pad and mouse as
// the steps' input, and the recorded state of one step as the start. docs/notes/
// trace-recorder.ru.md describes the format; tools/trace_compare.py compares two traces.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaUserFiles.h"

#include "Algo/BinarySearch.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

DEFINE_LOG_CATEGORY_STATIC(LogSaTrace, Log, All);

namespace {

// The field names in the order they are written; tools/trace-recorder/TraceRecorder.cpp has
// the same list.
const char kTraceFields[] =
    "step frame time_ms step_ms time_step"
    " pad_lx pad_ly pad_rx pad_ry pad_l1 pad_l2 pad_r1 pad_r2 pad_up pad_down pad_left pad_right"
    " pad_start pad_select pad_square pad_triangle pad_cross pad_circle pad_l3 pad_r3"
    " pad_chat pad_walk pad_mouselook pad_radioskip"
    " mouse_x mouse_y"
    " ped ped_x ped_y ped_z ped_heading ped_vx ped_vy ped_vz ped_move_state ped_in_vehicle"
    " veh_model veh_x veh_y veh_z veh_rx veh_ry veh_rz veh_fx veh_fy veh_fz veh_ux veh_uy veh_uz"
    " veh_vx veh_vy veh_vz veh_wx veh_wy veh_wz"
    " cam_mode cam_x cam_y cam_z cam_fx cam_fy cam_fz cam_fov"
    " view_x view_y view_z view_fx view_fy view_fz"
    // Version 2.
    " weapon_type weapon_slot weapon_state weapon_clip weapon_ammo weapon_timer"
    " ped_duck ped_free_aim ped_target ped_health ped_aim_heading"
    " ped_anim ped_anim_group ped_anim_time ped_anim_blend"
    " mouse_accel_h mouse_accel_v"
    " cam_alpha cam_alpha_speed cam_beta cam_beta_speed cam_dist"
    " cam_zoom cam_zoom_smoothed cam_col_dist cam_transition"
    " cam_h0x cam_h0y cam_h0z cam_h1x cam_h1y cam_h1z cam_last_dist cam_duck";

// -SaTraceFrames=: one record per run of the follow camera (each drawn frame; each step of a
// replayed trace). tools/trace_frames.py reads it.
const char kTraceFrameFields[] =
    "frame step time_ms time_step real_ms mouse_x mouse_y target_alpha"
    " cam_mode cam_alpha cam_beta view_x view_y view_z view_fx view_fy view_fz view_fov"
    " target_x target_y target_z ped_heading";

constexpr int32 kPadFields = 24;
// CControllerState is 24 int16 in the order of the pad_* fields.
static_assert(sizeof(sa::ControllerState) == kPadFields * sizeof(std::int16_t), "CControllerState is 0x30 bytes");

class FTraceLine
{
public:
    void Int(long long Value)
    {
        Append("%lld", Value);
    }
    // Nine significant digits give back the same float when read.
    void Float(float Value)
    {
        Append("%.9g", static_cast<double>(Value));
    }
    void Vec(const sa::Vector3& V)
    {
        Float(V.x);
        Float(V.y);
        Float(V.z);
    }
    void Zeros(int32 Count)
    {
        for (int32 I = 0; I < Count; ++I)
        {
            Int(0);
        }
    }
    void Write(FArchive& File)
    {
        Text[Length] = '\n';
        File.Serialize(Text, Length + 1);
    }

private:
    template <typename T>
    void Append(const char* Format, T Value)
    {
        if (Length != 0)
        {
            Text[Length++] = ' ';
        }
        Length += std::snprintf(Text + Length, sizeof(Text) - Length - 1, Format, Value);
    }

    // About 110 fields of at most 16 characters and a separator each.
    char Text[4096];
    int32 Length{};
};

// The start row's values by name.
struct FTraceStart
{
    const TMap<FString, FString>& Values;
    bool Has(const TCHAR* Name) const
    {
        return Values.Contains(Name);
    }
    float F(const TCHAR* Name, float Default = 0.f) const
    {
        const FString* Value = Values.Find(Name);
        return Value ? static_cast<float>(FCString::Atod(**Value)) : Default;
    }
    int32 I(const TCHAR* Name, int32 Default = 0) const
    {
        const FString* Value = Values.Find(Name);
        return Value ? static_cast<int32>(FCString::Strtoi64(**Value, nullptr, 10)) : Default;
    }
    sa::Vector3 V(const TCHAR* X, const TCHAR* Y, const TCHAR* Z) const
    {
        return {F(X), F(Y), F(Z)};
    }
};

}

void ASaBootstrapGameMode::InitTrace()
{
    const TCHAR* CommandLine = SaCommandLine();
    TraceFile.Reset();
    TraceInput.Reset();
    TraceInputNext = INDEX_NONE;
    TraceRow = nullptr;
    TraceRecords = 0;
    TraceStartSteps = 0;
    TraceStartValues.Reset();
    bTraceStartPending = false;
    TraceMouseAccelVertical = -1.f;
    FParse::Value(CommandLine, TEXT("SaTraceStart="), TraceStartSteps);
    bTraceResample = FParse::Param(CommandLine, TEXT("SaTraceResample"));
    TraceRowConsumedMs = 0.0;
    TraceRowStartMs.Reset();
    TraceResampledSteps = 0;
    if (bTraceResample)
    {
        // -SaTraceStart counts steps of 30 Hz here, the same game time at any step rate.
        TraceStartSteps = TraceStartSteps * SimHz / 30;
    }
    // A deviation for replaying traces recorded with HighFpsFixes' aimingRifleWalk (patch at
    // 0x61E0CA): the gun task's walk step becomes 0.07 per 30 FPS frame instead of the
    // executable's 0.07 per time step unit (docs/notes/trace-parity.ru.md).
    bTraceHighFpsAimWalk = FParse::Param(CommandLine, TEXT("SaTraceHighFpsAimWalk"));
    if (bTraceHighFpsAimWalk)
    {
        UE_LOG(LogSaTrace, Warning, TEXT("Trace: -SaTraceHighFpsAimWalk, the aiming walk steps as HighFpsFixes does, not as the executable."));
    }
    int32 From = 0, To = -1;
    FParse::Value(CommandLine, TEXT("SaTraceFrom="), From);
    FParse::Value(CommandLine, TEXT("SaTraceTo="), To);
    FString InputPath;
    if (FParse::Value(CommandLine, TEXT("SaTraceInput="), InputPath))
    {
        // The columns are found by name in the trace's "# fields" line. The row of step From
        // is the start state, the rows after it up to step To drive the steps.
        TArray<FString> Lines;
        TArray<FString> Fields;
        FFileHelper::LoadFileToStringArray(Lines, *InputPath);
        int32 Version = 1;
        int32 StepField = INDEX_NONE, StepMs = INDEX_NONE, TimeStep = INDEX_NONE, Pad = INDEX_NONE, Mouse = INDEX_NONE;
        for (const FString& Line : Lines)
        {
            if (Line.StartsWith(TEXT("# sa-trace ")))
            {
                Version = FCString::Atoi(*Line.Mid(11));
                continue;
            }
            if (Line.StartsWith(TEXT("# fields ")))
            {
                Line.Mid(9).ParseIntoArrayWS(Fields);
                StepField = Fields.IndexOfByKey(TEXT("step"));
                StepMs = Fields.IndexOfByKey(TEXT("step_ms"));
                TimeStep = Fields.IndexOfByKey(TEXT("time_step"));
                Pad = Fields.IndexOfByKey(TEXT("pad_lx"));
                Mouse = Fields.IndexOfByKey(TEXT("mouse_x"));
                continue;
            }
            if (Line.IsEmpty() || Line.StartsWith(TEXT("#")))
            {
                continue;
            }
            TArray<FString> Values;
            Line.ParseIntoArrayWS(Values);
            if (StepField == INDEX_NONE || StepMs == INDEX_NONE || TimeStep == INDEX_NONE || Pad == INDEX_NONE ||
                Mouse == INDEX_NONE || Pad + kPadFields > Fields.Num() || Mouse + 2 > Fields.Num() ||
                Values.Num() != Fields.Num())
            {
                UE_LOG(LogSaTrace, Error, TEXT("Trace input %s: no \"# fields\" line with step, step_ms, time_step, pad_lx.. and mouse_x, or a record of another length."), *InputPath);
                TraceInput.Reset();
                TraceStartValues.Reset();
                break;
            }
            const int32 Step = FCString::Atoi(*Values[StepField]);
            if (Step < From)
            {
                continue;
            }
            if (To >= 0 && Step > To)
            {
                break;
            }
            if (Step == From)
            {
                for (int32 I = 0; I < Fields.Num(); ++I)
                {
                    TraceStartValues.Add(Fields[I], Values[I]);
                }
                continue;
            }
            FTraceInput& Row = TraceInput.AddDefaulted_GetRef();
            Row.Step = Step;
            Row.StepMs = static_cast<uint32>(FCString::Strtoui64(*Values[StepMs], nullptr, 10));
            Row.TimeStep = static_cast<float>(FCString::Atod(*Values[TimeStep]));
            std::int16_t State[kPadFields];
            for (int32 I = 0; I < kPadFields; ++I)
            {
                State[I] = static_cast<std::int16_t>(FCString::Atoi(*Values[Pad + I]));
            }
            std::memcpy(&Row.Pad, State, sizeof(State));
            Row.MouseX = static_cast<float>(FCString::Atod(*Values[Mouse]));
            Row.MouseY = static_cast<float>(FCString::Atod(*Values[Mouse + 1]));
        }
        if (TraceInput.IsEmpty())
        {
            UE_LOG(LogSaTrace, Error, TEXT("Trace input %s has no records after step %d; the game takes its own input."), *InputPath, From);
        }
        else
        {
            TraceInputNext = 0;
            bTraceStartPending = TraceStartValues.Num() > 0;
            UE_LOG(LogSaTrace, Display, TEXT("Trace input (version %d): steps %d..%d of %s replace the timer, pad and mouse from step %d on; the start is the state after step %d."),
                Version, TraceInput[0].Step, TraceInput.Last().Step, *InputPath, TraceStartSteps, From);
            // The keys the port reads past the pad are not in a trace.
            UE_LOG(LogSaTrace, Warning, TEXT("Trace input drives the pad state, the mouse and the enter/exit button only: weapon cycling, the pickup button, the cutscene skip and the train controls read keys and get none."));
        }
    }
    TraceFramesFile.Reset();
    TraceFramesRecords = 0;
    FString FramesPath;
    if (FParse::Value(CommandLine, TEXT("SaTraceFrames="), FramesPath))
    {
        TraceFramesFile.Reset(
            SaUserFiles::MayWrite(FramesPath, TEXT("-SaTraceFrames")) ? IFileManager::Get().CreateFileWriter(*FramesPath) : nullptr);
        if (!TraceFramesFile)
        {
            UE_LOG(LogSaTrace, Error, TEXT("Camera frame trace %s could not be created."), *FramesPath);
        }
        else
        {
            const FString Header = FString::Printf(TEXT("# sa-trace-frames 1\n# source port %d Hz%s\n# fields %hs\n"), SimHz,
                TraceReplaying() ? TEXT(", replayed input (one record per step)") : TEXT(", one record per drawn frame"),
                kTraceFrameFields);
            FTCHARToUTF8 Utf8(*Header);
            TraceFramesFile->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
            UE_LOG(LogSaTrace, Display, TEXT("Camera frame trace: one record per camera run to %s."), *FramesPath);
        }
    }
    FString OutputPath;
    if (FParse::Value(CommandLine, TEXT("SaTrace="), OutputPath))
    {
        TraceFile.Reset(SaUserFiles::MayWrite(OutputPath, TEXT("-SaTrace")) ? IFileManager::Get().CreateFileWriter(*OutputPath) : nullptr);
        if (!TraceFile)
        {
            UE_LOG(LogSaTrace, Error, TEXT("Trace %s could not be created."), *OutputPath);
            return;
        }
        const FString Header = FString::Printf(TEXT("# sa-trace 2\n# source port %d Hz%s\n# fields %hs\n"), SimHz,
            TraceReplaying() ? TEXT(", replayed input") : TEXT(""), kTraceFields);
        FTCHARToUTF8 Utf8(*Header);
        TraceFile->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
        UE_LOG(LogSaTrace, Display, TEXT("Trace: one record per step to %s from step %d on."), *OutputPath, TraceStartSteps);
    }
}

void ASaBootstrapGameMode::TraceApplyStart()
{
    // The recorded state after the start step, put into the port before the first replayed
    // step. While the world streams in (-SaTraceStart=), the ped is held at the recorded place.
    const FTraceStart Start{TraceStartValues};
    if (!PedActor || Start.I(TEXT("ped")) == 0)
    {
        UE_LOG(LogSaTrace, Warning, TEXT("Trace start: no player ped in the port or in the trace; the start state is not set."));
        bTraceStartPending = false;
        return;
    }
    const bool Final = static_cast<int32>(SimSteps) >= TraceStartSteps;
    const float Heading = Start.F(TEXT("ped_heading"));
    PedPhysics.matrix.position = Start.V(TEXT("ped_x"), TEXT("ped_y"), TEXT("ped_z"));
    sa::SetRotateZOnly(PedPhysics.matrix, Heading);
    PedPhysics.currentRotation = Heading;
    PedPlayer.State().currentRotation = Heading;
    PedPlayer.State().aimingRotation = Start.F(TEXT("ped_aim_heading"), Heading);
    PedHeading = Heading;
    PedPhysics.moveSpeed = Final ? Start.V(TEXT("ped_vx"), TEXT("ped_vy"), TEXT("ped_vz")) : sa::Vector3{};
    if (!Final)
    {
        return;
    }
    bTraceStartPending = false;
    if (Start.I(TEXT("ped_in_vehicle")) != 0)
    {
        UE_LOG(LogSaTrace, Warning, TEXT("Trace start: the player is in a vehicle in the trace; only a start on foot is set."));
    }
    if (Start.I(TEXT("ped_move_state"), 1) > 1)
    {
        UE_LOG(LogSaTrace, Warning, TEXT("Trace start: move state %d in the trace; the port's animations and move state start from rest."), Start.I(TEXT("ped_move_state")));
    }
    const bool Version2 = Start.Has(TEXT("weapon_type"));
    if (Version2)
    {
        PedPhysics.health = Start.F(TEXT("ped_health"), PedPhysics.health);
        // CPed::GiveWeapon and the slot made current, then the recorded clip.
        const std::int32_t Type = Start.I(TEXT("weapon_type"));
        if (Type > 0 && WeaponsLoaded && Type < sa::weapon::LastWeapon && WeaponTable.Get(Type)->slot >= 0)
        {
            const std::int32_t Slot = PedWeaponSlots.GiveWeapon(WeaponTable, Type,
                static_cast<std::uint32_t>(Start.I(TEXT("weapon_ammo"))), PedWeaponOwner(Type), false);
            sa::PedWeapons::SwitchInputs In;
            PedWeaponSlots.MakeChangesForNewWeapon(WeaponTable, Type, In,
                [this](std::int32_t T) { return PedWeaponOwner(T).skill; });
            PedWeaponSlots.slots[Slot].ammoInClip = static_cast<std::uint32_t>(Start.I(TEXT("weapon_clip")));
            UE_LOG(LogSaTrace, Display, TEXT("Trace start: weapon %hs (%d) in slot %d, clip %d, ammo %d."),
                sa::WeaponInfoTable::WeaponName(Type), Type, Slot, Start.I(TEXT("weapon_clip")), Start.I(TEXT("weapon_ammo")));
        }
        else if (Type > 0)
        {
            UE_LOG(LogSaTrace, Warning, TEXT("Trace start: weapon type %d could not be given."), Type);
        }
        if (Start.I(TEXT("ped_duck")) != 0)
        {
            UE_LOG(LogSaTrace, Warning, TEXT("Trace start: the ped ducks in the trace; the port starts standing."));
        }
        // The mouse as the original had it: gta_sa.set and -SaMouseUniform give way.
        MenuSettings.mouseAccelHorizontal = Start.F(TEXT("mouse_accel_h"), MenuSettings.mouseAccelHorizontal);
        TraceMouseAccelVertical = Start.F(TEXT("mouse_accel_v"), -1.f);
        UE_LOG(LogSaTrace, Display, TEXT("Trace start: mouse sensitivity %.9g horizontal, %.9g vertical."),
            MenuSettings.mouseAccelHorizontal, TraceMouseAccelVertical);
    }
    else
    {
        UE_LOG(LogSaTrace, Warning, TEXT("Trace start (version 1): no weapon, health or mouse sensitivity in the trace; -SaWeapons= stays in force and the camera's history is assumed at rest."));
        // -SaTraceMouseAccel=<horizontal>[,<vertical>]: the original's sensitivity, measured
        // from the trace (docs/notes/trace-parity.ru.md); otherwise gta_sa.set and -SaMouseUniform.
        FString Accel;
        if (FParse::Value(SaCommandLine(), TEXT("SaTraceMouseAccel="), Accel, false))
        {
            FString Horizontal, Vertical;
            if (!Accel.Split(TEXT(","), &Horizontal, &Vertical))
            {
                Horizontal = Accel;
            }
            MenuSettings.mouseAccelHorizontal = FCString::Atof(*Horizontal);
            TraceMouseAccelVertical = Vertical.IsEmpty() ? -1.f : FCString::Atof(*Vertical);
            UE_LOG(LogSaTrace, Display, TEXT("Trace start: mouse sensitivity %.9g horizontal from -SaTraceMouseAccel=."),
                MenuSettings.mouseAccelHorizontal);
        }
    }
    // The follow-ped camera continues from the recorded step (FollowCamera::RestoreFollowPed).
    const int32 Mode = Start.I(TEXT("cam_mode"), 4);
    if (Mode != 4)
    {
        UE_LOG(LogSaTrace, Warning, TEXT("Trace start: camera mode %d in the trace; only the follow-ped camera (4) is restored, the port starts in mode 4."), Mode);
    }
    sa::FollowPedSnapshot Snapshot;
    Snapshot.source = Start.V(TEXT("cam_x"), TEXT("cam_y"), TEXT("cam_z"));
    Snapshot.front = Start.V(TEXT("cam_fx"), TEXT("cam_fy"), TEXT("cam_fz"));
    Snapshot.fov = Mode == 4 ? Start.F(TEXT("cam_fov"), 70.f) : 70.f;
    if (Version2 && Mode == 4)
    {
        Snapshot.hasAngles = true;
        Snapshot.alpha = Start.F(TEXT("cam_alpha"));
        Snapshot.alphaSpeed = Start.F(TEXT("cam_alpha_speed"));
        Snapshot.beta = Start.F(TEXT("cam_beta"));
        Snapshot.betaSpeed = Start.F(TEXT("cam_beta_speed"));
        Snapshot.pedZoom = static_cast<std::uint32_t>(Start.I(TEXT("cam_zoom"), 2));
        Snapshot.pedZoomSmoothed = Start.F(TEXT("cam_zoom_smoothed"), 1.5f);
        Snapshot.curDistForCam = Start.F(TEXT("cam_col_dist"), 1.f);
        Snapshot.hasHistory = true;
        Snapshot.history0 = Start.V(TEXT("cam_h0x"), TEXT("cam_h0y"), TEXT("cam_h0z"));
        Snapshot.history1 = Start.V(TEXT("cam_h1x"), TEXT("cam_h1y"), TEXT("cam_h1z"));
        Snapshot.lastDistance = Start.F(TEXT("cam_last_dist"));
        Snapshot.duckCamMotionFactor = Start.F(TEXT("cam_duck"));
    }
    PedCamera.RestoreFollowPed(Snapshot, PedPhysics.matrix.position, CurrArea != 0);
    PedCameraMode = 4;
    ActiveCameraMode = 4;
    CamTransition.State().transitionState = false;
    // TheCamera.GetForward(): the frame's view matrix of the start step.
    PedCameraForward = Start.Has(TEXT("view_fx")) ? Start.V(TEXT("view_fx"), TEXT("view_fy"), TEXT("view_fz")) : Snapshot.front;
    PedCameraOrientation = FMath::Atan2(PedCameraForward.x, PedCameraForward.y);
    UE_LOG(LogSaTrace, Display, TEXT("Trace start: ped at %.3f %.3f %.3f heading %.4f, camera alpha %.5f beta %.5f%s."),
        PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z, Heading,
        PedCamera.State().alpha, PedCamera.State().beta, Snapshot.hasHistory ? TEXT(" with its history") : TEXT(""));
}

void ASaBootstrapGameMode::TraceBeginStep()
{
    // Before CTimer::Update: the row that drives this step, and whether the step is recorded.
    TraceRow = nullptr;
    TracePad = sa::ControllerState{};
    bTraceStep = static_cast<int32>(SimSteps) >= TraceStartSteps;
    TraceRecordStep = static_cast<int32>(TraceRecords);
    if (bTraceStartPending)
    {
        TraceApplyStart();
    }
    if (!bTraceStep || !TraceReplaying())
    {
        return;
    }
    if (TraceInputNext >= TraceInput.Num())
    {
        // The recorded input has ended: so does the trace, with as many records as rows.
        UE_LOG(LogSaTrace, Display, TEXT("Trace input finished after %d steps."), TraceInput.Num());
        TraceInputNext = INDEX_NONE;
        TraceFile.Reset();
        TraceFramesFile.Reset();
        bTraceStep = false;
        EndRun(TEXT("the trace input ended"));
        return;
    }
    if (bTraceResample)
    {
        // The step covers StepMilliseconds of the rows' time from where the last one ended. The
        // pad is the row's at the start of the 30 FPS frame the step belongs to, so that every rate
        // sees the same presses and releases (a step's own start would let a faster rate catch
        // a release a 30 Hz step skips); the mouse counts are shared out by time.
        if (TraceRowStartMs.Num() != TraceInput.Num())
        {
            TraceRowStartMs.SetNum(TraceInput.Num());
            double Start = 0.0;
            for (int32 Index = 0; Index < TraceInput.Num(); ++Index)
            {
                TraceRowStartMs[Index] = Start;
                Start += FMath::Max<double>(TraceInput[Index].StepMs, 1.0);
            }
        }
        const double FrameStartMs =
            static_cast<double>(static_cast<uint64>(TraceResampledSteps) * 30 / static_cast<uint64>(SimHz)) * 1000.0 / 30.0;
        ++TraceResampledSteps;
        const int32 PadRow = FMath::Clamp(static_cast<int32>(Algo::UpperBound(TraceRowStartMs, FrameStartMs)) - 1, 0,
            TraceInput.Num() - 1);
        const double StepMs = StepMilliseconds(SimSteps);
        TraceResampled = TraceInput[TraceInputNext];
        TraceResampled.Pad = TraceInput[PadRow].Pad;
        TraceResampled.StepMs = static_cast<uint32>(StepMs);
        TraceResampled.TimeStep = StepTimeStep();
        TraceResampled.MouseX = 0.f;
        TraceResampled.MouseY = 0.f;
        double Left = StepMs;
        while (Left > 0.0 && TraceInputNext < TraceInput.Num())
        {
            const FTraceInput& Row = TraceInput[TraceInputNext];
            const double RowMs = FMath::Max<double>(Row.StepMs, 1.0);
            const double Take = FMath::Min(Left, RowMs - TraceRowConsumedMs);
            TraceResampled.MouseX += static_cast<float>(Row.MouseX * Take / RowMs);
            TraceResampled.MouseY += static_cast<float>(Row.MouseY * Take / RowMs);
            TraceRowConsumedMs += Take;
            Left -= Take;
            if (TraceRowConsumedMs >= RowMs - 1e-9)
            {
                ++TraceInputNext;
                TraceRowConsumedMs = 0.0;
            }
        }
        TraceRow = &TraceResampled;
        TraceRecordStep = TraceRow->Step;
        return;
    }
    TraceRow = &TraceInput[TraceInputNext++];
    // A replay's records carry the steps of the rows that drove them.
    TraceRecordStep = TraceRow->Step;
}

void ASaBootstrapGameMode::TraceStepInput()
{
    if (!TraceRow)
    {
        return;
    }
    // The recorded NewMouseControllerState: x as counted, y after CPad::UpdateMouse's
    // inversion. The cameras take StepMouseX and -StepMouseY with the same inversion.
    StepKeys.reset();
    StepMouseX = TraceRow->MouseX;
    StepMouseY = -TraceRow->MouseY * (MenuSettings.invertMouseY ? -1.f : 1.f);
    TracePad = TraceRow->Pad;
}

void ASaBootstrapGameMode::TraceEndStep()
{
    if (!TraceFile || !bTraceStep)
    {
        return;
    }
    const sa::TimerState& Time = Timer.State();
    FTraceLine Line;
    Line.Int(TraceRecordStep);
    Line.Int(Time.frameCounter);
    Line.Int(Time.timeInMilliseconds);
    Line.Int(Time.timeInMilliseconds - Time.previousTimeInMilliseconds);
    Line.Float(Time.timeStep);

    std::int16_t State[kPadFields];
    std::memcpy(State, &TracePad, sizeof(State));
    for (const std::int16_t Value : State)
    {
        Line.Int(Value);
    }
    Line.Float(StepMouseX);
    Line.Float(-StepMouseY * (MenuSettings.invertMouseY ? -1.f : 1.f));

    if (PedActor)
    {
        Line.Int(1);
        Line.Vec(PedPhysics.matrix.position);
        Line.Float(PedPhysics.currentRotation);
        Line.Vec(PedPhysics.moveSpeed);
        Line.Int(PedPhysics.moveState);
        Line.Int(PlayerInVehicle ? 1 : 0);
    }
    else
    {
        Line.Zeros(10);
    }

    if (PlayerInVehicle && Vehicle)
    {
        const sa::VehiclePhysicsState& Car = Vehicle->Physics();
        Line.Int(Car.modelId);
        Line.Vec(Car.matrix.position);
        Line.Vec(Car.matrix.right);
        Line.Vec(Car.matrix.forward);
        Line.Vec(Car.matrix.up);
        Line.Vec(Car.moveSpeed);
        Line.Vec(Car.turnSpeed);
    }
    else
    {
        Line.Int(-1);
        Line.Zeros(18);
    }

    // Cams[ActiveCam] after its own step, then the view after CCamera::Process's blend.
    Line.Int(ActiveCameraMode);
    Line.Vec(ActiveCameraView.source);
    Line.Vec(ActiveCameraView.front);
    Line.Float(ActiveCameraView.fov);
    Line.Vec(TraceViewSource);
    Line.Vec(TraceViewFront);

    // Version 2.
    if (PedActor)
    {
        const sa::Weapon& Weapon = PedWeaponSlots.Active();
        Line.Int(Weapon.type);
        Line.Int(PedWeaponSlots.activeSlot);
        Line.Int(static_cast<int32>(Weapon.state));
        Line.Int(Weapon.ammoInClip);
        Line.Int(Weapon.totalAmmo);
        Line.Int(static_cast<int32>(Weapon.timeForNextShot - Time.timeInMilliseconds));
        Line.Int((PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0 ? 1 : 0);
        Line.Int((PedWeaponSlots.playerFlags & 8) != 0 ? 1 : 0);
        // m_pPlayerTargettedPed: the port has no lock-on target (docs/notes/weapons.ru.md).
        Line.Int(0);
        Line.Float(PedPhysics.health);
        Line.Float(PedPlayer.State().aimingRotation);
        const sa::AnimBlendAssociation* Seen = nullptr;
        for (const sa::AnimBlendAssociation& Association : PedClump.associations)
        {
            if (!Seen || Association.blendAmount > Seen->blendAmount)
            {
                Seen = &Association;
            }
        }
        if (Seen)
        {
            Line.Int(Seen->animId);
            Line.Int(Seen->groupId);
            Line.Float(Seen->currentTime);
            Line.Float(Seen->blendAmount);
        }
        else
        {
            Line.Int(-1);
            Line.Zeros(3);
        }
    }
    else
    {
        Line.Zeros(11);
        Line.Int(-1);
        Line.Zeros(3);
    }
    Line.Float(MenuSettings.mouseAccelHorizontal);
    Line.Float(AimMouseAccelVertical());
    const sa::FollowCameraState& Cam = PlayerInVehicle && VehicleSession ? VehicleSession->Camera.State() : PedCamera.State();
    Line.Float(Cam.alpha);
    Line.Float(Cam.alphaSpeed);
    Line.Float(Cam.beta);
    Line.Float(Cam.betaSpeed);
    Line.Float(Cam.distance);
    Line.Int(Cam.pedZoom);
    Line.Float(Cam.pedZoomSmoothed);
    Line.Float(Cam.curDistForCam);
    Line.Int(CamTransition.State().transitionState ? 1 : 0);
    Line.Vec(Cam.targetHistory[0]);
    Line.Vec(Cam.targetHistory[1]);
    Line.Float(Cam.lastDistance);
    Line.Float(Cam.duckCamMotionFactor);

    Line.Write(*TraceFile);
    ++TraceRecords;
    if (TraceRecords % 30 == 0)
    {
        TraceFile->Flush();
    }
}

void ASaBootstrapGameMode::TraceCameraFrame(const FCameraTick& Tick, float Alpha, float Beta)
{
    if (!TraceFramesFile)
    {
        return;
    }
    FTraceLine Line;
    Line.Int(TraceFramesRecords);
    Line.Int(SimSteps);
    Line.Int(Tick.TimeInMilliseconds);
    Line.Float(Tick.TimeStep);
    Line.Float(static_cast<float>(ElapsedMilliseconds));
    Line.Float(Tick.MouseX);
    Line.Float(-Tick.MouseY * (MenuSettings.invertMouseY ? -1.f : 1.f));
    Line.Float(Tick.Alpha);
    Line.Int(ActiveCameraMode);
    Line.Float(Alpha);
    Line.Float(Beta);
    Line.Vec(TraceViewSource);
    Line.Vec(TraceViewFront);
    Line.Float(CameraCurrent.Fov);
    const bool InCar = PlayerInVehicle && Vehicle;
    const sa::Vector3 Target = InCar ? (Tick.bInterpolated ? Vehicle->DrawnMatrix(Tick.Alpha).position : Vehicle->Physics().matrix.position)
        : PedPhysics.matrix.position;
    if (!InCar && Tick.bInterpolated && PedPoseCurrent.bValid && PedPosePrevious.bValid)
    {
        const FVector P = FMath::Lerp(PedPosePrevious.Position, PedPoseCurrent.Position, static_cast<double>(Tick.Alpha));
        Line.Vec({static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)});
    }
    else
    {
        Line.Vec(Target);
    }
    Line.Float(PedPhysics.currentRotation);
    Line.Write(*TraceFramesFile);
    ++TraceFramesRecords;
    if (TraceFramesRecords % 120 == 0)
    {
        TraceFramesFile->Flush();
    }
}
