// The pieces of broken objects (docs/notes/break-objects.ru.md): CObject::ObjectDamage asks for
// BreakManager_c::Add (sa::ObjectDamageResult::breakObject); this file reads the model's
// breakable geometry from its glb (the "breakable" node the converter keeps from the
// BreakablePlugin), feeds the core's sa::BreakManager, steps it once per simulation step as
// CGame::Process does and draws the pieces as BreakObject_c::Render does with Fx_c's
// immediate-mode triangles: the vertex colours, the texture of the piece's material, the alpha
// from its timer.
#include "SaBootstrapGameMode.h"
#include "SaRuntimeTexture.h"

#include "BreakObject.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "Misc/CommandLine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "SaGlb.h"
#include "SaVehicle.h"
#include "SaWorldStreamer.h"
#include "UObject/StrongObjectPtr.h"
#include "SaRenderOnly.h"
#include "Async/Async.h"
#include "Misc/CoreDelegates.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaBreak, Log, All);

// The breakable geometry of a model and the textures of its materials; null when the model has
// none (BreakObject_c::Init then fails, as with a model without the plugin).
struct FSaBreakModel
{
    sa::BreakableGeometry Geometry;
    TArray<TStrongObjectPtr<UTexture2D>> Textures;
};

struct ASaBootstrapGameMode::FBreakHost
{
    TMap<int32, TSharedPtr<FSaBreakModel>> Models;
    TMap<FString, FString> GlbByName;  // lower-case model name -> objects/<ide>/<name>.glb
    bool bScanned{};
    sa::BreakManager Manager;
    // The group matrices of each slot before the last step, for the drawing between steps.
    TArray<TArray<sa::AnimRwMatrix>> Previous;
    TStrongObjectPtr<UMaterialInterface> Parent;
    TMap<UTexture2D*, TStrongObjectPtr<UMaterialInstanceDynamic>> Materials;
    TWeakObjectPtr<UProceduralMeshComponent> Mesh;
    TSet<FString> Logged;
};

namespace
{
// glTF axes to the game's: x, -z, y (SaVehicleContent's Gta()).
sa::Vector3 GtaAxes(const TArray<double>& V)
{
    return {static_cast<float>(V[0]), static_cast<float>(-V[2]), static_cast<float>(V[1])};
}

UTexture2D* PngTexture(const TArray<uint8>& Bytes)
{
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    TArray<uint8> Raw;
    if (!Png.IsValid() || !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        return nullptr;
    }
    FSaRuntimeTextureOptions Options;
    Options.Source = TEXT("BreakObjects");
    return SaMakeRuntimeTexture(Raw, static_cast<int32>(Png->GetWidth()), static_cast<int32>(Png->GetHeight()), Options);
}

// The texture of a glTF material: its base colour image, embedded or beside the glb.
UTexture2D* MaterialTexture(const FSaGlb& Glb, const FString& Path, int32 MaterialIndex)
{
    const TArray<TSharedPtr<FJsonValue>>* Materials;
    const TArray<TSharedPtr<FJsonValue>>* Textures;
    const TArray<TSharedPtr<FJsonValue>>* Images;
    if (!Glb.Json->TryGetArrayField(TEXT("materials"), Materials) || !Materials->IsValidIndex(MaterialIndex) ||
        !Glb.Json->TryGetArrayField(TEXT("textures"), Textures) || !Glb.Json->TryGetArrayField(TEXT("images"), Images))
    {
        return nullptr;
    }
    const TSharedPtr<FJsonObject>* Pbr;
    const TSharedPtr<FJsonObject>* Base;
    int32 TextureIndex, Source;
    if (!(*Materials)[MaterialIndex]->AsObject()->TryGetObjectField(TEXT("pbrMetallicRoughness"), Pbr) ||
        !(*Pbr)->TryGetObjectField(TEXT("baseColorTexture"), Base) || !(*Base)->TryGetNumberField(TEXT("index"), TextureIndex) ||
        !Textures->IsValidIndex(TextureIndex) || !(*Textures)[TextureIndex]->AsObject()->TryGetNumberField(TEXT("source"), Source) ||
        !Images->IsValidIndex(Source))
    {
        return nullptr;
    }
    const TSharedPtr<FJsonObject> Image = (*Images)[Source]->AsObject();
    TArray<uint8> Bytes;
    int32 View;
    FString Uri;
    if (Image->TryGetNumberField(TEXT("bufferView"), View))
    {
        SaGlbBufferView(Glb, View, Bytes);
    }
    else if (Image->TryGetStringField(TEXT("uri"), Uri))
    {
        FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(FPaths::GetPath(Path), Uri));
    }
    return Bytes.IsEmpty() ? nullptr : PngTexture(Bytes);
}

