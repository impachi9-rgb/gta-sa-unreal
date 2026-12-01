// Vehicle fade-in/out: headless behaviour checks, and with a fixture from
// tools/prepare_vehicle_fade_oracle.py a comparison with the executable (docs/notes/car-fade.ru.md).
#include "CarCtrl.h"
#include "VehicleFade.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace sa;

namespace {

int failures{};
std::size_t line{};

void Check(bool ok, const std::string& what) {
    if (!ok && failures++ < 40) {
        std::cerr << "line " << line << ": " << what << '\n';
    }
}

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& text) : in(text) {}
    std::uint32_t U() { std::uint32_t v{}; in >> v; return v; }
    std::int32_t I() { std::int32_t v{}; in >> v; return v; }
    float F() { return std::bit_cast<float>(U()); }
};

void Behaviour() {
    // A new car fades in over 16 frames and out over 32.
    std::int32_t alpha = 0;
    int frames = 0;
    while (alpha < 255) {
        alpha = StepVehicleClumpAlpha(alpha, false);
        ++frames;
    }
    Check(frames == 16, "fade in takes 16 frames");
    frames = 0;
    while (alpha > 0) {
        alpha = StepVehicleClumpAlpha(alpha, true);
        ++frames;
    }
    Check(frames == 32, "fade out takes 32 frames");

    // The executable's high detail ignores the clump alpha within ~99 m.
    Check(VehicleDrawnAlpha(0, 98.0f * 98.0f, 1.f, false) == 255, "close by the executable draws a fading car opaque");
    Check(VehicleDrawnAlpha(0, 100.0f * 100.0f, 1.f, false) == 0, "far away it draws the clump alpha");
    Check(VehicleDrawnAlpha(0, 9800.0f, 1.f, false) == 0, "at exactly the LOD distance the low detail");
    Check(VehicleDrawnAlpha(32, 10.0f, 1.f, true) == 32, "the default applies it at every distance");

    // Removal: faded-out cars go first; past the distance a car in view fades out.
    const Vector3 player{0.f, 0.f, 0.f};
    VehicleFade fading{0, true};
    Check(PossiblyRemoveVehicle(fading, true, {10.f, 0.f, 0.f}, player, 170.f) == CarRemoval::Remove,
          "a faded-out car is removed even close by");
    VehicleFade solid{255, false};
    Check(PossiblyRemoveVehicle(solid, true, {200.f, 0.f, 0.f}, player, 170.f) == CarRemoval::FadeOut,
          "a far car in view fades out");
    Check(PossiblyRemoveVehicle(solid, false, {50.f, 0.f, 0.f}, player, 45.f) == CarRemoval::Remove,
          "a car out of view beyond 45 m is removed at once");
    Check(PossiblyRemoveVehicle(solid, false, {40.f, 0.f, 0.f}, player, 45.f) == CarRemoval::Keep, "a near car stays");
}

void Compare(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        Check(false, "cannot open " + path);
        return;
    }
    std::string text;
    std::size_t cases[3]{};
    while (std::getline(file, text)) {
        ++line;
        Reader r(text);
        std::string kind;
        r.in >> kind;
        if (kind == "A") {
            const std::int32_t alpha = r.I(), fade = r.I(), result = r.I();
            Check(StepVehicleClumpAlpha(alpha, fade != 0) == result, "alpha step");
            ++cases[0];
        } else if (kind == "R") {
            VehicleFade fade;
            fade.fadeOut = r.I() != 0;
            fade.alpha = r.I();
            const bool onScreen = r.I() != 0;
            Vector3 car{}, player{};
            car.x = r.F();
            car.y = r.F();
            player.x = r.F();
            player.y = r.F();
            const float gen = r.F(), camz = r.F();
            const auto ext = static_cast<std::int16_t>(r.I());
            const int removed = r.I(), fadeAfter = r.I();
            const CarRemoval got =
                PossiblyRemoveVehicle(fade, onScreen, car, player, CarCtrl::RemovalDistance(onScreen, camz, gen), ext);
            Check((got == CarRemoval::Remove) == (removed != 0), "removed");
            Check((fade.fadeOut || got == CarRemoval::FadeOut) == (fadeAfter != 0) || got == CarRemoval::Remove,
                  "fade out");
            ++cases[1];
        } else if (kind == "L") {
            // The squared distance where the executable switches to the low detail: below it
            // the car is opaque, at it the clump alpha shows.
            const float gen = r.F(), lod0 = r.F();
            Check(VehicleDrawnAlpha(7, lod0, gen, false) == 7, "low detail at ms_vehicleLod0Dist");
            Check(VehicleDrawnAlpha(7, std::nextafter(lod0, 0.0f), gen, false) == 255, "high detail just below it");
            ++cases[2];
        }
    }
    std::cout << "vehicle fade: " << cases[0] << " alpha steps, " << cases[1] << " removal cases, " << cases[2]
              << " LOD distances\n";
    Check(cases[0] > 0 && cases[1] > 0 && cases[2] > 0, "the fixture has cases");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        Compare(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
