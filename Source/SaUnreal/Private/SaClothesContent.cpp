#include "SaClothesContent.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace {

struct FGlbFile
{
    TSharedPtr<FJsonObject> Json;
    TArray<uint8> Binary;
};

bool ReadGlbFile(const FString& Path, FGlbFile& Out, FString& Error)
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

// An accessor's components as stored (no normalisation), one row per element.
bool Accessor(const FGlbFile& Glb, int32 Index, TArray<TArray<double>>& Out)
{
    const auto& Accessors = Glb.Json->GetArrayField(TEXT("accessors"));
    if (!Accessors.IsValidIndex(Index))
    {
        return false;
    }
    const auto A = Accessors[Index]->AsObject();
    bool Normalized = false;
    A->TryGetBoolField(TEXT("normalized"), Normalized);
    if (Normalized || A->HasField(TEXT("sparse")))
    {
        return false;
    }
    const int32 ComponentType = A->GetIntegerField(TEXT("componentType"));
    int32 Size;
    switch (ComponentType)
    {
    case 5120: case 5121: Size = 1; break;
    case 5122: case 5123: Size = 2; break;
    case 5125: case 5126: Size = 4; break;
    default: return false;
    }
    const FString Type = A->GetStringField(TEXT("type"));
    const int32 Width = Type == TEXT("SCALAR") ? 1 : Type == TEXT("VEC2") ? 2 : Type == TEXT("VEC3") ? 3
        : Type == TEXT("VEC4") ? 4 : Type == TEXT("MAT4") ? 16 : 0;
    if (!Width)
    {
        return false;
    }
    const auto View = Glb.Json->GetArrayField(TEXT("bufferViews"))[A->GetIntegerField(TEXT("bufferView"))]->AsObject();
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
    Out.SetNum(Count);
    for (int32 K = 0; K < Count; ++K)
    {
        Out[K].SetNum(Width);
        const uint8* Row = Glb.Binary.GetData() + Start + static_cast<int64>(K) * Stride;
        for (int32 C = 0; C < Width; ++C)
        {
            const uint8* P = Row + C * Size;
            switch (ComponentType)
            {
            case 5120: Out[K][C] = *reinterpret_cast<const int8*>(P); break;
            case 5121: Out[K][C] = *P; break;
            case 5122: { int16 V; FMemory::Memcpy(&V, P, 2); Out[K][C] = V; break; }
            case 5123: { uint16 V; FMemory::Memcpy(&V, P, 2); Out[K][C] = V; break; }
            case 5125: { uint32 V; FMemory::Memcpy(&V, P, 4); Out[K][C] = V; break; }
            default: { float V; FMemory::Memcpy(&V, P, 4); Out[K][C] = V; break; }
            }
        }
    }
    return true;
}

TSharedPtr<FJsonObject> Gtasa(const TSharedPtr<FJsonObject>& Object)
{
    const TSharedPtr<FJsonObject>* Extras;
    const TSharedPtr<FJsonObject>* Data;
    if (Object->TryGetObjectField(TEXT("extras"), Extras) && (*Extras)->TryGetObjectField(TEXT("gtasa"), Data))
    {
        return *Data;
    }
    return nullptr;
}

// GTA (x, y, z) = glTF (x, -z, y).
std::array<float, 3> Gta(const TArray<double>& V)
{
    return {static_cast<float>(V[0]), static_cast<float>(-V[2]), static_cast<float>(V[1])};
}

}

