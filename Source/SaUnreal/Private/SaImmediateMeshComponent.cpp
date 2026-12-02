#include "SaImmediateMeshComponent.h"
#include "SaScenarioSequence.h"

#include "Async/ParallelFor.h"
#include "Engine/Engine.h"
#include "Misc/Parse.h"
#include "LocalVertexFactory.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialDomain.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "SceneView.h"
#include "PrimitiveUniformShaderParametersBuilder.h"
#include "RenderResource.h"
#include "SceneInterface.h"
#include "StaticMeshResources.h"

namespace
{
// UProceduralMeshComponent's proxy builds four UV sets of every section.
constexpr uint32 kNumTexCoords = 4;
// From this many vertices a section's buffers are filled by worker threads (bug 254: the grass).
constexpr int32 kParallelVertices = 8192;

// StaticMesh.cpp's InitOrUpdateResource (a static function there).
void InitOrUpdateResource(FRHICommandListBase& RHICmdList, FRenderResource* Resource)
{
    if (!Resource->IsInitialized())
    {
        Resource->InitResource(RHICmdList);
    }
    else
    {
        Resource->UpdateRHI(RHICmdList);
    }
}

// The CPU side of FStaticMeshVertexBuffers::InitFromDynamicVertex (Engine/Private/StaticMesh.cpp,
// UE 5.8) for a non-empty array: the buffers sized for Capacity vertices (at least the array's;
// the rest is never indexed) and the array's vertices written by the same calls. In chunks over
// worker threads when bParallel: every vertex goes to its own place, so the data are the same.
void FillFromDynamicVertex(FStaticMeshVertexBuffers& Buffers, const TArray<FDynamicMeshVertex>& Vertices, uint32 NumTexCoords,
    int32 Capacity, bool bParallel)
{
    Capacity = FMath::Max(Capacity, Vertices.Num());
    Buffers.PositionVertexBuffer.Init(Capacity);
    Buffers.StaticMeshVertexBuffer.Init(Capacity, NumTexCoords);
    Buffers.ColorVertexBuffer.Init(Capacity);
    constexpr int32 Batch = 2048;
    ParallelFor(TEXT("SaImmediateMeshVertices"), (Vertices.Num() + Batch - 1) / Batch, 1, [&](int32 Chunk)
        {
            const int32 End = FMath::Min(Vertices.Num(), (Chunk + 1) * Batch);
            for (int32 I = Chunk * Batch; I < End; ++I)
            {
                const FDynamicMeshVertex& Vertex = Vertices[I];
                Buffers.PositionVertexBuffer.VertexPosition(I) = Vertex.Position;
                Buffers.StaticMeshVertexBuffer.SetVertexTangents(I, Vertex.TangentX.ToFVector3f(), Vertex.GetTangentY(),
                    Vertex.TangentZ.ToFVector3f());
                for (uint32 J = 0; J < NumTexCoords; ++J)
                {
                    Buffers.StaticMeshVertexBuffer.SetVertexUV(I, J, Vertex.TextureCoordinate[J]);
                }
                Buffers.ColorVertexBuffer.VertexColor(I) = Vertex.Color;
            }
        }, bParallel ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);
}

// Data written into an RHI buffer made earlier, in place: its first Bytes.
void WriteInPlace(FRHICommandListBase& RHICmdList, FRHIBuffer* Buffer, const void* Data, uint32 Bytes)
{
    if (!Buffer || !Data || Bytes == 0)
    {
        return;
    }
    void* Mapped = RHICmdList.LockBuffer(Buffer, 0, Bytes, RLM_WriteOnly);
    FMemory::Memcpy(Mapped, Data, Bytes);
    RHICmdList.UnlockBuffer(Buffer);
}

// The rest of FStaticMeshVertexBuffers::InitFromDynamicVertex (lightmap UV index 0) for the CPU
// data FillFromDynamicVertex wrote: RHI buffers of the data's size, the vertex factory bound to them.
void InitResources(FRHICommandListBase& RHICmdList, FStaticMeshVertexBuffers& Buffers, FLocalVertexFactory& VertexFactory)
{
    InitOrUpdateResource(RHICmdList, &Buffers.PositionVertexBuffer);
    InitOrUpdateResource(RHICmdList, &Buffers.StaticMeshVertexBuffer);
    InitOrUpdateResource(RHICmdList, &Buffers.ColorVertexBuffer);
    FLocalVertexFactory::FDataType Data;
    Buffers.PositionVertexBuffer.BindPositionVertexBuffer(&VertexFactory, Data);
    Buffers.StaticMeshVertexBuffer.BindTangentVertexBuffer(&VertexFactory, Data);
    Buffers.StaticMeshVertexBuffer.BindPackedTexCoordVertexBuffer(&VertexFactory, Data);
    Buffers.StaticMeshVertexBuffer.BindLightMapVertexBuffer(&VertexFactory, Data, 0);
    Buffers.ColorVertexBuffer.BindColorVertexBuffer(&VertexFactory, Data);
    VertexFactory.SetData(RHICmdList, Data);
    InitOrUpdateResource(RHICmdList, &VertexFactory);
}

class FSaImmediateMeshProxy final : public FPrimitiveSceneProxy
{
public:
    struct FSection
    {
        explicit FSection(ERHIFeatureLevel::Type FeatureLevel) : VertexFactory(FeatureLevel, "FSaImmediateMeshProxy") {}

