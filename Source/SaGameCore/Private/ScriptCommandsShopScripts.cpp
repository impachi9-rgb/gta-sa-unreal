// The commands of script brains (CScriptsForBrains) and the ones the shop, gym, tattoo and
// vending machine scripts need: parameters in the order of gta_sa.exe 1.0 US, the work in
// ScriptBrains and ScriptShopScripts. docs/notes/script-brains.ru.md.
#include "ScriptCommandHelpers.h"

#include "AnimBlendHierarchy.h"
#include "WeaponInfo.h"

#include <cmath>
#include <cstring>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

ScriptShopScripts& World(ScriptVm& vm) { return *vm.world.shopScripts; }

// A text label of `length` bytes (animation names are read with 0x18, blocks with 0x10).
std::string LabelN(ScriptVm& vm, RunningScript& s, std::uint8_t length) {
    char text[32]{};
    vm.ReadTextLabelFromScript(s, text, length);
    return std::string(text, strnlen(text, length));
}

// Release of a mission entity from CMissionCleanup when the script uses it.
void Released(ScriptVm& vm, RunningScript& s, std::int32_t handle, std::uint8_t type) {
    if (s.usesMissionCleanup) {
        vm.RemoveFromMissionCleanup(handle, type);
    }
}

constexpr float kDegToRad = std::bit_cast<float>(0x3C8EFA35u);  // 0.0174533 (0x8595EC)

// ---- Script brains -------------------------------------------------------------------------

// 0x0928 ALLOCATE_STREAMED_SCRIPT_TO_RANDOM_PED script model chance (C3, case 0x476D3F):
// AddNewScriptBrain(script, model, chance, 0, -1, -1.0). The script index goes through
// CStreamedScripts::GetProperIndexFromIndexUsedByScript (0x470810); the port keeps streamed
// scripts in main.scm's order, so it is the same index.
CMD(AllocateStreamedScriptToRandomPed) {
    vm.CollectParameters(s, 3);
    vm.brains.AddNewScriptBrain(static_cast<std::int16_t>(I(vm, 0)), static_cast<std::int16_t>(I(vm, 1)),
                                static_cast<std::uint16_t>(I(vm, 2)), kBrainRandomPed, -1, -1.0f);
    return R::Continue;
}

// 0x0929 ALLOCATE_STREAMED_SCRIPT_TO_OBJECT script model chance radius group (C5, case
// 0x476D99): a negative model names UsedObjectArray[-model].
CMD(AllocateStreamedScriptToObject) {
    vm.CollectParameters(s, 5);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 1));
    vm.brains.AddNewScriptBrain(static_cast<std::int16_t>(I(vm, 0)), static_cast<std::int16_t>(model),
                                static_cast<std::uint16_t>(I(vm, 2)), kBrainObject,
                                static_cast<std::int8_t>(I(vm, 4)), F(vm, 3));
    return R::Continue;
}

// 0x07D3 REGISTER_SCRIPT_BRAIN_FOR_CODE_USE (type 3, case 0x47236A) and 0x0884
// REGISTER_ATTRACTOR_SCRIPT_BRAIN_FOR_CODE_USE (type 5, case 0x471C8F) script name (C1 T).
CMD(RegisterScriptBrain) {
    vm.CollectParameters(s, 1);
    const auto script = static_cast<std::int16_t>(I(vm, 0));
    const std::string name = Label(vm, s);
    vm.brains.AddNewStreamedScriptBrainForCodeUse(script, name, command == 0x0884 ? kBrainAttractor : kBrainCodePed);
    return R::Continue;
}

// 0x0977 IS_OBJECT_WITHIN_BRAIN_ACTIVATION_RANGE object (C1, case 0x4786D6): the player exists,
// the object exists and it is within its brain's radius of the player's centre of the world.
CMD(IsObjectWithinBrainActivationRange) {
    vm.CollectParameters(s, 1);
    const std::int32_t object = I(vm, 0);
    ScriptBrainEntities& e = *vm.world.brains;
    bool in = false;
    if (e.PlayerExists() && e.Object(object)) {
        in = vm.brains.IsObjectWithinBrainActivationRange(vm, object, e.PlayerCentreOfWorld());
    }
    vm.UpdateCompareFlag(s, in);
    return R::Continue;
}

