#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "Fx.h"

#include <array>
#include <vector>

class AActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class USaImmediateMeshComponent;
class UTexture2D;
class UWorld;

DECLARE_LOG_CATEGORY_EXTERN(LogSaFx, Log, All);

// The particle effects in the game (docs/notes/fx.ru.md): the core's FxManager_c (Fx.h) loaded
// from the user's data/effects.fxp, run on the simulation step after the explosions and fires,
// and drawn as camera-facing quads with the textures of textures/effects read at run time.
class FSaFxHost
{
public:
    FSaFxHost();
    ~FSaFxHost();

    // effects.fxp of the converted content; false (and a log line) without it.
    bool Load(const FString& ContentRoot);
    bool IsLoaded() const { return bLoaded; }

    // FxManager_c::CreateFxSystem(name, point, parent, ignoreBounds): -1 when the executable
    // would not create one (no such system, or its bounding sphere outside the view).
    sa::fx::Handle Create(const char* Name, const sa::Vector3& Point, const sa::AnimRwMatrix* Parent, bool bIgnoreBounds);
    sa::fx::Manager& Manager() { return Fx; }
    sa::fx::FxWorld& World();

    // The camera the visibility tests of this step use (the drawn camera of the last frame).
    void SetCamera(const sa::Vector3& Position, const sa::Vector3& Forward, const sa::Vector3& Up, float FovDegrees,
                   float Aspect);
    // Fx_c::Update from CGame::Process: the step in the game's frames (CTimer::ms_fTimeStep).
    void Step(float TimeStep, const sa::fx::Weather& Weather);
    // FxManager_c::Render: the particles between the last two steps at Alpha.
    void Draw(UWorld* World, UObject* Outer, const sa::Vector3& GtaOrigin, float DNBalance, float Alpha);

    uint32 SystemsCreated() const { return Fx.created; }
    // The alpha-blended particle material with a PNG of the content (a shadow's texture).
    UMaterialInterface* AlphaMaterialForFile(const FString& Path, UObject* Outer);
    // The particle material (alpha or additive) of a texture, cached for the session.
    UMaterialInterface* Material(UTexture2D* Texture, bool bAdditive, UObject* Outer);

private:
    // What a screen-space trail reads (FX_INFO_TRAIL_DATA mode 2): the last step's
    // CTimer::ms_fTimeStep and the camera's move over that step, standing in for
    // CCamera::m_mCameraMatrixOld (the camera of the frame before, one step of the executable).
    float LastTimeStep = 1.0f;
    sa::Vector3 StepCamera{}, StepCameraBefore{};
    bool bHasStepCamera = false;

    struct FWorld;
    struct FSection
    {
        TArray<FVector> Positions;
        TArray<int32> Triangles;
        TArray<FVector2D> Uvs, Night0, Night1;
        TArray<FLinearColor> Colours;
    };
    UTexture2D* Texture(const std::string& Name);

    sa::fx::Project Project;
    sa::fx::Manager Fx;
    TUniquePtr<FWorld> WorldImpl;
    bool bLoaded{};
    FString TextureFolder;
    TMap<FString, FString> TextureFiles;                    // lower-case name -> file
    TMap<FString, TStrongObjectPtr<UTexture2D>> Textures;   // by name as the blueprint has it
    TSet<FString> MissingTextures;
    TMap<TPair<UTexture2D*, bool>, TStrongObjectPtr<UMaterialInstanceDynamic>> Materials;
    TStrongObjectPtr<UMaterialInterface> AlphaParent, AdditiveParent;
    bool bParentsTried{};
    bool bWorldMaterials{};
    std::array<sa::fx::Particle, sa::fx::Manager::kParticles> Previous{};
    bool bHasPrevious{};
    TWeakObjectPtr<AActor> SpriteActor;
    TWeakObjectPtr<USaImmediateMeshComponent> Mesh;
    std::vector<sa::fx::Sprite> Sprites;
};
