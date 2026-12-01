// Behaviour of the snapshot pickups (PICKUP_SNAPSHOT, model camerapickup) in the CPickups port:
// CPickups::DoPickUpEffects (0x455720) draws the object only through the camera and registers a
// corona outside it at night; CPickups::PictureTaken (0x456A70) collects the nearest snapshot the
// camera sees. docs/notes/snapshots.ru.md.
#include "Pickups.h"

#include <cmath>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

class FixedRand final : public sa::PickupWorld {
public:
    std::int32_t value{};
    std::int32_t Rand() override { return value; }
};

class Stats final : public sa::PickupStats {
public:
    std::map<std::int32_t, float> values;
    void IncrementStat(std::int32_t stat, float value) override { values[stat] += value; }
    float GetStatValue(std::int32_t stat) override { return values[stat]; }
};

int Snapshot(sa::Pickups& pool, const sa::WeaponInfoTable& table, FixedRand& world, sa::Vector3 at) {
    const std::int32_t handle =
        pool.GenerateNewOne(table, sa::PickupFrame{}, world, at, pool.models.camera, sa::pickup_type::Snapshot, 0);
    return sa::Pickups::ActualIndex(pool.pickups, handle);
}

// A camera at the origin that sees everything in front (y > 0).
sa::PictureCamera Camera(float fov) {
    sa::PictureCamera camera;
    camera.fov = fov;
    camera.sphereVisible = [](const sa::Vector3& p, float radius) { return p.y + radius > 0.0f; };
    return camera;
}

const sa::PickupEvent* Find(const std::vector<sa::PickupEvent>& events, sa::PickupEventKind kind) {
    for (const sa::PickupEvent& e : events) {
        if (e.kind == kind) { return &e; }
    }
    return nullptr;
}

void Visibility(const sa::WeaponInfoTable& table) {
    sa::Pickups pool;
    pool.Init();
    FixedRand world;
    const int index = Snapshot(pool, table, world, {1.0f, 2.0f, 3.0f});
    Check(index >= 0 && pool.objects[index].present, "the snapshot has an object");
    // CPickup::Update never collects a camera pickup by walking into it.
    sa::PickupEffectsFrame effects;
    sa::PickupCorona corona;

    effects.activeCameraMode = 4; // MODE_FOLLOWPED, noon
    Check(!pool.DoPickUpEffects(index, table, sa::PickupFrame{}, effects, world, corona), "no corona by day");
    Check((pool.objects[index].objectFlags & sa::pickup_object_flag::DoNotRender) != 0, "hidden outside the camera");

    effects.activeCameraMode = 46; // MODE_CAMERA
    effects.clockHours = 2;
    Check(!pool.DoPickUpEffects(index, table, sa::PickupFrame{}, effects, world, corona), "no corona through the camera");
    Check((pool.objects[index].objectFlags & sa::pickup_object_flag::DoNotRender) == 0, "drawn through the camera");

    // Night, outside the camera: hidden with a corona. rand 0 -> red 100, green/blue (int)(100 * 0.7f)
    // rounded to float first: 70, not 69.
    effects.activeCameraMode = 4;
    effects.timeInMilliseconds = 0;
    world.value = 0;
    Check(pool.DoPickUpEffects(index, table, sa::PickupFrame{}, effects, world, corona), "corona at 2 o'clock");
    Check((pool.objects[index].objectFlags & sa::pickup_object_flag::DoNotRender) != 0, "hidden at night too");
    Check(corona.red == 100 && corona.green == 70 && corona.blue == 70, "corona colour at rand 0");
    Check(corona.size == 1.7f * 3.7f, "corona size at time 0");
    Check(corona.position.x == 1.0f && corona.position.y == 2.0f && corona.position.z == 3.0f, "corona position");
    // rand 32767 -> (int)(32767 / 32768 * -50) = -49: red 149, green (int)(149 * 0.7f) = 104.
    world.value = 0x7FFF;
    effects.timeInMilliseconds = 0x2000 + 2048; // the phase wraps at 0x2000
    pool.DoPickUpEffects(index, table, sa::PickupFrame{}, effects, world, corona);
    Check(corona.red == 149 && corona.green == 104, "corona colour at rand 32767");
    const float angle = 2048.0f * 0.0007666015881113708f;
    Check(corona.size == (static_cast<float>(std::sin(static_cast<double>(angle))) + 1.7f) * 3.7f, "corona pulse");
    // Hour 5 without vision: no corona; night vision brings it back.
    effects.clockHours = 5;
    Check(!pool.DoPickUpEffects(index, table, sa::PickupFrame{}, effects, world, corona), "no corona at 5 o'clock");
    effects.visionFxActive = true;
    Check(pool.DoPickUpEffects(index, table, sa::PickupFrame{}, effects, world, corona), "corona with vision FX");

    // Another pickup follows PickUpShouldBeInvisible: a health pickup is drawn in any mode,
    // hidden during a cutscene.
    const std::int32_t health = sa::Pickups::ActualIndex(pool.pickups,
        pool.GenerateNewOne(table, sa::PickupFrame{}, world, {5.0f, 5.0f, 5.0f}, pool.models.health,
                            sa::pickup_type::OnStreet, 0));
    effects = {};
    Check(!pool.DoPickUpEffects(health, table, sa::PickupFrame{}, effects, world, corona) &&
              (pool.objects[health].objectFlags & sa::pickup_object_flag::DoNotRender) == 0,
          "health drawn");
    sa::PickupFrame cutscene;
    cutscene.cutsceneRunning = true;
    pool.DoPickUpEffects(health, table, cutscene, effects, world, corona);
    Check((pool.objects[health].objectFlags & sa::pickup_object_flag::DoNotRender) != 0, "health hidden in a cutscene");
}