        FStaticMeshVertexBuffers VertexBuffers;
        FDynamicMeshIndexBuffer32 IndexBuffer;
        FLocalVertexFactory VertexFactory;
        UMaterialInterface* Material = nullptr;
        int32 NumIndices = 0;
        int32 NumVertices = 0;
        // What the RHI buffers hold room for (ADR 0169: written in place while the geometry fits).
        int32 VertexCapacity = 0, IndexCapacity = 0;
        bool bInitialised = false;
    };

    FSaImmediateMeshProxy(USaImmediateMeshComponent* Component, TSharedPtr<FSaImmediateMeshData, ESPMode::ThreadSafe> InData)
        : FPrimitiveSceneProxy(Component)
        , MaterialRelevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform()))
    {
        for (int32 Index = 0; Index < Component->GetNumMaterials(); ++Index)
        {
            FSection& Section = *Sections.Add_GetRef(MakeUnique<FSection>(GetScene().GetFeatureLevel()));
            Section.Material = Component->GetMaterial(Index);
            if (!Section.Material)
            {
                Section.Material = UMaterial::GetDefaultMaterial(MD_Surface);
            }
        }
        if (InData.IsValid())
        {
            ENQUEUE_RENDER_COMMAND(SaImmediateMeshInit)(
                [this, InData](FRHICommandListImmediate& RHICmdList) { SetData_RenderThread(RHICmdList, *InData); });
        }
    }

    virtual ~FSaImmediateMeshProxy() override
    {
        for (const TUniquePtr<FSection>& Section : Sections)
        {
            Release(*Section);
        }
    }

    virtual SIZE_T GetTypeHash() const override
    {
        static size_t UniquePointer; // per-process: only its address is used
        return reinterpret_cast<size_t>(&UniquePointer);
    }

    // The new vertices of every section (InitFromDynamicVertex's buffers, as the procedural mesh
    // proxy makes them). ADR 0169: the sections' CPU data are written on worker threads, one task a
    // section; a section whose geometry fits the RHI buffers it has is written into them in place
    // (no new buffers, views or vertex factory), otherwise new buffers a quarter larger than needed
    // are made and the vertex factory is bound to them. -SaImmediateMeshRecreate: new buffers of
    // the exact size at every update, filled on the render thread, as before.
    void SetData_RenderThread(FRHICommandListBase& RHICmdList, const FSaImmediateMeshData& Data)
    {
        TArray<const FSaImmediateSection*, TInlineAllocator<16>> Sources;
        TArray<bool, TInlineAllocator<16>> InPlace;
        Sources.Init(nullptr, Sections.Num());
        InPlace.Init(false, Sections.Num());
        for (int32 Index = 0; Index < Sections.Num(); ++Index)
        {
            FSection& Section = *Sections[Index];
            const FSaImmediateSection* Source = Data.Sections.IsValidIndex(Index) ? &Data.Sections[Index] : nullptr;
            if (!Source || Source->Indices.IsEmpty() || Source->Vertices.IsEmpty())
            {
                Section.NumIndices = 0;
                continue;
            }
            Sources[Index] = Source;
            InPlace[Index] = !bRecreate && Section.bInitialised && Source->Vertices.Num() <= Section.VertexCapacity &&
                Source->Indices.Num() <= Section.IndexCapacity;
        }
        const auto Fill = [&](int32 Index, bool bParallel) {
            const FSaImmediateSection& Source = *Sources[Index];
            const int32 NumVertices = Source.Vertices.Num();
            const int32 Capacity = InPlace[Index] || bRecreate ? NumVertices : NumVertices + NumVertices / 4;
            FillFromDynamicVertex(Sections[Index]->VertexBuffers, Source.Vertices, kNumTexCoords, Capacity, bParallel);
        };
        if (bRecreate)
        {
            for (int32 Index = 0; Index < Sections.Num(); ++Index)
            {
                if (Sources[Index])
                {
                    Fill(Index, Sources[Index]->Vertices.Num() >= kParallelVertices && !bSerialVertices);
                }
            }
        }
        else
        {
            ParallelFor(TEXT("SaImmediateMeshSections"), Sections.Num(), 1, [&](int32 Index)
                {
                    if (Sources[Index])
                    {
                        Fill(Index, false);
                    }
                }, bSerialVertices ? EParallelForFlags::ForceSingleThread : EParallelForFlags::Unbalanced);
        }
        for (int32 Index = 0; Index < Sections.Num(); ++Index)
        {
            const FSaImmediateSection* Source = Sources[Index];
            if (!Source)
            {
                continue;
            }
            FSection& Section = *Sections[Index];
            FStaticMeshVertexBuffers& Buffers = Section.VertexBuffers;
            const int32 NumVertices = Source->Vertices.Num(), NumIndices = Source->Indices.Num();
            if (InPlace[Index])
            {
                // The vertices past NumVertices and the indices past NumIndices stay as they were
                // and are not drawn.
                WriteInPlace(RHICmdList, Buffers.PositionVertexBuffer.VertexBufferRHI, Buffers.PositionVertexBuffer.GetVertexData(),
                    Buffers.PositionVertexBuffer.GetStride() * NumVertices);
                WriteInPlace(RHICmdList, Buffers.StaticMeshVertexBuffer.TangentsVertexBuffer.VertexBufferRHI,
                    Buffers.StaticMeshVertexBuffer.GetTangentData(), Buffers.StaticMeshVertexBuffer.GetTangentSize());
                WriteInPlace(RHICmdList, Buffers.StaticMeshVertexBuffer.TexCoordVertexBuffer.VertexBufferRHI,
                    Buffers.StaticMeshVertexBuffer.GetTexCoordData(), Buffers.StaticMeshVertexBuffer.GetTexCoordSize());
                WriteInPlace(RHICmdList, Buffers.ColorVertexBuffer.VertexBufferRHI, Buffers.ColorVertexBuffer.GetVertexData(),
                    Buffers.ColorVertexBuffer.GetStride() * NumVertices);
                WriteInPlace(RHICmdList, Section.IndexBuffer.IndexBufferRHI, Source->Indices.GetData(), NumIndices * sizeof(uint32));
            }
            else
            {
                InitResources(RHICmdList, Buffers, Section.VertexFactory);
                const int32 IndexCapacity = bRecreate ? NumIndices : NumIndices + NumIndices / 4;
                Section.IndexBuffer.Indices = Source->Indices;
                Section.IndexBuffer.Indices.SetNumZeroed(IndexCapacity);
                if (Section.IndexBuffer.IsInitialized())
                {
                    Section.IndexBuffer.UpdateRHI(RHICmdList);
                }
                else
                {
                    Section.IndexBuffer.InitResource(RHICmdList);
                }
                Section.VertexCapacity = Buffers.PositionVertexBuffer.GetNumVertices();
                Section.IndexCapacity = IndexCapacity;
            }
            Section.NumVertices = NumVertices;
            Section.NumIndices = NumIndices;
            Section.bInitialised = true;
        }
    }

    virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily,
        uint32 VisibilityMap, FMeshElementCollector& Collector) const override
    {
        for (const TUniquePtr<FSection>& Section : Sections)
        {
            if (Section->NumIndices == 0)
            {
                continue;
            }
            for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
            {
                if (!(VisibilityMap & (1 << ViewIndex)))
                {
                    continue;
                }
                // As FProceduralMeshSceneProxy::GetDynamicMeshElements draws a section.
                FMeshBatch& Mesh = Collector.AllocateMesh();
                FMeshBatchElement& Element = Mesh.Elements[0];
                Element.IndexBuffer = &Section->IndexBuffer;
                Mesh.VertexFactory = &Section->VertexFactory;
                Mesh.MaterialRenderProxy = Section->Material->GetRenderProxy();
                FDynamicPrimitiveUniformBuffer& PrimitiveBuffer = Collector.AllocateOneFrameResource<FDynamicPrimitiveUniformBuffer>();
                FPrimitiveUniformShaderParametersBuilder Builder;
                BuildUniformShaderParameters(Builder);
                PrimitiveBuffer.Set(Collector.GetRHICommandList(), Builder);
                Element.PrimitiveUniformBufferResource = &PrimitiveBuffer.UniformBuffer;
                Element.FirstIndex = 0;
                Element.NumPrimitives = Section->NumIndices / 3;
                Element.MinVertexIndex = 0;
                Element.MaxVertexIndex = Section->NumVertices - 1;
                Mesh.ReverseCulling = IsLocalToWorldDeterminantNegative();
                Mesh.Type = PT_TriangleList;
                Mesh.DepthPriorityGroup = SDPG_World;
                Mesh.bCanApplyViewModeOverrides = false;
                Collector.AddMesh(ViewIndex, Mesh);
            }
        }
    }

    virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
    {
        FPrimitiveViewRelevance Result;
        Result.bDrawRelevance = IsShown(View);
        Result.bShadowRelevance = IsShadowCast(View);
        Result.bDynamicRelevance = true;
        Result.bRenderInMainPass = ShouldRenderInMainPass();
        Result.bUsesLightingChannels = GetLightingChannelMask() != GetDefaultLightingChannelMask();
        Result.bRenderCustomDepth = ShouldRenderCustomDepth();
        MaterialRelevance.SetPrimitiveViewRelevance(Result);
        Result.bVelocityRelevance = DrawsVelocity() && Result.bOpaque && Result.bRenderInMainPass;
        return Result;
    }

    virtual bool CanBeOccluded() const override { return !MaterialRelevance.bDisableDepthTest; }
    virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

