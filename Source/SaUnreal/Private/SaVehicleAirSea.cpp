// CPlane's, CHeli's and CBoat's own parts around the base vehicle (docs/notes/aircraft.ru.md,
// docs/notes/boat_components.ru.md): the services the core's PlaneLifecycle, HeliPresentation and
// BoatComponents ask of RenderWare, FX and audio, answered from the vehicle's model frames.
#include "SaVehicle.h"

#include "SaBootstrapGameMode.h"

#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaVehicleAirSea, Log, All);

namespace {

// CVehicleModelInfo's boatIds (0x8A7EA8 in the matching source's table): the frame names
// CClumpModelInfo::FillFrameArray puts into m_aBoatNodes, by eBoatNodes id.
struct FBoatNodeName
{
    const TCHAR* Name;
    int32 Id;
};
constexpr FBoatNodeName BoatNodeNames[] = {
    {TEXT("boat_moving_hi"), 1},  {TEXT("boat_rudder_hi"), 3},     {TEXT("boat_flap_left"), 4},
    {TEXT("boat_flap_right"), 5}, {TEXT("boat_rearflap_left"), 6}, {TEXT("boat_rearflap_right"), 7},
    {TEXT("static_prop"), 8},     {TEXT("moving_prop"), 9},        {TEXT("static_prop2"), 10},
    {TEXT("moving_prop2"), 11},   {TEXT("windscreen_hi_ok"), 2},
};

// CMatrix * CVector (0x59C890), the sums in the executable's order: a frame's LTM position.
sa::Vector3 BoatNodeLtmPosition(const sa::Matrix& M, const sa::Vector3& V)
{
    return {M.up.x * V.z + M.forward.x * V.y + M.right.x * V.x + M.position.x,
        M.up.y * V.z + M.right.y * V.x + M.forward.y * V.y + M.position.y,
        M.up.z * V.z + M.right.z * V.x + M.forward.z * V.y + M.position.z};
}

// Effects and audio: the host makes no gun flashes, nozzle, fire or propeller FX for these
// vehicles (every handle stays 0) and ends the vehicle's audio entity in VehicleEndPlay (bug 270).
void LogUnmadeEffect(const TCHAR* What)
{
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaVehicleAirSea, Warning, TEXT("Air/sea parts: %s of an effect the host never made (not ported)."), What);
    }
}

class FPlaneServices final : public sa::plane::Services
{
public:
    FPlaneServices(const FSaVehicleModel& InModel, uint8& InHidden) : Model(InModel), Hidden(InHidden) {}
    void HideFirstObject(std::int32_t Node) override
    {
        // eCarNodes 2..7 (CAR_WHEEL_RF, RM, RR, LF, LM, LR) to the host's wheels (lf, lr, rf, rr);
        // the host draws each wheel from one mesh, so the wheel's first object is all of it.
        const int32 Wheel = Node == 2 ? 2 : Node == 4 ? 3 : Node == 5 ? 0 : Node == 7 ? 1 : INDEX_NONE;
        if (Wheel == INDEX_NONE)
        {
            UE_LOG(LogSaVehicleAirSea, Warning, TEXT("Plane %s: HideFirstObject of node %d has no host wheel."), *Model.Name, Node);
            return;
        }
        Hidden = static_cast<uint8>(Hidden | (1u << Wheel));
    }
    float WheelPositionZ(std::int32_t Wheel, bool bLocal) override
    {
        // CVehicleModelInfo::GetWheelPosn (0x4C7DB0): a plane's wheel frame through its parents
        // (model space), or with bSkipTransforms its own frame matrix (relative to its parent).
        static const TCHAR* Sides[] = {TEXT("lf"), TEXT("lr"), TEXT("rf"), TEXT("rr")};
        for (const FSaVehicleFrame& Frame : Model.Frames)
        {
            if (Frame.Kind != ESaVehicleFrameKind::Wheel || Frame.Side != Sides[Wheel])
            {
                continue;
            }
            if (!bLocal)
            {
                return Frame.Rest.position.z;
            }
            const sa::Matrix Local = sa::Multiply(sa::Invert(Frame.ParentRest), Frame.Rest);
            return Local.position.z;
        }
        return Model.Setup.wheelPositions[static_cast<std::size_t>(Wheel)].z;
    }
    void KillEffect(sa::plane::Handle) override { LogUnmadeEffect(TEXT("CPlane: Kill")); }
    void DestroyEffect(sa::plane::Handle) override { LogUnmadeEffect(TEXT("CPlane: Destroy")); }
    void FreeGunFlashArray(sa::plane::Handle) override { LogUnmadeEffect(TEXT("CPlane: delete[] of the gun flashes")); }
    void TerminateAudio() override {}

private:
    const FSaVehicleModel& Model;
    uint8& Hidden;
};

