#pragma once

// What the commands of the shop, gym, tattoo and vending machine scripts ask of the game
// (ScriptCommandsShopScripts.cpp), beyond the interfaces of ScriptWorldEntities.h and
// ScriptWorldShops.h. Each method names the executable function its command calls; the
// defaults report themselves once. docs/notes/script-brains.ru.md.
#include "SaCoreExport.h"
#include "ScriptBrains.h"
#include "ScriptWorldBase.h"

#include <cstdint>
#include <string_view>

namespace sa::scm {

class SA_CORE_API ScriptShopScripts : public ScriptWorldBase {
public:
    // Players (CPlayerInfo of CWorld::Players[player]).
    virtual std::int32_t GetMoney(int player);                      // m_nMoney (+0xB8)
    virtual std::int32_t GetMaxArmour(int player);                  // m_nMaxArmour (+0x150, a byte)
    // IS_PLAYER_TARGETTING_CHAR (0x48A40C): the player ped's m_pTargetedObject (+0x71C) is the
    // ped, or with the mouse 3rd-person camera (0xB6EC2E) and CPad::GetTarget its +0x79C is.
    virtual bool IsTargettingChar(int player, std::int32_t ped);
    virtual bool IsUsingJetpack(int player);                        // CPedIntelligence::GetTaskJetPack
    // CPad::GetPad(pad)->bDisablePlayerEnterCar (+0x119) = !on.
    virtual void SetEnterCarButton(int pad, bool on);
    virtual void SetDuckButton(int pad, bool on);                   // 0x082A: CPad::DisablePlayerDuck = !on
    virtual void SetCycleWeaponButton(int pad, bool on);            // 0x0992: CPad::DisablePlayerCycleWeapon = !on
    // CPad::GetPad(pad)->StartShake(time, intensity, 0) (0x53F920).
    virtual void ShakePad(int pad, std::uint16_t time, std::uint8_t intensity);
    // CPad::GetPad(pad)->NewState: left stick x, y, right stick x, y (int16 each).
    struct Sticks { std::int16_t leftX, leftY, rightX, rightY; };
    virtual Sticks GetAnalogueSticks(int pad);

    // Peds (CPedPool::GetAtRef).
    virtual float GetArmour(std::int32_t ped);                      // CPed::m_fArmour (+0x548)
    virtual bool IsShooting(std::int32_t ped);                      // m_nPedFlags bit 16 (+0x46E bit 0)
    virtual int GetLastWeaponDamage(std::int32_t ped);              // CPed::m_nLastWeaponDamage (+0x760, int8)
    struct WeaponInSlot { std::int32_t type{}; std::int32_t ammo{}; };
    // CPed::m_aWeapons[slot] (+0x584 + slot * 0x1C): the type and m_nTotalAmmo.
    virtual WeaponInSlot GetWeaponInSlot(std::int32_t ped, int slot);
    virtual void DetachFromCar(std::int32_t ped);                   // CPed::DettachPedFromEntity (0x5E7EC0)
    virtual void SetUsesCollision(std::int32_t ped, bool on);       // CEntity flag bUsesCollision
    // CRunningScript::SetCharCoordinates (0x464DC0) with bWarpGang false; `offset` adds the
    // ped's distance from its feet to its centre.
    virtual void SetCoordinatesDontWarpGang(std::int32_t ped, Vec3 position, bool offset);
    // CPed::Say(phrase, 0, 1.0, overrideSilence, important, frontEnd) (0x5EFFE0).
    virtual std::int16_t SayContext(std::int32_t ped, std::uint16_t phrase, std::uint8_t overrideSilence,
                                    std::uint8_t important, std::uint8_t frontEnd);
    // Animations of the ped's clump (RpAnimBlendClumpGetAssociation by name, 0x4D6870).
    virtual void SetAnimSpeed(std::int32_t ped, std::string_view anim, float speed);        // m_fSpeed
    virtual void SetAnimPlayingFlag(std::int32_t ped, std::string_view anim, bool playing); // flag 1
    // CAnimBlendAssociation::SetCurrentTime(m_pHierarchy->m_fTotalTime * progress) (0x4CEA80).
    virtual void SetAnimProgress(std::int32_t ped, std::string_view anim, float progress);
    // ATTACH_CHAR_TO_OBJECT (0x48C49D): CPed::AttachPedToEntity (0x5E7CB0) with the object.
    virtual void AttachToObject(std::int32_t ped, std::int32_t object, Vec3 offset, int orientation,
                                float angleLimitRadians, int weapon);
    // TASK_HANDS_UP (0x49017F): CTaskSimpleHandsUp; -1 is 20000 ms, -2 forever.
    virtual void TaskHandsUp(std::int32_t ped, std::int32_t milliseconds);
    virtual void TaskStayInSamePlace(std::int32_t ped, bool on);   // CTaskSimpleSetStayInSamePlace
    // TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM (0x4733A6).
    virtual void TaskSlideToCoordAndPlayAnim(std::int32_t ped, Vec3 position, float headingRadians, float radius,
                                             std::string_view anim, std::string_view block, float delta, bool loop,
                                             bool lockX, bool lockY, bool lockF, std::int32_t time);
    // TASK_PICK_UP_SECOND_OBJECT (0x46AF50 reads the parameters itself).
    virtual void TaskPickUpSecondObject(std::int32_t ped, std::int32_t object, Vec3 offset, int bone, int flag,
                                        std::string_view anim, std::string_view block, int time);
    virtual void DropSecondObject(std::int32_t ped, bool on);       // DROP_SECOND_OBJECT (0x47906B)
    // TASK_PLAY_ANIM_SECONDARY (0x470150 reads the parameters itself).
    virtual void TaskPlayAnimSecondary(std::int32_t ped, std::string_view anim, std::string_view block, float delta,
                                       bool loop, bool lockX, bool lockY, bool lockF, std::int32_t time);
    // SET_CHAR_USES_COLLISION_CLOSEST_OBJECT_OF_TYPE (0x478A13): CWorld::FindObjectsOfTypeInRange.
    virtual void SetUsesCollisionClosestObjectOfType(Vec3 position, float radius, int model, bool on,
                                                     std::int32_t ped);

