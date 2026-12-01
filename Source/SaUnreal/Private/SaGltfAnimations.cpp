#include "SaGltfAnimations.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace {

struct FGlb
{
    TSharedPtr<FJsonObject> Json;
    TArray<uint8> Binary;
};

bool ReadGlb(const FString& Path, FGlb& Out, FString& Error)
{
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path))
    {
        Error = TEXT("cannot read ") + Path;
        return false;
    }
    if (Bytes.Num() < 20 || FMemory::Memcmp(Bytes.GetData(), "glTF", 4) != 0)
    {
        Error = TEXT("not a GLB: ") + Path;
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
            Error = TEXT("truncated GLB chunk");
            return false;
        }
        const uint8* Data = Bytes.GetData() + Offset + 8;
        if (Type == 0x4E4F534A)
        {
            const FString Text = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Data), Length));
            if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out.Json) || !Out.Json.IsValid())
            {
                Error = TEXT("bad GLB JSON");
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

// Float components of an accessor (FLOAT only, which the animation packages use).
bool Floats(const FGlb& Glb, int32 Index, int32 Width, TArray<float>& Out)
{
    const auto& Accessors = Glb.Json->GetArrayField(TEXT("accessors"));
    if (!Accessors.IsValidIndex(Index))
    {
        return false;
    }
    const auto Accessor = Accessors[Index]->AsObject();
    if (Accessor->GetIntegerField(TEXT("componentType")) != 5126)
    {
        return false;
    }
    const int32 Count = Accessor->GetIntegerField(TEXT("count"));
    const auto View = Glb.Json->GetArrayField(TEXT("bufferViews"))[Accessor->GetIntegerField(TEXT("bufferView"))]->AsObject();
    int32 ViewOffset = 0, AccessorOffset = 0, Stride = 0;
    View->TryGetNumberField(TEXT("byteOffset"), ViewOffset);
    Accessor->TryGetNumberField(TEXT("byteOffset"), AccessorOffset);
    View->TryGetNumberField(TEXT("byteStride"), Stride);
    Stride = Stride ? Stride : Width * 4;
    const int64 Start = static_cast<int64>(ViewOffset) + AccessorOffset;
    if (Start + static_cast<int64>(Count - 1) * Stride + Width * 4 > Glb.Binary.Num())
    {
        return false;
    }
    Out.SetNumUninitialized(Count * Width);
    for (int32 I = 0; I < Count; ++I)
    {
        FMemory::Memcpy(&Out[I * Width], Glb.Binary.GetData() + Start + static_cast<int64>(I) * Stride, Width * 4);
    }
    return true;
}

}

FVector SaGltfToUnreal(const FVector& Gltf)
{
    return FVector(Gltf.X, Gltf.Z, Gltf.Y) * 100.0;
}

FQuat SaGltfToUnreal(const FQuat& Gltf)
{
    return FQuat(-Gltf.X, -Gltf.Z, -Gltf.Y, Gltf.W);
}

namespace {

int32 BoneId(const TSharedPtr<FJsonObject>& Node)
{
    const TSharedPtr<FJsonObject>* Extras;
    const TSharedPtr<FJsonObject>* Gtasa;
    int32 Id = -1;
    if (Node->TryGetObjectField(TEXT("extras"), Extras) && (*Extras)->TryGetObjectField(TEXT("gtasa"), Gtasa))
    {
        (*Gtasa)->TryGetNumberField(TEXT("boneId"), Id);
    }
    return Id;
}

}