// 0x0A46 SWITCH_OBJECT_BRAINS group on (C2, case 0x47A5A0): the group as a byte.
CMD(SwitchObjectBrains) {
    vm.CollectParameters(s, 2);
    vm.brains.SwitchAllObjectBrainsWithThisId(static_cast<std::int8_t>(I(vm, 0)), I(vm, 1) != 0);
    return R::Continue;
}

// ---- Players -------------------------------------------------------------------------------

// 0x010A IS_SCORE_GREATER player value (C2, case 0x46994E): money > value, signed.
CMD(IsScoreGreater) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, World(vm).GetMoney(I(vm, 0)) > I(vm, 1));
    return R::Continue;
}

// 0x010B STORE_SCORE player -> money (C1 S1, case 0x46998A).
CMD(StoreScore) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {World(vm).GetMoney(I(vm, 0))});
    return R::Continue;
}

// 0x0945 GET_PLAYER_MAX_ARMOUR player -> armour (C1 S1, case 0x47742B).
CMD(GetPlayerMaxArmour) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {World(vm).GetMaxArmour(I(vm, 0))});
    return R::Continue;
}

// 0x0457 IS_PLAYER_TARGETTING_CHAR player ped (C2, case 0x48A40C).
CMD(IsPlayerTargettingChar) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, World(vm).IsTargettingChar(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x0A0C IS_PLAYER_USING_JETPACK player (C1, case 0x47B84C).
CMD(IsPlayerUsingJetpack) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, World(vm).IsUsingJetpack(I(vm, 0)));
    return R::Continue;
}

// 0x07CC SET_PLAYER_ENTER_CAR_BUTTON pad on (C2, case 0x46CA3C).
CMD(SetPlayerEnterCarButton) {
    vm.CollectParameters(s, 2);
    World(vm).SetEnterCarButton(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x015B SHAKE_PAD pad time intensity (C3, case 0x47C4DB): time as uint16, intensity as a byte.
CMD(ShakePad) {
    vm.CollectParameters(s, 3);
    World(vm).ShakePad(I(vm, 0), static_cast<std::uint16_t>(I(vm, 1)), static_cast<std::uint8_t>(I(vm, 2)));
    return R::Continue;
}

// 0x0494 GET_POSITION_OF_ANALOGUE_STICKS pad -> lx ly rx ry (C1 S4, case 0x48AEDC), each a
// sign-extended int16 of CPad::NewState.
CMD(GetPositionOfAnalogueSticks) {
    vm.CollectParameters(s, 1);
    const ScriptShopScripts::Sticks st = World(vm).GetAnalogueSticks(I(vm, 0));
    Store(vm, s, {st.leftX, st.leftY, st.rightX, st.rightY});
    return R::Continue;
}

// ---- Peds ----------------------------------------------------------------------------------

// 0x0226 GET_CHAR_HEALTH ped -> health (C1 S1, case 0x47EA2B): m_fHealth truncated (_ftol).
// 0x04DD GET_CHAR_ARMOUR ped -> armour (case 0x48C12A): m_fArmour truncated.
CMD(GetCharHealthOrArmour) {
    vm.CollectParameters(s, 1);
    const float value = command == 0x0226 ? vm.world.peds->GetHealth(I(vm, 0)) : World(vm).GetArmour(I(vm, 0));
    Store(vm, s, {static_cast<std::int32_t>(value)});
    return R::Continue;
}

// 0x02E0 IS_CHAR_SHOOTING ped (C1, case 0x480521).
CMD(IsCharShooting) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, World(vm).IsShooting(I(vm, 0)));
    return R::Continue;
}

// CDarkel::CheckDamagedWeaponType (0x43D9E0): 56 any melee weapon (0..15), 57 any weapon
// (0..45, 51, 52); -1 matches nothing.
bool CheckDamagedWeaponType(int damaged, int type) {
    if (damaged == -1) {
        return false;
    }
    if (type == 56) {
        return damaged >= 0 && damaged <= 15;
    }
    if (type == 57) {
        return (damaged >= 0 && damaged <= 45) || damaged == 51 || damaged == 52;
    }
    return false;
}