    // Objects (CObjectPool::GetAtRef).
    virtual void MarkObjectAsNoLongerNeeded(std::int32_t object);   // CTheScripts::CleanUpThisObject (0x4866C0)
    virtual void SetObjectCollision(std::int32_t object, bool on);  // CEntity flag bUsesCollision
    virtual std::int32_t GetObjectModel(std::int32_t object);       // m_nModelIndex (+0x22, int16)
    // PLAY_OBJECT_ANIM (0x46E9FC): CAnimManager::BlendAnimation on the object's clump with flags 2
    // (loop) and 8 (lock last frame when not playing once); false without a clump.
    virtual bool PlayObjectAnim(std::int32_t object, std::string_view anim, std::string_view block, float delta,
                                bool loop, bool playOnce);
    virtual void SetObjectAnimSpeed(std::int32_t object, std::string_view anim, float speed);
    virtual bool IsObjectPlayingAnim(std::int32_t object, std::string_view anim);
    // m_fCurrentTime / m_pHierarchy->m_fTotalTime, 0 without the animation.
    virtual float GetObjectAnimCurrentTime(std::int32_t object, std::string_view anim);
    // DETACH_OBJECT (0x4954E2): CPhysical::DettachEntityFromEntity with a push.
    virtual void DetachObject(std::int32_t object, Vec3 direction, bool collisionCheck);

    // Game and presentation.
    virtual void DisplayRadar(bool on);                             // CHud::bScriptDontDisplayRadar = !on
    virtual void ClearOnscreenCounter(std::uint16_t var);          // CUserDisplay::OnscnTimer.ClearCounter
    virtual void AddOnscreenCounterWithString(std::uint16_t var, std::uint16_t type, std::string_view label,
                                              std::int32_t line);  // OnscnTimer.AddCounter (0x44CDA0)
    // POINT_CAMERA_AT_CHAR (0x47C446): TheCamera.TakeControl(ped, mode, switchStyle, 1).
    virtual void PointCameraAtChar(std::int32_t ped, std::uint16_t mode, std::uint16_t switchStyle);
    virtual void KillFxSystem(std::int32_t fx);                     // FxSystem_c::Kill (0x4AA3F0)
    // GET_MODEL_DIMENSIONS: the bounding box of the model's collision.
    virtual bool GetModelDimensions(int model, Vec3& min, Vec3& max);
    virtual void GetCurrentDate(std::int32_t& day, std::int32_t& month); // CClock 0xB70154, 0xB70155
    virtual bool HasLanguageChanged();                              // CMenuManager::HasLanguageChanged
    // Script sprites and rectangles are core state: ScriptVm::drawing (ScriptDrawing.h).
};

}
