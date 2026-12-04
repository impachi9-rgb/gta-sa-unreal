#include "SaVehicle.h"
#include "Misc/App.h"
#include "SaRuntimeTexture.h"
#include "SaScenarioSequence.h"
#include "SaCheats.h"
#include "PlanePhysics.h"
#include "SaProfile.h"

#include "Components/StaticMeshComponent.h"
#include "DynamicMeshBuilder.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "StaticMeshResources.h"
#include "UObject/Package.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "RenderUtils.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

#include "CarDirt.h"
#include "CarPlates.h"
#include "VehicleModel.h"
#include "Weather.h"
#include "SaRenderOnly.h"
#include "SaReflections.h"
#include "SaSunLight.h"

#include <cstring>

DEFINE_LOG_CATEGORY_STATIC(LogSaVehicle, Log, All);

namespace {

// g_fx.GetFxQuality() (0x49EA50) for CCustomCarEnvMapPipeline: it matters only for atomics
// flagged as without reflections (low-detail and damaged-material atomics), which the host
// does not draw; 2 is "high".
constexpr int32 FxQuality = 2;

// The env texture of a material: decoded once per file while a vehicle uses it. The game
// turns the dictionary's point filter into linear when it reads a texture
// (RwTextureGtaStreamRead, 0x730F58), so the reflections are always filtered.
UTexture2D* EnvTexture(const FSaVehicleMaterial& Source, IImageWrapperModule& Images)
{
    static TMap<FString, TWeakObjectPtr<UTexture2D>> Shared; // per-process: decoded files
    if (UTexture2D* Texture = Shared.FindRef(Source.EnvTexture).Get())
    {
        return Texture;
    }
    TArray<uint8> File;
    const TArray<uint8>* Bytes = &Source.EnvPng;
    if (Bytes->IsEmpty() && FFileHelper::LoadFileToArray(File, *Source.EnvTexture, FILEREAD_Silent))
    {
        Bytes = &File;
    }
    TArray<uint8> Raw;
    const TSharedPtr<IImageWrapper> Png = Images.CreateImageWrapper(EImageFormat::PNG);
    if (Bytes->IsEmpty() || !Png.IsValid() || !Png->SetCompressed(Bytes->GetData(), Bytes->Num()) ||
        !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle: cannot read the env texture %s."), *Source.EnvTexture);
        return nullptr;
    }
    FSaRuntimeTextureOptions Options;
    Options.Source = TEXT("VehicleEnv");
    UTexture2D* Texture = SaMakeRuntimeTexture(Raw, static_cast<int32>(Png->GetWidth()), static_cast<int32>(Png->GetHeight()), Options);
    if (!Texture)
    {
        return nullptr;
    }
    Shared.Add(Source.EnvTexture, Texture);
    return Texture;
}

// The meshes of one frame of a vehicle model drawn with M_GtaCarVertex, built once and shared
// by every car of the model (docs/notes/frame-time.ru.md): its intact atomics in one static
// mesh and its damaged ones in another, one material slot per section; Materials holds the
// model material of each slot.
struct FSharedFrameMesh
{
    TStrongObjectPtr<UStaticMesh> Mesh;
    TArray<int32> Materials;
    bool Damaged{};
};

// The vertex buffers hold what UProceduralMeshComponent::CreateMeshSection_LinearColor and its
// scene proxy (ConvertProcMeshToDynMeshVertex, FStaticMeshVertexBuffers::InitFromDynamicVertex
// with four UV sets) made of the same arrays for each car: positions and normals mirrored in
// y, positions in centimetres, the default tangent, UV0, the second set (Uvs1 for a car
// material, else zero), (0, 1), the second set again (where M_GtaCarVertex_Alpha reads it, for a
// blended material and a fading car; M_GtaWorld_Alpha reads UV 1 and 2 as its night colour), colour
// (0, 0, 0, 255), the indices clamped to the vertex range and degenerate triangles dropped.
TUniquePtr<FStaticMeshRenderData> BuildFrameRenderData(const TArray<const FSaVehicleMesh*>& Meshes, const TArray<bool>& CarMaterial)
{
    TArray<FDynamicMeshVertex> Vertices;
    TArray<uint32> Indices;
    FStaticMeshSectionArray Sections;
    FBox3f Box(ForceInit);
    for (int32 Section = 0; Section < Meshes.Num(); ++Section)
    {
        const FSaVehicleMesh& Mesh = *Meshes[Section];
        const int32 First = Vertices.Num();
        const int32 NumVerts = Mesh.Positions.Num();
        for (int32 V = 0; V < NumVerts; ++V)
        {
            FDynamicMeshVertex& Vertex = Vertices.AddDefaulted_GetRef();
            const FVector Position = FVector(Mesh.Positions[V].X, -Mesh.Positions[V].Y, Mesh.Positions[V].Z) * 100.0;
            const FVector Normal = Mesh.Normals.IsValidIndex(V)
                ? FVector(Mesh.Normals[V].X, -Mesh.Normals[V].Y, Mesh.Normals[V].Z) : FVector(0.f, 0.f, 1.f);
            Vertex.Position = static_cast<FVector3f>(Position);
            Vertex.Color = FLinearColor(0, 0, 0, 1).ToFColor(true);
            Vertex.TextureCoordinate[0] = Mesh.Uvs.IsValidIndex(V) ? FVector2f(FVector2D(Mesh.Uvs[V])) : FVector2f::ZeroVector;
            Vertex.TextureCoordinate[1] = CarMaterial[Section] && Mesh.Uvs1.IsValidIndex(V)
                ? FVector2f(FVector2D(Mesh.Uvs1[V])) : FVector2f::ZeroVector;
            Vertex.TextureCoordinate[2] = FVector2f(0.f, 1.f);
            // Every section, not only the blended ones: a fading car draws its opaque sections
            // with M_GtaCarVertex_Alpha too (ASaVehicle::SetClumpAlpha).
            Vertex.TextureCoordinate[3] = Mesh.Uvs1.IsValidIndex(V) ? FVector2f(FVector2D(Mesh.Uvs1[V])) : FVector2f::ZeroVector;
            Vertex.TangentX = FVector3f(1.f, 0.f, 0.f);
            Vertex.TangentZ = static_cast<FVector3f>(Normal);
            Vertex.TangentZ.Vector.W = 127;
            Box += Vertex.Position;
        }
        FStaticMeshSection& Out = Sections.AddDefaulted_GetRef();
        Out.MaterialIndex = Section;
        Out.FirstIndex = Indices.Num();
        Out.MinVertexIndex = First;
        Out.MaxVertexIndex = FMath::Max(First, First + NumVerts - 1);
        Out.bEnableCollision = false;
        Out.bCastShadow = true;
        const int32 MaxIndex = NumVerts - 1;
        for (int32 I = 0; I + 2 < Mesh.Triangles.Num(); I += 3)
        {
            const int32 A = FMath::Min(Mesh.Triangles[I], MaxIndex);
            const int32 B = FMath::Min(Mesh.Triangles[I + 1], MaxIndex);
            const int32 C = FMath::Min(Mesh.Triangles[I + 2], MaxIndex);
            if (A == B || A == C || B == C)
            {
                continue;
            }
            Indices.Add(static_cast<uint32>(First + A));
            Indices.Add(static_cast<uint32>(First + B));
            Indices.Add(static_cast<uint32>(First + C));
        }
        Out.NumTriangles = (Indices.Num() - Out.FirstIndex) / 3;
    }
    if (Vertices.IsEmpty() || Indices.IsEmpty())
    {
        return nullptr;
    }
    TUniquePtr<FStaticMeshRenderData> RenderData = MakeUnique<FStaticMeshRenderData>();
    RenderData->AllocateLODResources(1);
    FStaticMeshLODResources& Lod = RenderData->LODResources[0];
    Lod.VertexBuffers.PositionVertexBuffer.Init(Vertices.Num());
    Lod.VertexBuffers.StaticMeshVertexBuffer.Init(Vertices.Num(), 4);
    Lod.VertexBuffers.ColorVertexBuffer.Init(Vertices.Num());
    for (int32 I = 0; I < Vertices.Num(); ++I)
    {
        const FDynamicMeshVertex& Vertex = Vertices[I];
        Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(I) = Vertex.Position;
        Lod.VertexBuffers.StaticMeshVertexBuffer.SetVertexTangents(I, Vertex.TangentX.ToFVector3f(), Vertex.GetTangentY(),
            Vertex.TangentZ.ToFVector3f());
        for (uint32 Uv = 0; Uv < 4; ++Uv)
        {
            Lod.VertexBuffers.StaticMeshVertexBuffer.SetVertexUV(I, Uv, Vertex.TextureCoordinate[Uv]);
        }
        Lod.VertexBuffers.ColorVertexBuffer.VertexColor(I) = Vertex.Color;
    }
    Lod.IndexBuffer.SetIndices(Indices, EIndexBufferStride::Force32Bit);
    Lod.Sections = Sections;
    Lod.bHasColorVertexData = true;
    RenderData->Bounds = FBoxSphereBounds(FBox(Box));
    RenderData->ScreenSize[0].Default = 1.f;
    return RenderData;
}

// Game thread: the transient mesh around render data from BuildFrameRenderData.
UStaticMesh* MakeFrameMesh(TUniquePtr<FStaticMeshRenderData> RenderData)
{
    UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
    TArray<FStaticMaterial> Slots;
    for (int32 Section = 0; Section < RenderData->LODResources[0].Sections.Num(); ++Section)
    {
        FStaticMaterial& Slot = Slots.Add_GetRef(FStaticMaterial(nullptr, FName(*FString::Printf(TEXT("Section%d"), Section))));
        // The car textures are transient and never streamed: no UV densities to compute, but
        // the texture streamer expects the data to be there.
        Slot.UVChannelData.bInitialized = true;
    }
    Mesh->SetStaticMaterials(Slots);
#if RHI_RAYTRACING
    // Bug 342: what UStaticMesh::BuildFromMeshDescriptions does for a mesh built at runtime. The
    // ray tracing proxy shares the LOD's buffers; without it the scene proxy leaves the car out of
    // the ray tracing scene (no ray-traced sun shadow, reflection or GI) and ensures on
    // "missing RayTracingProxy". Without ray tracing allowed (r.RayTracing off, -nullrhi) the
    // engine builds none either.
    if (Mesh->bSupportRayTracing && IsRayTracingAllowed())
    {
        RenderData->InitializeRayTracingRepresentationFromRenderingLODs();
    }
#endif
    Mesh->SetRenderData(MoveTemp(RenderData));
    // Without a renderer (-nullrhi, the scenario runs that need no GPU) the engine refuses to
    // create render resources in a cooked game; the mesh keeps its data and is never drawn.
    if (FApp::CanEverRender())
    {
        Mesh->InitResources();
    }
    Mesh->CalculateExtendedBounds();
    return Mesh;
}

// The parts of one mesh frame: its intact and its damaged atomics, each with the model
// material of every section.
struct FPreparedFrameMesh
{
    TUniquePtr<FStaticMeshRenderData> RenderData;
    TArray<int32> Materials;
    bool Damaged{};
};

TArray<FPreparedFrameMesh> PrepareFrame(const FSaVehicleModel& Model, const FSaVehicleFrame& Frame)
{
    TArray<FPreparedFrameMesh> Parts;
    for (const bool Damaged : {false, true})
    {
        TArray<const FSaVehicleMesh*> Part;
        TArray<bool> CarMaterial;
        FPreparedFrameMesh Entry;
        Entry.Damaged = Damaged;
        for (const FSaVehicleMesh& Mesh : Frame.Meshes)
        {
            if (Mesh.Damaged == Damaged)
            {
                Part.Add(&Mesh);
                CarMaterial.Add(Model.Materials.IsValidIndex(Mesh.Material) && !Model.Materials[Mesh.Material].Blend);
                Entry.Materials.Add(Mesh.Material);
            }
        }
        if (!Part.IsEmpty())
        {
            Entry.RenderData = BuildFrameRenderData(Part, CarMaterial);
            if (Entry.RenderData)
            {
                Parts.Add(MoveTemp(Entry));
            }
        }
    }
    return Parts;
}

}

TSaPerRun<sa::VehicleComponentWeather> ASaVehicle::ComponentWeather;
TSaPerRun<sa::VehicleComponentsToUse> ASaVehicle::ComponentsToUse;

ASaVehicle::ASaVehicle()
{
    PrimaryActorTick.bCanEverTick = false;
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);
}

namespace
{
// CCustomCarPlateMgr (bug 292, docs/notes/car-plates.ru.md). The content root the plate rasters
// come from (vehicle.txd's platecharset and plateback1..3 as textures/shared/vehicle/*.png).
TSaPerRun<FString> PlateContentRoot;
}

