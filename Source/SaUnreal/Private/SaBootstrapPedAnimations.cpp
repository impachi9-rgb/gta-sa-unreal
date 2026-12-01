#include "SaBootstrapGameMode.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SaGltfAnimations.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPedAnimations, Log, All);

bool ASaBootstrapGameMode::LoadPedBaseAnimations(const FString& ContentRoot)
{
    if (const auto* Block = PedAnims.GetAnimationBlock("ped"); Block && Block->loaded) return true;
    FString Groups, Error;
    TMap<FString, sa::AnimClip> Clips;
    if (!FFileHelper::LoadFileToString(Groups,
            *FPaths::Combine(ContentRoot, TEXT("data/animgrp.dat"))) ||
        !SaLoadGltfAnimations(FPaths::Combine(ContentRoot, TEXT("anims/ped.glb")), {}, Clips, Error))
    {
        UE_LOG(LogSaPedAnimations, Error, TEXT("Population: ped animation resources: %s"), *Error);
        return false;
    }
    std::string CoreError;
    if (!PedAnims.ReadAnimAssociationDefinitions(TCHAR_TO_UTF8(*Groups), &CoreError))
    {
        UE_LOG(LogSaPedAnimations, Error, TEXT("Population: animgrp.dat: %hs"), CoreError.c_str());
        return false;
    }
    std::vector<sa::AnimBlendHierarchy> Block;
    for (const auto& Pair : Clips)
    {
        sa::AnimBlendHierarchy Hierarchy;
        if (!sa::BuildAnimBlendHierarchy(Pair.Value, Hierarchy, &CoreError))
        {
            UE_LOG(LogSaPedAnimations, Error, TEXT("Population: %s: %hs"),
                *Pair.Key, CoreError.c_str());
            return false;
        }
        Block.push_back(std::move(Hierarchy));
    }
    PedAnims.LoadAnimBlock("ped", std::move(Block));
    PedAnims.CreateAnimAssocGroups();
    return true;
}
