// Geometry rebuilt by the game every step or frame, as RenderWare's immediate mode draws it
// (RwIm3DTransform / RwIm3DRenderIndexedPrimitive): CPlantMgr::Render's grass and the like
// (docs/notes/frame-time.ru.md, bug 152).
//
// UProceduralMeshComponent rebuilds such geometry only through ClearAllMeshSections and
// CreateMeshSection, which mark the render state dirty: the scene proxy is destroyed and created
// again (vertex buffers copied on the game thread, the primitive removed from and added to the
// scene). For hundreds of plants every simulation step that was a frame of 60 FPS. This component
// keeps one proxy with a fixed list of sections (one material each) and hands each new set of
// vertices to it on the render thread, where the section's buffers are filled again; the proxy is
// only recreated when the sections' materials change.
//
// The vertices are the ones UProceduralMeshComponent's proxy makes of its sections
// (ConvertProcMeshToDynMeshVertex, four UV sets), so a material sees the same inputs.
#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "DynamicMeshBuilder.h"

#include "SaImmediateMeshComponent.generated.h"

// One section's geometry: triangle-list indices into its vertices.
struct FSaImmediateSection
{
    TArray<FDynamicMeshVertex> Vertices;
    TArray<uint32> Indices;
};

// What the game thread last set, shared read-only with the render thread.
struct FSaImmediateMeshData
{
    TArray<FSaImmediateSection> Sections;
    FBox3f Bounds{ForceInit};
};

// The arrays UProceduralMeshComponent::CreateMeshSection_LinearColor takes (no normals, tangents or
// UV3; bSRGBConversion false), appended to Out as that component's proxy draws them: a UV set or
// the colours of the wrong length become zero or white, the colour is ToFColor(false), the
// indices are clamped to the vertices and degenerate triangles are dropped (bug 254: the hosts that
// rebuilt a procedural mesh every frame use this with USaImmediateMeshComponent instead).
SAUNREAL_API void SaAppendProcMeshSection(FSaImmediateSection& Out, const TArray<FVector>& Positions, const TArray<int32>& Triangles,
    const TArray<FVector2D>& Uv0, const TArray<FVector2D>& Uv1, const TArray<FVector2D>& Uv2, const TArray<FLinearColor>& Colours);

UCLASS()
class SAUNREAL_API USaImmediateMeshComponent : public UMeshComponent
{
    GENERATED_BODY()

public:
    USaImmediateMeshComponent();

    // The number of sections and each one's material; a change recreates the proxy.
    void SetSectionMaterials(const TArray<UMaterialInterface*>& Materials);

    // The geometry to fill: one empty section per material. Its arrays keep the capacity of an
    // earlier set the render thread has let go of, so a rebuild of the same size allocates nothing.
    FSaImmediateMeshData& BeginGeometry();
    // Hands what BeginGeometry returned to the proxy. KnownBounds: the box of all its vertices, if
    // the caller has it already (otherwise they are walked here).
    void EndGeometry(const FBox3f* KnownBounds = nullptr);
    // A box the component reports as its bounds instead of its vertices' box (it must hold them).
    // Meshes that share one box share the origin Unreal sorts translucent primitives by, so their
    // TranslucencySortDistanceOffset alone orders them (bug 312: the grass patches). An invalid
    // box returns to the vertices' bounds.
    void SetSharedBounds(const FBox3f& Box);

    virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
    virtual int32 GetNumMaterials() const override;
    virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

private:
    using FDataPtr = TSharedPtr<FSaImmediateMeshData, ESPMode::ThreadSafe>;
    FDataPtr Data;      // the geometry last handed over
    FDataPtr Building;  // between BeginGeometry and EndGeometry
    TArray<FDataPtr> Pool;
    int32 NumSections = 0;
    FBox3f SharedBounds{ForceInit};
};
