// Behaviour of the blood (Blood.h, docs/notes/blood.ru.md) without the executable: Fx_c::AddBlood's
// range, rand use and stains, CShadows' permanent and static shadows, CTaskSimpleDead's pool.
#include "Blood.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct Rand {
    int calls = 0;
    std::int32_t value = 1234;
    std::int32_t operator()() {
        ++calls;
        return value;
    }
};

}

int main() {
    using namespace sa;
    {
        // Farther than 25 m from the camera: nothing, no rand.
        Rand rand;
        BloodState state;
        PermanentShadows shadows;
        BloodWorld world;
        world.rand = [&] { return rand(); };
        world.shadows = &shadows;
        world.camera = {0.f, 0.f, 0.f};
        AddBlood(state, {30.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 8, 1.f, world);
        Check(rand.calls == 0 && state.bloodPoolsCount == 0, "far blood takes no rand");
        world.blood = false;
        AddBlood(state, {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, 8, 1.f, world);
        Check(rand.calls == 0, "no blood when CLocalisation::Blood is off");
    }
    {
        // Near: four rands a particle, one in AddParticle, two for the stain's place; the second
        // and fifth call of eight leave a stain (one more rand for its life).
        Rand rand;
        BloodState state;
        PermanentShadows shadows;
        BloodWorld world;
        world.rand = [&] { return rand(); };
        world.shadows = &shadows;
        world.timeInMilliseconds = 1000;
        AddBlood(state, {1.f, 2.f, 3.f}, {0.f, 1.f, 0.f}, 3, 1.f, world);
        Check(rand.calls == 3 * 5 + 2, "rands of a call without a stain");
        Check(shadows.shadows[0].type == shadow_type::None, "first call leaves no stain");
        AddBlood(state, {1.f, 2.f, 3.f}, {0.f, 1.f, 0.f}, 0, 1.f, world);
        const PermanentShadow& s = shadows.shadows[0];
        Check(s.type == shadow_type::Default && s.texture == shadow_texture::BloodPool, "second call leaves a stain");
        Check(s.lifeTime == (1234u & 0xFFFu) + 8000u && std::fabs(s.frontX - 0.2f) < 1e-6f && s.sideY == -s.frontX,
              "the second call's stain is 0.2 m and lives 8 s and more");
        // 1234 % 10000 * 0.0001 * 0.2 - 0.1 = -0.07532 either way; half a metre along y; 1 m up.
        Check(std::fabs(s.position.x - (1.f - 0.07532f)) < 1e-4f && std::fabs(s.position.y - (2.5f - 0.07532f)) < 1e-4f &&
                  std::fabs(s.position.z - 4.f) < 1e-6f,
              "the stain's place");
        Check(s.red == 200 && s.green == 0 && s.intensity == 255 && s.creationTime == 1000, "the stain's colour");
        AddBlood(state, {}, {}, 0, 1.f, world);
        AddBlood(state, {}, {}, 0, 1.f, world);
        Check(shadows.shadows[1].type == shadow_type::None, "calls 3 and 4 leave none");
        AddBlood(state, {}, {}, 0, 1.f, world);
        Check(shadows.shadows[1].type == shadow_type::Default && std::fabs(shadows.shadows[1].frontX - 0.1f) < 1e-6f &&
                  shadows.shadows[1].lifeTime == (1234u & 0xFFFu) + 2000u,
              "the fifth call's stain is 0.1 m and lives 2 s and more");
    }
    {
        // A full list replaces the oldest small stain; large ones stay.
        PermanentShadows shadows;
        for (int i = 0; i < PermanentShadows::kCount; ++i) {
            const float size = i == 7 || i == 9 ? 0.3f : 0.6f;
            shadows.Add(1, 1, {}, size, 0.f, 0.f, -size, 255, 200, 0, 0, 4.f, 1000, 1.f, 100u + i);
        }
        shadows.Add(1, 1, {5.f, 0.f, 0.f}, 0.1f, 0.f, 0.f, -0.1f, 255, 200, 0, 0, 4.f, 1000, 1.f, 500u);
        Check(shadows.shadows[7].position.x == 5.f, "the oldest small stain is replaced");
        shadows.Add(1, 1, {6.f, 0.f, 0.f}, 0.1f, 0.f, 0.f, -0.1f, 255, 200, 0, 0, 4.f, 1000, 1.f, 600u);
        Check(shadows.shadows[9].position.x == 6.f, "then the next oldest small one");
        shadows.Add(1, 1, {7.f, 0.f, 0.f}, 0.1f, 0.f, 0.f, -0.1f, 255, 200, 0, 0, 4.f, 1000, 1.f, 700u);
        Check(shadows.shadows[7].position.x == 7.f, "the stains just added are small too");
    }
    {
        // The last quarter of the life fades; past the life the stain is freed; a stain that
        // lies on nothing is freed at once.
        PermanentShadows shadows;
        StaticShadows stored;
        shadows.Add(1, 1, {1.f, 1.f, 0.f}, 0.75f, 0.f, 0.f, -0.75f, 255, 200, 0, 0, 4.f, 40000, 1.f, 0u);
        shadows.Update(29999, {}, stored);
        Check(stored.slots[0].used && stored.slots[0].shadow.intensity == 255 && stored.slots[0].shadow.red == 200,
              "full colour before three quarters");
        stored.Update(29999);
        shadows.Update(35000, {}, stored);
        // 1 - 5000 / 10000 = 0.5.
        Check(stored.slots[0].shadow.intensity == 127 && stored.slots[0].shadow.red == 100, "half way through the fade");
        shadows.Update(40000, {}, stored);
        Check(shadows.shadows[0].type == shadow_type::None, "freed at the end of the life");
        stored.Update(40000);
        stored.Update(40001);
        Check(!stored.slots[0].used, "the static shadow goes when nothing stores it");
        stored.generatePolys = [](std::int32_t, const StaticShadowStore&) { return false; };
        shadows.Add(1, 1, {1.f, 1.f, 0.f}, 0.75f, 0.f, 0.f, -0.75f, 255, 200, 0, 0, 4.f, 40000, 1.f, 50000u);
        shadows.Update(50001, {}, stored);
        Check(shadows.shadows[0].type == shadow_type::None, "a stain on nothing is freed");
        // Past 40 m nothing is stored and the stain lives on.
        stored.generatePolys = nullptr;
        shadows.Add(1, 1, {100.f, 0.f, 0.f}, 0.75f, 0.f, 0.f, -0.75f, 255, 200, 0, 0, 4.f, 40000, 1.f, 50000u);
        shadows.Update(50001, {}, stored);
        Check(shadows.shadows[0].type == shadow_type::Default && !stored.slots[0].used, "out of range stays");
        // Between 30 and 40 m it fades with the distance: at 35 m, 1 - 5 * 0.1 = 0.5.
        StaticShadowStore far;
        far.position = {35.f, 0.f, 0.f};
        far.drawDistance = 40.f;
        far.intensity = 200;
        far.red = 200;
        Check(FadeStaticShadow(far, {}) && far.intensity == 100 && far.red == 100, "the distance fade");
    }
    {
        // The pool under a dead ped.
        PermanentShadows shadows;
        StaticShadows stored;
        DeadPedBlood task;
        task.deathTime = 1000;
        const auto noWater = [](const Vector3&, float&) { return false; };
        ProcessDeadPedBlood(task, 7, {}, 3000, 2967, true, noWater, shadows, {}, stored);
        Check(!stored.slots[0].used, "nothing for two seconds");
        ProcessDeadPedBlood(task, 7, {}, 3033, 3000, true, noWater, shadows, {}, stored);
        Check(stored.slots[0].used && std::fabs(stored.slots[0].shadow.frontX - 33.f * 0.00015f) < 1e-7f &&
                  stored.slots[0].shadow.temporary == false,
              "the pool starts growing");
        ProcessDeadPedBlood(task, 7, {}, 6000, 5967, true, noWater, shadows, {}, stored);
        Check(std::fabs(stored.slots[0].shadow.frontX - 3000.f * 0.00015f) < 1e-6f, "the pool grows in its slot");
        Check(!stored.slots[1].used, "one slot for the growing pool");
        ProcessDeadPedBlood(task, 7, {}, 8000, 7967, true, noWater, shadows, {}, stored);
        Check(task.poolDone && shadows.shadows[0].type == shadow_type::Default && shadows.shadows[0].lifeTime == 40000 &&
                  shadows.shadows[0].frontX > 0.75f,
              "after five seconds a permanent pool");
        DeadPedBlood wet;
        wet.deathTime = 0;
        const auto water = [](const Vector3&, float& level) {
            level = 5.f;
            return true;
        };
        PermanentShadows shadows2;
        StaticShadows stored2;
        ProcessDeadPedBlood(wet, 8, {0.f, 0.f, 1.f}, 2010, 1977, true, water, shadows2, {}, stored2);
        Check(wet.poolDone && !stored2.slots[0].used, "no pool under water");
        DeadPedBlood late;
        late.deathTime = 0;
        ProcessDeadPedBlood(late, 9, {0.f, 0.f, 1.f}, 2100, 2067, true, water, shadows2, {}, stored2);
        Check(!late.poolDone && stored2.slots[0].used, "the water is asked on the first frame only");
    }
    {
        // CTaskSimpleDead's body: a body on the ground loses its collision and stays still.
        PedPhysicsState ped;
        ped.entityFlags = PedEntityFlag::kUsesCollision;
        ped.pedFlags[0] = PedFlag::kIsStanding;
        ped.moveSpeed = {0.1f, 0.f, -0.2f};
        ped.health = 5.f;
        DeadPedBlood task;
        ProcessDeadPedBody(task, ped, false);
        Check(ped.pedState == 0x37 && ped.health == 0.f && !task.firstFrame, "PEDSTATE_DEAD on the first frame");
        Check((ped.entityFlags & PedEntityFlag::kUsesCollision) == 0, "the body loses its collision");
        Check(ped.moveSpeed.x == 0.f && ped.moveSpeed.z == 0.f, "the body does not move");
        // On a vehicle or as a player's target it keeps its collision.
        PedPhysicsState onCar;
        onCar.entityFlags = PedEntityFlag::kUsesCollision;
        onCar.pedFlags[0] = PedFlag::kIsStanding;
        onCar.standingOnEntity = 3;
        DeadPedBlood carTask;
        ProcessDeadPedBody(carTask, onCar, false);
        Check((onCar.entityFlags & PedEntityFlag::kUsesCollision) != 0, "a body on a vehicle keeps its collision");
        PedPhysicsState targeted;
        targeted.entityFlags = PedEntityFlag::kUsesCollision;
        DeadPedBlood targetTask;
        ProcessDeadPedBody(targetTask, targeted, true);
        Check((targeted.entityFlags & PedEntityFlag::kUsesCollision) != 0, "a targeted body keeps its collision");
        // In the air it keeps it until it lands.
        PedPhysicsState falling;
        falling.entityFlags = PedEntityFlag::kUsesCollision;
        DeadPedBlood fallTask;
        fallTask.firstFrame = false;
        ProcessDeadPedBody(fallTask, falling, false);
        Check((falling.entityFlags & PedEntityFlag::kUsesCollision) != 0, "a falling body keeps its collision");
        falling.pedFlags[0] = PedFlag::kIsStanding;
        ProcessDeadPedBody(fallTask, falling, false);
        Check((falling.entityFlags & PedEntityFlag::kUsesCollision) == 0, "and loses it once it lies");
    }
    if (failures == 0) {
        std::printf("blood behaviour: all checks passed\n");
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
