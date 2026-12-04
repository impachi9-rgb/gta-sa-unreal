#include "SaVehicleContent.h"
#include "SaScenarioSequence.h"

#include "SaGlb.h"
#include "StencilShadows.h"
#include "SurfaceInfos.h"
#include "VehicleComponents.h"

#include "Algo/Reverse.h"

#include <span>
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/ScopeLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaVehicleContent, Log, All);

namespace {

// The image of a glb's uri: the shared vehicle textures under textures/shared/vehicle (the
// converted MODELS\GENERIC\VEHICLE.TXD). CVehicleModelInfo::SetupCommonData (0x5B8F00) loads
// vehicle.txd once at start and keeps a reference to it for the whole game, so each car model
// finds the same textures; here each file is read once per process (any thread) and kept, instead
// of again for every model the traffic streams in (bug 348: tyres, grille and paint of traffic
// cars drawn white, no env map). A read that fails is not kept: it says so, and the next model
// reads the file again.
bool ReadUriImage(const FString& File, TArray<uint8>& Out)
{
    static FCriticalSection Lock; // per-process: guards Kept
    static TMap<FString, TArray<uint8>> Kept; // per-process: files of the read-only content
    const FString Key = FPaths::ConvertRelativePathToFull(File);
    {
        FScopeLock Guard(&Lock);
        if (const TArray<uint8>* Found = Kept.Find(Key))
        {
            Out = *Found;
            return true;
        }
    }
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *Key, FILEREAD_Silent) || Bytes.IsEmpty())
    {
        UE_LOG(LogSaVehicleContent, Warning, TEXT("Vehicle: cannot read the texture file %s (error %u); its materials are "
            "drawn without it."), *Key, FPlatformMisc::GetLastError());
        Out.Reset();
        return false;
    }
    {
        FScopeLock Guard(&Lock);
        Kept.FindOrAdd(Key) = Bytes;
    }
    Out = MoveTemp(Bytes);
    return true;
}

// GTA (x, y, z) = glTF (x, -z, y).
sa::Vector3 Gta(const FVector& V)
{
    return {static_cast<float>(V.X), static_cast<float>(-V.Z), static_cast<float>(V.Y)};
}

// A glTF row-vector matrix (rows: images of the glTF axes, then the position) in GTA axes:
// the GTA x axis is glTF x, GTA y is glTF -z, GTA z is glTF y.
sa::Matrix GtaMatrix(const FMatrix& M)
{
    const auto Row = [&M](int32 R) { return FVector(M.M[R][0], M.M[R][1], M.M[R][2]); };
    sa::Matrix Out;
    Out.right = Gta(Row(0));
    const sa::Vector3 Z = Gta(Row(2));
    Out.forward = {-Z.x, -Z.y, -Z.z};
    Out.up = Gta(Row(1));
    Out.position = Gta(Row(3));
    return Out;
}

sa::Vector3 Vec(const TArray<TSharedPtr<FJsonValue>>& Values)
{
    return {static_cast<float>(Values[0]->AsNumber()), static_cast<float>(Values[1]->AsNumber()),
        static_cast<float>(Values[2]->AsNumber())};
}

// format.md 11: vehicles light day 15, night 15 by default.
constexpr uint8 DefaultLighting = 0xFF;

uint8 Lighting(const TSharedPtr<FJsonObject>& Owner)
{
    const TSharedPtr<FJsonObject>* Light;
    int32 Day = DefaultLighting & 15, Night = DefaultLighting >> 4;
    if (Owner && Owner->TryGetObjectField(TEXT("lighting"), Light))
    {
        (*Light)->TryGetNumberField(TEXT("day"), Day);
        (*Light)->TryGetNumberField(TEXT("night"), Night);
    }
    return static_cast<uint8>((Day & 15) | (Night & 15) << 4);
}

uint8 Surface(const TSharedPtr<FJsonObject>& Owner)
{
    FString Name = TEXT("DEFAULT");
    if (Owner)
    {
        Owner->TryGetStringField(TEXT("surface"), Name);
    }
    return static_cast<uint8>(sa::SurfaceInfos::GetSurfaceIdFromName(TCHAR_TO_UTF8(*Name)));
}

// Triangle lists of a primitive: mode 4 as is, mode 5 strips with alternate windings and
// degenerate triangles dropped.
bool Triangles(const FSaGlb& Glb, const TSharedPtr<FJsonObject>& Primitive, int32 VertexCount, TArray<int32>& Out)
{
    int32 Mode = 4;
    Primitive->TryGetNumberField(TEXT("mode"), Mode);
    TArray<int32> Indices;
    int32 IndexAccessor;
    if (Primitive->TryGetNumberField(TEXT("indices"), IndexAccessor))
    {
        TArray<TArray<double>> Rows;
        if (!SaGlbAccessor(Glb, IndexAccessor, Rows))
        {
            return false;
        }
        for (const auto& Row : Rows)
        {
            Indices.Add(static_cast<int32>(Row[0]));
        }
    }
    else
    {
        for (int32 I = 0; I < VertexCount; ++I)
        {
            Indices.Add(I);
        }
    }
    if (Mode == 4)
    {
        Out.Append(Indices.GetData(), Indices.Num() - Indices.Num() % 3);
        return true;
    }
    if (Mode != 5)
    {
        return false;
    }
    for (int32 I = 0; I + 2 < Indices.Num(); ++I)
    {
        int32 A = Indices[I], B = Indices[I + 1];
        const int32 C = Indices[I + 2];
        if (I & 1)
        {
            Swap(A, B);
        }
        if (A != B && B != C && A != C)
        {
            Out.Append({A, B, C});
        }
    }
    return true;
}

}

