#include "SaCutscene.h"
#include "SaRuntimeTexture.h"
#include "SaVehicleContent.h"

#include "SaClothesContent.h"
#include "Async/ParallelFor.h"
#include "SaProfile.h"
#include "SaGltfAnimations.h"

#include "ClothesBuilder.h"
#include "Clothes.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SaRenderOnly.h"

#include <algorithm>
#include <cctype>

DEFINE_LOG_CATEGORY_STATIC(LogSaCutscene, Log, All);

namespace {

std::string Lower(const FString& Text)
{
    std::string Out = TCHAR_TO_UTF8(*Text);
    std::transform(Out.begin(), Out.end(), Out.begin(), [](unsigned char C) { return static_cast<char>(std::tolower(C)); });
    return Out;
}

struct FGlb
{
    TSharedPtr<FJsonObject> Json;
    TArray<uint8> Binary;
};

bool ReadGlb(const FString& Path, FGlb& Out, FString& Error)
{
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 20 || FMemory::Memcmp(Bytes.GetData(), "glTF", 4) != 0)
    {
        Error = TEXT("not a readable GLB: ") + Path;
        return false;
    }
    int64 Offset = 12;
    while (Offset + 8 <= Bytes.Num())
    {
        uint32 Length, Type;
        FMemory::Memcpy(&Length, Bytes.GetData() + Offset, 4);
        FMemory::Memcpy(&Type, Bytes.GetData() + Offset + 4, 4);
        if (Offset + 8 + static_cast<int64>(Length) > Bytes.Num())
        {
            Error = TEXT("truncated GLB chunk in ") + Path;
            return false;
        }
        const uint8* Data = Bytes.GetData() + Offset + 8;
        if (Type == 0x4E4F534A)
        {
            const FString Text = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Data), Length));
            if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out.Json))
            {
                Error = TEXT("bad GLB JSON in ") + Path;
                return false;
            }
        }
        else if (Type == 0x004E4942)
        {
            Out.Binary.Append(Data, Length);
        }
        Offset += 8 + Length;
    }
    return Out.Json.IsValid();
}

// An accessor's rows; normalized integer components are scaled to 0..1.
bool Accessor(const FGlb& Glb, int32 Index, int32& Width, TArray<float>& Out)
{
    const auto& Accessors = Glb.Json->GetArrayField(TEXT("accessors"));
    if (!Accessors.IsValidIndex(Index))
    {
        return false;
    }
    const auto A = Accessors[Index]->AsObject();
    bool Normalized = false;
    A->TryGetBoolField(TEXT("normalized"), Normalized);
    const int32 ComponentType = A->GetIntegerField(TEXT("componentType"));
    const int32 Size = ComponentType <= 5121 ? 1 : ComponentType <= 5123 ? 2 : 4;
    const FString Type = A->GetStringField(TEXT("type"));
    Width = Type == TEXT("SCALAR") ? 1 : Type == TEXT("VEC2") ? 2 : Type == TEXT("VEC3") ? 3 : Type == TEXT("VEC4") ? 4
        : Type == TEXT("MAT4") ? 16 : 0;
    int32 ViewIndex = -1;
    if (!Width || !A->TryGetNumberField(TEXT("bufferView"), ViewIndex))
    {
        return false;
    }
    const auto View = Glb.Json->GetArrayField(TEXT("bufferViews"))[ViewIndex]->AsObject();
    int32 ViewOffset = 0, AccessorOffset = 0, Stride = 0;
    View->TryGetNumberField(TEXT("byteOffset"), ViewOffset);
    A->TryGetNumberField(TEXT("byteOffset"), AccessorOffset);
    View->TryGetNumberField(TEXT("byteStride"), Stride);
    Stride = Stride ? Stride : Size * Width;
    const int32 Count = A->GetIntegerField(TEXT("count"));
    const int64 Start = static_cast<int64>(ViewOffset) + AccessorOffset;
    if (Count > 0 && Start + static_cast<int64>(Count - 1) * Stride + Size * Width > Glb.Binary.Num())
    {
        return false;
    }
    Out.SetNum(Count * Width);
    for (int32 K = 0; K < Count; ++K)
    {
        const uint8* Row = Glb.Binary.GetData() + Start + static_cast<int64>(K) * Stride;
        for (int32 C = 0; C < Width; ++C)
        {
            const uint8* P = Row + C * Size;
            float V = 0.f;
            switch (ComponentType)
            {
            case 5121: V = Normalized ? *P / 255.f : *P; break;
            case 5123: { uint16 X; FMemory::Memcpy(&X, P, 2); V = Normalized ? X / 65535.f : X; break; }
            case 5125: { uint32 X; FMemory::Memcpy(&X, P, 4); V = static_cast<float>(X); break; }
            case 5126: FMemory::Memcpy(&V, P, 4); break;
            default: return false;
            }
            Out[K * Width + C] = V;
        }
    }
    return true;
}

// GTA (x, y, z) = glTF (x, -z, y).
FVector3f Gta(const float* V) { return FVector3f(V[0], -V[2], V[1]); }

// RwMatrix rows (right, up, at, pos) are row vectors, as FMatrix rows.
FTransform GtaTransform(const sa::AnimRwMatrix& M)
{
    const FVector Right(M.right.x, M.right.y, M.right.z), Up(M.up.x, M.up.y, M.up.z), At(M.at.x, M.at.y, M.at.z),
        Pos(M.pos.x, M.pos.y, M.pos.z);
    FMatrix Matrix = FMatrix::Identity;
    Matrix.SetAxes(&Right, &Up, &At, &Pos);
    return FTransform(Matrix);
}

sa::AnimRwMatrix GtaRwMatrix(const FTransform& Transform)
{
    const FMatrix Matrix = Transform.ToMatrixWithScale();
    const auto Row = [&](EAxis::Type Axis)
    {
        const FVector V = Matrix.GetScaledAxis(Axis);
        return sa::Vector3{static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z)};
    };
    sa::AnimRwMatrix Out;
    Out.right = Row(EAxis::X);
    Out.up = Row(EAxis::Y);
    Out.at = Row(EAxis::Z);
    const FVector Pos = Matrix.GetOrigin();
    Out.pos = {static_cast<float>(Pos.X), static_cast<float>(Pos.Y), static_cast<float>(Pos.Z)};
    return Out;
}

