#include "AudioEngine.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

void PiecewiseChecks() {
    constexpr float still[3][2] = {{0.f, 0.f}, {0.3f, 0.4f}, {1.0001f, 0.5f}};
    Check(sa::AudioPiecewiseLinear(-1.f, 3, still) == 0.f, "below the first point: its value");
    Check(sa::AudioPiecewiseLinear(0.f, 3, still) == 0.f, "at the first point: its value");
    Check(std::fabs(sa::AudioPiecewiseLinear(0.15f, 3, still) - 0.2f) < 1e-6f, "halfway up the first segment");
    Check(sa::AudioPiecewiseLinear(0.3f, 3, still) == 0.4f, "at an inner point: its value");
    Check(sa::AudioPiecewiseLinear(2.f, 3, still) == 0.5f, "past the last point: its value");
}

struct Frames {
    sa::AudioEngine& engine;
    sa::AudioFrameInputs in;
    std::uint64_t realTime{100000};
    std::vector<float> out = std::vector<float>(1600 * 2);

    double Step(const sa::AudioWeatherInputs& weather, int count = 1) {
        double energy = 0;
        for (int i = 0; i < count; ++i) {
            in.clock.frameCounter++;
            in.clock.timeMs += 33;
            in.clock.timeMsPauseMode += 33;
            realTime += 33;
            engine.Weather().Service(weather);
            engine.Service(in);
            std::fill(out.begin(), out.end(), 0.f);
            engine.Hardware().Mix(out.data(), 1600, 48000);
            for (float v : out) {
                energy += static_cast<double>(v) * v;
            }
        }
        return energy;
    }
};

void GameChecks(const std::string& dir) {
    sa::StdAudioFileSystem fs(dir);
    sa::CrtRandom random(5);
    sa::AudioEngine engine;
    std::string error;
    Check(engine.Initialise(fs, random, &error, false), error.c_str());
    Frames f{engine};
    f.in.clock.timeMs = 1000;
    f.in.listener.hasPlayer = true;
    engine.Hardware().SetRealTimeSource([&] { return f.realTime; });
    sa::AudioWeatherInputs dry;
    dry.cameraZ = 20.f;
    f.Step(dry, 30);
    Check(engine.InitialisePostLoading(), "resident banks load");

    // Outdoors the city noise bed and the two wind loops always run.
    f.Step(dry, 60);
    sa::AudioSoundManager& sm = engine.Sounds();
    const sa::AudioEntity* weather = &engine.Weather();
    // AreSoundsOfThisEventPlayingForThisEntity: 2 when one of them plays physically.
    Check(sm.AreSoundsOfThisEventPlayingForThisEntity(3, weather) == 2, "the city noise plays");
    Check(sm.AreSoundsOfThisEventPlayingForThisEntity(4, weather) == 2 &&
              sm.AreSoundsOfThisEventPlayingForThisEntity(5, weather) == 2,
          "the left and right wind loops play");
    const double bed = f.Step(dry, 30);
    Check(bed > 0.0, "the outdoor bed is audible");
    Check(engine.Weather().RainVolume() == -100.f, "no rain, no rain loops");

    // Rain: the loops start at -50 dB and climb by 0.5 dB a frame towards the rain's level.
    sa::AudioWeatherInputs wet = dry;
    wet.rain = 1.f;
    f.Step(wet, 1);
    Check(engine.Weather().RainVolume() == -49.5f, "rain starts at -50 dB plus one step");
    const double rain = f.Step(wet, 120);
    const float level = engine.Weather().RainVolume();
    std::cout << "rain volume " << level << " dB, energy " << rain << " (dry " << bed << ")\n";
    Check(level == engine.DefaultVolume(143), "full rain reaches the rain event's volume");
    Check(rain > bed * 2.0, "rain is louder than the dry bed");
    // Indoors (an interior area) the rain fades out and stops.
    sa::AudioWeatherInputs inside = wet;
    inside.currArea = 1;
    f.Step(inside, 400);
    Check(engine.Weather().RainVolume() == -100.f, "inside, the rain stops");

    // Thunder: four sounds from the explosions bank, two of them rolled off.
    for (int i = 0; i < 100 && !engine.Hardware().IsSoundBankLoaded(52, 4); ++i) {
        engine.Weather().Thunder(dry);
        f.Step(dry, 1);
    }
    const std::int16_t before = sm.ActiveSounds();
    sa::AudioWeatherInputs storm = dry;
    storm.lightningDuration = 10;
    engine.Weather().Thunder(storm);
    Check(sm.ActiveSounds() == before + 4, "thunder plays four sounds");
    const double thunder = f.Step(storm, 30);
    std::cout << "thunder energy " << thunder << '\n';
    Check(thunder > bed, "thunder is heard over the bed");
}

}

int main(int argc, char** argv) {
    PiecewiseChecks();
    if (argc > 1) {
        GameChecks(argv[1]);
    }
    if (failures == 0) {
        std::cout << "audio_weather_behavior passed\n";
    }
    return failures == 0 ? 0 : 1;
}