// 0x031D HAS_CHAR_BEEN_DAMAGED_BY_WEAPON ped weapon (C2, case 0x480E14): false without the ped;
// 56 and 57 go through CheckDamagedWeaponType, other types compare with m_nLastWeaponDamage.
CMD(HasCharBeenDamagedByWeapon) {
    vm.CollectParameters(s, 2);
    const std::int32_t ped = I(vm, 0), weapon = I(vm, 1);
    bool damaged = false;
    if (vm.world.peds->Exists(ped)) {
        const int last = World(vm).GetLastWeaponDamage(ped);
        damaged = weapon == 56 || weapon == 57 ? CheckDamagedWeaponType(last, weapon) : last == weapon;
    }
    vm.UpdateCompareFlag(s, damaged);
    return R::Continue;
}

// 0x0489 SHUT_CHAR_UP ped on (C2, case 0x48ACCD): CPed::DisablePedSpeech(0) or EnablePedSpeech;
// nothing without the ped.
CMD(ShutCharUp) {
    vm.CollectParameters(s, 2);
    const std::int32_t ped = I(vm, 0);
    if (!vm.world.peds->Exists(ped)) {
        return R::Continue;
    }
    if (I(vm, 1) != 0) {
        vm.world.peds->DisableSpeech(ped, false);
    } else {
        vm.world.peds->EnableSpeech(ped);
    }
    return R::Continue;
}

// 0x04B8 GET_CHAR_WEAPON_IN_SLOT ped slot -> type ammo model (C2 S3, case 0x48B75A): the
// model is CPickups::ModelForWeapon (0x454AC0 -> 0x1568BD0), GetWeaponInfo(type, 1)->m_nModelId1.
CMD(GetCharWeaponInSlot) {
    vm.CollectParameters(s, 2);
    const ScriptShopScripts::WeaponInSlot w = World(vm).GetWeaponInSlot(I(vm, 0), I(vm, 1));
    std::int32_t model = 0;
    const sa::WeaponInfoTable* weapons = vm.world.shops->Weapons();
    if (const sa::WeaponInfo* info = weapons ? weapons->Get(w.type, 1) : nullptr) {
        model = info->modelId1;
    }
    Store(vm, s, {w.type, w.ammo, model});
    return R::Continue;
}

// 0x0465 DETACH_CHAR_FROM_CAR ped (C1, case 0x48A861).
CMD(DetachCharFromCar) {
    vm.CollectParameters(s, 1);
    if (vm.world.peds->Exists(I(vm, 0))) {
        World(vm).DetachFromCar(I(vm, 0));
    }
    return R::Continue;
}