class FHeliServices final : public sa::heli::Services
{
public:
    FHeliServices(const FSaVehicleModel& InModel, std::array<std::uint8_t, 4>& InAlpha) : Model(InModel), Alpha(InAlpha) {}
    void SetVehicleColours(const std::array<std::uint8_t, 4>&) override
    {
        // CVehicleModelInfo::SetVehicleColour: the host's materials took the colours at spawn.
    }
    sa::heli::Handle CurrentAtomic(sa::heli::Handle Frame) override
    {
        // Frame handles are rotor slot + 1; a frame with a mesh has a current atomic.
        for (const FSaVehicleFrame& Each : Model.Frames)
        {
            if (Each.HeliRotor + 1 == static_cast<int32>(Frame) && !Each.Meshes.IsEmpty())
            {
                return Frame;
            }
        }
        return 0;
    }
    void SetAtomicAlpha(sa::heli::Handle Atomic, std::uint8_t Value) override
    {
        Alpha[static_cast<std::size_t>(Atomic - 1)] = Value;
    }
    void RenderEntity() override {}
    void KillEffect(sa::heli::Handle) override { LogUnmadeEffect(TEXT("CHeli: Kill")); }
    void DestroyEffect(sa::heli::Handle) override { LogUnmadeEffect(TEXT("CHeli: Destroy")); }
    void FreeGunFlashArray(sa::heli::Handle) override { LogUnmadeEffect(TEXT("CHeli: delete[] of the gun flashes")); }
    void TerminateAudio() override {}

private:
    const FSaVehicleModel& Model;
    std::array<std::uint8_t, 4>& Alpha;
};

class FBoatServices final : public sa::boat::Services
{
public:
    FBoatServices(const FSaVehicleModel& InModel, const sa::Matrix& InMatrix) : Model(InModel), Matrix(InMatrix) {}
    void FillFrameArray(sa::boat::Handle, std::array<sa::boat::Handle, 12>& Nodes) override
    {
        // Frame handles are the index in BoatNodeNames + 1.
        for (int32 I = 0; I < UE_ARRAY_COUNT(BoatNodeNames); ++I)
        {
            if (Model.NodeRest.Contains(BoatNodeNames[I].Name))
            {
                Nodes[static_cast<std::size_t>(BoatNodeNames[I].Id)] = static_cast<sa::boat::Handle>(I + 1);
            }
        }
    }
    sa::boat::Position FrameWorldPosition(sa::boat::Handle Frame) override
    {
        // RwFrameGetLTM: the node's model-space position through the vehicle's matrix.
        const sa::Matrix* Rest = Model.NodeRest.Find(BoatNodeNames[Frame - 1].Name);
        const sa::Vector3 P = BoatNodeLtmPosition(Matrix, Rest ? Rest->position : sa::Vector3{});
        return {P.x, P.y, P.z};
    }
    void KillEffect(sa::boat::Handle) override { LogUnmadeEffect(TEXT("CBoat: Kill")); }
    void TerminateAudio() override {}
    void FormatHandling(bool, double) override {}

private:
    const FSaVehicleModel& Model;
    const sa::Matrix& Matrix;
};

}