UTexture2D* MakeTexture(int32 Width, int32 Height, const uint8* Bgra, bool Bilinear)
{
    // RwTextureGtaStreamRead (0x730F58) turns a TXD's rwFILTERNEAREST into rwFILTERLINEAR (the
    // single-level filter); the cutscene's models get their chain as the game's (SaRuntimeTexture.h).
    FSaRuntimeTextureOptions Options;
    Options.Source = TEXT("Cutscene");
    Options.SingleLevelFilter = Bilinear ? TF_Bilinear : TF_Nearest;
    return SaMakeRuntimeTexture(Bgra, Width, Height, Options);
}

}

FSaCutscene::FSaCutscene(UWorld* InWorld, const FString& ContentRoot, const sa::Vector3& InOrigin)
    : World(InWorld), Root(ContentRoot), Origin(InOrigin)
{
    Manager.Initialise();
    Host.loadObject = [this](const std::string& Name, sa::CutsceneModelFrames& Frames)
    {
        auto Found = Models.find(Name);
        if (Found == Models.end())
        {
            FModel Model;
            FString Error;
            if (!(Name == "csplay" ? LoadPlayerModel(Model, Error) : LoadModel(Name, Model, Error)))
            {
                UE_LOG(LogSaCutscene, Warning, TEXT("Cutscene model %hs: %s"), Name.c_str(), *Error);
                return false;
            }
            Found = Models.emplace(Name, MoveTemp(Model)).first;
        }
        Frames.bones = Found->second.Bones;
        Frames.nodes = Found->second.Nodes;
        return true;
    };
    Host.findAnimation = [this](const std::string& Name) -> const sa::AnimBlendHierarchy*
    {
        const auto Found = Clips.find(Name);
        return Found == Clips.end() ? nullptr : &Found->second;
    };
    Host.text = [this](const std::string& Key) -> const std::uint8_t* { return Text ? Text(Key) : nullptr; };
    Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex.M_GtaPedVertex"));
    VertexLighting = Parent != nullptr;
    if (!Parent)
    {
        Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed"));
    }
}

FSaCutscene::~FSaCutscene()
{
    Clear();
}

void FSaCutscene::AppendToNextCutscene(const FString& Object, const FString& Anim)
{
    Manager.AppendToNextCutscene(Lower(Object), Lower(Anim));
}

bool FSaCutscene::LoadCutscene(const FString& InName, FString& Error)
{
    const FString Name = InName.ToLower();
    const FString Folder = FPaths::Combine(Root, TEXT("cutscene"), Name);
    // CUTS.IMG lookups: a missing .cut or .dat is a cutscene without objects or camera.
    FString CutText, DatText;
    const bool HasCut = FFileHelper::LoadFileToString(CutText, *FPaths::Combine(Folder, Name + TEXT(".cut")));
    std::string CoreError;
    File = sa::CutsceneFile{};
    if (HasCut && !sa::ParseCutsceneFile(TCHAR_TO_UTF8(*CutText), File, &CoreError))
    {
        Error = FString::Printf(TEXT("%s.cut: %hs"), *Name, CoreError.c_str());
        return false;
    }
    Splines = sa::CutscenePathSplines{};
    if (FFileHelper::LoadFileToString(DatText, *FPaths::Combine(Folder, Name + TEXT(".dat"))) &&
        !sa::LoadPathSplines(TCHAR_TO_UTF8(*DatText), Splines, &CoreError))
    {
        Error = FString::Printf(TEXT("%s.dat: %hs"), *Name, CoreError.c_str());
        return false;
    }
    // LoadCutsceneData_postload: CAnimManager::LoadAnimFile with the uncompressed list, then
    // the associations by clip name.
    Clips.clear();
    TMap<FString, sa::AnimClip> Loaded;
    const FString AnimPath = FPaths::Combine(Root, TEXT("anims"), Name + TEXT(".glb"));
    if (FPaths::FileExists(AnimPath) && !SaLoadGltfAnimations(AnimPath, {}, Loaded, Error))
    {
        return false;
    }
    for (const auto& Pair : Loaded)
    {
        const std::uint32_t Key = sa::UppercaseKey(TCHAR_TO_UTF8(*Pair.Key));
        const bool Uncompressed = std::any_of(File.uncompressed.begin(), File.uncompressed.end(),
            [&](const std::string& U) { return sa::UppercaseKey(U) == Key; });
        sa::AnimBlendHierarchy Hierarchy;
        if (!sa::BuildCutsceneHierarchy(Pair.Value, !Uncompressed, Hierarchy, &CoreError))
        {
            Error = FString::Printf(TEXT("%s.glb: %hs"), *Name, CoreError.c_str());
            return false;
        }
        Clips.emplace(Lower(Pair.Key), MoveTemp(Hierarchy));
    }
    Manager.LoadCutsceneData(TCHAR_TO_UTF8(*Name), HasCut ? &File : nullptr, Splines);
    UE_LOG(LogSaCutscene, Display, TEXT("Cutscene %s: %d objects, %d texts, %d clips, camera %s, offset %.2f %.2f %.2f."),
        *Name, static_cast<int32>(File.models.size()), static_cast<int32>(File.texts.size()), static_cast<int32>(Clips.size()),
        Splines.loaded ? TEXT("yes") : TEXT("no"), File.offset.x, File.offset.y, File.offset.z);
    return true;
}

