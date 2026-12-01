#include "Train.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

std::uint32_t Bits(float f) { return std::bit_cast<std::uint32_t>(f); }
float Float(std::uint32_t u) { return std::bit_cast<float>(u); }
std::uint32_t Hex(const std::string& s) { return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16)); }

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    std::string token;
    while (in >> token) {
        out.push_back(token);
    }
    return out;
}

std::string ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// A square loop of 400 m sides with a station flag on the first node.
std::string SquareTrack() {
    std::string text = "processed\n16\n";
    const float corners[4][2] = {{0, 0}, {400, 0}, {400, 400}, {0, 400}};
    for (int side = 0; side < 4; ++side) {
        for (int i = 0; i < 4; ++i) {
            const float* a = corners[side];
            const float* b = corners[(side + 1) % 4];
            const float x = a[0] + (b[0] - a[0]) * static_cast<float>(i) / 4.f;
            const float y = a[1] + (b[1] - a[1]) * static_cast<float>(i) / 4.f;
            text += std::to_string(x) + " " + std::to_string(y) + " 10.5 " + (side == 0 && i == 0 ? "1" : "0") + "\r\n";
        }
    }
    return text;
}

sa::TrainWorld BehaviorWorld() {
    sa::TrainWorld world;
    world.timeStep = 50.f / 30.f;
    world.timeMs = 100000;
    world.previousTimeMs = world.timeMs - 33;
    world.rand = [] { return 4; };
    world.modelInfo = [](std::int32_t) { return sa::TrainModelInfo{-8.f, 8.f, -1.5f, -0.2f}; };
    world.modelLoaded = [](std::int32_t) { return true; };
    return world;
}

