// CHeli::UpdateHelis (PoliceHelis.h): headless behaviour checks.
#include "PoliceHelis.h"

#include <iostream>

using namespace sa;

int main()
{
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "police_helis_behavior: " << what << '\n';
            ++failures;
        }
    };
    PoliceHelis helis;
    std::array<PoliceHeliSlot, 2> slots{};
    PoliceHeliInputs in;
    in.timeInMs = 1000;
    in.helisRequired = 1;
    in.policeMaverickLoaded = true;
    int made = 0;
    in.generateHeli = [&](bool news) {
        ++made;
        PoliceHeliSlot s;
        s.exists = true;
        s.modelIndex = news ? 488 : 497;
        s.mission = 23;  // MISSION_HELI_ATTACK_PLAYER
        return s;
    };
    PoliceHeliActions a = helis.Update(slots, in);
    expect(a.generated && !a.generatedNews && slots[0].exists && helis.nextGenerationTime == 16000, "three stars: one heli");
    in.timeInMs = 2000;
    a = helis.Update(slots, in);
    expect(!a.generated && slots[0].mission == 23, "15 s between helis, the one required stays");
    in.helisRequired = 2;
    in.newsHeliFlag = true;
    in.newsChopperLoaded = true;
    in.timeInMs = 16001;
    a = helis.Update(slots, in);
    expect(a.generated && a.generatedNews && slots[1].modelIndex == 488, "the news flag: a news chopper beside the police one");
    in.helisRequired = 0;
    in.timeInMs = 17000;
    helis.Update(slots, in);
    expect(slots[0].mission == 42 && slots[0].field9A8 == 100.0f && slots[1].mission == 42, "no stars: both fly away");
    slots[0].position = {0, 0, 0};
    in.playerCoors = {171, 0, 0};
    a = helis.Update(slots, in);
    expect(a.remove[0] && a.drop[0], "beyond 170 m a leaving heli is removed");
    slots[1].wrecked = true;
    a = helis.Update(slots, in);
    expect(a.drop[1] && !a.remove[1], "a wreck is dropped, not removed");
    in.helisRequired = 2;
    in.currentArea = 1;
    in.timeInMs = 40000;
    std::array<PoliceHeliSlot, 2> empty{};
    made = 0;
    helis.Update(empty, in);
    expect(made == 0, "no helis in an interior");
    in.currentArea = 0;
    in.newWeather = 19;
    in.timeInMs = 60000;
    helis.Update(empty, in);
    expect(made == 0, "no helis in a sandstorm");
    std::cout << "police_helis_behavior: " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