// 0x0619 SET_CHAR_COLLISION ped on (C2, case 0x4919AC).
CMD(SetCharCollision) {
    vm.CollectParameters(s, 2);
    World(vm).SetUsesCollision(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x08C7 SET_CHAR_COORDINATES_DONT_WARP_GANG (offset, case 0x47536F) and 0x09BC
// SET_CHAR_COORDINATES_DONT_WARP_GANG_NO_OFFSET (case 0x479774) ped x y z (C4).
CMD(SetCharCoordinatesDontWarpGang) {
    vm.CollectParameters(s, 4);
    World(vm).SetCoordinatesDontWarpGang(I(vm, 0), V3(vm, 1), command == 0x08C7);
    return R::Continue;
}

// 0x09D5 SET_CHAR_SAY_CONTEXT_IMPORTANT ped phrase overrideSilence important frontEnd -> id
// (C5 S1, case 0x47AB57): the phrase as uint16, the flags as bytes, the result sign-extended.
CMD(SetCharSayContextImportant) {
    vm.CollectParameters(s, 5);
    const std::int16_t id = World(vm).SayContext(I(vm, 0), static_cast<std::uint16_t>(I(vm, 1)),
                                                 static_cast<std::uint8_t>(I(vm, 2)),
                                                 static_cast<std::uint8_t>(I(vm, 3)),
                                                 static_cast<std::uint8_t>(I(vm, 4)));
    Store(vm, s, {id});
    return R::Continue;
}

// 0x0393 SET_CHAR_ANIM_SPEED (case 0x48424A), 0x0612 SET_CHAR_ANIM_PLAYING_FLAG (0x491727),
// 0x0614 SET_CHAR_ANIM_CURRENT_TIME (0x491802) ped anim value (C1 T C1): the name is read with
// 0x18 bytes, the value collected after it.
CMD(SetCharAnim) {
    vm.CollectParameters(s, 1);
    const std::int32_t ped = I(vm, 0);
    const std::string anim = LabelN(vm, s, 0x18);
    vm.CollectParameters(s, 1);
    switch (command) {
    case 0x0393: World(vm).SetAnimSpeed(ped, anim, F(vm, 0)); break;
    case 0x0612: World(vm).SetAnimPlayingFlag(ped, anim, I(vm, 0) != 0); break;
    default: World(vm).SetAnimProgress(ped, anim, F(vm, 0)); break;
    }
    return R::Continue;
}

// 0x04F4 ATTACH_CHAR_TO_OBJECT ped object x y z orientation angle weapon (C8, case 0x48C49D):
// the angle limit in degrees times 0x8595EC; the orientation as uint16.
CMD(AttachCharToObject) {
    vm.CollectParameters(s, 8);
    World(vm).AttachToObject(I(vm, 0), I(vm, 1), V3(vm, 2), static_cast<std::uint16_t>(I(vm, 5)),
                             F(vm, 6) * kDegToRad, I(vm, 7));
    return R::Continue;
}

// 0x05C4 TASK_HANDS_UP ped time (C2, case 0x49017F): -1 is 20000 ms, -2 0x7FFFFFFF.
CMD(TaskHandsUp) {
    vm.CollectParameters(s, 2);
    std::int32_t time = I(vm, 1);
    if (time == -1) {
        time = 20000;
    } else if (time == -2) {
        time = 0x7FFFFFFF;
    }
    World(vm).TaskHandsUp(I(vm, 0), time);
    return R::Continue;
}

// 0x0638 TASK_STAY_IN_SAME_PLACE ped on (C2, case 0x492975); ped -1 adds to the open sequence.
CMD(TaskStayInSamePlace) {
    vm.CollectParameters(s, 2);
    World(vm).TaskStayInSamePlace(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x0804 TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM ped x y z heading radius anim block delta loop
// lockX lockY lockF time (C6 T T C6, case 0x4733A6): the heading in degrees times 0x8595EC.
CMD(TaskSlideToCoordAndPlayAnim) {
    vm.CollectParameters(s, 6);
    const std::int32_t ped = I(vm, 0);
    const Vec3 at = V3(vm, 1);
    const float heading = F(vm, 4) * kDegToRad;
    const float radius = F(vm, 5);
    const std::string anim = LabelN(vm, s, 0x18);
    const std::string block = LabelN(vm, s, 0x10);
    vm.CollectParameters(s, 6);
    World(vm).TaskSlideToCoordAndPlayAnim(ped, at, heading, radius, anim, block, F(vm, 0), I(vm, 1) != 0,
                                          I(vm, 2) != 0, I(vm, 3) != 0, I(vm, 4) != 0, I(vm, 5));
    return R::Continue;
}

// 0x09A0 TASK_PICK_UP_SECOND_OBJECT ped object x y z bone flag anim block time (C7 T T C1,
// read by 0x46AF50).
CMD(TaskPickUpSecondObject) {
    vm.CollectParameters(s, 7);
    const std::int32_t ped = I(vm, 0), object = I(vm, 1);
    const Vec3 offset = V3(vm, 2);
    const int bone = I(vm, 5), flag = I(vm, 6);
    const std::string anim = LabelN(vm, s, 0x18);
    const std::string block = LabelN(vm, s, 0x10);
    vm.CollectParameters(s, 1);
    World(vm).TaskPickUpSecondObject(ped, object, offset, bone, flag, anim, block, I(vm, 0));
    return R::Continue;
}

// 0x09A1 DROP_SECOND_OBJECT ped on (C2, case 0x47906B).
CMD(DropSecondObject) {
    vm.CollectParameters(s, 2);
    World(vm).DropSecondObject(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x0A1A TASK_PLAY_ANIM_SECONDARY ped anim block delta loop lockX lockY lockF time
// (C1 T T C6, read by 0x470150).
CMD(TaskPlayAnimSecondary) {
    vm.CollectParameters(s, 1);
    const std::int32_t ped = I(vm, 0);
    const std::string anim = LabelN(vm, s, 0x18);
    const std::string block = LabelN(vm, s, 0x10);
    vm.CollectParameters(s, 6);
    World(vm).TaskPlayAnimSecondary(ped, anim, block, F(vm, 0), I(vm, 1) != 0, I(vm, 2) != 0, I(vm, 3) != 0,
                                    I(vm, 4) != 0, I(vm, 5));
    return R::Continue;
}

// 0x0985 SET_CHAR_USES_COLLISION_CLOSEST_OBJECT_OF_TYPE x y z radius model on ped (C7, case
// 0x478A13); a negative model names UsedObjectArray[-model].
CMD(SetCharUsesCollisionClosestObjectOfType) {
    vm.CollectParameters(s, 7);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 4));
    World(vm).SetUsesCollisionClosestObjectOfType(V3(vm, 0), F(vm, 3), model, I(vm, 5) != 0, I(vm, 6));
    return R::Continue;
}

// ---- Objects -------------------------------------------------------------------------------

// 0x01C4 MARK_OBJECT_AS_NO_LONGER_NEEDED object (C1, case 0x47D78B): CleanUpThisObject, then
// the cleanup list drops it for a mission script (type 3).
CMD(MarkObjectAsNoLongerNeeded) {
    vm.CollectParameters(s, 1);
    World(vm).MarkObjectAsNoLongerNeeded(I(vm, 0));
    Released(vm, s, I(vm, 0), 3);
    return R::Continue;
}

// 0x0382 SET_OBJECT_COLLISION object on (C2, case 0x483580).
CMD(SetObjectCollision) {
    vm.CollectParameters(s, 2);
    World(vm).SetObjectCollision(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x09CC DOES_OBJECT_HAVE_THIS_MODEL object model (C2, case 0x47AA01): a negative model names
// UsedObjectArray[-model]; m_nModelIndex sign-extended.
CMD(DoesObjectHaveThisModel) {
    vm.CollectParameters(s, 2);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 1));
    vm.UpdateCompareFlag(s, static_cast<std::int16_t>(World(vm).GetObjectModel(I(vm, 0))) == model);
    return R::Continue;
}

// 0x075A PLAY_OBJECT_ANIM object anim block delta loop playOnce (C1 T T C3, case 0x46E9FC):
// the name read with 0x18 bytes, the block with 0x10; the result is whether it has a clump.
CMD(PlayObjectAnim) {
    vm.CollectParameters(s, 1);
    const std::int32_t object = I(vm, 0);
    const std::string anim = LabelN(vm, s, 0x18);
    const std::string block = LabelN(vm, s, 0x10);
    vm.CollectParameters(s, 3);
    vm.UpdateCompareFlag(s, World(vm).PlayObjectAnim(object, anim, block, F(vm, 0), I(vm, 1) != 0, I(vm, 2) != 0));
    return R::Continue;
}

// 0x0836 SET_OBJECT_ANIM_SPEED object anim speed (C1 T C1, case 0x470B2C).
CMD(SetObjectAnimSpeed) {
    vm.CollectParameters(s, 1);
    const std::int32_t object = I(vm, 0);
    const std::string anim = LabelN(vm, s, 0x18);
    vm.CollectParameters(s, 1);
    World(vm).SetObjectAnimSpeed(object, anim, F(vm, 0));
    return R::Continue;
}

// 0x0837 IS_OBJECT_PLAYING_ANIM object anim (C1 T, case 0x470B91).
CMD(IsObjectPlayingAnim) {
    vm.CollectParameters(s, 1);
    const std::int32_t object = I(vm, 0);
    const std::string anim = LabelN(vm, s, 0x18);
    vm.UpdateCompareFlag(s, World(vm).IsObjectPlayingAnim(object, anim));
    return R::Continue;
}

// 0x0839 GET_OBJECT_ANIM_CURRENT_TIME object anim -> time (C1 T S1, case 0x470C0C).
CMD(GetObjectAnimCurrentTime) {
    vm.CollectParameters(s, 1);
    const std::int32_t object = I(vm, 0);
    const std::string anim = LabelN(vm, s, 0x18);
    Store(vm, s, {Bits(World(vm).GetObjectAnimCurrentTime(object, anim))});
    return R::Continue;
}

// 0x0682 DETACH_OBJECT object x y z collisionCheck (C5, case 0x4954E2); passed as read.
CMD(DetachObject) {
    vm.CollectParameters(s, 5);
    World(vm).DetachObject(I(vm, 0), V3(vm, 1), I(vm, 4) != 0);
    return R::Continue;
}

// ---- Game, presentation and plain values ----------------------------------------------------

// 0x018C ADD_ONE_OFF_SOUND x y z sound (C4, case 0x47D034): AudioEngine.ReportMissionAudioEvent
// (0x507340) with the sound as uint16.
CMD(AddOneOffSound) {
    vm.CollectParameters(s, 4);
    vm.world.audio->ReportMissionAudioEventAtPosition(V3(vm, 0), static_cast<std::uint16_t>(I(vm, 3)));
    return R::Continue;
}

// 0x018D ADD_CONTINUOUS_SOUND x y z sound -> handle (C4 S1, case 0x47D07D): the executable makes
// no sound and stores ScriptParams[0], the bits of x.
CMD(AddContinuousSound) {
    vm.CollectParameters(s, 4);
    vm.StoreParameters(s, 1);
    return R::Continue;
}

// 0x02F6 SIN and 0x02F7 COS degrees -> value (C1 S1, cases 0x480948 and 0x48097D): the float
// times 0x8595EC, FSIN / FCOS, rounded to a float.
CMD(SinCos) {
    vm.CollectParameters(s, 1);
    const float radians = F(vm, 0) * kDegToRad;
    const double r = static_cast<double>(radians);
    const float value = static_cast<float>(command == 0x02F6 ? std::sin(r) : std::cos(r));
    Store(vm, s, {Bits(value)});
    return R::Continue;
}

// 0x0844 IS_VAR_TEXT_LABEL_EMPTY var (V, case 0x470F3B): the first byte is 0.
CMD(IsVarTextLabelEmpty) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    const char* bytes = vm.VarBytes(var, 1);
    vm.UpdateCompareFlag(s, bytes && bytes[0] == '\0');
    return R::Continue;
}

// 0x09A9 GET_HASH_KEY text -> key (T S1, case 0x4792AF): the label read with 15 bytes,
// CKeyGen::GetUppercaseKey (0x53CF30).
CMD(GetHashKey) {
    char text[16]{};
    vm.ReadTextLabelFromScript(s, text, 15);
    Store(vm, s, {static_cast<std::int32_t>(sa::UppercaseKey(std::string_view(text, strnlen(text, 15))))});
    return R::Continue;
}

// 0x0A0F HAS_LANGUAGE_CHANGED (case 0x47B8AD).
CMD(HasLanguageChanged) {
    vm.UpdateCompareFlag(s, World(vm).HasLanguageChanged());
    return R::Continue;
}

// 0x0835 GET_CURRENT_DATE -> day month (S2, case 0x470B03).
CMD(GetCurrentDate) {
    std::int32_t day = 0, month = 0;
    World(vm).GetCurrentDate(day, month);
    Store(vm, s, {day, month});
    return R::Continue;
}

// 0x0581 DISPLAY_RADAR on (C1, case 0x48EAFD).
CMD(DisplayRadar) {
    vm.CollectParameters(s, 1);
    World(vm).DisplayRadar(I(vm, 0) != 0);
    return R::Continue;
}

// 0x0151 CLEAR_ONSCREEN_COUNTER var (G, case 0x47C2F1).
CMD(ClearOnscreenCounter) {
    World(vm).ClearOnscreenCounter(vm.GetIndexOfGlobalVariable(s));
    return R::Continue;
}

// 0x04F7 DISPLAY_NTH_ONSCREEN_COUNTER_WITH_STRING var type line text (G C2 T, case 0x48C52F):
// AddCounter(var, type as uint16, label, line - 1).
CMD(DisplayNthOnscreenCounterWithString) {
    const std::uint16_t var = vm.GetIndexOfGlobalVariable(s);
    vm.CollectParameters(s, 2);
    const std::string label = Label(vm, s);
    World(vm).AddOnscreenCounterWithString(var, static_cast<std::uint16_t>(I(vm, 0)), label, I(vm, 1) - 1);
    return R::Continue;
}

// 0x0159 POINT_CAMERA_AT_CHAR ped mode switchStyle (C3, case 0x47C446): mode and style as uint16.
CMD(PointCameraAtChar) {
    vm.CollectParameters(s, 3);
    World(vm).PointCameraAtChar(I(vm, 0), static_cast<std::uint16_t>(I(vm, 1)), static_cast<std::uint16_t>(I(vm, 2)));
    return R::Continue;
}

// 0x0650 KILL_FX_SYSTEM fx (C1, case 0x494402).
CMD(KillFxSystem) {
    vm.CollectParameters(s, 1);
    World(vm).KillFxSystem(I(vm, 0));
    return R::Continue;
}

// 0x07E4 GET_MODEL_DIMENSIONS model -> minX minY minZ maxX maxY maxZ (C1 S6, case 0x472932):
// a negative model names UsedObjectArray[-model]; the collision model's bounding box.
CMD(GetModelDimensions) {
    vm.CollectParameters(s, 1);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 0));
    Vec3 min{}, max{};
    World(vm).GetModelDimensions(model, min, max);
    Store(vm, s, {Bits(min.x), Bits(min.y), Bits(min.z), Bits(max.x), Bits(max.y), Bits(max.z)});
    return R::Continue;
}

}

void RegisterShopScriptCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x0928, AllocateStreamedScriptToRandomPed}, {0x0929, AllocateStreamedScriptToObject},
        {0x07D3, RegisterScriptBrain}, {0x0884, RegisterScriptBrain}, {0x0977, IsObjectWithinBrainActivationRange},
        {0x0A46, SwitchObjectBrains},
        {0x010A, IsScoreGreater}, {0x010B, StoreScore}, {0x0945, GetPlayerMaxArmour}, {0x0457, IsPlayerTargettingChar},
        {0x0A0C, IsPlayerUsingJetpack}, {0x07CC, SetPlayerEnterCarButton}, {0x015B, ShakePad},
        {0x0494, GetPositionOfAnalogueSticks},
        {0x0226, GetCharHealthOrArmour}, {0x04DD, GetCharHealthOrArmour}, {0x02E0, IsCharShooting},
        {0x031D, HasCharBeenDamagedByWeapon}, {0x0489, ShutCharUp}, {0x04B8, GetCharWeaponInSlot},
        {0x0465, DetachCharFromCar}, {0x0619, SetCharCollision}, {0x08C7, SetCharCoordinatesDontWarpGang},
        {0x09BC, SetCharCoordinatesDontWarpGang}, {0x09D5, SetCharSayContextImportant}, {0x0393, SetCharAnim},
        {0x0612, SetCharAnim}, {0x0614, SetCharAnim}, {0x04F4, AttachCharToObject}, {0x05C4, TaskHandsUp},
        {0x0638, TaskStayInSamePlace}, {0x0804, TaskSlideToCoordAndPlayAnim}, {0x09A0, TaskPickUpSecondObject},
        {0x09A1, DropSecondObject}, {0x0A1A, TaskPlayAnimSecondary}, {0x0985, SetCharUsesCollisionClosestObjectOfType},
        {0x01C4, MarkObjectAsNoLongerNeeded}, {0x0382, SetObjectCollision}, {0x09CC, DoesObjectHaveThisModel},
        {0x075A, PlayObjectAnim}, {0x0836, SetObjectAnimSpeed}, {0x0837, IsObjectPlayingAnim},
        {0x0839, GetObjectAnimCurrentTime}, {0x0682, DetachObject},
        {0x018C, AddOneOffSound}, {0x018D, AddContinuousSound}, {0x02F6, SinCos}, {0x02F7, SinCos},
        {0x0844, IsVarTextLabelEmpty}, {0x09A9, GetHashKey}, {0x0A0F, HasLanguageChanged}, {0x0835, GetCurrentDate},
        {0x0581, DisplayRadar}, {0x0151, ClearOnscreenCounter}, {0x04F7, DisplayNthOnscreenCounterWithString},
        {0x0159, PointCameraAtChar}, {0x0650, KillFxSystem}, {0x07E4, GetModelDimensions},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}