// The breakable node of a model's glb as BreakInfo_t: one primitive per breakable material, in
// material order, over the shared vertex arrays.
TSharedPtr<FSaBreakModel> ReadBreakable(const FString& Path, FString& Problem)
{
    FSaGlb Glb;
    if (!SaReadGlb(Path, Glb, Problem))
    {
        return nullptr;
    }
    const TArray<TSharedPtr<FJsonValue>>& Nodes = Glb.Json->GetArrayField(TEXT("nodes"));
    for (const TSharedPtr<FJsonValue>& NodeValue : Nodes)
    {
        const TSharedPtr<FJsonObject> Node = NodeValue->AsObject();
        const TSharedPtr<FJsonObject> Data = SaGlbGtasa(Node);
        FString Role;
        int32 MeshIndex;
        if (!Data || !Data->TryGetStringField(TEXT("role"), Role) || Role != TEXT("breakable") ||
            !Node->TryGetNumberField(TEXT("mesh"), MeshIndex))
        {
            continue;
        }
        auto Model = MakeShared<FSaBreakModel>();
        sa::BreakableGeometry& G = Model->Geometry;
        const TSharedPtr<FJsonObject>* Breakable;
        double Rule = 0.0;
        if (Data->TryGetObjectField(TEXT("breakable"), Breakable))
        {
            (*Breakable)->TryGetNumberField(TEXT("positionRule"), Rule);
        }
        G.positionRule = static_cast<std::uint32_t>(Rule);
        const TSharedPtr<FJsonObject> Mesh = Glb.Json->GetArrayField(TEXT("meshes"))[MeshIndex]->AsObject();
        const TArray<TSharedPtr<FJsonValue>>& Primitives = Mesh->GetArrayField(TEXT("primitives"));
        const TArray<TSharedPtr<FJsonValue>>* Materials = nullptr;
        Glb.Json->TryGetArrayField(TEXT("materials"), Materials);
        int32 SharedPositions = -1;
        for (int32 P = 0; P < Primitives.Num(); ++P)
        {
            const TSharedPtr<FJsonObject> Primitive = Primitives[P]->AsObject();
            const TSharedPtr<FJsonObject> Attributes = Primitive->GetObjectField(TEXT("attributes"));
            const int32 PositionAccessor = Attributes->GetIntegerField(TEXT("POSITION"));
            if (SharedPositions < 0)
            {
                SharedPositions = PositionAccessor;
                TArray<TArray<double>> Positions, Uvs, Colours;
                SaGlbAccessor(Glb, PositionAccessor, Positions);
                int32 Accessor;
                if (Attributes->TryGetNumberField(TEXT("TEXCOORD_0"), Accessor))
                {
                    SaGlbAccessor(Glb, Accessor, Uvs);
                }
                // COLOR_0 is the prelight as linear light (the converter decoded the DFF's sRGB
                // bytes; tools/world_glb.py reads it the same way): back to the game's bytes.
                if (Attributes->TryGetNumberField(TEXT("COLOR_0"), Accessor) && !SaGlbAccessorUnit(Glb, Accessor, Colours))
                {
                    Problem = TEXT("COLOR_0 is neither float nor normalised integers");
                    return nullptr;
                }
                for (int32 V = 0; V < Positions.Num(); ++V)
                {
                    G.vertices.push_back(GtaAxes(Positions[V]));
                    G.texCoords.push_back(Uvs.IsValidIndex(V) ? std::array<float, 2>{static_cast<float>(Uvs[V][0]),
                                                                    static_cast<float>(Uvs[V][1])}
                                                              : std::array<float, 2>{0.f, 0.f});
                    std::array<std::uint8_t, 4> C{255, 255, 255, 255};
                    if (Colours.IsValidIndex(V))
                    {
                        for (int32 K = 0; K < 4 && K < Colours[V].Num(); ++K)
                        {
                            const double Linear = FMath::Clamp(Colours[V][K], 0.0, 1.0);
                            const double Encoded = K == 3 ? Linear
                                : Linear <= 0.0031308 ? Linear * 12.92 : 1.055 * FMath::Pow(Linear, 1.0 / 2.4) - 0.055;
                            C[K] = static_cast<std::uint8_t>(FMath::Clamp(FMath::RoundToInt(Encoded * 255.0), 0, 255));
                        }
                    }
                    G.colours.push_back(C);
                }
            }
            else if (PositionAccessor != SharedPositions)
            {
                Problem = TEXT("the breakable primitives do not share one vertex array");
                return nullptr;
            }
            TArray<TArray<double>> Indices;
            SaGlbAccessor(Glb, Primitive->GetIntegerField(TEXT("indices")), Indices);
            for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
            {
                G.triangles.push_back({static_cast<std::uint16_t>(Indices[I][0]), static_cast<std::uint16_t>(Indices[I + 1][0]),
                                       static_cast<std::uint16_t>(Indices[I + 2][0])});
                G.triangleMaterials.push_back(static_cast<std::uint16_t>(P));
            }
            // RwSurfaceProperties: ambient, specular, diffuse.
            std::array<float, 3> Props{1.f, 1.f, 1.f};
            int32 MaterialIndex = -1;
            if (Primitive->TryGetNumberField(TEXT("material"), MaterialIndex) && Materials && Materials->IsValidIndex(MaterialIndex))
            {
                if (const TSharedPtr<FJsonObject> Extras = SaGlbGtasa((*Materials)[MaterialIndex]->AsObject()))
                {
                    const TSharedPtr<FJsonObject>* Surface;
                    if (Extras->TryGetObjectField(TEXT("surfaceProperties"), Surface))
                    {
                        double A = 1.0, S = 1.0, D = 1.0;
                        (*Surface)->TryGetNumberField(TEXT("ambient"), A);
                        (*Surface)->TryGetNumberField(TEXT("specular"), S);
                        (*Surface)->TryGetNumberField(TEXT("diffuse"), D);
                        Props = {static_cast<float>(A), static_cast<float>(S), static_cast<float>(D)};
                    }
                }
            }
            G.surfaceProperties.push_back(Props);
            Model->Textures.Add(TStrongObjectPtr<UTexture2D>(MaterialIndex >= 0 ? MaterialTexture(Glb, Path, MaterialIndex) : nullptr));
        }
        G.materialCount = static_cast<std::uint16_t>(Primitives.Num());
        return Model;
    }
    return nullptr;
}

