#pragma once

// The objects a script makes with CREATE_OBJECT (0x0107) and CREATE_OBJECT_NO_OFFSET (0x029B),
// as gta_sa.exe 1.0 US builds them, and the clip PLAY_OBJECT_ANIM (0x075A) plays on an object
// whose model is a clump (an IDE "anim" model: the changing-room door CJ_BINCO_DOOR of the
// clothes shops and wardrobes, the tattoo chair). docs/notes/script-objects.ru.md.
#include "AnimBlendClump.h"
#include "AnimManager.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace sa {

// CObject::Init (0x59FAA0) sets m_nAreaCode to 13, which the renderer (0x554476) draws in every
// area: a script object is drawn in the interior it was made in without SET_OBJECT_AREA_VISIBLE.
// An object made from a dummy copies the dummy's area afterwards (0x5A1E83); a script one does not.
constexpr std::uint8_t kScriptObjectAreaCode = 13;
// CRenderer::SetupEntityVisibility (0x554476): the entity's area is the current one or 13.
SA_CORE_API bool EntityAreaVisible(std::uint8_t areaCode, std::int32_t currArea);

// CObject::m_nObjectType (+0x13C) a script gives its object (0x4697A2 / 0x47F524).
constexpr std::uint8_t kObjectTypeMission = 2;
constexpr std::uint8_t kObjectTypeExternalScript = 6;
// 6 for an external script (CRunningScript +0xC7) or a brain (+0xC9 not 0xFF), else 2.
SA_CORE_API std::uint8_t ScriptObjectType(bool externalScript, std::uint8_t brainType);

// The z the object is placed at (0x4697C8..0x469817, NO_OFFSET 0x47F54A..0x47F588): a z of -100
// or less (x87 C0 or C3) is CWorld::FindGroundZForCoord(x, y) (0x569660); CREATE_OBJECT then adds
// CEntity::GetDistanceFromCentreOfMassToBaseOfModel (0x536BE0: minus the collision box's min z),
// single precision; NO_OFFSET does not.
SA_CORE_API float ScriptObjectZ(float x, float y, float z, bool noOffset, float colMinZ,
    const std::function<float(float, float)>& findGroundZ);

// SET_OBJECT_HEADING (case 0x47CCEE): below 0 +360, above 360 -360, then times 0.017453292
// (0x8595EC) in single precision for CPlaceable::SetHeading (0x43E0C0), which
// turns the matrix with SetRotateZOnly.
SA_CORE_API float ScriptObjectHeadingRadians(float degrees);

// PLAY_OBJECT_ANIM (case 0x46E9FC, 0x46EA65..0x46EA81): 2 (looped) when `loop`, | 8 unless
// `playOnce`; CAnimManager::BlendAnimation takes them as the association's flags.
SA_CORE_API std::uint16_t PlayObjectAnimFlags(bool loop, bool playOnce);

// The clump of a script object of an "anim" model: its frames below the clump frame, and whether
// RpAnimBlendClumpInit has run (it runs on the first PLAY_OBJECT_ANIM, 0x46EA8C..0x46EA9C).
// A CObject keeps CAnimBlendClumpData::m_PedPosition null (only CPed and CCutsceneObject set
// it), so its root frame moves with the clip instead of extracting velocity.
struct SA_CORE_API ScriptObjectClump {
    ScriptObjectClump() = default;
    ScriptObjectClump(const ScriptObjectClump&) = delete;
    ScriptObjectClump& operator=(const ScriptObjectClump&) = delete;
    ScriptObjectClump(ScriptObjectClump&&) = default;
    ScriptObjectClump& operator=(ScriptObjectClump&&) = default;

    std::vector<AnimFrameNode> nodes;
    AnimBlendClump clump;
    bool initialised{};
};

// PLAY_OBJECT_ANIM's call on the clump (0x46EA84..0x46EAAF): RpAnimBlendClumpInit when it has
// not run, then CAnimManager::BlendAnimation(clump, clip, PlayObjectAnimFlags, delta).
SA_CORE_API AnimBlendAssociation* PlayObjectAnim(const AnimManager& anims, ScriptObjectClump& object,
    const AnimBlendHierarchy& clip, float delta, bool loop, bool playOnce);
// IS_OBJECT_PLAYING_ANIM (case 0x470B91): an initialised clump with an association of the name.
SA_CORE_API bool IsObjectPlayingAnim(const ScriptObjectClump& object, std::string_view name);
// GET_OBJECT_ANIM_CURRENT_TIME (case 0x470C0C): m_fCurrentTime / the clip's total time, 0
// without the association.
SA_CORE_API float ObjectAnimCurrentTime(const ScriptObjectClump& object, std::string_view name);
// CEntity::UpdateAnim (0x535F00) from CWorld::Process: with an association on the clump,
// RpAnimBlendClumpUpdateAnimations(clump, CTimer::ms_fTimeStep * 0.02, on screen).
SA_CORE_API void UpdateObjectAnim(ScriptObjectClump& object, float timeStep, bool onScreen);

}