bool SaLoadClothesItem(const FString& Path, sa::ClothesItemModel& OutModel, FString& Error)
{
    FGlbFile Glb;
    if (!ReadGlbFile(Path, Glb, Error))
    {
        return false;
    }
    const auto& Nodes = Glb.Json->GetArrayField(TEXT("nodes"));
    TMap<int32, int32> Parent;
    TMap<FString, int32> Shapes;
    for (int32 Index = 0; Index < Nodes.Num(); ++Index)
    {
        const auto Node = Nodes[Index]->AsObject();
        const TArray<TSharedPtr<FJsonValue>>* Children;
        if (Node->TryGetArrayField(TEXT("children"), Children))
        {
            for (const auto& Child : *Children)
            {
                Parent.Add(static_cast<int32>(Child->AsNumber()), Index);
            }
        }
        FString Shape;
        if (const auto Extras = Gtasa(Node); Extras && Extras->TryGetStringField(TEXT("bodyShape"), Shape))
        {
            Shapes.Add(Shape, Index);
        }
    }
    const auto& Skins = Glb.Json->GetArrayField(TEXT("skins"));
    const auto& Meshes = Glb.Json->GetArrayField(TEXT("meshes"));
    if (!Shapes.Contains(TEXT("normal")) || !Shapes.Contains(TEXT("fat")) || !Shapes.Contains(TEXT("ripped")))
    {
        Error = Path + TEXT(": the normal, fat and ripped shapes are not all there");
        return false;
    }
    // The skeleton: the normal shape's joints, ordered depth first from the single root.
    TArray<int32> Joints;
    for (const auto& J : Skins[Nodes[Shapes[TEXT("normal")]]->AsObject()->GetIntegerField(TEXT("skin"))]->AsObject()->GetArrayField(TEXT("joints")))
    {
        Joints.Add(static_cast<int32>(J->AsNumber()));
    }
    TArray<int32> Parents;
    for (const int32 Joint : Joints)
    {
        int32 Found = -1;
        const int32* P = Parent.Find(Joint);
        while (P && Found < 0)
        {
            Found = Joints.IndexOfByKey(*P);
            P = Parent.Find(*P);
        }
        Parents.Add(Found);
    }
    if (Parents.FilterByPredicate([](int32 V) { return V == -1; }).Num() != 1)
    {
        Error = Path + TEXT(": the joints do not form one tree");
        return false;
    }
    TArray<int32> Order, Stack{Parents.IndexOfByKey(-1)};
    while (Stack.Num())
    {
        const int32 Joint = Stack.Pop();
        Order.Add(Joint);
        for (int32 Child = Parents.Num() - 1; Child >= 0; --Child)
        {
            if (Parents[Child] == Joint)
            {
                Stack.Add(Child);
            }
        }
    }
    TArray<int32> JointNodes;
    for (const int32 J : Order)
    {
        JointNodes.Add(Joints[J]);
        const auto Extras = Gtasa(Nodes[Joints[J]]->AsObject());
        int32 BoneId = -1;
        if (Extras)
        {
            Extras->TryGetNumberField(TEXT("boneId"), BoneId);
        }
        OutModel.nodeBoneIds.push_back(BoneId);
    }
    const TCHAR* ShapeNames[] = {TEXT("normal"), TEXT("fat"), TEXT("ripped")};
    for (int32 S = 0; S < 3; ++S)
    {
        const auto Node = Nodes[Shapes[ShapeNames[S]]]->AsObject();
        TArray<int32> JointToNode;
        for (const auto& J : Skins[Node->GetIntegerField(TEXT("skin"))]->AsObject()->GetArrayField(TEXT("joints")))
        {
            JointToNode.Add(JointNodes.IndexOfByKey(static_cast<int32>(J->AsNumber())));
        }
        sa::ClothesMesh Mesh;
        std::vector<std::array<std::int32_t, 4>> Bones;
        std::vector<std::uint32_t> Ids;
        std::vector<std::array<std::uint32_t, 3>> Triangles;
        TMap<FString, int32> Shared;
        for (const auto& PrimitiveValue : Meshes[Node->GetIntegerField(TEXT("mesh"))]->AsObject()->GetArrayField(TEXT("primitives")))
        {
            const auto Primitive = PrimitiveValue->AsObject();
            int32 Mode = 4;
            Primitive->TryGetNumberField(TEXT("mode"), Mode);
            if (Mode != 4)
            {
                Error = Path + TEXT(": only triangle lists are read");
                return false;
            }
            const auto At = Primitive->GetObjectField(TEXT("attributes"));
            FString Key;
            for (const TCHAR* Name : {TEXT("POSITION"), TEXT("NORMAL"), TEXT("TEXCOORD_0"), TEXT("TEXCOORD_1"),
                     TEXT("JOINTS_0"), TEXT("WEIGHTS_0"), TEXT("_VERTEX_ID")})
            {
                int32 V = -1;
                At->TryGetNumberField(Name, V);
                Key += FString::Printf(TEXT("%d,"), V);
            }
            TArray<TArray<double>> Positions;
            if (!Accessor(Glb, At->GetIntegerField(TEXT("POSITION")), Positions))
            {
                Error = Path + TEXT(": unreadable positions");
                return false;
            }
            const int32 Count = Positions.Num();
            int32 Base;
            if (const int32* Existing = Shared.Find(Key))
            {
                Base = *Existing;
            }
            else
            {
                Base = static_cast<int32>(Mesh.positions.size());
                Shared.Add(Key, Base);
                TArray<TArray<double>> Normals, Uvs, JointRows, Weights, VertexIds;
                if (!Accessor(Glb, At->GetIntegerField(TEXT("NORMAL")), Normals) ||
                    !Accessor(Glb, At->GetIntegerField(TEXT("TEXCOORD_0")), Uvs) ||
                    !Accessor(Glb, At->GetIntegerField(TEXT("JOINTS_0")), JointRows) ||
                    !Accessor(Glb, At->GetIntegerField(TEXT("WEIGHTS_0")), Weights))
                {
                    Error = Path + TEXT(": unreadable vertex attributes");
                    return false;
                }
                for (int32 V = 0; V < Count; ++V)
                {
                    Mesh.positions.push_back(Gta(Positions[V]));
                    Mesh.normals.push_back(Gta(Normals[V]));
                    Mesh.uvs.push_back({static_cast<float>(Uvs[V][0]), static_cast<float>(Uvs[V][1])});
                    Bones.push_back({static_cast<std::int32_t>(JointRows[V][0]), static_cast<std::int32_t>(JointRows[V][1]),
                        static_cast<std::int32_t>(JointRows[V][2]), static_cast<std::int32_t>(JointRows[V][3])});
                    Mesh.weights.push_back({static_cast<float>(Weights[V][0]), static_cast<float>(Weights[V][1]),
                        static_cast<float>(Weights[V][2]), static_cast<float>(Weights[V][3])});
                }
                int32 IdAccessor = -1;
                if (At->TryGetNumberField(TEXT("_VERTEX_ID"), IdAccessor) && Accessor(Glb, IdAccessor, VertexIds))
                {
                    for (const auto& Row : VertexIds)
                    {
                        Ids.push_back(Row[0] >= 0 ? static_cast<std::uint32_t>(Row[0]) : 0xFFFFFFFFu);
                    }
                }
            }
            TArray<uint32> Indices;
            int32 IndexAccessor = -1;
            if (Primitive->TryGetNumberField(TEXT("indices"), IndexAccessor))
            {
                TArray<TArray<double>> Rows;
                if (!Accessor(Glb, IndexAccessor, Rows))
                {
                    Error = Path + TEXT(": unreadable indices");
                    return false;
                }
                for (const auto& Row : Rows)
                {
                    Indices.Add(static_cast<uint32>(Row[0]));
                }
            }
            else
            {
                for (int32 V = 0; V < Count; ++V)
                {
                    Indices.Add(V);
                }
            }
            for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
            {
                if (Indices[I] < static_cast<uint32>(Count) && Indices[I + 1] < static_cast<uint32>(Count) &&
                    Indices[I + 2] < static_cast<uint32>(Count))
                {
                    Triangles.push_back({Base + Indices[I], Base + Indices[I + 1], Base + Indices[I + 2]});
                }
            }
        }
        if (!Ids.empty())
        {
            // Vertex i takes the place of its id; the first of duplicates wins.
            std::uint32_t Total = 0;
            for (const std::uint32_t Id : Ids)
            {
                Total = FMath::Max(Total, Id + 1);
            }
            std::vector<int32> First(Total, -1);
            for (int32 I = 0; I < static_cast<int32>(Ids.size()); ++I)
            {
                if (Ids[I] < Total && First[Ids[I]] < 0)
                {
                    First[Ids[I]] = I;
                }
            }
            sa::ClothesMesh Ordered;
            std::vector<std::array<std::int32_t, 4>> OrderedBones;
            for (const int32 F : First)
            {
                if (F < 0)
                {
                    Error = Path + TEXT(": a _VERTEX_ID is missing");
                    return false;
                }
                Ordered.positions.push_back(Mesh.positions[F]);
                Ordered.normals.push_back(Mesh.normals[F]);
                Ordered.uvs.push_back(Mesh.uvs[F]);
                Ordered.weights.push_back(Mesh.weights[F]);
                OrderedBones.push_back(Bones[F]);
            }
            for (auto& Triangle : Triangles)
            {
                Triangle = {Ids[Triangle[0]], Ids[Triangle[1]], Ids[Triangle[2]]};
            }
            Mesh = std::move(Ordered);
            Bones = std::move(OrderedBones);
        }
        for (const auto& Row : Bones)
        {
            std::array<std::uint8_t, 4> Mapped{};
            for (int32 C = 0; C < 4; ++C)
            {
                Mapped[C] = static_cast<std::uint8_t>(JointToNode.IsValidIndex(Row[C]) ? JointToNode[Row[C]] : 0);
            }
            Mesh.boneIndices.push_back(Mapped);
        }
        for (const auto& Triangle : Triangles)
        {
            Mesh.triangles.push_back({static_cast<std::uint16_t>(Triangle[0]), static_cast<std::uint16_t>(Triangle[1]),
                static_cast<std::uint16_t>(Triangle[2])});
        }
        OutModel.shapes[S] = std::move(Mesh);
    }
    return true;
}