bool FSaVehicleData::Load(const FString& ContentRoot, FString& Error)
{
    FString HandlingText, SurfaceText, SurfaceInfoText, CarColours;
    PlateContentRoot = ContentRoot;
    const FString Data = FPaths::Combine(ContentRoot, TEXT("data"));
    if (!FFileHelper::LoadFileToString(HandlingText, *FPaths::Combine(Data, TEXT("handling.cfg"))) ||
        !FFileHelper::LoadFileToString(SurfaceText, *FPaths::Combine(Data, TEXT("surface.dat"))) ||
        !FFileHelper::LoadFileToString(SurfaceInfoText, *FPaths::Combine(Data, TEXT("surfinfo.dat"))))
    {
        Error = TEXT("handling.cfg, surface.dat or surfinfo.dat is missing in ") + Data;
        return false;
    }
    std::string CoreError;
    if (!Handlings.LoadHandlingData(TCHAR_TO_UTF8(*HandlingText), &CoreError) ||
        !Surfaces.LoadAdhesiveLimits(TCHAR_TO_UTF8(*SurfaceText), &CoreError) ||
        !Surfaces.LoadSurfaceInfos(TCHAR_TO_UTF8(*SurfaceInfoText), &CoreError))
    {
        Error = UTF8_TO_TCHAR(CoreError.c_str());
        return false;
    }
    if (FFileHelper::LoadFileToString(CarColours, *FPaths::Combine(Data, TEXT("carcols.dat"))))
    {
        Palette = sa::LoadCarColourPalette(TCHAR_TO_UTF8(*CarColours));
    }
    return true;
}

struct FSaPreparedVehicleMeshes
{
    TMap<int32, TArray<FPreparedFrameMesh>> Frames; // model frame -> its parts
};

void SaPrepareVehicleMeshes(FSaVehicleModel& Model)
{
    TSharedPtr<FSaPreparedVehicleMeshes> Prepared = MakeShared<FSaPreparedVehicleMeshes>();
    for (int32 F = 0; F < Model.Frames.Num(); ++F)
    {
        if (!Model.Frames[F].Meshes.IsEmpty())
        {
            Prepared->Frames.Add(F, PrepareFrame(Model, Model.Frames[F]));
        }
    }
    Model.Prepared = Prepared;
}

namespace
{
// CVehicleModelInfo::m_nLastColorVariation of each model, by name (ChooseVehicleColour).
TSaPerRun<TMap<FString, int32>> LastColourVariation;
// CCarFXRenderer's sixteen dirt textures (InitialiseDirtTexture), per process: built once.
TStrongObjectPtr<UTexture2D> DirtTextures[sa::cardirt::kDirtLevels];

// CGame::currLevel as the host last reported it (ASaVehicle::SetPlateLevel).
TSaPerRun<int32> PlateLevel(0);
// CVehicleModelInfo::SetCarCustomPlate (0x4C9450) runs when a model's clump is set up
// (CVehicleModelInfo::SetClump 0x4C95C0), i.e. each time the model is loaded: one plate text and
// design per loaded model, shared by every car of it. The host never unloads a car model, so the
// plate of a model name holds for the run. The texture is made again from the same text when no
// car of the model keeps the last one.
struct FSaModelPlate
{
    char Text[sa::carplates::kPlateTextLength + 1]{};
    int32 Design{};
    TWeakObjectPtr<UTexture2D> Texture;
};
TSaPerRun<TMap<FString, FSaModelPlate>> ModelPlates;
// The plate text's rand() calls draw from their own CRT sequence: the game's rand() is one global
// sequence the port does not share between systems (as the dirt level and the extras).
TSaPerRun<sa::CrtRandom> PlateRandom(sa::CrtRandom(0x504C4154u));
// platecharset's 32-bit pixels and plateback1..3, per process: read once from the content.
TArray<uint32> PlateCharset;
TStrongObjectPtr<UTexture2D> PlateBacks[3];
bool bPlateRastersRead = false;

bool DecodePng(IImageWrapperModule& Images, const FString& Path, TArray<uint8>& OutBgra, int32& OutWidth, int32& OutHeight)
{
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path))
    {
        return false;
    }
    const TSharedPtr<IImageWrapper> Png = Images.CreateImageWrapper(EImageFormat::PNG);
    if (!Png.IsValid() || !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, OutBgra))
    {
        return false;
    }
    OutWidth = Png->GetWidth();
    OutHeight = Png->GetHeight();
    return true;
}

// Filter is the plate raster's own (with -SaRuntimeMips=off); with its chain it is sampled as the world.
UTexture2D* MakePlateTexture(const uint8* Bgra, int32 Width, int32 Height, TextureFilter Filter, TextureAddress Address)
{
    FSaRuntimeTextureOptions Options;
    Options.Source = TEXT("VehiclePlates");
    Options.AddressX = Options.AddressY = Address;
    Options.SingleLevelFilter = Filter;
    return SaMakeRuntimeTexture(Bgra, Width, Height, Options);
}

// CCustomCarPlateMgr::Initialise (0x6FD500): platecharset (filter nearest) and plateback1..3
// (+0x50 = 2 linear, +0x51 = 0x33 clamp in u and v).
void ReadPlateRasters(IImageWrapperModule& Images)
{
    if (bPlateRastersRead)
    {
        return;
    }
    bPlateRastersRead = true;
    const FString Folder = FPaths::Combine(PlateContentRoot.Get(), TEXT("textures"), TEXT("shared"), TEXT("vehicle"));
    TArray<uint8> Bgra;
    int32 Width = 0, Height = 0;
    if (DecodePng(Images, FPaths::Combine(Folder, TEXT("platecharset.png")), Bgra, Width, Height) &&
        Width == sa::carplates::kCharsetWidth && Height == sa::carplates::kCharsetHeight)
    {
        PlateCharset.SetNumUninitialized(Width * Height);
        FMemory::Memcpy(PlateCharset.GetData(), Bgra.GetData(), Bgra.Num());
    }
    else
    {
        UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle plates: %s/platecharset.png is missing or not 32 x 256; cars keep the blank carplate."), *Folder);
    }
    for (int32 Design = 0; Design < 3; ++Design)
    {
        if (DecodePng(Images, FPaths::Combine(Folder, FString::Printf(TEXT("plateback%d.png"), Design + 1)), Bgra, Width, Height))
        {
            PlateBacks[Design].Reset(MakePlateTexture(Bgra.GetData(), Width, Height, TF_Bilinear, TA_Clamp));
        }
        else
        {
            UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle plates: %s/plateback%d.png is missing; carpback stays blank."), *Folder, Design + 1);
        }
    }
}
}

void ASaVehicle::SetPlateLevel(int32 CurrLevel)
{
    PlateLevel = CurrLevel;
}

bool ASaVehicle::Load(const FString& ContentRoot, const FString& Name, const sa::Vector3& Position, float Heading,
    sa::CollisionWorld& CollisionWorld, const sa::Vector3& Origin, int32 ColourIndex, FString& Error)
{
    FSaVehicleModel Model;
    FSaVehicleData Data;
    if (!SaLoadVehicleModel(FPaths::Combine(ContentRoot, TEXT("vehicles"), Name + TEXT(".glb")), Model, Error) ||
        !Data.Load(ContentRoot, Error))
    {
        return false;
    }
    return Spawn(Data, MakeShared<FSaVehicleModel>(MoveTemp(Model)), Position, Heading, CollisionWorld, Origin, ColourIndex, Error);
}

bool ASaVehicle::Spawn(const FSaVehicleData& Data, TSharedPtr<FSaVehicleModel> Model, const sa::Vector3& Position, float Heading,
    sa::CollisionWorld& CollisionWorld, const sa::Vector3& Origin, int32 ColourIndex, FString& Error)
{
    GtaOrigin = Origin;
    if (!Model)
    {
        Error = TEXT("no model");
        return false;
    }
    VehicleModel = MoveTemp(Model);
    Handlings = Data.Handlings;
    Surfaces = Data.Surfaces;
    Palette = Data.Palette;
    const int HandlingId = sa::HandlingDataMgr::GetHandlingId(TCHAR_TO_UTF8(*VehicleModel->HandlingName));
    const sa::VehicleHandling* Handling = HandlingId >= 0 ? Handlings.GetVehiclePointer(static_cast<unsigned>(HandlingId)) : nullptr;
    if (!Handling)
    {
        Error = TEXT("no handling line ") + VehicleModel->HandlingName;
        return false;
    }
    if (VehicleModel->Plane && VehicleModel->Setup.modelId != 476 && VehicleModel->Setup.modelId != 593)
    {
        Error = TEXT("plane presentation currently supports Rustler and Dodo only: ") + VehicleModel->Name;
        return false;
    }
    HandlingData = *Handling;
    CSV_SCOPED_TIMING_STAT(SaUnreal, CarPhysicsSetup);
    World = MakeUnique<sa::VehiclePhysicsWorld>(CollisionWorld, Surfaces);
    if (VehicleModel->Train)
    {
        // A carriage: sa::Trains places it each step (SaBootstrapTrains.cpp); no physics runs.
        State = sa::VehiclePhysicsState{};
        State.modelId = VehicleModel->Setup.modelId;
        State.collision = VehicleModel->Setup.collision;
        State.matrix = sa::MatrixFromRotation(0.f, 0.f, Heading);
        State.matrix.position = Position;
    }
    else if (VehicleModel->Boat)
    {
        const sa::BoatHandling* Boat = Handlings.GetBoatPointer(static_cast<std::uint8_t>(HandlingId));
        if (!Boat)
        {
            Error = TEXT("no boat handling line ") + VehicleModel->HandlingName;
            return false;
        }
        State = sa::MakeBoat(VehicleModel->Setup, HandlingData, *Boat, Position, Heading);
        // CBoat's constructor keeps m_pFlyingHandlingData (0x6F2940): BoatsFly flies the boat with it.
        if (const sa::FlyingHandling* Flying = Handlings.GetFlyingPointer(static_cast<std::uint8_t>(HandlingId)))
            State.plane.handling = *Flying;
    }
    else if (VehicleModel->IsBike)
    {
        const sa::BikeHandling* Bike = Handlings.GetBikeHandlingPointer(static_cast<unsigned>(HandlingId));
        if (!Bike)
        {
            Error = TEXT("no bike handling line ") + VehicleModel->HandlingName;
            return false;
        }
        State = sa::MakeBike(VehicleModel->Bike, HandlingData, *Bike, Position, Heading);
        BikeRestWheelHeight = {State.wheelPosition[0], State.wheelPosition[1]};
        InitBikeDamage();
    }
    else
    {
        State = sa::MakeAutomobile(VehicleModel->Setup, HandlingData, Position, Heading);
        // CMonsterTruck's constructor (0x6C8D60) sets m_nVehicleSubType 1 (VEHICLE_MTRUCK): its
        // wheels keep width 1 (UpdateWheelMatrix 0x6AA5A8), its doors stand at the road (0x64E94F).
        if (VehicleModel->MonsterTruck) State.subTypeOverride = 1;
        if (VehicleModel->Quad)
        {
            const sa::BikeHandling* Bike = Handlings.GetBikeHandlingPointer(static_cast<unsigned>(HandlingId));
            if (!Bike)
            {
                Error = TEXT("no bike handling line ") + VehicleModel->HandlingName;
                return false;
            }
            sa::MakeQuadBike(State, *Bike);
            UE_LOG(LogSaVehicle, Display, TEXT("Vehicle %s: CQuadBike, bike handling row %d (lean forward %.2f, back %.2f); "
                "its rider animations (ProcessDrivingAnims, PreRender's handlebars) are not ported."),
                *VehicleModel->Name, Bike->vehicleId, Bike->leanForwardForce, Bike->leanBackForce);
        }
        // A plane takes CPlane::VehicleDamage (0x6CC4B0) instead of CAutomobile's (InitDamage
        // chooses by the subtype set below).
        bDamage = false;
        InitDamage();
        if (VehicleModel->Quad)
        {
            Damage.subType = 2; // VEHICLE_QUAD: CAutomobile::VehicleDamage's quad branches
        }
        if (VehicleModel->Heli || VehicleModel->Plane)
        {
            const sa::FlyingHandling* Flying = Handlings.GetFlyingPointer(static_cast<std::uint8_t>(HandlingId));
            if (!Flying) { Error=TEXT("no flying handling line ")+VehicleModel->HandlingName; return false; }
            State.kind = VehicleModel->Plane ? sa::VehicleKind::Plane : sa::VehicleKind::Heli;
            // m_nVehicleSubType (CHeli 3, CPlane 4): the damage code's virtual BlowUpCar and fire.
            Damage.subType = VehicleModel->Plane ? 4 : 3;
            if (VehicleModel->Plane) State.plane.handling = *Flying;
            else State.heli.handling = *Flying;
            // CHeli's constructor (0x6C42BD); a plane takes both from CPlane::CPlane
            // (sa::plane::Initialise in InitAirSeaParts, not the Vortex's flyer flag).
            if (!VehicleModel->Plane)
            {
                State.physicalFlags |= sa::VehiclePhysicalFlag::kDontCollideWithFlyers;
                State.vehicleLowerFlags |= 0x40u; // bNeverUseSmallerRemovalRange
            }
        }
        else if (const sa::FlyingHandling* Flying = Handlings.GetFlyingPointer(static_cast<std::uint8_t>(HandlingId)))
        {
            // CAutomobile's constructor keeps m_pFlyingHandlingData for every car (the first
            // flying line outside 186..209): CarsFly flies it (sa::AutomobileFlyingCarStuff).
            State.plane.handling = *Flying;
        }
    }
    // CVehicleModelInfo::ChooseVehicleColour (0x4C8500), called by CVehicle's constructor with a
    // shift of 1: the model's next colour pair in turn, m_nLastColorVariation starting at 0 (so
    // the first vehicle of a model takes its second pair). Its second look when the player's
    // vehicle already has the chosen colours is not ported. A given index is taken as it is.
    // Its first branch: with the black or the pink traffic cheat every colour is 0 or 126 and
    // the model's turn does not move (sa::CheatVehicleColour).
    std::uint8_t CheatColour = 0;
    const bool bCheatColour = ColourIndex < 0 && sa::CheatVehicleColour(SaCheatActive(GetWorld(), sa::cheat::PinkCars),
        SaCheatActive(GetWorld(), sa::cheat::BlackCars), VehicleModel->Colours.Num(), CheatColour) &&
        !VehicleModel->Colours.IsEmpty();
    if (ColourIndex < 0 && !bCheatColour && !VehicleModel->Colours.IsEmpty())
    {
        int32& Last = LastColourVariation->FindOrAdd(VehicleModel->Name);
        Last = (Last + 1) % VehicleModel->Colours.Num();
        ColourIndex = Last;
    }
    const TPair<int32, int32> Pair = bCheatColour ? TPair<int32, int32>(CheatColour, CheatColour)
        : VehicleModel->Colours.IsValidIndex(ColourIndex) ? VehicleModel->Colours[ColourIndex]
        : TPair<int32, int32>(0, 0);
    for (int32 I = 0; I < 2; ++I)
    {
        const int32 Index = I == 0 ? Pair.Key : Pair.Value;
        PaintIndices[I] = Index;
        const sa::CarColour C = Palette.size() > static_cast<size_t>(Index) ? Palette[Index] : sa::CarColour{255, 255, 255};
        // The materials work in the game's byte space and take linear inputs.
        PaintColours[I] = FLinearColor::FromSRGBColor(FColor(C.red, C.green, C.blue));
    }
    // CVehicleModelInfo::CreateInstance (0x4C9680): the extras this vehicle shows, chosen once
    // as its clump is made. The game's rand() is one global sequence; this choice draws from its
    // own CRT-like sequence (docs/notes/vehicle-components.ru.md).
    {
        struct FComponentRandom final : sa::VehicleComponentRandom
        {
            sa::CrtRandom Crt;
            std::int32_t Rand() override { return Crt.Next(); }
        };
        static TSaPerRun<FComponentRandom> ComponentRandom;
        Components = sa::ChooseVehicleComponents(VehicleModel->CompRules, VehicleModel->NumExtras, ComponentWeather,
            ComponentsToUse, ComponentRandom);
        if (VehicleModel->NumExtras > 0)
        {
            UE_LOG(LogSaVehicle, Display, TEXT("Vehicle %s: extras %d and %d of %d (comprules %08x)."), *VehicleModel->Name,
                Components.first, Components.second, VehicleModel->NumExtras, VehicleModel->CompRules);
        }
    }
    // CVehicle::CVehicle (0x6D621F): m_fDirtLevel = rand() % 15, from the same CRT-like sequence
    // as the extras (the game's rand() is one global sequence). -SaVehicleDirt=<0..15> sets it
    // (checks against FrameCapture). CVehicle::MakeDirty (0x6D2BF0), which changes it on dirty,
    // clean and wet ground and in the rain, is not ported: the level stays.
    {
        static sa::CrtRandom DirtRandom(0x44495254u);
        DirtLevel = sa::cardirt::InitialDirtLevel(DirtRandom.Next());
        float Forced = -1.f;
        if (FParse::Value(SaCommandLine(), TEXT("SaVehicleDirt="), Forced) && Forced >= 0.f)
        {
            DirtLevel = Forced;
        }
        static TSaPerRun<bool> bLoggedDirt;
        if (!bLoggedDirt)
        {
            bLoggedDirt = true;
            UE_LOG(LogSaVehicle, Display, TEXT("Vehicle: dirt textures by CVehicle::m_fDirtLevel (rand() %% 15 at creation); "
                "CVehicle::MakeDirty (dirty or clean ground, rain) is not ported, the level stays."));
        }
    }
    CSV_SCOPED_TIMING_STAT(SaUnreal, CarVisualSetup);
    BuildMeshes();
    InitAirSeaParts();
    // The pixels now live in the textures; a model shared with other vehicles keeps them for
    // the next one whose textures are gone.
    if (VehicleModel.IsUnique())
    {
        for (FSaVehicleMaterial& Material : VehicleModel->Materials)
        {
            Material.Png.Empty();
            Material.Bgra.Empty();
            Material.Chain = {};
        }
    }
    UpdateVisual();
    UE_LOG(LogSaVehicle, Display,
        TEXT("Vehicle %s (id %d, handling %s): %d spheres, %d faces, %d lines; mass %.0f; wheels %.3f/%.3f; at %.2f, %.2f, %.2f."),
        *VehicleModel->Name, State.modelId, *VehicleModel->HandlingName, static_cast<int32>(State.collision.spheres.size()),
        static_cast<int32>(State.collision.triangles.size()), static_cast<int32>(State.collision.lines.size()), State.mass,
        State.wheelSizeFront, State.wheelSizeRear, Position.x, Position.y, Position.z);
    return true;
}

