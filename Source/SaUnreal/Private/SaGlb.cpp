#include "SaGlb.h"

#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool SaReadGlb(const FString& Path, FSaGlb& Out, FString& Error)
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
    if (!Out.Json.IsValid())
    {
        Error = TEXT("no JSON chunk in ") + Path;
        return false;
    }
    return true;
}

bool SaGlbBufferView(const FSaGlb& Glb, int32 Index, TArray<uint8>& Out)
{
    const auto& Views = Glb.Json->GetArrayField(TEXT("bufferViews"));
    if (!Views.IsValidIndex(Index))
    {
        return false;
    }
    const auto View = Views[Index]->AsObject();
    int32 Offset = 0;
    View->TryGetNumberField(TEXT("byteOffset"), Offset);
    const int32 Length = View->GetIntegerField(TEXT("byteLength"));
    if (Offset < 0 || Length < 0 || static_cast<int64>(Offset) + Length > Glb.Binary.Num())
    {
        return false;
    }
    Out.Reset();
    Out.Append(Glb.Binary.GetData() + Offset, Length);
    return true;
}

namespace
{
bool ReadAccessor(const FSaGlb& Glb, int32 Index, bool bUnit, TArray<TArray<double>>& Out)
{
    const auto& Accessors = Glb.Json->GetArrayField(TEXT("accessors"));
    if (!Accessors.IsValidIndex(Index))
    {
        return false;
    }
    const auto A = Accessors[Index]->AsObject();
    bool Normalized = false;
    A->TryGetBoolField(TEXT("normalized"), Normalized);
    if (A->HasField(TEXT("sparse")) || (Normalized && !bUnit) ||
        (bUnit && !Normalized && A->GetIntegerField(TEXT("componentType")) != 5126))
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
            if (Normalized)
            {
                // glTF 2.0 normalised integers: f = max(c / max, -1) for signed, c / max for unsigned.
                switch (ComponentType)
                {
                case 5120: Out[K][C] = FMath::Max(Out[K][C] / 127.0, -1.0); break;
                case 5121: Out[K][C] /= 255.0; break;
                case 5122: Out[K][C] = FMath::Max(Out[K][C] / 32767.0, -1.0); break;
                case 5123: Out[K][C] /= 65535.0; break;
                default: return false;
                }
            }
        }
    }
    return true;
}
}  // namespace

bool SaGlbAccessor(const FSaGlb& Glb, int32 Index, TArray<TArray<double>>& Out)
{
    return ReadAccessor(Glb, Index, false, Out);
}

bool SaGlbAccessorUnit(const FSaGlb& Glb, int32 Index, TArray<TArray<double>>& Out)
{
    return ReadAccessor(Glb, Index, true, Out);
}

TSharedPtr<FJsonObject> SaGlbGtasa(const TSharedPtr<FJsonObject>& Object)
{
    const TSharedPtr<FJsonObject>* Extras;
    const TSharedPtr<FJsonObject>* Data;
    if (Object && Object->TryGetObjectField(TEXT("extras"), Extras) && (*Extras)->TryGetObjectField(TEXT("gtasa"), Data))
    {
        return *Data;
    }
    return nullptr;
}

FMatrix SaGlbNodeMatrix(const TSharedPtr<FJsonObject>& Node)
{
    // FMatrix holds row vectors (M[row][col], v * M); glTF stores column-major for column
    // vectors, so its 16 numbers in order are exactly FMatrix's rows.
    const TArray<TSharedPtr<FJsonValue>>* Values;
    FMatrix M = FMatrix::Identity;
    if (Node->TryGetArrayField(TEXT("matrix"), Values) && Values->Num() == 16)
    {
        for (int32 I = 0; I < 16; ++I)
        {
            M.M[I / 4][I % 4] = (*Values)[I]->AsNumber();
        }
        return M;
    }
    FVector T(0), S(1);
    FQuat R = FQuat::Identity;
    if (Node->TryGetArrayField(TEXT("translation"), Values) && Values->Num() == 3)
    {
        T = FVector((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber());
    }
    if (Node->TryGetArrayField(TEXT("rotation"), Values) && Values->Num() == 4)
    {
        R = FQuat((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber(), (*Values)[3]->AsNumber());
    }
    if (Node->TryGetArrayField(TEXT("scale"), Values) && Values->Num() == 3)
    {
        S = FVector((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), (*Values)[2]->AsNumber());
    }
    // The quaternion's rotation is the same in both conventions; FTransform builds v * M.
    return FTransform(R, T, S).ToMatrixWithScale();
}
