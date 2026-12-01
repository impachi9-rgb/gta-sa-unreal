// Headless behaviour of the script peds' task records and sequences (ScriptPedTasks.h).
#include "ScriptPedTasks.h"

#include <cstdio>

namespace {
int failures = 0;
void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}
}

int main() {
    using namespace sa;
    // 0x4907CE: -2 untimed, -1 20000 ms, else the time.
    Check(GoStraightToCoordTask({}, 4, -2).milliseconds == -1, "go straight -2 untimed");
    Check(GoStraightToCoordTask({}, 4, -1).milliseconds == 20000, "go straight -1 20 s");
    Check(GoStraightToCoordTask({}, 6, 3000).milliseconds == 3000, "go straight timed");
    Check(GoStraightToCoordTask({}, 4, -2).radius == 0.5f, "go straight radius");

    ScriptPedTaskState ped;
    Check(ped.Status(0x05BA, 0) == 7 && !ped.Current(), "no record: 7");
    ScriptPedTask stand;
    stand.command = 0x05BA;
    stand.milliseconds = 1000;
    ped.Give(stand, 100);
    Check(ped.Status(0x05BA, 100) == 0, "given this step");
    Check(ped.Status(0x05BA, 133) == 1, "running");
    Check(ped.Status(0x05D3, 133) == 7, "another command: 7");
    Check(!ped.TimedOut(1099) && ped.TimedOut(1100), "timed out at its time");
    ped.Finish(1100);
    Check(ped.Status(0x05BA, 1133) == 7 && !ped.Current(), "finished: 7");

    ScriptTaskSequences sequences;
    const std::int32_t slot = sequences.Open();
    Check(slot == 0 && sequences.IsOpen(), "first slot");
    for (int i = 0; i < 9; ++i) {
        ScriptPedTask task = stand;
        task.milliseconds = i;
        Check(sequences.Add(task) == (i < 8), "eight tasks a sequence");
    }
    sequences.Close(slot);
    Check(!sequences.IsOpen() && !sequences.Add(stand), "closed");
    Check(sequences.Open() == 1, "next slot");
    sequences.Close(1);
    ped.GiveSequence(*sequences.Find(slot), 0);
    Check(ped.Status(0x0618, 33) == 1 && ped.SequenceProgress() == 0, "sequence runs");
    for (int i = 0; i < 7; ++i) {
        ped.Finish(100);
    }
    Check(ped.SequenceProgress() == 7, "progress");
    ped.Finish(200);
    Check(ped.Status(0x0618, 233) == 7 && ped.SequenceProgress() == -1, "sequence over");
    sequences.SetRepeat(slot, true);
    ped.GiveSequence(*sequences.Find(slot), 0);
    for (int i = 0; i < 8; ++i) {
        ped.Finish(100);
    }
    Check(ped.SequenceProgress() == 0 && ped.Status(0x0618, 133) == 1, "repeating sequence starts again");
    ped.Clear();
    Check(ped.Status(0x0618, 133) == 7, "cleared");
    sequences.Clear(slot);
    Check(!sequences.Find(slot) && sequences.Open() == 0, "cleared slot reused");

    Check(ScriptGoToPointReached({0, 0, 5}, {0.3f, 0.4f, 0}, 0.5f), "2D radius reached");
    Check(!ScriptGoToPointReached({0, 0, 0}, {0.31f, 0.4f, 0}, 0.5f), "2D radius not reached");
    std::printf("script ped tasks: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
