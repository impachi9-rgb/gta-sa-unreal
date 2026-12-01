#pragma once

#include "CoreMinimal.h"
#include "Hud.h"
#include "Markers3d.h"

#include <vector>

class AActor;
class UMaterialInterface;
class UTexture2D;

// The mission systems the game mode keeps (SaBootstrapMarkers.cpp): C3dMarkers with what its
// Render listed on the last 30 FPS frame, and the scripts' CMessages::BIGMessages that the
// interface copies into CHud each frame. docs/notes/markers.ru.md, docs/notes/mission-text.ru.md.
struct FSaMissionSystems
{
    sa::markers3d::Markers3d Markers;
    std::vector<sa::markers3d::MarkerDraw> Draws;
    sa::ui::BigMessages ScriptBig;

    // One drawn marker slot: an actor with a procedural mesh, rebuilt when the slot's draw changes.
    struct FVisual
    {
        TWeakObjectPtr<AActor> Actor;
        sa::markers3d::MarkerModel Model{sa::markers3d::MarkerModel::None};
        bool bShown{};
    };
    TArray<FVisual> Visuals;
    // A blip cone's entity (CRadar::Draw3dMarkers): which blip entity a marker slot follows and
    // where that entity stood when the step placed the cone. The step runs at 30 Hz while the
    // entity is drawn interpolated, so each drawn frame moves the cone by the entity's drawn
    // position minus this one (bug 223).
    struct FAnchor
    {
        bool bValid{};
        uint8 Type{};
        int32 Handle{};
        sa::Vector3 Placed{};
    };
    FAnchor Placed[sa::markers3d::kMaxMarkers]; // set by this step's Draw3dMarkers
    FAnchor Drawn[sa::markers3d::kMaxMarkers];  // the anchors of the markers Render listed (last step's)
    // The step before's draws and anchors: a drawn frame lies between the two steps, so the cones'
    // bob and the cylinders' spin are drawn between them too (bug 307).
    std::vector<sa::markers3d::MarkerDraw> PreviousDraws;
    FAnchor PreviousDrawn[sa::markers3d::kMaxMarkers];
    // The three marker models (MarkerModel 1..3): vertices, normals and triangles in model space.
    struct FModel
    {
        bool bLoaded{};
        bool bTried{};
        TArray<FVector3f> Positions;
        TArray<FVector3f> Normals;
        TArray<FVector2f> Uvs;
        TArray<int32> Triangles;
        // The model's own texture (diamond_3: CJ_W_GRAD, an alpha gradient from the tip to the
        // base); null draws with the white texture.
        TWeakObjectPtr<UTexture2D> Texture;
        float Radius{}; // RpAtomic::boundingSphere.radius stands for the vertices' bounding radius
    };
    FModel Models[4];
    TWeakObjectPtr<UMaterialInterface> Material;
    TWeakObjectPtr<UTexture2D> White;
    uint32 LoggedDraws{~0u};
};
