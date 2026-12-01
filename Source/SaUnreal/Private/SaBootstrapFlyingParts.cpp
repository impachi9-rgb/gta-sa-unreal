// The parts that come off a car (docs/notes/car-damage.ru.md, bug 288): the CObject that
// CAutomobile::SpawnFlyingComponent (sa::SpawnFlyingComponent) made joins the world of the
// moving objects (CWorld::Add, with its temporary collision model CTempColModels), the objects'
// physics (CWorld::Process, sa::PedPhysicsWorld) moves it, the copies of its frame's meshes are
// drawn at its matrix between the steps, and CPopulation::ManageObject (0x615DC0) removes it.
#include "SaBootstrapGameMode.h"

#include "CarDamage.h"
#include "SaVehicle.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaFlyingParts, Log, All);

namespace {

// CPools::ms_pObjectPool's size: CPopulation::ManagePopulation takes a 32nd of it a frame.
constexpr int32 kObjectPoolSize = 350;

}

void ASaBootstrapGameMode::StepFlyingParts()
{
    // The objects the vehicles' damage code made this step (CWorld::Add at the end of
    // SpawnFlyingComponent): they move from the next CWorld::Process on. The test car may not be
    // in the peds' vehicle lists (no ped world entity yet), so it is taken as well.
    TArray<ASaVehicle*> Cars;
    for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : PedVehicleEntities)
    {
        if (ASaVehicle* Car = Pair.Value.Get())
        {
            Cars.AddUnique(Car);
        }
    }
    if (Vehicle)
    {
        Cars.AddUnique(Vehicle.Get());
    }
    for (ASaVehicle* Car : Cars)
    {
        if (Car->FlyingParts.IsEmpty())
        {
            continue;
        }
        if (!PedPhysicsWorld)
        {
            // No world of moving objects (a run without the ped): the parts cannot move.
            UE_LOG(LogSaFlyingParts, Warning, TEXT("Flying part: no objects' world (-SaPed); %d parts dropped."), Car->FlyingParts.Num());
            for (ASaVehicle::FFlyingPart& New : Car->FlyingParts)
            {
                for (const TWeakObjectPtr<UMeshComponent>& Mesh : New.Meshes)
                {
                    if (Mesh.IsValid())
                    {
                        Mesh->DestroyComponent();
                    }
                }
            }
            Car->FlyingParts.Reset();
            continue;
        }
        for (ASaVehicle::FFlyingPart& New : Car->FlyingParts)
        {
            AddFlyingPart(New, Car->PedWorldEntity);
        }
        Car->FlyingParts.Reset();
    }
    if (!PedPhysicsWorld)
    {
        return;
    }
    for (FFlyingPartState& Part : FlyingPartStates)
    {
        Part.Previous = Part.Current;
        Part.Current = PedPhysicsWorld->ObjectMatrix(Part.Entity);
    }
}

void ASaBootstrapGameMode::AddFlyingPart(ASaVehicle::FFlyingPart& New, int32 VehicleEntity)
{
    const int32 Model = New.Part.object.modelId;
    int32* ColModel = TempColModelIds.Find(Model);
    if (!ColModel)
    {
        ColModel = &TempColModelIds.Add(Model, Collision.AddModel(sa::TempColModel(Model)));
    }
    // The object pool slot: the first free one (CPool::New), which decides its ManagePopulation slice.
    TSet<int32> Taken;
    for (const FFlyingPartState& Part : FlyingPartStates)
    {
        Taken.Add(Part.Slot);
    }
    int32 Slot = 0;
    while (Taken.Contains(Slot) && Slot < kObjectPoolSize - 1)
    {
        ++Slot;
    }
    FFlyingPartState Part;
    Part.Entity = Collision.AddObject({*ColModel, New.Part.matrix, true});
    Part.Slot = Slot;
    Part.RemovalTime = New.Part.removalTime;
    Part.Model = Model;
    Part.BoundCentre = sa::TempColModel(Model).sphereCentre;
    Part.BoundRadius = sa::TempColModel(Model).sphereRadius;
    Part.Previous = Part.Current = New.Part.matrix;
    Part.Meshes = MoveTemp(New.Meshes);
    sa::PedPhysicsObject Object = New.Part.object;
    if (New.Part.ignoresVehicle)
    {
        Object.entityIgnoredCollision = VehicleEntity;
    }
    PedPhysicsWorld->SetObject(Part.Entity, Object);
    PedPhysicsWorld->AddToMovingList(Part.Entity);
    UE_LOG(LogSaFlyingParts, Display, TEXT("Flying part: model %d (node %d) at %.2f, %.2f, %.2f, speed %.3f, %.3f, %.3f, object %d, removal %u."),
        Model, New.Part.node, New.Part.matrix.position.x, New.Part.matrix.position.y, New.Part.matrix.position.z,
        Object.moveSpeed.x, Object.moveSpeed.y, Object.moveSpeed.z, Part.Entity, Part.RemovalTime);
    FlyingPartStates.Add(MoveTemp(Part));
}

