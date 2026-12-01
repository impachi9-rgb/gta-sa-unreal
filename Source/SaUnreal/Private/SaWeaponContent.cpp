#include "SaWeaponContent.h"
#include "SaHdOverrides.h"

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

struct FGlb
{
    TSharedPtr<FJsonObject> Json;
    TArray<uint8> Binary;
};

bool ReadGlb(const FString& Path, FGlb& Out, FString& Error, bool JsonOnly = false)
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
            if (JsonOnly)
            {
                return true;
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

bool View(const FGlb& Glb, int32 Index, const uint8*& Data, int64& Size)
{
    const auto& Views = Glb.Json->GetArrayField(TEXT("bufferViews"));
    if (!Views.IsValidIndex(Index))
    {
        return false;
    }
    const auto V = Views[Index]->AsObject();
    int64 Offset = 0;
    V->TryGetNumberField(TEXT("byteOffset"), Offset);
    Size = static_cast<int64>(V->GetNumberField(TEXT("byteLength")));
    if (Offset + Size > Glb.Binary.Num())
    {
        return false;
    }
    Data = Glb.Binary.GetData() + Offset;
    return true;
}

// Float or unsigned integer accessor rows (no normalisation, no sparse data).
bool Accessor(const FGlb& Glb, int32 Index, TArray<TArray<double>>& Out)
{
    const auto& Accessors = Glb.Json->GetArrayField(TEXT("accessors"));
    if (!Accessors.IsValidIndex(Index))
    {
        return false;
    }
    const auto A = Accessors[Index]->AsObject();
    const int32 ComponentType = A->GetIntegerField(TEXT("componentType"));
    const int32 Size = ComponentType == 5121 ? 1 : ComponentType == 5123 ? 2 : ComponentType == 5125 || ComponentType == 5126 ? 4 : 0;
    const FString Type = A->GetStringField(TEXT("type"));
    const int32 Width = Type == TEXT("SCALAR") ? 1 : Type == TEXT("VEC2") ? 2 : Type == TEXT("VEC3") ? 3 : Type == TEXT("VEC4") ? 4 : 0;
    if (!Size || !Width || A->HasField(TEXT("sparse")))
    {
        return false;
    }
    const auto V = Glb.Json->GetArrayField(TEXT("bufferViews"))[A->GetIntegerField(TEXT("bufferView"))]->AsObject();
    int32 ViewOffset = 0, AccessorOffset = 0, Stride = 0;
    V->TryGetNumberField(TEXT("byteOffset"), ViewOffset);
    A->TryGetNumberField(TEXT("byteOffset"), AccessorOffset);
    V->TryGetNumberField(TEXT("byteStride"), Stride);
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
            case 5121: Out[K][C] = *P; break;
            case 5123: { uint16 X; FMemory::Memcpy(&X, P, 2); Out[K][C] = X; break; }
            case 5125: { uint32 X; FMemory::Memcpy(&X, P, 4); Out[K][C] = X; break; }
            default: { float X; FMemory::Memcpy(&X, P, 4); Out[K][C] = X; break; }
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

// A node's local transform in glTF axes.
FMatrix44d NodeMatrix(const TSharedPtr<FJsonObject>& Node)
{
    const TArray<TSharedPtr<FJsonValue>>* Values;
    if (Node->TryGetArrayField(TEXT("matrix"), Values) && Values->Num() == 16)
    {
        FMatrix44d M;
        for (int32 I = 0; I < 16; ++I)
        {
            M.M[I / 4][I % 4] = (*Values)[I]->AsNumber(); // glTF column-major = Unreal row vectors
        }
        return M;
    }
    FVector3d T(0), S(1);
    FQuat4d R = FQuat4d::Identity;
    if (Node->TryGetArrayField(TEXT("translation"), Values) && Values->Num() == 3)
    {
        T = FVector3d((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber());
    }
    if (Node->TryGetArrayField(TEXT("rotation"), Values) && Values->Num() == 4)
    {
        R = FQuat4d((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber(), (*Values)[3]->AsNumber());
    }
    if (Node->TryGetArrayField(TEXT("scale"), Values) && Values->Num() == 3)
    {
        S = FVector3d((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber());
    }
    return FTransform3d(R, T, S).ToMatrixWithScale();
}

// GTA (x, y, z) = glTF (x, -z, y).
FVector3f Gta(const FVector3d& V)
{
    return FVector3f(static_cast<float>(V.X), static_cast<float>(-V.Z), static_cast<float>(V.Y));
}

bool DecodePng(const uint8* Data, int64 Size, FSaWeaponImage& Out)
{
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
    if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Data, Size) || !Wrapper->GetRaw(ERGBFormat::BGRA, 8, Out.Bgra))
    {
        return false;
    }
    Out.Width = Wrapper->GetWidth();
    Out.Height = Wrapper->GetHeight();
    return true;
}

}

bool SaScanWeaponModels(const FString& WeaponsRoot, TMap<int32, FString>& OutPaths, FString& OutError)
{
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(WeaponsRoot, TEXT("*.glb")), true, false);
    for (const FString& File : Files)
    {
        const FString Path = FPaths::Combine(WeaponsRoot, File);
        FGlb Glb;
        if (!ReadGlb(Path, Glb, OutError, true))
        {
            return false;
        }
        for (const auto& Value : Glb.Json->GetArrayField(TEXT("nodes")))
        {
            if (const auto Data = Gtasa(Value->AsObject()))
            {
                int32 Id = -1;
                if (Data->TryGetNumberField(TEXT("legacyId"), Id) && Id >= 0)
                {
                    OutPaths.Add(Id, Path);
                }
            }
        }
    }
    return true;
}

bool SaLoadWeaponModel(const FString& Path, FSaWeaponModel& OutModel, FString& OutError)
{
    FGlb Glb;
    if (!ReadGlb(Path, Glb, OutError))
    {
        return false;
    }
    OutModel = FSaWeaponModel();
    OutModel.Name = FPaths::GetBaseFilename(Path);
    // PNG images by glTF image index; the DDS duplicates (MSFT_texture_dds) are skipped.
    TMap<int32, int32> ImageOf;
    const auto& Images = Glb.Json->GetArrayField(TEXT("images"));
    for (int32 I = 0; I < Images.Num(); ++I)
    {
        const auto Image = Images[I]->AsObject();
        FString Mime, Name;
        Image->TryGetStringField(TEXT("mimeType"), Mime);
        Image->TryGetStringField(TEXT("name"), Name);
        int32 ViewIndex = -1;
        const uint8* Data = nullptr;
        int64 Size = 0;
        // An image either lives in the glb (bufferView, mimeType) or beside it (a relative uri):
        // the converter shares dictionary textures such as particle.txd's CJ_W_GRAD that way
        // (objects/dynamic/Cylinder.glb, bug 221).
        FString Uri;
        TArray<uint8> External;
        if (Image->TryGetStringField(TEXT("uri"), Uri) && !Uri.StartsWith(TEXT("data:")))
        {
            if (!Uri.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase))
            {
                continue;
            }
            const FString File = FPaths::ConvertRelativePathToFull(FPaths::GetPath(Path), Uri);
            if (!FFileHelper::LoadFileToArray(External, *File))
            {
                OutError = FString::Printf(TEXT("%s: image %s (%s) does not read"), *Path, *Name, *File);
                return false;
            }
            Data = External.GetData();
            Size = External.Num();
        }
        else if (Mime != TEXT("image/png") || !Image->TryGetNumberField(TEXT("bufferView"), ViewIndex) ||
            !View(Glb, ViewIndex, Data, Size))
        {
            continue;
        }
        FSaWeaponImage Decoded;
        if (!DecodePng(Data, Size, Decoded))
        {
            OutError = FString::Printf(TEXT("%s: image %s does not decode"), *Path, *Name);
            return false;
        }
        ImageOf.Add(I, OutModel.Images.Add(MoveTemp(Decoded)));
        if (Name.Equals(OutModel.Name + TEXT("icon"), ESearchCase::IgnoreCase) || Name.EndsWith(TEXT("icon"), ESearchCase::IgnoreCase))
        {
            OutModel.Icon = ImageOf[I];
        }
        if (Name.EndsWith(TEXT("crosshair"), ESearchCase::IgnoreCase))
        {
            OutModel.Crosshair = ImageOf[I];
        }
    }
    // The user's HD icon and scope/viewfinder frame (SaHdOverrides: weapons/<model>/<texture>.png)
    // replace the dictionary's; only the HUD draws these two.
    struct FHdImage { const TCHAR* Suffix; int32* Slot; };
    for (const FHdImage& Hd : {FHdImage{TEXT("icon"), &OutModel.Icon}, FHdImage{TEXT("crosshair"), &OutModel.Crosshair}})
    {
        const TCHAR* Suffix = Hd.Suffix;
        int32* Slot = Hd.Slot;
        const FString HdFile = SaHdOverrides::FindPng(FString(TEXT("weapons/")) + OutModel.Name, Suffix);
        TArray<uint8> Bytes;
        FSaWeaponImage Decoded;
        if (HdFile.IsEmpty() || !FFileHelper::LoadFileToArray(Bytes, *HdFile) || !DecodePng(Bytes.GetData(), Bytes.Num(), Decoded))
        {
            if (!HdFile.IsEmpty())
            {
                UE_LOG(LogSaHd, Warning, TEXT("HD overrides: %s does not decode; the content's image is kept."), *HdFile);
            }
            continue;
        }
        *Slot = OutModel.Images.Add(MoveTemp(Decoded));
        UE_LOG(LogSaHd, Verbose, TEXT("HD overrides: %s for %s."), *HdFile, *OutModel.Name);
    }
    const auto& Textures = Glb.Json->GetArrayField(TEXT("textures"));
    const auto& Materials = Glb.Json->GetArrayField(TEXT("materials"));
    const auto& Meshes = Glb.Json->GetArrayField(TEXT("meshes"));
    const auto& Nodes = Glb.Json->GetArrayField(TEXT("nodes"));
    // World matrices from the scene roots down.
    TArray<FMatrix44d> World;
    World.Init(FMatrix44d::Identity, Nodes.Num());
    TArray<bool> Done;
    Done.Init(false, Nodes.Num());
    TFunction<void(int32, const FMatrix44d&)> Walk = [&](int32 Index, const FMatrix44d& Parent) {
        if (!Nodes.IsValidIndex(Index) || Done[Index])
        {
            return;
        }
        Done[Index] = true;
        const auto Node = Nodes[Index]->AsObject();
        World[Index] = NodeMatrix(Node) * Parent;
        const TArray<TSharedPtr<FJsonValue>>* Children;
        if (Node->TryGetArrayField(TEXT("children"), Children))
        {
            for (const auto& Child : *Children)
            {
                Walk(static_cast<int32>(Child->AsNumber()), World[Index]);
            }
        }
    };
    TSet<int32> IsChild;
    for (const auto& Value : Nodes)
    {
        const TArray<TSharedPtr<FJsonValue>>* Children;
        if (Value->AsObject()->TryGetArrayField(TEXT("children"), Children))
        {
            for (const auto& Child : *Children)
            {
                IsChild.Add(static_cast<int32>(Child->AsNumber()));
            }
        }
    }
    for (int32 I = 0; I < Nodes.Num(); ++I)
    {
        if (!IsChild.Contains(I))
        {
            Walk(I, FMatrix44d::Identity);
        }
    }
    for (int32 I = 0; I < Nodes.Num(); ++I)
    {
        const auto Node = Nodes[I]->AsObject();
        FString NodeName;
        Node->TryGetStringField(TEXT("name"), NodeName);
        bool Flash = NodeName.Equals(TEXT("gunflash"), ESearchCase::IgnoreCase);
        if (const auto Data = Gtasa(Node))
        {
            FString Role;
            if (Data->TryGetStringField(TEXT("role"), Role) && Role == TEXT("muzzleFlash"))
            {
                Flash = true;
            }
            int32 Id = -1;
            if (Data->TryGetNumberField(TEXT("legacyId"), Id))
            {
                OutModel.ModelId = Id;
            }
            // The model's collision record (its .col file's bounding box), when the converter
            // found one: CBaseModelInfo::m_pColModel's box.
            const TSharedPtr<FJsonObject>* Bounds;
            const TArray<TSharedPtr<FJsonValue>>* Min;
            const TArray<TSharedPtr<FJsonValue>>* Max;
            if (Data->TryGetObjectField(TEXT("collisionBounds"), Bounds) &&
                (*Bounds)->TryGetArrayField(TEXT("min"), Min) && (*Bounds)->TryGetArrayField(TEXT("max"), Max) &&
                Min->Num() == 3 && Max->Num() == 3)
            {
                OutModel.bHasColBounds = true;
                OutModel.ColMin = FVector3f((*Min)[0]->AsNumber(), (*Min)[1]->AsNumber(), (*Min)[2]->AsNumber());
                OutModel.ColMax = FVector3f((*Max)[0]->AsNumber(), (*Max)[1]->AsNumber(), (*Max)[2]->AsNumber());
            }
        }
        int32 MeshIndex = -1;
        if (!Node->TryGetNumberField(TEXT("mesh"), MeshIndex) || !Meshes.IsValidIndex(MeshIndex))
        {
            continue;
        }
        for (const auto& PrimitiveValue : Meshes[MeshIndex]->AsObject()->GetArrayField(TEXT("primitives")))
        {
            const auto Primitive = PrimitiveValue->AsObject();
            const auto Attributes = Primitive->GetObjectField(TEXT("attributes"));
            TArray<TArray<double>> Positions, Normals, Uvs, Indices, Colours;
            int32 Mode = 4, IndicesAccessor = -1;
            Primitive->TryGetNumberField(TEXT("mode"), Mode);
            if (!Accessor(Glb, Attributes->GetIntegerField(TEXT("POSITION")), Positions) ||
                (Attributes->HasField(TEXT("NORMAL")) && !Accessor(Glb, Attributes->GetIntegerField(TEXT("NORMAL")), Normals)) ||
                (Attributes->HasField(TEXT("TEXCOORD_0")) && !Accessor(Glb, Attributes->GetIntegerField(TEXT("TEXCOORD_0")), Uvs)) ||
                (Primitive->TryGetNumberField(TEXT("indices"), IndicesAccessor) && !Accessor(Glb, IndicesAccessor, Indices)) ||
                (Attributes->HasField(TEXT("COLOR_0")) && !Accessor(Glb, Attributes->GetIntegerField(TEXT("COLOR_0")), Colours)))
            {
                OutError = FString::Printf(TEXT("%s: unreadable primitive of %s"), *Path, *NodeName);
                return false;
            }
            FSaWeaponPart Part;
            Part.Node = NodeName;
            Part.GunFlash = Flash;
            const FMatrix44d& M = World[I];
            {
                // Gta() is (x, -z, y), a rotation; its inverse takes a GTA axis back to glTF.
                const auto Axis = [&M](const FVector3d& GtaAxis) {
                    return FVector(Gta(M.TransformVector(FVector3d(GtaAxis.X, GtaAxis.Z, -GtaAxis.Y))));
                };
                const FVector Origin(Gta(M.TransformPosition(FVector3d::ZeroVector)));
                const FMatrix Frame(Axis(FVector3d(1, 0, 0)), Axis(FVector3d(0, 1, 0)), Axis(FVector3d(0, 0, 1)), Origin);
                Part.NodeToClump = FTransform(Frame);
            }
            for (int32 V = 0; V < Positions.Num(); ++V)
            {
                Part.Positions.Add(Gta(M.TransformPosition(FVector3d(Positions[V][0], Positions[V][1], Positions[V][2]))));
                Part.Normals.Add(Normals.IsValidIndex(V)
                    ? Gta(M.TransformVector(FVector3d(Normals[V][0], Normals[V][1], Normals[V][2])).GetSafeNormal())
                    : FVector3f(0, 0, 1));
                Part.Uvs.Add(Uvs.IsValidIndex(V) ? FVector2f(Uvs[V][0], Uvs[V][1]) : FVector2f(0, 0));
            }
            if (Colours.Num() == Positions.Num())
            {
                // Normalised unsigned byte or short, or float (glTF 3.6.2.2); linear to sRGB bytes.
                const int32 ColourType = Glb.Json->GetArrayField(TEXT("accessors"))[Attributes->GetIntegerField(TEXT("COLOR_0"))]
                    ->AsObject()->GetIntegerField(TEXT("componentType"));
                const double Scale = ColourType == 5121 ? 1.0 / 255.0 : ColourType == 5123 ? 1.0 / 65535.0 : 1.0;
                for (const TArray<double>& Row : Colours)
                {
                    const FLinearColor Linear(Row[0] * Scale, Row[1] * Scale, Row[2] * Scale,
                        Row.Num() > 3 ? Row[3] * Scale : 1.0);
                    Part.Prelit.Add(Linear.ToFColor(true));
                }
            }
            TArray<int32> Order;
            if (Indices.Num())
            {
                for (const auto& Row : Indices)
                {
                    Order.Add(static_cast<int32>(Row[0]));
                }
            }
            else
            {
                for (int32 V = 0; V < Positions.Num(); ++V)
                {
                    Order.Add(V);
                }
            }
            const auto AddTriangle = [&](int32 A, int32 B, int32 C) {
                if (A != B && B != C && A != C && Part.Positions.IsValidIndex(A) && Part.Positions.IsValidIndex(B) &&
                    Part.Positions.IsValidIndex(C))
                {
                    Part.Triangles.Append({A, B, C});
                }
            };
            if (Mode == 5)
            {
                for (int32 K = 0; K + 2 < Order.Num(); ++K)
                {
                    if (K % 2 == 0)
                    {
                        AddTriangle(Order[K], Order[K + 1], Order[K + 2]);
                    }
                    else
                    {
                        AddTriangle(Order[K + 1], Order[K], Order[K + 2]);
                    }
                }
            }
            else if (Mode == 4)
            {
                for (int32 K = 0; K + 2 < Order.Num(); K += 3)
                {
                    AddTriangle(Order[K], Order[K + 1], Order[K + 2]);
                }
            }
            int32 MaterialIndex = -1;
            if (Primitive->TryGetNumberField(TEXT("material"), MaterialIndex) && Materials.IsValidIndex(MaterialIndex))
            {
                const auto Material = Materials[MaterialIndex]->AsObject();
                FString AlphaMode;
                Part.Blend = Material->TryGetStringField(TEXT("alphaMode"), AlphaMode) && AlphaMode == TEXT("BLEND");
                const TSharedPtr<FJsonObject>* Pbr;
                const TSharedPtr<FJsonObject>* Base;
                int32 TextureIndex = -1, Source = -1;
                if (Material->TryGetObjectField(TEXT("pbrMetallicRoughness"), Pbr) &&
                    (*Pbr)->TryGetObjectField(TEXT("baseColorTexture"), Base) &&
                    (*Base)->TryGetNumberField(TEXT("index"), TextureIndex) && Textures.IsValidIndex(TextureIndex) &&
                    Textures[TextureIndex]->AsObject()->TryGetNumberField(TEXT("source"), Source) && ImageOf.Contains(Source))
                {
                    Part.Image = ImageOf[Source];
                }
            }
            OutModel.Parts.Add(MoveTemp(Part));
        }
    }
    return true;
}