bool FSaCutscene::LoadModel(const std::string& Name, FModel& Out, FString& Error)
{
    const FString ModelName = UTF8_TO_TCHAR(Name.c_str());
    FString Path;
    for (const TCHAR* Folder : {TEXT("cutscene/models"), TEXT("objects/named"), TEXT("peds"), TEXT("objects/default")})
    {
        const FString Candidate = FPaths::Combine(Root, Folder, ModelName + TEXT(".glb"));
        if (FPaths::FileExists(Candidate))
        {
            Path = Candidate;
            break;
        }
    }
    FGlb Glb;
    if (Path.IsEmpty() || !ReadGlb(Path, Glb, Error))
    {
        if (Error.IsEmpty())
        {
            Error = TEXT("no glb");
        }
        return false;
    }
    const auto& Nodes = Glb.Json->GetArrayField(TEXT("nodes"));
    TArray<int32> NodeParent;
    NodeParent.Init(INDEX_NONE, Nodes.Num());
    for (int32 N = 0; N < Nodes.Num(); ++N)
    {
        const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
        if (Nodes[N]->AsObject()->TryGetArrayField(TEXT("children"), Children))
        {
            for (const auto& Child : *Children)
            {
                NodeParent[static_cast<int32>(Child->AsNumber())] = N;
            }
        }
    }
    // IsClumpSkinned: the converter writes a skin with inverse bind matrices for a skinned
    // clump only.
    const TArray<TSharedPtr<FJsonValue>>* Skins = nullptr;
    const bool Skinned = Glb.Json->TryGetArrayField(TEXT("skins"), Skins) && !Skins->IsEmpty() &&
        (*Skins)[0]->AsObject()->HasField(TEXT("inverseBindMatrices"));
    // Each mesh node's frame: the bone or frame its vertices follow.
    TArray<int32> NodeFrame;
    NodeFrame.Init(INDEX_NONE, Nodes.Num());
    if (Skinned)
    {
        TArray<FSaSkinJoint> Joints;
        if (!SaLoadGltfSkin(Path, Joints, Error) || Joints.IsEmpty())
        {
            if (Error.IsEmpty())
            {
                Error = TEXT("no skin");
            }
            return false;
        }
        // The bones in joint order; a bone's parent is the nearest joint above its node.
        TArray<int32> JointNodes;
        for (const auto& Joint : (*Skins)[0]->AsObject()->GetArrayField(TEXT("joints")))
        {
            JointNodes.Add(static_cast<int32>(Joint->AsNumber()));
        }
        Out.Bones.resize(Joints.Num());
        Out.InverseBind.SetNum(Joints.Num());
        Out.Parents.SetNum(Joints.Num());
        for (int32 J = 0; J < Joints.Num(); ++J)
        {
            sa::AnimSkinBone& Bone = Out.Bones[J];
            Bone.boneId = Joints[J].BoneId;
            Bone.inverseBind = sa::RwMatrixFromGltf(Joints[J].InverseBind, Joints[J].InverseBindFlags);
            for (int32 Up = NodeParent[JointNodes[J]]; Up != INDEX_NONE && Bone.parent < 0; Up = NodeParent[Up])
            {
                Bone.parent = JointNodes.Find(Up);
            }
            Out.Parents[J] = Bone.parent;
            Out.InverseBind[J] = GtaTransform(Bone.inverseBind);
        }
    }
    else
    {
        // RpAnimBlendClumpInitNonSkinned: every frame below the clump frame (the scene's root
        // node), depth first; the converter tags the frames with a gtasa boneId and gives each
        // atomic its own child node. The frame's matrix translation is its FramePos.
        int32 RootNode = 0;
        const TArray<TSharedPtr<FJsonValue>>* Scenes = nullptr;
        if (Glb.Json->TryGetArrayField(TEXT("scenes"), Scenes) && !Scenes->IsEmpty())
        {
            RootNode = static_cast<int32>((*Scenes)[0]->AsObject()->GetArrayField(TEXT("nodes"))[0]->AsNumber());
        }
        const auto IsFrame = [&](int32 N)
        {
            const TSharedPtr<FJsonObject>* Extras = nullptr;
            const TSharedPtr<FJsonObject>* Gtasa = nullptr;
            return Nodes[N]->AsObject()->TryGetObjectField(TEXT("extras"), Extras) &&
                (*Extras)->TryGetObjectField(TEXT("gtasa"), Gtasa) && (*Gtasa)->HasField(TEXT("boneId"));
        };
        TFunction<void(int32, int32)> Walk = [&](int32 N, int32 ParentFrame)
        {
            const auto Node = Nodes[N]->AsObject();
            int32 Frame = ParentFrame;
            if (IsFrame(N))
            {
                Frame = static_cast<int32>(Out.Nodes.size());
                sa::AnimFrameNode Entry;
                Entry.name = sa::BindingName(TCHAR_TO_UTF8(*Node->GetStringField(TEXT("name"))));
                Entry.parent = ParentFrame;
                const TArray<TSharedPtr<FJsonValue>>* Matrix = nullptr;
                const TArray<TSharedPtr<FJsonValue>>* Translation = nullptr;
                float T[3]{};
                if (Node->TryGetArrayField(TEXT("matrix"), Matrix) && Matrix->Num() == 16)
                {
                    for (int32 K = 0; K < 3; ++K)
                    {
                        T[K] = static_cast<float>((*Matrix)[12 + K]->AsNumber());
                    }
                }
                else if (Node->TryGetArrayField(TEXT("translation"), Translation) && Translation->Num() == 3)
                {
                    for (int32 K = 0; K < 3; ++K)
                    {
                        T[K] = static_cast<float>((*Translation)[K]->AsNumber());
                    }
                }
                const FVector3f P = Gta(T);
                Entry.position = {P.X, P.Y, P.Z};
                Out.Nodes.push_back(Entry);
                Out.Parents.Add(ParentFrame);
                Out.InverseBind.Add(FTransform::Identity);
            }
            NodeFrame[N] = Frame;
            const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
            if (Node->TryGetArrayField(TEXT("children"), Children))
            {
                for (const auto& Child : *Children)
                {
                    Walk(static_cast<int32>(Child->AsNumber()), Frame);
                }
            }
        };
        const TArray<TSharedPtr<FJsonValue>>* RootChildren = nullptr;
        if (Nodes.IsValidIndex(RootNode) && Nodes[RootNode]->AsObject()->TryGetArrayField(TEXT("children"), RootChildren))
        {
            for (const auto& Child : *RootChildren)
            {
                Walk(static_cast<int32>(Child->AsNumber()), INDEX_NONE);
            }
        }
        if (Out.Nodes.empty())
        {
            Error = TEXT("no frames in ") + Path;
            return false;
        }
    }
    // Textures: the PNG image of each glTF texture.
    const TArray<TSharedPtr<FJsonValue>>* Textures = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Images = nullptr;
    Glb.Json->TryGetArrayField(TEXT("textures"), Textures);
    Glb.Json->TryGetArrayField(TEXT("images"), Images);
    IImageWrapperModule& ImageModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    TMap<int32, int32> TextureSlot;
    const auto LoadTexture = [&](int32 Index) -> int32
    {
        if (const int32* Slot = TextureSlot.Find(Index))
        {
            return *Slot;
        }
        int32 Source = -1, View = -1;
        if (!Textures || !Textures->IsValidIndex(Index) || !(*Textures)[Index]->AsObject()->TryGetNumberField(TEXT("source"), Source) ||
            !Images || !Images->IsValidIndex(Source))
        {
            return INDEX_NONE;
        }
        const auto Image = (*Images)[Source]->AsObject();
        const uint8* Bytes = nullptr;
        int32 Length = 0;
        TArray<uint8> File;
        FString Uri;
        if (Image->TryGetNumberField(TEXT("bufferView"), View))
        {
            const auto ViewObject = Glb.Json->GetArrayField(TEXT("bufferViews"))[View]->AsObject();
            int32 Offset = 0;
            ViewObject->TryGetNumberField(TEXT("byteOffset"), Offset);
            Length = ViewObject->GetIntegerField(TEXT("byteLength"));
            Bytes = Glb.Binary.GetData() + Offset;
        }
        else if (Image->TryGetStringField(TEXT("uri"), Uri))
        {
            // A texture of vehicle.txd, the parent of the cutscene cars' dictionaries (their
            // vehiclegeneric256, vehicletyres128, vehiclegrunge256, ...): bug 348, drawn white
            // when only the glb's own images were read.
            if (!SaReadSharedImage(FPaths::Combine(FPaths::GetPath(Path), Uri), File))
            {
                return INDEX_NONE;
            }
            Bytes = File.GetData();
            Length = File.Num();
        }
        else
        {
            return INDEX_NONE;
        }
        const TSharedPtr<IImageWrapper> Png = ImageModule.CreateImageWrapper(EImageFormat::PNG);
        TArray<uint8> Raw;
        if (!Png.IsValid() || !Png->SetCompressed(Bytes, Length) || !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
        {
            UE_LOG(LogSaCutscene, Warning, TEXT("Cutscene model %s: cannot decode texture %d."), *ModelName, Index);
            return INDEX_NONE;
        }
        const int32 Slot = Out.Textures.Add(MakeTexture(static_cast<int32>(Png->GetWidth()), static_cast<int32>(Png->GetHeight()), Raw.GetData(), true));
        TextureSlot.Add(Index, Slot);
        return Slot;
    };
    const auto& Materials = Glb.Json->GetArrayField(TEXT("materials"));
    TMap<FIntPoint, int32> SharedVertices; // (position accessor, node) -> first vertex
    for (int32 N = 0; N < Nodes.Num(); ++N)
    {
        const auto& NodeValue = Nodes[N];
        int32 MeshIndex = -1;
        if (!NodeValue->AsObject()->TryGetNumberField(TEXT("mesh"), MeshIndex) ||
            (Skinned ? !NodeValue->AsObject()->HasField(TEXT("skin")) : NodeFrame[N] == INDEX_NONE))
        {
            continue;
        }
        const auto Mesh = Glb.Json->GetArrayField(TEXT("meshes"))[MeshIndex]->AsObject();
        for (const auto& PrimitiveValue : Mesh->GetArrayField(TEXT("primitives")))
        {
            const auto Primitive = PrimitiveValue->AsObject();
            const auto Attributes = Primitive->GetObjectField(TEXT("attributes"));
            int32 W = 0;
            TArray<float> Positions, Normals, Uvs, JointIds, Weights, Indices;
            int32 PositionIndex = -1, NormalIndex = -1, UvIndex = -1, JointIndex = -1, WeightIndex = -1, IndexIndex = -1;
            Attributes->TryGetNumberField(TEXT("POSITION"), PositionIndex);
            Attributes->TryGetNumberField(TEXT("NORMAL"), NormalIndex);
            Attributes->TryGetNumberField(TEXT("TEXCOORD_0"), UvIndex);
            Attributes->TryGetNumberField(TEXT("JOINTS_0"), JointIndex);
            Attributes->TryGetNumberField(TEXT("WEIGHTS_0"), WeightIndex);
            Primitive->TryGetNumberField(TEXT("indices"), IndexIndex);
            if (!Accessor(Glb, PositionIndex, W, Positions) || W != 3 || !Accessor(Glb, IndexIndex, W, Indices))
            {
                continue;
            }
            if (Skinned && (!Accessor(Glb, JointIndex, W, JointIds) || W != 4 || !Accessor(Glb, WeightIndex, W, Weights) || W != 4))
            {
                continue;
            }
            const int32 Count = Positions.Num() / 3;
            const bool HaveNormals = Accessor(Glb, NormalIndex, W, Normals) && W == 3;
            const bool HaveUvs = Accessor(Glb, UvIndex, W, Uvs) && W == 2;
            // The primitives of one RpGeometry (one per material) share its vertex accessors.
            const int32* Shared = SharedVertices.Find(FIntPoint(PositionIndex, N));
            const int32 Base = Shared ? *Shared : Out.Positions.Num();
            if (!Shared)
            {
                SharedVertices.Add(FIntPoint(PositionIndex, N), Base);
            }
            for (int32 V = 0; !Shared && V < Count; ++V)
            {
                Out.Positions.Add(Gta(&Positions[V * 3]));
                Out.Normals.Add(HaveNormals ? Gta(&Normals[V * 3]) : FVector3f(0, 0, 1));
                Out.Uvs.Add(HaveUvs ? FVector2D(Uvs[V * 2], Uvs[V * 2 + 1]) : FVector2D::ZeroVector);
                if (Skinned)
                {
                    Out.Joints.Add(FIntVector4(JointIds[V * 4], JointIds[V * 4 + 1], JointIds[V * 4 + 2], JointIds[V * 4 + 3]));
                    Out.Weights.Add(FVector4f(Weights[V * 4], Weights[V * 4 + 1], Weights[V * 4 + 2], Weights[V * 4 + 3]));
                }
                else
                {
                    Out.Joints.Add(FIntVector4(NodeFrame[N], 0, 0, 0));
                    Out.Weights.Add(FVector4f(1.f, 0.f, 0.f, 0.f));
                }
            }
            // Triangle lists (mode 4), or the strips of a tristripped geometry (mode 5, rpGEOMETRYTRISTRIP):
            // triangle i is (i, i+1, i+2), (i, i+2, i+1) for odd i, degenerate ones skipped.
            int32 Mode = 4;
            Primitive->TryGetNumberField(TEXT("mode"), Mode);
            TArray<int32> List;
            if (Mode == 5)
            {
                for (int32 I = 0; I + 2 < Indices.Num(); ++I)
                {
                    const int32 A = static_cast<int32>(Indices[I]);
                    const int32 B = static_cast<int32>(Indices[I + 1 + (I & 1)]);
                    const int32 C = static_cast<int32>(Indices[I + 2 - (I & 1)]);
                    if (A != B && B != C && A != C)
                    {
                        List.Append({A, B, C});
                    }
                }
            }
            else
            {
                for (const float Index : Indices)
                {
                    List.Add(static_cast<int32>(Index));
                }
            }
            FSection Section;
            TMap<int32, int32> Local;
            for (const int32 Index : List)
            {
                const int32 Vertex = Base + Index;
                int32* Existing = Local.Find(Vertex);
                if (!Existing)
                {
                    Existing = &Local.Add(Vertex, Section.Vertices.Num());
                    Section.Vertices.Add(Vertex);
                }
                Section.Triangles.Add(*Existing);
            }
            int32 MaterialIndex = -1;
            if (Primitive->TryGetNumberField(TEXT("material"), MaterialIndex) && Materials.IsValidIndex(MaterialIndex))
            {
                const auto Material = Materials[MaterialIndex]->AsObject();
                const TSharedPtr<FJsonObject>* Pbr = nullptr;
                if (Material->TryGetObjectField(TEXT("pbrMetallicRoughness"), Pbr))
                {
                    const TSharedPtr<FJsonObject>* BaseTexture = nullptr;
                    if ((*Pbr)->TryGetObjectField(TEXT("baseColorTexture"), BaseTexture))
                    {
                        Section.Texture = LoadTexture((*BaseTexture)->GetIntegerField(TEXT("index")));
                    }
                    const TArray<TSharedPtr<FJsonValue>>* Factor = nullptr;
                    if ((*Pbr)->TryGetArrayField(TEXT("baseColorFactor"), Factor) && Factor->Num() >= 3)
                    {
                        // The factor is linear; the game's material colour bytes are its sRGB encoding.
                        Section.Colour = FLinearColor((*Factor)[0]->AsNumber(), (*Factor)[1]->AsNumber(),
                            (*Factor)[2]->AsNumber()).ToFColor(true).ReinterpretAsLinear();
                    }
                }
            }
            Out.Sections.Add(MoveTemp(Section));
        }
    }
    if (Out.Sections.IsEmpty())
    {
        Error = TEXT("no mesh in ") + Path;
        return false;
    }
    // CCutsceneObject::SetModelIndex -> FixCutsceneVehiclePipe (0x5B1AB0): these six models' atomics
    // take the vehicle pipeline (CCustomCarEnvMapPipeline: env map, specular); the others keep the
    // default one. Here every cutscene model draws with M_GtaPedVertex.
    static const TCHAR* const WantedCsVehicles[] = {TEXT("cscopcarla92"), TEXT("cscopcarsf"), TEXT("csbravura"),
        TEXT("CsFireLa"), TEXT("csmothership"), TEXT("CsVoodoo")};
    for (const TCHAR* Wanted : WantedCsVehicles)
    {
        if (ModelName.Equals(Wanted, ESearchCase::IgnoreCase))
        {
            UE_LOG(LogSaCutscene, Display, TEXT("Cutscene model %s: the vehicle pipeline of FixCutsceneVehiclePipe (env map, "
                "specular) is not ported; drawn with the cutscene's vertex-lit material."), *ModelName);
            break;
        }
    }
    return true;
}

bool FSaCutscene::LoadPlayerModel(FModel& Out, FString& Error)
{
    // MODEL_CSPLAY: objects/default/csplay.glb's skeleton, its body from CClothes::
    // RebuildCutscenePlayer (the new game's clothes; fat and muscle 0, as CStats::Init).
    if (!LoadModel("csplay", Out, Error))
    {
        return false;
    }
    sa::ClothesLibrary Library;
    int32 ModelCount = 0, Dictionaries = 0;
    FString ClothesDat;
    if (!SaLoadClothesLibrary(FPaths::Combine(Root, TEXT("clothes")), Library, ModelCount, Dictionaries, Error) ||
        !FFileHelper::LoadFileToString(ClothesDat, *FPaths::Combine(Root, TEXT("data"), TEXT("clothes.dat"))))
    {
        Error = TEXT("clothes: ") + Error;
        return false;
    }
    sa::ClothesState State;
    std::string CoreError;
    if (!State.Init(TCHAR_TO_UTF8(*ClothesDat), &CoreError))
    {
        Error = UTF8_TO_TCHAR(CoreError.c_str());
        return false;
    }
    sa::PedClothesDesc Desc;
    sa::SetNewGameClothes(Desc);
    sa::ClothesTextureDictionary Dictionary;
    std::vector<std::int32_t> BoneIds;
    for (const sa::AnimSkinBone& Bone : Out.Bones)
    {
        BoneIds.push_back(Bone.boneId);
    }
    std::vector<std::string> Problems;
    // LoadCutsceneData: CClothes::RebuildPlayerIfNeeded first. csplay's dictionary is "player",
    // the player's rebuilt textures, which RebuildCutscenePlayer does not build itself.
    State.RebuildPlayer(Desc, Dictionary, 0.f, 0.f, false, Library, sa::StockPedBoneIds(), &Problems);
    std::optional<sa::ClothesBody> Body = State.RebuildCutscenePlayer(Desc, Dictionary, 0.f, 0.f, Library, BoneIds, &Problems);
    for (const std::string& Problem : Problems)
    {
        UE_LOG(LogSaCutscene, Warning, TEXT("csplay: %hs"), Problem.c_str());
    }
    if (!Body)
    {
        Error = TEXT("the clothes builder made no cutscene player");
        return false;
    }
    UE_LOG(LogSaCutscene, Display, TEXT("csplay: %d bones, body %d vertices, %d triangles, %d materials."),
        static_cast<int32>(Out.Bones.size()), static_cast<int32>(Body->mesh.VertexCount()),
        static_cast<int32>(Body->mesh.triangles.size()), static_cast<int32>(Body->materials.size()));
    Out.Positions.Reset();
    Out.Normals.Reset();
    Out.Uvs.Reset();
    Out.Joints.Reset();
    Out.Weights.Reset();
    Out.Sections.Reset();
    Out.Textures.Reset();
    const sa::ClothesMesh& Mesh = Body->mesh;
    for (std::size_t V = 0; V < Mesh.VertexCount(); ++V)
    {
        Out.Positions.Add(FVector3f(Mesh.positions[V][0], Mesh.positions[V][1], Mesh.positions[V][2]));
        Out.Normals.Add(FVector3f(Mesh.normals[V][0], Mesh.normals[V][1], Mesh.normals[V][2]));
        Out.Uvs.Add(FVector2D(Mesh.uvs[V][0], Mesh.uvs[V][1]));
        Out.Joints.Add(FIntVector4(Mesh.boneIndices[V][0], Mesh.boneIndices[V][1], Mesh.boneIndices[V][2], Mesh.boneIndices[V][3]));
        Out.Weights.Add(FVector4f(Mesh.weights[V][0], Mesh.weights[V][1], Mesh.weights[V][2], Mesh.weights[V][3]));
    }
    for (int32 MaterialIndex = 0; MaterialIndex < static_cast<int32>(Body->materials.size()); ++MaterialIndex)
    {
        FSection Section;
        TMap<int32, int32> Local;
        for (int32 T = 0; T < static_cast<int32>(Mesh.triangles.size()); ++T)
        {
            if (Body->triangleMaterials[T] != MaterialIndex)
            {
                continue;
            }
            for (const int32 Corner : {0, 1, 2})
            {
                const int32 Vertex = Mesh.triangles[T][Corner];
                int32* Existing = Local.Find(Vertex);
                if (!Existing)
                {
                    Existing = &Local.Add(Vertex, Section.Vertices.Num());
                    Section.Vertices.Add(Vertex);
                }
                Section.Triangles.Add(*Existing);
            }
        }
        if (const sa::ClothesImage* Image = Dictionary.FindNamedTexture(Body->materials[MaterialIndex].texture))
        {
            Section.Texture = Out.Textures.Add(MakeTexture(Image->width, Image->height, Image->bgra.data(), true));
        }
        Out.Sections.Add(MoveTemp(Section));
    }
    return true;
}

void FSaCutscene::CreateInstances()
{
    for (FInstance& Instance : Instances)
    {
        if (Instance.Actor)
        {
            Instance.Actor->Destroy();
        }
    }
    Instances.Reset();
    for (const sa::CutsceneObject& Object : Manager.Objects())
    {
        FInstance& Instance = Instances.AddDefaulted_GetRef();
        const auto Found = Models.find(Object.modelName);
        if (Found == Models.end() || !World)
        {
            continue;
        }
        Instance.Model = &Found->second;
        Instance.Actor = World->SpawnActor<AActor>();
        Instance.Mesh = NewObject<UProceduralMeshComponent>(Instance.Actor);
        Instance.Actor->SetRootComponent(Instance.Mesh);
        SaRenderOnly(*Instance.Mesh);
        Instance.Mesh->RegisterComponent();
        Instance.Mesh->SetCastShadow(false);
        for (int32 S = 0; S < Instance.Model->Sections.Num(); ++S)
        {
            const FSection& Section = Instance.Model->Sections[S];
            TArray<FVector> Positions;
            Positions.Init(FVector::ZeroVector, Section.Vertices.Num());
            TArray<FVector2D> Uvs;
            for (const int32 Vertex : Section.Vertices)
            {
                Uvs.Add(Instance.Model->Uvs[Vertex]);
            }
            Instance.Mesh->CreateMeshSection_LinearColor(S, Positions, Section.Triangles, TArray<FVector>(), Uvs,
                TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
            UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, Instance.Mesh);
            if (Instance.Model->Textures.IsValidIndex(Section.Texture))
            {
                Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Instance.Model->Textures[Section.Texture]);
            }
            if (!VertexLighting)
            {
                // M_GtaPed multiplies the material colour itself; with M_GtaPedVertex it is in the
                // vertex colours.
                Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Section.Colour);
            }
            Instance.Mesh->SetMaterial(S, Material);
        }
        Instance.Actor->SetActorHiddenInGame(true);
    }
}