sa::AnimRwMatrix LtmOf(const sa::Matrix& M)
{
    sa::AnimRwMatrix R;
    R.right = M.right;
    R.up = M.forward;
    R.at = M.up;
    R.pos = M.position;
    R.flags = 3;  // rwMATRIXTYPEORTHONORMAL, as a placed object's frame
    return R;
}

sa::Vector3 Apply(const sa::AnimRwMatrix& M, const sa::Vector3& V)
{
    return {M.right.x * V.x + M.up.x * V.y + M.at.x * V.z + M.pos.x, M.right.y * V.x + M.up.y * V.y + M.at.y * V.z + M.pos.y,
            M.right.z * V.x + M.up.z * V.y + M.at.z * V.z + M.pos.z};
}
}

namespace
{
// Bug 335 (ADR 0190): the lower-case model name -> glb path map of objects/, scanned on a worker
// from the start (SaStartBreakModelScan) instead of on the game thread at the first break, where
// walking thousands of files held a frame for ~30 ms.
TFuture<TMap<FString, FString>> GBreakModelScan;
FString GBreakModelScanRoot;
}

void SaStartBreakModelScan(const FString& ContentRoot)
{
    if (GBreakModelScan.IsValid() && GBreakModelScanRoot == ContentRoot)
    {
        return;
    }
    // Bug 346: the future must not outlive the engine. Left to the C++ static destructors, its
    // state returns its sync event to FPlatformProcess's event pool after that pool is gone; the
    // null read in FLockFreePointerListLIFORoot::Push then reaches UE's crash handler, which no
    // longer works either and ends the process with ECrashExitCodes::CrashReporterCrashed
    // (777003) after "LogExit: Exiting.". It is released before the core modules shut down; the
    // scan is kept across levels until then.
    static bool bReleaseRegistered = false;
    if (!bReleaseRegistered)
    {
        bReleaseRegistered = true;
        FCoreDelegates::OnEnginePreExit.AddLambda([]
        {
            if (GBreakModelScan.IsValid())
            {
                GBreakModelScan.Wait();
                GBreakModelScan.Reset();
            }
            GBreakModelScanRoot.Reset();
        });
    }
    GBreakModelScanRoot = ContentRoot;
    GBreakModelScan = Async(EAsyncExecution::ThreadPool, [Root = ContentRoot]
    {
        TArray<FString> Files;
        IFileManager::Get().FindFilesRecursive(Files, *FPaths::Combine(Root, TEXT("objects")), TEXT("*.glb"), true, false);
        TMap<FString, FString> ByName;
        for (const FString& File : Files)
        {
            ByName.Add(FPaths::GetBaseFilename(File).ToLower(), File);
        }
        return ByName;
    });
}