void BehaviorChecks() {
    sa::Trains trains;
    const std::string square = SquareTrack();
    trains.InitTrains({square, square, square, square});
    const sa::TrainTrack& track = trains.tracks[0];
    Check(track.nodes.size() == 16 && track.totalLength == 1600.f, "a 1600 m loop of 16 nodes");
    Check(track.nodes[5].x == 400 * 8 && track.nodes[5].y == 100 * 8 && track.nodes[5].z == 84, "nodes in eighths");
    Check(track.nodes[5].distance == 1500, "distances in thirds of a metre");
    Check(trains.stationCoors[0].x == 0.f && trains.stationCoors[0].z == 10.5f, "the flagged node is station 0");
    Check(trains.stationCoors[1].x == 1297.f, "the other stations keep the built-in coordinates");
    Check(trains.stationDist[0] == 0.f, "station 0 at the start of the track");

    sa::Vector3 point{};
    Check(trains.FindCoorsFromPositionOnTrack(150.f, 0, point) && std::abs(point.x - 150.f) < 1e-3f && point.y == 0.f,
          "150 m along the first side");
    Check(!trains.FindCoorsFromPositionOnTrack(1550.f, 0, point), "the last segment is never found, as in the exe");
    std::int32_t onTrack = -1;
    Check(trains.FindClosestTrackNode({398.f, 205.f, 10.f}, onTrack) == 6 && onTrack == 0, "the closest node");

    sa::TrainWorld world = BehaviorWorld();
    int created = 0;
    world.created = [&](sa::Train&) { ++created; };
    sa::Train* first = nullptr;
    sa::Train* last = nullptr;
    trains.CreateMissionTrain({}, false, 0, &first, &last, 6, 0, false, world);
    Check(created == 5 && trains.pool.size() == 5, "type 0 is an engine and four wagons");
    Check(first && first->modelId == sa::kModelFreight && (first->flags & sa::train_flags::kFrontCarriage) &&
              !(first->flags & sa::train_flags::kLastCarriage),
          "the engine leads");
    Check(last && last->modelId == sa::kModelFreightFlat && (last->flags & sa::train_flags::kLastCarriage) &&
              sa::Trains::FindEngine(last) == first && sa::Trains::FindCaboose(first) == last,
          "the last wagon ends the chain");
    Check(sa::Trains::FindNumCarriagesPulled(*first) == 4 && sa::Trains::FindCarriage(first, 2) == first->next->next,
          "four pulled carriages");
    Check(first->status == 4 && first->locked && first->nodeIndex == 6 && first->railDistance == 600.f,
          "placed at the node");
    Check(first->next->length == 16.f, "anticlockwise: a carriage is the previous one's length behind");

    // The engine speeds up to its cruise speed and the wagons follow at their offsets.
    sa::Trains::SetTrainSpeed(*first, 10.f);
    first->cruiseSpeed = 10;
    first->flags &= static_cast<std::uint8_t>(~sa::train_flags::kStopsAtStations);
    first->timeStoppedAtStation = world.timeMs - 60000;
    Check(first->speed == -10.f * 0.02f, "anticlockwise speed is negative");
    const float start = first->railDistance;
    for (int i = 0; i < 60; ++i) {
        world.previousTimeMs = world.timeMs;
        world.timeMs += 33;
        for (auto& train : trains.pool) {
            trains.ProcessControl(*train, world);
        }
    }
    Check(first->railDistance < start - 15.f && first->railDistance > start - 25.f, "about 20 m in two seconds");
    Check(first->next->railDistance == first->railDistance + 16.f && first->next->speed == first->speed,
          "the wagon keeps its offset and the engine's speed");
    Check(std::abs(first->matrix.position.x - 400.f) < 0.01f && first->matrix.forward.y < -0.99f,
          "on the second side, facing back along it");
    Check(std::abs(first->matrix.position.z - (10.5f + 1.5f - 0.2f)) < 1e-4f, "lifted by the bounds and suspension");
    Check(std::abs(first->moveSpeed.y - first->speed) < 1e-3f && first->clacks == 1, "move speed along the track, one node passed");

    // A player's train over the derail speed leaves the rails at a corner outside tunnels.
    first->status = 0;
    first->flags |= sa::train_flags::kClockwise;
    first->nodeIndex = 9;
    first->railDistance = 901.f;
    first->speed = 1.2f;
    world.accelerate = 255;
    trains.ProcessControl(*first, world);
    Check(first->derailedThisStep && (first->flags2 & sa::train_flags::kNotOnARailRoad) &&
              (last->flags2 & sa::train_flags::kNotOnARailRoad) && first->shake,
          "derailed at the corner");

    // Removal: a random train far from the camera goes; a new one is generated near it.
    sa::Trains world2;
    world2.InitTrains({square, square, square, square});
    sa::TrainWorld generation = BehaviorWorld();
    generation.cameraPosition = generation.playerPosition = {200.f, 30.f, 10.f};
    int rolls = 0;
    generation.rand = [&] { return rolls++ == 0 ? 2 : 0; }; // node 2 (200, 0), direction 0
    generation.timeMs = 950 * 200;
    generation.previousTimeMs = generation.timeMs - 33;
    world2.DoTrainGenerationAndRemoval(generation);
    Check(world2.genStatus == 1 && world2.genTrainConfig == 1 && world2.genTrack == 0,
          "a generation point is chosen");
    Check(world2.genNode == 4, "walked forwards until 170 m from the camera");
    generation.timeMs += 950;
    generation.previousTimeMs = generation.timeMs - 33;
    world2.DoTrainGenerationAndRemoval(generation);
    Check(world2.genStatus == 0 && world2.pool.size() == 3 && world2.pool[0]->modelId == sa::kModelStreak,
          "the train of type 1 is created");
    Check((world2.pool[0]->flags2 & sa::train_flags::kStreakModel) && world2.pool[0]->cruiseSpeed == 15,
          "a streak at cruise speed 15");
    generation.cameraPosition = {5000.f, 5000.f, 0.f};
    generation.timeMs += 950;
    generation.previousTimeMs = generation.timeMs - 33;
    world2.disableRandomTrains = true;
    world2.DoTrainGenerationAndRemoval(generation);
    Check(world2.pool.empty(), "removed 220 m from the camera");

    sa::Vector3 out{};
    Check(sa::Trains::CalcDistanceToForbiddenTrainCrossing({82.f, -1000.f, 5.f}, {0.f, -1.f, 0.f}, false, out, 0.f) == 21.f &&
              out.y == -21.f && out.z == -5.f,
          "the Flint crossing while only Los Santos is open");
    Check(sa::Trains::CalcDistanceToForbiddenTrainCrossing({82.f, -1000.f, 5.f}, {0.f, 1.f, 0.f}, false, out, 2.f) == 100000.f,
          "no crossing once every city is open");
}