bool SaLoadGltfRestPose(const FString& Path, TMap<FString, FTransform>& OutRest, TMap<int32, FString>& OutBoneNodes,
                        FString& OutError)
{
    FGlb Glb;
    if (!ReadGlb(Path, Glb, OutError))
    {
        return false;
    }
    for (const auto& NodeValue : Glb.Json->GetArrayField(TEXT("nodes")))
    {
        const auto Node = NodeValue->AsObject();
        FString Name;
        if (!Node->TryGetStringField(TEXT("name"), Name))
        {
            continue;
        }
        FQuat Rotation = FQuat::Identity;
        FVector Translation = FVector::ZeroVector;
        const TArray<TSharedPtr<FJsonValue>>* Values;
        if (Node->TryGetArrayField(TEXT("matrix"), Values) && Values->Num() == 16)
        {
            // glTF matrices are column-major with column vectors; an FMatrix row is the
            // image of a basis vector, so element [i][j] is the file's value i * 4 + j.
            FMatrix Matrix;
            for (int32 I = 0; I < 16; ++I)
            {
                Matrix.M[I / 4][I % 4] = (*Values)[I]->AsNumber();
            }
            const FTransform Transform(Matrix);
            Rotation = Transform.GetRotation();
            Translation = Transform.GetTranslation();
        }
        else
        {
            if (Node->TryGetArrayField(TEXT("rotation"), Values) && Values->Num() == 4)
            {
                Rotation = FQuat((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber(),
                    (*Values)[3]->AsNumber());
            }
            if (Node->TryGetArrayField(TEXT("translation"), Values) && Values->Num() == 3)
            {
                Translation = FVector((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber());
            }
        }
        OutRest.Add(Name, FTransform(SaGltfToUnreal(Rotation), SaGltfToUnreal(Translation)));
        if (const int32 Id = BoneId(Node); Id >= 0)
        {
            OutBoneNodes.Add(Id, Name);
        }
    }
    return true;
}

namespace {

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

// A stored value is a JSON number or, where a decimal would not round-trip, "0x" and the
// float's bits.
float StoredFloat(const TSharedPtr<FJsonValue>& Value)
{
    FString Text;
    if (Value->TryGetString(Text) && Text.StartsWith(TEXT("0x")))
    {
        const uint32 Bits = static_cast<uint32>(FCString::Strtoui64(*Text + 2, nullptr, 16));
        float Result;
        FMemory::Memcpy(&Result, &Bits, sizeof(Result));
        return Result;
    }
    return static_cast<float>(Value->AsNumber());
}

}

bool SaLoadGltfSkin(const FString& Path, TArray<FSaSkinJoint>& OutJoints, FString& OutError)
{
    FGlb Glb;
    if (!ReadGlb(Path, Glb, OutError))
    {
        return false;
    }
    const TArray<TSharedPtr<FJsonValue>>* Skins;
    if (!Glb.Json->TryGetArrayField(TEXT("skins"), Skins) || Skins->IsEmpty())
    {
        OutError = TEXT("no skin in ") + Path;
        return false;
    }
    const auto Skin = (*Skins)[0]->AsObject();
    const auto& Joints = Skin->GetArrayField(TEXT("joints"));
    const auto& Nodes = Glb.Json->GetArrayField(TEXT("nodes"));
    TArray<float> Matrices;
    if (!Floats(Glb, Skin->GetIntegerField(TEXT("inverseBindMatrices")), 16, Matrices) ||
        Matrices.Num() != Joints.Num() * 16)
    {
        OutError = TEXT("unreadable inverse bind matrices in ") + Path;
        return false;
    }
    for (int32 I = 0; I < Joints.Num(); ++I)
    {
        const auto Node = Nodes[static_cast<int32>(Joints[I]->AsNumber())]->AsObject();
        FSaSkinJoint Joint;
        Joint.Name = Node->GetStringField(TEXT("name"));
        Joint.BoneId = BoneId(Node);
        FMemory::Memcpy(Joint.InverseBind, &Matrices[I * 16], sizeof(Joint.InverseBind));
        const TArray<TSharedPtr<FJsonValue>>* Words;
        if (const TSharedPtr<FJsonObject> Extras = Gtasa(Node);
            Extras && Extras->TryGetArrayField(TEXT("inverseBindWords"), Words) && !Words->IsEmpty())
        {
            Joint.InverseBindFlags = static_cast<uint32>((*Words)[0]->AsNumber());
        }
        OutJoints.Add(Joint);
    }
    return true;
}

bool SaLoadGltfAnimations(const FString& Path, const TArray<FString>& Names, TMap<FString, sa::AnimClip>& OutClips,
                          FString& OutError)
{
    FGlb Glb;
    if (!ReadGlb(Path, Glb, OutError))
    {
        return false;
    }
    const auto& Nodes = Glb.Json->GetArrayField(TEXT("nodes"));
    for (const auto& AnimationValue : Glb.Json->GetArrayField(TEXT("animations")))
    {
        const auto Animation = AnimationValue->AsObject();
        FString Name;
        Animation->TryGetStringField(TEXT("name"), Name);
        if (Names.Num() > 0 && !Names.Contains(Name))
        {
            continue;
        }
        sa::AnimClip Clip;
        Clip.name = TCHAR_TO_UTF8(*Name);
        if (const TSharedPtr<FJsonObject> AnimationExtras = Gtasa(Animation))
        {
            AnimationExtras->TryGetBoolField(TEXT("compressed"), Clip.compressed);
        }
        const auto& Samplers = Animation->GetArrayField(TEXT("samplers"));
        TMap<FString, int32> TrackOfBone;
        for (const auto& ChannelValue : Animation->GetArrayField(TEXT("channels")))
        {
            const auto Channel = ChannelValue->AsObject();
            const auto Target = Channel->GetObjectField(TEXT("target"));
            const FString Bone = Nodes[Target->GetIntegerField(TEXT("node"))]->AsObject()->GetStringField(TEXT("name"));
            const FString Kind = Target->GetStringField(TEXT("path"));
            const auto Sampler = Samplers[Channel->GetIntegerField(TEXT("sampler"))]->AsObject();
            TArray<float> Times, Values;
            const int32 Width = Kind == TEXT("rotation") ? 4 : 3;
            if (Kind != TEXT("rotation") && Kind != TEXT("translation"))
            {
                continue;
            }
            if (!Floats(Glb, Sampler->GetIntegerField(TEXT("input")), 1, Times) ||
                !Floats(Glb, Sampler->GetIntegerField(TEXT("output")), Width, Values))
            {
                OutError = FString::Printf(TEXT("%s: unreadable channel for %s"), *Name, *Bone);
                return false;
            }
            int32* Existing = TrackOfBone.Find(Bone);
            if (!Existing)
            {
                const auto Node = Nodes[Target->GetIntegerField(TEXT("node"))]->AsObject();
                Existing = &TrackOfBone.Add(Bone, static_cast<int32>(Clip.tracks.size()));
                Clip.tracks.push_back({});
                Clip.tracks.back().bone = TCHAR_TO_UTF8(*Bone);
                Clip.tracks.back().boneId = BoneId(Node);
                const TArray<TSharedPtr<FJsonValue>>* Rest;
                if (Node->TryGetArrayField(TEXT("rotation"), Rest) && Rest->Num() == 4)
                {
                    Clip.tracks.back().restRotation = {static_cast<float>((*Rest)[0]->AsNumber()),
                        static_cast<float>((*Rest)[1]->AsNumber()), static_cast<float>((*Rest)[2]->AsNumber()),
                        static_cast<float>((*Rest)[3]->AsNumber())};
                }
            }
            sa::AnimTrack& Track = Clip.tracks[*Existing];
            // The sampler's extras.gtasa (format 12.3): start time and the keys glTF cannot hold.
            FString Interpolation;
            Sampler->TryGetStringField(TEXT("interpolation"), Interpolation);
            if (Interpolation == TEXT("CUBICSPLINE"))
            {
                OutError = FString::Printf(TEXT("%s: CUBICSPLINE channel for %s is not supported"), *Name, *Bone);
                return false;
            }
            const TSharedPtr<FJsonObject> Extras = Gtasa(Sampler);
            double Start = 0.0;
            if (Extras)
            {
                Extras->TryGetNumberField(TEXT("start"), Start);
            }
            if (Width == 4)
            {
                Track.rotationStep = Interpolation == TEXT("STEP");
                Track.rotationStart = static_cast<float>(Start);
            }
            else
            {
                Track.translationStep = Interpolation == TEXT("STEP");
                Track.translationStart = static_cast<float>(Start);
            }
            const TArray<TSharedPtr<FJsonValue>>* Stored;
            if (Extras && Extras->TryGetArrayField(TEXT("storedTimes"), Stored))
            {
                for (const auto& Entry : *Stored)
                {
                    const auto& Pair = Entry->AsArray();
                    const sa::AnimStoredTime Time{static_cast<std::size_t>(Pair[0]->AsNumber()), StoredFloat(Pair[1])};
                    (Width == 4 ? Track.rotationStoredTimes : Track.translationStoredTimes).push_back(Time);
                }
            }
            if (Extras && Extras->TryGetArrayField(TEXT("storedValues"), Stored))
            {
                for (const auto& Entry : *Stored)
                {
                    const auto& Row = Entry->AsArray();
                    const std::size_t Index = static_cast<std::size_t>(Row[0]->AsNumber());
                    if (Width == 4 && Row.Num() == 5)
                    {
                        Track.rotationStoredValues.push_back({Index, {StoredFloat(Row[1]), StoredFloat(Row[2]),
                            StoredFloat(Row[3]), StoredFloat(Row[4])}});
                    }
                    else if (Width == 3 && Row.Num() == 4)
                    {
                        Track.translationStoredValues.push_back({Index, {StoredFloat(Row[1]), StoredFloat(Row[2]),
                            StoredFloat(Row[3])}});
                    }
                }
            }
            for (int32 I = 0; I < Times.Num(); ++I)
            {
                Clip.duration = FMath::Max(Clip.duration, Times[I]);
                if (Width == 4)
                {
                    Track.rotationTimes.push_back(Times[I]);
                    Track.rotations.push_back({Values[I * 4], Values[I * 4 + 1], Values[I * 4 + 2], Values[I * 4 + 3]});
                }
                else
                {
                    Track.translationTimes.push_back(Times[I]);
                    Track.translations.push_back({Values[I * 3], Values[I * 3 + 1], Values[I * 3 + 2]});
                }
            }
        }
        OutClips.Add(Name, MoveTemp(Clip));
    }
    for (const FString& Name : Names)
    {
        if (!OutClips.Contains(Name))
        {
            OutError = TEXT("missing animation ") + Name;
            return false;
        }
    }
    return true;
}