FVector FSaCutscene::ToUnreal(const sa::Vector3& P) const
{
    return FVector((P.x - Origin.x) * 100.0, -(P.y - Origin.y) * 100.0, (P.z - Origin.z) * 100.0);
}

void FSaCutscene::Pose(FInstance& Instance, float Alpha)
{
    const FModel& Model = *Instance.Model;
    const int32 FrameCount = Instance.Rotation.Num();
    TArray<FTransform, TInlineAllocator<64>> Global;
    Global.SetNum(FrameCount);
    TArray<FTransform>& SkinMatrix = Instance.SkinMatrix;
    SkinMatrix.SetNum(FrameCount);
    // RpHAnimHierarchyUpdateMatrices: G = local key * parent G, the root under the object's frame
    // (translation only: a cutscene object keeps the identity rotation). The local keys are
    // drawn between the last two steps.
    for (int32 I = 0; I < FrameCount; ++I)
    {
        const FQuat Q = FQuat::Slerp(Instance.PrevRotation[I], Instance.Rotation[I], Alpha);
        const FVector T = FMath::Lerp(Instance.PrevTranslation[I], Instance.Translation[I], static_cast<double>(Alpha));
        const FTransform Local(Q, T);
        const int32 ParentIndex = Model.Parents[I];
        Global[I] = ParentIndex < 0 ? Local : Local * Global[ParentIndex];
    }
    if (Instance.Player)
    {
        // CCutsceneObject::PreRender for MODEL_CSPLAY: CPed::ShoulderBoneRotation.
        const auto FrameOf = [&](int BoneId)
        {
            for (int32 I = 0; I < FrameCount; ++I)
            {
                if (Model.Bones[I].boneId == BoneId)
                {
                    return I;
                }
            }
            return static_cast<int32>(INDEX_NONE);
        };
        for (const auto& [Breast, UpperArm, Clavicle] : {std::array<int, 3>{302, 32, 31}, std::array<int, 3>{301, 22, 21}})
        {
            const int32 B = FrameOf(Breast), U = FrameOf(UpperArm), C = FrameOf(Clavicle);
            if (B != INDEX_NONE && U != INDEX_NONE && C != INDEX_NONE)
            {
                Global[B] = GtaTransform(sa::ShoulderBoneMatrix(GtaRwMatrix(Global[U]), GtaRwMatrix(Global[C])));
            }
        }
    }
    for (int32 I = 0; I < FrameCount; ++I)
    {
        SkinMatrix[I] = Model.InverseBind[I] * Global[I];
    }
    const FVector Position = FMath::Lerp(Instance.PrevPosition, Instance.Position, static_cast<double>(Alpha));
    Instance.Actor->SetActorLocation(ToUnreal({static_cast<float>(Position.X), static_cast<float>(Position.Y),
        static_cast<float>(Position.Z)}));
    Instance.Actor->SetActorHiddenInGame(false);
    Instance.Bounds = FBox(ForceInit);
    const int32 SectionCount = Model.Sections.Num();
    Instance.SkinPositions.SetNum(SectionCount);
    Instance.SkinNormals.SetNum(SectionCount);
    Instance.SkinColours.SetNum(SectionCount);
}