private:
    static void Release(FSection& Section)
    {
        if (Section.bInitialised)
        {
            Section.VertexBuffers.PositionVertexBuffer.ReleaseResource();
            Section.VertexBuffers.StaticMeshVertexBuffer.ReleaseResource();
            Section.VertexBuffers.ColorVertexBuffer.ReleaseResource();
            Section.IndexBuffer.ReleaseResource();
            Section.VertexFactory.ReleaseResource();
        }
    }

    TArray<TUniquePtr<FSection>> Sections;
    FMaterialRelevance MaterialRelevance;
    // -SaImmediateMeshSerial: every section filled by the render thread alone (diagnostic).
    const bool bSerialVertices = FParse::Param(SaCommandLine(), TEXT("SaImmediateMeshSerial"));
    // -SaImmediateMeshRecreate: new RHI buffers of the exact size at every update (before ADR 0169).
    const bool bRecreate = FParse::Param(SaCommandLine(), TEXT("SaImmediateMeshRecreate"));
};
}

USaImmediateMeshComponent::USaImmediateMeshComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetCastShadow(false);
}

void USaImmediateMeshComponent::SetSectionMaterials(const TArray<UMaterialInterface*>& Materials)
{
    bool bChanged = Materials.Num() != NumSections;
    NumSections = Materials.Num();
    for (int32 Index = 0; Index < Materials.Num(); ++Index)
    {
        if (GetMaterial(Index) != Materials[Index])
        {
            // UMeshComponent::SetMaterial marks the render state dirty itself.
            SetMaterial(Index, Materials[Index]);
        }
    }
    if (OverrideMaterials.Num() > NumSections)
    {
        OverrideMaterials.SetNum(NumSections);
        bChanged = true;
    }
    if (bChanged)
    {
        MarkRenderStateDirty();
    }
}

