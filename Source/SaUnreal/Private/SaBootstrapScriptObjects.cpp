// Script objects (docs/notes/script-objects.ru.md): CREATE_OBJECT (0x0107, case 0x46976F) and
// CREATE_OBJECT_NO_OFFSET (0x029B, case 0x47F4F1) make a CObject of the model at the point; the
// clothes shops' and wardrobes' changing-room door CJ_BINCO_DOOR and the tattoo chair are such
// objects, opened and closed by PLAY_OBJECT_ANIM (bug 326: without them CJ pushed a door that
// was not there). The placement and the clips are the core's (ScriptObjects.h); here the glb is
// read, the clump's frames are built and the object is drawn at its matrix in its area.
#include "SaBootstrapGameMode.h"

#include "AnimBlendHierarchy.h"
#include "EntityLighting.h"
#include "PedPhysics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "SaGlb.h"
#include "SaProfile.h"
#include "SaRenderOnly.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "Engine/World.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptObjects, Log, All);

namespace
{

// The entity id CPointLights sees for script object slot i (no point light belongs to one).
constexpr std::int32_t kScriptObjectEntityBase = -3000;
constexpr int32 kFirstSlot = 350; // the map objects' CObjectPool has 350 slots (DummyObjects.h)

// GTA (x, y, z) = glTF (x, -z, y).
FVector GtaFromGltf(const FVector& V) { return FVector(V.X, -V.Z, V.Y); }

// A glTF node's local matrix (glTF axes) as a transform in GTA axes.
FTransform GtaNodeTransform(const TSharedPtr<FJsonObject>& Node)
{
    const FMatrix M = SaGlbNodeMatrix(Node);
    const FVector Origin = GtaFromGltf(M.TransformPosition(FVector::ZeroVector));
    // Gta() is (x, -z, y), a rotation; its inverse takes a GTA axis back to glTF.
    const auto Axis = [&M](const FVector& GtaAxis)
    { return GtaFromGltf(M.TransformVector(FVector(GtaAxis.X, GtaAxis.Z, -GtaAxis.Y))); };
    const FVector X = Axis(FVector::XAxisVector), Y = Axis(FVector::YAxisVector), Z = Axis(FVector::ZAxisVector);
    FMatrix Out = FMatrix::Identity;
    Out.SetAxes(&X, &Y, &Z, &Origin);
    return FTransform(Out);
}

// The frames below the clump frame (the scene root's first child, the DFF's root frame), depth
// first as RwFrameForAllChildren walks them: RpAnimBlendClumpInitNonSkinned's frames.
bool ReadClumpFrames(const FString& Path, TArray<FSaScriptObjectState::FFrame>& Out, FString& Error)
{
    FSaGlb Glb;
    if (!SaReadGlb(Path, Glb, Error))
    {
        return false;
    }
    const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Scenes = nullptr;
    if (!Glb.Json->TryGetArrayField(TEXT("nodes"), Nodes) || !Glb.Json->TryGetArrayField(TEXT("scenes"), Scenes) ||
        Scenes->IsEmpty())
    {
        Error = TEXT("no nodes");
        return false;
    }
    const auto ChildrenOf = [&](int32 N)
    {
        TArray<int32> Result;
        const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
        if (Nodes->IsValidIndex(N) && (*Nodes)[N]->AsObject()->TryGetArrayField(TEXT("children"), Children))
        {
            for (const TSharedPtr<FJsonValue>& Child : *Children)
            {
                Result.Add(static_cast<int32>(Child->AsNumber()));
            }
        }
        return Result;
    };
    const int32 Root = static_cast<int32>((*Scenes)[0]->AsObject()->GetArrayField(TEXT("nodes"))[0]->AsNumber());
    const TArray<int32> RootChildren = ChildrenOf(Root);
    if (RootChildren.IsEmpty())
    {
        return true; // an atomic model: no frames below the clump frame
    }
    TFunction<void(int32, int32)> Walk = [&](int32 N, int32 Parent)
    {
        const TSharedPtr<FJsonObject> Node = (*Nodes)[N]->AsObject();
        FSaScriptObjectState::FFrame Frame;
        Frame.Name = Node->GetStringField(TEXT("name"));
        Frame.Parent = Parent;
        Frame.Rest = GtaNodeTransform(Node);
        const int32 Index = Out.Add(Frame);
        for (const int32 Child : ChildrenOf(N))
        {
            Walk(Child, Index);
        }
    };
    for (const int32 Child : ChildrenOf(RootChildren[0]))
    {
        Walk(Child, INDEX_NONE);
    }
    return true;
}

UTexture2D* MakeObjectTexture(const FSaWeaponImage& Image, UObject* Outer)
{
    if (Image.Width <= 0 || Image.Height <= 0 || Image.Bgra.Num() != Image.Width * Image.Height * 4)
    {
        return nullptr;
    }
    UTexture2D* Texture = UTexture2D::CreateTransient(Image.Width, Image.Height, PF_B8G8R8A8);
    if (!Texture)
    {
        return nullptr;
    }
    Texture->SRGB = true;
    void* Pixels = Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
    FMemory::Memcpy(Pixels, Image.Bgra.GetData(), Image.Bgra.Num());
    Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
    Texture->UpdateResource();
    return Texture;
}

// The frame's matrix in the clump frame: its local one (the clip's once a clip wrote it, else the
// modelling matrix) times its parents'.
FTransform FrameToClump(const TArray<FSaScriptObjectState::FFrame>& Frames, int32 Index, float Alpha)
{
    FTransform Result = FTransform::Identity;
    for (int32 F = Index; F != INDEX_NONE; F = Frames[F].Parent)
    {
        const FSaScriptObjectState::FFrame& Frame = Frames[F];
        const FTransform Local = Frame.bTouched
            ? FTransform(FQuat::Slerp(Frame.PrevRotation, Frame.Rotation, Alpha),
                  FMath::Lerp(Frame.PrevTranslation, Frame.Translation, static_cast<double>(Alpha)))
            : Frame.Rest;
        Result = Result * Local;
    }
    return Result;
}

}

