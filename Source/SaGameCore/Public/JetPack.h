#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

// CTaskSimpleJetPack (TASK_SIMPLE_JETPACK, 0x517 from GetTaskType 0x67B5B0) of gta_sa.exe 1.0 US: the flight
// of a ped wearing the jetpack. Read from the executable (docs/notes/jetpack.ru.md); the
// gta-reversed source is the map of names and differs from the executable in places the note
// lists. The task's state is the 0x70-byte object without its pointers (the clump, the
// association, the two FX systems and the target entity belong to the host).
namespace sa {

// The CPad queries ProcessControlInput reads, taken by the host from CPad 0 (PadInput) or
// produced by a test.
struct SA_CORE_API JetPackPad {
    std::int16_t walkUpDown{};     // GetPedWalkUpDown (0x53FD30)
    std::int16_t walkLeftRight{};  // GetPedWalkLeftRight (0x53FC90)
    std::int16_t brake{};          // GetBrake (0x540080)
    std::int16_t accelerate{};     // GetAccelerate (0x5403F0)
    bool exitVehicle{};            // GetExitVehicle (0x5400D0)
    bool target{};                 // GetTarget (0x540670)
    bool lookBehind{};             // GetLookBehindForCar (0x53FE70)
    bool lookLeft{};               // GetLookLeft (0x53FDD0)
    bool lookRight{};              // GetLookRight (0x53FE10)
};

// The ped fields the task reads and writes. A host copies them from its ped before the step
// and back after it.
struct SA_CORE_API JetPackPed {
    Matrix matrix{};               // CPlaceable::m_matrix (the ped always has one)
    Vector3 moveSpeed{};           // CPhysical::m_vecMoveSpeed (+0x44)
    float mass{70.f};              // CPhysical::m_fMass (+0x8C)
    std::uint8_t physicalFlags{};  // low byte of CPhysical +0x40: 0x20/0x40 block ApplyMoveForce, 0x80 drops z
    bool isStanding{};             // CPed::bIsStanding (+0x46C bit 0)
    bool wasStanding{};            // CPed::bWasStanding (+0x46C bit 1)
    bool checkColAboveHead{};      // CPed::bCheckColAboveHead (+0x478 bit 8)
    std::int32_t moveState{1};     // CPed::m_nMoveState (+0x534)
    float health{100.f};           // CPed::m_fHealth (+0x540)
    float currentRotation{};       // CPed::m_fCurrentRotation (+0x558)
    float aimingRotation{};        // CPed::m_fAimingRotation (+0x55C)
    bool isPlayer{true};           // CPed::IsPlayer (ped type 0 or 1)
    bool hasPlayerData{true};      // CPed::m_pPlayerData (+0x480) != nullptr
    float moveBlendRatio{};        // CPlayerPedData::m_fMoveBlendRatio (+0x14)
    bool hasTargetedObject{};      // CPlayerPed::m_pTargetedObject (+0x71C)
    Vector3 targetedObjectPosition{}; // its GetPosition()
};

// The world the step reads: the timer, the camera and the pad.
struct SA_CORE_API JetPackFrame {
    float timeStep{1.f};              // CTimer::ms_fTimeStep (0xB7CB5C)
    std::uint32_t timeInMilliseconds{}; // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    bool useMouse3rdPerson{};         // CCamera::m_bUseMouse3rdPerson (0xB6EC2E)
    Vector3 cameraFront{0, 1, 0};     // TheCamera.Cams[ActiveCam].Front (0xB6F32C + 0x238 * cam)
    std::int32_t lookDirection{3};    // CCamera::GetLookDirection (0x50AE90): 3 forward
    float cameraOrientation{};        // TheCamera.m_fOrientation (0xB6F178)
    float groundHeightBbTop{};        // TheCamera.CalculateGroundHeight(ENTITY_BB_TOP) (0x514B80)
    // The active weapon fires instant-hit and aims with the arm, and the primary default task
    // is CTaskSimplePlayerOnFoot: ProcessControlInput lets it process the weapon (0x67E7E5).
    bool armWeaponWithPlayerOnFoot{};
    JetPackPad pad{};
    // rand() (0x821B1E); the dying ped's two draws. Without it rand returns 0.
    std::function<std::int32_t()> rand;
};

// What a step asks of the systems outside the task, in the order the executable does it.
struct SA_CORE_API JetPackRequests {
    bool removeWeapon{};          // CPed::RemoveWeaponWhenEnteringVehicle(1) (0x5E6370)
    bool replaceWeapon{};         // CPed::ReplaceWeaponWhenExitingVehicle (0x5E6490)
    bool processPlayerWeapon{};   // CTaskSimplePlayerOnFoot::ProcessPlayerWeapon (0x6859A0)
    bool createPickup{};          // DropJetPack: CPickups::GenerateNewOne(near, MODEL_JETPACK, 5, ...)
    Vector3 pickupNear{};         // ...at CPickups::CreatePickupCoorsCloseToCoors(this position)
    bool killFx{};                // StopJetPackEffect: both FX systems killed
    bool audioTurnOn{};           // CAEPedAudioEntity::TurnOnJetPack (0x4E28A0)
    bool audioUpdate{};           // CAEPedAudioEntity::UpdateJetPack (0x4E0EE0)
    float audioThrustFwd{};       // ...its arguments: (float)m_nThrustFwd
    float audioThrustAngle{};     // ...and m_fThrustAngle
    bool audioTurnOff{};          // CAEPedAudioEntity::TurnOffJetPack (0x4E2A70)
    bool animsNeeded{};           // ProcessAnims ran: the host blended IDLE / set the move anim
};

// The jetball frame rotations RenderJetPack sets (degrees, about the x then the y axis).
struct SA_CORE_API JetBallRotation {
    float x{}, y{};
};

// CTaskSimpleJetPack without its pointers.
struct SA_CORE_API JetPackTask {
    bool isFinished{};            // +0x08
    bool addedIdleAnim{};         // +0x09
    bool animsReferenced{};       // +0x0A
    bool attackButtonPressed{};   // +0x0B
    bool switchedWeapons{};       // +0x0C
    bool thrustStop{};            // +0x0D
    std::int8_t thrustFwd{};      // +0x0E: -1 down, 0 nothing, 1 forward
    float thrustStrafe{};         // +0x10
    float thrustAngle{};          // +0x14
    float legSwingFwd{};          // +0x18
    float legSwingSide{};         // +0x1C
    float legTwist{};             // +0x20
    float legSwingFwdSpeed{};     // +0x24
    float legSwingSideSpeed{};    // +0x28
    float legTwistSpeed{};        // +0x2C
    Vector3 prevVelocity{};       // +0x30
    float prevHeading{};          // +0x3C
    Vector3 targetPos{};          // +0x48 (scripted flights; never read by the task's own code)
    float cruiseHeight{10.f};     // +0x54
    std::int32_t hoverTime{};     // +0x58
    std::uint32_t startHover{};   // +0x5C
    float fxKeyTime{};            // +0x6C
    bool hasClump{};              // +0x40 m_pJetPackClump != nullptr
    bool hasFx[2]{};              // +0x64, +0x68