void ASaVehicle::Step(const sa::VehicleFrameInput& Input)
{
    if (StepControl(Input))
    {
        World->ProcessCollisionPasses(State);
    }
    FinishStep();
}

bool ASaVehicle::StepControl(const sa::VehicleFrameInput& Input)
{
    LastFrameInput = Input;
    StepFrame = Input.frameCounter;
    bStepPasses = World && !VehicleModel->Train;
    if (World)
    {
        World->carsFloatAwayWhenHit = SaCheatActive(GetWorld(), sa::cheat::CarsFloatAwayWhenHit); // 0x969166
    }
    if (bStepPasses && bDamage)
    {
        StepDamagedControl(Input);
    }
    else if (bStepPasses)
    {
        World->ProcessControl(State, Input);
    }
    return bStepPasses;
}

void ASaVehicle::FinishStep()
{
    if (bStepPasses && State.kind != sa::VehicleKind::Boat)
    {
        World->PreRender(State);
    }
    if (bStepPasses && State.kind == sa::VehicleKind::Heli)
    {
        StepSearchLight(LastFrameInput);
        // CHeli::PreRender's AddHeliSearchLight into the game's registry (CHeli::HeliSearchLights).
        HeliSearchLightToGame();
    }
    if (bStepPasses && bDamage)
    {
        FinishDamagedStep();
    }
    bStepPasses = false;
    LastStepFrame = StepFrame;
    bSafeAfterStep = (State.entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) != 0;
}

void ASaVehicle::StepSearchLight(const sa::VehicleFrameInput& Input)
{
    // CHeli::ProcessControl 0x6C705E..0x6C77EC after CAutomobile::ProcessControl. The player's
    // helicopter is no police helicopter (heli type 0x28) and follows no entity: its light only
    // switches with the horn on model 497 and looks ahead of it. A police helicopter's step feeds
    // its type and the player (SetHeliSearchLightFeed): its light follows the player.
    const FHeliSearchLightFeed& Feed = SearchLightFeed;
    sa::HeliSearchLightInputs In;
    In.timeInMilliseconds = Input.timeInMilliseconds;
    In.previousTimeInMilliseconds = LastSearchLightTime;
    LastSearchLightTime = Input.timeInMilliseconds;
    In.hornJustDown = Input.pad.hornJustDown;
    In.physicalFlags = 0; // the roof flag 0x20000000 and the 0x100 flag are not kept by the port
    In.modelId = static_cast<std::int16_t>(State.modelId);
    In.status = State.status;
    In.matrix = State.matrix;
    In.moveSpeed = State.moveSpeed;
    In.heliType = Feed.HeliType;
    In.playerVehicleSubType = Feed.PlayerVehicleSubType;
    In.playerEntityPosition = Feed.PlayerEntityPosition;
    In.playerEntitySpeed = Feed.PlayerEntitySpeed;
    In.wantedLevel = Feed.WantedLevel;
    In.wantedFlags = Feed.WantedFlags;
    In.noPolice = Feed.bNoPolice;
    In.playerNoRain = Feed.bPlayerNoRain;
    In.random = Feed.Random ? Feed.Random : [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); };
    In.randomUnit = [] { return FMath::FRand(); };
    // Only the police gunner (heli type 0x28) checks the line of sight and draws the shot random.
    In.lineOfSightClear = Feed.LineOfSightClear ? Feed.LineOfSightClear
        : [](const sa::Vector3&, const sa::Vector3&) { return true; };
    const sa::HeliSearchLightOutputs Out = sa::ProcessHeliSearchLight(SearchLight, In);
    if (Out.fired || Out.sayPedless)
    {
        static TSaPerRun<bool> bLoggedGunner;
        if (!bLoggedGunner)
        {
            bLoggedGunner = true;
            UE_LOG(LogSaVehicle, Warning, TEXT("Heli searchlight: the police gunner's round (CWeapon::FireOneInstantHitRound, "
                "ReportWeaponEvent) and SayPedless are not ported; the light follows the player."));
        }
    }
    const bool bOn = SearchLight.enabled;
    if (bOn != bSearchLightWasOn)
    {
        bSearchLightWasOn = bOn;
        UE_LOG(LogSaVehicle, Display, TEXT("Heli searchlight: %s (intensity %.2f)."), bOn ? TEXT("on") : TEXT("off"),
            SearchLight.intensity);
        static bool bLoggedCone = false;
        if (bOn && !bLoggedCone)
        {
            bLoggedCone = true;
            UE_LOG(LogSaVehicle, Warning, TEXT("Heli searchlight: the cone, corona and ground shadow (CHeli::SearchLightCone 0x6C58E0) are not drawn (not ported)."));
        }
    }
}

FTransform ASaVehicle::ToUnreal(const sa::Matrix& M) const
{
    // GTA to Unreal mirrors y: each axis is mirrored and the y axis also flips sign.
    const FVector XAxis(M.right.x, -M.right.y, M.right.z);
    const FVector YAxis(-M.forward.x, M.forward.y, -M.forward.z);
    const FVector ZAxis(M.up.x, -M.up.y, M.up.z);
    const FVector Location((M.position.x - GtaOrigin.x) * 100.0, -(M.position.y - GtaOrigin.y) * 100.0,
        (M.position.z - GtaOrigin.z) * 100.0);
    return FTransform(FMatrix(XAxis, YAxis, ZAxis, Location));
}

sa::Vector3 ASaVehicle::DrawnMoveSpeed(float Alpha) const
{
    if (!VisualCurrent.bValid || !VisualPrevious.bValid)
    {
        return State.moveSpeed;
    }
    const sa::Vector3& A = VisualPrevious.MoveSpeed;
    const sa::Vector3& B = VisualCurrent.MoveSpeed;
    return {A.x + (B.x - A.x) * Alpha, A.y + (B.y - A.y) * Alpha, A.z + (B.z - A.z) * Alpha};
}

sa::Matrix ASaVehicle::DrawnMatrix(float Alpha) const
{
    if (!VisualCurrent.bValid || !VisualPrevious.bValid)
    {
        return State.matrix;
    }
    const sa::Matrix& A = VisualPrevious.Chassis;
    const sa::Matrix& B = VisualCurrent.Chassis;
    // The physics keeps the exe's matrices, whose axes drift a little from unit length between
    // its renormalisations (CMatrix::Reorthogonalise); FQuat wants unit axes, so the drawn
    // rotation is taken from the matrix with its scale removed. Only drawing reads this.
    const auto Rotation = [](const sa::Matrix& M)
    {
        FMatrix Rotation(FVector(M.right.x, M.right.y, M.right.z), FVector(M.forward.x, M.forward.y, M.forward.z),
            FVector(M.up.x, M.up.y, M.up.z), FVector::ZeroVector);
        Rotation.RemoveScaling();
        return FQuat(Rotation);
    };
    const FMatrix R = FQuatRotationMatrix(FQuat::Slerp(Rotation(A), Rotation(B), Alpha).GetNormalized());
    const auto Axis = [&R](EAxis::Type Which)
    {
        const FVector V = R.GetScaledAxis(Which);
        return sa::Vector3{static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z)};
    };
    sa::Matrix M;
    M.right = Axis(EAxis::X);
    M.forward = Axis(EAxis::Y);
    M.up = Axis(EAxis::Z);
    M.position = {FMath::Lerp(A.position.x, B.position.x, Alpha), FMath::Lerp(A.position.y, B.position.y, Alpha),
        FMath::Lerp(A.position.z, B.position.z, Alpha)};
    return M;
}