void ASaBootstrapGameMode::ScriptObjectNotPorted(const FString& What)
{
    if (!ScriptObjectState)
    {
        ScriptObjectState = MakeUnique<FSaScriptObjectState>();
    }
    if (!ScriptObjectState->Logged.Contains(What))
    {
        ScriptObjectState->Logged.Add(What);
        UE_LOG(LogSaScriptObjects, Display, TEXT("Script objects: not ported: %s (docs/notes/script-objects.ru.md)."), *What);
    }
}

std::int32_t ASaBootstrapGameMode::ScriptObjectCreate(int32 Model, const sa::Vector3& At, bool bNoOffset)
{
    if (!ScriptObjectState)
    {
        ScriptObjectState = MakeUnique<FSaScriptObjectState>();
    }
    FSaScriptObjectState& State = *ScriptObjectState;
    // The model's glb: objects/<ide>/<name>.glb (the pickups' table of every IDE model).
    if (!State.Models.Contains(Model))
    {
        FSaWeaponModel Loaded;
        TArray<FSaScriptObjectState::FFrame> Frames;
        FString Error;
        const FString* Path = PickupState ? PickupState->ModelPaths.Find(Model) : nullptr;
        if (!Path || !SaLoadWeaponModel(*Path, Loaded, Error) || !ReadClumpFrames(*Path, Frames, Error))
        {
            UE_LOG(LogSaScriptObjects, Warning, TEXT("Script objects: model %d is not drawn: %s"), Model,
                Path ? *Error : TEXT("no glb"));
            Loaded = FSaWeaponModel();
            Frames.Reset();
        }
        State.Models.Add(Model, MoveTemp(Loaded));
        State.ModelFrames.Add(Model, MoveTemp(Frames));
    }
    const FSaWeaponModel& Loaded = State.Models[Model];
    // CObject::Create, then the z: the ground for -100 or less, plus the distance from the centre
    // of mass to the base for CREATE_OBJECT (0x469806).
    const float Z = sa::ScriptObjectZ(At.x, At.y, At.z, bNoOffset, Loaded.bHasColBounds ? Loaded.ColMin.Z : 0.f,
        [this](float X, float Y) { return Collision.FindGroundZForCoord(X, Y); });
    if (!Loaded.bHasColBounds && !bNoOffset)
    {
        ScriptObjectNotPorted(FString::Printf(TEXT("CREATE_OBJECT of model %d without collision bounds in its glb: no base offset"),
            Model));
    }
    const int32 Slot = State.NextSlot++;
    const std::int32_t Handle = ((kFirstSlot + Slot) << 8) | 1;
    FSaScriptObjectState::FObject& Object = State.Objects.Add(Handle);
    Object.Model = Model;
    // CPlaceable::SetPosn, SetOrientation(0, 0, 0).
    Object.Matrix = sa::Matrix{};
    Object.Matrix.position = {At.x, At.y, Z};
    Object.Frames = State.ModelFrames[Model];
    for (const FSaScriptObjectState::FFrame& Frame : Object.Frames)
    {
        sa::AnimFrameNode Node;
        Node.name = sa::BindingName(TCHAR_TO_UTF8(*Frame.Name));
        Node.parent = Frame.Parent;
        const FVector T = Frame.Rest.GetLocation();
        Node.position = {static_cast<float>(T.X), static_cast<float>(T.Y), static_cast<float>(T.Z)};
        Object.Clump.nodes.push_back(Node);
    }
    // The parts in their frames: the glb loader gives them in the clump frame.
    for (int32 PartIndex = 0; PartIndex < Loaded.Parts.Num(); ++PartIndex)
    {
        const FSaWeaponPart& Part = Loaded.Parts[PartIndex];
        if (Part.GunFlash)
        {
            continue;
        }
        FSaScriptObjectState::FSection Section;
        Section.Part = PartIndex;
        Section.Frame = Object.Frames.IndexOfByPredicate([&Part](const FSaScriptObjectState::FFrame& F)
            { return F.Name == Part.Node; });
        // The loader's node-to-clump matrix (the modelling matrices of the frames above it).
        const FTransform& NodeToClump = Part.NodeToClump;
        for (int32 V = 0; V < Part.Positions.Num(); ++V)
        {
            Section.Local.Add(NodeToClump.InverseTransformPosition(FVector(Part.Positions[V])));
            const FVector3f N = Part.Normals.IsValidIndex(V) ? Part.Normals[V] : FVector3f::UpVector;
            Section.LocalNormals.Add(NodeToClump.InverseTransformVectorNoScale(FVector(N)));
        }
        Object.Sections.Add(MoveTemp(Section));
    }
    UE_LOG(LogSaScriptObjects, Display,
        TEXT("Script objects: %s %d (model %d, %s, %d frames, %d parts) at %.2f %.2f %.2f, area %d."),
        bNoOffset ? TEXT("CREATE_OBJECT_NO_OFFSET") : TEXT("CREATE_OBJECT"), Handle, Model, *Loaded.Name, Object.Frames.Num(),
        Object.Sections.Num(), At.x, At.y, Z, static_cast<int32>(Object.Area));
    // CWorld::Add puts it in the sector lists, where it collides; the host's collision world
    // has no script objects.
    ScriptObjectNotPorted(TEXT("the collision of script objects (they are drawn only)"));
    return Handle;
}

