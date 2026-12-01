// CPickup::SetPosn, GetRidOfObjects, ProcessGunShot and CShotInfo::GetFlameThrowerShotPosn against
// the executable (tools/prepare_pickup_shot_oracle.py, docs/notes/pickups.ru.md), bit for bit.
#include "Pickups.h"
#include "ShotInfo.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

float FromBits(std::uint32_t value) {
    float result;
    std::memcpy(&result, &value, sizeof result);
    return result;
}

std::uint32_t ToBits(float value) {
    std::uint32_t result;
    std::memcpy(&result, &value, sizeof result);
    return result;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: pickup_shot_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int setPosn = 0, getRid = 0, gunShot = 0, flame = 0, failures = 0;
    sa::ShotInfos shots;
    const auto fail = [&](const std::string& text) {
        if (++failures <= 10) { std::printf("mismatch: %s\n", text.c_str()); }
    };
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind == "setposn") {
            std::uint32_t x, y, z;
            int ex, ey, ez;
            words >> std::hex >> x >> y >> z >> std::dec >> ex >> ey >> ez;
            sa::Pickup pickup;
            pickup.SetPosn(FromBits(x), FromBits(y), FromBits(z));
            ++setPosn;
            if (pickup.pos[0] != ex || pickup.pos[1] != ey || pickup.pos[2] != ez) {
                fail(line + " port " + std::to_string(pickup.pos[0]) + " " + std::to_string(pickup.pos[1]) + " " +
                     std::to_string(pickup.pos[2]));
            }
        } else if (kind == "getrid") {
            int present, flags, removes, deletes, pointerAfter, flagsAfter;
            words >> present >> flags >> removes >> deletes >> pointerAfter >> flagsAfter;
            sa::Pickups pickups;
            pickups.objects[0].present = present != 0;
            pickups.pickups[0].flags = static_cast<std::uint8_t>(flags);
            const bool removed = pickups.GetRidOfObjects(0);
            ++getRid;
            const bool exeRemoved = removes == 1 && deletes == 1;
            if (removed != exeRemoved || (removes != deletes) || pickups.objects[0].present != (pointerAfter != 0) ||
                pickups.pickups[0].flags != flagsAfter) {
                fail(line);
            }
        } else if (kind == "gunshot") {
            int hasObject, removes;
            std::uint32_t v[9];
            std::string boom;
            words >> hasObject >> std::hex;
            for (std::uint32_t& value : v) { words >> value; }
            words >> std::dec >> removes >> boom;
            sa::Pickups pickups;
            pickups.pickups[0].type = sa::pickup_type::Once; // ProcessGunShot does not read the type
            pickups.objects[0].present = hasObject != 0;
            pickups.objects[0].position = {FromBits(v[0]), FromBits(v[1]), FromBits(v[2])};
            std::vector<sa::PickupEvent> events;
            const bool hit = pickups.ProcessGunShot(0, {FromBits(v[3]), FromBits(v[4]), FromBits(v[5])},
                                                    {FromBits(v[6]), FromBits(v[7]), FromBits(v[8])}, events);
            ++gunShot;
            bool same = hit == (removes == 1) && hit == (boom != "-");
            if (same && hit) {
                // AddExplosion(victim, creator, type, x, y, z, lifetime, sound, camera shake, invisible).
                std::uint32_t a[10] = {static_cast<std::uint32_t>(std::stoul(boom, nullptr, 16))};
                words >> std::hex;
                for (int i = 1; i < 10; ++i) { words >> a[i]; }
                const auto explosion = std::find_if(events.begin(), events.end(), [](const sa::PickupEvent& e) {
                    return e.kind == sa::PickupEventKind::Explosion;
                });
                same = a[0] == 0 && a[1] == 0 && a[2] == 8 && a[6] == 0 && a[7] == 1 && a[8] == 0xBF800000u &&
                       a[9] == 0 && explosion != events.end() && ToBits(explosion->position.x) == a[3] &&
                       ToBits(explosion->position.y) == a[4] && ToBits(explosion->position.z) == a[5] &&
                       pickups.pickups[0].type == sa::pickup_type::None && !pickups.objects[0].present;
            }
            if (!same) { fail(line + (hit ? " port: hit" : " port: miss")); }
        } else if (kind == "flame") {
            int index, weapon, exist, found;
            std::uint32_t px, py, pz, ox, oy, oz;
            words >> index >> weapon >> exist >> std::hex >> px >> py >> pz >> std::dec >> found >> std::hex >> ox >>
                oy >> oz;
            sa::ShotInfo& shot = shots.shots[static_cast<std::size_t>(index)];
            shot.weaponType = weapon;
            shot.exist = exist != 0;
            shot.startPosition = {FromBits(px), FromBits(py), FromBits(pz)};
            sa::Vector3 out{FromBits(0x7FC00001u), 1.0f, 2.0f};
            const bool portFound = shots.GetFlameThrowerShotPosn(static_cast<std::uint8_t>(index), out);
            ++flame;
            if (portFound != (found != 0) || ToBits(out.x) != ox || ToBits(out.y) != oy || ToBits(out.z) != oz) {
                fail(line);
            }
        }
    }
    std::printf("setposn %d, getrid %d, gunshot %d, flame %d cases, %d failures\n", setPosn, getRid, gunShot,
                flame, failures);
    return setPosn > 0 && getRid > 0 && gunShot > 0 && flame > 0 && failures == 0 ? 0 : 1;
}
