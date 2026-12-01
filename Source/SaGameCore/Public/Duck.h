#pragma once
#include "UseGun.h"

namespace sa {
class DuckTask;
struct DuckInputs {
    const AnimManager* anims{};
    const WeaponInfoTable* weapons{};
    float timeStep{1.f};
    std::uint32_t timeMs{};
    DuckTask* primaryDuck{};
    DuckTask* secondaryDuck{};
};
struct DuckAbortEvent {
    std::int32_t type{}, taskId{};
    bool affectsPed{};
};
class SA_CORE_API DuckHost {
public:
    virtual ~DuckHost() = default;
    virtual void ClearGunAnimation() = 0;
    virtual std::uint32_t Random() = 0;
};
// CTaskSimpleDuck, 0x28 bytes, 1.0 US. See docs/notes/duck.ru.md.
class SA_CORE_API DuckTask {
public:
    DuckTask(std::uint8_t controlType, std::uint16_t length, std::int16_t whizzing, std::uint32_t now);
    ~DuckTask();
    DuckTask(const DuckTask&) = delete;
    DuckTask& operator=(const DuckTask&) = delete;
    bool ProcessPed(UseGunPed& ped, const DuckInputs& in, DuckHost& host);
    bool MakeAbortable(UseGunPed& ped, const DuckInputs& in, DuckHost& host, std::int32_t priority,
                       const DuckAbortEvent* event = nullptr);
    void ControlDuckMove(float x, float y, float timeStep);
    void ForceStopMove();
    void SetMoveAnim(UseGunPed& ped, const DuckInputs& in);
    void SetDuckTimer(std::uint16_t duration, std::uint32_t now);
    bool SetControlType(std::uint8_t type, std::uint32_t now);
    void StartCountDown(std::uint8_t frames, bool keepSmaller);
    void RestartTask(UseGunPed& ped, std::uint32_t now, DuckHost& host);
    void AbortBecauseOfOtherDuck();
    bool IsTaskInUseByOtherTasks() const;
    bool StopFireGun() const;
    void DeleteDuckAnim(AnimBlendAssociation& anim);
    static bool CanPedDuck(const UseGunPed& ped, const WeaponInfo& info);

    std::uint32_t startTime{};                                        // +08
    std::uint16_t length{};                                           // +0C
    std::int16_t shotWhizzing{-1};                                    // +0E
    AnimBlendAssociation* duckAnim{};                                 // +10
    AnimBlendAssociation* moveAnim{};                                 // +14
    bool finished{}, aborting{}, needDuckFlag{true}, inControl{true}; // +18..1B
    float moveX{}, moveY{};                                           // +1C,+20
    std::uint8_t controlType{};                                       // +24
    std::uint8_t countDown{255};                                      // +25
};
SA_CORE_API void SetSecondaryDuck(UseGunPed& ped, std::unique_ptr<DuckTask>& task, const DuckInputs& in, DuckHost& host,
                                  std::uint16_t length = 0);
SA_CORE_API void ClearSecondaryDuck(UseGunPed& ped, std::unique_ptr<DuckTask>& task, const DuckInputs& in,
                                    DuckHost& host);
// PlayerControlDucked (0x687F30), the single-player branch. The caller runs this
// before ProcessPlayerWeapon, then the attack and duck secondary tasks in slot order.
SA_CORE_API void PlayerControlDucked(UseGunPed& ped, std::unique_ptr<DuckTask>& task, UseGunTask* gun,
                                     const PadInput& pad, const PlayerControlInputs& control, const DuckInputs& in,
                                     DuckHost& host);
} // namespace sa