constexpr int kStateFields = 37;
const char* const kStateNames[kStateFields] = {
    "right.x", "right.y", "right.z", "fwd.x", "fwd.y", "fwd.z", "up.x", "up.y", "up.z", "pos.x", "pos.y", "pos.z",
    "move.x", "move.y", "move.z", "turn.x", "turn.y", "turn.z", "movingSpeed", "brightness", "entityFlags",
    "physicalFlags", "status", "cruise", "warnedPeds", "node", "speed", "railDistance", "length", "gas", "brake",
    "flags", "flags2", "timeStopped", "track", "passengerState", "passengerCounts"};

void SetState(sa::Train& t, const std::vector<std::string>& f, std::size_t at) {
    const auto v = [&](int i) { return Hex(f[at + static_cast<std::size_t>(i)]); };
    const auto vec = [&](int i) { return sa::Vector3{Float(v(i)), Float(v(i + 1)), Float(v(i + 2))}; };
    t.matrix.right = vec(0);
    t.matrix.forward = vec(3);
    t.matrix.up = vec(6);
    t.matrix.position = vec(9);
    t.moveSpeed = vec(12);
    t.turnSpeed = vec(15);
    t.movingSpeed = Float(v(18));
    t.contactBrightness = Float(v(19));
    t.entityFlags = v(20);
    t.physicalFlags = v(21);
    t.status = static_cast<std::uint8_t>(v(22));
    t.cruiseSpeed = static_cast<std::uint8_t>(v(23));
    t.warnedPeds = v(24) != 0;
    t.nodeIndex = static_cast<std::uint16_t>(v(25));
    t.speed = Float(v(26));
    t.railDistance = Float(v(27));
    t.length = Float(v(28));
    t.gas = Float(v(29));
    t.brake = Float(v(30));
    t.flags = static_cast<std::uint8_t>(v(31));
    t.flags2 = static_cast<std::uint8_t>(v(32));
    t.timeStoppedAtStation = v(33);
    t.trackId = static_cast<std::uint8_t>(v(34));
    t.passengerState = static_cast<std::uint8_t>(v(35));
    t.passengerCounts = static_cast<std::uint8_t>(v(36));
}

std::vector<std::uint32_t> GetState(const sa::Train& t) {
    std::vector<std::uint32_t> out;
    for (const sa::Vector3* v : {&t.matrix.right, &t.matrix.forward, &t.matrix.up, &t.matrix.position, &t.moveSpeed,
                                 &t.turnSpeed}) {
        out.insert(out.end(), {Bits(v->x), Bits(v->y), Bits(v->z)});
    }
    out.insert(out.end(), {Bits(t.movingSpeed), Bits(t.contactBrightness), t.entityFlags, t.physicalFlags, t.status,
                           t.cruiseSpeed, t.warnedPeds, t.nodeIndex, Bits(t.speed), Bits(t.railDistance),
                           Bits(t.length), Bits(t.gas), Bits(t.brake), t.flags, t.flags2, t.timeStoppedAtStation,
                           t.trackId, t.passengerState, t.passengerCounts});
    return out;
}

// The oracle's CWorld::ProcessVerticalLine: a hash of the point decides the hit and its lighting.
bool VerticalLine(const sa::Vector3& from, float toZ, std::uint8_t& lighting) {
    const bool up = toZ > from.z;
    std::uint32_t h = Bits(from.x) * 2654435761u ^ Bits(from.y) * 40503u ^ (up ? 0x9E3779B9u : 0u);
    h ^= h >> 15;
    if (up) {
        return h % 3 == 0;
    }
    if (h % 7 == 0) {
        return false;
    }
    lighting = static_cast<std::uint8_t>(h >> 8);
    return true;
}