bool ASaBootstrapGameMode::ScriptObjectExists(std::int32_t Handle) const
{
    return ScriptObjectState && ScriptObjectState->Objects.Contains(Handle);
}

void ASaBootstrapGameMode::ScriptObjectDelete(std::int32_t Handle)
{
    if (!ScriptObjectState)
    {
        return;
    }
    if (FSaScriptObjectState::FObject* Object = ScriptObjectState->Objects.Find(Handle))
    {
        if (AActor* Actor = Object->Actor.Get())
        {
            Actor->Destroy();
        }
        ScriptObjectState->Objects.Remove(Handle);
        UE_LOG(LogSaScriptObjects, Display, TEXT("Script objects: DELETE_OBJECT %d."), Handle);
    }
}

void ASaBootstrapGameMode::ClearScriptObjects()
{
    if (!ScriptObjectState)
    {
        return;
    }
    for (TPair<int32, FSaScriptObjectState::FObject>& Pair : ScriptObjectState->Objects)
    {
        if (AActor* Actor = Pair.Value.Actor.Get())
        {
            Actor->Destroy();
        }
    }
    ScriptObjectState->Objects.Reset();
}

const sa::Matrix* ASaBootstrapGameMode::ScriptObjectMatrix(std::int32_t Handle) const
{
    const FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr;
    return Object ? &Object->Matrix : nullptr;
}

int32 ASaBootstrapGameMode::ScriptObjectModel(std::int32_t Handle) const
{
    const FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr;
    return Object ? Object->Model : -1;
}

void ASaBootstrapGameMode::ScriptObjectSetPosition(std::int32_t Handle, const sa::Vector3& At)
{
    if (FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr)
    {
        Object->Matrix.position = At;
        Object->bPoseChanged = true;
    }
}

void ASaBootstrapGameMode::ScriptObjectSetHeading(std::int32_t Handle, float Degrees)
{
    if (FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr)
    {
        // 0x47CD4B: CPlaceable::SetHeading -> CMatrix::SetRotateZOnly, the position kept.
        sa::SetRotateZOnly(Object->Matrix, sa::ScriptObjectHeadingRadians(Degrees));
        Object->bPoseChanged = true;
    }
}

