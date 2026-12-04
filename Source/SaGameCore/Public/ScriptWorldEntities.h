#pragma once

#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace sa {
struct StuckCarServices;
}

// Players, peds, vehicles, objects and ped tasks behind script handles (CPool::GetRef: index
// << 8 | flags), handed out by the system that owns each kind. Every ped is its own instance
// and several players can exist (SA-MP drives the same commands for remote players).
namespace sa::scm {

// Players: CPlayerInfo / CPlayerPed by player index.
class SA_CORE_API ScriptPlayers : public ScriptWorldBase {
public:
    // CPlayerPed::SetupPlayerPed and the teleport of CREATE_PLAYER (a z of -100 or less means
    // the ground under x, y).
    virtual void CreatePlayer(int player, Vec3 position);
    virtual std::int32_t GetPlayerChar(int player);                 // the ped handle
    virtual std::int32_t GetPlayerGroup(int player);
    virtual bool IsPlayerPlaying(int player);                       // m_nPlayerState == PLAYING
    virtual void SetPlayerControl(int player, bool on);             // CPlayerPed::SetPlayerControl...
    virtual bool IsPlayerControlOn(int player);
    virtual bool CanPlayerStartMission(int player);
    virtual void BuildPlayerModel(int player);                      // CClothes::RebuildPlayer
    virtual void StoreClothesState();
    virtual void GivePlayerClothesOutsideShop(int player, std::string_view texture, std::string_view model,
        int bodyPart);
    virtual void AddScore(int player, std::int32_t amount);         // CPlayerInfo::m_nMoney
    virtual void ClearWantedLevel(int player);
    virtual void SetNeverGetsTired(int player, bool on);
    virtual void MakeSafeForCutscene(int player);                   // CPlayerInfo::MakePlayerSafe
    virtual bool IsWearing(int player, int bodyPart, std::string_view model);
    virtual void SetFreeHealthCare(int player, bool on);
    virtual void ShutUp(int player, bool on);
    virtual int GetWantedLevel(int player);                         // FindPlayerWanted()->m_nWantedLevel
    // Story missions after SWEET1 (ScriptCommandsStory.cpp).
    virtual void SetDrunkenness(int player, int level);                 // CPlayerInfo 0x44, 0 stops the effect
    virtual void SetGroupRecruitment(int player, bool on);              // bit 8 of the player data flags
    virtual void MakeRoomInGroupForMissionPeds(int count);              // CPedGroupMembership::RemoveNFollowers
    virtual void SetGroupToFollowAlways(int player, bool on);           // CPlayerPed::ForceGroupToAlwaysFollow
    virtual bool IsTargettingObject(int player, std::int32_t object);   // the player ped target is the object
    // Story pilot runs (ScriptCommandsStorySweet.cpp).
    // CPlayerInfo 0x118..0x12C: best car two-wheels time (ms) and distance (float), best wheelie
    // time and distance, best stoppie time and distance, as raw 32-bit words; GET_WHEELIE_STATS
    // reads them and zeroes all six.
    virtual void TakeBestStunts(int player, std::int32_t stats[6]);
    // CWanted m_bEverybodyBackOff (bit 2 of byte 0x1E); on also calls
    // CWorld::StopAllLawEnforcersInTheirTracks (0x566C10).
    virtual void SetEverybodyIgnorePlayer(int player, bool on);
};

// Peds (characters), each its own instance behind a script handle.
class SA_CORE_API ScriptPeds : public ScriptWorldBase {
public:
    virtual bool IsDead(std::int32_t ped);                          // IS_CHAR_DEAD: no ped or dead
    virtual void SetHeading(std::int32_t ped, float heading);
    // CRunningScript::LocateCharCommand / CharInAreaCheckCommand: mode 0 any means, 1 on foot,
    // 2 in a car, 3..5 the same while stopped; `highlight` draws the area (the sphere/marker
    // flag of the command).
    virtual bool Locate(std::int32_t ped, Vec3 position, Vec3 radius, bool threeD, int mode, bool highlight);
    virtual bool IsInArea2D(std::int32_t ped, float x1, float y1, float x2, float y2, bool highlight);
    virtual bool IsInModel(std::int32_t ped, int model);
    // Vehicle kind: 0 any car, 1 boat, 2 flying vehicle, 3 train.
    virtual bool IsInVehicleKind(std::int32_t ped, int kind);
    virtual bool HasGotWeapon(std::int32_t ped, int weapon);
    virtual int GetAreaVisible(std::int32_t ped);
    // CRunningScript::LocateCharCharCommand (0x487A20): around another ped, modes 0..2.
    virtual bool LocateChar(std::int32_t ped, std::int32_t other, Vec3 radius, bool threeD, int mode, bool highlight);
    // CRunningScript::LocateCharCarCommand / LocateCharObjectCommand: around a car or an
    // object, modes 0..2.
    virtual bool LocateCar(std::int32_t ped, std::int32_t car, Vec3 radius, bool threeD, int mode, bool highlight);
    virtual bool LocateObject(std::int32_t ped, std::int32_t object, Vec3 radius, bool threeD, int mode,
        bool highlight);
    // Creation for scripts: pedType and model as the command passes them; `mission` is the
    // script's mission-cleanup flag (the executable marks the ped and counts it as a mission ped).
    virtual std::int32_t Create(int pedType, int model, Vec3 position, bool mission);
    virtual std::int32_t CreateInsideCar(std::int32_t car, int pedType, int model, bool mission);
    virtual std::int32_t CreateAsPassenger(std::int32_t car, int pedType, int model, int seat, bool mission);
    virtual std::int32_t CreateRandomAsDriver(std::int32_t car, bool mission);
    virtual std::int32_t CreateRandomAsPassenger(std::int32_t car, int seat, bool mission);
    // 0x0376 CREATE_RANDOM_CHAR: a civilian of a random loaded model at the point (bug 205).
    virtual std::int32_t CreateRandom(Vec3 position, bool mission);
    // 0x02D8 IS_CURRENT_CHAR_WEAPON: the type in m_aWeapons[m_nActiveWeaponSlot] and whether the
    // standard-skill CWeaponInfo of a type fires as melee (CWeapon::IsTypeMelee, 0x73B1C0).
    virtual int GetCurrentWeapon(std::int32_t ped);
    virtual bool IsWeaponTypeMelee(int type);
    virtual void Delete(std::int32_t ped);                          // CTheScripts::RemoveThisPed
    virtual void RemoveElegantly(std::int32_t ped);
    virtual void MarkAsNoLongerNeeded(std::int32_t ped);            // CTheScripts::CleanUpThisPed
    virtual Vec3 GetCoordinates(std::int32_t ped);
    virtual void SetCoordinates(std::int32_t ped, Vec3 position);   // CRunningScript::SetCharCoordinates
    virtual Vec3 GetOffsetInWorldCoords(std::int32_t ped, Vec3 offset);
    virtual float GetHealth(std::int32_t ped);                      // CPed::m_fHealth
    virtual void SetHealth(std::int32_t ped, int health);
    virtual void SetMaxHealth(std::int32_t ped, int health);
    // The vehicle the ped is in (CPed::bInVehicle ? m_pVehicle : null) as a handle.
    virtual std::int32_t GetCarCharIsIn(std::int32_t ped);
    virtual bool IsInCar(std::int32_t ped, std::int32_t car);
    virtual bool IsSittingInCar(std::int32_t ped, std::int32_t car);
    virtual bool IsOnAnyBike(std::int32_t ped);
    virtual void WarpFromCarToCoord(std::int32_t ped, Vec3 position);
    virtual void WarpIntoCar(std::int32_t ped, std::int32_t car);
    virtual void WarpIntoCarAsPassenger(std::int32_t ped, std::int32_t car, int seat);
    virtual void FreezePositionAndDontLoadCollision(std::int32_t ped, bool on);
    virtual void GiveWeapon(std::int32_t ped, int weapon, int ammo);
    virtual void SetCurrentWeapon(std::int32_t ped, int weapon);
    virtual void RemoveAllWeapons(std::int32_t ped);
    virtual void RemoveWeapon(std::int32_t ped, int weapon);
    virtual void HideWeaponForScriptedCutscene(std::int32_t ped, bool hide);
    // Per-ped switches and values that the commands write without other effects.
    enum class Setting {
        Accuracy,                // 0x02E2 SET_CHAR_ACCURACY
        StayInSamePlace,         // 0x0350
        CantBeDraggedOut,        // 0x039E
        SuffersCriticalHits,     // 0x0446
        StayInCarWhenJacked,     // 0x0526
        NeverTargetted,          // 0x0568
        DecisionMaker,           // 0x060B
        ShootRate,               // 0x07DD
        AreaVisible,             // 0x0860
        CanBeKnockedOffBike,     // 0x08C6
        GetOutUpsideDownCar,     // 0x09F6
        OnlyDamagedByPlayer,     // 0x02A9
        CanBeShotInVehicle,      // 0x054A
        ListenToPlayerGroupCommands, // 0x07CB (bit 5 of CPed 0x474 cleared when on)
        DropsWeaponsWhenDead,    // 0x087E (bit 9 of CPed 0x474 cleared when on)
        SignalAfterKill,         // 0x09B5 (bit 12 of CPed 0x478)
        WeaponSkill,             // 0x081A (byte 0x72C)
    };
    virtual void Set(std::int32_t ped, Setting setting, std::int32_t value);
    virtual void SetAnimGroup(std::int32_t ped, std::string_view group);
    virtual void SetRelationship(std::int32_t ped, int type, int pedType); // CAcquaintance
    virtual bool IsPlayingAnim(std::int32_t ped, std::string_view anim);
    virtual float GetAnimCurrentTime(std::int32_t ped, std::string_view anim);
    // CIKChainManager::LookAt and AbortLookAt.
    virtual void LookAtChar(std::int32_t ped, std::int32_t other, int milliseconds);
    virtual void LookAtVehicle(std::int32_t ped, std::int32_t car, int milliseconds);
    virtual void LookAtCoord(std::int32_t ped, Vec3 position, int milliseconds);
    virtual void ClearLookAt(std::int32_t ped);
    virtual void ClearTasks(std::int32_t ped);                      // CPedIntelligence::ClearTasks
    virtual void ClearTasksImmediately(std::int32_t ped);           // FlushImmediately
    virtual void DropObject(std::int32_t ped, bool on);
    virtual std::int32_t Say(std::int32_t ped, int phrase);         // CPed::Say
    virtual void StartFacialTalk(std::int32_t ped, int milliseconds);
    virtual void StopFacialTalk(std::int32_t ped);
    virtual void ShutUpForScriptedSpeech(std::int32_t ped, bool on);
    virtual void SetProofs(std::int32_t ped, bool bullet, bool fire, bool explosion, bool collision, bool melee);
    virtual std::int32_t GetAmmoInWeapon(std::int32_t ped, int weapon);
    virtual bool IsOnFoot(std::int32_t ped);
    virtual bool IsSwimming(std::int32_t ped);
    virtual bool IsTalking(std::int32_t ped);
    virtual bool HasBeenDamagedByChar(std::int32_t ped, std::int32_t other);
    virtual bool IsRespondingToEvent(std::int32_t ped, int event);
    virtual void DisableSpeech(std::int32_t ped, bool stopNow);
    virtual void EnableSpeech(std::int32_t ped);
    virtual bool IsInArea3D(std::int32_t ped, Vec3 corner1, Vec3 corner2, bool highlight);
    // Story missions after SWEET1 (ScriptCommandsStory.cpp).
    virtual bool Exists(std::int32_t ped);                              // CPedPool::GetAtRef is not null
    virtual void SetGroupMember(std::int32_t group, std::int32_t ped);  // CTaskComplexBeInGroup + membership
    virtual void RemoveFromGroup(std::int32_t ped);                     // CPedGroupMembership::RemoveMember (not the leader)
    virtual void SetHasUsedEntryExit(std::int32_t ped, float x, float y, float radius); // the nearest entry exit
    virtual bool IsHeadMissing(std::int32_t ped);                       // the head was shot off
    virtual void FreezePosition(std::int32_t ped, bool on);             // CPhysical flag 0x2000
    virtual void SetAmmo(std::int32_t ped, int weapon, int ammo);       // CPed::SetAmmo
};

// Vehicles.
class SA_CORE_API ScriptVehicles : public ScriptWorldBase {
public:
    virtual bool IsDead(std::int32_t car);
    virtual bool Exists(std::int32_t car);
    virtual std::int32_t Create(int model, Vec3 position, bool mission); // CCarCtrl::CreateCarForScript
    virtual void Delete(std::int32_t car);
    virtual void MarkAsNoLongerNeeded(std::int32_t car);            // CTheScripts::CleanUpThisVehicle
    virtual Vec3 GetCoordinates(std::int32_t car);
    virtual void SetCoordinates(std::int32_t car, Vec3 position);   // CCarCtrl::SetCoordsOfScriptCar
    virtual void SetHeading(std::int32_t car, float heading);
    virtual void TurnToFaceCoord(std::int32_t car, float x, float y);
    // CRunningScript::LocateCarCommand (0x487570): a 2D or 3D box; `highlight` draws it.
    virtual bool Locate(std::int32_t car, Vec3 position, Vec3 radius, bool threeD, bool highlight);
    virtual bool IsInWater(std::int32_t car);
    virtual bool IsOnScreen(std::int32_t car);
    virtual bool IsWaitingForWorldCollision(std::int32_t car);
    virtual bool IsOnAllWheels(std::int32_t car);
    // CUpsideDownCarCheck::IsCarUpsideDown(int) (0x463830) for UpdateTimers: nullopt when the
    // handle names no vehicle (CPool::GetAt, the full generation byte compared), otherwise
    // sa::IsCarUpsideDown (CarLineUp.h) of the vehicle's base type, up.z, wheels on the ground
    // and CanPedStepOutCar(false). The default answers "no vehicle".
    virtual std::optional<bool> IsCarUpsideDown(std::int32_t car);
    // The world CTheScripts::StuckCars (CStuckCarCheck, StuckCarCheck.h) asks about: the vehicle
    // pool, the camera, the mission entities, the path nodes and CCarCtrl::SetCoordsOfScriptCar.
    // nullptr (the default) leaves the stuck car commands without a world: nothing is added and
    // Process does not run.
    virtual sa::StuckCarServices* StuckCarWorld();
    // CVehicle::m_nCreatedBy: 1 random, 2 mission, 3 parked, 4 permanent.
    virtual int GetCreatedBy(std::int32_t car);
    virtual void SetCreatedBy(std::int32_t car, int createdBy);
    // STORE_CAR_CHAR_IS_IN releasing the stored car: CCarCtrl::RemoveFromInterestingVehicleList,
    // then, for a car the command took from traffic, SetVehicleCreatedBy(RANDOM) with bit 3 of
    // byte 0x428 cleared (ReturnToRandomTraffic).
    virtual void RemoveFromInterestingVehicleList(std::int32_t car);
    virtual void ReturnToRandomTraffic(std::int32_t car);
    // Per-car switches and values that the commands write without other effects.
    enum class Setting {
        DoorsLocked,             // 0x020A LOCK_CAR_DOORS
        Health,                  // 0x0224
        CanBeDamaged,            // 0x03F5
        StraightLineDistance,    // 0x04E0
        CanBurstTyres,           // 0x053F
        LoadCollision,           // 0x0587
        ForceLights,             // 0x067F
        CanBeVisiblyDamaged,     // 0x0852
        Collision,               // 0x099A
        Strong,                  // 0x03AB
        UpsideDownNotDamaged,    // 0x03ED
        AreaVisible,             // 0x0840
    };
    virtual void Set(std::int32_t car, Setting setting, std::int32_t value);
    virtual void ChangeColour(std::int32_t car, int colour1, int colour2);
    virtual void SetForwardSpeed(std::int32_t car, float speed);
    virtual void CloseAllDoors(std::int32_t car);
    virtual void FixDoor(std::int32_t car, int door);
    virtual void FreezePositionAndDontLoadCollision(std::int32_t car, bool on, bool missionScript);
    virtual void ExplodeInCutscene(std::int32_t car);
    virtual void StartPlayback(std::int32_t car, int recording);    // CVehicleRecording
    virtual void StopPlayback(std::int32_t car);
    virtual bool IsPlaybackGoingOn(std::int32_t car);
    virtual void SetPlaybackSpeed(std::int32_t car, float speed);
    virtual std::int32_t CreateMissionTrain(int type, Vec3 position, bool direction);
    virtual void DeleteMissionTrains();
    virtual void SetTrainSpeed(std::int32_t train, float speed);
    virtual void SetTrainCruiseSpeed(std::int32_t train, float speed);
    virtual int GetMaximumNumberOfPassengers(std::int32_t car);
    // Story missions after SWEET1 (ScriptCommandsStory.cpp).
    virtual float GetHealth(std::int32_t car);                          // CVehicle::m_fHealth
    virtual void SetProofs(std::int32_t car, bool bullet, bool fire, bool explosion, bool collision, bool melee); // CPhysical proofs
    virtual void FreezePosition(std::int32_t car, bool on);             // CPhysical flags 0x200C, speeds cleared
    // Story pilot runs (ScriptCommandsStorySweet.cpp).
    // The CEntity types (m_nType: 1 building, 2 vehicle, 3 ped, 4 object, 5 dummy) of the car's
    // CPhysical m_apCollidedEntities[0..m_nNumEntitiesCollided) that are not null, at most 6;
    // the count, or -1 when the world does not know them (the default).
    virtual int GetCollidedEntityTypes(std::int32_t car, std::uint8_t types[6]);
    // Multiply3x3(m_matrix, offset) + position, the car's GetPosition without a matrix.
    virtual Vec3 GetOffsetInWorldCoords(std::int32_t car, Vec3 offset);
    // OPEN_CAR_DOOR: unless IsDoorMissing(door) or the door's frame is null, OpenDoor(null,
    // node of the door, door, 1.0, true) (vtable +0x6C).
    virtual void OpenDoor(std::int32_t car, int door);
    // CAutomobile::SetPanelDamage (0x6ADF80) and FixPanel (0x6A3670) of the panel's component.
    virtual void PopPanel(std::int32_t car, int panel, bool noFlyingComponents);
    virtual void FixPanel(std::int32_t car, int panel);
    virtual void PopBoot(std::int32_t car);                            // CAutomobile::PopBoot (0x6AF910)
};

// Objects (CObject).
class SA_CORE_API ScriptObjects : public ScriptWorldBase {
public:
    virtual std::int32_t Create(int model, Vec3 position, bool noOffset);
    virtual float GetHeading(std::int32_t object);
    virtual void SetHeading(std::int32_t object, float heading);
    virtual Vec3 GetCoordinates(std::int32_t object);
    virtual void SetCoordinates(std::int32_t object, Vec3 position);
    virtual Vec3 GetOffsetInWorldCoords(std::int32_t object, Vec3 offset);
    virtual void DontRemove(std::int32_t object);
    virtual void Rotate(std::int32_t object, float target, float step, bool stopOnCollision);
    virtual void SetRotation(std::int32_t object, Vec3 rotation);
    virtual void SetDynamic(std::int32_t object, bool on);
    virtual void FreezePosition(std::int32_t object, bool on);
    virtual void SetAreaVisible(std::int32_t object, int area);
    virtual void SetVisible(std::int32_t object, bool visible);     // 0x0750: CEntity::bIsVisible
    virtual void SetCollisionDamageEffect(std::int32_t object, bool on);
    virtual void SetProofs(std::int32_t object, bool bullet, bool fire, bool explosion, bool collision, bool melee);
    virtual void ConnectLods(std::int32_t object, std::int32_t lod);
    virtual void SetVisibilityOfClosestObjectOfType(Vec3 position, float radius, int model, bool visible);
    virtual bool Exists(std::int32_t object);
    virtual void Delete(std::int32_t object);
    virtual void AttachToObject(std::int32_t object, std::int32_t other, Vec3 offset, Vec3 rotation);
    // SLIDE_OBJECT: one step towards the target; true once it is there.
    virtual bool Slide(std::int32_t object, Vec3 target, Vec3 speed, bool collisionCheck);
    // CRunningScript::LocateObjectCommand: a 2D or 3D box; `highlight` draws it.
    virtual bool Locate(std::int32_t object, Vec3 position, Vec3 radius, bool threeD, bool highlight);
    // Story missions after SWEET1 (ScriptCommandsStory.cpp).
    virtual void SetTargettable(std::int32_t object, bool on);          // CObject 0x59F300
    virtual bool HasBeenDamaged(std::int32_t object);                   // CObject 0x46A2F0
    virtual void Break(std::int32_t object, bool effects);              // CObject::ObjectDamage to breaking
};

// Ped tasks the TASK_* commands give.
class SA_CORE_API ScriptTasks : public ScriptWorldBase {
public:
    // Each command builds the task and hands it to CRunningScript::GivePedScriptedTask: a ped
    // handle of -1 adds it to the open sequence instead (CTaskSequences).
    virtual void ToggleDuck(std::int32_t ped, bool duck);
    virtual void StandStill(std::int32_t ped, int milliseconds);
    virtual void EnterCarAsPassenger(std::int32_t ped, std::int32_t car, int milliseconds, int seat);
    virtual void EnterCarAsDriver(std::int32_t ped, std::int32_t car, int milliseconds);
    virtual void LeaveCar(std::int32_t ped, std::int32_t car);
    virtual void LeaveCarImmediately(std::int32_t ped, std::int32_t car);
    virtual void LeaveAnyCar(std::int32_t ped);
    virtual void CarDriveToCoord(std::int32_t ped, std::int32_t car, Vec3 position, float speed, int mode, int model,
        int drivingStyle);
    virtual void CarDriveWander(std::int32_t ped, std::int32_t car, float speed, int drivingStyle);
    virtual void CarMission(std::int32_t ped, std::int32_t car, std::int32_t target, int mission, float speed,
        int drivingStyle);
    virtual void GoStraightToCoord(std::int32_t ped, Vec3 position, int moveState, int milliseconds);
    virtual void GoToCoordAnyMeans(std::int32_t ped, Vec3 position, int moveState, std::int32_t car);
    // The point route of CTaskComplexFollowPointRoute that FLUSH_ROUTE and EXTEND_ROUTE build.
    virtual void FlushRoute();
    virtual void ExtendRoute(Vec3 point);
    virtual void FollowPointRoute(std::int32_t ped, int moveState, int routeMode);
    virtual void KillCharOnFoot(std::int32_t ped, std::int32_t target);
    virtual void KillCharOnFootWhileDucking(std::int32_t ped, std::int32_t target, int flags, int duckTime,
        int chance);
    virtual void TurnCharToFaceChar(std::int32_t ped, std::int32_t other);
    virtual void ShootAtCoord(std::int32_t ped, Vec3 position, int milliseconds);
    virtual void DiveAndGetUp(std::int32_t ped, float directionX, float directionY, int milliseconds);
    virtual void DriveBy(std::int32_t ped, std::int32_t targetPed, std::int32_t targetCar, Vec3 position,
        float radius, int style, bool rightSideOnly, int fireRate);
    // CRunningScript::PlayAnimScriptCommand: TASK_PLAY_ANIM and the non-interruptable form.
    virtual void PlayAnim(std::int32_t ped, std::string_view anim, std::string_view block, float delta, bool loop,
        bool lockX, bool lockY, bool lockFinal, int milliseconds, bool nonInterruptable);
    // CRunningScript::ScriptTaskPickUpObject.
    virtual void PickUpObject(std::int32_t ped, std::int32_t object, Vec3 offset, int bone, int flag,
        std::string_view anim, std::string_view block, int pickUpTime);
    // Task sequences: OPEN_SEQUENCE_TASK peeks the old handle in its output variable.
    virtual std::int32_t OpenSequence(std::int32_t previous, bool mission);
    virtual void CloseSequence(std::int32_t sequence);
    virtual void PerformSequence(std::int32_t ped, std::int32_t sequence);
    virtual void ClearSequence(std::int32_t sequence);
    // CPedScriptedTaskRecordData status of a script task: 7 when the ped does not have it.
    virtual int GetScriptTaskStatus(std::int32_t ped, int command);
    virtual void WanderStandard(std::int32_t ped);
    virtual void ChatWithChar(std::int32_t ped, std::int32_t other, bool leader, int unknown);
    virtual void GotoCharOffset(std::int32_t ped, std::int32_t target, int milliseconds, float radius, float angle);
    virtual void WarpCharIntoCarAsDriver(std::int32_t ped, std::int32_t car);
    virtual void SetSequenceToRepeat(std::int32_t sequence, bool repeat);
    virtual int GetSequenceProgress(std::int32_t ped);
    // Story missions after SWEET1 (ScriptCommandsStory.cpp).
    virtual void LookAbout(std::int32_t ped, int milliseconds);         // CTaskSimpleLookAbout
    virtual void DieNamedAnim(std::int32_t ped, std::string_view anim, std::string_view block, float delta, int animFlags); // CTaskSimpleDie
    virtual void Die(std::int32_t ped);                                 // CTaskSimpleDie, default animation
    virtual void SmartFleeChar(std::int32_t ped, std::int32_t from, float radius, int milliseconds); // CTaskComplexSmartFleeEntity
    virtual void AchieveHeading(std::int32_t ped, float radians);       // CTaskSimpleAchieveHeading
    virtual void LookAtObject(std::int32_t ped, std::int32_t object, int milliseconds); // CIKChainManager look at
    virtual void UseMobilePhone(std::int32_t ped, bool start);          // CTaskComplexUseMobilePhone
    // Story pilot runs (ScriptCommandsStorySweet.cpp).
    virtual void DestroyCar(std::int32_t ped, std::int32_t car);        // CTaskComplexDestroyCar(car, 0, 0, 0)
    // CTaskComplexGoToPointShooting(moveState, point, target, aim (0, 0, 0), radius, slowDown).
    virtual void GoToCoordWhileShooting(std::int32_t ped, Vec3 point, int moveState, float targetRadius,
        float slowDownDistance, std::int32_t target);
    // CTaskSimpleRunAnim(group 0, anim, blend 4.0): anim 0x3B rolling right, 0x39 left.
    virtual void WeaponRoll(std::int32_t ped, int anim);
    // CTaskComplexFleeEntity(from, scream, safe distance, ms, position check 1000 ms, threshold 1.0).
    virtual void FleeChar(std::int32_t ped, std::int32_t from, float safeDistance, int milliseconds);
    // CTaskSimpleCarSetTempAction(car or null for -1, eAutoPilotTempAction, ms).
    virtual void CarTempAction(std::int32_t ped, std::int32_t car, int action, int milliseconds);
};

}
