#include "SaVehicle.h"
#include "SaScenarioSequence.h"

#include "BmxPedals.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// The bicycle's chainset and pedals (docs/notes/bmx-pedals.ru.md).
DEFINE_LOG_CATEGORY_STATIC(LogSaBmxPedals, Log, All);

namespace
{
// The node's modelling matrix in its parent's space, as the RwFrame holds it.
sa::Matrix FrameLocalRest(const FSaVehicleFrame& Frame)
{
    return sa::Multiply(sa::Invert(Frame.ParentRest), Frame.Rest);
}
}

sa::Matrix ASaVehicle::BmxPedalFrameMatrix(const FSaVehicleFrame& Frame, const sa::BikeFields& Angles) const
{
    // sa::BmxPedalFrameMatrices replaces each frame's rotation, keeping its position; a pedal
    // hangs from the chainset, so it is drawn through the turned chainset.
    const FSaVehicleFrame* Chainset = &Frame;
    if (Frame.Kind == ESaVehicleFrameKind::Pedal)
    {
        if (!VehicleModel->Frames.IsValidIndex(Frame.Parent) ||
            VehicleModel->Frames[Frame.Parent].Kind != ESaVehicleFrameKind::Chainset)
        {
            static TSaPerRun<bool> bWarned;
            if (!bWarned)
            {
                bWarned = true;
                UE_LOG(LogSaBmxPedals, Warning, TEXT("%s: pedal %s does not hang from the chainset; it is drawn at rest."),
                    *VehicleModel->Name, *Frame.Name);
            }
            return Frame.Rest;
        }
        Chainset = &VehicleModel->Frames[Frame.Parent];
    }
    sa::BmxPedalFrames Rest;
    Rest.chainset = FrameLocalRest(*Chainset);
    if (Frame.Kind == ESaVehicleFrameKind::Pedal)
    {
        (Frame.Side == TEXT("right") ? Rest.pedalRight : Rest.pedalLeft) = FrameLocalRest(Frame);
    }
    const sa::BmxPedalFrames Turned = sa::BmxPedalFrameMatrices(Angles, Rest);
    const sa::Matrix ChainsetModel = sa::Multiply(Chainset->ParentRest, Turned.chainset);
    if (Frame.Kind == ESaVehicleFrameKind::Chainset)
    {
        return ChainsetModel;
    }
    return sa::Multiply(ChainsetModel, Frame.Side == TEXT("right") ? Turned.pedalRight : Turned.pedalLeft);
}

void ASaVehicle::LogBmxPedals() const
{
    const bool bLog = SaRunParam(TEXT("SaBmxPedalsLog"));
    if (!bLog || State.kind != sa::VehicleKind::Bmx)
    {
        return;
    }
    const FSaVehicleFrame* Chainset = nullptr;
    int32 Pedals = 0;
    for (const FSaVehicleFrame& Frame : VehicleModel->Frames)
    {
        Chainset = Frame.Kind == ESaVehicleFrameKind::Chainset ? &Frame : Chainset;
        Pedals += Frame.Kind == ESaVehicleFrameKind::Pedal;
    }
    if (!Chainset)
    {
        static TSaPerRun<bool> bWarned;
        if (!bWarned)
        {
            bWarned = true;
            UE_LOG(LogSaBmxPedals, Warning, TEXT("%s has no chainset frame; nothing turns."), *VehicleModel->Name);
        }
        return;
    }
    // The chainset's forward axis in model space: (x, cos crank, sin crank) for an upright rest frame.
    const sa::Matrix Drawn = BmxPedalFrameMatrix(*Chainset, State.bike);
    UE_LOG(LogSaBmxPedals, Display, TEXT("BMX pedals %s: crank %.6f, pedal +0x824 %.6f, +0x828 %.6f, pedals %d, chainset forward (%.4f %.4f %.4f), speed %.4f"),
        *VehicleModel->Name, State.bike.crankAngle, State.bike.pedalAngleLeft, State.bike.pedalAngleRight, Pedals,
        Drawn.forward.x, Drawn.forward.y, Drawn.forward.z,
        FMath::Sqrt(State.moveSpeed.x * State.moveSpeed.x + State.moveSpeed.y * State.moveSpeed.y));
}