void ASaVehicle::InitAirSeaParts()
{
    if (State.kind == sa::VehicleKind::Plane)
    {
        // CPlane::CPlane (0x6C8E20) after CAutomobile's constructor, 0x6C8E52..0x6C912A.
        PlaneLife = {};
        PlaneLife.physicalFlags = State.physicalFlags;
        PlaneLife.wheelHeights = State.wheelPosition;
        PlaneLife.removalFlags = static_cast<std::uint8_t>(State.vehicleLowerFlags & 0xFFu);
        FPlaneServices Services(*VehicleModel, PlaneHiddenWheels);
        // The Hydra's nozzle limit (its m_nMiscComponentAngle) is not read: the host makes no Hydra
        // (Rustler and Dodo only, Spawn).
        sa::plane::Initialise(PlaneLife, State.modelId, 0, Services);
        State.physicalFlags = PlaneLife.physicalFlags;
        State.vehicleLowerFlags = (State.vehicleLowerFlags & ~0xFFu) | PlaneLife.removalFlags;
        State.plane.lateral = PlaneLife.yaw;
        State.plane.pitch = PlaneLife.pitch;
        State.plane.roll = PlaneLife.roll;
        State.plane.throttle = PlaneLife.throttle;
        State.plane.propSpeed = PlaneLife.engineSpeed;
        State.plane.propAngle = PlaneLife.propellerAngle;
        State.plane.landingGear = PlaneLife.gearAngle;
        State.plane.stallCounter = PlaneLife.stallCounter;
        // m_aWheelSuspensionHeights become heights in each wheel's parent frame (the gear). The
        // host draws the wheel frames flattened in model space (VehicleWheelMatrix), so it keeps
        // the model-space heights; the converted ones stay in PlaneLife.wheelHeights.
        if (PlaneHiddenWheels != 0)
        {
            ApplyHiddenMeshes();
        }
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleAirSea, Display, TEXT("Plane %s: CPlane::CPlane (sa::plane::Initialise): flags %08x, removal "
                "flags %02x, gear %.1f, wheel heights in the gear frame %.3f %.3f %.3f %.3f (drawn in model space: "
                "%.3f %.3f %.3f %.3f). Not ported: the door/panel it sets up, the AI heights, CPlane::IsAlreadyFlying's "
                "script command."), *VehicleModel->Name, State.physicalFlags, PlaneLife.removalFlags, State.plane.landingGear,
                PlaneLife.wheelHeights[0], PlaneLife.wheelHeights[1], PlaneLife.wheelHeights[2], PlaneLife.wheelHeights[3],
                State.wheelPosition[0], State.wheelPosition[1], State.wheelPosition[2], State.wheelPosition[3]);
        }
    }
    else if (State.kind == sa::VehicleKind::Heli)
    {
        HeliRender = {};
        HeliGunFlashes = 0;
        for (const FSaVehicleFrame& Frame : VehicleModel->Frames)
        {
            if (Frame.HeliRotor != INDEX_NONE && HeliRender.rotorFrames[static_cast<std::size_t>(Frame.HeliRotor)] == 0)
            {
                HeliRender.rotorFrames[static_cast<std::size_t>(Frame.HeliRotor)] =
                    static_cast<sa::heli::Handle>(Frame.HeliRotor + 1);
            }
        }
    }
    else if (State.kind == sa::VehicleKind::Boat)
    {
        // CBoat::SetModelIndex -> CBoat::SetupModelNodes (0x6F01A0).
        BoatParts = {};
        BoatParts.clump = 1;
        FBoatServices Services(*VehicleModel, State.matrix);
        sa::boat::SetupModelNodes(BoatParts, Services);
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            int32 Found = 0;
            for (const sa::boat::Handle Node : BoatParts.nodes)
            {
                Found += Node != 0 ? 1 : 0;
            }
            UE_LOG(LogSaVehicleAirSea, Display, TEXT("Boat %s: CBoat::SetupModelNodes found %d of 11 nodes. Not ported: "
                "CBoat::PreRender's node rotations and the boat_prop FX at static_prop (so CBoat::GetComponentWorldPosition "
                "has no caller yet), the handling debug keys (DebugCode, DisplayHandlingData, ModifyHandlingValue)."),
                *VehicleModel->Name, Found);
        }
    }
}

