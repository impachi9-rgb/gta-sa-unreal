#include "AudioEngine.h"
#include "AudioEntities.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

// Headless checks of the jetpack's three loops on CJ's CAEPedAudioEntity (docs/notes/jetpack.ru.md):
// TurnOnJetPack (0x4E28A0), UpdateJetPack (0x4E0EE0), UpdateParameters (0x4E1180) and
// TurnOffJetPack (0x4E2A70) through the engine on the player's banks. The volume and speed
// formulas themselves are compared with the executable by jetpack_comparison.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

struct Ped final : sa::AudioPedSource {
    sa::AudioPedState state;
    sa::AudioPedState AudioState() const override { return state; }
};

std::vector<const sa::AudioSound*> SoundsOf(const sa::AudioEngine& engine, const sa::AudioEntity* entity) {
    std::vector<const sa::AudioSound*> out;
    for (const sa::AudioSound& s : const_cast<sa::AudioEngine&>(engine).Sounds().Sounds()) {
        if (s.inUse && s.entity == entity) {
            out.push_back(&s);
        }
    }
    return out;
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

    Ped ped;
    ped.state.position = {2.f, 1.f, 0.f};
    sa::AudioPedEntity cj;
    cj.Initialise(engine, &ped);

    cj.UpdateJetPack(1.f, 0.f);
    Check(SoundsOf(engine, &cj).empty(), "UpdateJetPack before TurnOnJetPack plays nothing");

    cj.TurnOnJetPack();
    const auto on = SoundsOf(engine, &cj);
    Check(on.size() == 3 && cj.JetPackSounds() == 3, "TurnOnJetPack requests three sounds");
    const std::int16_t slots[3] = {sa::audio_slot::kVehicleGen, sa::audio_slot::kWeaponGen, sa::audio_slot::kFrontendGame};
    const std::int16_t ids[3] = {26, 10, 0};
    for (int i = 0; i < 3 && on.size() == 3; ++i) {
        bool found = false;
        for (const sa::AudioSound* s : on) {
            found |= s->bankSlot == slots[i] && s->soundId == ids[i] && s->volume == -100.f &&
                     s->flags == sa::kSoundRequestUpdates && s->currPos.x == 2.f;
        }
        Check(found, "slot 19/26, 5/10, 0/0 at the ped, volume -100, SOUND_REQUEST_UPDATES");
    }
    Check(cj.JetPack().volume1 == -100.f && cj.JetPack().volume2 == -100.f && cj.JetPack().volume3 == 2.f &&
              cj.JetPack().speedMult == 0.4f,
          "TurnOnJetPack's starting volumes (0x8AE5F0..0x8AE618)");
    cj.TurnOnJetPack();
    Check(SoundsOf(engine, &cj).size() == 3, "a second TurnOnJetPack requests nothing");

    // Full thrust for a step: the volumes the parameter block computed land in the sounds.
    cj.UpdateJetPack(1.f, 0.5f);
    const sa::JetPackAudio& a = cj.JetPack();
    Check(a.volume1 == -85.f && a.speedMult == 0.431f, "thrust raises volume 1 by 15 and the speed by 0.031");
    for (const sa::AudioSound* s : SoundsOf(engine, &cj)) {
        const int i = s->bankSlot == slots[0] ? 0 : s->bankSlot == slots[1] ? 1 : 2;
        Check(s->volume == a.soundVolume[i] && s->speed == a.soundSpeed[i], "UpdateJetPack writes volume and speed");
    }

    // The loops follow the ped.
    ped.state.position = {10.f, -4.f, 7.f};
    step(2);
    for (const sa::AudioSound* s : SoundsOf(engine, &cj)) {
        Check(s->currPos.x == 10.f && s->currPos.y == -4.f && s->currPos.z == 7.f, "UpdateParameters moves the loops to the ped");
    }

    cj.TurnOffJetPack();
    Check(SoundsOf(engine, &cj).empty() && cj.JetPackSounds() == 0 && !cj.JetPack().playing,
          "TurnOffJetPack stops and forgets the three loops");
    step(2);
    cj.TurnOnJetPack();
    Check(SoundsOf(engine, &cj).size() == 3, "the jetpack can be turned on again");
    cj.Terminate();
    Check(SoundsOf(engine, &cj).empty(), "Terminate cancels the loops");
    engine.Shutdown();
}

}

int main(int argc, char** argv) {
    if (argc > 1) {
        GameChecks(argv[1]);
    } else {
        std::cout << "SKIP: no game folder\n";
        return 0;
    }
    std::cout << (failures ? "FAILED" : "passed") << ", " << failures << " failures\n";
    return failures ? 1 : 0;
}
