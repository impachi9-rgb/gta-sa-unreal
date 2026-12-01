#pragma once

// What the parachute scripts ask of the game (ScriptCommandsAirborne.cpp). In gta_sa.exe 1.0 US
// the parachute is not a ped task: the streamed scripts player_parachute.scm (the player's jump)
// and parachute.scm (a ped's) drive it with these commands, the PARACHUTE animations and the
// parachute object. Every method has a neutral default that reports itself once; the host
// overrides what it can. docs/notes/aircraft.ru.md.
#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <cstdint>

namespace sa::scm {

class SA_CORE_API ScriptAirborne : public ScriptWorldBase {
public:
    // CPlaceable::GetHeading (0x441DB0) of the ped's vehicle when it is in one (bInVehicle and
    // m_pVehicle), else of the ped, in radians.
    virtual float GetHeadingOfCharOrCar(std::int32_t ped);
    // CPhysical::m_vecMoveSpeed of the ped and CPhysical::SetVelocity (0x441130).
    virtual Vec3 GetMoveSpeed(std::int32_t ped);
    virtual void SetMoveSpeed(std::int32_t ped, Vec3 speed);
    // CWorld::Remove, CPlaceable::SetOrientation(x, y, z) (0x439A80) in radians, CWorld::Add.
    virtual void SetOrientation(std::int32_t ped, Vec3 radians);
    // 0x0818 (case 0x473CB3): bIsInTheAir (+0x46C bit 9); else not bIsStanding and, with the
    // flag +0x470 bit 4 or bit 31, a simplest active task 0xCF (TASK_SIMPLE_FALL).
    virtual bool IsInAir(std::int32_t ped);
    // CWorld::FindGroundZFor3DCoord(x, y, z, null, null) (0x5696C0).
    virtual float FindGroundZFor3DCoord(Vec3 position);
    // CPed::CreateDeadPedPickupCoors (0x459180).
    virtual Vec3 GetDeadPedPickupCoords(std::int32_t ped);
    // CTaskSimplePause(ms) given as the ped's scripted task (GivePedScriptedTask 0x465C20).
    virtual void TaskPause(std::int32_t ped, int milliseconds);
    // TheCamera.Cams[ActiveCam].Source (0xB6F338 + ActiveCam * 0x238).
    virtual Vec3 GetActiveCameraSource();
    // CPhysical::AttachEntityToEntity(ped, offset, rotation in radians) (0x54D570) on the object.
    virtual void AttachObjectToChar(std::int32_t object, std::int32_t ped, Vec3 offset, Vec3 radians);
    // CWorld::Players[1].m_pPed is set (0x441390).
    virtual bool Is2PlayerGameGoingOn();
    // 0x0815 (case 0x473A01): the object's move speed becomes (target - position) / time step,
    // each axis clamped to [-1, 1], the entities around the target are marked for collision
    // (CTrain::MarkSurroundingEntitiesForCollisionWithTrain, 25 m) and the object moves there.
    // A z at or below -100 is first put on the ground (CWorld::FindGroundZForCoord).
    virtual void SetObjectCoordinatesAndVelocity(std::int32_t object, Vec3 target);
    // CObject +0x15C m_fScale.
    virtual void SetObjectScale(std::int32_t object, float scale);
    // CPhysical flag +0x40 0x10000000 (bCanBeCollidedWith, the collision record), and
    // m_nNumEntitiesCollided (+0xB9) > 0.
    virtual void SetObjectRecordsCollisions(std::int32_t object, bool on);
    virtual bool HasObjectCollidedWithAnything(std::int32_t object);
    // CTheScripts::RemoveThisObjectElegantly: the object fades out before it is deleted.
    virtual void RemoveObjectElegantly(std::int32_t object);
};

// The heading of 0x0172 GET_CHAR_HEADING (case 0x47CAA9): radians times 57.29578 (0x859878),
// then below 0 plus 360 and above 360 minus 360, each step rounded to float.
SA_CORE_API float ScriptHeadingDegrees(float radians);

}
