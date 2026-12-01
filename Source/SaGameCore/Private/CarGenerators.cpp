#include "CarGenerators.h"
#include "SaveBytes.h"

#include <cstring>

namespace sa {

void CarGenerator::Write(std::uint8_t* out) const {
    savebytes::Out o;
    o.Put(modelId);
    o.Put(colour1);
    o.Put(colour2);
    o.Put(position);
    o.Put(angle);
    o.Put(alarmChance);
    o.Put(doorLockChance);
    o.Put(flags);
    o.Put(minDelay);
    o.Put(maxDelay);
    o.Put(padding1);
    o.Put(nextGenTime);
    o.Put(vehicleHandle);
    o.Put(generateCount);
    o.Put(iplId);
    o.Put(isUsed);
    o.Put(padding2);
    std::memcpy(out, o.bytes.data(), kSize);
}

CarGenerator CarGenerator::Read(const std::uint8_t* in) {
    savebytes::In i{in, kSize};
    CarGenerator g;
    g.modelId = i.Get<std::int16_t>();
    g.colour1 = i.Get<std::int8_t>();
    g.colour2 = i.Get<std::int8_t>();
    g.position = i.Get<std::array<std::int16_t, 3>>();
    g.angle = i.Get<std::int8_t>();
    g.alarmChance = i.Get<std::uint8_t>();
    g.doorLockChance = i.Get<std::uint8_t>();
    g.flags = i.Get<std::uint8_t>();
    g.minDelay = i.Get<std::uint16_t>();
    g.maxDelay = i.Get<std::uint16_t>();
    g.padding1 = i.Get<std::array<std::uint8_t, 2>>();
    g.nextGenTime = i.Get<std::uint32_t>();
    g.vehicleHandle = i.Get<std::int16_t>();
    g.generateCount = i.Get<std::uint16_t>();
    g.iplId = i.Get<std::uint8_t>();
    g.isUsed = i.Get<std::uint8_t>();
    g.padding2 = i.Get<std::array<std::uint8_t, 2>>();
    return g;
}

// 0x6F3270: the counters and plates are reset and every generator becomes unused; the rest of
// each record (and the plates' text after its first byte) stays.
void CarGenerators::Init() {
    numOfCarGenerators = 0;
    processCounter = 0;
    generateEvenIfPlayerIsCloseCounter = 0;
    plateCount = 0;
    for (CarGeneratorPlate& plate : plates) {
        plate.carGenId = -1;
        plate.text[0] = 0;
    }
    for (CarGenerator& g : generators) {
        g.isUsed = 0;
    }
}

std::int32_t CarGenerators::CreateCarGenerator(float x, float y, float z, float angle, std::int32_t modelId,
                                               std::int16_t colour1, std::int16_t colour2, std::uint8_t forceSpawn,
                                               std::uint8_t alarmChance, std::uint8_t doorLockChance,
                                               std::uint16_t minDelay, std::uint16_t maxDelay, std::uint8_t iplId,
                                               std::uint8_t ignorePopulationLimit, std::uint32_t now) {
    if (modelId != -1 && (modelId < 400 || modelId > 630)) {
        return -1;
    }
    for (std::size_t i = 0; i < kMaxGenerators; ++i) {
        CarGenerator& g = generators[i];
        if (g.isUsed != 0) {
            continue;
        }
        // CCarGenerator::Setup (0x6F2E50): FMUL by a float constant (8.0 at 0x859000,
        // 0.7111111 at 0x8722E8) and _ftol (0x821B40), which truncates; the low bits are stored.
        g.position[0] = static_cast<std::int16_t>(static_cast<std::int32_t>(x * 8.0f));
        g.position[1] = static_cast<std::int16_t>(static_cast<std::int32_t>(y * 8.0f));
        g.position[2] = static_cast<std::int16_t>(static_cast<std::int32_t>(z * 8.0f));
        g.angle = static_cast<std::int8_t>(static_cast<std::int32_t>(angle * 0.71111107f));
        g.modelId = static_cast<std::int16_t>(modelId);
        g.colour1 = colour1 == -1 ? std::int8_t{-1} : static_cast<std::int8_t>(colour1);
        g.colour2 = colour2 == -1 ? std::int8_t{-1} : static_cast<std::int8_t>(colour2);
        g.minDelay = minDelay;
        g.doorLockChance = doorLockChance;
        g.alarmChance = alarmChance;
        g.maxDelay = maxDelay;
        // bHighPriority and bIgnorePopulationLimit from the arguments, bWaitUntilFarFromPlayer
        // and bPlayerHasAlreadyOwnedCar cleared; bActive and the upper bits keep their value.
        const auto set = static_cast<std::uint8_t>((((ignorePopulationLimit & 1) << 3) | (forceSpawn & 1)) << 1);
        g.flags = static_cast<std::uint8_t>((set | (g.flags & 0xE5)) & 0xFE);
        g.vehicleHandle = -1;
        g.nextGenTime = now + 1;
        g.generateCount = 0;
        g.iplId = iplId;
        g.isUsed = 1;
        ++numOfCarGenerators;
        return static_cast<std::int32_t>(i);
    }
    return -1;
}

// 0x5D38C0. Only generators no IPL made (m_nIplId 0) are saved: the IPLs make theirs again.
std::vector<std::uint8_t> CarGenerators::Save() const {
    const auto saved = [](const CarGenerator& g) { return g.iplId == 0 && g.isUsed != 0; };
    savebytes::Out out;
    std::int32_t count = 0;
    for (const CarGenerator& g : generators) {
        count += saved(g) ? 1 : 0;
    }
    out.Put(count);
    out.Put(processCounter);
    out.Put(generateEvenIfPlayerIsCloseCounter);
    for (std::uint16_t i = 0; i < kMaxGenerators; ++i) {
        if (saved(generators[i])) {
            out.Put(i);
            std::uint8_t raw[CarGenerator::kSize];
            generators[i].Write(raw);
            out.Raw(raw, sizeof raw);
        }
    }
    out.Put(plateCount);
    for (const CarGeneratorPlate& plate : plates) {
        out.Put(plate.carGenId);
        out.Put(plate.text);
    }
    return std::move(out.bytes);
}

// 0x5D39B0. An index of 500 or more is read without a record after it. The loop counter is
// 16 bits wide against the 32-bit count.
std::size_t CarGenerators::Load(const std::uint8_t* data, std::size_t size) {
    Init();
    savebytes::In in{data, size};
    numOfCarGenerators = in.Get<std::int32_t>();
    processCounter = in.Get<std::uint8_t>();
    generateEvenIfPlayerIsCloseCounter = in.Get<std::uint8_t>();
    for (std::uint16_t i = 0; static_cast<std::int32_t>(i) < numOfCarGenerators && in.ok; ++i) {
        const auto index = in.Get<std::uint16_t>();
        if (index < kMaxGenerators) {
            std::uint8_t raw[CarGenerator::kSize];
            in.Raw(raw, sizeof raw);
            generators[index] = CarGenerator::Read(raw);
        }
    }
    plateCount = in.Get<std::uint32_t>();
    for (CarGeneratorPlate& plate : plates) {
        plate.carGenId = in.Get<std::int32_t>();
        plate.text = in.Get<std::array<char, 12>>();
    }
    return in.ok ? in.at : 0;
}

}
