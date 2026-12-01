#pragma once

#include "CoreMinimal.h"

#include "AnimClip.h"

// Reads named animations from a converted animation package (content/anims/*.glb):
// rotation and translation channels of each bone node, in the file's (glTF) space. An empty
// Names list reads every animation of the file.
bool SaLoadGltfAnimations(const FString& Path, const TArray<FString>& Names, TMap<FString, sa::AnimClip>& OutClips,
                          FString& OutError);

// The local rest transform of every named node of a converted model, converted to Unreal
// space (centimetres). The importer re-bases the root bone, so animation keys are applied
// relative to this rest pose rather than as absolute bone transforms.
bool SaLoadGltfRestPose(const FString& Path, TMap<FString, FTransform>& OutRest, TMap<int32, FString>& OutBoneNodes,
                        FString& OutError);

// One joint of a converted ped's skin: its node name, extras.gtasa.boneId, the inverse bind
// matrix as stored (16 floats, column-major, glTF axes) and the flag word of
// extras.gtasa.inverseBindWords.
struct FSaSkinJoint
{
    FString Name;
    int32 BoneId{-1};
    float InverseBind[16]{};
    uint32 InverseBindFlags{};
};
bool SaLoadGltfSkin(const FString& Path, TArray<FSaSkinJoint>& OutJoints, FString& OutError);

// glTF space (metres, Y up) to Unreal space (centimetres, Z up).
FVector SaGltfToUnreal(const FVector& Gltf);
FQuat SaGltfToUnreal(const FQuat& Gltf);