void FixtureChecks(const std::string& fixture) {
    std::ifstream in(fixture);
    Check(in.good(), "fixture " + fixture);
    sa::Trains trains;
    std::array<std::string, sa::Trains::kTracks> files;
    std::string line;
    int fileCount = 0, cases = 0, queries = 0, calls = 0;
    bool loaded = false;
    const auto load = [&] {
        if (!loaded) {
            trains.InitTrains(files);
            loaded = true;
        }
    };
    while (std::getline(in, line)) {
        if (line.rfind("file ", 0) == 0) {
            files[static_cast<std::size_t>(fileCount++)] = ReadFile(line.substr(5));
            continue;
        }
        const auto f = Split(line);
        if (f.empty()) {
            continue;
        }
        load();
        if (f[0] == "track") {
            const auto& track = trains.tracks[std::stoul(f[1])];
            Check(track.nodes.size() == std::stoul(f[2]), "node count of track " + f[1]);
            Check(Bits(track.totalLength) == Hex(f[3]), "length of track " + f[1]);
            std::getline(in, line);
            const std::string hex = Split(line)[1];
            std::string mine;
            char buf[20];
            for (const sa::TrainNode& n : track.nodes) {
                const std::uint16_t words[4] = {static_cast<std::uint16_t>(n.x), static_cast<std::uint16_t>(n.y),
                                                static_cast<std::uint16_t>(n.z), n.distance};
                for (const std::uint16_t w : words) {
                    std::snprintf(buf, sizeof buf, "%02x%02x", w & 0xFF, w >> 8);
                    mine += buf;
                }
            }
            Check(mine == hex, "nodes of track " + f[1]);
        } else if (f[0] == "stations") {
            for (std::size_t i = 0; i < 6; ++i) {
                const sa::Vector3& c = trains.stationCoors[i];
                Check(Bits(c.x) == Hex(f[1 + 3 * i]) && Bits(c.y) == Hex(f[2 + 3 * i]) && Bits(c.z) == Hex(f[3 + 3 * i]),
                      "station coordinates " + std::to_string(i));
                Check(Bits(trains.stationDist[i]) == Hex(f[19 + i]), "station distance " + std::to_string(i));
            }
        } else if (f[0] == "closest") {
            ++queries;
            std::int32_t track = 0xDEAD;
            const std::int32_t node =
                trains.FindClosestTrackNode({Float(Hex(f[1])), Float(Hex(f[2])), Float(Hex(f[3]))}, track);
            Check(node == std::stoi(f[4]) && static_cast<std::uint32_t>(track) == Hex(f[5]), "closest node: " + line);
        } else if (f[0] == "coors") {
            ++queries;
            sa::Vector3 out{Float(1), Float(2), Float(3)};
            trains.FindCoorsFromPositionOnTrack(Float(Hex(f[1])), std::stoi(f[2]), out);
            Check(Bits(out.x) == Hex(f[3]) && Bits(out.y) == Hex(f[4]) && Bits(out.z) == Hex(f[5]), "coors: " + line);
        } else if (f[0] == "station") {
            ++queries;
            float distance = 0.f;
            std::int32_t station = 0;
            trains.FindNextStationPositionInDirection(f[1] == "1", Float(Hex(f[2])), distance, station);
            Check(Bits(distance) == Hex(f[3]) && static_cast<std::uint32_t>(station) == Hex(f[4]), "station: " + line);
        } else if (f[0] == "maxspeed") {
            ++queries;
            sa::Train train;
            train.railDistance = Float(Hex(f[1]));
            train.flags = static_cast<std::uint8_t>(Hex(f[2]));
            train.trackId = static_cast<std::uint8_t>(std::stoi(f[3]));
            float speed = 0.f;
            const bool stop = trains.FindMaximumSpeedToStopAtStations(train, speed);
            Check(stop == (f[4] == "1") && Bits(speed) == Hex(f[5]), "maximum speed: " + line);
        } else if (f[0] == "case") {
            ++cases;
            const std::string kind = f[1];
            const std::size_t count = std::stoul(f[2]);
            std::vector<std::size_t> order;
            for (std::size_t i = 3; i < f.size(); ++i) {
                order.push_back(std::stoul(f[i]));
            }
            std::getline(in, line);
            const auto w = Split(line);
            sa::TrainWorld world;
            world.timeStep = Float(Hex(w[1]));
            world.timeMs = static_cast<std::uint32_t>(std::stoul(w[2]));
            world.dnBalance = Float(Hex(w[3]));
            world.cityUnlocked = Float(Hex(w[4]));
            world.accelerate = static_cast<std::int16_t>(std::stoi(w[5]));
            world.brake = static_cast<std::int16_t>(std::stoi(w[6]));
            const int player = std::stoi(w[7]);
            std::deque<int> rands;
            for (std::size_t i = 8; i < w.size() && w[i] != "-"; ++i) {
                rands.push_back(std::stoi(w[i]));
            }
            world.rand = [&] {
                const int r = rands.front();
                rands.pop_front();
                return r;
            };
            world.verticalLine = VerticalLine;
            std::vector<sa::Train> group(count);
            for (std::size_t i = 0; i < count; ++i) {
                std::getline(in, line);
                const auto t = Split(line);
                sa::Train& train = group[i];
                train.modelId = Hex(t[1]) ? sa::kModelStreakCarriage : 2000 + static_cast<std::int32_t>(i);
                train.model = {Float(Hex(t[2])), Float(Hex(t[3])), Float(Hex(t[4])), Float(Hex(t[5]))};
                const int prev = std::stoi(t[6]), next = std::stoi(t[7]);
                train.prev = prev >= 0 ? &group[static_cast<std::size_t>(prev)] : nullptr;
                train.next = next >= 0 ? &group[static_cast<std::size_t>(next)] : nullptr;
                SetState(train, t, 8);
            }
            world.playerVehicle = player >= 0 ? &group[static_cast<std::size_t>(player)] : nullptr;
            std::vector<std::uint32_t> clacks(count), shakes(count);
            for (const std::size_t i : order) {
                ++calls;
                group[i].clacks = 0;
                if (kind == "frompos") {
                    trains.FindPositionOnTrackFromCoors(group[i], world);
                } else {
                    trains.ProcessControl(group[i], world);
                }
                clacks[i] = group[i].clacks;
                shakes[i] = group[i].shake;
            }
            for (std::size_t i = 0; i < count; ++i) {
                std::getline(in, line);
                const auto o = Split(line);
                const auto state = GetState(group[i]);
                for (int k = 0; k < kStateFields; ++k) {
                    if (state[static_cast<std::size_t>(k)] != Hex(o[1 + static_cast<std::size_t>(k)])) {
                        std::ostringstream what;
                        what << kind << " case " << cases << " train " << i << " " << kStateNames[k] << ": exe "
                             << o[1 + static_cast<std::size_t>(k)] << ", port " << std::hex
                             << state[static_cast<std::size_t>(k)];
                        Check(false, what.str());
                        break;
                    }
                }
                if (kind == "step") {
                    Check(clacks[i] == std::stoul(o[38]) && shakes[i] == std::stoul(o[39]),
                          "step case " + std::to_string(cases) + " clacks and shake of train " + std::to_string(i));
                }
            }
        }
    }
    Check(fileCount == 4 && cases > 0, "the fixture has the tracks and cases");
    std::cout << "train fixture: " << queries << " queries, " << cases << " cases, " << calls << " calls\n";
}

}

int main(int argc, char** argv) {
    BehaviorChecks();
    if (argc > 1) {
        FixtureChecks(argv[1]);
    }
    if (failures == 0) {
        std::cout << "train passed\n";
    } else {
        std::cout << failures << " failures\n";
    }
    return failures == 0 ? 0 : 1;
}
