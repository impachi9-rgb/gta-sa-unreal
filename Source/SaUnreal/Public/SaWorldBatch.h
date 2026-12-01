#pragma once

#include "GameFramework/Actor.h"

#include "SaWorldBatch.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;

UCLASS()
class SAUNREAL_API ASaWorldBatch : public AActor
{
    GENERATED_BODY()

public:
    ASaWorldBatch();

    UFUNCTION(BlueprintCallable, Category = "San Andreas")
    void Configure(UStaticMesh* Mesh, int32 ModelId, const FString& Metadata);

    UFUNCTION(BlueprintCallable, Category = "San Andreas")
    int32 AddPlacement(const FTransform& Transform, const FString& PlacementKey);

    UFUNCTION(BlueprintCallable, Category = "San Andreas")
    void FinalizeBatch();

    int32 GetLegacyModelId() const { return LegacyModelId; }
    const FString& GetResourceMetadata() const { return ResourceMetadata; }
    const TArray<FString>& GetPlacementKeys() const { return PlacementKeys; }
    UHierarchicalInstancedStaticMeshComponent* GetInstances() const { return Instances; }

private:
    UPROPERTY(VisibleAnywhere, Category = "San Andreas")
    TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Instances;

    UPROPERTY(VisibleAnywhere, Category = "San Andreas")
    int32 LegacyModelId{-1};

    UPROPERTY(VisibleAnywhere, Category = "San Andreas")
    FString ResourceMetadata;

    UPROPERTY(VisibleAnywhere, Category = "San Andreas")
    TArray<FString> PlacementKeys;
};

