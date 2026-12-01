#include "SaWorldBatch.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"

ASaWorldBatch::ASaWorldBatch()
{
    PrimaryActorTick.bCanEverTick = false;
    Instances = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(TEXT("Instances"));
    RootComponent = Instances;
    Instances->SetMobility(EComponentMobility::Static);
    Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Instances->SetCanEverAffectNavigation(false);
    Instances->bAutoRebuildTreeOnInstanceChanges = false;
}

void ASaWorldBatch::Configure(UStaticMesh* Mesh, int32 ModelId, const FString& Metadata)
{
    Instances->SetStaticMesh(Mesh);
    LegacyModelId = ModelId;
    ResourceMetadata = Metadata;
}

int32 ASaWorldBatch::AddPlacement(const FTransform& Transform, const FString& PlacementKey)
{
    const int32 Index = Instances->AddInstance(Transform, true);
    if (Index != INDEX_NONE)
    {
        PlacementKeys.Add(PlacementKey);
    }
    return Index;
}

void ASaWorldBatch::FinalizeBatch()
{
    Instances->BuildTreeIfOutdated(false, true);
}