bool SaLoadVehicleModel(const FString& Path, FSaVehicleModel& Out, FString& Error)
{
    FSaGlb Glb;
    if (!SaReadGlb(Path, Glb, Error))
    {
        return false;
    }
    Out = FSaVehicleModel();
    Out.Name = FPaths::GetBaseFilename(Path);
    const auto& Nodes = Glb.Json->GetArrayField(TEXT("nodes"));
    int32 Root = INDEX_NONE;
    for (int32 I = 0; I < Nodes.Num() && Root == INDEX_NONE; ++I)
    {
        FString Role;
        if (const auto Data = SaGlbGtasa(Nodes[I]->AsObject()); Data && Data->TryGetStringField(TEXT("role"), Role) && Role == TEXT("root"))
        {
            Root = I;
        }
    }
    if (Root == INDEX_NONE)
    {
        Error = Path + TEXT(": no root node");
        return false;
    }
    const auto Data = SaGlbGtasa(Nodes[Root]->AsObject());
    FString VehicleType;
    Data->TryGetStringField(TEXT("vehicleType"), VehicleType);
    Out.IsBike = VehicleType == TEXT("bike") || VehicleType == TEXT("bmx");
    Out.Heli = VehicleType == TEXT("heli");
    Out.Plane = VehicleType == TEXT("plane");
    Out.Boat = VehicleType == TEXT("boat");
    Out.Train = VehicleType == TEXT("train");
    Out.MonsterTruck = VehicleType == TEXT("monsterTruck") && !FParse::Param(SaCommandLine(), TEXT("SaNoMonsterTruckAsCar"));
    Out.Quad = VehicleType == TEXT("quad");
    if (VehicleType != TEXT("automobile") && !Out.MonsterTruck && !Out.Quad && !Out.IsBike && !Out.Boat && !Out.Train && !Out.Heli && !Out.Plane)
    {
        Error = Path + TEXT(": only automobiles, quads, bikes, helicopters, planes and boats are driven (") + VehicleType + TEXT(")");
        return false;
    }
    Out.Bike.bmx = VehicleType == TEXT("bmx");
    Out.Setup.modelId = Data->GetIntegerField(TEXT("legacyId"));
    Data->TryGetStringField(TEXT("gameName"), Out.GameName);
    Data->TryGetStringField(TEXT("animationBlock"), Out.AnimationBlock);
    const auto Handling = Data->GetObjectField(TEXT("handling"));
    Out.HandlingName = Handling->GetStringField(TEXT("legacyName"));
    Handling->TryGetNumberField(TEXT("animGroup"), Out.AnimGroup);
    const TSharedPtr<FJsonObject>* Wheels = nullptr;
    if (Data->TryGetObjectField(TEXT("wheels"), Wheels))
    {
        Out.Setup.wheelSizeFront = static_cast<float>((*Wheels)->GetNumberField(TEXT("scaleFront")));
        Out.Setup.wheelSizeRear = static_cast<float>((*Wheels)->GetNumberField(TEXT("scaleRear")));
        double SteerAngle = 0.0;
        (*Wheels)->TryGetNumberField(TEXT("bikeSteerAngle"), SteerAngle);
        Out.Bike.bikeSteerAngle = static_cast<float>(SteerAngle);
    }
    Out.Bike.wheelSizeFront = Out.Setup.wheelSizeFront;
    Out.Bike.wheelSizeRear = Out.Setup.wheelSizeRear;
    Out.Bike.modelId = Out.Setup.modelId;
    Out.Bike.animGroup = Out.AnimGroup;
    const TArray<TSharedPtr<FJsonValue>>* Colours;
    if (Data->TryGetArrayField(TEXT("colors"), Colours))
    {
        for (const auto& Pair : *Colours)
        {
            const auto& Values = Pair->AsArray();
            if (Values.Num() >= 2)
            {
                Out.Colours.Add({static_cast<int32>(Values[0]->AsNumber()), static_cast<int32>(Values[1]->AsNumber())});
            }
        }
    }
    // extraRules back into the comprules word (format.md 4.2): rule A in bits 12-15 with its
    // extras in bits 0-11, rule B in bits 28-31 with its extras in bits 16-27, each extra a
    // zero-based nibble, the unused nibbles 0xF.
    const TArray<TSharedPtr<FJsonValue>>* ExtraRules;
    if (Data->TryGetArrayField(TEXT("extraRules"), ExtraRules))
    {
        static const TCHAR* RuleNames[] = {TEXT("always"), TEXT("onlyWhenRaining"), TEXT("maybeHide"), TEXT("fullRandom")};
        uint32 Shift = 0;
        for (const auto& Item : *ExtraRules)
        {
            const auto Rule = Item->AsObject();
            FString RuleName;
            Rule->TryGetStringField(TEXT("rule"), RuleName);
            int32 RuleNumber = 0;
            for (int32 R = 0; R < 4; ++R)
            {
                RuleNumber = RuleName == RuleNames[R] ? R + 1 : RuleNumber;
            }
            const TArray<TSharedPtr<FJsonValue>>* RuleExtras = nullptr;
            Rule->TryGetArrayField(TEXT("extras"), RuleExtras);
            if (RuleNumber == 0 || Shift > 16 || (RuleExtras && RuleExtras->Num() > 3))
            {
                Error = Path + TEXT(": unusable extraRules entry");
                return false;
            }
            uint32 Half = static_cast<uint32>(RuleNumber) << 12;
            for (int32 N = 0; N < 3; ++N)
            {
                const uint32 Extra = RuleExtras && N < RuleExtras->Num()
                    ? static_cast<uint32>((*RuleExtras)[N]->AsNumber()) - 1u : 0xFu;
                Half |= (Extra & 0xFu) << (N * 4);
            }
            Out.CompRules |= Half << Shift;
            Shift += 16;
        }
    }

    // Materials: base colour texture (an external PNG beside the file or one in the buffer),
    // factor, paint slot, blend mode.
    const auto& Materials = Glb.Json->GetArrayField(TEXT("materials"));
    const TArray<TSharedPtr<FJsonValue>>* Textures = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Images = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Samplers = nullptr;
    Glb.Json->TryGetArrayField(TEXT("textures"), Textures);
    Glb.Json->TryGetArrayField(TEXT("images"), Images);
    Glb.Json->TryGetArrayField(TEXT("samplers"), Samplers);
    for (const auto& Value : Materials)
    {
        const auto Material = Value->AsObject();
        FSaVehicleMaterial M;
        Material->TryGetStringField(TEXT("name"), M.Name);
        FString AlphaMode;
        M.Blend = Material->TryGetStringField(TEXT("alphaMode"), AlphaMode) && AlphaMode == TEXT("BLEND");
        const TSharedPtr<FJsonObject>* Pbr;
        if (Material->TryGetObjectField(TEXT("pbrMetallicRoughness"), Pbr))
        {
            const TArray<TSharedPtr<FJsonValue>>* Factor;
            if ((*Pbr)->TryGetArrayField(TEXT("baseColorFactor"), Factor) && Factor->Num() == 4)
            {
                M.Factor = FLinearColor((*Factor)[0]->AsNumber(), (*Factor)[1]->AsNumber(), (*Factor)[2]->AsNumber(),
                    (*Factor)[3]->AsNumber());
            }
            const TSharedPtr<FJsonObject>* TextureInfo;
            if ((*Pbr)->TryGetObjectField(TEXT("baseColorTexture"), TextureInfo) && Textures && Images)
            {
                const auto Texture = (*Textures)[(*TextureInfo)->GetIntegerField(TEXT("index"))]->AsObject();
                const auto Image = (*Images)[Texture->GetIntegerField(TEXT("source"))]->AsObject();
                Image->TryGetStringField(TEXT("name"), M.TextureName);
                FString Uri;
                int32 View;
                if (Image->TryGetStringField(TEXT("uri"), Uri))
                {
                    ReadUriImage(FPaths::Combine(FPaths::GetPath(Path), Uri), M.Png);
                }
                else if (Image->TryGetNumberField(TEXT("bufferView"), View))
                {
                    SaGlbBufferView(Glb, View, M.Png);
                }
                int32 Sampler;
                if (Samplers && Texture->TryGetNumberField(TEXT("sampler"), Sampler) && Samplers->IsValidIndex(Sampler))
                {
                    int32 Mag = 9729;
                    (*Samplers)[Sampler]->AsObject()->TryGetNumberField(TEXT("magFilter"), Mag);
                    M.NearestFilter = Mag == 9728;
                }
            }
        }
        FString Paint;
        const auto Extras = SaGlbGtasa(Material);
        if (Extras && Extras->TryGetStringField(TEXT("paint"), Paint))
        {
            M.Paint = Paint == TEXT("primary") ? 1 : Paint == TEXT("secondary") ? 2 : Paint == TEXT("tertiary") ? 3 : 4;
        }
        FString Lamp;
        if (Extras && Extras->TryGetStringField(TEXT("light"), Lamp))
        {
            M.Light = Lamp == TEXT("headlightLeft") ? 0 : Lamp == TEXT("headlightRight") ? 1
                : Lamp == TEXT("tailLightLeft") ? 2 : Lamp == TEXT("tailLightRight") ? 3 : -1;
        }
        if (Extras && M.Blend && FMath::IsNearlyEqual(M.Factor.A, 1.f, 0.5f / 255.f))
        {
            // A DXT1 texture keeps one bit of alpha: its texels are fully opaque or fully clear.
            const TSharedPtr<FJsonObject>* Hints;
            const TSharedPtr<FJsonObject>* BaseHint;
            FString Raster;
            M.BinaryAlpha = Extras->TryGetObjectField(TEXT("textureHints"), Hints) &&
                (*Hints)->TryGetObjectField(TEXT("baseColor"), BaseHint) &&
                (*BaseHint)->TryGetStringField(TEXT("rasterFormat"), Raster) && Raster == TEXT("DXT1");
        }
        if (Extras)
        {
            const TSharedPtr<FJsonObject>* Surface;
            Extras->TryGetBoolField(TEXT("dirt"), M.Dirt);
            if (Extras->TryGetObjectField(TEXT("surfaceProperties"), Surface))
            {
                (*Surface)->TryGetNumberField(TEXT("ambient"), M.SurfaceAmbient);
                (*Surface)->TryGetNumberField(TEXT("diffuse"), M.SurfaceDiffuse);
            }
            // The env map plugin's values (format.md 6.4): envMap, or reflection on a material
            // without an env map; the game's defaults are scale 1, transScale 1, shininess 1.
            const TSharedPtr<FJsonObject>* Env = nullptr;
            const bool HasEnvMap = Extras->TryGetObjectField(TEXT("envMap"), Env);
            if (!HasEnvMap)
            {
                Extras->TryGetObjectField(TEXT("reflection"), Env);
            }
            bool Wave = false;
            if (Env)
            {
                float Scale[2] = {1.f, 1.f}, Trans[2] = {1.f, 1.f}, Shininess = 1.f;
                const auto Pair = [&Env](const TCHAR* Key, float* Out)
                {
                    const TArray<TSharedPtr<FJsonValue>>* Values;
                    if ((*Env)->TryGetArrayField(Key, Values) && Values->Num() == 2)
                    {
                        Out[0] = static_cast<float>((*Values)[0]->AsNumber());
                        Out[1] = static_cast<float>((*Values)[1]->AsNumber());
                    }
                };
                Pair(TEXT("scale"), Scale);
                Pair(TEXT("transScale"), Trans);
                (*Env)->TryGetNumberField(TEXT("shininess"), Shininess);
                M.Env = sa::PackCarEnvMapMaterial(Scale[0], Scale[1], Trans[0], Trans[1], Shininess);
                FString Mode, Texture;
                (*Env)->TryGetStringField(TEXT("mode"), Mode);
                // The executable tells the wave by the texture name's first letter 'x'; the
                // converter stores that as the mode.
                Wave = Mode == TEXT("wave");
                if (HasEnvMap && (*Env)->TryGetStringField(TEXT("texture"), Texture) && !Texture.IsEmpty())
                {
                    // An image of the glb by name, else a file by uri beside the glb.
                    bool Found = false;
                    if (Images)
                    {
                        for (const auto& ImageValue : *Images)
                        {
                            const auto Image = ImageValue->AsObject();
                            FString Name, Uri;
                            int32 View;
                            if (!Image->TryGetStringField(TEXT("name"), Name) || Name != Texture)
                            {
                                continue;
                            }
                            Found = true;
                            if (Image->TryGetStringField(TEXT("uri"), Uri))
                            {
                                M.EnvTexture = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::GetPath(Path), Uri));
                            }
                            else if (Image->TryGetNumberField(TEXT("bufferView"), View))
                            {
                                M.EnvTexture = Path + TEXT("#") + Name;
                                SaGlbBufferView(Glb, View, M.EnvPng);
                            }
                            break;
                        }
                    }
                    if (!Found)
                    {
                        M.EnvTexture = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::GetPath(Path), Texture));
                    }
                }
            }
            const TSharedPtr<FJsonObject>* Specular;
            bool SpecularTexture = false;
            if (Extras->TryGetObjectField(TEXT("specular"), Specular))
            {
                FString Texture;
                (*Specular)->TryGetNumberField(TEXT("factor"), M.Specularity);
                SpecularTexture = (*Specular)->TryGetStringField(TEXT("texture"), Texture) && !Texture.IsEmpty();
            }
            M.EnvFlags = sa::CarEnvMapMaterialFlags(M.Env, !M.EnvTexture.IsEmpty(), Wave, M.Specularity, SpecularTexture);
        }
        Out.Materials.Add(MoveTemp(M));
    }

    // Model-space matrices of every node below the root, depth first.
    const auto& Meshes = Glb.Json->GetArrayField(TEXT("meshes"));
    std::vector<sa::VehicleCollisionSphere> Spheres;
    std::vector<sa::VehicleCollisionFace> Faces;
    TMap<FString, sa::Vector3> WheelDummies;
    struct FVisit { int32 Node; FMatrix Model; int32 Frame; };
    TArray<FVisit> Stack;
    FSaVehicleFrame Chassis;
    Chassis.Name = TEXT("chassis");
    Out.Frames.Add(Chassis);
    const auto AddMesh = [&](int32 MeshIndex, const FMatrix& Model, int32 FrameIndex) -> bool
    {
        const FSaVehicleFrame& Frame = Out.Frames[FrameIndex];
        // Mesh space to the frame: inverse(frame rest) * mesh model matrix, in GTA axes.
        const sa::Matrix Local = sa::Multiply(sa::Invert(Frame.Rest), GtaMatrix(Model));
        for (const auto& PrimitiveValue : Meshes[MeshIndex]->AsObject()->GetArrayField(TEXT("primitives")))
        {
            const auto Primitive = PrimitiveValue->AsObject();
            const auto Attributes = Primitive->GetObjectField(TEXT("attributes"));
            TArray<TArray<double>> Positions, Normals, Uvs, Uvs1;
            if (!SaGlbAccessor(Glb, Attributes->GetIntegerField(TEXT("POSITION")), Positions))
            {
                return false;
            }
            int32 Accessor;
            if (Attributes->TryGetNumberField(TEXT("NORMAL"), Accessor))
            {
                SaGlbAccessor(Glb, Accessor, Normals);
            }
            if (Attributes->TryGetNumberField(TEXT("TEXCOORD_0"), Accessor))
            {
                SaGlbAccessor(Glb, Accessor, Uvs);
            }
            if (Attributes->TryGetNumberField(TEXT("TEXCOORD_1"), Accessor))
            {
                SaGlbAccessor(Glb, Accessor, Uvs1);
            }
            FSaVehicleMesh Mesh;
            Primitive->TryGetNumberField(TEXT("material"), Mesh.Material);
            for (int32 V = 0; V < Positions.Num(); ++V)
            {
                const sa::Vector3 P = sa::TransformPoint(Local, Gta(FVector(Positions[V][0], Positions[V][1], Positions[V][2])));
                Mesh.Positions.Add(FVector3f(P.x, P.y, P.z));
                sa::Vector3 N{0.f, 0.f, 1.f};
                if (Normals.IsValidIndex(V))
                {
                    N = sa::Multiply3x3(Local, Gta(FVector(Normals[V][0], Normals[V][1], Normals[V][2])));
                }
                Mesh.Normals.Add(FVector3f(N.x, N.y, N.z).GetSafeNormal());
                Mesh.Uvs.Add(Uvs.IsValidIndex(V) ? FVector2f(Uvs[V][0], Uvs[V][1]) : FVector2f::ZeroVector);
                if (!Uvs1.IsEmpty())
                {
                    Mesh.Uvs1.Add(Uvs1.IsValidIndex(V) ? FVector2f(Uvs1[V][0], Uvs1[V][1]) : FVector2f::ZeroVector);
                }
            }
            if (!Triangles(Glb, Primitive, Positions.Num(), Mesh.Triangles))
            {
                return false;
            }
            Out.Frames[FrameIndex].Meshes.Add(MoveTemp(Mesh));
        }
        return true;
    };
    const auto AddCollisionMesh = [&](int32 MeshIndex, const FMatrix& Model, const TSharedPtr<FJsonObject>& Shape) -> bool
    {
        // Corners are transformed in double and rounded once, as tools/vehicle_glb.py does.
        TArray<TArray<sa::VehicleCollisionFace>> Primitives;
        for (const auto& PrimitiveValue : Meshes[MeshIndex]->AsObject()->GetArrayField(TEXT("primitives")))
        {
            const auto Primitive = PrimitiveValue->AsObject();
            const auto Material = SaGlbGtasa(Materials[Primitive->GetIntegerField(TEXT("material"))]->AsObject());
            TArray<TArray<double>> Positions;
            TArray<int32> Indices;
            if (!SaGlbAccessor(Glb, Primitive->GetObjectField(TEXT("attributes"))->GetIntegerField(TEXT("POSITION")), Positions) ||
                !Triangles(Glb, Primitive, Positions.Num(), Indices))
            {
                return false;
            }
            TArray<sa::VehicleCollisionFace>& List = Primitives.AddDefaulted_GetRef();
            for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
            {
                sa::VehicleCollisionFace Face;
                for (int32 C = 0; C < 3; ++C)
                {
                    const auto& P = Positions[Indices[I + C]];
                    Face.corners[C] = Gta(Model.TransformPosition(FVector(P[0], P[1], P[2])));
                }
                Face.material = Surface(Material);
                Face.lighting = Lighting(Material);
                List.Add(Face);
            }
        }
        // faceOrder: [primitive, count] runs; without it the primitives in order.
        TArray<int32> Taken;
        Taken.Init(0, Primitives.Num());
        const TArray<TSharedPtr<FJsonValue>>* Order;
        if (Shape->TryGetArrayField(TEXT("faceOrder"), Order))
        {
            for (const auto& Run : *Order)
            {
                const int32 P = static_cast<int32>(Run->AsArray()[0]->AsNumber());
                const int32 Count = static_cast<int32>(Run->AsArray()[1]->AsNumber());
                if (!Primitives.IsValidIndex(P) || Taken[P] + Count > Primitives[P].Num())
                {
                    return false;
                }
                for (int32 K = 0; K < Count; ++K)
                {
                    Faces.push_back(Primitives[P][Taken[P]++]);
                }
            }
        }
        else
        {
            for (const auto& List : Primitives)
            {
                for (const auto& Face : List)
                {
                    Faces.push_back(Face);
                }
            }
        }
        return true;
    };

    // The shadow mesh (docs/notes/stencil-shadows.ru.md): every primitive indexes one POSITION
    // accessor, the record's vertex array, so the indices are the record's; faceOrder restores
    // the record's triangle order. Positions are the int16 / 128 of the file, so * 128 is exact.
    const auto AddShadowMesh = [&](int32 MeshIndex, const FMatrix& Model, const TSharedPtr<FJsonObject>& Shape) -> bool
    {
        int32 PositionAccessor = INDEX_NONE;
        TArray<TArray<sa::ColTriangle>> Primitives;
        for (const auto& PrimitiveValue : Meshes[MeshIndex]->AsObject()->GetArrayField(TEXT("primitives")))
        {
            const auto Primitive = PrimitiveValue->AsObject();
            const int32 Accessor = Primitive->GetObjectField(TEXT("attributes"))->GetIntegerField(TEXT("POSITION"));
            if (PositionAccessor == INDEX_NONE)
            {
                PositionAccessor = Accessor;
                TArray<TArray<double>> Positions;
                if (!SaGlbAccessor(Glb, Accessor, Positions))
                {
                    return false;
                }
                for (const auto& P : Positions)
                {
                    const sa::Vector3 V = Gta(Model.TransformPosition(FVector(P[0], P[1], P[2])));
                    const auto Compress = [](float X) { return static_cast<std::int16_t>(FMath::RoundToInt(X * 128.0f)); };
                    Out.ShadowVertices.push_back({Compress(V.x), Compress(V.y), Compress(V.z)});
                }
            }
            else if (Accessor != PositionAccessor)
            {
                return false;
            }
            TArray<int32> Indices;
            if (!Triangles(Glb, Primitive, static_cast<int32>(Out.ShadowVertices.size()), Indices))
            {
                return false;
            }
            TArray<sa::ColTriangle>& List = Primitives.AddDefaulted_GetRef();
            for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
            {
                List.Add({static_cast<std::uint16_t>(Indices[I]), static_cast<std::uint16_t>(Indices[I + 1]),
                    static_cast<std::uint16_t>(Indices[I + 2])});
            }
        }
        TArray<int32> Taken;
        Taken.Init(0, Primitives.Num());
        const TArray<TSharedPtr<FJsonValue>>* Order;
        if (Shape->TryGetArrayField(TEXT("faceOrder"), Order))
        {
            for (const auto& Run : *Order)
            {
                const int32 P = static_cast<int32>(Run->AsArray()[0]->AsNumber());
                const int32 Count = static_cast<int32>(Run->AsArray()[1]->AsNumber());
                if (!Primitives.IsValidIndex(P) || Taken[P] + Count > Primitives[P].Num())
                {
                    return false;
                }
                for (int32 K = 0; K < Count; ++K)
                {
                    Out.ShadowTriangles.push_back(Primitives[P][Taken[P]++]);
                }
            }
        }
        else
        {
            for (const auto& List : Primitives)
            {
                for (const auto& T : List)
                {
                    Out.ShadowTriangles.push_back(T);
                }
            }
        }
        return true;
    };

    for (const auto& Child : Nodes[Root]->AsObject()->GetArrayField(TEXT("children")))
    {
        Stack.Add({static_cast<int32>(Child->AsNumber()), FMatrix::Identity, 0});
    }
    // Depth first in data order: children are pushed in reverse.
    Algo::Reverse(Stack);
    while (!Stack.IsEmpty())
    {
        const FVisit Visit = Stack.Pop();
        const auto Node = Nodes[Visit.Node]->AsObject();
        const FMatrix Model = SaGlbNodeMatrix(Node) * Visit.Model;
        const auto G = SaGlbGtasa(Node);
        FString Name, Role, Side, State, Lod, DummyName;
        Node->TryGetStringField(TEXT("name"), Name);
        if (G)
        {
            G->TryGetStringField(TEXT("role"), Role);
            G->TryGetStringField(TEXT("side"), Side);
            G->TryGetStringField(TEXT("state"), State);
            G->TryGetStringField(TEXT("lod"), Lod);
            G->TryGetStringField(TEXT("dummy"), DummyName);
            const TSharedPtr<FJsonObject>* Shape;
            if (G->TryGetObjectField(TEXT("collision"), Shape))
            {
                FString Kind, ShapeRole;
                (*Shape)->TryGetStringField(TEXT("shape"), Kind);
                (*Shape)->TryGetStringField(TEXT("role"), ShapeRole);
                if (Kind == TEXT("sphere"))
                {
                    const sa::Matrix M = GtaMatrix(Model);
                    sa::VehicleCollisionSphere Sphere;
                    Sphere.centre = M.position;
                    const float Scale = FVector(Model.M[0][0], Model.M[0][1], Model.M[0][2]).Size();
                    Sphere.radius = static_cast<float>((*Shape)->GetNumberField(TEXT("radius"))) * Scale;
                    int32 Piece = 0, Light = 0;
                    (*Shape)->TryGetNumberField(TEXT("piece"), Piece);
                    (*Shape)->TryGetNumberField(TEXT("light"), Light);
                    Sphere.surface = {Surface(*Shape), static_cast<uint8>(Piece), Lighting(*Shape), static_cast<uint8>(Light)};
                    Spheres.push_back(Sphere);
                }
                else if (Kind == TEXT("box") && Out.Train)
                {
                    // A train's collision is not used (docs/notes/trains.ru.md); its box is skipped.
                }
                else if (Kind == TEXT("box"))
                {
                    Error = Path + TEXT(": collision boxes on vehicles are not read");
                    return false;
                }
                else if (Kind == TEXT("mesh") && ShapeRole == TEXT("shadow"))
                {
                    if (!Out.ShadowTriangles.empty() || !AddShadowMesh(Node->GetIntegerField(TEXT("mesh")), Model, *Shape))
                    {
                        Error = Path + TEXT(": bad shadow mesh ") + Name;
                        return false;
                    }
                    // Bug 289 (a deviation): an open shadow mesh closed, as the world's
                    // (FSaWorldStreamer); -SaStencilExeMeshes keeps it.
                    if (!FParse::Param(SaCommandLine(), TEXT("SaStencilExeMeshes")))
                    {
                        sa::stencil::CloseShadowMeshHoles(Out.ShadowTriangles);
                    }
                }
                else if (Kind == TEXT("mesh") && ShapeRole != TEXT("shadow"))
                {
                    if (!AddCollisionMesh(Node->GetIntegerField(TEXT("mesh")), Model, *Shape))
                    {
                        Error = Path + TEXT(": bad collision mesh ") + Name;
                        return false;
                    }
                }
                continue;
            }
        }
        FString Motion;
        if (G) G->TryGetStringField(TEXT("motion"), Motion);
        // A helicopter keeps its moving rotors: CHeli::Render (sa::heli::Render, 0x6C4400) gives them
        // alpha 0 each drawn frame and the static ones 255 (ASaVehicle::RenderHeliRotors).
        if (Out.Plane && Motion == TEXT("moving") && Role == TEXT("propeller")) continue;
        const bool PlanePart = Out.Plane && (Role == TEXT("propeller") || Role == TEXT("aileron") ||
            Role == TEXT("elevator") || Role == TEXT("rudder") || Role == TEXT("gear"));
        int32 Frame = Visit.Frame;
        // The parts CDamageManager swaps and removes get frames of their own on an automobile.
        const bool Panel = !Out.IsBike && !Out.Boat &&
            (Role == TEXT("bumper") || Role == TEXT("windscreen") || (Role == TEXT("wing") && (Side == TEXT("lf") || Side == TEXT("rf"))));
        // An extra (CVehicleModelInfo::PreprocessHierarchy takes it out of the clump into
        // m_apExtras; CreateInstance clones the chosen ones back onto the chassis, or the root
        // of a trailer, at the extra's own matrix, which is where the model put it).
        int32 ExtraNumber = 0;
        if (Role == TEXT("extra") && G && G->TryGetNumberField(TEXT("index"), ExtraNumber) && ExtraNumber >= 1 && ExtraNumber <= 6)
        {
            FSaVehicleFrame NewFrame;
            NewFrame.Name = Name;
            NewFrame.Parent = Visit.Frame;
            NewFrame.Kind = ESaVehicleFrameKind::Extra;
            NewFrame.ExtraSlot = ExtraNumber; // the number until every extra is known
            NewFrame.Rest = GtaMatrix(Model);
            Frame = Out.Frames.Add(MoveTemp(NewFrame));
        }
        else if (PlanePart || Role == TEXT("wheel") || Role == TEXT("door") || Role == TEXT("bonnet") || Role == TEXT("boot") || Panel ||
            (Out.IsBike && (Role == TEXT("forks") || Role == TEXT("handlebars") ||
                Role == TEXT("chainset") || Role == TEXT("pedal"))) ||
            (Out.Heli && (Role == TEXT("mainRotor") || Role == TEXT("tailRotor"))))
        {
            FSaVehicleFrame NewFrame;
            NewFrame.Name = Name;
            NewFrame.Parent = Visit.Frame;
            NewFrame.Side = Side;
            NewFrame.Kind = Role == TEXT("wheel") ? ESaVehicleFrameKind::Wheel : Role == TEXT("door") ? ESaVehicleFrameKind::Door
                : Role == TEXT("bonnet") ? ESaVehicleFrameKind::Bonnet : Role == TEXT("boot") ? ESaVehicleFrameKind::Boot
                : Role == TEXT("forks") ? ESaVehicleFrameKind::Forks
                : Panel ? ESaVehicleFrameKind::Panel : ESaVehicleFrameKind::Handlebars;
            // eCarNodes (CAutomobile::m_aCarNodes).
            NewFrame.CarNode = Role == TEXT("door") ? (Side == TEXT("rf") ? 8 : Side == TEXT("rr") ? 9 : Side == TEXT("lf") ? 10 : Side == TEXT("lr") ? 11 : INDEX_NONE)
                : Role == TEXT("bumper") ? (Side == TEXT("front") ? 12 : 13) : Role == TEXT("wing") ? (Side == TEXT("rf") ? 14 : 15)
                : Role == TEXT("bonnet") ? 16 : Role == TEXT("boot") ? 17 : Role == TEXT("windscreen") ? 18 : INDEX_NONE;
            if (Role==TEXT("mainRotor")) NewFrame.Kind=ESaVehicleFrameKind::MainRotor;
            if (Role==TEXT("tailRotor")) NewFrame.Kind=ESaVehicleFrameKind::TailRotor;
            if (Out.Heli && (Role==TEXT("mainRotor") || Role==TEXT("tailRotor")))
                NewFrame.HeliRotor=(Motion==TEXT("moving") ? 2 : 0)+(Role==TEXT("tailRotor") ? 1 : 0);
            if (Role==TEXT("propeller")) NewFrame.Kind=ESaVehicleFrameKind::Propeller;
            if (Role==TEXT("aileron")) NewFrame.Kind=ESaVehicleFrameKind::Aileron;
            if (Role==TEXT("elevator")) NewFrame.Kind=ESaVehicleFrameKind::Elevator;
            if (Role==TEXT("rudder")) NewFrame.Kind=ESaVehicleFrameKind::Rudder;
            if (Role==TEXT("gear")) NewFrame.Kind=ESaVehicleFrameKind::Gear;
            if (Role == TEXT("chainset")) NewFrame.Kind = ESaVehicleFrameKind::Chainset;
            if (Role == TEXT("pedal")) NewFrame.Kind = ESaVehicleFrameKind::Pedal;
            NewFrame.Rest = GtaMatrix(Model);
            NewFrame.ParentRest = GtaMatrix(Visit.Model);
            Frame = Out.Frames.Add(MoveTemp(NewFrame));
            const sa::Vector3 At = Out.Frames[Frame].Rest.position;
            if (Role == TEXT("wheel"))
            {
                WheelDummies.Add(Side, At);
                if (Out.IsBike)
                {
                    (Side == TEXT("front") ? Out.Bike.wheelFront : Out.Bike.wheelRear) = At;
                }
            }
            else if (Role == TEXT("forks") && Side == TEXT("front"))
            {
                Out.Bike.forksFront = At;
            }
            else if (Role == TEXT("forks") && Side == TEXT("rear"))
            {
                Out.Bike.forksRear = At;
                Out.Bike.hasForksRear = true;
            }
        }
        if (!Name.IsEmpty() && !Out.NodeRest.Contains(Name))
        {
            Out.NodeRest.Add(Name, GtaMatrix(Model));
        }
        if (Role == TEXT("dummy") && !DummyName.IsEmpty())
        {
            Out.Dummies.Add(DummyName, GtaMatrix(Model).position);
        }
        if (Role == TEXT("upgradeMount"))
        {
            const int32 ParentNode = Out.Frames.IsValidIndex(Visit.Frame) ? Out.Frames[Visit.Frame].CarNode : INDEX_NONE;
            Out.UpgradeMounts.Add(Name.ToLower(), ParentNode == INDEX_NONE ? 1 : ParentNode);
        }
        int32 MeshIndex;
        // A damaged atomic is kept only on a frame the damage manager shows it on.
        const bool Damaged = State == TEXT("damaged");
        if (Node->TryGetNumberField(TEXT("mesh"), MeshIndex) && Lod != TEXT("vlo") &&
            (!Damaged || Out.Frames[Frame].CarNode != INDEX_NONE))
        {
            const int32 First = Out.Frames[Frame].Meshes.Num();
            if (!AddMesh(MeshIndex, Model, Frame))
            {
                Error = Path + TEXT(": bad mesh ") + Name;
                return false;
            }
            for (int32 M = First; M < Out.Frames[Frame].Meshes.Num(); ++M)
            {
                Out.Frames[Frame].Meshes[M].Damaged = Damaged;
            }
        }
        const TArray<TSharedPtr<FJsonValue>>* Children;
        if (Node->TryGetArrayField(TEXT("children"), Children))
        {
            for (int32 C = Children->Num() - 1; C >= 0; --C)
            {
                Stack.Add({static_cast<int32>((*Children)[C]->AsNumber()), Model, Frame});
            }
        }
    }
    // m_apExtras in the order of the frame table ("extra1".."extra6"), the missing ones left out.
    std::array<bool, 6> ExtrasPresent{};
    for (const FSaVehicleFrame& Frame : Out.Frames)
    {
        if (Frame.Kind == ESaVehicleFrameKind::Extra)
        {
            ExtrasPresent[Frame.ExtraSlot - 1] = true;
        }
    }
    for (FSaVehicleFrame& Frame : Out.Frames)
    {
        if (Frame.Kind == ESaVehicleFrameKind::Extra)
        {
            Frame.ExtraSlot = sa::VehicleExtraSlot(ExtrasPresent, Frame.ExtraSlot);
        }
    }
    for (const bool Present : ExtrasPresent)
    {
        Out.NumExtras += Present ? 1 : 0;
    }
    // GetWheelPosn: front left, rear left, front right, rear right.
    const TCHAR* Order[] = {TEXT("lf"), TEXT("lr"), TEXT("rf"), TEXT("rr")};
    for (int32 W = 0; W < 4 && !Out.IsBike; ++W)
    {
        const sa::Vector3* Position = WheelDummies.Find(Order[W]);
        if (!Position && (Out.Boat || Out.Train))
        {
            continue;
        }
        if (!Position)
        {
            Error = Path + TEXT(": wheel dummy ") + Order[W] + TEXT(" is missing");
            return false;
        }
        Out.Setup.wheelPositions[W] = *Position;
    }
    if (const sa::Vector3* Lm = WheelDummies.Find(TEXT("lm")))
    {
        if (const sa::Vector3* Rm = WheelDummies.Find(TEXT("rm")))
        {
            Out.bMiddleWheels = true;
            Out.WheelLeftMiddle = *Lm;
            Out.WheelRightMiddle = *Rm;
        }
    }
    Out.FrontSeat = Out.Dummies.FindRef(TEXT("pedFrontSeat"));
    Out.BackSeat = Out.Dummies.FindRef(TEXT("pedBackSeat"));
    Out.Bike.frontSeat = Out.FrontSeat;
    const auto Bounds = Data->GetObjectField(TEXT("collisionBounds"));
    std::string CoreError;
    if (!sa::BuildVehicleCollision(Vec(Bounds->GetArrayField(TEXT("min"))), Vec(Bounds->GetArrayField(TEXT("max"))),
            Vec(Bounds->GetArrayField(TEXT("center"))), static_cast<float>(Bounds->GetNumberField(TEXT("radius"))), Spheres,
            Faces, Out.Setup.collision, &CoreError))
    {
        Error = Path + TEXT(": ") + UTF8_TO_TCHAR(CoreError.c_str());
        return false;
    }
    Out.Bike.collision = Out.Setup.collision;
    return true;
}