void ASaBootstrapGameMode::BreakObject(std::int32_t Entity, const sa::ObjectDamageResult& Result)
{
    if (!PedPhysicsWorld)
    {
        return;
    }
    if (!BreakHost)
    {
        BreakHost = MakeShared<FBreakHost>();
        BreakHost->Previous.SetNum(sa::BreakManager::kSlots);
        BreakHost->Manager.rand = [this] { return static_cast<std::int32_t>(Random.Next()); };
        BreakHost->Manager.groundBelow = [this](const sa::Vector3& Origin, float& Z, sa::Vector3& Normal)
        {
            // CWorld::ProcessVerticalLine(origin, -1000, ..., buildings only).
            sa::CollisionWorld::Query Query;
            Query.buildings = true;
            sa::ColPoint Point;
            std::int32_t Hit = -1;
            if (!Collision.ProcessVerticalLine(Origin, -1000.f, Point, Hit, Query))
            {
                return false;
            }
            Z = Point.point.z;
            Normal = Point.normal;
            return true;
        };
    }
    FBreakHost& Host = *BreakHost;
    const sa::PedPhysicsObject& Object = PedPhysicsWorld->Object(Entity);
    const sa::IdeModel* Ide = Streamer ? Streamer->Streaming().Model(Object.modelId) : nullptr;
    TSharedPtr<FSaBreakModel> Model;
    if (TSharedPtr<FSaBreakModel>* Found = Host.Models.Find(Object.modelId))
    {
        Model = *Found;
    }
    else if (Ide && Ide->kind != sa::IdeKind::AnimatedObject)
    {
        // BreakObject_c::Init reads an atomic's geometry only; a clump has no breakable data.
        if (!Host.bScanned)
        {
            Host.bScanned = true;
            SaStartBreakModelScan(BreakContentRoot); // no-op when BeginPlay started it
            Host.GlbByName = GBreakModelScan.Get(); // waits only if a break comes before the scan ends
        }
        const FString Name = FString(UTF8_TO_TCHAR(Ide->name.c_str())).ToLower();
        FString Problem;
        if (const FString* Path = Host.GlbByName.Find(Name))
        {
            Model = ReadBreakable(*Path, Problem);
        }
        if (!Problem.IsEmpty())
        {
            UE_LOG(LogSaBreak, Warning, TEXT("Break: %s: %s."), *Name, *Problem);
        }
        Host.Models.Add(Object.modelId, Model);
    }
    sa::BreakObjectSource Source;
    const sa::Matrix& M = PedPhysicsWorld->ObjectMatrix(Entity);
    Source.matrix = M;
    Source.ltm = LtmOf(M);
    const sa::ColModel& Col = Collision.Model(Collision.BuildingAt(Entity).model);
    Source.boundingMin = Col.boxMin;
    Source.boundingMax = Col.boxMax;
    Source.produceSparks = Object.info.sparksOnImpact != 0;
    Source.modelId = Object.modelId;
    Source.ambient = {TimeCycle.AmbientRed(), TimeCycle.AmbientGreen(), TimeCycle.AmbientBlue()};
    const bool bAdded = Host.Manager.Add(Source, Model ? &Model->Geometry : nullptr, &Result.breakVelocity,
        Result.breakVelocityRand, Result.breakJustFaces);
    UE_LOG(LogSaBreak, Display, TEXT("Break: %s (entity %d) %s at %.2f, %.2f, %.2f%s."),
        Ide ? UTF8_TO_TCHAR(Ide->name.c_str()) : TEXT("?"), Entity,
        bAdded ? TEXT("breaks into pieces") : TEXT("has no breakable geometry or free slot, nothing is drawn"), M.position.x,
        M.position.y, M.position.z, Result.breakJustFaces ? TEXT(" (just the faces)") : TEXT(""));
    if (bAdded)
    {
        for (int32 Slot = 0; Slot < sa::BreakManager::kSlots; ++Slot)
        {
            const sa::BreakObject& O = Host.Manager.objects[Slot];
            if (O.active && O.age == 0 && Host.Previous[Slot].Num() != static_cast<int32>(O.groups.size()))
            {
                Host.Previous[Slot].Reset();
                for (const sa::BreakGroup& G : O.groups)
                {
                    Host.Previous[Slot].Add(G.matrix);
                }
            }
        }
    }
}

