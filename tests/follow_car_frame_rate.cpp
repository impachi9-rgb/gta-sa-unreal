// The car camera's swing back behind a turning car at different frame rates (bug 47).
//
// A car drives straight, then on a circle, then straight again at the same speed; the camera
// (FollowCamera::ProcessCarFrame, CCam::Process_FollowCar_SA) runs once per frame with that
// frame's time step and no mouse. Printed per 0.25 s: how far the view's heading is from the
// car's. At 30 FPS (step 1.667) the executable divides the turn behind the car by the step
// (0x524FD7); above 50 FPS by 1, so the camera swings back slower in real time. With
// followRateFix (HighFpsFixes' followCameraRate) it divides by the step at any rate.
//
// Usage: follow_car_frame_rate [--quiet]. The check fails when, with followRateFix, the lag at
// 450 FPS differs from the lag at 30 FPS by more than 3 degrees at any sample.
#include "FollowCamera.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Sample {
    double seconds;
    double lagDegrees;
};

std::vector<Sample> Run(double fps, bool fix) {
    sa::FollowCamera camera;
    sa::PadInput pad;
    const double step = 50.0 / fps;      // CTimer::ms_fTimeStep
    const double speed = 0.4;            // units per time step unit (72 km/h)
    double heading = 0.0;                // radians, 0 north (GTA heading)
    double x = 0.0, y = 0.0;
    double ms = 0.0;
    std::vector<Sample> samples;
    double nextSample = 0.0;
    for (int frame = 0; ms < 9000.0; ++frame) {
        const double seconds = ms / 1000.0;
        // 0..2 s straight, 2..4 s turning left at 45 degrees per second, then straight.
        const double turnRate = seconds >= 2.0 && seconds < 4.0 ? kPi / 4.0 : 0.0;
        heading += turnRate * step / 50.0;
        const double fx = -std::sin(heading), fy = std::cos(heading);
        x += fx * speed * step;
        y += fy * speed * step;
        sa::FollowCarVehicle car;
        car.matrix.forward = {static_cast<float>(fx), static_cast<float>(fy), 0.f};
        car.matrix.right = {static_cast<float>(fy), static_cast<float>(-fx), 0.f};
        car.matrix.up = {0.f, 0.f, 1.f};
        car.matrix.position = {static_cast<float>(x), static_cast<float>(y), 1.f};
        car.moveSpeed = {static_cast<float>(fx * speed), static_cast<float>(fy * speed), 0.f};
        car.turnSpeed = {0.f, 0.f, static_cast<float>(turnRate / 50.0)};
        car.boxMin = {-1.f, -2.5f, -0.6f};
        car.boxMax = {1.f, 2.5f, 0.8f};
        car.lowestSphereZ = -0.6f;
        car.modelId = 492;
        car.numContactWheels = 4;
        car.heightAboveRoad = 0.6f;
        sa::FollowCarInputs in;
        in.timeStep = static_cast<float>(step);
        in.timeInMilliseconds = static_cast<std::uint32_t>(ms);
        in.followRateFix = fix;
        in.justSwitched = frame == 0;
        camera.UpdateCarZoom(0, false, false, in.timeStep); // CamControl's car zoom
        camera.ProcessCarFrame(pad, car, in, nullptr);
        if (seconds >= nextSample) {
            const sa::Vector3& f = camera.State().front;
            double lag = std::atan2(fx * f.y - fy * f.x, fx * f.x + fy * f.y) * 180.0 / kPi;
            samples.push_back({seconds, lag});
            nextSample += 0.25;
        }
        ms += 1000.0 / fps;
    }
    return samples;
}

}

int main(int argc, char** argv) {
    const bool quiet = argc > 1 && std::strcmp(argv[1], "--quiet") == 0;
    const auto at30 = Run(30.0, false);
    const auto at450 = Run(450.0, false);
    const auto at30Fix = Run(30.0, true);
    const auto at450Fix = Run(450.0, true);
    double worst = 0.0;
    if (!quiet) {
        std::printf("   s   30 FPS  450 FPS  30 FPS fix  450 FPS fix  (camera heading minus car heading, degrees)\n");
    }
    for (std::size_t i = 0; i < at30.size() && i < at450.size() && i < at30Fix.size() && i < at450Fix.size(); ++i) {
        if (!quiet) {
            std::printf("%5.2f %8.1f %8.1f %11.1f %12.1f\n", at30[i].seconds, at30[i].lagDegrees, at450[i].lagDegrees,
                at30Fix[i].lagDegrees, at450Fix[i].lagDegrees);
        }
        worst = std::fmax(worst, std::fabs(at450Fix[i].lagDegrees - at30Fix[i].lagDegrees));
    }
    std::printf("largest difference between 450 and 30 FPS with followRateFix: %.2f degrees\n", worst);
    return worst <= 3.0 ? 0 : 1;
}
