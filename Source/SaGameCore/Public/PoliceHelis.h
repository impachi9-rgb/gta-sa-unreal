#pragma once

// CHeli::UpdateHelis (0x6C79A0) of gta_sa.exe 1.0 US: when a police (or news) helicopter is
// made for the wanted level, and when one flies away or is dropped. docs/notes/police.ru.md.
// CHeli::GenerateHeli (0x6C6520, where it appears), the search light cone (0x6C58E0) and the
// shooting of CHeli::ProcessControl are not ported; the host makes and flies the helicopter.

#include "SaCoreExport.h"
#include "TimeCycle.h"  // Vector3

#include <array>
#include <cstdint>
#include <functional>

namespace sa {

// One of CHeli::pHelis[2] (0xC1C964) as UpdateHelis reads and writes it.
struct PoliceHeliSlot {
    bool exists = false;
    std::int32_t handle = -1;          // the host's vehicle
    std::int32_t modelIndex = 0;       // 497 police Maverick, 488 news chopper
    bool wrecked = false;              // +0x40 bit 29
    bool flag42bBit6 = false;          // +0x42B bit 6
    std::uint8_t mission = 0;          // CAutoPilot::m_nCarMission (+0x3BA)
    Vector3 position{};
    float field9A8 = 0.0f, field9B0 = 0.0f;  // set to 100 when sent away
};

struct PoliceHeliInputs {
    std::uint32_t timeInMs = 0;
    std::int32_t helisRequired = 0;    // CWanted::NumOfHelisRequired (0x561FA0)
    bool playerNoRain = false;         // CCullZones::PlayerNoRain (no helicopters under cover)
    std::int32_t currentArea = 0;      // CGame::currArea
    bool policeHelisSwitchedOn = true; // 0x8D338C (CHeli::SwitchPoliceHelis)
    std::int32_t oldWeather = 0, newWeather = 0;  // 19: sandstorm
    bool newsHeliFlag = false;         // 0xB7CB8C (CWanted::UpdateEachFrame)
    bool policeMaverickLoaded = false; // model 497 (0x8E73A4)
    bool newsChopperLoaded = false;    // model 488 (0x8E72F0)
    Vector3 playerCoors{};
    // CHeli::GenerateHeli(player, news) (0x6C6520): the host makes the helicopter and returns its
    // slot state; it goes into the first free slot before the rest of the update looks at it.
    std::function<PoliceHeliSlot(bool news)> generateHeli;
};

struct PoliceHeliActions {
    bool generated = false;            // generateHeli ran
    bool generatedNews = false;
    int generatedSlot = -1;
    std::array<bool, 2> drop{};        // the slot's reference is cleared (a wreck: it flies away first)
    std::array<bool, 2> remove{};      // CWorld::Remove and delete: flying away beyond 170 m
};

class SA_CORE_API PoliceHelis {
public:
    static constexpr std::uint8_t kMissionFlyAway = 42;  // MISSION_HELI_FLY_AWAY_FROM_PLAYER ('*')
    // The host fills the slots' state before and applies the drops and removals after.
    PoliceHeliActions Update(std::array<PoliceHeliSlot, 2>& slots, const PoliceHeliInputs& in);
    std::uint32_t nextGenerationTime = 0;  // 0xC1C960
};

}  // namespace sa
