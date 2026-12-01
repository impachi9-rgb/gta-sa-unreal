#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

// A converted GLB file: the JSON chunk and the binary chunk.
struct FSaGlb
{
    TSharedPtr<FJsonObject> Json;
    TArray<uint8> Binary;
};

bool SaReadGlb(const FString& Path, FSaGlb& Out, FString& OutError);

// An accessor's components as stored (no normalisation, no sparse data), one row per element.
bool SaGlbAccessor(const FSaGlb& Glb, int32 Index, TArray<TArray<double>>& Out);

// A float or normalised-integer accessor (vertex colours, weights) as unit values: normalised
// integers divided by their maximum as glTF defines it, floats as stored.
bool SaGlbAccessorUnit(const FSaGlb& Glb, int32 Index, TArray<TArray<double>>& Out);

// The bytes of a buffer view.
bool SaGlbBufferView(const FSaGlb& Glb, int32 Index, TArray<uint8>& Out);

// extras.gtasa of a node, mesh, material or the like; null without one.
TSharedPtr<FJsonObject> SaGlbGtasa(const TSharedPtr<FJsonObject>& Object);

// A node's local transform as glTF stores it (matrix, or translation, rotation, scale) as a
// column-vector 4x4 in glTF axes.
FMatrix SaGlbNodeMatrix(const TSharedPtr<FJsonObject>& Node);
