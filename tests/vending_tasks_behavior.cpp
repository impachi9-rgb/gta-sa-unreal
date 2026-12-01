// The vending machines' tasks (bug 305, docs/notes/vending-arcade.ru.md): the clip flags of
// TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM and TASK_PICK_UP_OBJECT, the slide speed, and the
// sequence record whose GET_SCRIPT_TASK_STATUS turns 7 when the last task ends, which is when
// vending_machine.scm gives the 30 health.
#include "AnimBlendClump.h"
#include "ScriptNamedAnim.h"
#include "ScriptPedTasks.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

int failures = 0;
void Check(bool condition, const std::string& what) {
    if (!condition) {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

}

int main() {
    // vending_machine.scm 0x02D5: VEND_USE with delta 4, no loop or locks, lockFinal 1, time 0.
    sa::ScriptAnimParams use;
    use.lockFinal = true;
    Check(sa::SlideToCoordAnimFlags(use) == 0x10, "VEND_USE: partial, holds its last frame");
    sa::ScriptAnimParams timed;
    timed.time = 100;
    timed.lockX = true;
    timed.lockY = true;
    Check(sa::SlideToCoordAnimFlags(timed) == (0x10 | 0x2 | 0x40 | 0x80 | 0x8),
          "a time loops the slide clip even with no loop flag; locks and auto-remove");
    Check(sa::PickUpEntityAnimFlags(0) == 0x41C && sa::PickUpEntityAnimFlags(5) == 0x414,
          "TASK_PICK_UP_OBJECT: 0x18 without a time, 0x10 with one, | 0x414");
    Check(sa::SlideToCoordSpeed(0.4f) == 0.4f && sa::SlideToCoordSpeed(0.0f) == 0.0f &&
              sa::SlideToCoordSpeed(-1.0f) == std::bit_cast<float>(0x3DCCCCCDu) && std::isnan(sa::SlideToCoordSpeed(std::nanf(""))),
          "the slide speed: a negative one is 0.1");

    // The drink: slide, then two pick-ups in one sequence.
    sa::ScriptTaskSequences sequences;
    const std::int32_t slot = sequences.Open();
    sa::ScriptPedTask slide;
    slide.command = 0x0804;
    slide.kind = sa::ScriptTaskKind::SlideToCoordAndPlayAnim;
    sa::ScriptPedTask pick;
    pick.command = 0x070A;
    pick.kind = sa::ScriptTaskKind::PickUpObject;
    Check(sequences.Add(slide) && sequences.Add(pick) && sequences.Add(pick), "three tasks in the sequence");
    sequences.Close(slot);
    sa::ScriptPedTaskState player;
    player.GiveSequence(*sequences.Find(slot), 1000);
    Check(player.Status(0x0618, 1000) != 7 && player.Current()->kind == sa::ScriptTaskKind::SlideToCoordAndPlayAnim,
          "PERFORM_SEQUENCE_TASK runs the slide first");
    player.Finish(2000);
    Check(player.Current()->kind == sa::ScriptTaskKind::PickUpObject && player.Status(0x0618, 2000) != 7, "then the pick-ups");
    player.Finish(3000);
    player.Finish(4000);
    Check(player.Current() == nullptr && player.Status(0x0618, 4000) == 7, "the sequence is over: status 7, the health is given");

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("vending_tasks_behavior: all checks passed\n");
    return 0;
}
