// Adapted from Almamu/gtasa-pc-matching, src/Game/Task/TaskBasic.h and TaskBasic.cpp,
// b9840f3f9d4783aeb12f178732f70dabe4159495 (GPL-3.0).
// Also consulted gta-reversed, source/game_sa/Tasks/TaskTypes/TaskSimple{None,Pause,OnEscalator}.cpp,
// 7beed6d04dc4a113dcce06e096c1d432882896de. The executable's angle helpers win over
// reversed's Heading() shortcut, notably for a stationary escalator step.
#include "SimpleIdleTasksInternal.h"
#include "PlayerControl.h"
#include <new>

namespace sa::jumptask {

// 0x463570: construct a new task, never copy its parent's reference.
std::unique_ptr<SimpleNone> SimpleNone::Clone() const {
    return std::unique_ptr<SimpleNone>(new (std::nothrow) SimpleNone());
}
std::int32_t SimpleNone::Type() const { return ped_task::SimpleNone; } // 0x4635C0
bool SimpleNone::MakeAbortable(Context&, int, const Event*) { return true; } // 0x4635D0
bool SimpleNone::ProcessPed(Context&) { return true; } // 0x4635E0
// 0x4636E0: empty derived body and CTask's empty base destructor; vtables are ABI only.
SimpleNone::~SimpleNone() = default;

// 0x48E780: keep the complete int32 interval, reset the timer through construction.
std::unique_ptr<Pause> Pause::Clone() const {
    return std::unique_ptr<Pause>(new (std::nothrow) Pause(time));
}

OnEscalator::OnEscalator() : standStill(0, true, false, 8.0f) {} // 0x4B8670
// 0x4B86C0 is Clone, not a copy of the running task's standstill/timer.
std::unique_ptr<OnEscalator> OnEscalator::Clone() const {
    return std::unique_ptr<OnEscalator>(new (std::nothrow) OnEscalator());
}
std::int32_t OnEscalator::Type() const { return 0x51C; } // 0x4B8720

bool OnEscalator::ProcessPed(Context& context, const EscalatorContact& contact) { // 0x62F520
    standStill.ProcessPed(context);
    // MOVSX of the entity model is compared with MOVZX of the two model globals.
    const std::int32_t model = contact.model;
    if (!contact.present || (model != contact.stepModel && model != contact.stepModel8)) {
        return true;
    }
    const float heading = LimitRadianAngle(GetRadianAngleBetweenPoints(contact.speedX, contact.speedY, 0.0f, 0.0f));
    context.ped.aimingRotation = heading;
    context.player.aimingRotation = heading; // the core's second copy of the same CPed field.
    return false;
}

}