void ASaBootstrapGameMode::StepBreakObjects()
{
    if (!BreakHost)
    {
        return;
    }
    FBreakHost& Host = *BreakHost;
    for (int32 Slot = 0; Slot < sa::BreakManager::kSlots; ++Slot)
    {
        const sa::BreakObject& O = Host.Manager.objects[Slot];
        Host.Previous[Slot].Reset();
        for (const sa::BreakGroup& G : O.groups)
        {
            Host.Previous[Slot].Add(G.matrix);
        }
    }
    // CGame::Process: BreakManager_c::Update(CTimer::ms_fTimeStep).
    Host.Manager.Update(Timer.State().timeStep, Rate);
    if (!Host.Manager.impacts.empty() && !Host.Logged.Contains(TEXT("impacts")))
    {
        Host.Logged.Add(TEXT("impacts"));
        UE_LOG(LogSaBreak, Display, TEXT("Break: not ported, the dust particles (FxSystem_c::AddParticle) and sparks of a "
            "piece hitting the ground."));
    }
    Host.Manager.impacts.clear();
    if (bLogBreakObjects)
    {
        bool bAny = false;
        for (const sa::BreakObject& O : Host.Manager.objects)
        {
            bAny = bAny || O.active;
        }
        if (bAny && PlayerInVehicle && Vehicle)
        {
            const sa::Vector3& V = Vehicle->Physics().moveSpeed;
            UE_LOG(LogSaBreak, Display, TEXT("Break: car speed %.4f (%.4f, %.4f, %.4f)."),
                FMath::Sqrt(V.x * V.x + V.y * V.y + V.z * V.z), V.x, V.y, V.z);
        }
        for (int32 Slot = 0; Slot < sa::BreakManager::kSlots; ++Slot)
        {
            const sa::BreakObject& O = Host.Manager.objects[Slot];
            for (int32 G = 0; O.active && G < static_cast<int32>(O.groups.size()); ++G)
            {
                const sa::AnimRwMatrix& M = O.groups[G].matrix;
                UE_LOG(LogSaBreak, Display, TEXT("Break: slot %d age %d group %d at %.3f, %.3f, %.3f, at %.3f, %.3f, %.3f, rest %d, timer %d."),
                    Slot, O.age, G, M.pos.x, M.pos.y, M.pos.z, M.at.x, M.at.y, M.at.z, O.groups[G].atRest ? 1 : 0,
                    O.groups[G].timer);
            }
        }
    }
}