void ASaVehicle::BuildMeshes()
{
    // RenderWare lights vehicle vertices (fixed-function D3D9: ambient plus the directional
    // light, times the material colour, clamped per vertex). M_GtaCarVertex does that in its
    // vertex shader with the car's lights as parameters (SetLights); M_GtaPedVertex draws colours
    // the host computes on the CPU and uploads each frame, for content cooked before it;
    // M_GtaPed (lit per pixel with the ped's lights) is the last fallback.
    // Looked up once: a synchronous load of a package that is not cooked flushes every async
    // load in flight (the streamed world's), so it must not repeat for each car.
    // per-process: the materials, loaded once.
    static bool Looked = false;
    static TStrongObjectPtr<UMaterialInterface> GpuMaterial, GpuBlendMaterial, VertexMaterial, PixelMaterial, BlendMaterial; // per-process
    static TStrongObjectPtr<UMaterialInterface> GpuTestMaterial, TestMaterial; // per-process
    if (!Looked)
    {
        Looked = true;
        GpuMaterial.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaCarVertex.M_GtaCarVertex"),
            nullptr, LOAD_NoWarn | LOAD_Quiet));
        GpuBlendMaterial.Reset(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha.M_GtaCarVertex_Alpha"), nullptr, LOAD_NoWarn | LOAD_Quiet));
        if (GpuMaterial.IsValid() && !GpuBlendMaterial.IsValid())
        {
            // The executable lights a vehicle's alpha materials like the rest (CustomPipeRenderCB);
            // without the asset they keep M_GtaWorld_Alpha, lit by the world's ambient.
            UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle: M_GtaCarVertex_Alpha is not cooked; blended vehicle materials "
                "are lit by M_GtaWorld_Alpha (run tools/ue_car_vertex_material.py)."));
        }
        VertexMaterial.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex.M_GtaPedVertex"),
            nullptr, LOAD_NoWarn | LOAD_Quiet));
        PixelMaterial.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed")));
        BlendMaterial.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/World/M_GtaWorld_Alpha.M_GtaWorld_Alpha")));
        // The executable draws a vehicle's alpha materials blended with z writes on (nothing in
        // CRenderer::RenderOneNonRoad 0x553260 or CVisibilityPlugins::RenderAlphaAtomics 0x733E90
        // turns them off) and without culling (CVehicle::SetupRender 0x6D64F0). A translucent
        // Unreal material writes no depth, so a two-sided one draws a tyre's inner faces over
        // its outer ones (docs/bugs.ru.md, 34). For a one-bit alpha (FSaVehicleMaterial::
        // BinaryAlpha) blending with z writes is an alpha test: those materials take the masked
        // parent, M_GtaCarVertex_AlphaTest, or M_GtaWorld_AlphaTest (the world's ambient) without it.
        GpuTestMaterial.Reset(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/Peds/M_GtaCarVertex_AlphaTest.M_GtaCarVertex_AlphaTest"), nullptr, LOAD_NoWarn | LOAD_Quiet));
        TestMaterial.Reset(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/World/M_GtaWorld_AlphaTest.M_GtaWorld_AlphaTest"), nullptr, LOAD_NoWarn | LOAD_Quiet));
        if (GpuBlendMaterial.IsValid() && !GpuTestMaterial.IsValid())
        {
            UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle: M_GtaCarVertex_AlphaTest is not cooked; one-bit alpha vehicle "
                "materials are drawn by %s (run tools/ue_car_vertex_material.py)."),
                TestMaterial.IsValid() ? TEXT("M_GtaWorld_AlphaTest, lit by the world's ambient") : TEXT("the translucent material, without depth"));
        }
    }
    GpuLighting = GpuMaterial.IsValid();
    GpuBlendLighting = GpuLighting && GpuBlendMaterial.IsValid();
    FadeParent = GpuBlendLighting ? GpuBlendMaterial.Get() : nullptr;
    UMaterialInterface* Opaque = GpuLighting ? GpuMaterial.Get() : VertexMaterial.Get();
    VertexLighting = !GpuLighting && Opaque != nullptr;
    if (!Opaque)
    {
        Opaque = PixelMaterial.Get();
    }
    UMaterialInterface* Blended = GpuBlendLighting ? GpuBlendMaterial.Get() : BlendMaterial.Get();
    UMaterialInterface* Tested = GpuBlendLighting && GpuTestMaterial.IsValid() ? GpuTestMaterial.Get() : TestMaterial.Get();
    // With the Modern sun (SaSunLight.h) the opaque and alpha-tested parents are their lit
    // copies, chosen when the car is made; the blended one stays unlit, unless the ray-traced
    // reflections take its lit translucent copy (ADR 0197, SaReflections::GlassParent).
    const auto Parent = [&](const FSaVehicleMaterial& Source) -> UMaterialInterface*
    {
        if (Source.Blend && Source.BinaryAlpha && Tested)
        {
            return SaSunLight::LitParent(Tested);
        }
        return Source.Blend && Blended ? SaReflections::GlassParent(Blended) : SaSunLight::LitParent(Opaque);
    };
    CSV_SCOPED_TIMING_STAT(SaUnreal, CarBuildMeshes);
    IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    // Cars of one model share its textures while any of them exists.
    static TMap<FString, TWeakObjectPtr<UTexture2D>> SharedTextures; // per-process: decoded files
    // M_GtaCarVertex's parameters that never change: RpMaterial::surfaceProps and the env
    // texture of CCustomCarEnvMapPipeline (the rest follows the lights and the car's position).
    const auto SetCarParameters = [this, &Images](UMaterialInstanceDynamic* Material, const FSaVehicleMaterial& Source)
    {
        if (!GpuLighting || (Source.Blend && !GpuBlendLighting))
        {
            return;
        }
        Material->SetVectorParameterValue(TEXT("SurfaceProps"), FLinearColor(Source.SurfaceAmbient, Source.SurfaceDiffuse, 0.f, 0.f));
        // ADR 0184: with ray-traced reflections a lit car material reflects in place of its env map.
        SaReflections::SetCarMaterial(*Material, Source.EnvFlags, Source.Env.shininess, Source.Specularity);
        if ((Source.EnvFlags & (sa::kCarMaterialShineCam | sa::kCarMaterialShineWave)) != 0)
        {
            if (UTexture2D* Texture = EnvTexture(Source, Images))
            {
                Material->SetTextureParameterValue(TEXT("EnvTexture"), Texture);
                Textures.Add(Texture);
            }
        }
    };
    EnvMaterials.SetNum(VehicleModel->Materials.Num());
    for (int32 MaterialIndex = 0; MaterialIndex < VehicleModel->Materials.Num(); ++MaterialIndex)
    {
        EnvMaterials[MaterialIndex].Data = VehicleModel->Materials[MaterialIndex].Env;
    }
    for (const FSaVehicleFrame& Frame : VehicleModel->Frames)
    {
        for (const FSaVehicleMesh& Mesh : Frame.Meshes)
        {
            if (EnvMaterials.IsValidIndex(Mesh.Material) && !Mesh.Uvs1.IsEmpty())
            {
                EnvMaterials[Mesh.Material].SecondUvs = true;
            }
        }
    }
    // CCarFXRenderer::InitialiseDirtTexture (0x5D5BC0): the sixteen dirt textures, made once from the
    // first vehiclegrunge256 a vehicle brings (the game makes them from vehicle.txd's at start).
    const auto DirtTexture = [&Images](const FSaVehicleMaterial& Source, int32 Level) -> UTexture2D*
    {
        if (UTexture2D* Made = DirtTextures[Level].Get())
        {
            return Made;
        }
        TArray<uint8> Decoded = Source.Bgra;
        int32 Width = Source.Width, Height = Source.Height;
        if (Decoded.IsEmpty() && !Source.Png.IsEmpty())
        {
            const TSharedPtr<IImageWrapper> Png = Images.CreateImageWrapper(EImageFormat::PNG);
            if (!Png.IsValid() || !Png->SetCompressed(Source.Png.GetData(), Source.Png.Num()) ||
                !Png->GetRaw(ERGBFormat::BGRA, 8, Decoded))
            {
                return nullptr;
            }
            Width = Png->GetWidth();
            Height = Png->GetHeight();
        }
        if (Decoded.IsEmpty())
        {
            return nullptr;
        }
        // All sixteen at once, as the game makes them: a later vehicle of a model whose pixels were
        // released still finds its level.
        for (int32 Each = 0; Each < sa::cardirt::kDirtLevels; ++Each)
        {
            if (DirtTextures[Each].IsValid())
            {
                continue;
            }
            TArray<uint8> Pixels = Decoded;
            sa::cardirt::MakeDirtTexture(std::span<std::uint8_t>(Pixels.GetData(), Pixels.Num()), Each);
            // 0x5D5BF5: the source's filter mode set to 2 (linear): the single-level filter.
            FSaRuntimeTextureOptions Options;
            Options.Source = TEXT("VehicleDirt");
            UTexture2D* Texture = SaMakeRuntimeTexture(Pixels, Width, Height, Options);
            DirtTextures[Each].Reset(Texture);
        }
        return DirtTextures[Level].Get();
    };
    const int32 DirtIndex = sa::cardirt::DirtTextureIndex(DirtLevel);
    // CCustomCarPlateMgr::SetupClump (0x6FE0F0) through MaterialSetCarplateTextureCB (0x6FE060):
    // a material whose texture is named "carplate" (case ignored) takes the model's plate texture,
    // one named "carpback" the plate back of the model's design.
    ReadPlateRasters(Images);
    FSaModelPlate& Plate = ModelPlates->FindOrAdd(VehicleModel->Name);
    if (!Plate.Text[0])
    {
        // SetCarCustomPlate: GeneratePlateText(8) into "DEFAULT", design 0xFF (the current level).
        sa::carplates::GeneratePlateText(Plate.Text, sa::carplates::kPlateTextLength, PlateRandom.Get());
        Plate.Design = sa::carplates::PlateDesign(0xFF, PlateLevel.Get());
        UE_LOG(LogSaVehicle, Display, TEXT("Vehicle %s: number plate %s, plate back %d."), *VehicleModel->Name,
            ANSI_TO_TCHAR(Plate.Text), Plate.Design + 1);
    }
    const auto PlateTexture = [&Plate]() -> UTexture2D*
    {
        if (UTexture2D* Made = Plate.Texture.Get())
        {
            return Made;
        }
        if (PlateCharset.IsEmpty())
        {
            return nullptr;
        }
        // CreatePlateTexture (0x6FDEA0): a 64 x 16 raster, the text drawn into it, filter nearest
        // (+0x50 = 1; made at run time, so the stream reader's nearest-to-linear does not apply).
        TArray<uint32> Pixels;
        Pixels.SetNumZeroed(sa::carplates::kPlateWidth * sa::carplates::kPlateHeight);
        if (!sa::carplates::RenderPlateText(Plate.Text,
                std::span<const std::uint32_t>(PlateCharset.GetData(), PlateCharset.Num()),
                std::span<std::uint32_t>(Pixels.GetData(), Pixels.Num())))
        {
            return nullptr;
        }
        UTexture2D* Made = MakePlateTexture(reinterpret_cast<const uint8*>(Pixels.GetData()), sa::carplates::kPlateWidth,
            sa::carplates::kPlateHeight, TF_Nearest, TA_Wrap);
        Plate.Texture = Made;
        return Made;
    };
    for (int32 MaterialIndex = 0; MaterialIndex < VehicleModel->Materials.Num(); ++MaterialIndex)
    {
        const FSaVehicleMaterial& Source = VehicleModel->Materials[MaterialIndex];
        const FString TextureKey = FString::Printf(TEXT("%s/%d"), *VehicleModel->Name, MaterialIndex);
        UTexture2D* PlateOrBack = nullptr;
        if (Source.TextureName.Equals(TEXT("carplate"), ESearchCase::IgnoreCase))
        {
            PlateOrBack = PlateTexture();
        }
        else if (Source.TextureName.Equals(TEXT("carpback"), ESearchCase::IgnoreCase))
        {
            PlateOrBack = PlateBacks[Plate.Design].Get();
        }
        if (PlateOrBack)
        {
            UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent(Source), this);
            Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Source.Factor);
            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), PlateOrBack);
            SetCarParameters(Material, Source);
            Textures.Add(PlateOrBack);
            Materials.Add(Material);
            continue;
        }
        if (UTexture2D* Dirt = Source.Dirt ? DirtTexture(Source, DirtIndex) : nullptr)
        {
            // CVehicle::Render -> SetDirtTextures: the material draws the level's dirt texture.
            UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent(Source), this);
            FLinearColor Factor = Source.Factor;
            if (Source.Paint == 1 || Source.Paint == 2)
            {
                Factor = FLinearColor(PaintColours[Source.Paint - 1].R, PaintColours[Source.Paint - 1].G,
                    PaintColours[Source.Paint - 1].B, Factor.A);
            }
            Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Factor);
            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Dirt);
            SetCarParameters(Material, Source);
            Textures.Add(Dirt);
            Materials.Add(Material);
            continue;
        }
        if (UTexture2D* Shared = SharedTextures.FindRef(TextureKey).Get())
        {
            UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent(Source), this);
            FLinearColor Factor = Source.Factor;
            if (Source.Paint == 1 || Source.Paint == 2)
            {
                Factor = FLinearColor(PaintColours[Source.Paint - 1].R, PaintColours[Source.Paint - 1].G,
                    PaintColours[Source.Paint - 1].B, Factor.A);
            }
            Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Factor);
            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Shared);
            SetCarParameters(Material, Source);
            Textures.Add(Shared);
            Materials.Add(Material);
            continue;
        }
        UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent(Source), this);
        FLinearColor Factor = Source.Factor;
        if (Source.Paint == 1 || Source.Paint == 2)
        {
            Factor = FLinearColor(PaintColours[Source.Paint - 1].R, PaintColours[Source.Paint - 1].G,
                PaintColours[Source.Paint - 1].B, Factor.A);
        }
        Material->SetVectorParameterValue(TEXT("BaseColorFactor"), Factor);
        SetCarParameters(Material, Source);
        if (!Source.Png.IsEmpty())
        {
            // Textures decoded ahead of time (SaDecodeVehicleTextures) are used as they are.
            TArray<uint8> Decoded;
            int32 Width = Source.Width, Height = Source.Height;
            if (Source.Bgra.IsEmpty())
            {
                const TSharedPtr<IImageWrapper> Png = Images.CreateImageWrapper(EImageFormat::PNG);
                if (Png.IsValid() && Png->SetCompressed(Source.Png.GetData(), Source.Png.Num()) &&
                    Png->GetRaw(ERGBFormat::BGRA, 8, Decoded))
                {
                    Width = Png->GetWidth();
                    Height = Png->GetHeight();
                }
            }
            const TArray<uint8>& Raw = Source.Bgra.IsEmpty() ? Decoded : Source.Bgra;
            if (!Raw.IsEmpty())
            {
                // RwTextureGtaStreamRead (0x730F58) turns a TXD's rwFILTERNEAREST into
                // rwFILTERLINEAR: no texture of the game is point filtered (the single-level
                // filter). A one-bit alpha material is drawn alpha-tested at the masked parent's
                // reference (140, tools/ue_car_vertex_material.py): its chain keeps that coverage.
                FSaRuntimeTextureOptions Options;
                Options.Source = TEXT("Vehicle");
                Options.AlphaReference = SaVehicleTextureAlphaReference(Source);
                // The chain the reading thread built with the decoded pixels (bug 345).
                static const std::vector<sa::texmips::Level> NoChain;
                UTexture2D* Texture = SaMakeRuntimeTexture(Raw, Width, Height, Options, Source.Bgra.IsEmpty() ? NoChain : Source.Chain);
                Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
                Textures.Add(Texture);
                SharedTextures.Add(TextureKey, Texture);
            }
            else
            {
                UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle: cannot decode texture %s."), *Source.TextureName);
            }
        }
        else if (!Source.TextureName.IsEmpty())
        {
            // A material that names a texture whose pixels are gone (its file was not read, or a
            // car that held the model alone released them) draws the parameter's default, white.
            static TSaPerRun<TSet<FString>> Logged;
            const FString Key = VehicleModel->Name + TEXT("/") + Source.TextureName;
            if (!Logged->Contains(Key))
            {
                Logged->Add(Key);
                UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle %s: material %d has no pixels of its texture %s; it is drawn "
                    "untextured."), *VehicleModel->Name, MaterialIndex, *Source.TextureName);
            }
        }
        Materials.Add(Material);
    }
    LampMaterials.Reset();
    for (int32 MaterialIndex = 0; MaterialIndex < VehicleModel->Materials.Num(); ++MaterialIndex)
    {
        const FSaVehicleMaterial& Source = VehicleModel->Materials[MaterialIndex];
        if (Source.Light >= 0 && Materials.IsValidIndex(MaterialIndex) && Materials[MaterialIndex])
        {
            FLampMaterial& Lamp = LampMaterials.AddDefaulted_GetRef();
            Lamp.Material = MaterialIndex;
            Lamp.Lamp = Source.Light;
            Lamp.OffSurface = FLinearColor(Source.SurfaceAmbient, Source.SurfaceDiffuse, 0.f, 0.f);
        }
    }
    // The wheel model sits under wheel_rf_dummy; every wheel frame draws it.
    int32 WheelMeshFrame = INDEX_NONE;
    for (int32 F = 0; F < VehicleModel->Frames.Num(); ++F)
    {
        const FSaVehicleFrame& Frame = VehicleModel->Frames[F];
        if (Frame.Kind == ESaVehicleFrameKind::Wheel && !Frame.Meshes.IsEmpty())
        {
            WheelMeshFrame = F;
        }
    }
    const TCHAR* WheelSides[] = {TEXT("lf"), TEXT("lr"), TEXT("rf"), TEXT("rr")};
    for (int32 F = 0; F < VehicleModel->Frames.Num(); ++F)
    {
        const FSaVehicleFrame& Frame = VehicleModel->Frames[F];
        int32 Wheel = INDEX_NONE;
        const FSaVehicleFrame* MeshFrame = &Frame;
        if (Frame.Kind == ESaVehicleFrameKind::Wheel && VehicleModel->IsBike)
        {
            // A bike draws each wheel frame's own mesh: wheel 0 the front, 1 the rear.
            Wheel = Frame.Side == TEXT("front") ? 0 : 1;
        }
        else if (Frame.Kind == ESaVehicleFrameKind::Wheel)
        {
            for (int32 W = 0; W < 4; ++W)
            {
                Wheel = Frame.Side == WheelSides[W] ? W : Wheel;
            }
            if (WheelMeshFrame == INDEX_NONE || Wheel == INDEX_NONE)
            {
                continue;
            }
            MeshFrame = &VehicleModel->Frames[WheelMeshFrame];
        }
        if (MeshFrame->Meshes.IsEmpty())
        {
            continue;
        }
        // An extra CreateInstance did not clone into this vehicle's clump is not drawn.
        if (Frame.Kind == ESaVehicleFrameKind::Extra && Frame.ExtraSlot != Components.first &&
            Frame.ExtraSlot != Components.second)
        {
            continue;
        }
        CSV_SCOPED_TIMING_STAT(SaUnreal, CarMeshComponent);
        // -SaCarProceduralMeshes (diagnostic): every car builds its own procedural meshes, as
        // before the shared meshes; for comparing pictures and frame times.
        const bool bProceduralOnly = SaRunParam(TEXT("SaCarProceduralMeshes"));
        if (GpuLighting && !bProceduralOnly)
        {
            // Every section is drawn by M_GtaCarVertex or the glass material and none is lit on
            // the CPU: the model's shared meshes, built by the first car of the model and kept
            // for the rest of the game.
            static TMap<FString, TMap<int32, TArray<FSharedFrameMesh>>> SharedMeshes; // per-process: meshes of files
            const int32 MeshFrameIndex = static_cast<int32>(MeshFrame - VehicleModel->Frames.GetData());
            TMap<int32, TArray<FSharedFrameMesh>>& ModelMeshes = SharedMeshes.FindOrAdd(VehicleModel->Name);
            TArray<FSharedFrameMesh>* Shared = ModelMeshes.Find(MeshFrameIndex);
            if (!Shared)
            {
                CSV_SCOPED_TIMING_STAT(SaUnreal, CarSharedMeshBuild);
                Shared = &ModelMeshes.Add(MeshFrameIndex);
                // The render data prepared with the model's read, else built here.
                TArray<FPreparedFrameMesh> Parts;
                if (VehicleModel->Prepared.IsValid() && VehicleModel->Prepared->Frames.Contains(MeshFrameIndex))
                {
                    Parts = MoveTemp(VehicleModel->Prepared->Frames[MeshFrameIndex]);
                    VehicleModel->Prepared->Frames.Remove(MeshFrameIndex);
                }
                else
                {
                    CSV_SCOPED_TIMING_STAT(SaUnreal, CarMeshDataOnGameThread);
                    Parts = PrepareFrame(*VehicleModel, *MeshFrame);
                }
                for (FPreparedFrameMesh& Part : Parts)
                {
                    FSharedFrameMesh Entry;
                    Entry.Damaged = Part.Damaged;
                    Entry.Materials = MoveTemp(Part.Materials);
                    Entry.Mesh.Reset(MakeFrameMesh(MoveTemp(Part.RenderData)));
                    Shared->Add(MoveTemp(Entry));
                }
            }
            for (const FSharedFrameMesh& Entry : *Shared)
            {
                UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
                Component->SetMobility(EComponentMobility::Movable);
                Component->SetStaticMesh(Entry.Mesh.Get());
                for (int32 Slot = 0; Slot < Entry.Materials.Num(); ++Slot)
                {
                    if (Materials.IsValidIndex(Entry.Materials[Slot]))
                    {
                        Component->SetMaterial(Slot, Materials[Entry.Materials[Slot]]);
                    }
                }
                // The damaged atomics stay hidden until the damage manager shows them.
                Component->SetVisibility(!Entry.Damaged);
                Component->SetupAttachment(Root);
                SaRenderOnly(*Component);
                Component->RegisterComponent();
                FrameMeshes.Add(Component);
                FrameOfMesh.Add(F);
                WheelOfMesh.Add(Wheel);
                DamagedOfMesh.Add(Entry.Damaged ? 1 : 0);
            }
            continue;
        }
        UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this);
        Component->SetupAttachment(Root);
        SaRenderOnly(*Component);
        Component->RegisterComponent();
        for (int32 Section = 0; Section < MeshFrame->Meshes.Num(); ++Section)
        {
            const FSaVehicleMesh& Mesh = MeshFrame->Meshes[Section];
            TArray<FVector> Positions, Normals;
            TArray<FVector2D> Uvs, Uvs1, Night0, Night1, BlendUvs1;
            TArray<FLinearColor> Colours;
            for (int32 V = 0; V < Mesh.Positions.Num(); ++V)
            {
                // Model space in metres to the component's centimetres, mirrored like the world.
                Positions.Add(FVector(Mesh.Positions[V].X, -Mesh.Positions[V].Y, Mesh.Positions[V].Z) * 100.0);
                Normals.Add(FVector(Mesh.Normals[V].X, -Mesh.Normals[V].Y, Mesh.Normals[V].Z));
                Uvs.Add(FVector2D(Mesh.Uvs[V]));
                // M_GtaWorld_Alpha (glass): no prelight, the ambient lights it; alpha 1.
                Colours.Add(FLinearColor(0, 0, 0, 1));
                Night0.Add(FVector2D(0, 0));
                Night1.Add(FVector2D(0, 1));
                Uvs1.Add(Mesh.Uvs1.IsValidIndex(V) ? FVector2D(Mesh.Uvs1[V]) : FVector2D::ZeroVector);
            }
            if (VehicleModel->Materials.IsValidIndex(Mesh.Material) && VehicleModel->Materials[Mesh.Material].Blend)
            {
                BlendUvs1 = Uvs1; // UV 3, for M_GtaCarVertex_Alpha (BuildFrameRenderData)
            }
            // M_GtaCarVertex reads UV set 1 for the wave reflection; the glass material reads
            // its night pair there.
            const bool CarMaterial = GpuLighting && VehicleModel->Materials.IsValidIndex(Mesh.Material) &&
                !VehicleModel->Materials[Mesh.Material].Blend;
            const bool Lit = VertexLighting && VehicleModel->Materials.IsValidIndex(Mesh.Material) &&
                !VehicleModel->Materials[Mesh.Material].Blend;
            if (Lit)
            {
                // The material colour (paint or baseColorFactor) in the game's bytes, as
                // M_GtaPed reads BaseColorFactor; the lighting multiplies it per vertex.
                FLinearColor Factor = VehicleModel->Materials[Mesh.Material].Factor;
                const int32 Paint = VehicleModel->Materials[Mesh.Material].Paint;
                if (Paint == 1 || Paint == 2)
                {
                    Factor = PaintColours[Paint - 1];
                }
                const FColor Bytes = Factor.ToFColor(true);
                FLitSection& L = LitSections.AddDefaulted_GetRef();
                L.Component = FrameMeshes.Num();
                L.Section = Section;
                L.Positions = Positions;
                L.Normals = Normals;
                L.Uvs = Uvs;
                L.Material = {Bytes.R / 255.f, Bytes.G / 255.f, Bytes.B / 255.f};
                L.Paint = Paint == 1 || Paint == 2 ? Paint : 0;
                for (const FVector3f& N : Mesh.Normals)
                {
                    L.ModelNormals.Add({N.X, N.Y, N.Z});
                }
                TArray<FColor> White;
                White.Init(FColor::White, Positions.Num());
                Component->CreateMeshSection(Section, Positions, Mesh.Triangles, Normals, Uvs, White,
                    TArray<FProcMeshTangent>(), false);
            }
            else
            {
                Component->CreateMeshSection_LinearColor(Section, Positions, Mesh.Triangles, Normals, Uvs,
                    CarMaterial ? Uvs1 : Night0, Night1, BlendUvs1, Colours, TArray<FProcMeshTangent>(), false);
            }
            if (Materials.IsValidIndex(Mesh.Material))
            {
                Component->SetMaterial(Section, Materials[Mesh.Material]);
            }
            // The damaged atomic of a part stays hidden until the damage manager shows it.
            Component->SetMeshSectionVisible(Section, !Mesh.Damaged);
        }
        FrameMeshes.Add(Component);
        FrameOfMesh.Add(F);
        WheelOfMesh.Add(Wheel);
        DamagedOfMesh.Add(-1);
    }
}