FBox FSaCutscene::SkinSection(FInstance& Instance, int32 S) const
{
    const FModel& Model = *Instance.Model;
    const TArray<FTransform>& SkinMatrix = Instance.SkinMatrix;
    FBox Bounds(ForceInit);
    const FSection& Section = Model.Sections[S];
    TArray<FVector>& Positions = Instance.SkinPositions[S];
    TArray<FVector>& Normals = Instance.SkinNormals[S];
    TArray<FColor>& Colours = Instance.SkinColours[S];
    Positions.Reset();
    Normals.Reset();
    Colours.Reset();
    Positions.Reserve(Section.Vertices.Num());
    Normals.Reserve(Section.Vertices.Num());
    Colours.Reserve(VertexLighting ? Section.Vertices.Num() : 0);
    const sa::VertexColour Material{Section.Colour.R, Section.Colour.G, Section.Colour.B};
    for (const int32 V : Section.Vertices)
    {
        FVector Vertex = FVector::ZeroVector, Normal = FVector::ZeroVector;
        for (int32 K = 0; K < 4; ++K)
        {
            const float Weight = Model.Weights[V][K];
            const int32 Bone = Model.Joints[V][K];
            if (Weight == 0.f || !SkinMatrix.IsValidIndex(Bone))
            {
                continue;
            }
            Vertex += SkinMatrix[Bone].TransformPosition(FVector(Model.Positions[V])) * Weight;
            Normal += SkinMatrix[Bone].TransformVector(FVector(Model.Normals[V])) * Weight;
        }
        Bounds += Vertex;
        Positions.Add(FVector(Vertex.X, -Vertex.Y, Vertex.Z) * 100.0);
        Normals.Add(FVector(Normal.X, -Normal.Y, Normal.Z).GetSafeNormal());
        if (VertexLighting)
        {
            const sa::VertexColour Lit = sa::LightPedVertex(StepLights,
                {static_cast<float>(Normal.X), static_cast<float>(Normal.Y), static_cast<float>(Normal.Z)}, Material);
            Colours.Add(FColor(static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Lit.red * 255.f), 0, 255)),
                static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Lit.green * 255.f), 0, 255)),
                static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Lit.blue * 255.f), 0, 255)), 255));
        }
    }
    return Bounds;
}

