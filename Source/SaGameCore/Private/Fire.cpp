#include "Fire.h"

#include <bit>
#include <cmath>

// Ported from the gta_sa.exe 1.0 US disassembly. The game runs the x87 at single precision, so
// every operation rounds to float in the order written here.
namespace sa {
namespace {

constexpr float kRandToFloat = 3.0518509e-05f;      // 0x858C7C: 1 / 32767
constexpr float kRandTo32768 = 3.0517578125e-05f;   // 0x858B14: 1 / 32768
const float kBurnTimeSpread = std::bit_cast<float>(0x3E999998u); // 0x863A40: one ulp below 0.3f
constexpr float kInverse3500 = 0.00028571428f;      // 0x863A48 (0x3995CBEC)

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandRange(FireWorld& world, std::int32_t a, std::int32_t b) {
    const float r = static_cast<float>(world.Rand() & 0xFFFF) * kRandTo32768;
    return static_cast<std::int32_t>(r * static_cast<float>(b - a)) + a;
}

// An unsigned integer as the x87 holds it after fild (and the 2^32 correction): exact below
// 2^31, rounded to float above. The next operation rounds the result once.
float TimesExact(float value, std::uint32_t integer) {
    if (integer >= 0x80000000u) {
        return value * static_cast<float>(integer);
    }
    return static_cast<float>(static_cast<double>(value) * static_cast<double>(integer));
}
float PlusExact(float value, std::uint32_t integer) {
    if (integer >= 0x80000000u) {
        return value + static_cast<float>(integer);
    }
    return static_cast<float>(static_cast<double>(value) + static_cast<double>(integer));
}

// CVector::Normalise (0x59C910).
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

bool IsPlayer(const FireEntity& e) { return e.pedType == 0 || e.pedType == 1; }  // CPed::IsPlayer (0x5DF8F0)
bool IsAlive(const FireEntity& e) { return e.pedState != 0x36 && e.pedState != 0x37; } // CPed::IsAlive (0x5E0170)

// |entity - fire| with the squares summed from z.
float DistanceZYX(const Vector3& a, const Vector3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(z * z + y * y + x * x);
}

float Absolute(float v) { return v < 0.0f ? -v : v; }

}

void FireWorld::Vehicles(std::vector<std::int32_t>&) {}
void FireWorld::Objects(std::vector<std::int32_t>&) {}
void FireWorld::Peds(std::vector<std::int32_t>&) {}
bool FireWorld::WaterLevel(float, float, float, float&) { return false; }
bool FireWorld::VerticalLine(const Vector3&, float, float&) { return false; }
bool FireWorld::TestSphereAgainstWorld(const Vector3&, float) { return false; }
bool FireWorld::CreateFx(std::int32_t, std::int32_t, const Vector3&) { return true; }
void FireWorld::KillFx(std::int32_t) {}
void FireWorld::FxOffset(std::int32_t, const Vector3&) {}
void FireWorld::FxConstTime(std::int32_t, float) {}
void FireWorld::ReportCrime(std::int32_t, std::int32_t, std::int32_t) {}
void FireWorld::VehicleFireDamage(std::int32_t, std::int32_t, float) {}
void FireWorld::SetVehicleHealth(std::int32_t, float) {}
void FireWorld::SetScorched(std::int32_t) {}
void FireWorld::PlayerGoesOnFire() {}
void FireWorld::BurstTyre(std::int32_t, const Vector3&) {}
void FireWorld::ObjectFireDamage(std::int32_t, float, std::int32_t) {}
void FireWorld::PointLight(const Vector3&, float, float) {}
void FireWorld::SetEngineStatus(std::int32_t, std::uint32_t) {}

void FireManager::Init() {
    for (Fire& f : fires) {
        // CFire::Initialise.
        f.position = {};
        f.flags = static_cast<std::uint8_t>((f.flags & 0xF4) | 0x14);
        f.scriptReferenceIndex = 1;
        f.timeToBurn = 0;
        f.entityOnFire = -1;
        f.entityStartedFire = -1;
        f.strength = 1.0f;
        f.fx = false;
        f.numGenerationsAllowed = 100;
        f.removalDistance = 60;
    }
    maxGenerationsAllowed = 999999;
}

void FireManager::CreateFxForStrength(std::int32_t fire, FireWorld& world) {
    CreateFxForStrengthAt(fire, fires[static_cast<std::size_t>(fire)].position, world);
}

void FireManager::CreateFxForStrengthAt(std::int32_t fire, const Vector3& position, FireWorld& world) {
    Fire& f = fires[static_cast<std::size_t>(fire)];
    if (f.fx) {
        world.KillFx(fire);
        f.fx = false;
    }
    const std::int32_t fx = f.strength > 1.0f ? (f.strength > 2.0f ? fire_fx::Large : fire_fx::Medium) : fire_fx::Fire;
    f.fx = world.CreateFx(fire, fx, position);
}

void FireManager::Extinguish(std::int32_t fire, FireWorld& world) {
    Fire& f = fires[static_cast<std::size_t>(fire)];
    if (!f.Active()) {
        return;
    }
    f.timeToBurn = 0;
    f.flags = static_cast<std::uint8_t>((f.flags & 0xF6) | 0x10);
    if (f.fx) {
        world.KillFx(fire);
        f.fx = false;
    }
    if (f.entityOnFire != -1) {
        // A ped's and a vehicle's m_pFire are cleared; an object keeps its pointer.
        FireEntity entity;
        if (world.Read(f.entityOnFire, entity) && (entity.type == 3 || entity.type == 2)) {
            world.SetEntityFire(f.entityOnFire, -1);
        }
        f.entityOnFire = -1;
    }
}

std::int32_t FireManager::StartFire(const Vector3& position, float, bool, std::int32_t creator, std::uint32_t time,
                                    std::int8_t generations, bool, FireWorld& world) {
    float level{};
    if (world.WaterLevel(position.x, position.y, position.z, level) && level > position.z) {
        return -1;
    }
    std::int32_t slot = 0;
    while (slot < 60 && (fires[static_cast<std::size_t>(slot)].flags & 3) != 0) {
        ++slot;
    }
    if (slot == 60) {
        return -1;
    }
    Fire& f = fires[static_cast<std::size_t>(slot)];
    f.flags = static_cast<std::uint8_t>((f.flags & 0xFD) | 0x15);
    f.position = position;
    const float spread = static_cast<float>(world.Rand()) * kRandToFloat * kBurnTimeSpread + 1.0f;
    f.timeToBurn = static_cast<std::uint32_t>(
        static_cast<std::int64_t>(PlusExact(TimesExact(spread, time), world.timeInMilliseconds)));
    f.entityOnFire = -1;
    f.flags &= 0xF7;
    f.entityStartedFire = creator;
    const std::int32_t allowed = generations < maxGenerationsAllowed ? generations : maxGenerationsAllowed;
    f.numGenerationsAllowed = static_cast<std::int8_t>(allowed);
    f.strength = 1.0f;
    CreateFxForStrength(slot, world);
    return slot;
}

std::int32_t FireManager::StartFire(std::int32_t target, std::int32_t creator, float, bool, std::uint32_t time,
                                    std::int8_t generations, FireWorld& world) {
    FireEntity entity;
    if (!world.Read(target, entity)) {
        return -1;
    }
    if (entity.type == 3) {
        if (entity.fire != -1 || !entity.inControl || (entity.physicalFlags & 0x80000) != 0) {
            return -1;
        }
    } else if (entity.type == 2) {
        if (entity.fire != -1) {
            return -1;
        }
        // An automobile whose engine already burns (CAutomobile's own fire) takes no CFire.
        if (entity.vehicleType == 0 && entity.engineStatus >= 225) {
            return -1;
        }
        if ((entity.physicalFlags & 0x80000) != 0) {
            return -1;
        }
    } else if (entity.type == 4) {
        if (entity.fire != -1) {
            return -1;
        }
    }
    std::int32_t slot = 0;
    while (slot < 60 && (fires[static_cast<std::size_t>(slot)].flags & 3) != 0) {
        ++slot;
    }
    if (slot == 60) {
        return -1;
    }
    Fire& f = fires[static_cast<std::size_t>(slot)];
    if (entity.type == 3) {
        world.SetEntityFire(target, slot);
        if (creator != -1) {
            world.ReportCrime(entity.pedType == 6 ? 0xE : 0xD, target, creator);
        }
    } else if (entity.type == 2) {
        world.SetEntityFire(target, slot);
        if (creator != -1) {
            world.ReportCrime(0xF, target, creator);
        }
    } else if (entity.type == 4) {
        world.SetEntityFire(target, slot);
    }
    f.flags = static_cast<std::uint8_t>((f.flags & 0xF5) | 0x11);
    f.position = entity.matrix.position;
    f.strength = 1.0f;
    const std::uint32_t now = world.timeInMilliseconds;
    if (entity.type == 3 && IsPlayer(entity)) {
        f.timeToBurn = now + 2333;
    } else if (entity.type == 2) {
        f.timeToBurn = static_cast<std::uint32_t>(RandRange(world, 0, 1000)) + now + 3000;
    } else {
        f.timeToBurn = static_cast<std::uint32_t>(RandRange(world, 0, 1000)) + now + time;
    }
    f.entityOnFire = target;
    f.entityStartedFire = creator;
    f.flags |= fire_flag::MakesNoise;
    const std::int32_t allowed = generations < maxGenerationsAllowed ? generations : maxGenerationsAllowed;
    f.numGenerationsAllowed = static_cast<std::int8_t>(allowed);
    CreateFxForStrength(slot, world);
    return slot;
}

void FireManager::ProcessFire(std::int32_t fire, FireWorld& world) {
    Fire& f = fires[static_cast<std::size_t>(fire)];
    const float ts = world.timeStep;
    const std::uint32_t now = world.timeInMilliseconds;
    {
        // The strength grows towards 3 but never across a whole number.
        const float old = f.strength;
        float grown = ts * 0.002f + old;
        if (3.0f < grown) {
            grown = 3.0f;
        }
        f.strength = static_cast<std::int32_t>(grown) != static_cast<std::int32_t>(old) ? old : grown;
    }

    FireEntity on;
    bool burningEntity = f.entityOnFire != -1;
    if (burningEntity && !world.Read(f.entityOnFire, on)) {
        f.entityOnFire = -1;
        burningEntity = false;
    }
    if (burningEntity) {
        f.position = on.matrix.position;
        if (on.type == 3) {
            if (on.fire != fire) {
                Extinguish(fire, world);
                return;
            }
            if (on.pedState == 0x36 || on.pedState == 0x37) {
                f.position.z = f.position.z - 1.0f;
            }
            if (on.inVehicle && on.vehicle != -1) {
                FireEntity vehicle;
                if (world.Read(on.vehicle, vehicle) && vehicle.modelId != 407 && vehicle.vehicleType == 0) {
                    world.SetVehicleHealth(on.vehicle, 75.0f);
                }
            } else if (!IsPlayer(on) && !IsAlive(on)) {
                world.SetScorched(f.entityOnFire);
            }
        } else if (on.type == 2) {
            if (on.fire != fire) {
                Extinguish(fire, world);
                return;
            }
            if ((f.flags & fire_flag::CreatedByScript) == 0) {
                world.VehicleFireDamage(f.entityOnFire, f.entityStartedFire, ts * 1.2f);
                world.Read(f.entityOnFire, on);
            }
            if (on.vehicleType == 0) {
                f.position = TransformPoint(on.matrix, {on.firstDummy.x, on.firstDummy.y, on.firstDummy.z + 0.15f});
            }
        }
        if (f.fx) {
            const float twice = ts + ts;
            world.FxOffset(fire, {twice * on.moveSpeed.x + f.position.x, twice * on.moveSpeed.y + f.position.y,
                                  twice * on.moveSpeed.z + f.position.z});
        }
    }

    // The player on foot catches fire from a fire that is not a vehicle's.
    if (!(burningEntity && on.type == 2) && world.playerVehicle == -1 && world.playerPed != -1) {
        FireEntity player;
        if (world.Read(world.playerPed, player) && player.fire == -1 && (player.physicalFlags & 0x80000) == 0 &&
            !player.attached) {
            const float x = player.matrix.position.x - f.position.x;
            const float y = player.matrix.position.y - f.position.y;
            const float z = player.matrix.position.z - f.position.z;
            if (x * x + z * z + y * y < 1.2f) {
                world.PlayerGoesOnFire();
                StartFire(world.playerPed, f.entityStartedFire, 0.8f, true, 7000, 100, world);
            }
        }
    }

    std::vector<std::int32_t> ids;
    // Three of the four events are rolled once a frame (0x53A8CA, 0x53AABB, 0x53AC46); with
    // sim-rate they are rolled on the steps a 30 FPS frame begins. The object damage roll is
    // left per step: its damage carries the time step, so damage per second is the same.
    if (world.rate.Tick() && (world.Rand() & 0x1F) == 0) {
        world.Vehicles(ids);
        for (const std::int32_t id : ids) {
            FireEntity vehicle;
            if (!world.Read(id, vehicle) || vehicle.fire != -1 || vehicle.modelId == 407) {
                continue;
            }
            if (!(DistanceZYX(vehicle.matrix.position, f.position) < 2.0f)) {
                continue;
            }
            if (vehicle.subType == 10) {
                if (world.playerPed != -1) {
                    world.PlayerGoesOnFire();
                    StartFire(world.playerPed, f.entityStartedFire, 0.8f, true, 7000, 100, world);
                }
                world.BurstTyre(id, f.position);
            } else {
                StartFire(id, f.entityStartedFire, 0.8f, true, 7000, 0, world);
            }
        }
    }
    if ((world.Rand() & 3) == 0) {
        ids.clear();
        world.Objects(ids);
        for (const std::int32_t id : ids) {
            FireEntity object;
            if (world.Read(id, object) && DistanceZYX(object.matrix.position, f.position) < 3.0f) {
                world.ObjectFireDamage(id, ts * 8.0f, f.entityStartedFire);
            }
        }
    }

    // Spreading: a creeping fire two to three metres away, one generation fewer.
    if (f.numGenerationsAllowed > 0 && world.rate.Tick() && (world.Rand() & 0x7F) == 0 && GetNumOfFires() < 25) {
        const float first = static_cast<float>(world.Rand()) * kRandToFloat;
        Vector3 dir{};
        float second = static_cast<float>(world.Rand()) * kRandToFloat;
        second = second + second;
        dir.x = second - 1.0f;
        dir.y = first + first - 1.0f;
        Normalise(dir);
        const float length = static_cast<float>(world.Rand()) * kRandToFloat + 2.0f;
        const Vector3 at{dir.x * length + f.position.x, dir.y * length + f.position.y,
                         length * dir.z + f.position.z + 2.0f};
        TryToStartFireAtCoors(at, static_cast<std::int8_t>(f.numGenerationsAllowed - 1), false,
                              (f.flags & fire_flag::CreatedByScript) != 0, 10.0f, world);
    }

    // Merging: a weak fire within 3.5 m is swallowed, this one grows by a level.
    if (f.strength <= 2.0f && f.numGenerationsAllowed != 0 && world.rate.Tick() && (world.Rand() & 0xF) == 0) {
        const auto other = static_cast<std::int32_t>(static_cast<float>(world.Rand() & 0xFFFF) * kRandTo32768 * 60.0f);
        Fire& o = fires[static_cast<std::size_t>(other)];
        if (other != fire && o.Active() && (o.flags & fire_flag::CreatedByScript) == 0 && o.strength <= 1.0f) {
            const float x = f.position.x - o.position.x, y = f.position.y - o.position.y, z = f.position.z - o.position.z;
            if (std::sqrt(x * x + y * y + z * z) < 3.5f) {
                f.position = {0.7f * f.position.x + 0.3f * o.position.x, 0.7f * f.position.y + 0.3f * o.position.y,
                              0.7f * f.position.z + 0.3f * o.position.z};
                f.strength = f.strength + 1.0f;
                if (!(f.timeToBurn > now + 7000)) {
                    f.timeToBurn = now + 7000;
                }
                CreateFxForStrength(fire, world);
                if (f.numGenerationsAllowed >= o.numGenerationsAllowed) {
                    f.numGenerationsAllowed = o.numGenerationsAllowed;
                }
                Extinguish(other, world);
            }
        }
    }

    if (f.fx) {
        // The particles thin out over the last 3.5 s.
        const float fraction = f.strength - static_cast<float>(static_cast<std::int32_t>(f.strength));
        const float left = TimesExact(kInverse3500, f.timeToBurn - now);
        world.FxConstTime(fire, fraction < left ? fraction : left);
    }

    bool burning = false;
    if (now < f.timeToBurn) {
        const float x = world.cameraPosition.x - f.position.x;
        const float y = world.cameraPosition.y - f.position.y;
        burning = static_cast<float>(f.removalDistance) > std::sqrt(y * y + x * x);
    }
    if (burning || (f.flags & fire_flag::CreatedByScript) != 0) {
        const float colour = static_cast<float>(world.Rand() & 0x7F) * 0.001953125f;
        world.PointLight(f.position, 8.0f, colour);
        return;
    }
    if (f.strength <= 1.0f) {
        Extinguish(fire, world);
        return;
    }
    f.strength = f.strength - 1.0f;
    f.timeToBurn = now + 7000;
    CreateFxForStrength(fire, world);
}

void FireManager::Update(FireWorld& world) {
    for (std::int32_t fire = 0; fire < 60; ++fire) {
        if (fires[static_cast<std::size_t>(fire)].Active()) {
            ProcessFire(fire, world);
        }
    }
}

std::uint32_t FireManager::GetNumFiresInRange(const Vector3& position, float range) const {
    std::uint32_t count = 0;
    for (const Fire& f : fires) {
        if ((f.flags & 3) != fire_flag::Active) {
            continue;
        }
        const float x = f.position.x - position.x;
        const float y = f.position.y - position.y;
        if (std::sqrt(y * y + x * x) <= range) {
            ++count;
        }
    }
    return count;
}

std::uint32_t FireManager::GetNumOfFires() const {
    std::uint32_t count = 0;
    for (const Fire& f : fires) {
        count += f.Active() ? 1u : 0u;
    }
    return count;
}

void FireManager::UpdateCreepingFire(std::uint32_t frameCounter) {
    std::uint8_t& status = creepingStatus[((frameCounter & 0x1F) << 5) + ((frameCounter >> 5) & 0x1F)];
    if (status == 4) {
        status = 0;
    } else if (status > 4 && status <= 6) {
        --status;
    }
}

bool FireManager::TryToStartFireAtCoors(const Vector3& position, std::int8_t generations, bool, bool scriptFire,
                                        float zDistance, FireWorld& world) {
    const auto cellX = static_cast<std::uint32_t>(static_cast<std::int64_t>(position.x)) & 0x1F;
    const auto cellY = static_cast<std::uint32_t>(static_cast<std::int64_t>(position.y)) & 0x1F;
    std::uint8_t& status = creepingStatus[(cellX << 5) + cellY];
    if (status != 0) {
        return false;
    }
    // CFireManager::PlentyFiresAvailable (0x539340): six fires are free.
    std::int32_t free = 0;
    for (const Fire& f : fires) {
        if (!f.Active() && ++free >= 6) {
            break;
        }
    }
    if (free < 6) {
        return false;
    }
    float z{};
    if (!world.VerticalLine(position, position.z - zDistance, z)) {
        return false;
    }
    status = 6;
    const std::int32_t slot = StartFire({position.x, position.y, z}, 0.8f, true, -1, 20000, generations, !scriptFire, world);
    if (slot == -1) {
        return false;
    }
    Fire& f = fires[static_cast<std::size_t>(slot)];
    f.flags = static_cast<std::uint8_t>((f.flags & 0xED) | (scriptFire ? 2 : 0));
    return true;
}

void FireManager::SetPedsOnFire(float x, float y, float z, float radius, std::int32_t creator, FireWorld& world) {
    std::vector<std::int32_t> ids;
    world.Peds(ids);
    for (const std::int32_t id : ids) {
        FireEntity ped;
        if (!world.Read(id, ped) || ped.pedState == 0x37 || ped.inVehicle || ped.fire != -1 ||
            (ped.physicalFlags & 0x80000) != 0) {
            continue;
        }
        const Vector3& p = ped.matrix.position;
        if (!(Absolute(p.z - z) < 5.0f)) {
            continue;
        }
        const float reach = (id == creator ? 0.5f : 1.0f) * radius;
        if (!(Absolute(p.x - x) < reach) || !(Absolute(p.y - y) < reach)) {
            continue;
        }
        if ((ped.physicalFlags & 0x400000) != 0 && creator != -1) {
            // An invulnerable ped burns only from a player's fire.
            FireEntity source;
            if (!world.Read(creator, source) || source.type != 3 || !IsPlayer(source)) {
                continue;
            }
        }
        StartFire(id, creator, 0.8f, true, 7000, 2, world);
    }
}

void FireManager::SetCarsOnFire(const Vector3& position, float radius, std::int32_t creator, FireWorld& world) {
    std::vector<std::int32_t> ids;
    world.Vehicles(ids);
    for (const std::int32_t id : ids) {
        FireEntity vehicle;
        if (!world.Read(id, vehicle) || vehicle.status == 5 || vehicle.fire != -1 ||
            (vehicle.physicalFlags & 0x80000) != 0) {
            continue;
        }
        const Vector3& p = vehicle.matrix.position;
        if (Absolute(p.z - position.z) < 5.0f && Absolute(p.x - position.x) < radius &&
            Absolute(p.y - position.y) < radius) {
            StartFire(id, creator, 0.8f, true, 7000, 100, world);
        }
    }
}

void FireManager::SetWorldOnFire(const Vector3& position, float radius, std::int32_t, FireWorld& world) {
    if (world.TestSphereAgainstWorld(position, radius) && GetNumFiresInRange(position, 2.0f) == 0) {
        StartFire(position, 0.8f, true, -1, 7000, 100, true, world);
    }
}

float FireDamage(float timeStep, float multiplier) { return timeStep * multiplier * 500.0f * 0.001f; }

PlayerOnFireStep PlayerOnFire(PlayerOnFireTask& task, bool hasFire, bool swimming, bool focusPlayer,
                              bool playerFireProof, std::uint32_t now) {
    if (!task.timerStarted) {
        task.timerStart = now;
        task.timerInterval = 5000;
        task.timerStarted = true;
    }
    if (!hasFire) {
        return PlayerOnFireStep::Finished;
    }
    if (task.timerStarted) {
        if (task.timerStopped) {
            task.timerStart = now;
            task.timerStopped = false;
        }
        if (now >= task.timerStart + task.timerInterval) {
            return PlayerOnFireStep::Extinguish;
        }
    }
    if (swimming) {
        return PlayerOnFireStep::Extinguish;
    }
    if (focusPlayer && playerFireProof) {
        return PlayerOnFireStep::FireProof;
    }
    return PlayerOnFireStep::Burn;
}

bool PlayerOnFireBurnt(PlayerOnFireTask& task, bool healthZero, bool& say, bool& addDamageEvent) {
    say = false;
    addDamageEvent = false;
    if (!healthZero) {
        say = true;
        return false;
    }
    if (task.addedDamageEvent) {
        return true;
    }
    say = true;
    addDamageEvent = true;
    task.addedDamageEvent = true;
    return false;
}

// --- Script fires (docs/notes/odd-jobs.ru.md) --------------------------------------------------

std::int32_t FireManager::GetNextFreeFire(bool steal, FireWorld& world) {
    for (std::int32_t i = 0; i < 60; ++i) {
        if ((fires[static_cast<std::size_t>(i)].flags & (fire_flag::Active | fire_flag::CreatedByScript)) == 0) {
            return i;
        }
    }
    if (!steal) {
        return -1;
    }
    for (std::int32_t i = 0; i < 60; ++i) {
        Fire& f = fires[static_cast<std::size_t>(i)];
        if ((f.flags & fire_flag::CreatedByScript) == 0 || (f.flags & fire_flag::FirstGeneration) == 0) {
            // The inlined CFire::Extinguish after the script flag is cleared.
            f.flags &= static_cast<std::uint8_t>(~fire_flag::CreatedByScript);
            Extinguish(i, world);
            return i;
        }
    }
    return -1;
}

std::int32_t FireManager::StartScriptFire(const Vector3& position, std::int32_t target, std::int8_t generations,
                                          std::int32_t strength, FireWorld& world) {
    FireEntity entity;
    const bool hasTarget = target != -1 && world.Read(target, entity);
    if (hasTarget && (entity.type == 3 || entity.type == 2)) {
        // The target's own fire stops being a script fire and goes out.
        if (entity.fire != -1) {
            fires[static_cast<std::size_t>(entity.fire)].flags &= static_cast<std::uint8_t>(~fire_flag::CreatedByScript);
            Extinguish(entity.fire, world);
        }
        // An automobile whose engine burns (status 225 and above) is set back to 215.
        if (entity.type == 2 && entity.vehicleType == 0 && entity.engineStatus >= 225) {
            world.SetEngineStatus(target, 215);
        }
    }
    const std::int32_t slot = GetNextFreeFire(true, world);
    if (slot < 0) {
        return -1;
    }
    Fire& f = fires[static_cast<std::size_t>(slot)];
    // Active, created by script, makes noise, first generation; not being extinguished.
    f.flags = static_cast<std::uint8_t>(((f.flags | 0x07) & 0xF7) | fire_flag::FirstGeneration);
    f.position = position;
    const std::int32_t allowed = generations < maxGenerationsAllowed ? generations : maxGenerationsAllowed;
    f.numGenerationsAllowed = static_cast<std::int8_t>(allowed);
    f.entityOnFire = hasTarget ? target : -1;
    f.entityStartedFire = -1;
    f.strength = static_cast<float>(strength);
    // The time to burn is not set: a script fire burns until it is put out or removed.
    if (!hasTarget) {
        CreateFxForStrengthAt(slot, position, world);
    } else if (entity.type == 3 || entity.type == 2) {
        world.SetEntityFire(target, slot);
        CreateFxForStrengthAt(slot, entity.matrix.position, world);
    }
    return slot;
}

std::int32_t FireManager::NewScriptHandle(std::int32_t fire) {
    std::int16_t& id = fires[static_cast<std::size_t>(fire)].scriptReferenceIndex;
    const auto current = static_cast<std::uint16_t>(id);
    id = static_cast<std::int16_t>(current < 0xFFFE ? current + 1 : 1);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(id)) << 16 |
                                     static_cast<std::uint32_t>(fire));
}