    // Constructor (0x67B4E0): CJetPackCheat and the pickup pass (nullptr, 10.0, 0, nullptr).
    static JetPackTask Make(float cruiseHeight = 10.f, std::int32_t hoverTime = 0);

    // ProcessPed (0x6801F0): true when the task has ended. modelLoaded is
    // CStreaming::ms_aInfoForModel[MODEL_JETPACK].m_nLoadState == LOADSTATE_LOADED; the first step
    // with it creates the clump (ProcessAnims 0x67B5C0).
    bool ProcessPed(JetPackPed& ped, const JetPackFrame& frame, bool modelLoaded, JetPackRequests& out);
    // ProcessControlInput (0x67E7B0).
    void ProcessControlInput(JetPackPed& ped, const JetPackFrame& frame, JetPackRequests& out);
    // ProcessThrust (0x67EF20).
    void ProcessThrust(JetPackPed& ped, const JetPackFrame& frame, JetPackRequests& out);
    // MakeAbortable (0x67E6E0) with no event (DropJetPack's URGENT abort and the host's).
    bool MakeAbortable(const JetPackPed& ped, JetPackRequests& out);
    // DropJetPack (0x67B660).
    void DropJetPack(const JetPackPed& ped, JetPackRequests& out);
    // RenderJetPack's heading and jetball part (0x67F6A0): the two rotations, then
    // m_fPrevHeading = currentRotation. With no clump or a finished task it only kills the FX and
    // updates the heading (returns false).
    bool RenderJetBalls(const JetPackPed& ped, std::uint32_t timeInMilliseconds, JetBallRotation balls[2],
                        JetPackRequests& out);
    // DoJetPackEffect's key time (0x67B7F0): createdFx says a missing FX system was created now
    // (it resets the key time to 0 first).
    float UpdateFxKeyTime(bool createdFx);
    // ApplyRollAndPitch (0x67B720): the angles (degrees) both thigh key frames turn by, about z
    // then y; false when the ped is or was standing (nothing turns).
    bool RollAndPitch(const JetPackPed& ped, float& aboutZ, float& aboutY) const;
};

// CPhysical::ApplyMoveForce (0x5429F0) on the jetpack ped.
SA_CORE_API void JetPackApplyMoveForce(JetPackPed& ped, Vector3 force);

// The jetpack part of CAEPedAudioEntity (+0x84 .. +0xA4): three looping sounds the task turns
// on, retunes every step and turns off.
struct SA_CORE_API JetPackAudio {
    bool playing{};              // +0x98
    bool sounds[3]{};            // +0x9C (bank slot 19, sound 26), +0xA0 (slot 5, sound 10), +0xA4 (slot 0, sound 0)
    float volume1{}, volume2{};  // +0x84, +0x88
    float volume3{}, speedMult{}; // +0x8C, +0x90
    // What UpdateJetPack writes into the sounds: volume and speed of each.
    float soundVolume[3]{}, soundSpeed[3]{};

    // TurnOnJetPack (0x4E28A0): needs a ped and nothing playing. Every request is granted here;
    // the host clears sounds[i] if its sound manager refused one.
    void TurnOn(bool hasPed);
    // TurnOffJetPack (0x4E2A70) and StopJetPackSound (0x4E1120).
    void TurnOff();
    // UpdateJetPack (0x4E0EE0). The volumes add the global at 0xB61384, which nothing writes (0).
    void Update(float thrustFwd, float thrustAngle);
};

}
