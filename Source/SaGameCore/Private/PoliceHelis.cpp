// CHeli::UpdateHelis of gta_sa.exe 1.0 US (0x6C79A0), read from the executable; gta-reversed
// (Heli.cpp) is a name map only.
#include "PoliceHelis.h"

#include <cmath>

namespace sa {

PoliceHeliActions PoliceHelis::Update(std::array<PoliceHeliSlot, 2>& slots, const PoliceHeliInputs& in)
{
    PoliceHeliActions a;
    int count = 0;
    bool policeHeliUp = false;
    for (const PoliceHeliSlot& s : slots) {
        if (!s.exists)
            continue;
        ++count;
        if (s.modelIndex == 497 && !s.wrecked && !s.flag42bBit6)
            policeHeliUp = true;
    }
    std::int32_t required = in.helisRequired;
    if (in.playerNoRain || in.currentArea != 0)
        required = 0;
    if (!in.policeHelisSwitchedOn)
        required = 0;
    if (in.oldWeather == 19 || in.newWeather == 19)
        required = 0;
    for (const PoliceHeliSlot& s : slots)
        if (s.exists && s.modelIndex == 488)
            policeHeliUp = false;  // a news chopper is up already
    // 0x6C7A80: with the news flag a second helicopter beside a police one is a news chopper.
    bool news = in.newsHeliFlag && policeHeliUp;
    const bool loaded = news ? in.newsChopperLoaded : in.policeMaverickLoaded;
    if (loaded && in.timeInMs > nextGenerationTime) {
        nextGenerationTime = in.timeInMs + 15000u;
        if (count < required) {
            const int slot = !slots[0].exists ? 0 : !slots[1].exists ? 1 : -1;
            if (in.generateHeli) {
                // GenerateHeli runs even when both slots are taken; that one is not kept (0x6C7AE6).
                const PoliceHeliSlot heli = in.generateHeli(news);
                a.generated = true;
                a.generatedNews = news;
                a.generatedSlot = slot;
                if (slot >= 0 && heli.exists)
                    slots[static_cast<std::size_t>(slot)] = heli;
            }
        }
    }
    for (int i = 0; i < 2; ++i) {
        PoliceHeliSlot& s = slots[static_cast<std::size_t>(i)];
        if (!s.exists)
            continue;
        if (s.wrecked || s.flag42bBit6) {
            s.mission = kMissionFlyAway;
            a.drop[static_cast<std::size_t>(i)] = true;
            continue;
        }
        if (s.mission == kMissionFlyAway) {
            const float dx = in.playerCoors.x - s.position.x, dy = in.playerCoors.y - s.position.y,
                        dz = in.playerCoors.z - s.position.z;
            if (std::fabs(std::sqrt((dx * dx + dy * dy) + dz * dz)) > 170.0f) {  // 0x858F98
                a.remove[static_cast<std::size_t>(i)] = true;
                a.drop[static_cast<std::size_t>(i)] = true;
            }
        }
    }
    // 0x6C7BCB: helicopters beyond the number required fly away, the first slot keeps one.
    PoliceHeliSlot& first = slots[0];
    if (first.exists && !a.drop[0] && first.mission != kMissionFlyAway) {
        if (required > 0) {
            --required;
        } else {
            first.mission = kMissionFlyAway;
            first.field9A8 = first.field9B0 = 100.0f;
        }
    }
    PoliceHeliSlot& second = slots[1];
    if (second.exists && !a.drop[1] && second.mission != kMissionFlyAway && required <= 0) {
        second.mission = kMissionFlyAway;
        second.field9A8 = second.field9B0 = 100.0f;
    }
    return a;
}

}  // namespace sa