std::int32_t FireManager::IndexOfScriptHandle(std::int32_t handle) const {
    if (handle == -1) {
        return -1;
    }
    const auto bits = static_cast<std::uint32_t>(handle);
    const std::uint32_t index = bits & 0xFFFF;
    if (index >= 60) {
        return -1; // the executable reads past gFireManager here
    }
    const Fire& f = fires[index];
    return (bits >> 16) == static_cast<std::uint16_t>(f.scriptReferenceIndex) && (f.flags & fire_flag::CreatedByScript) != 0
        ? static_cast<std::int32_t>(index)
        : -1;
}

bool FireManager::IsScriptFireExtinguished(std::int32_t fire) const {
    return !fires[static_cast<std::size_t>(fire)].Active();
}

void FireManager::RemoveScriptFire(std::int32_t fire, FireWorld& world) {
    Fire& f = fires[static_cast<std::size_t>(fire)];
    if ((f.flags & fire_flag::CreatedByScript) != 0) {
        f.flags &= static_cast<std::uint8_t>(~fire_flag::CreatedByScript);
        Extinguish(fire, world);
    }
}

void FireManager::RemoveAllScriptFires(FireWorld& world) {
    for (std::int32_t i = 0; i < 60; ++i) {
        RemoveScriptFire(i, world);
    }
}

void FireManager::ClearAllScriptFireFlags() {
    for (Fire& f : fires) {
        f.flags &= static_cast<std::uint8_t>(~fire_flag::CreatedByScript);
    }
}

Vector3 FireManager::GetScriptFireCoords(std::int32_t fire) const {
    return fires[static_cast<std::size_t>(fire)].position;
}

}