FSaImmediateMeshData& USaImmediateMeshComponent::BeginGeometry()
{
    // A set only the pool holds is no longer read by the render thread (its commands hold a
    // reference until they have run).
    Building.Reset();
    for (const FDataPtr& Entry : Pool)
    {
        if (Entry.GetSharedReferenceCount() == 1)
        {
            Building = Entry;
            break;
        }
    }
    if (!Building.IsValid())
    {
        Building = MakeShared<FSaImmediateMeshData, ESPMode::ThreadSafe>();
        if (Pool.Num() < 4)
        {
            Pool.Add(Building);
        }
    }
    Building->Sections.SetNum(NumSections);
    for (FSaImmediateSection& Section : Building->Sections)
    {
        Section.Vertices.Reset();
        Section.Indices.Reset();
    }
    Building->Bounds = FBox3f(ForceInit);
    return *Building;
}

void USaImmediateMeshComponent::EndGeometry(const FBox3f* KnownBounds)
{
    if (!Building.IsValid())
    {
        return;
    }
    FDataPtr New = MoveTemp(Building);
    if (KnownBounds)
    {
        New->Bounds = *KnownBounds;
    }
    else
    {
        for (const FSaImmediateSection& Section : New->Sections)
        {
            for (const FDynamicMeshVertex& Vertex : Section.Vertices)
            {
                New->Bounds += Vertex.Position;
            }
        }
    }
    const bool bBoundsChanged = !Data.IsValid() || !(Data->Bounds == New->Bounds);
    Data = New;
    if (SceneProxy && !IsRenderStateDirty())
    {
        FSaImmediateMeshProxy* Proxy = static_cast<FSaImmediateMeshProxy*>(SceneProxy);
        ENQUEUE_RENDER_COMMAND(SaImmediateMeshSet)(
            [Proxy, New](FRHICommandListImmediate& RHICmdList) { Proxy->SetData_RenderThread(RHICmdList, *New); });
    }
    if (bBoundsChanged && !SharedBounds.IsValid)
    {
        // The new bounds reach the proxy as a transform update, as UpdateMeshSection sends them.
        UpdateBounds();
        MarkRenderTransformDirty();
    }
}

