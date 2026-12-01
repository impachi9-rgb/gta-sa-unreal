// The busted path of CGameLogic::Update (0x442AD0 case 2, 0x4430C3) and CPlayerInfo::ArrestPlayer
// (0x56E5D0) in sa::GameLogic: headless behaviour checks, no executable.
#include "GameLogic.h"

#include <iostream>

namespace {
int failures = 0;
void Expect(bool ok, const char* what)
{
    if (!ok) {
        std::cerr << "busted_behavior: " << what << '\n';
        ++failures;
    }
}
}  // namespace

int main()
{
    sa::GameLogic logic;
    sa::Restart restart;
    restart.Initialise();
    sa::GameLogicInputs in;
    in.timeInMilliseconds = 10000;
    in.previousTimeInMilliseconds = 9967;
    in.pedState = 0x3F;
    in.wantedLevel = 4;
    in.randomRoll = 0;
    sa::GameLogicActions a = logic.Update(in, restart);
    Expect(a.arrestPlayer && logic.playerState == 2 && logic.state == sa::GameLogicState::Busted, "arrest starts");
    Expect(logic.bustedAudioStatus == 1 && logic.lastBustMessageNumber == 1, "a busted line on roll 0");
    a = logic.Update(in, restart);
    Expect(!a.arrestPlayer, "ArrestPlayer runs once");
    // Fade to black on the first step after 3 s, then wait for the fade.
    in.previousTimeInMilliseconds = 13000;
    in.timeInMilliseconds = 13033;
    a = logic.Update(in, restart);
    Expect(a.fadeToBlack && !a.resurrectAtPolice, "fade after 3 s");
    in.previousTimeInMilliseconds = 13900;
    in.timeInMilliseconds = 13933;
    in.cameraFading = false;
    a = logic.Update(in, restart);
    Expect(!a.resurrectAtPolice, "nothing before 4 s");
    in.previousTimeInMilliseconds = 13967;
    in.timeInMilliseconds = 14000;
    in.cameraFading = true;
    a = logic.Update(in, restart);
    Expect(!a.resurrectAtPolice, "waits for the fade");
    in.cameraFading = false;
    in.timeInMilliseconds = 14033;
    a = logic.Update(in, restart);
    Expect(a.resurrectAtPolice && a.arrestFine == 600 && a.arrestClearWeapons && a.fadeBack, "four stars: $600 at the police");
    Expect(logic.playerState == 0 && logic.state == sa::GameLogicState::Playing, "playing again");
    // A get-out-of-jail-free arrest keeps the money and the weapons once; no line on a mission.
    in.timeInMilliseconds = 20000;
    in.previousTimeInMilliseconds = 19967;
    in.wantedLevel = 1;
    in.onMission = true;
    logic.getOutOfJailFree = true;
    logic.Update(in, restart);
    Expect(logic.bustedAudioStatus == 0, "no busted line on a mission");
    in.onMission = false;
    in.randomRoll = 3;
    in.timeInMilliseconds = 24100;
    in.previousTimeInMilliseconds = 24067;
    a = logic.Update(in, restart);
    Expect(logic.bustedAudioStatus == 2, "roll 1..3: no line");
    Expect(a.resurrectAtPolice && a.arrestFine == 0 && !a.arrestClearWeapons && !logic.getOutOfJailFree, "free bribe used");
    // Fines by level.
    const int fines[] = {100, 100, 200, 400, 600, 900, 1500};
    for (int level = 0; level <= 6; ++level) {
        sa::GameLogic l;
        sa::GameLogicInputs i;
        i.pedState = 0x3F;
        i.wantedLevel = level;
        i.timeInMilliseconds = 1000;
        l.Update(i, restart);
        i.pedState = 1;
        i.timeInMilliseconds = 5001;
        i.previousTimeInMilliseconds = 4968;
        const sa::GameLogicActions r = l.Update(i, restart);
        Expect(r.arrestFine == fines[level], "fine by wanted level");
    }
    // Skipping the fade back once.
    restart.fadeInAfterNextArrest = false;
    sa::GameLogic l;
    sa::GameLogicInputs i;
    i.pedState = 0x3F;
    i.timeInMilliseconds = 1000;
    l.Update(i, restart);
    i.timeInMilliseconds = 5001;
    i.previousTimeInMilliseconds = 4968;
    const sa::GameLogicActions r = l.Update(i, restart);
    Expect(r.resurrectAtPolice && !r.fadeBack && restart.fadeInAfterNextArrest, "fade back skipped once");
    std::cout << "busted_behavior: " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
