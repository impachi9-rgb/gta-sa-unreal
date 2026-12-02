#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"

#include "Cutscene.h"
#include "EntityLighting.h"
#include "GameTimer.h"

#include <map>
#include <string>

class AActor;
class UMaterialInterface;
class UProceduralMeshComponent;
class UTexture2D;
class UWorld;

// A cutscene in the level: the ported CCutsceneMgr (SaGameCore Cutscene.h) with the player's own
// converted content (content/cutscene/<name>/<name>.cut and .dat, anims/<name>.glb,
// cutscene/models/*.glb, objects/default/csplay.glb with the clothes builder's body), each
// cutscene object a procedural mesh skinned on the CPU (S = inverse bind * G) and lit per vertex
// like the player. The interface the script engine needs is LoadCutscene/StartCutscene/
// HasLoaded/HasFinished/Clear (gta-reversed eScriptCommands.h: LOAD_CUTSCENE 0x02E4,
// START_CUTSCENE 0x02E7, GET_CUTSCENE_TIME 0x02E8, HAS_CUTSCENE_FINISHED 0x02E9,
// CLEAR_CUTSCENE 0x02EA, WAS_CUTSCENE_SKIPPED 0x056A, HAS_CUTSCENE_LOADED 0x06B9,
// APPEND_TO_NEXT_CUTSCENE 0x08F0). See docs/notes/cutscenes.ru.md.
class SAUNREAL_API FSaCutscene : public FGCObject
{
public:
    // ContentRoot: the converted content; Origin: the GTA point at the level's Unreal origin.
    FSaCutscene(UWorld* World, const FString& ContentRoot, const sa::Vector3& Origin);
    ~FSaCutscene() override;

    // CCutsceneMgr::AppendToNextCutscene (opcode 0x08F0).
    void AppendToNextCutscene(const FString& Object, const FString& Anim);
    // CCutsceneMgr::LoadCutsceneData: the files, the clips and the objects (every model is read
    // at once, as LoadAllRequestedModels does; the objects exist after the next Frame).
    bool LoadCutscene(const FString& Name, FString& Error);
    void StartCutscene() { Manager.StartCutscene(); }
    // TheCamera's fade, shared with the scripts' DO_FADE (sa::CutsceneManager::SetCameraFade).
    void SetCameraFade(sa::CameraFade* Fade) { Manager.SetCameraFade(Fade); }
    bool HasLoaded() const { return Manager.Status() == sa::CutsceneManager::LoadStatus::Loaded; }
    bool HasFinished() const { return Manager.HasCutsceneFinished(); }
    bool WasSkipped() const { return Manager.WasSkipped(); }
    int32 TimeInMilliseconds() const { return static_cast<int32>(Manager.GetCutsceneTimeInMilleseconds()); }
    bool IsRunning() const { return Manager.IsRunning(); }
    bool IsProcessing() const { return Manager.IsCutsceneProcessing(); }
    // From LoadCutsceneData until DeleteCutsceneData (CLEAR_CUTSCENE): loading, loaded or playing.
    bool IsLoadedOrPlaying() const
    {
        return Manager.Status() != sa::CutsceneManager::LoadStatus::NotLoaded || Manager.IsCutsceneProcessing();
    }
    // CCutsceneMgr::DeleteCutsceneData (CLEAR_CUTSCENE): objects removed, camera back.
    void Clear();

    // One simulation step (CGame::Process on the game clock: the fixed 30 Hz step of
    // docs/notes/fixed-step.ru.md, or the frame where the host has no fixed step). Skip:
    // IsCutsceneSkipButtonBeingPressed. Keeps the poses and camera of this and the last step.
    void Step(const sa::TimerState& Time, bool Skip, const sa::EntityLights& Lights);
    // Rendering between the last two steps: Alpha 0 is the previous step, 1 the last one.
    // Local bone poses are slerped/lerped, positions and the camera lerped; a step with a
    // camera cut (or the first one) is drawn without blending.
    void Draw(float Alpha);
    // Step + Draw(1), for a host without a fixed step.
    void Frame(const sa::TimerState& Time, bool Skip, const sa::EntityLights& Lights)
    {
        Step(Time, Skip, Lights);
        Draw(1.f);
    }
    // The drawn FlyBy camera once it has run (Unreal location, rotation, horizontal FOV).
    bool CameraView(FVector& Location, FRotator& Rotation, float& Fov) const;
    // The brief message's text, zero terminated, or empty.
    const std::vector<std::uint8_t>& Message() const { return Manager.Messages().Current(); }
    const sa::CutsceneManager& Core() const { return Manager; }
    // CCutsceneMgr's CAudioEngine calls (SaBootstrapCutsceneAudio.cpp binds them).
    void SetAudio(sa::CutsceneManager::Audio InAudio) { Manager.SetAudio(std::move(InAudio)); }
    // Diagnostics: object I's skinned vertex bounds (GTA metres relative to its position).
    FBox ObjectBounds(int32 I) const { return Instances.IsValidIndex(I) ? Instances[I].Bounds : FBox(ForceInit); }
    // CText::Get through the interface's tables (main, then mission).
    TFunction<const std::uint8_t*(const std::string&)> Text;

