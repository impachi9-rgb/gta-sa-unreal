#pragma once

#include "CoreMinimal.h"

// The converted weapon models (content/weapons/<model>.glb, ResourceConverter): one clump per
// weapon model with its root frame (the weapon) and the "gunflash" frame, the textures of its
// dictionary embedded as PNG, and the HUD icon "<model>icon" from the same dictionary.
struct FSaWeaponImage
{
    int32 Width{};
    int32 Height{};
    TArray<uint8> Bgra; // B, G, R, A
};

// One mesh of the clump, its vertices in the clump's frame in GTA axes (metres).
struct FSaWeaponPart
{
    FString Node;
    // The node's frame in the clump's frame (GTA axes): a part whose frame the exe turns (the
    // jetpack's jetball1/2, RenderJetPack 0x67F6A0) turns about its frame's origin, not the clump's.
    FTransform NodeToClump;
    bool GunFlash{};          // the "gunflash" frame (role muzzleFlash)
    bool Blend{};             // glTF alphaMode BLEND
    TArray<FVector3f> Positions;
    TArray<FVector3f> Normals;
    TArray<FVector2f> Uvs;
    TArray<int32> Triangles;  // triangle list (strips unpacked, degenerate triangles dropped)
    // The prelight (RpGeometry's prelit colours) in the game's bytes: COLOR_0 is linear light
    // (the converter decoded the DFF's sRGB bytes), encoded back here. Empty without COLOR_0.
    TArray<FColor> Prelit;
    int32 Image{INDEX_NONE};  // index into FSaWeaponModel::Images
};

struct FSaWeaponModel
{
    int32 ModelId{-1};        // extras.gtasa.legacyId of the root
    FString Name;
    TArray<FSaWeaponPart> Parts;
    TArray<FSaWeaponImage> Images;
    int32 Icon{INDEX_NONE};   // the "<name>icon" image, if the dictionary has one
    int32 Crosshair{INDEX_NONE}; // the "<name>CROSSHAIR" image (the sniper scope, the camera frame)
    // extras.gtasa.collisionBounds of the root: the model's collision box in GTA axes. The
    // weapons have none (their col is CTempColModels::ms_colModelWeapon or WEAPONS.COL).
    bool bHasColBounds{false};
    FVector3f ColMin{FVector3f::ZeroVector};
    FVector3f ColMax{FVector3f::ZeroVector};
};

// The legacy model id of every weapons/*.glb (reads only the JSON chunk).
bool SaScanWeaponModels(const FString& WeaponsRoot, TMap<int32, FString>& OutPaths, FString& OutError);

// One weapon glb.
bool SaLoadWeaponModel(const FString& Path, FSaWeaponModel& OutModel, FString& OutError);

// A transient texture of one of the model's images (SaBootstrapWeapons.cpp), wrapping as a
// model's raster does; bClamp for HUD sprites.
class UTexture2D;
UTexture2D* SaMakeWeaponTexture(const FSaWeaponImage& Image, UObject* Outer, bool bClamp = false);