void ASaVehicle::SnapshotVisual()
{
    FVisualPose Pose;
    Pose.Chassis = State.matrix;
    Pose.WheelRotation = State.wheelRotation;
    Pose.WheelPosition = State.wheelPosition;
    Pose.SteerAngle = State.steerAngle;
    Pose.SecondSteerAngle = State.secondSteerAngle;
    Pose.BarSteer = State.bike.barSteerAngle;
    Pose.Lean = State.bike.leanAngle;
    Pose.Crank = State.bike.crankAngle;
    Pose.PedalAngleLeft = State.bike.pedalAngleLeft;
    Pose.PedalAngleRight = State.bike.pedalAngleRight;
    Pose.Plane = State.plane;
    Pose.MoveSpeed = State.moveSpeed;
    Pose.MainRotor = State.heli.rotorAngle;
    Pose.TailRotor = State.heli.tailRotorAngle;
    for (int32 D = 0; D < 4; ++D)
    {
        Pose.DoorOpenAngle[D] = DoorOpenAngle[D];
    }
    Pose.bValid = true;
    VisualPrevious = VisualCurrent.bValid ? VisualCurrent : Pose;
    VisualCurrent = Pose;
    SnapshotDamage();
    LogBmxPedals();
}

void ASaVehicle::ResnapshotVisual()
{
    if (!VisualCurrent.bValid)
    {
        SnapshotVisual();
        return;
    }
    const FVisualPose Previous = VisualPrevious;
    const std::array<sa::Matrix, sa::CarNode::kCount> DamagePrevious = DamageFramesPrevious;
    SnapshotVisual();
    VisualPrevious = Previous;
    DamageFramesPrevious = DamagePrevious;
}

