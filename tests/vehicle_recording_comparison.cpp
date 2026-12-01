#include "VehicleRecording.h"
#include "VehicleRecordingScript.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 30) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

std::uint32_t Bits(float f) {
    std::uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

float Float(std::uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

std::vector<std::uint8_t> FrameBytes(std::initializer_list<sa::VehicleRecordingFrame> frames) {
    std::vector<std::uint8_t> out(frames.size() * sizeof(sa::VehicleRecordingFrame));
    std::memcpy(out.data(), frames.begin(), out.size());
    return out;
}

sa::VehicleRecordingFrame Frame(std::uint32_t time, float x) {
    sa::VehicleRecordingFrame f;
    f.time = time;
    f.right[0] = 127;
    f.top[1] = 127;
    f.velocity[1] = 16383;
    f.gas = 100;
    f.steer = -10;
    f.position = {x, 0.f, 0.f};
    return f;
}

void QueryChecks(const char* fixture) {
    std::ifstream in(fixture);
    if (!in) {
        Check(false, std::string("cannot read query fixture ") + fixture);
        return;
    }
    sa::VehicleRecording rec;
    rec.Init();
    std::array<sa::VehiclePhysicsState, sa::VehicleRecording::kPlaybacks> physics{};
    std::array<sa::VehicleRecordingCar, sa::VehicleRecording::kPlaybacks> cars{};
    sa::VehicleRecordingCar unrelated;
    unrelated.recordingId = 0;
    int compared = 0;
    auto compare = [&](const char* name, const sa::VehicleRecordingCar* car) {
        std::string label;
        int expected = -1;
        if (!(in >> label >> expected) || label != name || (expected != 0 && expected != 1)) {
            Check(false, std::string("invalid or missing query fixture row: ") + name);
            return;
        }
        Check(rec.IsPlaybackGoingOnForCar(car) == (expected == 1), std::string("is playback going on: ") + name);
        ++compared;
    };

    compare("empty", &cars.front());
    const int recording = rec.RegisterRecordingFile("carrec1");
    rec.Load(recording, FrameBytes({Frame(0, 0.f), Frame(100, 1.f)}));
    for (std::size_t slot = 0; slot < cars.size(); ++slot) {
        cars[slot].physics = &physics[slot];
        rec.StartPlaybackRecordedCar(&cars[slot], 1, false, false);
    }
    compare("active-first", &cars.front());
    compare("unrelated", &unrelated);
    rec.PausePlaybackRecordedCar(&cars.back());
    compare("paused-last", &cars.back());
    rec.StopPlaybackRecordedCar(&cars.front());
    compare("stopped-first", &cars.front());

    std::string extra;
    Check(!(in >> extra), "unexpected extra query fixture data");
    std::cout << "vehicle recording query fixture: " << compared << " cases\n";
}

void BehaviorChecks() {
    sa::VehicleRecording rec;
    rec.Init();
    Check(rec.RegisterRecordingFile("carrec706") == 0, "the first file is index 0");
    Check(rec.RegisterRecordingFile("CARREC7") == 1 && rec.PathAt(1).number == 7, "upper-case names");
    Check(rec.RegisterRecordingFile("other") == 2 && rec.PathAt(2).number == 850, "an unparsed name is 850");
    // A zero time after the first frame ends the recording; the times are smoothed from frame 1.
    rec.Load(0, FrameBytes({Frame(0, 0.f), Frame(100, 1.f), Frame(300, 2.f), Frame(400, 3.f), Frame(0, 9.f),
                            Frame(500, 9.f)}));
    const auto& frames = rec.PathAt(0).frames;
    Check(frames.size() == 4, "pruned at the second zero time");
    Check(frames[1].time == 150 && frames[2].time == 275, "smoothed in place: (0+300)/2, then (150+400)/2");
    Check(rec.HasRecordingFileBeenLoaded(706), "706 is loaded");
    Check(rec.HasRecordingFileBeenLoaded(12345), "an unknown number answers for file 0, as the exe does");

    sa::VehiclePhysicsState physics;
    physics.physicalFlags = 0x0A;
    sa::VehicleRecordingCar car{&physics};
    rec.StartPlaybackRecordedCar(&car, 706, false, false);
    Check(car.recordingId == 0 && rec.IsPlaybackGoingOnForCar(&car), "playback 0 runs");
    Check(physics.physicalFlags == 0x06, "no collision force, not collidable");
    std::uint32_t now = 1000;
    // Four frames of 33 ms: the step is a quarter of 132 ms.
    rec.SaveOrRetrieveDataForThisFrame(now + 33, now + 33 - 132);
    Check(rec.PlaybackAt(0).runningTime == 33.f, "running time 33 ms");
    Check(std::abs(physics.matrix.position.x - 33.f / 150.f) < 1e-6f, "between frames 0 and 1");
    Check(physics.gasPedal == 1.f && physics.steerAngle == -0.5f, "signed pedals and steer");
    rec.PausePlaybackRecordedCar(&car);
    rec.SaveOrRetrieveDataForThisFrame(now + 66, now - 66);
    Check(rec.PlaybackAt(0).runningTime == 33.f, "paused: the time stands");
    rec.UnpausePlaybackRecordedCar(&car);
    rec.SetPlaybackSpeed(&car, 4.f);
    for (int i = 0; i < 10 && rec.IsPlaybackGoingOnForCar(&car); ++i) {
        rec.SaveOrRetrieveDataForThisFrame(now + 99 + i, now - 33 + i);
    }
    Check(!rec.IsPlaybackGoingOnForCar(&car) && car.recordingId == -1, "the end stops the playback");
    Check(!rec.HasRecordingFileBeenLoaded(706), "the last reference frees the recording");
    const auto removed = rec.TakeRemovedModels();
    Check(removed.size() == 1 && removed[0] == 25755, "and removes its model");
    Check(physics.physicalFlags == 0x02, "collision force back, still not collidable");

    // The script commands through a car handle (the script world resolves it).
    sa::VehicleRecordingScript script(rec, [&](std::int32_t handle) { return handle == 7 ? &car : nullptr; });
    script.RequestCarRecording(706);
    const auto requests = rec.TakeRequests();
    Check(requests.size() == 1 && requests[0] == 0, "REQUEST_CAR_RECORDING asks for file 0");
    rec.Load(0, FrameBytes({Frame(0, 0.f), Frame(100, 1.f), Frame(300, 2.f)}));
    Check(script.HasCarRecordingBeenLoaded(706), "HAS_CAR_RECORDING_BEEN_LOADED");
    script.StartPlaybackLooped(7, 706);
    Check(script.IsPlaybackGoingOn(7) && rec.PlaybackAt(0).looped && !rec.PlaybackAt(0).useCarAI, "the looped variant");
    script.StartPlaybackUsingAI(8, 706);
    Check(!script.IsPlaybackGoingOn(8), "an unknown handle does nothing");
    script.PausePlayback(7);
    Check(rec.PlaybackAt(0).paused, "PAUSE_PLAYBACK_RECORDED_CAR");
    script.CleanUpVehicle(7);
    Check(!script.IsPlaybackGoingOn(7), "the mission clean-up stops the playback");
    script.StartPlaybackUsingAI(7, 706);
    Check(rec.PlaybackAt(0).useCarAI && car.carMission == 34, "the AI variant follows the recorded path");
    script.StopPlayback(7);
    script.RemoveCarRecording(706);
    Check(!script.HasCarRecordingBeenLoaded(706), "REMOVE_CAR_RECORDING");
}

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    std::string token;
    while (in >> token) {
        out.push_back(token);
    }
    return out;
}

std::vector<std::uint32_t> State(const sa::VehicleRecording& rec, const sa::VehicleRecordingCar& car) {
    const auto& p = rec.PlaybackAt(0);
    const sa::VehiclePhysicsState& v = *car.physics;
    std::vector<std::uint32_t> out{p.goingOn, p.paused, p.useCarAI, p.looped, static_cast<std::uint32_t>(p.index),
                                   Bits(p.runningTime), Bits(p.speed), static_cast<std::uint32_t>(p.size),
                                   p.car == &car};
    for (const sa::Vector3* axis : {&v.matrix.right, &v.matrix.forward, &v.matrix.up, &v.matrix.position, &v.moveSpeed,
                                    &v.turnSpeed}) {
        out.insert(out.end(), {Bits(axis->x), Bits(axis->y), Bits(axis->z)});
    }
    out.insert(out.end(), {Bits(v.steerAngle), Bits(v.gasPedal), Bits(v.brakePedal), v.physicalFlags, v.vehicleFlags,
                           static_cast<std::uint8_t>(car.recordingId)});
    return out;
}

void Compare(const std::vector<std::string>& fields, std::size_t first, const std::vector<std::uint32_t>& state,
             const std::string& where) {
    static const char* names[] = {"going", "paused", "ai", "looped", "index", "time", "speed", "size", "car",
                                  "right.x", "right.y", "right.z", "fwd.x", "fwd.y", "fwd.z", "up.x", "up.y", "up.z",
                                  "pos.x", "pos.y", "pos.z", "move.x", "move.y", "move.z", "turn.x", "turn.y",
                                  "turn.z", "steer", "gas", "brake", "physical", "vehicle", "recordingId"};
    for (std::size_t i = 0; i < state.size() && first + i < fields.size(); ++i) {
        const std::uint32_t expected = std::stoul(fields[first + i], nullptr, 16);
        if (expected != state[i]) {
            Check(false, where + " " + names[i] + ": exe " + fields[first + i] + ", port " +
                             (std::stringstream() << std::hex << state[i]).str());
            return;
        }
    }
}

std::vector<std::uint8_t> ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void FixtureChecks(const std::string& fixture) {
    std::ifstream in(fixture);
    if (!in) {
        Check(false, "cannot read fixture " + fixture);
        return;
    }
    sa::VehicleRecording rec;
    rec.Init();
    std::map<int, std::string> files;
    std::map<int, int> ids;
    sa::VehiclePhysicsState physics;
    sa::VehicleRecordingCar car{&physics};
    std::string line, where;
    int steps = 0, scenarios = 0, current = 0;
    while (std::getline(in, line)) {
        const auto f = Split(line);
        if (f.empty()) {
            continue;
        }
        if (f[0] == "load") {
            // load <number> <id> <path, may hold spaces> <bytes>
            const int number = std::stoi(f[1]);
            std::string path = f[3];
            for (std::size_t i = 4; i + 1 < f.size(); ++i) {
                path += " " + f[i];
            }
            files[number] = path;
            ids[number] = rec.RegisterRecordingFile("carrec" + std::to_string(number));
            Check(ids[number] == std::stoi(f[2]), "register order");
            rec.Load(ids[number], ReadFile(path));
            Check(static_cast<int>(rec.PathAt(ids[number]).frames.size()) * 32 == std::stoi(f.back()),
                  "loaded size of " + f[1]);
            std::getline(in, line);
            const std::string hex = Split(line)[1];
            std::string mine;
            const auto& frames = rec.PathAt(ids[number]).frames;
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(frames.data());
            char buf[3];
            for (std::size_t i = 0; i < frames.size() * 32; ++i) {
                std::snprintf(buf, sizeof buf, "%02x", bytes[i]);
                mine += buf;
            }
            Check(mine == hex, "loaded and smoothed frames of " + f[1]);
        } else if (f[0] == "start") {
            ++scenarios;
            where = "scenario " + f[1];
            current = std::stoi(f[2]);
            physics = {};
            car = {&physics};
            physics.matrix.position = {Float(std::stoul(f[5 + 18], nullptr, 16)), Float(std::stoul(f[5 + 19], nullptr, 16)),
                                       Float(std::stoul(f[5 + 20], nullptr, 16))};
            physics.physicalFlags = 0x0A;
            physics.vehicleFlags = 0x30;
            physics.status = 0;
            rec.StartPlaybackRecordedCar(&car, std::stoi(f[2]), f[3] == "1", f[4] == "1");
            Compare(f, 5, State(rec, car), where + " start");
        } else if (f[0] == "step") {
            ++steps;
            const std::string& action = f[1];
            if (action == "pause") {
                rec.PausePlaybackRecordedCar(&car);
            } else if (action == "unpause") {
                rec.UnpausePlaybackRecordedCar(&car);
            } else if (action == "speed") {
                rec.SetPlaybackSpeed(&car, Float(std::stoul(f[2], nullptr, 16)));
            } else if (action == "ai") {
                rec.ChangeCarPlaybackToUseAI(&car);
            }
            rec.SaveOrRetrieveDataForThisFrame(std::stoul(f[4], nullptr, 16), std::stoul(f[5], nullptr, 16));
            Check(rec.IsPlaybackGoingOnForCar(&car) == (f[6] == "1"), where + " going on");
            Compare(f, 7, State(rec, car), where + " step " + std::to_string(steps));
        } else if (f[0] == "end") {
            rec.StopPlaybackRecordedCar(&car);
            const auto& path = rec.PathAt(ids[current]);
            const bool loaded = path.loaded;
            Check(loaded == (f[2] == "1") && path.refCount == std::stoi(f[3]), where + " loaded after the end");
            auto removed = rec.TakeRemovedModels();
            std::vector<std::string> expected(f.begin() + 4, f.end());
            Check(removed.size() == expected.size() && (removed.empty() || std::to_string(removed[0]) == expected[0]),
                  where + " removed models");
            if (!loaded) {
                rec.Load(ids[current], ReadFile(files[current]));
            }
        }
    }
    Check(scenarios > 0 && steps > 0, "fixture contains no playback scenarios or frames: " + fixture);
    std::cout << "vehicle recording fixture: " << scenarios << " scenarios, " << steps << " frames\n";
}

}

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--query-fixture") == 0) {
        QueryChecks(argv[2]);
    } else {
        BehaviorChecks();
        if (argc > 1) {
            FixtureChecks(argv[1]);
        }
    }
    if (failures == 0) {
        std::cout << "vehicle_recording passed\n";
    } else {
        std::cout << failures << " failures\n";
    }
    return failures == 0 ? 0 : 1;
}