void Photograph(const sa::WeaponInfoTable& table) {
    sa::Pickups pool;
    pool.Init();
    FixedRand world;
    Stats stats;
    stats.values[0xE8] = 3.0f; // three snapshots created by 0958
    // The nearer one first in the pool, so that the last one seen does not win by accident.
    const int near = Snapshot(pool, table, world, {0.0f, 10.0f, 0.0f});
    const int far = Snapshot(pool, table, world, {0.0f, 20.0f, 0.0f});
    const int behind = Snapshot(pool, table, world, {0.0f, -5.0f, 0.0f});
    std::int32_t money = 0;
    std::vector<sa::PickupEvent> events;

    // FOV 70: reach 20 * 90 / 70 = 25.7 m. The nearest seen snapshot is taken, not the one behind.
    Check(pool.PictureTaken(Camera(70.0f), money, stats, events) == near, "the nearest snapshot in view");
    Check(pool.pickups[near].type == sa::pickup_type::None && (pool.pickups[near].flags & sa::pickup_flag::Disabled),
          "the taken snapshot is gone");
    Check(!pool.objects[near].present, "its object removed");
    Check(money == 100, "100 dollars for a snapshot");
    Check(stats.values[0xE7] == 1.0f, "STAT_SNAPSHOTS_TAKEN counted");
    const sa::PickupEvent* message = Find(events, sa::PickupEventKind::GarageMessage);
    Check(message && std::string(message->text) == "SN_ONE" && message->a == 1 && message->b == 3, "SN_ONE 1 of 3");
    const sa::PickupEvent* audio = Find(events, sa::PickupEventKind::Audio);
    Check(audio && audio->a == sa::pickup_audio::Snapshot, "the snapshot sound");
    const sa::PickupEvent* blip = Find(events, sa::PickupEventKind::ClearBlip);
    Check(blip && blip->a == pool.UniqueIndex(near), "its blip cleared");

    // Zoomed in (FOV 90 -> reach 20 m): the one at exactly 20 m is out (reach must be greater).
    events.clear();
    Check(pool.PictureTaken(Camera(90.0f), money, stats, events) == -1 && events.empty(), "20 m at FOV 90 is too far");
    // FOV 60 -> reach 30 m: taken.
    Check(pool.PictureTaken(Camera(60.0f), money, stats, events) == far, "20 m at FOV 60");
    Check(money == 200, "200 dollars after two");

    // A snapshot outside the view is not taken; with the mirror seeing it, it is.
    events.clear();
    Check(pool.PictureTaken(Camera(70.0f), money, stats, events) == -1, "nothing behind the camera");
    sa::PictureCamera mirror = Camera(70.0f);
    mirror.mirrorSphereVisible = [](const sa::Vector3& p, float) { return p.y < 0.0f; };
    Check(pool.PictureTaken(mirror, money, stats, events) == behind, "the mirror's view");
    message = Find(events, sa::PickupEventKind::GarageMessage);
    Check(message && std::string(message->text) == "SN_ALL" && message->a == -1, "SN_ALL for the last one");
    Check(money == 300 + 100000, "the 100 000 reward for all");
    Check(stats.values[0xE7] == 3.0f, "three taken");
}

}

int main() {
    const sa::WeaponInfoTable table; // no weapon.dat: the snapshot code reads no weapon
    Visibility(table);
    Photograph(table);
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "snapshots_behavior: ok\n";
    return 0;
}