void ASaVehicle::UpdateVisual()
{
    VisualCurrent.bValid = false;
    SnapshotVisual();
    DrawVisual(1.f);
}

void ASaVehicle::SetPedShadowStencil(bool bOn, int32 Value)
{
    for (UMeshComponent* Mesh : FrameMeshes)
    {
        if (!Mesh || (Mesh->bRenderCustomDepth == bOn && (!bOn || Mesh->CustomDepthStencilValue == Value)))
        {
            continue;
        }
        Mesh->SetRenderCustomDepth(bOn);
        if (bOn)
        {
            Mesh->SetCustomDepthStencilValue(Value);
        }
    }
}

void ASaVehicle::ApplyHiddenMeshes()
{
    // The fade's alpha 0 hides the clump; the InvisibleCars cheat keeps only the wheels of an
    // automobile, nothing of a boat (CAutomobile::Render 0x6A2B4B, CBoat::Render 0x6F0226).
    for (int32 I = 0; I < FrameMeshes.Num(); ++I)
    {
        if (UMeshComponent* Component = FrameMeshes[I])
        {
            const bool bCheatHides = InvisibleCarsDraw == 2 ||
                (InvisibleCarsDraw == 1 && !(WheelOfMesh.IsValidIndex(I) && WheelOfMesh[I] >= 0));
            // CHeli::Render's rotor alpha (only 0 and 255 are given) and CPlane's hidden wheels.
            const int32 Rotor = FrameOfMesh.IsValidIndex(I) ? VehicleModel->Frames[FrameOfMesh[I]].HeliRotor : INDEX_NONE;
            const bool bRotorHidden = Rotor != INDEX_NONE && HeliRotorAlpha[static_cast<std::size_t>(Rotor)] == 0;
            const int32 Wheel = WheelOfMesh.IsValidIndex(I) ? WheelOfMesh[I] : INDEX_NONE;
            const bool bWheelHidden = Wheel >= 0 && Wheel < 4 && State.kind == sa::VehicleKind::Plane &&
                (PlaneHiddenWheels & (1u << Wheel)) != 0;
            Component->SetHiddenInGame(DrawnClumpAlpha == 0 || bCheatHides || bRotorHidden || bWheelHidden);
        }
    }
}

void ASaVehicle::SetClumpAlpha(int32 Alpha)
{
    Alpha = FMath::Clamp(Alpha, 0, 255);
    const int32 Before = DrawnClumpAlpha;
    if (Alpha == Before && (Alpha == 0 || Alpha == 255))
    {
        return;
    }
    DrawnClumpAlpha = Alpha;
    if ((Alpha == 0) != (Before == 0))
    {
        ApplyHiddenMeshes();
    }
    UMaterialInterface* Parent = FadeParent.Get();
    if (!Parent)
    {
        // Without M_GtaCarVertex_Alpha the car's sections have no blended parent with its
        // parameters: the car pops in at full alpha after its frames at 0.
        static TSaPerRun<bool> Logged;
        if (!Logged && Alpha > 0 && Alpha < 255)
        {
            Logged = true;
            UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle: M_GtaCarVertex_Alpha is not cooked; cars fade in without blending."));
        }
        return;
    }
    // Back to the car's own materials: each blended copy maps to its original.
    if (Alpha == 255 || Alpha == 0)
    {
        TMap<UMaterialInterface*, UMaterialInterface*> Original;
        for (const TPair<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInstanceDynamic>>& Pair : FadeMaterials)
        {
            Original.Add(Pair.Value.Get(), Pair.Key.Get());
        }
        for (UMeshComponent* Component : FrameMeshes)
        {
            for (int32 Slot = 0; Component && Slot < Component->GetNumMaterials(); ++Slot)
            {
                if (UMaterialInterface* const* Own = Original.Find(Component->GetMaterial(Slot)))
                {
                    Component->SetMaterial(Slot, *Own);
                }
            }
        }
        if (Alpha == 255)
        {
            FadeMaterials.Reset();
        }
        return;
    }
    // CVisibilityPlugins::RenderAtomicWithAlpha (0x732480): each material's colour alpha times
    // the clump's for the draw. The copies take the materials' parameters again every frame
    // (the lights, the env map transform), then the scaled colour.
    const float Scale = static_cast<float>(Alpha) / 255.f;
    TMap<UMaterialInterface*, UMaterialInstanceDynamic*> SourceOf;
    for (const TPair<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInstanceDynamic>>& Pair : FadeMaterials)
    {
        SourceOf.Add(Pair.Value.Get(), Cast<UMaterialInstanceDynamic>(Pair.Key.Get()));
    }
    TSet<UMaterialInstanceDynamic*> Updated;
    const auto Refresh = [&Updated, Scale](UMaterialInstanceDynamic* Copy, UMaterialInstanceDynamic* Own)
    {
        if (!Copy || !Own || Updated.Contains(Copy))
        {
            return;
        }
        Updated.Add(Copy);
        Copy->CopyParameterOverrides(Own);
        FLinearColor Colour(1.f, 1.f, 1.f, 1.f);
        Own->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("BaseColorFactor")), Colour);
        Colour.A *= Scale;
        Copy->SetVectorParameterValue(TEXT("BaseColorFactor"), Colour);
    };
    for (UMeshComponent* Component : FrameMeshes)
    {
        for (int32 Slot = 0; Component && Slot < Component->GetNumMaterials(); ++Slot)
        {
            UMaterialInterface* Current = Component->GetMaterial(Slot);
            if (UMaterialInstanceDynamic* const* Source = SourceOf.Find(Current))
            {
                // Already the blended copy of the car's material.
                Refresh(Cast<UMaterialInstanceDynamic>(Current), *Source);
                continue;
            }
            UMaterialInstanceDynamic* Own = Cast<UMaterialInstanceDynamic>(Current);
            if (!Own)
            {
                continue;
            }
            TObjectPtr<UMaterialInstanceDynamic>& Copy = FadeMaterials.FindOrAdd(Own);
            if (!Copy)
            {
                Copy = UMaterialInstanceDynamic::Create(Parent, this);
                SourceOf.Add(Copy.Get(), Own);
            }
            Refresh(Copy.Get(), Own);
            Component->SetMaterial(Slot, Copy.Get());
        }
    }
}