FPrimitiveSceneProxy* USaImmediateMeshComponent::CreateSceneProxy()
{
    return NumSections > 0 ? new FSaImmediateMeshProxy(this, Data) : nullptr;
}

int32 USaImmediateMeshComponent::GetNumMaterials() const
{
    return NumSections;
}

void USaImmediateMeshComponent::SetSharedBounds(const FBox3f& Box)
{
    if (Box == SharedBounds || (!Box.IsValid && !SharedBounds.IsValid))
    {
        return;
    }
    SharedBounds = Box;
    UpdateBounds();
    MarkRenderTransformDirty();
}

FBoxSphereBounds USaImmediateMeshComponent::CalcBounds(const FTransform& LocalToWorld) const
{
    if (SharedBounds.IsValid)
    {
        return FBoxSphereBounds(FBox(SharedBounds)).TransformBy(LocalToWorld);
    }
    if (!Data.IsValid() || !Data->Bounds.IsValid)
    {
        return FBoxSphereBounds(LocalToWorld.GetLocation(), FVector::ZeroVector, 0.0);
    }
    return FBoxSphereBounds(FBox(Data->Bounds)).TransformBy(LocalToWorld);
}


void SaAppendProcMeshSection(FSaImmediateSection& Out, const TArray<FVector>& Positions, const TArray<int32>& Triangles,
    const TArray<FVector2D>& Uv0, const TArray<FVector2D>& Uv1, const TArray<FVector2D>& Uv2, const TArray<FLinearColor>& Colours)
{
    // UProceduralMeshComponent::CreateMeshSection and ConvertProcMeshToDynMeshVertex.
    const int32 NumVerts = Positions.Num();
    if (NumVerts == 0)
    {
        return;
    }
    const uint32 First = static_cast<uint32>(Out.Vertices.Num());
    Out.Vertices.Reserve(Out.Vertices.Num() + NumVerts);
    for (int32 V = 0; V < NumVerts; ++V)
    {
        FDynamicMeshVertex& Vertex = Out.Vertices.Emplace_GetRef(FVector3f(Positions[V]));
        Vertex.TextureCoordinate[0] = Uv0.Num() == NumVerts ? FVector2f(Uv0[V]) : FVector2f::ZeroVector;
        Vertex.TextureCoordinate[1] = Uv1.Num() == NumVerts ? FVector2f(Uv1[V]) : FVector2f::ZeroVector;
        Vertex.TextureCoordinate[2] = Uv2.Num() == NumVerts ? FVector2f(Uv2[V]) : FVector2f::ZeroVector;
        Vertex.Color = Colours.Num() == NumVerts ? Colours[V].ToFColor(false) : FColor(255, 255, 255);
    }
    const int32 MaxIndex = NumVerts - 1;
    const int32 NumTriIndices = (Triangles.Num() / 3) * 3;
    Out.Indices.Reserve(Out.Indices.Num() + NumTriIndices);
    for (int32 I = 0; I < NumTriIndices; I += 3)
    {
        const int32 A = FMath::Min(Triangles[I], MaxIndex), B = FMath::Min(Triangles[I + 1], MaxIndex),
                    C = FMath::Min(Triangles[I + 2], MaxIndex);
        if (A != B && A != C && B != C)
        {
            Out.Indices.Append({First + static_cast<uint32>(A), First + static_cast<uint32>(B), First + static_cast<uint32>(C)});
        }
    }
}
