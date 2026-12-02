// Script-created objects (ScriptObjects.h): the placement CREATE_OBJECT gives them and the clip
// PLAY_OBJECT_ANIM plays on their clump, read from gta_sa.exe 1.0 US at the addresses cited.
#include "ScriptObjects.h"

#include "ScriptNamedAnim.h"

namespace sa {

bool EntityAreaVisible(std::uint8_t areaCode, std::int32_t currArea) {
    // 0x554476: movzx of the area byte compared with CGame::currArea, then the byte with 13.
    return static_cast<std::int32_t>(areaCode) == currArea || areaCode == kScriptObjectAreaCode;
}

std::uint8_t ScriptObjectType(bool externalScript, std::uint8_t brainType) {
    // 0x4697A2..0x4697C1: m_bIsExternal, then the brain byte against 0xFF.
    return (externalScript || brainType != 0xFF) ? kObjectTypeExternalScript : kObjectTypeMission;
}

float ScriptObjectZ(float x, float y, float z, bool noOffset, float colMinZ,
    const std::function<float(float, float)>& findGroundZ) {
    // fcomp with -100.0 (0x859014): C0 (below) or C3 (equal) takes the ground. A NaN sets C0, C2
    // and C3 together; the parity of AH & 0x41 is then even and the jump skips the ground.
    float placed = z;
    if (z <= -100.0f && findGroundZ) {
        placed = findGroundZ(x, y);
    }
    if (!noOffset) {
        // fld [colModel + 8] (bounding box min z), fchs, fadd the z: single precision under the
        // game's control word 0x7F.
        placed = -colMinZ + placed;
    }
    return placed;
}

float ScriptObjectHeadingRadians(float degrees) {
    // fcom 0 / test ah, 5 / jp: the add runs when C0 alone is set (below 0); fcom 360 /
    // test ah, 0x41 / jne: the subtract runs when neither C0 nor C3 is set (above 360).
    float heading = degrees;
    if (heading < 0.0f) {
        heading = heading + 360.0f;
    }
    if (heading > 360.0f) {
        heading = heading - 360.0f;
    }
    return heading * 0.017453292f; // 0x8595EC
}

std::uint16_t PlayObjectAnimFlags(bool loop, bool playOnce) {
    // 0x46EA65..0x46EA81: EBX = 0, 2 when ScriptParams[1] is not 0; | 8 when ScriptParams[2] is 0.
    std::uint16_t flags = loop ? 2 : 0;
    if (!playOnce) {
        flags = static_cast<std::uint16_t>(flags | 8);
    }
    return flags;
}

AnimBlendAssociation* PlayObjectAnim(const AnimManager& anims, ScriptObjectClump& object,
    const AnimBlendHierarchy& clip, float delta, bool loop, bool playOnce) {
    if (!object.initialised) {
        // RpAnimBlendClumpIsInitialized (0x4D6760), else RpAnimBlendClumpInit (0x4D6720).
        object.clump.InitNonSkinned(object.nodes);
        object.clump.extractMovement = false;
        object.initialised = true;
    }
    return anims.BlendAnimation(object.clump, clip, PlayObjectAnimFlags(loop, playOnce), delta);
}

bool IsObjectPlayingAnim(const ScriptObjectClump& object, std::string_view name) {
    // 0x470BBE..0x470BF4: a clump (RwObject type 2), initialised, with the association.
    return object.initialised && FindAssociationByName(object.clump, name) != nullptr;
}

float ObjectAnimCurrentTime(const ScriptObjectClump& object, std::string_view name) {
    // 0x470C3A..0x470C63: fld m_fCurrentTime, fdiv m_pHierarchy->m_fTotalLength, fstp float.
    const AnimBlendAssociation* association = object.initialised ? FindAssociationByName(object.clump, name) : nullptr;
    if (!association) {
        return 0.0f;
    }
    return AnimProgress(*association);
}

void UpdateObjectAnim(ScriptObjectClump& object, float timeStep, bool onScreen) {
    // 0x535F14..0x535F2A: an RpClump with a first association (0x4D15E0); then the update with
    // ms_fTimeStep * 0.02 (0x858B38) in single precision.
    if (!object.initialised || object.clump.associations.empty()) {
        return;
    }
    object.clump.Update(timeStep * 0.02f, onScreen);
}

}