void FSaCutscene::Step(const sa::TimerState& Time, bool SkipPressed, const sa::EntityLights& Lights)
{
    sa::CutsceneFrameInputs In;
    In.timeStep = Time.timeStep;
    In.timeStepNonClipped = Time.timeStepNonClipped;
    In.timeInMilliseconds = Time.timeInMilliseconds;
    In.skipPressed = SkipPressed;
    Manager.Frame(Host, In);
    StepLights = Lights;
    bool Created = false;
    if (Instances.Num() != static_cast<int32>(Manager.Objects().size()))
    {
        CreateInstances();
        Created = true;
        for (const std::string& Problem : Manager.Problems())
        {
            UE_LOG(LogSaCutscene, Warning, TEXT("Cutscene %hs: %hs"), Manager.Name().c_str(), Problem.c_str());
        }
    }
    if (!Manager.IsRunning())
    {
        CameraValid = false;
        return;
    }
    // A cut of the camera spline cuts the whole shot (the clips jump with it): no blending.
    const sa::FlyByCamera& Camera = Manager.Camera();
    Snap = Created || !CameraValid || Camera.cut;
    for (int32 I = 0; I < Instances.Num(); ++I)
    {
        FInstance& Instance = Instances[I];
        const sa::CutsceneObject& Object = Manager.Objects()[I];
        Instance.Player = Object.player;
        Instance.PrevRotation = Instance.Rotation;
        Instance.PrevTranslation = Instance.Translation;
        Instance.PrevPosition = Instance.Position;
        const int32 FrameCount = static_cast<int32>(Object.clump.frames.size());
        Instance.Rotation.SetNum(FrameCount);
        Instance.Translation.SetNum(FrameCount);
        for (int32 F = 0; F < FrameCount; ++F)
        {
            const sa::AnimBlendFrame& Frame = Object.clump.frames[F];
            Instance.Rotation[F] = FQuat(Frame.rotation.x, Frame.rotation.y, Frame.rotation.z, Frame.rotation.w);
            Instance.Translation[F] = FVector(Frame.translation.x, Frame.translation.y, Frame.translation.z);
        }
        Instance.Position = FVector(Object.position.x, Object.position.y, Object.position.z);
        if (Snap || Instance.PrevRotation.Num() != FrameCount)
        {
            Instance.PrevRotation = Instance.Rotation;
            Instance.PrevTranslation = Instance.Translation;
            Instance.PrevPosition = Instance.Position;
        }
    }
    PrevCamera = LastCamera;
    LastCamera.Source = FVector(Camera.source.x, Camera.source.y, Camera.source.z);
    LastCamera.Front = FVector(Camera.front.x, Camera.front.y, Camera.front.z);
    LastCamera.Up = FVector(Camera.up.x, Camera.up.y, Camera.up.z);
    LastCamera.Fov = Camera.fov;
    CameraValid = Camera.startingSpline;
    if (Snap)
    {
        PrevCamera = LastCamera;
    }
}