uint8 SaVehicleTextureAlphaReference(const FSaVehicleMaterial& Material)
{
    return Material.Blend && Material.BinaryAlpha ? 140 : 0;
}

void SaDecodeVehicleTextures(FSaVehicleModel& Model, bool bMips)
{
    IImageWrapperModule& Images = FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    for (FSaVehicleMaterial& Material : Model.Materials)
    {
        if (Material.Png.IsEmpty())
        {
            continue;
        }
        const TSharedPtr<IImageWrapper> Png = Images.CreateImageWrapper(EImageFormat::PNG);
        if (Png.IsValid() && Png->SetCompressed(Material.Png.GetData(), Material.Png.Num()) &&
            Png->GetRaw(ERGBFormat::BGRA, 8, Material.Bgra))
        {
            Material.Width = Png->GetWidth();
            Material.Height = Png->GetHeight();
            if (bMips && int64{Material.Bgra.Num()} == int64{Material.Width} * Material.Height * 4)
            {
                Material.Chain = sa::texmips::BuildChain(
                    std::span<const std::uint8_t>(Material.Bgra.GetData(), static_cast<std::size_t>(Material.Bgra.Num())),
                    Material.Width, Material.Height, true, SaVehicleTextureAlphaReference(Material));
            }
        }
    }
}
