#include "AudioEngine.h"
#include "AudioJackExplosion.h"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

// Headless checks of the car jack, car door and explosion sounds (docs/notes/audio-jack-explosion.ru.md):
// CAutomobile::OpenDoor's event choice, and with a game folder the whole path through the engine
// on the player's banks. The executable comparison is jack_explosion_audio_comparison.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

void DoorEvents() {
    using namespace sa::audio_event;
    // 0x6A6AE0: a closed door that moves opens, an open door given ratio 0 closes.
    Check(sa::CarOpenDoorAudioEvent(2, true, false, 0.1f, true) == kCarBonnetOpen + 2, "front left opens");
    Check(sa::CarOpenDoorAudioEvent(3, true, false, 1.0f, true) == 0x51, "front right opens (0x51)");
    Check(sa::CarOpenDoorAudioEvent(2, true, true, 0.0f, true) == 0, "a closed door that stays closed is silent");
    Check(sa::CarOpenDoorAudioEvent(2, false, false, 0.5f, true) == 0, "an open door moving is silent");
    Check(sa::CarOpenDoorAudioEvent(2, false, true, 0.0f, true) == kCarBonnetClose + 2, "front left closes (0x56)");
    Check(sa::CarOpenDoorAudioEvent(3, false, true, -0.0f, true) == 0x57, "-0 closes as 0 does");
    Check(sa::CarOpenDoorAudioEvent(2, true, false, 0.3f, false) == 0, "no sound when the caller asks for none");
    Check(sa::CarOpenDoorAudioEvent(2, false, true, 0.0f, false) == 0, "no close sound when the caller asks for none");
}

struct Ped final : sa::AudioPedSource {
    sa::AudioPedState state;
    sa::AudioPedState AudioState() const override { return state; }
};

std::int32_t SoundsOf(const sa::AudioEngine& engine, const sa::AudioEntity* entity, float speed = -1.f) {
    std::int32_t count = 0;
    for (const sa::AudioSound& s : const_cast<sa::AudioEngine&>(engine).Sounds().Sounds()) {
        if (s.inUse && s.entity == entity && (speed < 0.f || s.speed == speed)) {
            ++count;
        }
    }
    return count;
}

void GameChecks(const std::string& dir) {
    sa::StdAudioFileSystem fs(dir);
    sa::CrtRandom random(11);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    sa::AudioFrameInputs in;
    in.clock.timeMs = 1000;
    in.listener.hasPlayer = true;
    std::uint64_t realTime = 100000;
    std::vector<float> mix;
    engine.Hardware().SetRealTimeSource([&] { return realTime; });
    const auto step = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            in.clock.frameCounter++;
            in.clock.timeMs += 33;
            realTime += 33;
            engine.Service(in);
            mix.assign(1600 * 2, 0.f);
            engine.Hardware().Mix(mix.data(), 1600, 48000);
        }
    };
    step(30);
    Check(engine.InitialisePostLoading(), "resident banks load");
    step(5);
    Check(engine.Hardware().IsSoundBankLoaded(52, sa::audio_slot::kExplosions), "explosion bank loaded at start-up");
    Check(engine.Hardware().IsSoundBankLoaded(27, sa::audio_slot::kBulletHits), "bullet hit bank loaded after loading");

    // A ped pulled out through the driver's door: punch and hit 500 ms later, the fall at 2133 ms.
    Ped ped;
    ped.state.position = {3.f, 0.f, 0.f};
    sa::AudioPedEntity victim;
    victim.Initialise(engine, &ped);
    const std::int32_t event = sa::CarSlowBeDraggedOutAudioEvent(0, 10);
    Check(event == sa::audio_event::kPedJackedCarPunch, "group 0, door 10: AE_PED_JACKED_CAR_PUNCH");
    victim.AddAudioEvent(event, 0.f, 1.f);
    Check(victim.LastJackedSounds() == 3, "three jack sounds");
    Check(SoundsOf(engine, &victim) == 3 && SoundsOf(engine, &victim, 0.f) == 3, "all three start silent");
    step(14); // 462 ms
    Check(SoundsOf(engine, &victim, 1.f) == 0, "nothing before 500 ms");
    step(2); // 528 ms
    Check(SoundsOf(engine, &victim, 1.f) >= 2, "punch and hit after 500 ms");
    step(50); // 2178 ms
    Check(SoundsOf(engine, &victim, 0.f) == 0, "the fall after 2133 ms");
    victim.Terminate();
    Check(SoundsOf(engine, &victim) == 0, "Terminate cancels the ped's sounds");

    // A door of an Infernus (door type 2).
    sa::AudioVehicleEntity car;
    car.Initialise(engine, 411);
    Check(car.AddAudioEvent(sa::audio_event::kCarBonnetOpen + 2) == 1, "the driver's door opens with a sound");
    Check(car.AddAudioEvent(sa::audio_event::kCarBonnetClose + 2) == 1, "and closes with one");
    Check(car.AddAudioEvent(0x5A) == -1, "events past the doors are not ported");
    car.Terminate();

    // An explosion 20 m away: five sounds, the two in front of the listener fade.
    sa::AudioExplosionEntity& explosion = engine.Explosion();
    const sa::AudioEventPlan plan = explosion.AddAudioEvent(sa::audio_event::kExplosion, {20.f, 0.f, 0.f}, 0.f);
    Check(plan.sounds.size() == 5 && plan.loads.empty(), "five explosion sounds");
    Check(SoundsOf(engine, &explosion) == 5, "all five requested");
    float before = 0.f;
    for (const sa::AudioSound& s : engine.Sounds().Sounds()) {
        if (s.inUse && s.entity == &explosion && s.Has(sa::kSoundFrontEnd)) {
            before = s.volume;
        }
    }
    step(10);
    float after = before;
    for (const sa::AudioSound& s : engine.Sounds().Sounds()) {
        if (s.inUse && s.entity == &explosion && s.Has(sa::kSoundFrontEnd)) {
            after = s.volume;
        }
    }
    Check(after < before, "the front sounds lose volume while they play");
    engine.Shutdown();
}

}

int main(int argc, char** argv) {
    DoorEvents();
    if (argc > 1) {
        GameChecks(argv[1]);
    }
    std::cout << (failures ? "FAILED" : "passed") << ", " << failures << " failures\n";
    return failures ? 1 : 0;
}