void ASaBootstrapGameMode::DrawBreakObjects(float Alpha)
{
    if (!BreakHost || !GetWorld())
    {
        return;
    }
    FBreakHost& Host = *BreakHost;
    if (!Host.Mesh.IsValid())
    {
        AActor* Actor = GetWorld()->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(Actor);
        Component->SetupAttachment(Root);
        SaRenderOnly(*Component);
        Component->RegisterComponent();
        Component->SetCastShadow(false);
        Host.Mesh = Component;
        // Fx_c::RenderBegin draws through the particle pipeline: the FX material
        // (tools/ue_fx_materials.py), else the world's alpha material.
        Host.Parent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Alpha.M_GtaFx_Alpha")));
        if (!Host.Parent.IsValid())
        {
            Host.Parent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/World/M_GtaWorld_Alpha.M_GtaWorld_Alpha")));
        }
    }
    struct FSection
    {
        TArray<FVector> Positions;
        TArray<int32> Triangles;
        TArray<FVector2D> Uvs, Night0, Night1;
        TArray<FLinearColor> Colours;
    };
    TMap<UTexture2D*, FSection> Sections;
    for (int32 Slot = 0; Slot < sa::BreakManager::kSlots; ++Slot)
    {
        const sa::BreakObject& O = Host.Manager.objects[Slot];
        if (!O.active)
        {
            continue;
        }
        const TSharedPtr<FSaBreakModel>* Model = Host.Models.Find(O.modelId);
        for (int32 G = 0; G < static_cast<int32>(O.groups.size()); ++G)
        {
            const sa::BreakGroup& Group = O.groups[G];
            UTexture2D* Texture = Model && *Model && (*Model)->Textures.IsValidIndex(static_cast<int32>(Group.material))
                ? (*Model)->Textures[Group.material].Get()
                : nullptr;
            if (!Texture)
            {
                continue;
            }
            const sa::AnimRwMatrix& Now = Group.matrix;
            const sa::AnimRwMatrix& Before = Host.Previous[Slot].IsValidIndex(G) ? Host.Previous[Slot][G] : Now;
            // BreakObject_c::Render: alpha = timer * 2 (* 8 smashed), at most 255.
            const int32 A = FMath::Min(255, Group.timer * (O.smashed ? 8 : 2));
            FSection& S = Sections.FindOrAdd(Texture);
            for (const sa::BreakTriangle& Tri : Group.triangles)
            {
                const int32 First = S.Positions.Num();
                for (int32 V = 0; V < 3; ++V)
                {
                    const sa::Vector3 P0 = Apply(Before, Tri.vertices[V]);
                    const sa::Vector3 P1 = Apply(Now, Tri.vertices[V]);
                    const sa::Vector3 P{P0.x + (P1.x - P0.x) * Alpha, P0.y + (P1.y - P0.y) * Alpha, P0.z + (P1.z - P0.z) * Alpha};
                    S.Positions.Add(FVector((P.x - GtaOrigin.x) * 100.0, -(P.y - GtaOrigin.y) * 100.0, (P.z - GtaOrigin.z) * 100.0));
                    S.Uvs.Add(FVector2D(Tri.texCoords[V][0], Tri.texCoords[V][1]));
                    const FColor Bytes(Tri.colours[V][0], Tri.colours[V][1], Tri.colours[V][2], static_cast<uint8>(A));
                    S.Colours.Add(FLinearColor::FromSRGBColor(Bytes));
                    S.Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
                    S.Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
                }
                // Both windings: RenderWare's immediate-mode triangles are not culled.
                S.Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 1});
            }
        }
    }
    UProceduralMeshComponent* Component = Host.Mesh.Get();
    Component->ClearAllMeshSections();
    int32 Index = 0;
    for (TPair<UTexture2D*, FSection>& Pair : Sections)
    {
        FSection& S = Pair.Value;
        Component->CreateMeshSection_LinearColor(Index, S.Positions, S.Triangles, TArray<FVector>(), S.Uvs, S.Night0, S.Night1,
            TArray<FVector2D>(), S.Colours, TArray<FProcMeshTangent>(), false);
        if (Host.Parent.IsValid())
        {
            TStrongObjectPtr<UMaterialInstanceDynamic>* Found = Host.Materials.Find(Pair.Key);
            if (!Found)
            {
                UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Host.Parent.Get(), GetTransientPackage());
                Instance->SetTextureParameterValue(TEXT("BaseColorTexture"), Pair.Key);
                Found = &Host.Materials.Add(Pair.Key, TStrongObjectPtr<UMaterialInstanceDynamic>(Instance));
            }
            Component->SetMaterial(Index, Found->Get());
        }
        ++Index;
    }
}