void ASaBootstrapGameMode::ManageFlyingParts(const sa::Vector3& Centre, uint32 FrameCounter)
{
    // CPopulation::ManagePopulation (0x616190): this frame's 32nd of the object pool, each
    // through ManageObject's OBJECT_TEMPORARY branch.
    if (!PedPhysicsWorld || FlyingPartStates.IsEmpty() || !Rate.Tick())
    {
        return;
    }
    const uint32 Batch = FrameCounter % 32u;
    const int32 Start = static_cast<int32>((kObjectPoolSize * Batch) / 32u);
    const int32 End = static_cast<int32>((kObjectPoolSize * (Batch + 1u)) / 32u);
    const uint32 Now = Timer.State().timeInMilliseconds;
    for (int32 I = FlyingPartStates.Num() - 1; I >= 0; --I)
    {
        FFlyingPartState& Part = FlyingPartStates[I];
        if (Part.Slot < Start || Part.Slot >= End)
        {
            continue;
        }
        const sa::Matrix& M = PedPhysicsWorld->ObjectMatrix(Part.Entity);
        // CEntity::GetIsOnScreen: the bounding sphere in the camera's view.
        const sa::Vector3 C = sa::Multiply3x3(M, Part.BoundCentre);
        const bool bOnScreen = VehicleFxSphereVisible({M.position.x + C.x, M.position.y + C.y, M.position.z + C.z}, Part.BoundRadius);
        if (!sa::TemporaryObjectExpired(M.position, Centre, bOnScreen, Part.RemovalTime, Now))
        {
            continue;
        }
        // CWorld::Remove and the CObject's destructor (--nNoTempObjects).
        PedPhysicsWorld->RemoveFromMovingList(Part.Entity);
        Collision.RemoveEntity(Part.Entity);
        for (const TWeakObjectPtr<UMeshComponent>& Mesh : Part.Meshes)
        {
            if (Mesh.IsValid())
            {
                Mesh->DestroyComponent();
            }
        }
        uint16& Count = SaFlyingTempObjects();
        Count = Count > 0 ? static_cast<uint16>(Count - 1) : 0;
        UE_LOG(LogSaFlyingParts, Display, TEXT("Flying part: model %d (object %d) removed at %.2f, %.2f, %.2f."), Part.Model,
            Part.Entity, M.position.x, M.position.y, M.position.z);
        FlyingPartStates.RemoveAt(I);
    }
}

void ASaBootstrapGameMode::DrawFlyingParts(float Alpha)
{
    for (const FFlyingPartState& Part : FlyingPartStates)
    {
        // GTA to Unreal mirrors y: each axis is mirrored and the y axis also flips sign.
        auto ToUnreal = [this](const sa::Matrix& M) {
            const FVector XAxis(M.right.x, -M.right.y, M.right.z);
            const FVector YAxis(-M.forward.x, M.forward.y, -M.forward.z);
            const FVector ZAxis(M.up.x, -M.up.y, M.up.z);
            const FVector Location((M.position.x - GtaOrigin.x) * 100.0, -(M.position.y - GtaOrigin.y) * 100.0,
                (M.position.z - GtaOrigin.z) * 100.0);
            return FTransform(FMatrix(XAxis, YAxis, ZAxis, Location));
        };
        const FTransform A = ToUnreal(Part.Previous), B = ToUnreal(Part.Current);
        const FTransform Drawn(FQuat::Slerp(A.GetRotation(), B.GetRotation(), Alpha).GetNormalized(),
            FMath::Lerp(A.GetTranslation(), B.GetTranslation(), static_cast<double>(Alpha)), B.GetScale3D());
        for (const TWeakObjectPtr<UMeshComponent>& Mesh : Part.Meshes)
        {
            if (Mesh.IsValid())
            {
                Mesh->SetWorldTransform(Drawn);
            }
        }
    }
}