    void AddReferencedObjects(FReferenceCollector& Collector) override;
    FString GetReferencerName() const override { return TEXT("FSaCutscene"); }

private:
    struct FSection
    {
        TArray<int32> Vertices;
        TArray<int32> Triangles;
        int32 Texture{INDEX_NONE};
        FLinearColor Colour{FLinearColor::White}; // material colour (game bytes / 255)
    };
    // A clump: a skinned one's bones (joint order), or the frames of one without a skin
    // (vehicles, props: each atomic bound to its frame with weight 1 and an identity inverse
    // bind), and the geometry in GTA axes.
    struct FModel
    {
        std::vector<sa::AnimSkinBone> Bones;
        std::vector<sa::AnimFrameNode> Nodes;
        TArray<int32> Parents;          // per frame: the parent frame, -1 under the clump frame
        TArray<FTransform> InverseBind; // GTA axes, per frame
        TArray<FVector3f> Positions, Normals;
        TArray<FVector2D> Uvs;
        TArray<FIntVector4> Joints;
        TArray<FVector4f> Weights;
        TArray<FSection> Sections;
        TArray<TObjectPtr<UTexture2D>> Textures;
    };
    struct FInstance
    {
        TObjectPtr<AActor> Actor;
        TObjectPtr<UProceduralMeshComponent> Mesh;
        const FModel* Model{};
        FBox Bounds{ForceInit}; // the last skinned vertices, GTA metres around the object
        // The step snapshots: local key (rotation, translation) per frame, and the position.
        TArray<FQuat> PrevRotation, Rotation;
        TArray<FVector> PrevTranslation, Translation;
        FVector PrevPosition{}, Position{};
        bool Player{};
        // Draw's skinning (ADR 0164): the skin matrix per frame, and per section the vertices it
        // uploads, kept between frames (no allocation per drawn frame).
        TArray<FTransform> SkinMatrix;
        TArray<TArray<FVector>> SkinPositions, SkinNormals;
        TArray<TArray<FColor>> SkinColours;
    };
    struct FCameraPose
    {
        FVector Source{}, Front{1, 0, 0}, Up{0, 0, 1};
        float Fov{70.f};
    };

    bool LoadModel(const std::string& Name, FModel& Out, FString& Error);
    bool LoadPlayerModel(FModel& Out, FString& Error);
    void CreateInstances();
    // The drawn pose of an instance: its skin matrices and its actor's location (game thread).
    void Pose(FInstance& Instance, float Alpha);
    // One section's skinned and lit vertices into the instance's buffers; touches nothing else,
    // so the sections of all instances are skinned in parallel. Returns their bounds.
    FBox SkinSection(FInstance& Instance, int32 Section) const;
    FVector ToUnreal(const sa::Vector3& P) const;

    UWorld* World{};
    FString Root;
    sa::Vector3 Origin{};
    sa::CutsceneManager Manager;
    sa::CutsceneManager::Host Host;
    sa::CutsceneFile File;
    sa::CutscenePathSplines Splines;
    std::map<std::string, sa::AnimBlendHierarchy> Clips; // lower-case clip name
    std::map<std::string, FModel> Models;                // lower-case model name
    TArray<FInstance> Instances;
    FCameraPose PrevCamera, LastCamera, DrawnCamera;
    bool CameraValid{};
    bool Snap{true};
    sa::EntityLights StepLights;
    TObjectPtr<UMaterialInterface> Parent;
    bool VertexLighting{};
};