void ASaVehicle::ReleaseAirSeaParts()
{
    if (bAirSeaReleased)
    {
        return;
    }
    bAirSeaReleased = true;
    // Each class's own destructor body before the base's (~CPlane 0x6C9160, ~CHeli 0x6C4340,
    // ~CBoat 0x6F00F0). GetPlaneNumGuns is not asked: the host makes no gun flash array.
    if (State.kind == sa::VehicleKind::Plane)
    {
        FPlaneServices Services(*VehicleModel, PlaneHiddenWheels);
        sa::plane::ReleaseResources(PlaneLife, {}, Services);
    }
    else if (State.kind == sa::VehicleKind::Heli)
    {
        FHeliServices Services(*VehicleModel, HeliRotorAlpha);
        sa::heli::ReleaseResources(HeliGunFlashes, {}, Services);
    }
    else if (State.kind == sa::VehicleKind::Boat)
    {
        FBoatServices Services(*VehicleModel, State.matrix);
        sa::boat::ReleaseResources(BoatParts, Services);
    }
}

void ASaVehicle::RenderHeliRotors()
{
    // CHeli::Render (0x6C4400) as the renderer draws the helicopter.
    const std::array<std::uint8_t, 4> Before = HeliRotorAlpha;
    FHeliServices Services(*VehicleModel, HeliRotorAlpha);
    sa::heli::Render(HeliRender, LastFrameInput.timeInMilliseconds, Services);
    if (HeliRotorAlpha != Before)
    {
        ApplyHiddenMeshes();
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleAirSea, Display, TEXT("Heli %s: CHeli::Render rotor alpha %d %d %d %d (static main, tail, "
                "moving main, tail). Not read by the host: its DontUseSmallerRemovalRange (%u)."), *VehicleModel->Name,
                HeliRotorAlpha[0], HeliRotorAlpha[1], HeliRotorAlpha[2], HeliRotorAlpha[3], HeliRender.removalDeadline);
        }
    }
}

void ASaVehicle::HeliSearchLightToGame()
{
    if (UWorld* OwnWorld = GetWorld())
    {
        if (ASaBootstrapGameMode* Mode = OwnWorld->GetAuthGameMode<ASaBootstrapGameMode>())
        {
            Mode->HeliPreRenderSearchLight(*this);
        }
    }
}

void ASaVehicle::AddHeliSearchLight(sa::heli::Registry& Registry, bool bClockInNightRange)
{
    // CHeli::PreRender 0x6C5459..0x6C54F7.
    const sa::HeliSearchLightSource Light = sa::HeliSearchLightPreRender(SearchLight, State.matrix, bClockInNightRange);
    if (!Light.shining)
    {
        return;
    }
    if (Registry.count >= Registry.lights.size())
    {
        // The exe appends past HeliSearchLights[2] unchecked (only two helicopters shine at once
        // in its game); the host keeps the two it has and logs the third.
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleAirSea, Warning, TEXT("Heli searchlights: a third light this frame is dropped (the exe "
                "writes past its two slots)."));
        }
        return;
    }
    sa::heli::SearchLight Entry;
    Entry.source = Light.source;
    Entry.target = Light.target;
    Entry.radius = 20.f;
    Entry.brightness = Light.intensity;
    // (u_native)this + 11: the host's stand-in for the pointer is the actor's unique id.
    Entry.uniqueId = static_cast<std::uint32_t>(GetUniqueID()) + 11u;
    Entry.clipIfColliding = 1;
    Entry.renderGroundLight = 1;
    sa::heli::AddSearchLight(Registry, Entry);
}

bool ASaVehicle::BoatProcessOpenDoor() const
{
    if (State.kind != sa::VehicleKind::Boat)
    {
        return false;
    }
    sa::boat::ProcessOpenDoor();
    return true;
}