void FSaCutscene::Draw(float Alpha)
{
    if (!Manager.IsRunning())
    {
        return;
    }
    const float A = FMath::Clamp(Alpha, 0.f, 1.f);
    DrawnCamera.Source = FMath::Lerp(PrevCamera.Source, LastCamera.Source, static_cast<double>(A));
    DrawnCamera.Front = FMath::Lerp(PrevCamera.Front, LastCamera.Front, static_cast<double>(A)).GetSafeNormal();
    DrawnCamera.Up = FMath::Lerp(PrevCamera.Up, LastCamera.Up, static_cast<double>(A)).GetSafeNormal();
    DrawnCamera.Fov = FMath::Lerp(PrevCamera.Fov, LastCamera.Fov, A);
    // ADR 0164: the poses on the game thread, the skinning of every section of every instance
    // on worker threads (each writes only its own section's buffers; the vertices are the same
    // as one thread's), then the uploads on the game thread. It was 1.4 ms of game thread per
    // drawn frame for the six objects of a cutscene.
    struct FJob
    {
        int32 Instance;
        int32 Section;
    };
    TArray<FJob, TInlineAllocator<64>> Jobs;
    for (int32 I = 0; I < Instances.Num(); ++I)
    {
        FInstance& Instance = Instances[I];
        if (Instance.Model && Instance.Rotation.Num() > 0)
        {
            Pose(Instance, A);
            for (int32 S = 0; S < Instance.Model->Sections.Num(); ++S)
            {
                Jobs.Add({I, S});
            }
        }
    }
    TArray<FBox, TInlineAllocator<64>> Bounds;
    Bounds.SetNumUninitialized(Jobs.Num());
    ParallelFor(TEXT("SaCutsceneSkin"), Jobs.Num(), 1, [&](int32 J)
        {
            Bounds[J] = SkinSection(Instances[Jobs[J].Instance], Jobs[J].Section);
        });
    for (int32 J = 0; J < Jobs.Num(); ++J)
    {
        FInstance& Instance = Instances[Jobs[J].Instance];
        const int32 S = Jobs[J].Section;
        // FBox += is a min and max: the same box whatever the order of the sections.
        Instance.Bounds += Bounds[J];
        CSV_CUSTOM_STAT(SaUnreal, ProcSectionsCutscene, 1, ECsvCustomStatOp::Accumulate);
        Instance.Mesh->UpdateMeshSection(S, Instance.SkinPositions[S], Instance.SkinNormals[S], TArray<FVector2D>(),
            Instance.SkinColours[S], TArray<FProcMeshTangent>());
    }
}

