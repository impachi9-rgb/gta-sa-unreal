#pragma once

#include "CoreMinimal.h"

#include "ClothesBuilder.h"

// The converted clothes (content/clothes, format 8.2) as the core's clothes builder takes them,
// read the way tools/prepare_clothes_oracle.py (read_item, read_dictionary) does:
// models/<item>.glb -> ClothesItemModel (normal/fat/ripped shapes, GTA axes, _VERTEX_ID order),
// textures/<folder>/*.png -> ClothesTextureDictionary (B, G, R, A; ascending file names).
bool SaLoadClothesLibrary(const FString& ClothesRoot, sa::ClothesLibrary& OutLibrary, int32& OutModels,
                          int32& OutDictionaries, FString& OutError);

// One clothing item glb.
bool SaLoadClothesItem(const FString& Path, sa::ClothesItemModel& OutModel, FString& OutError);

// A PNG as a clothes image: B, G, R, A bytes, alpha 255 without an alpha channel.
bool SaLoadClothesImage(const FString& Path, sa::ClothesImage& OutImage, FString& OutError);