void ASaVehicle::DrawVisual(float Alpha)
{
    if (!VisualCurrent.bValid)
    {
        return;
    }
    {
        const int32 VehicleType = State.kind == sa::VehicleKind::Boat ? 5
            : (State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx) ? 9 : 0;
        const int32 SubType = State.kind == sa::VehicleKind::Heli ? 3 : State.kind == sa::VehicleKind::Plane ? 4 : 0;
        const uint8 Draw = static_cast<uint8>(
            sa::InvisibleCarsRender(SaCheatActive(GetWorld(), sa::cheat::InvisibleCars), VehicleType, SubType));
        if (Draw != InvisibleCarsDraw)
        {
            InvisibleCarsDraw = Draw;
            ApplyHiddenMeshes();
        }
    }
    if (State.kind == sa::VehicleKind::Heli)
    {
        RenderHeliRotors();
    }
    // -SaVehicleExtrasLog (diagnostic): the extras this car draws, every drawn frame.
    const bool bExtrasLog = SaRunParam(TEXT("SaVehicleExtrasLog"));
    if (bExtrasLog && VehicleModel->NumExtras > 0)
    {
        FString Drawn;
        for (int32 I = 0; I < FrameMeshes.Num(); ++I)
        {
            const FSaVehicleFrame& Frame = VehicleModel->Frames[FrameOfMesh[I]];
            if (Frame.Kind == ESaVehicleFrameKind::Extra && FrameMeshes[I]->IsVisible())
            {
                Drawn += FString::Printf(TEXT(" %s(slot %d)"), *Frame.Name, Frame.ExtraSlot);
            }
        }
        UE_LOG(LogSaVehicle, Display, TEXT("Vehicle %s %p extras drawn:%s"), *VehicleModel->Name, this,
            Drawn.IsEmpty() ? TEXT(" none") : *Drawn);
    }
    const FVisualPose& A = VisualPrevious;
    const FVisualPose& B = VisualCurrent;
    // The chassis between the steps: position lerped, rotation slerped (Unreal axes).
    const FTransform ChassisA = ToUnreal(VehicleModel->IsBike ? BikeLeanMatrix(A.Chassis, A.Lean) : A.Chassis);
    const FTransform ChassisB = ToUnreal(VehicleModel->IsBike ? BikeLeanMatrix(B.Chassis, B.Lean) : B.Chassis);
    const FMatrix Chassis = FTransform(FQuat::Slerp(ChassisA.GetRotation(), ChassisB.GetRotation(), Alpha).GetNormalized(),
        FMath::Lerp(ChassisA.GetTranslation(), ChassisB.GetTranslation(), static_cast<double>(Alpha))).ToMatrixNoScale();
    RenderChassis = FTransform(Chassis);
    // The wheels' spin (wheelRotation is not wrapped), height and steer between the steps,
    // through the same UpdateWheelMatrix as a step: the state holds them while it runs.
    const std::array<float, 4> SavedRotation = State.wheelRotation, SavedPosition = State.wheelPosition;
    const float SavedSteer = State.steerAngle, SavedSecondSteer = State.secondSteerAngle;
    for (int32 W = 0; W < 4; ++W)
    {
        State.wheelRotation[W] = FMath::Lerp(A.WheelRotation[W], B.WheelRotation[W], Alpha);
        State.wheelPosition[W] = FMath::Lerp(A.WheelPosition[W], B.WheelPosition[W], Alpha);
    }
    State.steerAngle = FMath::Lerp(A.SteerAngle, B.SteerAngle, Alpha);
    State.secondSteerAngle = FMath::Lerp(A.SecondSteerAngle, B.SecondSteerAngle, Alpha);
    // CAutomobile::PreRender: the wheel frames (UpdateWheelMatrix), the door frames
    // (CDoor::Process via the door angles), the chassis at the entity's matrix.
    static const sa::VehicleWheel Wheels[] = {sa::VehicleWheel::FrontLeft, sa::VehicleWheel::RearLeft,
        sa::VehicleWheel::FrontRight, sa::VehicleWheel::RearRight};
    const TCHAR* DoorSides[] = {TEXT("lf"), TEXT("lr"), TEXT("rf"), TEXT("rr")};
    sa::PlanePhysicsState PlanePose=State.plane;
    PlanePose.lateral=FMath::Lerp(A.Plane.lateral,B.Plane.lateral,Alpha);
    PlanePose.pitch=FMath::Lerp(A.Plane.pitch,B.Plane.pitch,Alpha);
    PlanePose.roll=FMath::Lerp(A.Plane.roll,B.Plane.roll,Alpha);
    PlanePose.landingGear=FMath::Lerp(FMath::Abs(A.Plane.landingGear),FMath::Abs(B.Plane.landingGear),Alpha);
    PlanePose.propAngle=A.Plane.propAngle+Alpha*FMath::FindDeltaAngleRadians(A.Plane.propAngle,B.Plane.propAngle);
    const sa::PlaneSurfaceAngles PlaneAngles=sa::GetPlaneSurfaceAngles(PlanePose,State.modelId);
    // CBmx::PreRender turns the chainset and pedals each frame by the angles ProcessDrivingAnims
    // left; between the steps they move on the short arc (the crank wraps at -2 pi).
    sa::BikeFields PedalAngles;
    PedalAngles.crankAngle = A.Crank + Alpha * FMath::FindDeltaAngleRadians(A.Crank, B.Crank);
    PedalAngles.pedalAngleLeft = A.PedalAngleLeft + Alpha * FMath::FindDeltaAngleRadians(A.PedalAngleLeft, B.PedalAngleLeft);
    PedalAngles.pedalAngleRight = A.PedalAngleRight + Alpha * FMath::FindDeltaAngleRadians(A.PedalAngleRight, B.PedalAngleRight);
    for (int32 I = 0; I < FrameMeshes.Num(); ++I)
    {
        const FSaVehicleFrame& Frame = VehicleModel->Frames[FrameOfMesh[I]];
        sa::Matrix Local = Frame.Rest;
        if (VehicleModel->IsBike && (Frame.Kind == ESaVehicleFrameKind::Chainset || Frame.Kind == ESaVehicleFrameKind::Pedal))
        {
            Local = BmxPedalFrameMatrix(Frame, PedalAngles);
        }
        else if (VehicleModel->IsBike)
        {
            Local = BikeFrameMatrix(Frame, WheelOfMesh[I], FMath::Lerp(A.BarSteer, B.BarSteer, Alpha));
        }
        else if (WheelOfMesh[I] != INDEX_NONE && VehicleModel->Train)
        {
            // CTrain::PreRender's wheel spin and bogie turn are not ported: the wheels rest.
        }
        else if (Frame.Kind==ESaVehicleFrameKind::MainRotor || Frame.Kind==ESaVehicleFrameKind::TailRotor)
        {
            const bool Main=Frame.Kind==ESaVehicleFrameKind::MainRotor;
            // Presentation interpolation crosses the native negative-angle wrap on the short arc.
            const float Angle=Main ? A.MainRotor+Alpha*FMath::FindDeltaAngleRadians(A.MainRotor,B.MainRotor)
                : FMath::Lerp(A.TailRotor,B.TailRotor,Alpha);
            Local=Main ? sa::MatrixFromRotation(0.f,0.f,Angle) : sa::MatrixFromRotation(Angle,0.f,0.f);
            Local.position=Frame.Rest.position;
        }
        else if (VehicleModel->Plane && Frame.Kind >= ESaVehicleFrameKind::Propeller && Frame.Kind <= ESaVehicleFrameKind::Gear)
        {
            // CPlane::PreRender: propeller 2*phase, rudder 40 deg, elevators 25 deg,
            // ailerons +/-30 deg; Rustler gear hinges rotate about y by +/-85 deg.
            const bool Left=Frame.Side==TEXT("left");
            float Angle=0.f;
            sa::Vector3 Axis{1.f,0.f,0.f};
            if (Frame.Kind==ESaVehicleFrameKind::Propeller) {
                Angle=PlaneAngles.propeller;
                Axis={0.f,1.f,0.f};
            } else if (Frame.Kind==ESaVehicleFrameKind::Rudder) {
                Angle=PlaneAngles.rudder; Axis={0.f,0.f,1.f};
            } else if (Frame.Kind==ESaVehicleFrameKind::Elevator) {
                Angle=Left ? PlaneAngles.leftElevator : PlaneAngles.rightElevator;
            } else if (Frame.Kind==ESaVehicleFrameKind::Aileron) {
                Angle=Left ? PlaneAngles.leftAileron : PlaneAngles.rightAileron;
                if (const sa::Vector3* Hinge=VehicleModel->Dummies.Find(TEXT("aileronPos"))) {
                    sa::Vector3 RightPivot=Frame.Rest.position;
                    for (const FSaVehicleFrame& Other : VehicleModel->Frames)
                        if (Other.Kind==ESaVehicleFrameKind::Aileron && Other.Side==TEXT("right")) RightPivot=Other.Rest.position;
                    Axis={Hinge->x-RightPivot.x,Hinge->y-RightPivot.y,Hinge->z-RightPivot.z};
                    if (Left) Axis.x=-Axis.x;
                    const float Length=FMath::Sqrt(Axis.x*Axis.x+Axis.y*Axis.y+Axis.z*Axis.z);
                    if (Length>0.f) { Axis.x/=Length;Axis.y/=Length;Axis.z/=Length; }
                    else Axis={1.f,0.f,0.f};
                }
            } else if (Frame.Kind==ESaVehicleFrameKind::Gear && State.modelId==476) {
                Angle=Left ? PlaneAngles.leftGear : PlaneAngles.rightGear;Axis={0.f,1.f,0.f};
            }
            const FQuat4f Q(FVector3f(Axis.x,Axis.y,Axis.z),Angle);
            const auto Rotate=[&Q](const sa::Vector3& V) {
                const FVector3f R=Q.RotateVector(FVector3f(V.x,V.y,V.z));return sa::Vector3{R.X,R.Y,R.Z};
            };
            Local.right=Rotate(Frame.Rest.right);Local.forward=Rotate(Frame.Rest.forward);Local.up=Rotate(Frame.Rest.up);
        }
        else if (WheelOfMesh[I] != INDEX_NONE)
        {
            Local = sa::VehicleWheelMatrix(State, Wheels[WheelOfMesh[I]], Frame.Rest.position);
        }
        else if (DamageFrame(Frame, Alpha, Local))
        {
            // A door, bonnet or boot the damage manager lets swing (CAutomobile::ProcessSwingingDoor).
        }
        else if (Frame.Kind == ESaVehicleFrameKind::Door)
        {
            for (int32 D = 0; D < 4; ++D)
            {
                const float Angle = FMath::Lerp(A.DoorOpenAngle[D], B.DoorOpenAngle[D], Alpha);
                if (Frame.Side == DoorSides[D] && Angle != 0.f)
                {
                    // CDoor rotates the frame about its z axis (the hinge).
                    const sa::Matrix Turn = sa::MatrixFromRotation(0.f, 0.f, Angle);
                    sa::Matrix Rotated = sa::Multiply(Local, Turn);
                    Rotated.position = Local.position;
                    Local = Rotated;
                }
            }
        }
        if (VehicleModel->Plane && VehicleModel->Frames.IsValidIndex(Frame.Parent) &&
            VehicleModel->Frames[Frame.Parent].Kind==ESaVehicleFrameKind::Gear && State.modelId==476)
        {
            const FSaVehicleFrame& GearFrame=VehicleModel->Frames[Frame.Parent];
            sa::Matrix GearTurn=sa::MatrixFromRotation(0.f,
                GearFrame.Side==TEXT("left") ? PlaneAngles.leftGear : PlaneAngles.rightGear,0.f);
            GearTurn.position=GearFrame.Rest.position;
            sa::Matrix RestInverse;RestInverse.position={-GearFrame.Rest.position.x,-GearFrame.Rest.position.y,-GearFrame.Rest.position.z};
            Local=sa::Multiply(sa::Multiply(GearTurn,RestInverse),Local);
        }
        // The frame in the chassis (Unreal axes, row vectors: local, then the chassis).
        const FMatrix LocalU(FVector(Local.right.x, -Local.right.y, Local.right.z),
            FVector(-Local.forward.x, Local.forward.y, -Local.forward.z), FVector(Local.up.x, -Local.up.y, Local.up.z),
            FVector(Local.position.x * 100.0, -Local.position.y * 100.0, Local.position.z * 100.0));
        const FMatrix Drawn = LocalU * Chassis;
        FrameMeshes[I]->SetWorldTransform(FTransform(Drawn));
        // The drawn frame's axes back in GTA axes, for the vertex lighting below.
        const FVector X = Drawn.GetScaledAxis(EAxis::X), Y = Drawn.GetScaledAxis(EAxis::Y), Z = Drawn.GetScaledAxis(EAxis::Z);
        sa::Matrix FrameMatrix;
        FrameMatrix.right = {static_cast<float>(X.X), -static_cast<float>(X.Y), static_cast<float>(X.Z)};
        FrameMatrix.forward = {-static_cast<float>(Y.X), static_cast<float>(Y.Y), -static_cast<float>(Y.Z)};
        FrameMatrix.up = {static_cast<float>(Z.X), -static_cast<float>(Z.Y), static_cast<float>(Z.Z)};
        if (MeshMatrices.Num() <= I)
        {
            MeshMatrices.SetNum(I + 1);
        }
        MeshMatrices[I] = FrameMatrix;
    }
    // CVehicle::Render under SetupLighting's lights: each vertex normal turned into world axes.
    for (const FLitSection& L : LitSections)
    {
        const sa::Matrix& M = MeshMatrices[L.Component];
        TArray<FColor> Colours;
        Colours.SetNumUninitialized(L.ModelNormals.Num());
        for (int32 V = 0; V < L.ModelNormals.Num(); ++V)
        {
            const sa::Vector3& N = L.ModelNormals[V];
            const sa::Vector3 WorldNormal{M.right.x * N.x + M.forward.x * N.y + M.up.x * N.z,
                M.right.y * N.x + M.forward.y * N.y + M.up.y * N.z, M.right.z * N.x + M.forward.z * N.y + M.up.z * N.z};
            const sa::VertexColour C = sa::LightPedVertex(Lights, WorldNormal, L.Material);
            Colours[V] = FColor(static_cast<uint8>(FMath::RoundToInt(C.red * 255.f)),
                static_cast<uint8>(FMath::RoundToInt(C.green * 255.f)), static_cast<uint8>(FMath::RoundToInt(C.blue * 255.f)), 255);
        }
        CSV_CUSTOM_STAT(SaUnreal, ProcSectionsVehicle, 1, ECsvCustomStatOp::Accumulate);
        CastChecked<UProceduralMeshComponent>(FrameMeshes[L.Component])->UpdateMeshSection(L.Section, L.Positions, L.Normals, L.Uvs, Colours,
            TArray<FProcMeshTangent>());
    }
    State.wheelRotation = SavedRotation;
    State.wheelPosition = SavedPosition;
    State.steerAngle = SavedSteer;
    State.secondSteerAngle = SavedSecondSteer;
    // The reflections follow the drawn position: the clump frame's matrix of this render frame.
    sa::Matrix Drawn = B.Chassis;
    Drawn.position = {FMath::Lerp(A.Chassis.position.x, B.Chassis.position.x, Alpha),
        FMath::Lerp(A.Chassis.position.y, B.Chassis.position.y, Alpha),
        FMath::Lerp(A.Chassis.position.z, B.Chassis.position.z, Alpha)};
    UpdateEnvMap(Drawn);
}

void ASaVehicle::UpdateEnvMap(const sa::Matrix& Chassis)
{
    if (!GpuLighting)
    {
        return;
    }
    // CCustomCarEnvMapPipeline::CustomPipeRenderCB for each material: the texture transform,
    // the TFACTOR and the specular material, sent when they change.
    ++EnvRenderFrame;
    for (int32 Index = 0; Index < Materials.Num() && Index < EnvMaterials.Num(); ++Index)
    {
        const FSaVehicleMaterial& Source = VehicleModel->Materials[Index];
        UMaterialInstanceDynamic* Material = Materials[Index];
        if (!Material || (Source.Blend && !GpuBlendLighting) || Source.EnvFlags == 0)
        {
            continue;
        }
        FEnvMaterial& Env = EnvMaterials[Index];
        const uint32 Geometry = sa::kCarGeometryModulate | (Env.SecondUvs ? sa::kCarGeometryTextured2 : 0u);
        const sa::CarEnvMapPass Pass = sa::CarEnvMapRenderMesh(Source.EnvFlags, Env.Data, Source.Specularity, EnvAtomic,
            Chassis, EnvRenderFrame, 0, Geometry, true, FxQuality, Lights.fxEnvMapLightMult);
        // The wave's stage replaces the camera's when a material has both.
        const bool Cam = Pass.envCam && !Pass.envWave;
        const FLinearColor Transform = Pass.envWave ? FLinearColor(1.f, 1.f, Pass.waveU, Pass.waveV)
            : Cam ? FLinearColor(Pass.camScaleX, Pass.camScaleY, Pass.camU, Pass.camV) : FLinearColor(1.f, 1.f, 0.f, 0.f);
        const FLinearColor Params(Cam ? Pass.camFactor / 255.f : 0.f, Pass.envWave ? Pass.waveAlpha / 255.f : 0.f,
            Cam ? 1.f : 0.f, 0.f);
        const FLinearColor Specular(Pass.spec, Pass.power, Pass.specular ? 1.f : 0.f, 0.f);
        if (Transform != Env.Transform)
        {
            Env.Transform = Transform;
            Material->SetVectorParameterValue(TEXT("EnvTransform"), Transform);
        }
        if (Params != Env.Params)
        {
            Env.Params = Params;
            Material->SetVectorParameterValue(TEXT("EnvParams"), Params);
        }
        if (Specular != Env.Specular)
        {
            Env.Specular = Specular;
            Material->SetVectorParameterValue(TEXT("Specular"), Specular);
        }
    }
}

sa::Matrix ASaVehicle::BikeLeanMatrix(const sa::Matrix& M, float Lean) const
{
    // CBike::CalculateLeanMatrix (0x6B7150): the matrix rolled by the lean (and pitched by a
    // twentieth of it), lowered so the wheels stay on the ground.
    const sa::Matrix Roll = sa::Multiply(sa::MatrixFromRotation(0.f, Lean, 0.f),
        sa::MatrixFromRotation(FMath::Abs(Lean) * -0.05f, 0.f, 0.f));
    sa::Matrix Leaned = sa::Multiply(M, Roll);
    const float Drop = (1.f - FMath::Cos(Lean)) * State.collision.boxMin.z;
    Leaned.position = {M.position.x + M.up.x * Drop, M.position.y + M.up.y * Drop, M.position.z + M.up.z * Drop};
    return Leaned;
}