void ASaBootstrapGameMode::ScriptObjectSetArea(std::int32_t Handle, int32 Area)
{
    if (FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr)
    {
        Object->Area = static_cast<std::uint8_t>(Area); // SET_OBJECT_AREA_VISIBLE: m_nAreaCode
    }
}

void ASaBootstrapGameMode::ScriptObjectSetVisible(std::int32_t Handle, bool bVisible)
{
    if (FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr)
    {
        Object->bVisible = bVisible;
    }
}

bool ASaBootstrapGameMode::ScriptObjectPlayAnim(std::int32_t Handle, const std::string& Anim, const std::string& Block,
    float Delta, bool bLoop, bool bPlayOnce)
{
    FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr;
    // 0x46EA84: an object without an RwObject answers false; an atomic one would crash the exe
    // in RpAnimBlendClumpIsInitialized, the port answers false and logs it.
    if (!Object || Object->Frames.IsEmpty())
    {
        if (Object)
        {
            ScriptObjectNotPorted(FString::Printf(TEXT("PLAY_OBJECT_ANIM on model %d, which has no frames"), Object->Model));
        }
        return false;
    }
    // CAnimManager::GetAnimationBlock(block) and GetAnimation(name, block) (0x4D3940, 0x4D42F0):
    // the scripts have REQUEST_ANIMATION'd the block.
    const sa::AnimBlock* Found = PedAnims.GetAnimationBlock(Block);
    const sa::AnimBlendHierarchy* Clip = Found ? PedAnims.GetAnimation(Anim, *Found) : nullptr;
    if (!Clip)
    {
        ScriptObjectNotPorted(FString::Printf(TEXT("PLAY_OBJECT_ANIM %hs of %hs: the block or the clip is not loaded"),
            Anim.c_str(), Block.c_str()));
        return true;
    }
    sa::PlayObjectAnim(PedAnims, Object->Clump, *Clip, Delta, bLoop, bPlayOnce);
    UE_LOG(LogSaScriptObjects, Display, TEXT("Script objects: object %d plays %hs of %hs (delta %.1f, loop %d, once %d)."),
        Handle, Anim.c_str(), Block.c_str(), Delta, bLoop ? 1 : 0, bPlayOnce ? 1 : 0);
    return true;
}

bool ASaBootstrapGameMode::ScriptObjectIsPlayingAnim(std::int32_t Handle, const std::string& Anim) const
{
    const FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr;
    return Object && sa::IsObjectPlayingAnim(Object->Clump, Anim);
}

float ASaBootstrapGameMode::ScriptObjectAnimTime(std::int32_t Handle, const std::string& Anim) const
{
    const FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr;
    return Object ? sa::ObjectAnimCurrentTime(Object->Clump, Anim) : 0.f;
}

void ASaBootstrapGameMode::StepScriptObjects()
{
    if (!ScriptObjectState)
    {
        return;
    }
    const float TimeStep = Timer.State().timeStep;
    for (TPair<int32, FSaScriptObjectState::FObject>& Pair : ScriptObjectState->Objects)
    {
        FSaScriptObjectState::FObject& Object = Pair.Value;
        if (!Object.Clump.initialised)
        {
            continue;
        }
        // CWorld::Process -> CEntity::UpdateAnim (0x535F00). The on-screen test (CEntity::
        // IsVisible, 0x534540) is not made: the frames are updated as on screen.
        sa::UpdateObjectAnim(Object.Clump, TimeStep, true);
        for (int32 F = 0; F < Object.Frames.Num() && F < static_cast<int32>(Object.Clump.clump.frames.size()); ++F)
        {
            FSaScriptObjectState::FFrame& Frame = Object.Frames[F];
            const sa::AnimBlendFrame& Key = Object.Clump.clump.frames[static_cast<std::size_t>(F)];
            bool bBound = false;
            for (const sa::AnimBlendAssociation& Association : Object.Clump.clump.associations)
            {
                bBound |= F < static_cast<int32>(Association.nodes.size()) && Association.nodes[F].sequence != nullptr;
            }
            const FQuat Rotation(Key.rotation.x, Key.rotation.y, Key.rotation.z, Key.rotation.w);
            const FVector Translation(Key.translation.x, Key.translation.y, Key.translation.z);
            if (bBound && !Frame.bTouched)
            {
                Frame.bTouched = true;
                Frame.PrevRotation = Rotation;
                Frame.PrevTranslation = Translation;
            }
            else
            {
                Frame.PrevRotation = Frame.Rotation;
                Frame.PrevTranslation = Frame.Translation;
            }
            if (Frame.bTouched)
            {
                Frame.Rotation = Rotation;
                Frame.Translation = Translation;
                Object.bPoseChanged = true;
            }
        }
    }
}

