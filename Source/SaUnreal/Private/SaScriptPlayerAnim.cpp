// The player's TASK_PLAY_ANIM (docs/notes/clothes-shops.ru.md): the clothes shops, barbers,
// tattoo parlours and wardrobes put CJ into the changing room or the chair with
// TASK_PLAY_ANIM_NON_INTERRUPTABLE on the player and wait for GET_CHAR_ANIM_CURRENT_TIME to
// reach 1.0. The named clip goes on CJ's clump through CAnimManager::BlendAnimation (0x4D4410)
// with the flags of CRunningScript::PlayAnimScriptCommand (sa::PlayAnimScriptFlags); the clump
// is updated with the rest of CJ's clips in UpdatePed, so the clip runs at the 30 Hz step.
#include "SaScriptEntities.h"

#include "SaBootstrapGameMode.h"
#include "SaScriptWorld.h"

#include "AnimManager.h"
#include "ScriptNamedAnim.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptPlayerAnim, Log, All);

namespace
{

// The association of the player's named clip: the newest one of that clip, as
// RpAnimBlendClumpGetAssociation would find it.
sa::AnimBlendAssociation* PlayerAssociation(sa::AnimBlendClump& Clump, const sa::AnimBlendHierarchy* Hierarchy)
{
    for (sa::AnimBlendAssociation& Association : Clump.associations)
    {
        if (Hierarchy && Association.hierarchy == Hierarchy)
        {
            return &Association;
        }
    }
    return nullptr;
}

}

void FSaScriptPedHost::PlayerPlayAnim(const sa::ScriptPedTask& Task)
{
    // CTaskSimpleRunNamedAnim requests a block that is not loaded; the host reads it at once.
    RequestAnimation(Task.block);
    const sa::AnimBlock* Block = Mode.PedAnims.GetAnimationBlock(Task.block);
    const sa::AnimBlendHierarchy* Hierarchy =
        Block && Block->loaded ? Mode.PedAnims.GetAnimation(Task.anim, *Block) : nullptr;
    if (!Hierarchy)
    {
        LogOnce(FString::Printf(TEXT("the player's TASK_PLAY_ANIM %hs of block %hs: no such clip."), Task.anim.c_str(),
            Task.block.c_str()));
        return;
    }
    // The new script task replaces the old one: ~CTaskSimpleAnim (0x61A6F0) lets its clip go.
    PlayerClearAnimTask(false);
    sa::ScriptAnimParams Params;
    Params.command = Task.command;
    Params.loop = Task.loop;
    Params.lockX = Task.lockX;
    Params.lockY = Task.lockY;
    Params.lockFinal = Task.lockFinal;
    Params.time = Task.milliseconds;
    if (Task.milliseconds > 0)
    {
        LogOnce(TEXT("the time of the player's TASK_PLAY_ANIM (CTaskSimpleRunNamedAnim::ProcessPed 0x61BF20) is not ported: the clip plays without it."));
    }
    const std::uint16_t Flags = sa::PlayAnimScriptFlags(Params);
    Mode.PedAnims.BlendAnimation(Mode.PedClump, *Hierarchy, Flags, Task.blendDelta);
    PlayerNamedAnim = Hierarchy;
    // The ninth argument of CTaskSimpleRunNamedAnim (0x61A9B4) is pushed inside the protected
    // part of PlayAnimScriptCommand, which is not read: lockFinal is assumed.
    bPlayerAnimHoldsLastFrame = Task.lockFinal;
    UE_LOG(LogSaScriptPlayerAnim, Display, TEXT("Scripts: the player plays %hs of %hs (flags 0x%04X, delta %.1f)."),
        Task.anim.c_str(), Task.block.c_str(), Flags, Task.blendDelta);
}

void FSaScriptPedHost::PlayerClearAnim()
{
    PlayerClearAnimTask(true);
}

void FSaScriptPedHost::PlayerClearAnimTask(bool bImmediately)
{
    sa::AnimBlendAssociation* Association = PlayerAssociation(Mode.PedClump, PlayerNamedAnim);
    PlayerNamedAnim = nullptr;
    if (!Association)
    {
        return;
    }
    if (!bImmediately)
    {
        sa::ReleaseNamedAnim(*Association, bPlayerAnimHoldsLastFrame);
        return;
    }
    // CLEAR_CHAR_TASKS_IMMEDIATELY: CTaskSimpleAnim::MakeAbortable with the immediate priority.
    if (!sa::AbortNamedAnimImmediately(*Association))
    {
        // A full clip: the exe blends ANIM_IDLE of the ped's motion group at 1000 (0x61A83E);
        // every clip of the scripts is partial (PlayAnimScriptFlags), so this is not reached.
        LogOnce(TEXT("the player's full named clip is aborted without blending the idle clip."));
    }
}

float FSaScriptPedHost::PlayerAnimCurrentTime(std::string_view Anim)
{
    // GET_CHAR_ANIM_CURRENT_TIME / IS_CHAR_PLAYING_ANIM on the player: any clip of his clump
    // with the name (RpAnimBlendClumpGetAssociation 0x4D6870), not only the script's.
    const sa::AnimBlendAssociation* Association = sa::FindAssociationByName(Mode.PedClump, Anim);
    return Association ? sa::AnimProgress(*Association) : -1.f;
}
