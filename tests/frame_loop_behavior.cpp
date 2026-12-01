#include "GameClock.h"
#include "GameTimer.h"
#include "Weather.h"

#include <iostream>

// The bootstrap frame order (CTimer::Update, CClock::Update, CWeather::Update) over a
// start-up hitch and ten game minutes: the weather list must only step on the hour.
int main() {
    sa::GameTimer timer;
    sa::GameClock clock;
    sa::Weather weather;
    sa::CrtRandom random;
    timer.Initialise(0, 1);
    clock.Initialise(1000, timer.State().timeInMilliseconds);
    clock.SetTime(12, 55, clock.State().weekday, timer.State().timeInMilliseconds);
    weather.Init();
    weather.SetWeatherToAppropriateTypeNow({2495.f, -1685.f, 13.f});
    std::uint64_t host = 0;
    int steps = 0;
    int exactMinutes = 0;
    for (int frame = 0; frame < 900; ++frame) {
        // A long first frame, 300 ms frames that land the clock exactly on minutes, then ~60 fps.
        host += frame == 1 ? 4000 : frame < 60 ? 300 : 16 + frame % 2;
        timer.Update(host);
        clock.Update(timer.State().timeInMilliseconds);
        const auto before = weather.State().weatherTypeInList;
        sa::WeatherInputs in;
        in.hours = clock.State().hours;
        in.minutes = clock.State().minutes;
        in.seconds = clock.State().seconds;
        exactMinutes += in.seconds == 60;
        in.timeInMilliseconds = timer.State().timeInMilliseconds;
        in.frameCounter = timer.State().frameCounter;
        in.timeStep = timer.State().timeStep;
        in.cameraPosition = {2495.f, -1685.f, 13.f};
        weather.Update(in, random);
        if (weather.State().weatherTypeInList != before) {
            ++steps;
            std::cout << "step at " << int(in.hours) << ':' << int(in.minutes) << ':' << in.seconds << '\n';
        }
    }
    const bool ok = steps == 1 && exactMinutes > 0 && clock.State().hours == 13 && weather.State().newWeatherType == 2;
    if (!ok) {
        std::cerr << "FAILED: " << steps << " list steps, " << exactMinutes << " exact minutes, clock " << int(clock.State().hours) << ':'
                  << int(clock.State().minutes) << ", weather " << weather.State().newWeatherType << '\n';
        return 1;
    }
    std::cout << "Frame loop behaviour checks passed.\n";
}
