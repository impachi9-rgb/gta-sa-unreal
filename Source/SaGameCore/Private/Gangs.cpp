#include "Gangs.h"
#include "SaveBytes.h"

namespace sa {

// 0x5DE680. Weapon types: 22 pistol, 24 desert eagle, 28 micro uzi, 30 AK-47.
void Gangs::Initialise() {
    const auto set = [this](std::size_t gang, std::int32_t w1, std::int32_t w2) {
        gangs[gang].weapons = {w1, w2, 0};
    };
    set(0, 22, 28);
    set(1, 22, 0);
    set(2, 22, 0);
    set(4, 22, 28);
    set(5, 24, 0);
    set(6, 22, 30);
    set(7, 22, 28);
}

void Gangs::SetGangWeapons(std::int16_t gang, std::int32_t weapon1, std::int32_t weapon2, std::int32_t weapon3) {
    GangInfo& info = gangs[gang];
    if (weapon1 > -1) info.weapons[0] = weapon1;
    if (weapon2 > -1) info.weapons[1] = weapon2;
    if (weapon3 > -1) info.weapons[2] = weapon3;
}

std::vector<std::uint8_t> Gangs::Save() const {
    savebytes::Out out;
    for (const GangInfo& info : gangs) {
        out.Put(info.pedModelOverride);
        out.Put(info.padding);
        out.Put(info.weapons);
    }
    return std::move(out.bytes);
}

std::size_t Gangs::Load(const std::uint8_t* data, std::size_t size) {
    savebytes::In in{data, size};
    std::array<GangInfo, kGangCount> loaded{};
    for (GangInfo& info : loaded) {
        info.pedModelOverride = in.Get<std::int8_t>();
        info.padding = in.Get<std::array<std::uint8_t, 3>>();
        info.weapons = in.Get<std::array<std::int32_t, 3>>();
    }
    if (!in.ok) {
        return 0;
    }
    gangs = loaded;
    return in.at;
}

}