bool SaLoadClothesImage(const FString& Path, sa::ClothesImage& OutImage, FString& Error)
{
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path))
    {
        Error = TEXT("cannot read ") + Path;
        return false;
    }
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    TArray<uint8> Raw;
    if (!Png.IsValid() || !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        Error = TEXT("cannot decode ") + Path;
        return false;
    }
    OutImage.name = TCHAR_TO_UTF8(*FPaths::GetBaseFilename(Path));
    OutImage.width = static_cast<std::uint32_t>(Png->GetWidth());
    OutImage.height = static_cast<std::uint32_t>(Png->GetHeight());
    OutImage.bgra.assign(Raw.GetData(), Raw.GetData() + Raw.Num());
    return true;
}

bool SaLoadClothesLibrary(const FString& ClothesRoot, sa::ClothesLibrary& OutLibrary, int32& OutModels,
                          int32& OutDictionaries, FString& Error)
{
    OutModels = OutDictionaries = 0;
    TArray<FString> Files;
    const FString Models = FPaths::Combine(ClothesRoot, TEXT("models"));
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(Models, TEXT("*.glb")), true, false);
    Files.Sort();
    for (const FString& File : Files)
    {
        sa::ClothesItemModel Model;
        if (!SaLoadClothesItem(FPaths::Combine(Models, File), Model, Error))
        {
            return false;
        }
        OutLibrary.AddModel(TCHAR_TO_UTF8(*FPaths::GetBaseFilename(File)), std::move(Model));
        ++OutModels;
    }
    TArray<FString> Folders;
    const FString Textures = FPaths::Combine(ClothesRoot, TEXT("textures"));
    IFileManager::Get().FindFiles(Folders, *FPaths::Combine(Textures, TEXT("*")), false, true);
    Folders.Sort();
    for (const FString& Folder : Folders)
    {
        TArray<FString> Pngs;
        IFileManager::Get().FindFiles(Pngs, *FPaths::Combine(Textures, Folder, TEXT("*.png")), true, false);
        // RwTexDictionary iteration order: ascending file names (format 8.2).
        Pngs.Sort([](const FString& A, const FString& B) { return FCString::Strcmp(*A, *B) < 0; });
        sa::ClothesTextureDictionary Dictionary;
        for (const FString& Png : Pngs)
        {
            sa::ClothesImage Image;
            if (!SaLoadClothesImage(FPaths::Combine(Textures, Folder, Png), Image, Error))
            {
                return false;
            }
            Dictionary.textures.push_back(std::move(Image));
        }
        OutLibrary.AddDictionary(TCHAR_TO_UTF8(*Folder), std::move(Dictionary));
        ++OutDictionaries;
    }
    return true;
}