sa::Matrix ASaVehicle::BikeFrameMatrix(const FSaVehicleFrame& Frame, int32 Wheel, float BarSteer) const
{
    // CBike::PreRender's frames: the forks and handlebars turn with the bar steer, each wheel
    // spins on its axle and rides its suspension height (an approximation of the exe's fork
    // axis, docs/notes/bikes.ru.md).
    sa::Matrix Local = Frame.Rest;
    const bool Front = Frame.Side == TEXT("front") || Frame.Kind == ESaVehicleFrameKind::Handlebars;
    if ((Frame.Kind == ESaVehicleFrameKind::Forks || Frame.Kind == ESaVehicleFrameKind::Handlebars ||
            Frame.Kind == ESaVehicleFrameKind::Wheel) && Front)
    {
        Local = sa::Multiply(sa::MatrixFromRotation(0.f, 0.f, BarSteer), Local);
        Local.position = Frame.Rest.position;
    }
    if (Wheel != INDEX_NONE)
    {
        const float Spin = State.wheelRotation[static_cast<std::size_t>(Wheel)];
        sa::Matrix Spun = sa::Multiply(Local, sa::MatrixFromRotation(Spin, 0.f, 0.f));
        Spun.position = Local.position;
        Spun.position.z += State.wheelPosition[static_cast<std::size_t>(Wheel)] -
            BikeRestWheelHeight[static_cast<std::size_t>(Wheel)];
        Local = Spun;
    }
    return Local;
}

sa::Matrix ASaVehicle::RiderChassisMatrix() const
{
    return VehicleModel->IsBike ? BikeLeanMatrix(State.matrix, State.bike.leanAngle)
                              : State.matrix;
}

sa::Matrix ASaVehicle::DrawnRiderChassisMatrix(float Alpha) const
{
    if (!VehicleModel->IsBike)
    {
        return DrawnMatrix(Alpha);
    }
    if (!VisualCurrent.bValid || !VisualPrevious.bValid)
    {
        return RiderChassisMatrix();
    }
    return BikeLeanMatrix(DrawnMatrix(Alpha), FMath::Lerp(VisualPrevious.Lean, VisualCurrent.Lean, Alpha));
}

void ASaVehicle::CalculateLightingFromCollision(float DNBalance)
{
    if (VehicleModel->Train)
    {
        return; // CTrain::ProcessControl sets it from the track nodes
    }
    State.contactSurfaceBrightness = sa::VehicleContactSurfaceBrightness(State.collisionLighting, DNBalance);
}

void ASaVehicle::SetLights(const sa::EntityLights& NewLights)
{
    // NewLights come from sa::SetupLightingForEntity, scorched cars included.
    const bool Changed = std::memcmp(&Lights, &NewLights, sizeof(Lights)) != 0 || !bLightsApplied;
    Lights = NewLights;
    if (!GpuLighting || !Changed)
    {
        return;
    }
    // M_GtaCarVertex's and M_GtaCarVertex_Alpha's parameters (GTA (x, y, z) is Unreal (x, -y, z));
    // M_GtaWorld_Alpha, where it still draws the blended materials, has none and ignores them.
    const FLinearColor Ambient(Lights.ambientRed, Lights.ambientGreen, Lights.ambientBlue, 0.f);
    const FLinearColor Directional(Lights.directionalRed, Lights.directionalGreen, Lights.directionalBlue, 0.f);
    const FLinearColor At(Lights.directionalAt.x, -Lights.directionalAt.y, Lights.directionalAt.z, 0.f);
    // g_GameLight (CCustomCarEnvMapPipeline::PreRenderUpdate): along pDirect's at vector.
    const sa::CarSpecularLight Game = sa::CarEnvMapPreRenderUpdate(Lights.directionalAt);
    const FLinearColor GameLight(Game.direction.x, -Game.direction.y, Game.direction.z, 0.f);
    // The extra directional lights of CPointLights (colour with "on" in alpha, at vector) and the
    // slot RenderWare gave Direct3D light 1, which a material with a highlight loses to
    // g_GameLight (tools/ue_car_vertex_material.py, docs/notes/point-lights.ru.md).
    static const FName ExtraColourNames[] = {TEXT("ExtraColour0"), TEXT("ExtraColour1"), TEXT("ExtraColour2"),
        TEXT("ExtraColour3"), TEXT("ExtraColour4"), TEXT("ExtraColour5")};
    static const FName ExtraAtNames[] = {TEXT("ExtraAt0"), TEXT("ExtraAt1"), TEXT("ExtraAt2"), TEXT("ExtraAt3"),
        TEXT("ExtraAt4"), TEXT("ExtraAt5")};
    FLinearColor ExtraColour[sa::pointlights::kMaxExtraDirectionals];
    FLinearColor ExtraAt[sa::pointlights::kMaxExtraDirectionals];
    for (int32 Slot = 0; Slot < sa::pointlights::kMaxExtraDirectionals; ++Slot)
    {
        const sa::pointlights::ExtraDirectionalLight& L = Lights.extra.lights[static_cast<std::size_t>(Slot)];
        ExtraColour[Slot] = L.on ? FLinearColor(L.red, L.green, L.blue, 1.f) : FLinearColor(0.f, 0.f, 0.f, 0.f);
        ExtraAt[Slot] = FLinearColor(L.at.x, -L.at.y, L.at.z, 0.f);
    }
    const FLinearColor ExtraSkip(static_cast<float>(Lights.extraAtD3dIndex1), 0.f, 0.f, 0.f);
    for (UMaterialInstanceDynamic* Material : Materials)
    {
        if (Material)
        {
            Material->SetVectorParameterValue(TEXT("LightAmbient"), Ambient);
            Material->SetVectorParameterValue(TEXT("LightDirectional"), Directional);
            Material->SetVectorParameterValue(TEXT("LightAt"), At);
            Material->SetVectorParameterValue(TEXT("GameLight"), GameLight);
            for (int32 Slot = 0; Slot < sa::pointlights::kMaxExtraDirectionals; ++Slot)
            {
                Material->SetVectorParameterValue(ExtraColourNames[Slot], ExtraColour[Slot]);
                Material->SetVectorParameterValue(ExtraAtNames[Slot], ExtraAt[Slot]);
            }
            Material->SetVectorParameterValue(TEXT("ExtraSkip"), ExtraSkip);
        }
    }
    static TSaPerRun<bool> bLoggedMeshOrder;
    if (!bLoggedMeshOrder && Lights.extraAtD3dIndex1 >= 0 && Lights.extra.lights[static_cast<std::size_t>(Lights.extraAtD3dIndex1)].on)
    {
        bLoggedMeshOrder = true;
        UE_LOG(LogSaVehicle, Display, TEXT("Vehicle: the extra light at Direct3D index 1 is dropped on materials with a "
            "highlight; the later meshes of the same atomic, which in the executable lose it too (CustomPipeRenderCB "
            "switches light 1 off after a highlighted mesh), keep it (the port has no per-atomic mesh order)."));
    }
    // Materials made after this (BuildMeshes) get the lights at the next call.
    bLightsApplied = !Materials.IsEmpty();
}

std::array<std::uint8_t, 4> ASaVehicle::ChooseVehicleColour()
{
    // CVehicleModelInfo::ChooseVehicleColour (0x4C8500) as Spawn runs it: the cheat branch, else
    // the model's next pair. Its second look when the player's vehicle already has the chosen
    // colours is not ported (as at Spawn); the third and fourth colours are 0 (carcols pairs).
    std::uint8_t CheatColour = 0;
    if (sa::CheatVehicleColour(SaCheatActive(GetWorld(), sa::cheat::PinkCars), SaCheatActive(GetWorld(), sa::cheat::BlackCars),
            VehicleModel->Colours.Num(), CheatColour))
    {
        return {CheatColour, CheatColour, CheatColour, CheatColour};
    }
    int32& Last = LastColourVariation->FindOrAdd(VehicleModel->Name);
    Last = (Last + 1) % VehicleModel->Colours.Num();
    const TPair<int32, int32>& Pair = VehicleModel->Colours[Last];
    return {static_cast<std::uint8_t>(Pair.Key), static_cast<std::uint8_t>(Pair.Value), 0, 0};
}

void ASaVehicle::SetDirt(float Level)
{
    // CVehicle::m_fDirtLevel; SetDirtTextures draws the level's dirt texture on the dirt materials.
    DirtLevel = Level;
    const int32 Index = sa::cardirt::DirtTextureIndex(DirtLevel);
    for (int32 MaterialIndex = 0; VehicleModel && MaterialIndex < VehicleModel->Materials.Num() && MaterialIndex < Materials.Num();
         ++MaterialIndex)
    {
        if (VehicleModel->Materials[MaterialIndex].Dirt && Materials[MaterialIndex] && DirtTextures[Index].IsValid())
        {
            Materials[MaterialIndex]->SetTextureParameterValue(TEXT("BaseColorTexture"), DirtTextures[Index].Get());
        }
    }
}

void ASaVehicle::ClearBurnTimer()
{
    if (bDamage)
    {
        Damage.burnTimer = 0.f;
    }
}

void ASaVehicle::SetPaint(int32 Primary, int32 Secondary)
{
    const int32 Given[2] = {Primary, Secondary};
    for (int32 I = 0; I < 2; ++I)
    {
        // The case stores bytes: the index is taken modulo 256.
        const int32 Index = Given[I] & 0xFF;
        PaintIndices[I] = Index;
        const sa::CarColour C = Palette.size() > static_cast<size_t>(Index) ? Palette[Index] : sa::CarColour{255, 255, 255};
        PaintColours[I] = FLinearColor::FromSRGBColor(FColor(C.red, C.green, C.blue));
    }
    if (!VehicleModel)
    {
        return;
    }
    for (int32 MaterialIndex = 0; MaterialIndex < VehicleModel->Materials.Num() && MaterialIndex < Materials.Num(); ++MaterialIndex)
    {
        const FSaVehicleMaterial& Source = VehicleModel->Materials[MaterialIndex];
        if ((Source.Paint == 1 || Source.Paint == 2) && Materials[MaterialIndex])
        {
            const FLinearColor& Paint = PaintColours[Source.Paint - 1];
            Materials[MaterialIndex]->SetVectorParameterValue(TEXT("BaseColorFactor"),
                FLinearColor(Paint.R, Paint.G, Paint.B, Source.Factor.A));
        }
    }
    for (FLitSection& L : LitSections)
    {
        if (L.Paint == 1 || L.Paint == 2)
        {
            const FColor Bytes = PaintColours[L.Paint - 1].ToFColor(true);
            L.Material = {Bytes.R / 255.f, Bytes.G / 255.f, Bytes.B / 255.f};
        }
    }
    bLightsApplied = false; // the lit sections take the new colour at the next SetLights
}

void ASaVehicle::SetRenderLights(uint8 RenderLights)
{
    if (LampMaterials.IsEmpty())
    {
        return;
    }
    // vehiclelightson128 of the shared vehicle textures (gpWhiteTexture's neighbour in vehicle.txd),
    // loaded once for every car.
    // per-process: the texture, loaded once.
    static TStrongObjectPtr<UTexture2D> OnTexture;
    static bool bTried = false; // per-process
    if (!bTried)
    {
        bTried = true;
        FString ContentRoot;
        FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot);
        TArray<uint8> Png, Raw;
        IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
        const TSharedPtr<IImageWrapper> Wrapper = Images.CreateImageWrapper(EImageFormat::PNG);
        if (FFileHelper::LoadFileToArray(Png, *FPaths::Combine(ContentRoot, TEXT("textures/shared/vehicle/vehiclelightson128.png"))) &&
            Wrapper.IsValid() && Wrapper->SetCompressed(Png.GetData(), Png.Num()) && Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
        {
            FSaRuntimeTextureOptions Options;
            Options.Source = TEXT("VehicleLights");
            UTexture2D* Texture = SaMakeRuntimeTexture(Raw, static_cast<int32>(Wrapper->GetWidth()), static_cast<int32>(Wrapper->GetHeight()), Options);
            OnTexture.Reset(Texture);
        }
        else
        {
            UE_LOG(LogSaVehicle, Warning, TEXT("Vehicle: textures/shared/vehicle/vehiclelightson128.png is missing; "
                "lit lamps keep their texture."));
        }
    }
    // SetupLightFlags: lamp 0 (front left) is bit 2, 1 (front right) bit 1, 2 (rear left) bit 8,
    // 3 (rear right) bit 4.
    static const uint8 Bits[4] = {2, 1, 8, 4};
    for (FLampMaterial& Lamp : LampMaterials)
    {
        UMaterialInstanceDynamic* Material = Materials.IsValidIndex(Lamp.Material) ? Materials[Lamp.Material].Get() : nullptr;
        const bool bLit = (RenderLights & Bits[Lamp.Lamp & 3]) != 0;
        if (!Material || bLit == Lamp.bLit)
        {
            continue;
        }
        if (!Lamp.OffTexture.IsValid())
        {
            UTexture* Off = nullptr;
            Material->GetTextureParameterValue(FHashedMaterialParameterInfo(TEXT("BaseColorTexture")), Off);
            Lamp.OffTexture = Off;
        }
        Lamp.bLit = bLit;
        if (bLit && OnTexture.IsValid())
        {
            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), OnTexture.Get());
        }
        else if (!bLit && Lamp.OffTexture.IsValid())
        {
            Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Lamp.OffTexture.Get());
        }
        // RwSurfaceProperties {ambient 16, specular 0, diffuse 0}: the lit lamp ignores the light.
        Material->SetVectorParameterValue(TEXT("SurfaceProps"), bLit ? FLinearColor(16.f, 0.f, 0.f, 0.f) : Lamp.OffSurface);
    }
}
