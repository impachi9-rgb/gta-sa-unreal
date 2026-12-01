// CTheCarGenerators and CCarGenerator from the gta_sa.exe 1.0 US code: the 500 parked-car
// generators the IPLs and the scripts create, and the special plates, as far as the saved game
// (block 12) and the scripts' create / switch commands need them. Creating the vehicles
// (CCarGenerator::DoInternalProcessing, CTheCarGenerators::Process) is not ported here.
// gta-reversed's TheCarGenerators.cpp and CarGenerator.cpp are the map of names.
// docs/notes/savegame.ru.md.
#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sa {

// CCarGenerator (0x20 bytes) field by field; the two padding pairs are kept because Save and
// Load copy the whole record.
struct CarGenerator {
    std::int16_t modelId{};                 // +0x00
    std::int8_t colour1{}, colour2{};       // +0x02, +0x03; -1: random
    std::array<std::int16_t, 3> position{}; // +0x04 CompressedLargeVector: the position * 8, truncated
    std::int8_t angle{};                    // +0x0A heading * 256 / 360, truncated
    std::uint8_t alarmChance{};             // +0x0B
    std::uint8_t doorLockChance{};          // +0x0C
    // +0x0D: 1 bWaitUntilFarFromPlayer, 2 bHighPriority, 4 bActive, 8 bPlayerHasAlreadyOwnedCar,
    // 0x10 bIgnorePopulationLimit.
    std::uint8_t flags{};
    std::uint16_t minDelay{}, maxDelay{};   // +0x0E, +0x10
    std::array<std::uint8_t, 2> padding1{}; // +0x12
    std::uint32_t nextGenTime{};            // +0x14
    std::int16_t vehicleHandle{};           // +0x18
    std::uint16_t generateCount{};          // +0x1A 0: none, 0xFFFF: always
    std::uint8_t iplId{};                   // +0x1C 0: made by a script
    std::uint8_t isUsed{};                  // +0x1D a bool byte, kept as it is
    std::array<std::uint8_t, 2> padding2{}; // +0x1E

    static constexpr std::size_t kSize = 0x20;
    void Write(std::uint8_t* out) const;
    static CarGenerator Read(const std::uint8_t* in);

    void SwitchOff() { generateCount = 0; }                                             // 0x6F2E30
    void SwitchOn(std::uint32_t now) { generateCount = 0xFFFF; nextGenTime = now + 4; } // 0x6F32C0
};

// tCarGenPlateText of CSpecialPlateHandler (0xC279D8): a generator's index, -1 for none.
struct CarGeneratorPlate {
    std::int32_t carGenId{-1};
    std::array<char, 12> text{};
};

class SA_CORE_API CarGenerators {
public:
    static constexpr std::size_t kMaxGenerators = 500;
    static constexpr std::size_t kPlates = 15;

    void Init(); // 0x6F3270

    // CTheCarGenerators::CreateCarGenerator (0x6F31A0) with CCarGenerator::Setup (0x6F2E50):
    // the first unused slot, or -1 (a model other than -1 outside 400..630, or no free slot).
    // now is CTimer::m_snTimeInMilliseconds.
    std::int32_t CreateCarGenerator(float x, float y, float z, float angle, std::int32_t modelId, std::int16_t colour1,
                                    std::int16_t colour2, std::uint8_t forceSpawn, std::uint8_t alarmChance,
                                    std::uint8_t doorLockChance, std::uint16_t minDelay, std::uint16_t maxDelay,
                                    std::uint8_t iplId, std::uint8_t ignorePopulationLimit, std::uint32_t now);

    // CTheCarGenerators::Save (0x5D38C0) / Load (0x5D39B0), block 12: the number of used
    // generators no IPL made, ProcessCounter, GenerateEvenIfPlayerIsCloseCounter, each such
    // generator as its u16 index and record, the plate count and the 15 plates. Load runs Init
    // first and sets NumOfCarGenerators to the saved count. It returns the bytes used, or 0 for
    // a short block.
    std::vector<std::uint8_t> Save() const;
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    std::array<CarGenerator, kMaxGenerators> generators{}; // CarGeneratorArray 0xC27AD0
    std::int32_t numOfCarGenerators{};                     // 0xC279D4
    std::uint8_t processCounter{};                         // 0xC279D1
    std::uint8_t generateEvenIfPlayerIsCloseCounter{};     // 0xC279D0
    std::array<CarGeneratorPlate, kPlates> plates{};       // CSpecialPlateHandler 0xC279D8
    std::uint32_t plateCount{};                            // 0xC27AC8
};

}