bool FSaCutscene::CameraView(FVector& Location, FRotator& Rotation, float& Fov) const
{
    if (!Manager.IsRunning() || !CameraValid)
    {
        return false;
    }
    Location = ToUnreal({static_cast<float>(DrawnCamera.Source.X), static_cast<float>(DrawnCamera.Source.Y),
        static_cast<float>(DrawnCamera.Source.Z)});
    // GTA to Unreal mirrors y, so the rotation is built from the front and up vectors.
    Rotation = FRotationMatrix::MakeFromXZ(FVector(DrawnCamera.Front.X, -DrawnCamera.Front.Y, DrawnCamera.Front.Z),
        FVector(DrawnCamera.Up.X, -DrawnCamera.Up.Y, DrawnCamera.Up.Z)).Rotator();
    Fov = DrawnCamera.Fov;
    return true;
}

void FSaCutscene::Clear()
{
    Manager.DeleteCutsceneData();
    for (FInstance& Instance : Instances)
    {
        // A world in its teardown destroys its actors itself.
        if (Instance.Actor && IsValid(Instance.Actor) && Instance.Actor->GetWorld() &&
            !Instance.Actor->GetWorld()->bIsTearingDown)
        {
            Instance.Actor->Destroy();
        }
    }
    Instances.Reset();
}

void FSaCutscene::AddReferencedObjects(FReferenceCollector& Collector)
{
    for (auto& Pair : Models)
    {
        Collector.AddReferencedObjects(Pair.second.Textures);
    }
    for (FInstance& Instance : Instances)
    {
        Collector.AddReferencedObject(Instance.Actor);
        Collector.AddReferencedObject(Instance.Mesh);
    }
    Collector.AddReferencedObject(Parent);
}
