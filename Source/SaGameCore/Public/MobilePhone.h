#pragma once

#include "SaCoreExport.h"

#include <cstdint>

// CTaskComplexUseMobilePhone (0x6348A0..0x634EE0) of gta_sa.exe 1.0 US, the task script command
// 0x0729 TASK_USE_MOBILE_PHONE gives (0x46DA35, duration -1) and stops (CTaskComplexUseMobilePhone::Stop):
// PHONE_in, the cellphone model in the right hand at 0.85 s of it, PHONE_talk until the task is
// stopped, PHONE_out, the model gone at 1.566 s of it. The player walks meanwhile
// (PlayerControlZelda with jumping and ducking avoided, sprint disabled). docs/notes/mobile-phone.ru.md.
namespace sa {

class AnimBlendAssociation;
class AnimBlendClump;
class AnimManager;
class WeaponInfoTable;
struct PedWeapons;

namespace mobile_phone {
inline constexpr std::int32_t kTaskType = 0x640;  // TASK_COMPLEX_USE_MOBILE_PHONE
inline constexpr std::int32_t kChat = 0x641;      // CTaskSimpleRunAnim "PhoneChat"
inline constexpr std::int32_t kIn = 0x642;        // "PhoneIn"
inline constexpr std::int32_t kOut = 0x643;       // "PhoneOut"
inline constexpr std::int32_t kPause = 0xCA;      // CTaskSimplePause(1000)
inline constexpr std::int32_t kAnimIn = 0x91, kAnimOut = 0x92, kAnimTalk = 0x93; // ANIM_GROUP_DEFAULT
inline constexpr std::int32_t kCellphoneModel = 0x14A; // MODEL_CELLPHONE (330)
} // namespace mobile_phone

// The CPlayerPedData fields the task writes (none for a ped without player data).
struct MobilePhonePlayerData {
    bool sprintDisabled{};        // +0x84 m_bPlayerSprintDisabled
    bool dontAllowWeaponChange{}; // +0x85 m_bDontAllowWeaponChange
    float timeCanRun{};           // +0x18 m_fTimeCanRun
};

struct MobilePhonePed {
    AnimBlendClump& clump;
    PedWeapons& weapons;
    const WeaponInfoTable& weaponTable;
    const AnimManager& anims;
    std::int32_t animGroup{};     // CPed::m_nAnimGroup (+0x4D4): the idle a full-body clip blends to
    bool isPlayer{};
    MobilePhonePlayerData* player{};
    // CPed +0x474 bit 0x400000 and +0x478 bit 2, set while the task runs.
    bool flagsSet{};
};

// What the caller does for the step, in the exe's order.
struct MobilePhoneStep {
    bool clearWeaponTarget{};      // CPlayerPed::ClearWeaponTarget (CreateFirstSubTask, a player)
    bool clearPlayerWeaponMode{};  // CCamera::ClearPlayerWeaponMode (a player)
    bool standStill{};             // a CTaskSimpleStandStill(0, false, false, 8.0) processed once
    // ControlSubTask: CTaskSimplePlayerOnFoot::PlayerControlZelda(ped, true) of the default task,
    // with m_bPlayerSprintDisabled set around it (a player).
    bool playerControl{};
    bool phoneModelAdded{};        // CPed::AddWeaponModel(330) this step
    bool phoneModelRemoved{};      // RemovePhoneModel this step
};

class SA_CORE_API MobilePhoneTask {
public:
    explicit MobilePhoneTask(std::int32_t durationMs = -1); // 0x6348A0
    ~MobilePhoneTask();
    MobilePhoneTask(const MobilePhoneTask&) = delete;
    MobilePhoneTask& operator=(const MobilePhoneTask&) = delete;

    // One CTaskManager step of the task as the ped's active primary task: the first sub task on
    // the first step, then ControlSubTask, the sub task's ProcessPed and, when it finishes,
    // CreateNextSubTask. True when the task is over.
    bool Step(MobilePhonePed& ped, std::uint32_t now, float timeStep, MobilePhoneStep& out);
    // 0x634A40: m_bQuit, then MakeAbortable(ped, LEISURE, nullptr).
    void Stop(MobilePhonePed& ped, std::uint32_t now);
    // 0x634930. eventType -1: no event.
    bool MakeAbortable(MobilePhonePed& ped, int priority, std::int32_t eventType, std::uint32_t now);

    std::int32_t SubTaskType() const;
    bool quit() const { return quit_; }

private:
    struct Sub;
    Sub* CreateFirstSubTask(MobilePhonePed& ped, MobilePhoneStep& out); // 0x634C10
    Sub* CreateNextSubTask(MobilePhonePed& ped, MobilePhoneStep& out);  // 0x634A60
    Sub* ControlSubTask(MobilePhonePed& ped, std::uint32_t now, MobilePhoneStep& out); // 0x634D60
    void RemovePhoneModel(MobilePhonePed& ped);                         // 0x6348F0
    void SetSub(Sub* next, MobilePhonePed& ped);
    static void ClearFlags(MobilePhonePed& ped);

    Sub* sub_{};
    bool started_{};
    std::int32_t duration_{};          // +0x0C
    std::uint32_t timerStart_{};       // +0x10 CTaskTimer
    std::int32_t timerInterval_{};     // +0x14
    bool timerStarted_{};              // +0x18
    bool restart_{};                   // +0x1C
    bool quit_{};                      // +0x1D
};

} // namespace sa