void ASaBootstrapGameMode::DrawScriptObjects(float Alpha)
{
    if (!ScriptObjectState || !GetWorld())
    {
        return;
    }
    FSaScriptObjectState& State = *ScriptObjectState;
    const float A = FMath::Clamp(Alpha, 0.f, 1.f);
    const bool bVertexLight = PedVertexLighting && TimeCycleLoaded;
    const sa::FrameLights FrameLight = bVertexLight
        ? sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), GameWeather.State().lightningFlash)
        : sa::FrameLights{};
    UMaterialInterface* Parent = nullptr;
    for (TPair<int32, FSaScriptObjectState::FObject>& Pair : State.Objects)
    {
        FSaScriptObjectState::FObject& Object = Pair.Value;
        const FSaWeaponModel* Model = State.Models.Find(Object.Model);
        // CRenderer::SetupEntityVisibility (0x554476): its area or 13; CEntity::bIsVisible.
        const bool bDrawn = Model && !Model->Parts.IsEmpty() && Object.bVisible && sa::EntityAreaVisible(Object.Area, CurrArea);
        UProceduralMeshComponent* Mesh = Object.Mesh.Get();
        if (!Object.Actor.IsValid() && bDrawn)
        {
            AActor* Actor = GetWorld()->SpawnActor<AActor>();
            Mesh = NewObject<UProceduralMeshComponent>(Actor);
            Actor->SetRootComponent(Mesh);
            SaRenderOnly(*Mesh);
            Mesh->RegisterComponent();
            if (!Parent)
            {
                Parent = LoadObject<UMaterialInterface>(nullptr, bVertexLight
                    ? TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex.M_GtaPedVertex") : TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed"));
            }
            for (int32 S = 0; S < Object.Sections.Num(); ++S)
            {
                FSaScriptObjectState::FSection& Section = Object.Sections[S];
                const FSaWeaponPart& Part = Model->Parts[Section.Part];
                TArray<FVector> Positions;
                Positions.Init(FVector::ZeroVector, Section.Local.Num());
                TArray<FVector2D> Uvs;
                for (int32 V = 0; V < Section.Local.Num(); ++V)
                {
                    Uvs.Add(Part.Uvs.IsValidIndex(V) ? FVector2D(Part.Uvs[V]) : FVector2D::ZeroVector);
                }
                Mesh->CreateMeshSection_LinearColor(S, Positions, Part.Triangles, TArray<FVector>(), Uvs, TArray<FLinearColor>(),
                    TArray<FProcMeshTangent>(), false);
                Section.bLit = bVertexLight && !Part.Blend;
                if (Part.Blend)
                {
                    ScriptObjectNotPorted(TEXT("alpha-blended parts of script objects are drawn opaque"));
                }
                if (Parent)
                {
                    UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, Mesh);
                    if (Model->Images.IsValidIndex(Part.Image))
                    {
                        if (UTexture2D* Texture = MakeObjectTexture(Model->Images[Part.Image], Mesh))
                        {
                            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
                        }
                    }
                    Mesh->SetMaterial(S, Material);
                }
            }
            Object.Actor = Actor;
            Object.Mesh = Mesh;
            Object.bPoseChanged = true;
        }
        AActor* Actor = Object.Actor.Get();
        if (!Actor || !Mesh)
        {
            continue;
        }
        Actor->SetActorHiddenInGame(!bDrawn);
        if (!bDrawn)
        {
            continue;
        }
        const sa::Matrix& M = Object.Matrix;
        Actor->SetActorLocation(FVector((M.position.x - GtaOrigin.x) * 100.0, -(M.position.y - GtaOrigin.y) * 100.0,
            (M.position.z - GtaOrigin.z) * 100.0));
        const bool bRebuild = Object.bPoseChanged || Object.Clump.initialised;
        // Lighting only what the engine drew lately: the story places its objects all over the map
        // and relighting every one of them each frame kept a few sections uploading every frame. An
        // object coming into view is relit on its first drawn frame, one frame late. The exe lights
        // only the entities of its visible list (CRenderer::SetupEntityVisibility), so this is
        // closer to it, not further.
        if (!bRebuild && !Mesh->WasRecentlyRendered(0.25f))
        {
            continue;
        }
        // The lights of an object: SetupLightingForEntity with the contact surface brightness the
        // constructor gives (1), as the pickups' objects.
        sa::EntityLights Lights;
        if (bVertexLight)
        {
            sa::EntityLights Extra;
            float Dynamic = 0.0f;
            const float PointLights = PointLightsAffecting(M.position, kScriptObjectEntityBase - (Pair.Key >> 8), &Dynamic, Extra);
            Lights = sa::SetLightColoursForPedsCarsAndObjects(TimeCycle, FrameLight,
                sa::EntityLightingMultiplier(TimeCycle, 1.0f, PointLights));
            Lights.extra = Extra.extra;
            Lights.extraAtD3dIndex1 = Extra.extraAtD3dIndex1;
        }
        for (int32 S = 0; S < Object.Sections.Num(); ++S)
        {
            FSaScriptObjectState::FSection& Section = Object.Sections[S];
            if (!bRebuild && !Section.bLit)
            {
                continue;
            }
            const FSaWeaponPart& Part = Model->Parts[Section.Part];
            const int32 Count = Section.Local.Num();
            if (bRebuild || Section.Positions.Num() != Count)
            {
                const FTransform FrameM = Section.Frame != INDEX_NONE ? FrameToClump(Object.Frames, Section.Frame, A)
                                                                      : FTransform::Identity;
                Section.Positions.SetNumUninitialized(Count);
                Section.Normals.SetNumUninitialized(Count);
                for (int32 V = 0; V < Count; ++V)
                {
                    // The clump frame's vertex through the object's matrix (right, forward, up), relative
                    // to its position, then GTA to Unreal (y mirrored, centimetres).
                    const FVector C = FrameM.TransformPosition(Section.Local[V]);
                    const FVector W(M.right.x * C.X + M.forward.x * C.Y + M.up.x * C.Z, M.right.y * C.X + M.forward.y * C.Y + M.up.y * C.Z,
                        M.right.z * C.X + M.forward.z * C.Y + M.up.z * C.Z);
                    Section.Positions[V] = FVector(W.X, -W.Y, W.Z) * 100.0;
                    const FVector CN = FrameM.TransformVectorNoScale(Section.LocalNormals[V]);
                    const FVector WN(M.right.x * CN.X + M.forward.x * CN.Y + M.up.x * CN.Z,
                        M.right.y * CN.X + M.forward.y * CN.Y + M.up.y * CN.Z, M.right.z * CN.X + M.forward.z * CN.Y + M.up.z * CN.Z);
                    Section.Normals[V] = FVector(WN.X, -WN.Y, WN.Z);
                }
            }
            bool bColoursChanged = false;
            if (Section.bLit)
            {
                if (Section.Colours.Num() != Count)
                {
                    Section.Colours.SetNumZeroed(Count);
                    bColoursChanged = true;
                }
                for (int32 V = 0; V < Count; ++V)
                {
                    // The world normal in GTA axes (the y mirror undone).
                    const FVector& N = Section.Normals[V];
                    const sa::VertexColour Light = sa::LightPedVertex(Lights,
                        {static_cast<float>(N.X), static_cast<float>(-N.Y), static_cast<float>(N.Z)});
                    const FColor Pre = Part.Prelit.IsValidIndex(V) ? Part.Prelit[V] : FColor(0, 0, 0, 255);
                    const auto Byte = [](float Value, uint8 Prelit)
                    { return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.f) + Prelit, 0, 255)); };
                    const FColor Colour(Byte(Light.red, Pre.R), Byte(Light.green, Pre.G), Byte(Light.blue, Pre.B), 255);
                    if (Section.Colours[V] != Colour)
                    {
                        Section.Colours[V] = Colour;
                        bColoursChanged = true;
                    }
                }
            }
            // The same pose and the same colours: the section already holds them. Uploading them again
            // every frame (75 script objects of the story, each lit section) took ~30 ms of the game
            // thread and as much of the render thread.
            if (!bRebuild && !bColoursChanged)
            {
                continue;
            }
            CSV_CUSTOM_STAT(SaUnreal, ProcSectionsScriptObjects, 1, ECsvCustomStatOp::Accumulate);
            Mesh->UpdateMeshSection(S, Section.Positions, Section.Normals, TArray<FVector2D>(),
                Section.bLit ? Section.Colours : TArray<FColor>(), TArray<FProcMeshTangent>());
        }
        Object.bPoseChanged = false;
    }
}
