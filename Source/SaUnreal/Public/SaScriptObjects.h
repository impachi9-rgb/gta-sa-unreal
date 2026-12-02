#pragma once

#include "CoreMinimal.h"
#include "Collision.h"
#include "SaWeaponContent.h"
#include "ScriptObjects.h"

class AActor;
class UProceduralMeshComponent;

// The objects the scripts make with CREATE_OBJECT (SaBootstrapScriptObjects.cpp,
// docs/notes/script-objects.ru.md): the changing-room door of the clothes shops and wardrobes,
// the tattoo chair, the missions' props. Each is drawn from content/objects/<ide>/<name>.glb at
// its matrix; a model of an IDE "anim" row has its frames turned by PLAY_OBJECT_ANIM.
struct FSaScriptObjectState
{
    struct FFrame
    {
        FString Name;
        int32 Parent{INDEX_NONE};         // index in Frames, INDEX_NONE for the clump frame
        FTransform Rest;                  // the frame's modelling matrix in its parent (GTA axes)
        bool bTouched{};                  // a clip has written its matrix (RW keeps it afterwards)
        FQuat Rotation{FQuat::Identity}, PrevRotation{FQuat::Identity};
        FVector Translation{FVector::ZeroVector}, PrevTranslation{FVector::ZeroVector};
    };
    struct FSection
    {
        int32 Part{};
        int32 Frame{INDEX_NONE};          // the part's frame, INDEX_NONE for the clump frame
        TArray<FVector> Local;            // the part's vertices in its frame (GTA axes, metres)
        TArray<FVector> LocalNormals;
        bool bLit{};                      // M_GtaPedVertex: lit per vertex every drawn frame
        // What the mesh section holds (Unreal axes, relative to the actor): the pose is rebuilt
        // only when it changes; a lit section is uploaded again only when its colours change.
        TArray<FVector> Positions;
        TArray<FVector> Normals;
        TArray<FColor> Colours;
    };
    struct FObject
    {
        int32 Model{-1};
        sa::Matrix Matrix;                // CPlaceable's matrix
        std::uint8_t Area{sa::kScriptObjectAreaCode};
        bool bVisible{true};              // CEntity::bIsVisible
        sa::ScriptObjectClump Clump;
        TArray<FFrame> Frames;
        TArray<FSection> Sections;
        TWeakObjectPtr<AActor> Actor;
        TWeakObjectPtr<UProceduralMeshComponent> Mesh;
        bool bPoseChanged{true};          // the vertices are rebuilt on the next drawn frame
    };
    TMap<int32, FObject> Objects;         // by script handle
    TMap<int32, FSaWeaponModel> Models;   // the loaded glbs by model id
    TMap<int32, TArray<FFrame>> ModelFrames;
    int32 NextSlot{};
    TSet<FString> Logged;
};
