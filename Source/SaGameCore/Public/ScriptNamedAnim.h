#pragma once

// The named clip a TASK_PLAY_ANIM command gives a ped (CTaskSimpleRunNamedAnim), as
// gta_sa.exe 1.0 US builds and ends it, on any clump: a script ped's or the player's. The shop
// scripts (clothes, barber, tattoo, wardrobe) play CJ's changing-room, chair and pose clips
// this way and wait for GET_CHAR_ANIM_CURRENT_TIME to reach 1.0 (docs/notes/clothes-shops.ru.md).
#include "AnimBlendClump.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <string_view>

namespace sa {

// The script parameters of TASK_PLAY_ANIM (0x0605), TASK_PLAY_ANIM_NON_INTERRUPTABLE (0x0812)
// and TASK_PLAY_ANIM_WITH_FLAGS-like 0x0A1A after the ped, the clip and the block.
struct ScriptAnimParams {
    std::int32_t command{0x0605};
    bool loop{}, lockX{}, lockY{}, lockFinal{};
    std::int32_t time{-1}; // milliseconds; -1 none
};

// CRunningScript::PlayAnimScriptCommand (0x1569460, flags at 0x15694BC..0x15695B3): the
// association flags of the task's clip. Partial always; looped when `loop`, or when there is a
// time and the last frame is not held; lockX extracts the velocity (0x40), lockY the x
// velocity (0x80); a clip that does not hold its last frame removes itself at its end; 0x0A1A
// does not add to the partial blend. 0x0812 only clears the task's interruptable flag.
SA_CORE_API std::uint16_t PlayAnimScriptFlags(const ScriptAnimParams& params);
// TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM (case 0x4733A6, flags at 0x473443..0x473479): the
// clip of its CTaskSimpleSlideToCoord. Partial; looped when `loop` or a time above 0; lockX
// 0x40, lockY 0x80; without lockFinal it removes itself at its end (0x8).
SA_CORE_API std::uint16_t SlideToCoordAnimFlags(const ScriptAnimParams& params);
// The same case's slide speed (0x4733E3): a negative one becomes 0.1 (0x3DCCCCCD).
SA_CORE_API float SlideToCoordSpeed(float speed);
// TASK_PICK_UP_OBJECT (CRunningScript::ScriptTaskPickUpObject, 0x156B52D) and
// CTaskSimpleHoldEntity::StartAnim (0x693063): 0x10 with a time, else 0x18, then | 0x414.
SA_CORE_API std::uint16_t PickUpEntityAnimFlags(std::int32_t time);
// The task's m_bDontInterrupt (BL at 0x1569485/0x15694CC): false for 0x0812 only.
SA_CORE_API bool PlayAnimScriptInterruptable(std::int32_t command);

// RpAnimBlendClumpGetAssociation(clump, name) (0x4D6870): the first association whose clip has
// the name (CKeyGen::GetUppercaseKey compare); nullptr when there is none.
SA_CORE_API AnimBlendAssociation* FindAssociationByName(AnimBlendClump& clump, std::string_view name);
SA_CORE_API const AnimBlendAssociation* FindAssociationByName(const AnimBlendClump& clump, std::string_view name);

// GET_CHAR_ANIM_CURRENT_TIME (0x4917DC): m_fCurrentTime / m_pHierarchy->m_fTotalLength in
// single precision.
SA_CORE_API float AnimProgress(const AnimBlendAssociation& association);

// CTaskSimpleAnim::MakeAbortable (0x61A790) with ABORT_PRIORITY_IMMEDIATE (2), as
// CLEAR_CHAR_TASKS_IMMEDIATELY aborts the task: the clip blends out and removes itself
// (BLEND_AUTO_REMOVE); a partial clip at -1000 per second. A full clip is replaced by
// CAnimManager::BlendAnimation(clump, ped's motion group, ANIM_IDLE 3, 1000): returns false for
// one, which the caller has to blend itself.
SA_CORE_API bool AbortNamedAnimImmediately(AnimBlendAssociation& association);

// CTaskSimpleAnim::~CTaskSimpleAnim (0x61A6F0), when another task replaces the named one: the
// clip removes itself once blended out; unless the task holds its last frame (bit 2 of +0xC,
// CTaskSimpleRunNamedAnim's ninth argument, 0x61A9B4), a clip still blending in or steady
// fades at -4 per second.
SA_CORE_API void ReleaseNamedAnim(AnimBlendAssociation& association, bool holdLastFrame);

}
